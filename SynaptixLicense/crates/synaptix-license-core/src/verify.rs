//! Deterministic and system-clock license verification for Studio tools and Customer servers.
//!
//! Security invariants enforced by every verification entry point:
//! - Ed25519 signature verification runs over exact raw bytes *before* JSON parsing.
//! - Unknown `schema != 1` documents are rejected.
//! - Monotonic revision floors prevent downgrade/rollback attacks.
//! - A validly signed remote revocation, suspension, or expiry updates the local cache & floor
//!   and **never** falls back to an older cached "active" license.
//! - When offline, cached `(json, sig)` is re-verified with the embedded public key, checked
//!   against the monotonic revision floor, checked against the offline grace window, and still
//!   subject to `expires_at` (`0` = lifetime). Tampered, expired, or absent caches fail closed.

use std::fmt;
use std::time::{SystemTime, UNIX_EPOCH};

use serde::{Deserialize, Serialize};

use crate::cache::{check_grace_window, CacheError, SignedCache};
use crate::crypto::{constant_time_eq, salted_hash, verify_detached_signature};
use crate::schema::{CustomerLicenseV1, LicenseStatus, SchemaError, StudioEntry, StudioRegistryV1};

#[cfg(feature = "fetch")]
use crate::fetch::fetch_signed;

/// Outcome of a Studio or Customer license verification check.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum VerifyOutcome {
    Valid,
    ValidCached,
    Expired,
    Revoked,
    Suspended,
    HwidMismatch,
    InvalidKey,
    SignatureInvalid,
    RollbackDetected,
    SchemaUnsupported,
    UnreachableNoCache,
}

impl VerifyOutcome {
    /// Returns `true` only when the license grants runtime access (`Valid` or `ValidCached`).
    pub fn is_allowed(&self) -> bool {
        matches!(self, Self::Valid | Self::ValidCached)
    }

    /// Returns a concise, user-facing International Game-Development English status message.
    pub fn ui_message(&self) -> &'static str {
        match self {
            Self::Valid => "License verified online.",
            Self::ValidCached => "License verified using signed offline grace cache.",
            Self::Expired => "License has expired.",
            Self::Revoked => "License has been revoked.",
            Self::Suspended => "License is currently suspended.",
            Self::HwidMismatch => "Hardware ID does not match this license.",
            Self::InvalidKey => "License key was not recognized.",
            Self::SignatureInvalid => "License signature verification failed.",
            Self::RollbackDetected => "License revision rollback detected.",
            Self::SchemaUnsupported => "License schema version is not supported.",
            Self::UnreachableNoCache => {
                "Unable to reach license server and no valid offline cache is available."
            }
        }
    }
}

impl fmt::Display for VerifyOutcome {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.ui_message())
    }
}

/// Structured result returned when verifying a Studio tool license.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct StudioVerifyResult {
    pub outcome: VerifyOutcome,
    pub entry: Option<StudioEntry>,
    pub revision: Option<u64>,
    pub cached_at: Option<u64>,
    pub message: String,
}

impl StudioVerifyResult {
    /// Returns `true` if `self.outcome` permits running the Studio application.
    pub fn is_allowed(&self) -> bool {
        self.outcome.is_allowed()
    }

    fn fail(outcome: VerifyOutcome, message: impl Into<String>) -> Self {
        Self {
            outcome,
            entry: None,
            revision: None,
            cached_at: None,
            message: message.into(),
        }
    }
}

/// Structured result returned when verifying a customer deployment license.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CustomerVerifyResult {
    pub outcome: VerifyOutcome,
    pub license: Option<CustomerLicenseV1>,
    pub revision: Option<u64>,
    pub cached_at: Option<u64>,
    pub message: String,
}

impl CustomerVerifyResult {
    /// Returns `true` if `self.outcome` permits running the customer deployment.
    pub fn is_allowed(&self) -> bool {
        self.outcome.is_allowed()
    }

    fn fail(outcome: VerifyOutcome, message: impl Into<String>) -> Self {
        Self {
            outcome,
            license: None,
            revision: None,
            cached_at: None,
            message: message.into(),
        }
    }
}

/// Returns the current system wall-clock timestamp in Unix seconds (`0` if clock precedes epoch).
pub fn now_unix() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn evaluate_studio_registry(
    registry: &StudioRegistryV1,
    license_key: &str,
    hwid: &str,
    now_unix: u64,
    cached_at: Option<u64>,
) -> StudioVerifyResult {
    let mut matched: Option<&StudioEntry> = None;
    for entry in &registry.entries {
        let candidate = salted_hash(&entry.salt, license_key);
        if constant_time_eq(&entry.key_hash, &candidate) && matched.is_none() {
            matched = Some(entry);
        }
    }

    let Some(entry) = matched else {
        return StudioVerifyResult {
            outcome: VerifyOutcome::InvalidKey,
            entry: None,
            revision: Some(registry.revision),
            cached_at,
            message: VerifyOutcome::InvalidKey.ui_message().to_string(),
        };
    };

    match entry.status {
        LicenseStatus::Revoked => {
            return StudioVerifyResult {
                outcome: VerifyOutcome::Revoked,
                entry: Some(entry.clone()),
                revision: Some(registry.revision),
                cached_at,
                message: VerifyOutcome::Revoked.ui_message().to_string(),
            };
        }
        LicenseStatus::Suspended => {
            return StudioVerifyResult {
                outcome: VerifyOutcome::Suspended,
                entry: Some(entry.clone()),
                revision: Some(registry.revision),
                cached_at,
                message: VerifyOutcome::Suspended.ui_message().to_string(),
            };
        }
        LicenseStatus::Active => {}
    }

    if entry.expires_at > 0 && now_unix > entry.expires_at {
        return StudioVerifyResult {
            outcome: VerifyOutcome::Expired,
            entry: Some(entry.clone()),
            revision: Some(registry.revision),
            cached_at,
            message: VerifyOutcome::Expired.ui_message().to_string(),
        };
    }

    let expected_hwid = salted_hash(&entry.salt, hwid);
    if !constant_time_eq(&entry.hwid_hash, &expected_hwid) {
        return StudioVerifyResult {
            outcome: VerifyOutcome::HwidMismatch,
            entry: Some(entry.clone()),
            revision: Some(registry.revision),
            cached_at,
            message: VerifyOutcome::HwidMismatch.ui_message().to_string(),
        };
    }

    let outcome = if cached_at.is_some() {
        VerifyOutcome::ValidCached
    } else {
        VerifyOutcome::Valid
    };

    StudioVerifyResult {
        outcome,
        entry: Some(entry.clone()),
        revision: Some(registry.revision),
        cached_at,
        message: outcome.ui_message().to_string(),
    }
}

fn evaluate_customer_license(
    license: CustomerLicenseV1,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    now_unix: u64,
    cached_at: Option<u64>,
) -> CustomerVerifyResult {
    let revision = license.revision;

    if let Some(expected_id) = expected_customer_id {
        if license.customer_id != expected_id {
            return CustomerVerifyResult {
                outcome: VerifyOutcome::InvalidKey,
                license: Some(license),
                revision: Some(revision),
                cached_at,
                message: "Customer ID in signed license does not match expected customer."
                    .to_string(),
            };
        }
    }

    match license.status {
        LicenseStatus::Revoked => {
            return CustomerVerifyResult {
                outcome: VerifyOutcome::Revoked,
                license: Some(license),
                revision: Some(revision),
                cached_at,
                message: VerifyOutcome::Revoked.ui_message().to_string(),
            };
        }
        LicenseStatus::Suspended => {
            return CustomerVerifyResult {
                outcome: VerifyOutcome::Suspended,
                license: Some(license),
                revision: Some(revision),
                cached_at,
                message: VerifyOutcome::Suspended.ui_message().to_string(),
            };
        }
        LicenseStatus::Active => {}
    }

    if license.expires_at > 0 && now_unix > license.expires_at {
        return CustomerVerifyResult {
            outcome: VerifyOutcome::Expired,
            license: Some(license),
            revision: Some(revision),
            cached_at,
            message: VerifyOutcome::Expired.ui_message().to_string(),
        };
    }

    if let Some(hwid) = server_hwid {
        let candidate = salted_hash(&license.salt, hwid);
        let mut hwid_matched = false;
        for allowed_hash in &license.server_hwid_hashes {
            if constant_time_eq(allowed_hash, &candidate) {
                hwid_matched = true;
            }
        }
        if !hwid_matched {
            return CustomerVerifyResult {
                outcome: VerifyOutcome::HwidMismatch,
                license: Some(license),
                revision: Some(revision),
                cached_at,
                message: VerifyOutcome::HwidMismatch.ui_message().to_string(),
            };
        }
    }

    let outcome = if cached_at.is_some() {
        VerifyOutcome::ValidCached
    } else {
        VerifyOutcome::Valid
    };

    CustomerVerifyResult {
        outcome,
        license: Some(license),
        revision: Some(revision),
        cached_at,
        message: outcome.ui_message().to_string(),
    }
}

fn map_schema_err(err: SchemaError) -> (VerifyOutcome, String) {
    match err {
        SchemaError::UnsupportedSchema { .. } => (VerifyOutcome::SchemaUnsupported, err.to_string()),
        other => (VerifyOutcome::SchemaUnsupported, other.to_string()),
    }
}

fn map_cache_read_err(err: CacheError) -> (VerifyOutcome, String) {
    match err {
        CacheError::NotFound | CacheError::Io(_) => (
            VerifyOutcome::UnreachableNoCache,
            VerifyOutcome::UnreachableNoCache.ui_message().to_string(),
        ),
        CacheError::SignatureInvalid(_) | CacheError::InvalidMeta(_) => {
            (VerifyOutcome::SignatureInvalid, err.to_string())
        }
        CacheError::ClockRollback { .. }
        | CacheError::RollbackDetected { .. }
        | CacheError::CorruptRevisionFloor => (VerifyOutcome::RollbackDetected, err.to_string()),
        CacheError::GraceExpired { .. } => (
            VerifyOutcome::Expired,
            "Offline license grace period has expired. Please reconnect to the internet."
                .to_string(),
        ),
    }
}

/// Verifies a raw signed Studio registry payload directly in memory without caching.
pub fn verify_studio_bytes_at(
    raw_json: &[u8],
    sig_hex: &str,
    pubkey_hex: &str,
    license_key: &str,
    hwid: &str,
    now_unix: u64,
) -> StudioVerifyResult {
    resolve_studio_license_at(
        Some((raw_json, sig_hex)),
        pubkey_hex,
        license_key,
        hwid,
        None,
        None,
        now_unix,
    )
}

/// Verifies a raw signed Customer license payload directly in memory without caching.
pub fn verify_customer_bytes_at(
    raw_json: &[u8],
    sig_hex: &str,
    pubkey_hex: &str,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    now_unix: u64,
) -> CustomerVerifyResult {
    resolve_customer_license_at(
        Some((raw_json, sig_hex)),
        pubkey_hex,
        expected_customer_id,
        server_hwid,
        None,
        None,
        now_unix,
    )
}

/// Deterministic Studio license resolver supporting online payload + signed offline grace cache.
///
/// - When `fetched` is `Some((raw_json, sig_hex))`: verifies signature, schema, and monotonic
///   revision floor; persists valid signed documents to `cache`; evaluates the entry directly
///   without ever falling back to stale cache if the remote document revokes/expires the seat.
/// - When `fetched` is `None`: reads and re-verifies `cache`, checks revision floor and offline
///   grace window, and evaluates the entry (returning `ValidCached` on success).
pub fn resolve_studio_license_at(
    fetched: Option<(&[u8], &str)>,
    pubkey_hex: &str,
    license_key: &str,
    hwid: &str,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
    now_unix: u64,
) -> StudioVerifyResult {
    if let Some((raw_json, sig_hex)) = fetched {
        if let Err(err) = verify_detached_signature(raw_json, sig_hex, pubkey_hex) {
            return StudioVerifyResult::fail(VerifyOutcome::SignatureInvalid, err.to_string());
        }

        let registry = match StudioRegistryV1::parse_json(raw_json) {
            Ok(reg) => reg,
            Err(err) => {
                let (outcome, msg) = map_schema_err(err);
                return StudioVerifyResult::fail(outcome, msg);
            }
        };

        if let Some(cache_store) = cache {
            if let Err(err) = cache_store.check_revision(registry.revision) {
                return StudioVerifyResult {
                    outcome: VerifyOutcome::RollbackDetected,
                    entry: None,
                    revision: Some(registry.revision),
                    cached_at: None,
                    message: err.to_string(),
                };
            }
            // Persist authentic signed document and bump monotonic floor before evaluating status,
            // ensuring newly published revocations immediately supersede older cached revisions.
            let _ = cache_store.write_verified(raw_json, sig_hex, registry.revision, now_unix);
        }

        return evaluate_studio_registry(&registry, license_key, hwid, now_unix, None);
    }

    let Some(cache_store) = cache else {
        return StudioVerifyResult::fail(
            VerifyOutcome::UnreachableNoCache,
            VerifyOutcome::UnreachableNoCache.ui_message(),
        );
    };

    let cached = match cache_store.read_verified_raw(pubkey_hex, now_unix) {
        Ok(payload) => payload,
        Err(err) => {
            let (outcome, msg) = map_cache_read_err(err);
            return StudioVerifyResult::fail(outcome, msg);
        }
    };

    let registry = match StudioRegistryV1::parse_json(&cached.raw_json) {
        Ok(reg) => reg,
        Err(err) => {
            let (outcome, msg) = map_schema_err(err);
            return StudioVerifyResult::fail(outcome, msg);
        }
    };

    if let Err(err) = cache_store.check_revision(registry.revision) {
        return StudioVerifyResult {
            outcome: VerifyOutcome::RollbackDetected,
            entry: None,
            revision: Some(registry.revision),
            cached_at: Some(cached.fetched_at),
            message: err.to_string(),
        };
    }

    let grace_hours = grace_override_hours.unwrap_or(registry.offline_grace_hours);
    if let Err(err) = check_grace_window(cached.fetched_at, now_unix, grace_hours) {
        let (outcome, msg) = map_cache_read_err(err);
        return StudioVerifyResult {
            outcome,
            entry: None,
            revision: Some(registry.revision),
            cached_at: Some(cached.fetched_at),
            message: msg,
        };
    }

    evaluate_studio_registry(
        &registry,
        license_key,
        hwid,
        now_unix,
        Some(cached.fetched_at),
    )
}

/// System-clock wrapper around [`resolve_studio_license_at`].
pub fn resolve_studio_license(
    fetched: Option<(&[u8], &str)>,
    pubkey_hex: &str,
    license_key: &str,
    hwid: &str,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
) -> StudioVerifyResult {
    resolve_studio_license_at(
        fetched,
        pubkey_hex,
        license_key,
        hwid,
        cache,
        grace_override_hours,
        now_unix(),
    )
}

/// Deterministic Customer license resolver supporting online payload + signed offline grace cache.
///
/// Pass `server_hwid: Some(hwid)` for VPS-bound binaries (AuthServer, GuardServer) and
/// `server_hwid: None` for player-facing Launchers checking customer entitlements.
pub fn resolve_customer_license_at(
    fetched: Option<(&[u8], &str)>,
    pubkey_hex: &str,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
    now_unix: u64,
) -> CustomerVerifyResult {
    if let Some((raw_json, sig_hex)) = fetched {
        if let Err(err) = verify_detached_signature(raw_json, sig_hex, pubkey_hex) {
            return CustomerVerifyResult::fail(VerifyOutcome::SignatureInvalid, err.to_string());
        }

        let license = match CustomerLicenseV1::parse_json(raw_json) {
            Ok(lic) => lic,
            Err(err) => {
                let (outcome, msg) = map_schema_err(err);
                return CustomerVerifyResult::fail(outcome, msg);
            }
        };

        if let Some(cache_store) = cache {
            if let Err(err) = cache_store.check_revision(license.revision) {
                return CustomerVerifyResult {
                    outcome: VerifyOutcome::RollbackDetected,
                    license: None,
                    revision: Some(license.revision),
                    cached_at: None,
                    message: err.to_string(),
                };
            }
            let _ = cache_store.write_verified(raw_json, sig_hex, license.revision, now_unix);
        }

        return evaluate_customer_license(
            license,
            expected_customer_id,
            server_hwid,
            now_unix,
            None,
        );
    }

    let Some(cache_store) = cache else {
        return CustomerVerifyResult::fail(
            VerifyOutcome::UnreachableNoCache,
            VerifyOutcome::UnreachableNoCache.ui_message(),
        );
    };

    let cached = match cache_store.read_verified_raw(pubkey_hex, now_unix) {
        Ok(payload) => payload,
        Err(err) => {
            let (outcome, msg) = map_cache_read_err(err);
            return CustomerVerifyResult::fail(outcome, msg);
        }
    };

    let license = match CustomerLicenseV1::parse_json(&cached.raw_json) {
        Ok(lic) => lic,
        Err(err) => {
            let (outcome, msg) = map_schema_err(err);
            return CustomerVerifyResult::fail(outcome, msg);
        }
    };

    if let Err(err) = cache_store.check_revision(license.revision) {
        return CustomerVerifyResult {
            outcome: VerifyOutcome::RollbackDetected,
            license: None,
            revision: Some(license.revision),
            cached_at: Some(cached.fetched_at),
            message: err.to_string(),
        };
    }

    let grace_hours = grace_override_hours.unwrap_or(license.offline_grace_hours);
    if let Err(err) = check_grace_window(cached.fetched_at, now_unix, grace_hours) {
        let (outcome, msg) = map_cache_read_err(err);
        return CustomerVerifyResult {
            outcome,
            license: None,
            revision: Some(license.revision),
            cached_at: Some(cached.fetched_at),
            message: msg,
        };
    }

    evaluate_customer_license(
        license,
        expected_customer_id,
        server_hwid,
        now_unix,
        Some(cached.fetched_at),
    )
}

/// System-clock wrapper around [`resolve_customer_license_at`].
pub fn resolve_customer_license(
    fetched: Option<(&[u8], &str)>,
    pubkey_hex: &str,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
) -> CustomerVerifyResult {
    resolve_customer_license_at(
        fetched,
        pubkey_hex,
        expected_customer_id,
        server_hwid,
        cache,
        grace_override_hours,
        now_unix(),
    )
}

/// Fetches `registry_url` + `<registry_url>.sig` over HTTPS and resolves the Studio license
/// with deterministic `now_unix`, falling back to `cache` only when the remote host is unreachable.
#[cfg(feature = "fetch")]
pub fn verify_studio_online_at(
    registry_url: &str,
    pubkey_hex: &str,
    license_key: &str,
    hwid: &str,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
    now_unix: u64,
) -> StudioVerifyResult {
    let fetched = fetch_signed(registry_url).ok();
    let fetched_ref = fetched
        .as_ref()
        .map(|(json, sig)| (json.as_slice(), sig.as_str()));
    resolve_studio_license_at(
        fetched_ref,
        pubkey_hex,
        license_key,
        hwid,
        cache,
        grace_override_hours,
        now_unix,
    )
}

/// System-clock wrapper around [`verify_studio_online_at`].
#[cfg(feature = "fetch")]
pub fn verify_studio_online(
    registry_url: &str,
    pubkey_hex: &str,
    license_key: &str,
    hwid: &str,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
) -> StudioVerifyResult {
    verify_studio_online_at(
        registry_url,
        pubkey_hex,
        license_key,
        hwid,
        cache,
        grace_override_hours,
        now_unix(),
    )
}

/// Fetches `license_url` + `<license_url>.sig` over HTTPS and resolves the Customer license
/// with deterministic `now_unix`, falling back to `cache` only when the remote host is unreachable.
#[cfg(feature = "fetch")]
pub fn verify_customer_online_at(
    license_url: &str,
    pubkey_hex: &str,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
    now_unix: u64,
) -> CustomerVerifyResult {
    let fetched = fetch_signed(license_url).ok();
    let fetched_ref = fetched
        .as_ref()
        .map(|(json, sig)| (json.as_slice(), sig.as_str()));
    resolve_customer_license_at(
        fetched_ref,
        pubkey_hex,
        expected_customer_id,
        server_hwid,
        cache,
        grace_override_hours,
        now_unix,
    )
}

/// System-clock wrapper around [`verify_customer_online_at`].
#[cfg(feature = "fetch")]
pub fn verify_customer_online(
    license_url: &str,
    pubkey_hex: &str,
    expected_customer_id: Option<&str>,
    server_hwid: Option<&str>,
    cache: Option<&SignedCache>,
    grace_override_hours: Option<u32>,
) -> CustomerVerifyResult {
    verify_customer_online_at(
        license_url,
        pubkey_hex,
        expected_customer_id,
        server_hwid,
        cache,
        grace_override_hours,
        now_unix(),
    )
}

#[cfg(test)]
mod tests {
    use std::fs;

    use super::*;
    use crate::crypto::{generate_seed_hex, sign_bytes, to_canonical_lf_json};
    use crate::schema::{
        AuthServerProductConfig, CustomerProductsV1, GuardServerProductConfig,
        LauncherProductConfig, WebsiteProductConfig,
    };
    use crate::{DEFAULT_LAUNCHER_GRACE_HOURS, DEFAULT_STUDIO_GRACE_HOURS, SCHEMA_VERSION};

    fn make_studio_doc(
        revision: u64,
        status: LicenseStatus,
        expires_at: u64,
        key: &str,
        hwid: &str,
    ) -> StudioRegistryV1 {
        let salt = "00112233445566778899aabbccddeeff".to_string();
        StudioRegistryV1 {
            schema: SCHEMA_VERSION,
            product: "studio".to_string(),
            revision,
            generated_at: 1_700_000_000,
            offline_grace_hours: DEFAULT_STUDIO_GRACE_HOURS,
            entries: vec![StudioEntry {
                id: "stu-001".to_string(),
                label: "Lead Dev".to_string(),
                status,
                tier: "pro".to_string(),
                key_hash: salted_hash(&salt, key),
                hwid_hash: salted_hash(&salt, hwid),
                salt,
                expires_at,
                features: vec!["full".to_string()],
            }],
        }
    }

    fn make_customer_doc(
        revision: u64,
        status: LicenseStatus,
        expires_at: u64,
        hwids: &[&str],
    ) -> CustomerLicenseV1 {
        let salt = "ffeeddccbbaa99887766554433221100".to_string();
        CustomerLicenseV1 {
            schema: SCHEMA_VERSION,
            customer_id: "rf_alpha".to_string(),
            display_name: "RF Alpha".to_string(),
            status,
            revision,
            generated_at: 1_700_000_000,
            expires_at,
            offline_grace_hours: DEFAULT_LAUNCHER_GRACE_HOURS,
            server_hwid_hashes: hwids.iter().map(|h| salted_hash(&salt, h)).collect(),
            salt,
            products: CustomerProductsV1 {
                launcher: LauncherProductConfig {
                    enabled: true,
                    message: String::new(),
                },
                auth_server: AuthServerProductConfig {
                    enabled: true,
                    max_users: 1000,
                },
                guard_server: GuardServerProductConfig {
                    enabled: true,
                    allowed_mods: vec!["fps_unlock".to_string()],
                },
                website: WebsiteProductConfig { enabled: true },
            },
        }
    }

    #[test]
    fn studio_online_valid_lifetime_and_case_insensitive_normalization() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let doc = make_studio_doc(1, LicenseStatus::Active, 0, "SYN-AB23-CD45-EF67-GH89", "MB-123456");
        let raw = to_canonical_lf_json(&doc).unwrap();
        let sig = sign_bytes(&raw, &seed).unwrap();

        let res = verify_studio_bytes_at(
            &raw,
            &sig,
            &pubkey,
            " syn-ab23-cd45-ef67-gh89 ",
            "mb-123456 ",
            1_900_000_000,
        );
        assert_eq!(res.outcome, VerifyOutcome::Valid);
        assert!(res.is_allowed());
        assert_eq!(res.revision, Some(1));
        assert_eq!(res.entry.as_ref().unwrap().id, "stu-001");
    }

    #[test]
    fn studio_rejects_tampered_json_and_wrong_pubkey() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let (_other_seed, wrong_pubkey) = generate_seed_hex().unwrap();
        let doc = make_studio_doc(1, LicenseStatus::Active, 0, "SYN-AB23-CD45-EF67-GH89", "MB-123456");
        let raw = to_canonical_lf_json(&doc).unwrap();
        let sig = sign_bytes(&raw, &seed).unwrap();

        let tampered = String::from_utf8(raw.clone())
            .unwrap()
            .replace("Lead Dev", "Evil Dev")
            .into_bytes();
        let res_tampered = verify_studio_bytes_at(
            &tampered,
            &sig,
            &pubkey,
            "SYN-AB23-CD45-EF67-GH89",
            "MB-123456",
            1_700_000_100,
        );
        assert_eq!(res_tampered.outcome, VerifyOutcome::SignatureInvalid);
        assert!(!res_tampered.is_allowed());

        let res_wrong_pk = verify_studio_bytes_at(
            &raw,
            &sig,
            &wrong_pubkey,
            "SYN-AB23-CD45-EF67-GH89",
            "MB-123456",
            1_700_000_100,
        );
        assert_eq!(res_wrong_pk.outcome, VerifyOutcome::SignatureInvalid);
        assert!(!res_wrong_pk.is_allowed());
    }

    #[test]
    fn studio_rejects_expired_revoked_suspended_hwid_mismatch_and_invalid_key() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let key = "SYN-AB23-CD45-EF67-GH89";
        let hwid = "MB-123456";

        // Expired
        let doc_exp = make_studio_doc(1, LicenseStatus::Active, 1_700_000_500, key, hwid);
        let raw_exp = to_canonical_lf_json(&doc_exp).unwrap();
        let sig_exp = sign_bytes(&raw_exp, &seed).unwrap();
        assert_eq!(
            verify_studio_bytes_at(&raw_exp, &sig_exp, &pubkey, key, hwid, 1_700_000_501).outcome,
            VerifyOutcome::Expired
        );
        // Exact boundary `now == expires_at` is still valid
        assert_eq!(
            verify_studio_bytes_at(&raw_exp, &sig_exp, &pubkey, key, hwid, 1_700_000_500).outcome,
            VerifyOutcome::Valid
        );

        // Revoked
        let doc_rev = make_studio_doc(2, LicenseStatus::Revoked, 0, key, hwid);
        let raw_rev = to_canonical_lf_json(&doc_rev).unwrap();
        let sig_rev = sign_bytes(&raw_rev, &seed).unwrap();
        assert_eq!(
            verify_studio_bytes_at(&raw_rev, &sig_rev, &pubkey, key, hwid, 1_700_000_100).outcome,
            VerifyOutcome::Revoked
        );

        // Suspended
        let doc_sus = make_studio_doc(3, LicenseStatus::Suspended, 0, key, hwid);
        let raw_sus = to_canonical_lf_json(&doc_sus).unwrap();
        let sig_sus = sign_bytes(&raw_sus, &seed).unwrap();
        assert_eq!(
            verify_studio_bytes_at(&raw_sus, &sig_sus, &pubkey, key, hwid, 1_700_000_100).outcome,
            VerifyOutcome::Suspended
        );

        // HWID mismatch & Invalid key
        let doc_ok = make_studio_doc(4, LicenseStatus::Active, 0, key, hwid);
        let raw_ok = to_canonical_lf_json(&doc_ok).unwrap();
        let sig_ok = sign_bytes(&raw_ok, &seed).unwrap();
        assert_eq!(
            verify_studio_bytes_at(&raw_ok, &sig_ok, &pubkey, key, "OTHER-HWID", 1_700_000_100)
                .outcome,
            VerifyOutcome::HwidMismatch
        );
        assert_eq!(
            verify_studio_bytes_at(
                &raw_ok,
                &sig_ok,
                &pubkey,
                "SYN-ZZZZ-ZZZZ-ZZZZ-ZZZZ",
                hwid,
                1_700_000_100
            )
            .outcome,
            VerifyOutcome::InvalidKey
        );
    }

    #[test]
    fn studio_offline_grace_cache_rollback_tamper_and_revocation_no_fallback() {
        let dir = tempfile::tempdir().unwrap();
        let cache = SignedCache::new(dir.path(), "studio");
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let key = "SYN-AB23-CD45-EF67-GH89";
        let hwid = "MB-123456";

        // No cache + offline => UnreachableNoCache
        let no_cache = resolve_studio_license_at(None, &pubkey, key, hwid, Some(&cache), None, 1_000);
        assert_eq!(no_cache.outcome, VerifyOutcome::UnreachableNoCache);

        // Online fetch rev 5 populates cache
        let doc_v5 = make_studio_doc(5, LicenseStatus::Active, 0, key, hwid);
        let raw_v5 = to_canonical_lf_json(&doc_v5).unwrap();
        let sig_v5 = sign_bytes(&raw_v5, &seed).unwrap();
        let online = resolve_studio_license_at(
            Some((&raw_v5, &sig_v5)),
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_000,
        );
        assert_eq!(online.outcome, VerifyOutcome::Valid);

        // Offline within 72h grace => ValidCached
        let offline_ok = resolve_studio_license_at(
            None,
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_000 + 72 * 3600,
        );
        assert_eq!(offline_ok.outcome, VerifyOutcome::ValidCached);
        assert!(offline_ok.is_allowed());
        assert_eq!(offline_ok.cached_at, Some(1_000_000));

        // Offline past 72h grace => Expired
        let offline_exp = resolve_studio_license_at(
            None,
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_000 + 72 * 3600 + 1,
        );
        assert_eq!(offline_exp.outcome, VerifyOutcome::Expired);
        assert!(!offline_exp.is_allowed());

        // Remote rollback rev 4 < floor 5 => RollbackDetected
        let doc_v4 = make_studio_doc(4, LicenseStatus::Active, 0, key, hwid);
        let raw_v4 = to_canonical_lf_json(&doc_v4).unwrap();
        let sig_v4 = sign_bytes(&raw_v4, &seed).unwrap();
        let rollback = resolve_studio_license_at(
            Some((&raw_v4, &sig_v4)),
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_100,
        );
        assert_eq!(rollback.outcome, VerifyOutcome::RollbackDetected);
        assert!(!rollback.is_allowed());

        // Valid remote revocation (rev 6) MUST NOT fall back to rev 5 cache, and updates cache!
        let doc_v6_revoked = make_studio_doc(6, LicenseStatus::Revoked, 0, key, hwid);
        let raw_v6 = to_canonical_lf_json(&doc_v6_revoked).unwrap();
        let sig_v6 = sign_bytes(&raw_v6, &seed).unwrap();
        let revoked_online = resolve_studio_license_at(
            Some((&raw_v6, &sig_v6)),
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_200,
        );
        assert_eq!(revoked_online.outcome, VerifyOutcome::Revoked);

        // Disconnecting after rev 6 must STILL report Revoked from cache!
        let revoked_offline = resolve_studio_license_at(
            None,
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_300,
        );
        assert_eq!(revoked_offline.outcome, VerifyOutcome::Revoked);

        // Tampering with cached JSON on disk must fail closed with SignatureInvalid
        fs::write(cache.json_path(), &raw_v5).unwrap(); // mismatched with rev 6 sig!
        let tampered_cache = resolve_studio_license_at(
            None,
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_000_400,
        );
        assert_eq!(tampered_cache.outcome, VerifyOutcome::SignatureInvalid);
        assert!(!tampered_cache.is_allowed());
    }

    #[test]
    fn customer_verification_covers_vps_hwid_launcher_cache_and_schema_reject() {
        let dir = tempfile::tempdir().unwrap();
        let cache = SignedCache::new(dir.path(), "customer");
        let (seed, pubkey) = generate_seed_hex().unwrap();

        let doc = make_customer_doc(
            10,
            LicenseStatus::Active,
            2_000_000_000,
            &["VPS-BOARD-01", "VPS-BOARD-02"],
        );
        let raw = to_canonical_lf_json(&doc).unwrap();
        let sig = sign_bytes(&raw, &seed).unwrap();

        // AuthServer / GuardServer with matching HWID
        let ok_vps = resolve_customer_license_at(
            Some((&raw, &sig)),
            &pubkey,
            Some("rf_alpha"),
            Some("vps-board-02"),
            Some(&cache),
            None,
            1_750_000_000,
        );
        assert_eq!(ok_vps.outcome, VerifyOutcome::Valid);
        assert_eq!(ok_vps.license.as_ref().unwrap().products.auth_server.max_users, 1000);

        // Wrong server HWID
        let bad_vps = resolve_customer_license_at(
            Some((&raw, &sig)),
            &pubkey,
            Some("rf_alpha"),
            Some("WRONG-VPS"),
            Some(&cache),
            None,
            1_750_000_000,
        );
        assert_eq!(bad_vps.outcome, VerifyOutcome::HwidMismatch);

        // Launcher (no server HWID required) offline within 24h cache
        let launcher_cached = resolve_customer_license_at(
            None,
            &pubkey,
            Some("rf_alpha"),
            None,
            Some(&cache),
            None,
            1_750_000_000 + 24 * 3600,
        );
        assert_eq!(launcher_cached.outcome, VerifyOutcome::ValidCached);

        // Cached license still enforces `expires_at` even if within grace window!
        let expired_despite_grace = resolve_customer_license_at(
            None,
            &pubkey,
            Some("rf_alpha"),
            None,
            Some(&cache),
            Some(999_999),
            2_000_000_001,
        );
        assert_eq!(expired_despite_grace.outcome, VerifyOutcome::Expired);

        // Unsupported schema version (`schema: 2`)
        let v2_raw = br#"{"schema":2,"customer_id":"rf_alpha","display_name":"A","status":"active","revision":11,"generated_at":1,"salt":"aa"}"#;
        let v2_sig = sign_bytes(v2_raw, &seed).unwrap();
        let bad_schema = verify_customer_bytes_at(
            v2_raw,
            &v2_sig,
            &pubkey,
            Some("rf_alpha"),
            None,
            1_750_000_000,
        );
        assert_eq!(bad_schema.outcome, VerifyOutcome::SchemaUnsupported);
    }

    #[cfg(feature = "fetch")]
    #[test]
    fn online_end_to_end_fetch_and_offline_fallback() {
        use std::io::{Read, Write};
        use std::net::TcpListener;

        let dir = tempfile::tempdir().unwrap();
        let cache = SignedCache::new(dir.path(), "e2e");
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let key = "SYN-AB23-CD45-EF67-GH89";
        let hwid = "MB-E2E-01";

        let doc = make_studio_doc(1, LicenseStatus::Active, 0, key, hwid);
        let raw = to_canonical_lf_json(&doc).unwrap();
        let sig = format!("{}\n", sign_bytes(&raw, &seed).unwrap()).into_bytes();

        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        let raw_clone = raw.clone();
        let sig_clone = sig.clone();
        std::thread::spawn(move || {
            for _ in 0..2 {
                let Ok((mut stream, _)) = listener.accept() else {
                    return;
                };
                let mut req = Vec::new();
                let mut buf = [0u8; 1024];
                while !req.windows(4).any(|w| w == b"\r\n\r\n") && req.len() < 8192 {
                    match stream.read(&mut buf) {
                        Ok(0) | Err(_) => break,
                        Ok(n) => req.extend_from_slice(&buf[..n]),
                    }
                }
                let head = String::from_utf8_lossy(&req);
                let path = head.split_whitespace().nth(1).unwrap_or("/");
                let body = if path == "/v1/studio/licenses.json" {
                    &raw_clone
                } else {
                    &sig_clone
                };
                let _ = write!(
                    stream,
                    "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    body.len()
                );
                let _ = stream.write_all(body);
            }
        });

        let url = format!("{base}/v1/studio/licenses.json");
        let online = verify_studio_online_at(&url, &pubkey, key, hwid, Some(&cache), None, 1_800_000_000);
        assert_eq!(online.outcome, VerifyOutcome::Valid);

        // Server is now closed -> offline fallback serves ValidCached
        let offline = verify_studio_online_at(
            &url,
            &pubkey,
            key,
            hwid,
            Some(&cache),
            None,
            1_800_000_000 + 3600,
        );
        assert_eq!(offline.outcome, VerifyOutcome::ValidCached);
    }
}
