//! `SynaptixLicense v1` verification, VPS HWID binding, signed 72h offline grace cache,
//! `max_users` clamping, 14-day expiry warnings, and 6-hour background refresh for
//! `SynaptixAuthServer`.
//!
//! Security invariants:
//! - Only the official Ed25519 verifying key (`SYNAPTIX_LICENSE_PUBKEY_HEX`) is embedded.
//! - Raw VPS HWID is NEVER logged or exposed in API responses; only `masked_hwid` is emitted.
//! - Release builds enforce HTTPS-only license URLs via `synaptix_license_core::url_allowed`.
//! - Fails closed on missing/invalid config, bad signature, revocation, suspension, expiry,
//!   HWID mismatch, tampered cache, revision rollback, or `products.auth_server.enabled == false`.

use std::fmt;
use std::sync::Arc;
use std::time::Duration;

use auth_config::LicenseConfig;
use parking_lot::RwLock;
use serde::{Deserialize, Serialize};
use synaptix_license_core::{
    default_customer_license_url, is_valid_customer_id, now_unix, resolve_customer_license_at,
    verify_customer_online, verify_customer_online_at, CustomerVerifyResult, VerifyOutcome,
};

pub use synaptix_license_core::{
    get_canonical_hwid, mask_hwid, url_allowed, SignedCache, DEFAULT_SERVER_GRACE_HOURS,
    MAX_AUTH_SERVER_USERS,
};

use crate::engine::AuthEngine;

/// Official embedded `SynaptixLicense v1` Ed25519 verifying public key (64 lowercase hex).
pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

/// Signed cache filename stem inside `[license].cache_dir`.
pub const LICENSE_CACHE_STEM: &str = "auth-server-license";

/// 14-day expiry warning threshold in seconds (`14 * 86_400`).
pub const EXPIRY_WARNING_WINDOW_SECS: u64 = 14 * 86_400;

/// Offline grace window for VPS servers (72 hours).
pub const SERVER_OFFLINE_GRACE_HOURS: u32 = DEFAULT_SERVER_GRACE_HOURS;

/// Hard RF Online AoP 4.15 protocol ceiling for `max_users` (`0x9E4 = 2532`).
pub const HARD_MAX_AUTH_USERS: u32 = MAX_AUTH_SERVER_USERS;

/// Runtime license status snapshot exposed by `GET /api/v1/license/status` and consumed
/// by `AuthEngine` login gates and world `max_users` enforcement.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LicenseSnapshot {
    pub allowed: bool,
    pub outcome: String,
    pub customer_id: Option<String>,
    pub display_name: Option<String>,
    pub effective_max_users: u32,
    pub expires_at: u64,
    pub expiry_warning: bool,
    pub days_remaining: Option<u64>,
    pub grace_cached: bool,
    pub masked_hwid: String,
    pub last_checked_at: u64,
    pub message: String,
}

/// Shared runtime license state attached to [`AuthEngine`].
///
/// Implements `Debug` manually to guarantee `raw_hwid` can never be printed in logs.
pub struct AuthLicenseState {
    raw_hwid: String,
    masked_hwid: String,
    mock_bypass: bool,
    snapshot: RwLock<LicenseSnapshot>,
}

impl fmt::Debug for AuthLicenseState {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("AuthLicenseState")
            .field("masked_hwid", &self.masked_hwid)
            .field("mock_bypass", &self.mock_bypass)
            .field("snapshot", &*self.snapshot.read())
            .finish()
    }
}

impl AuthLicenseState {
    /// Creates runtime license state from an initial verified [`LicenseSnapshot`].
    pub fn from_snapshot(raw_hwid: String, snapshot: LicenseSnapshot) -> Self {
        let masked_hwid = mask_hwid(&raw_hwid);
        Self {
            raw_hwid,
            masked_hwid,
            mock_bypass: false,
            snapshot: RwLock::new(snapshot),
        }
    }

    /// Creates an allowed `--mock-db` bypass license state using the given host HWID.
    pub fn mock_bypass(raw_hwid: String) -> Self {
        let masked_hwid = mask_hwid(&raw_hwid);
        let snapshot = LicenseSnapshot {
            allowed: true,
            outcome: "mock_bypass".to_string(),
            customer_id: None,
            display_name: Some("Development / Mock Mode".to_string()),
            effective_max_users: HARD_MAX_AUTH_USERS,
            expires_at: 0,
            expiry_warning: false,
            days_remaining: None,
            grace_cached: false,
            masked_hwid: masked_hwid.clone(),
            last_checked_at: now_unix(),
            message: "License verification bypassed (--mock-db / test mode).".to_string(),
        };
        Self {
            raw_hwid,
            masked_hwid,
            mock_bypass: true,
            snapshot: RwLock::new(snapshot),
        }
    }

    /// Creates a fast, deterministic allowed license state for unit/integration tests.
    pub fn dev_allowed() -> Self {
        Self::mock_bypass("DEV-TEST-HWID-000000".to_string())
    }

    /// Returns a cloned snapshot of the current license status.
    pub fn snapshot(&self) -> LicenseSnapshot {
        self.snapshot.read().clone()
    }

    /// Returns `true` when client logins are currently permitted by the license.
    pub fn is_allowed(&self) -> bool {
        self.snapshot.read().allowed
    }

    /// Returns the effective licensed user cap (`0` when blocked, `1..=2532` when allowed).
    pub fn effective_max_users(&self) -> u32 {
        self.snapshot.read().effective_max_users
    }

    /// Returns `true` when running under explicit `--mock-db` / dev test bypass.
    pub fn is_mock_bypass(&self) -> bool {
        self.mock_bypass
    }

    /// Returns the masked HWID safe for logs and UI display.
    pub fn masked_hwid(&self) -> &str {
        &self.masked_hwid
    }

    /// Returns the raw canonical HWID for cryptographic salted-hash comparison ONLY.
    /// Callers MUST NEVER log, trace, audit, or serialize this value.
    pub(crate) fn raw_hwid(&self) -> &str {
        &self.raw_hwid
    }

    /// Atomically replaces the active snapshot and returns the previous snapshot.
    pub fn update(&self, next: LicenseSnapshot) -> LicenseSnapshot {
        let mut guard = self.snapshot.write();
        std::mem::replace(&mut *guard, next)
    }
}

/// Clamps `license.products.auth_server.max_users` into `1..=MAX_AUTH_SERVER_USERS` (`1..=2532`).
#[inline]
pub fn clamp_license_max_users(raw_max_users: u32) -> u32 {
    raw_max_users.clamp(1, HARD_MAX_AUTH_USERS)
}

/// Computes `(expiry_warning, days_remaining)` for a license `expires_at` (`0` = lifetime).
///
/// - `expiry_warning` is `true` iff `expires_at > 0 && expires_at > now_unix && (expires_at - now_unix) <= 14 * 86_400`.
/// - `days_remaining` is `None` for lifetime (`expires_at == 0`), `Some(0)` if already expired,
///   or `Some(ceil((expires_at - now_unix) / 86_400))` while active.
#[inline]
pub fn compute_expiry_info(expires_at: u64, now_unix: u64) -> (bool, Option<u64>) {
    if expires_at == 0 {
        return (false, None);
    }
    if expires_at <= now_unix {
        return (false, Some(0));
    }
    let remaining_secs = expires_at - now_unix;
    let warning = remaining_secs <= EXPIRY_WARNING_WINDOW_SECS;
    let days = remaining_secs.div_ceil(86_400);
    (warning, Some(days))
}

/// Validates `[license]` configuration and resolves the target license URL.
///
/// Enforces `is_valid_customer_id` and `synaptix_license_core::url_allowed` (HTTPS-only in
/// release builds; loopback HTTP permitted strictly in debug/test builds).
pub fn resolve_license_url(cfg: &LicenseConfig) -> Result<String, String> {
    let customer_id = cfg.trimmed_customer_id();
    if customer_id.is_empty() {
        return Err("Missing [license].customer_id in authserver.toml.".to_string());
    }
    if !is_valid_customer_id(customer_id) {
        return Err(format!(
            "Invalid [license].customer_id '{customer_id}': must be 1..=64 ASCII lowercase alphanumeric, '-' or '_' characters."
        ));
    }
    let url = match cfg.trimmed_endpoint_url() {
        Some(custom) => custom.to_string(),
        None => default_customer_license_url(customer_id),
    };
    if !url_allowed(&url) {
        return Err(format!(
            "Disallowed [license].endpoint_url '{url}': HTTPS is required in release builds."
        ));
    }
    Ok(url)
}

fn invalid_config_snapshot(
    customer_id: &str,
    hwid: &str,
    now_unix: u64,
    message: String,
) -> LicenseSnapshot {
    LicenseSnapshot {
        allowed: false,
        outcome: "invalid_config".to_string(),
        customer_id: (!customer_id.is_empty()).then(|| customer_id.to_string()),
        display_name: None,
        effective_max_users: 0,
        expires_at: 0,
        expiry_warning: false,
        days_remaining: None,
        grace_cached: false,
        masked_hwid: mask_hwid(hwid),
        last_checked_at: now_unix,
        message,
    }
}

/// Maps a [`CustomerVerifyResult`] into a [`LicenseSnapshot`], enforcing BOTH
/// `res.is_allowed()` AND `lic.products.auth_server.enabled`.
pub fn snapshot_from_verify_result(
    res: CustomerVerifyResult,
    expected_customer_id: &str,
    hwid: &str,
    now_unix: u64,
) -> LicenseSnapshot {
    let masked_hwid = mask_hwid(hwid);
    let (customer_id, display_name, expires_at, product_enabled, raw_max_users) = match &res.license
    {
        Some(lic) => (
            Some(lic.customer_id.clone()),
            Some(lic.display_name.clone()),
            lic.expires_at,
            lic.products.auth_server.enabled,
            lic.products.auth_server.max_users,
        ),
        None => (
            (!expected_customer_id.is_empty()).then(|| expected_customer_id.to_string()),
            None,
            0,
            false,
            0,
        ),
    };

    let (expiry_warning, days_remaining) = compute_expiry_info(expires_at, now_unix);

    if res.is_allowed() {
        if !product_enabled {
            return LicenseSnapshot {
                allowed: false,
                outcome: "product_disabled".to_string(),
                customer_id,
                display_name,
                effective_max_users: 0,
                expires_at,
                expiry_warning: false,
                days_remaining,
                grace_cached: false,
                masked_hwid,
                last_checked_at: now_unix,
                message: "AuthServer product is not enabled on this license.".to_string(),
            };
        }

        let grace_cached = res.outcome == VerifyOutcome::ValidCached;
        let outcome = if grace_cached {
            "valid_cached"
        } else {
            "valid_online"
        };

        return LicenseSnapshot {
            allowed: true,
            outcome: outcome.to_string(),
            customer_id,
            display_name,
            effective_max_users: clamp_license_max_users(raw_max_users),
            expires_at,
            expiry_warning,
            days_remaining,
            grace_cached,
            masked_hwid,
            last_checked_at: now_unix,
            message: res.message,
        };
    }

    let outcome = match res.outcome {
        VerifyOutcome::Valid => "valid_online",
        VerifyOutcome::ValidCached => "valid_cached",
        VerifyOutcome::Expired => "expired",
        VerifyOutcome::Revoked => "revoked",
        VerifyOutcome::Suspended => "suspended",
        VerifyOutcome::HwidMismatch => "hwid_mismatch",
        VerifyOutcome::InvalidKey => "invalid_key",
        VerifyOutcome::SignatureInvalid => "signature_invalid",
        VerifyOutcome::RollbackDetected => "rollback_detected",
        VerifyOutcome::SchemaUnsupported => "schema_unsupported",
        VerifyOutcome::UnreachableNoCache => "unreachable_no_cache",
    };

    LicenseSnapshot {
        allowed: false,
        outcome: outcome.to_string(),
        customer_id,
        display_name,
        effective_max_users: 0,
        expires_at,
        expiry_warning: false,
        days_remaining,
        grace_cached: false,
        masked_hwid,
        last_checked_at: now_unix,
        message: res.message,
    }
}

/// Production online license check using the embedded official public key, VPS HWID,
/// signed 72-hour offline grace cache, and system wall clock.
///
/// Blocking I/O: call from `tokio::task::spawn_blocking`.
pub fn verify_license_online(cfg: &LicenseConfig, hwid: &str) -> LicenseSnapshot {
    let checked_at = now_unix();
    let customer_id = cfg.trimmed_customer_id();
    let url = match resolve_license_url(cfg) {
        Ok(u) => u,
        Err(msg) => return invalid_config_snapshot(customer_id, hwid, checked_at, msg),
    };
    let cache = SignedCache::new(cfg.trimmed_cache_dir(), LICENSE_CACHE_STEM);
    let res = verify_customer_online(
        &url,
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        Some(customer_id),
        Some(hwid),
        Some(&cache),
        Some(SERVER_OFFLINE_GRACE_HOURS),
    );
    snapshot_from_verify_result(res, customer_id, hwid, checked_at)
}

/// Deterministic online/cached license verification helper for tests and simulations.
pub fn verify_at(
    cfg: &LicenseConfig,
    pubkey_hex: &str,
    hwid: &str,
    now_unix: u64,
) -> LicenseSnapshot {
    let customer_id = cfg.trimmed_customer_id();
    let url = match resolve_license_url(cfg) {
        Ok(u) => u,
        Err(msg) => return invalid_config_snapshot(customer_id, hwid, now_unix, msg),
    };
    let cache = SignedCache::new(cfg.trimmed_cache_dir(), LICENSE_CACHE_STEM);
    let res = verify_customer_online_at(
        &url,
        pubkey_hex,
        Some(customer_id),
        Some(hwid),
        Some(&cache),
        Some(SERVER_OFFLINE_GRACE_HOURS),
        now_unix,
    );
    snapshot_from_verify_result(res, customer_id, hwid, now_unix)
}

/// Deterministic in-memory / signed-cache license resolution helper for unit tests.
pub fn resolve_at(
    fetched: Option<(&[u8], &str)>,
    customer_id: &str,
    pubkey_hex: &str,
    hwid: &str,
    cache: Option<&SignedCache>,
    now_unix: u64,
) -> LicenseSnapshot {
    if customer_id.trim().is_empty() || !is_valid_customer_id(customer_id.trim()) {
        return invalid_config_snapshot(
            customer_id.trim(),
            hwid,
            now_unix,
            "Invalid or missing customer_id.".to_string(),
        );
    }
    let res = resolve_customer_license_at(
        fetched,
        pubkey_hex,
        Some(customer_id.trim()),
        Some(hwid),
        cache,
        Some(SERVER_OFFLINE_GRACE_HOURS),
        now_unix,
    );
    snapshot_from_verify_result(res, customer_id.trim(), hwid, now_unix)
}

/// Executes a single deterministic license refresh against `engine`'s configured `[license]`
/// endpoint/cache, updates `AuthLicenseState`, and re-clamps all world `max_users`.
pub async fn refresh_license_once_at(
    engine: &Arc<AuthEngine>,
    pubkey_hex: &str,
    now_unix: u64,
) -> LicenseSnapshot {
    let lic_cfg = engine.config.read().license.clone();
    let hwid = engine.license.raw_hwid().to_owned();
    let pk = pubkey_hex.to_owned();
    let snap = tokio::task::spawn_blocking(move || verify_at(&lic_cfg, &pk, &hwid, now_unix))
        .await
        .unwrap_or_else(|e| LicenseSnapshot {
            allowed: false,
            outcome: "unreachable_no_cache".to_string(),
            customer_id: (!engine.config.read().license.trimmed_customer_id().is_empty())
                .then(|| engine.config.read().license.trimmed_customer_id().to_string()),
            display_name: None,
            effective_max_users: 0,
            expires_at: 0,
            expiry_warning: false,
            days_remaining: None,
            grace_cached: false,
            masked_hwid: engine.license.masked_hwid().to_string(),
            last_checked_at: now_unix,
            message: format!("License refresh worker failed: {e}"),
        });
    engine.apply_license_snapshot(snap.clone());
    snap
}

/// Spawns the periodic background license refresh task (default every 6 hours / `21_600s`,
/// configurable via `[license].refresh_interval_secs`, clamped `>= 60s`).
pub fn spawn_license_refresher(engine: Arc<AuthEngine>) -> tokio::task::JoinHandle<()> {
    tokio::spawn(async move {
        if engine.license.is_mock_bypass()
            && engine.config.read().license.trimmed_customer_id().is_empty()
        {
            tracing::info!(
                masked_hwid = %engine.license.masked_hwid(),
                "Skipping periodic license refresh in --mock-db bypass mode"
            );
            return;
        }

        let interval_secs = engine.config.read().license.effective_refresh_interval_secs();
        tracing::info!(
            interval_secs,
            masked_hwid = %engine.license.masked_hwid(),
            "Background license refresher started"
        );

        let mut ticker = tokio::time::interval(Duration::from_secs(interval_secs));
        ticker.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
        // First tick fires immediately; startup already verified the license.
        ticker.tick().await;

        loop {
            ticker.tick().await;
            let lic_cfg = engine.config.read().license.clone();
            let hwid = engine.license.raw_hwid().to_owned();
            let masked = engine.license.masked_hwid().to_owned();

            match tokio::task::spawn_blocking(move || verify_license_online(&lic_cfg, &hwid)).await {
                Ok(snap) => {
                    engine.apply_license_snapshot(snap);
                }
                Err(e) => {
                    tracing::error!(
                        masked_hwid = %masked,
                        "Background license refresh task panicked or cancelled: {e}"
                    );
                }
            }
        }
    })
}

#[cfg(test)]
mod tests {
    use std::fs;
    use std::io::{Read, Write};
    use std::net::TcpListener;
    use std::sync::atomic::{AtomicUsize, Ordering};

    use synaptix_license_core::{
        generate_seed_hex, salted_hash, sign_bytes, to_canonical_lf_json, AuthServerProductConfig,
        CustomerLicenseV1, CustomerProductsV1, GuardServerProductConfig, LauncherProductConfig,
        LicenseStatus, WebsiteProductConfig, SCHEMA_VERSION,
    };

    use super::*;

    static CACHE_SEQ: AtomicUsize = AtomicUsize::new(1);

    fn temp_cache_dir(label: &str) -> std::path::PathBuf {
        let dir = std::env::temp_dir().join(format!(
            "synaptix_auth_lic_{label}_{}_{}",
            std::process::id(),
            CACHE_SEQ.fetch_add(1, Ordering::Relaxed)
        ));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn build_customer_license(
        customer_id: &str,
        revision: u64,
        status: LicenseStatus,
        expires_at: u64,
        hwids: &[&str],
        auth_enabled: bool,
        max_users: u32,
    ) -> CustomerLicenseV1 {
        let salt = "a1b2c3d4e5f60718293a4b5c6d7e8f90".to_string();
        CustomerLicenseV1 {
            schema: SCHEMA_VERSION,
            customer_id: customer_id.to_string(),
            display_name: "RF Novus VPS".to_string(),
            status,
            revision,
            generated_at: 1_750_000_000,
            expires_at,
            offline_grace_hours: 24,
            server_hwid_hashes: hwids.iter().map(|h| salted_hash(&salt, h)).collect(),
            salt,
            products: CustomerProductsV1 {
                launcher: LauncherProductConfig {
                    enabled: true,
                    message: String::new(),
                },
                auth_server: AuthServerProductConfig {
                    enabled: auth_enabled,
                    max_users,
                },
                guard_server: GuardServerProductConfig {
                    enabled: true,
                    allowed_mods: vec![],
                },
                website: WebsiteProductConfig { enabled: true },
            },
        }
    }

    fn sign_doc(doc: &CustomerLicenseV1, seed_hex: &str) -> (Vec<u8>, String) {
        let raw = to_canonical_lf_json(doc).unwrap();
        let sig = sign_bytes(&raw, seed_hex).unwrap();
        (raw, sig)
    }

    fn spawn_http_license_server(raw_json: Vec<u8>, sig_hex: String, requests: usize) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let sig_bytes = format!("{sig_hex}\n").into_bytes();
        std::thread::spawn(move || {
            for _ in 0..requests {
                let Ok((mut stream, _)) = listener.accept() else {
                    return;
                };
                let mut raw = Vec::new();
                let mut buf = [0u8; 1024];
                while !raw.windows(4).any(|w| w == b"\r\n\r\n") && raw.len() < 16 * 1024 {
                    match stream.read(&mut buf) {
                        Ok(0) | Err(_) => break,
                        Ok(n) => raw.extend_from_slice(&buf[..n]),
                    }
                }
                let head = String::from_utf8_lossy(&raw).into_owned();
                let path = head.split_whitespace().nth(1).unwrap_or("/");
                let (status, body) = if path.ends_with(".sig") {
                    ("200 OK", sig_bytes.as_slice())
                } else if path.ends_with(".json") {
                    ("200 OK", raw_json.as_slice())
                } else {
                    ("404 Not Found", &[][..])
                };
                let _ = write!(
                    stream,
                    "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    body.len()
                );
                let _ = stream.write_all(body);
            }
        });
        format!("http://127.0.0.1:{}/v1/customers/rf_novus.json", addr.port())
    }

    // Scenario (1): Valid active license (`allowed = true`, `valid_online`)
    #[test]
    fn valid_active_license_online_succeeds_and_masks_hwid() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let hwid = "VPS-BOARD-99887766";
        let now = 1_760_000_000;
        let doc = build_customer_license("rf_novus", 1, LicenseStatus::Active, 0, &[hwid], true, 1200);
        let (raw, sig) = sign_doc(&doc, &seed);
        let url = spawn_http_license_server(raw, sig, 2);
        let cache_dir = temp_cache_dir("valid_online");

        let cfg = LicenseConfig {
            customer_id: "rf_novus".into(),
            cache_dir: cache_dir.to_string_lossy().into_owned(),
            endpoint_url: Some(url),
            refresh_interval_secs: 21_600,
        };

        let snap = verify_at(&cfg, &pubkey, hwid, now);
        assert!(snap.allowed);
        assert_eq!(snap.outcome, "valid_online");
        assert_eq!(snap.customer_id.as_deref(), Some("rf_novus"));
        assert_eq!(snap.display_name.as_deref(), Some("RF Novus VPS"));
        assert_eq!(snap.effective_max_users, 1200);
        assert!(!snap.grace_cached);
        assert!(!snap.expiry_warning);
        assert_eq!(snap.days_remaining, None);
        assert_eq!(snap.masked_hwid, mask_hwid(hwid));
        assert!(!snap.masked_hwid.contains("VPS-BOARD"));

        // Ensure Debug formatting of AuthLicenseState never leaks raw HWID.
        let state = AuthLicenseState::from_snapshot(hwid.to_string(), snap);
        let dbg = format!("{state:?}");
        assert!(!dbg.contains(hwid), "raw HWID must never appear in Debug output");
        assert!(dbg.contains(&mask_hwid(hwid)));

        let _ = fs::remove_dir_all(&cache_dir);
    }

    // Scenario (2): revoked, suspended, expired, hwid_mismatch, auth_server.enabled = false fail-closed
    #[test]
    fn fail_closed_on_revoked_suspended_expired_hwid_mismatch_and_product_disabled() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let hwid = "VPS-BOARD-11223344";
        let now = 1_760_000_000;

        let cases = [
            (
                build_customer_license("rf_novus", 1, LicenseStatus::Revoked, 0, &[hwid], true, 1000),
                "revoked",
            ),
            (
                build_customer_license("rf_novus", 1, LicenseStatus::Suspended, 0, &[hwid], true, 1000),
                "suspended",
            ),
            (
                build_customer_license("rf_novus", 1, LicenseStatus::Active, now - 1, &[hwid], true, 1000),
                "expired",
            ),
            (
                build_customer_license("rf_novus", 1, LicenseStatus::Active, 0, &["OTHER-VPS-999999"], true, 1000),
                "hwid_mismatch",
            ),
            (
                build_customer_license("rf_novus", 1, LicenseStatus::Active, 0, &[hwid], false, 1000),
                "product_disabled",
            ),
        ];

        for (doc, expected_outcome) in cases {
            let (raw, sig) = sign_doc(&doc, &seed);
            let snap = resolve_at(Some((&raw, &sig)), "rf_novus", &pubkey, hwid, None, now);
            assert!(!snap.allowed, "outcome {expected_outcome} must fail closed");
            assert_eq!(snap.outcome, expected_outcome);
            assert_eq!(snap.effective_max_users, 0);
        }

        // Empty customer_id and disallowed non-HTTPS external URL also fail closed.
        let bad_cfg_empty = LicenseConfig::default();
        let snap_empty = verify_at(&bad_cfg_empty, &pubkey, hwid, now);
        assert!(!snap_empty.allowed);
        assert_eq!(snap_empty.outcome, "invalid_config");

        let bad_cfg_url = LicenseConfig {
            customer_id: "rf_novus".into(),
            endpoint_url: Some("http://example.com/rf_novus.json".into()),
            ..LicenseConfig::default()
        };
        let snap_url = verify_at(&bad_cfg_url, &pubkey, hwid, now);
        assert!(!snap_url.allowed);
        assert_eq!(snap_url.outcome, "invalid_config");
    }

    // Scenario (4): max_users clamping (`500` -> `500`, `5000` -> `2532`, `0` -> `1`)
    #[test]
    fn license_max_users_clamps_to_1_through_2532() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let hwid = "VPS-CLAMP-0001";
        let now = 1_760_000_000;

        for (raw_cap, expected_cap) in [(500, 500), (5000, 2532), (0, 1), (2532, 2532)] {
            let doc = build_customer_license("rf_novus", 1, LicenseStatus::Active, 0, &[hwid], true, raw_cap);
            let (raw, sig) = sign_doc(&doc, &seed);
            let snap = resolve_at(Some((&raw, &sig)), "rf_novus", &pubkey, hwid, None, now);
            assert!(snap.allowed);
            assert_eq!(snap.effective_max_users, expected_cap);
        }
    }

    // Scenario (5): 72h offline ValidCached & >72h grace expiry fail-closed
    #[test]
    fn offline_72h_grace_cache_allows_within_window_and_fails_after_72h() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let hwid = "VPS-GRACE-72H001";
        let t0 = 1_760_000_000;
        let cache_dir = temp_cache_dir("grace_72h");
        let cache = SignedCache::new(&cache_dir, LICENSE_CACHE_STEM);

        let doc = build_customer_license("rf_novus", 3, LicenseStatus::Active, 0, &[hwid], true, 800);
        let (raw, sig) = sign_doc(&doc, &seed);

        // Online fetch populates signed cache at t0.
        let online = resolve_at(Some((&raw, &sig)), "rf_novus", &pubkey, hwid, Some(&cache), t0);
        assert!(online.allowed);
        assert_eq!(online.outcome, "valid_online");
        assert!(!online.grace_cached);

        // Offline at exactly 72h -> allowed via ValidCached (despite doc.offline_grace_hours=24, server uses 72h).
        let cached_ok = resolve_at(
            None,
            "rf_novus",
            &pubkey,
            hwid,
            Some(&cache),
            t0 + 72 * 3600,
        );
        assert!(cached_ok.allowed);
        assert_eq!(cached_ok.outcome, "valid_cached");
        assert!(cached_ok.grace_cached);
        assert_eq!(cached_ok.effective_max_users, 800);

        // Offline at 72h + 1s -> fails closed!
        let cached_expired = resolve_at(
            None,
            "rf_novus",
            &pubkey,
            hwid,
            Some(&cache),
            t0 + 72 * 3600 + 1,
        );
        assert!(!cached_expired.allowed);
        assert_eq!(cached_expired.outcome, "expired");
        assert!(!cached_expired.grace_cached);
        assert_eq!(cached_expired.effective_max_users, 0);

        let _ = fs::remove_dir_all(&cache_dir);
    }

    // Scenario (6): tampered cache & revision rollback fail-closed
    #[test]
    fn tampered_cache_and_revision_rollback_fail_closed() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let hwid = "VPS-TAMPER-0001";
        let t0 = 1_760_000_000;
        let cache_dir = temp_cache_dir("tamper_rollback");
        let cache = SignedCache::new(&cache_dir, LICENSE_CACHE_STEM);

        let rev5 = build_customer_license("rf_novus", 5, LicenseStatus::Active, 0, &[hwid], true, 1000);
        let (raw5, sig5) = sign_doc(&rev5, &seed);
        let ok5 = resolve_at(Some((&raw5, &sig5)), "rf_novus", &pubkey, hwid, Some(&cache), t0);
        assert!(ok5.allowed);

        // Revision rollback (rev 4 < floor 5) must fail closed even if validly signed!
        let rev4 = build_customer_license("rf_novus", 4, LicenseStatus::Active, 0, &[hwid], true, 1000);
        let (raw4, sig4) = sign_doc(&rev4, &seed);
        let rollback = resolve_at(
            Some((&raw4, &sig4)),
            "rf_novus",
            &pubkey,
            hwid,
            Some(&cache),
            t0 + 60,
        );
        assert!(!rollback.allowed);
        assert_eq!(rollback.outcome, "rollback_detected");
        assert_eq!(rollback.effective_max_users, 0);

        // Tamper with cached JSON on disk -> offline read must fail closed with signature_invalid!
        let mut tampered = fs::read(cache.json_path()).unwrap();
        tampered.push(b' ');
        fs::write(cache.json_path(), tampered).unwrap();

        let tampered_res = resolve_at(None, "rf_novus", &pubkey, hwid, Some(&cache), t0 + 120);
        assert!(!tampered_res.allowed);
        assert_eq!(tampered_res.outcome, "signature_invalid");
        assert_eq!(tampered_res.effective_max_users, 0);

        let _ = fs::remove_dir_all(&cache_dir);
    }

    // Scenario (7): 14-day expiry_warning boundary
    #[test]
    fn expiry_warning_14_day_boundary_cases() {
        let now = 1_760_000_000;
        let fourteen_days = 14 * 86_400;

        // Exactly 14 days remaining -> warning = true, days = Some(14)
        assert_eq!(compute_expiry_info(now + fourteen_days, now), (true, Some(14)));
        // 14 days + 1 second remaining -> warning = false, days = Some(15)
        assert_eq!(
            compute_expiry_info(now + fourteen_days + 1, now),
            (false, Some(15))
        );
        // 1 second remaining -> warning = true, days = Some(1)
        assert_eq!(compute_expiry_info(now + 1, now), (true, Some(1)));
        // Lifetime (0) -> warning = false, days = None
        assert_eq!(compute_expiry_info(0, now), (false, None));
        // Already expired (<= now) -> warning = false, days = Some(0)
        assert_eq!(compute_expiry_info(now, now), (false, Some(0)));
        assert_eq!(compute_expiry_info(now - 3600, now), (false, Some(0)));
    }
}
