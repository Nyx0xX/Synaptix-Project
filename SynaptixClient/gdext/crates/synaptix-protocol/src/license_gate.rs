//! Offline `SynaptixLicense v1` cryptographic gate for `ReforgedFaithOnline.exe`.
//!
//! Governance & Security Invariants (`contracts/licensing/schema-and-crypto.md`,
//! `product-integration-matrix.md`, and `SynaptixLauncher/crates/synaptix-core/src/license/`):
//! - Consumes `synaptix-license-core` with `default-features = false` so the game client
//!   performs **ZERO outbound HTTP** (`ureq` is completely compiled out).
//! - Embeds ONLY the official 32-byte Ed25519 verifying public key from `SynaptixLicense/license_pubkey.hex`
//!   (raw SHA-256 fingerprint prefix `58aa000a9e0e64b1`).
//! - Aligns 1:1 with `SynaptixLauncher`'s `SignedCache` layout (`LICENSE_CACHE_STEM = "launcher-license"`
//!   inside `%LOCALAPPDATA%\SynaptixLauncher\license` or `<exe_dir>\Synaptix\Launcher\license`,
//!   `DEFAULT_LAUNCHER_GRACE_HOURS = 24`, monotonic revision floor, NTFS reparse-point rejection).

use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};
use synaptix_license_core::{
    is_valid_customer_id, now_unix, resolve_customer_license_at, verify_customer_bytes_at,
    CustomerVerifyResult, SignedCache, VerifyOutcome, DEFAULT_LAUNCHER_GRACE_HOURS,
};

/// Official 32-byte Ed25519 verifying key (`SynaptixLicense/license_pubkey.hex`, SHA-256 `58aa000a9e0e64b1...`).
pub const OFFICIAL_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

/// Exact `SignedCache` file stem written by `SynaptixLauncher` (`launcher-license.{json,sig,meta,rev}`).
pub const LAUNCHER_LICENSE_CACHE_STEM: &str = "launcher-license";

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ClientLicenseStatus {
    pub allowed: bool,
    pub outcome: VerifyOutcome,
    pub outcome_slug: String,
    pub customer_id: Option<String>,
    pub revision: Option<u64>,
    pub message: String,
}

fn outcome_to_slug(outcome: VerifyOutcome) -> &'static str {
    match outcome {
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
    }
}

impl From<CustomerVerifyResult> for ClientLicenseStatus {
    fn from(res: CustomerVerifyResult) -> Self {
        let launcher_enabled = res
            .license
            .as_ref()
            .map(|lic| lic.products.launcher.enabled)
            .unwrap_or(false);
        let allowed = res.is_allowed() && launcher_enabled;
        let slug = if res.is_allowed() && !launcher_enabled {
            "launcher_disabled".to_string()
        } else {
            outcome_to_slug(res.outcome).to_string()
        };
        let customer_id = res.license.as_ref().map(|l| l.customer_id.clone());
        let message = if res.is_allowed() && !allowed {
            "Customer license is valid, but launcher/client product entitlement is disabled.".to_string()
        } else {
            res.message
        };
        Self {
            allowed,
            outcome: res.outcome,
            outcome_slug: slug,
            customer_id,
            revision: res.revision,
            message,
        }
    }
}

fn is_reparse_point(path: &Path) -> bool {
    match std::fs::symlink_metadata(path) {
        Ok(meta) => {
            if meta.file_type().is_symlink() {
                return true;
            }
            #[cfg(windows)]
            {
                use std::os::windows::fs::MetadataExt;
                const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0400;
                (meta.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT) != 0
            }
            #[cfg(not(windows))]
            {
                false
            }
        }
        Err(_) => false,
    }
}

/// Discovers candidate `SynaptixLauncher` `SignedCache` directories without creating directories or performing network I/O.
pub fn discover_launcher_license_cache_dirs(exe_dir: Option<&Path>) -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    if let Some(local_app_data) = std::env::var_os("LOCALAPPDATA") {
        let p = PathBuf::from(local_app_data)
            .join("SynaptixLauncher")
            .join("license");
        if p.is_dir() && !is_reparse_point(&p) {
            dirs.push(p);
        }
    }
    if let Some(base) = exe_dir {
        let fallback = base.join("Synaptix").join("Launcher").join("license");
        if fallback.is_dir() && !is_reparse_point(&fallback) && !dirs.contains(&fallback) {
            dirs.push(fallback);
        }
    }
    dirs
}

/// Verifies raw signed `(json_bytes, sig_hex)` customer license artifacts offline at `now_unix_secs`.
pub fn verify_offline_customer_bundle(
    json_bytes: &[u8],
    sig_hex: &str,
    expected_customer_id: &str,
    revision_floor: u64,
    now_unix_secs: u64,
) -> ClientLicenseStatus {
    let res = verify_customer_bytes_at(
        json_bytes,
        sig_hex,
        OFFICIAL_LICENSE_PUBKEY_HEX,
        Some(expected_customer_id),
        None, // Client/Launcher uses `server_hwid = None` per `product-integration-matrix.md` Phase 1B
        now_unix_secs,
    );
    let mut status = ClientLicenseStatus::from(res);
    if status.allowed {
        if let Some(rev) = status.revision {
            if rev < revision_floor {
                status.allowed = false;
                status.outcome = VerifyOutcome::RollbackDetected;
                status.outcome_slug = "rollback_detected".to_string();
                status.message = format!(
                    "Customer license revision {} is below monotonic floor {}.",
                    rev, revision_floor
                );
            }
        }
    }
    status
}

/// Verifies a local `SignedCache` directory populated by `SynaptixLauncher` with zero network I/O.
/// Probes `launcher-license.{json,sig,meta,rev}` first (`SynaptixLauncher` canonical stem), falling
/// back to `customer_<id>` if present.
pub fn verify_launcher_signed_cache_at(
    cache_dir: &Path,
    expected_customer_id: &str,
    now_unix_secs: u64,
) -> ClientLicenseStatus {
    if is_reparse_point(cache_dir) {
        return ClientLicenseStatus {
            allowed: false,
            outcome: VerifyOutcome::SignatureInvalid,
            outcome_slug: "reparse_point_rejected".to_string(),
            customer_id: Some(expected_customer_id.to_string()),
            revision: None,
            message: "Rejected NTFS reparse-point / symlink license cache directory.".to_string(),
        };
    }

    let primary_json = cache_dir.join(format!("{LAUNCHER_LICENSE_CACHE_STEM}.json"));
    let stem = if primary_json.is_file() {
        LAUNCHER_LICENSE_CACHE_STEM.to_string()
    } else {
        let legacy = format!("customer_{expected_customer_id}");
        if cache_dir.join(format!("{legacy}.json")).is_file() {
            legacy
        } else {
            LAUNCHER_LICENSE_CACHE_STEM.to_string()
        }
    };

    let cache = SignedCache::new(cache_dir, stem);
    let expected_opt = (!expected_customer_id.trim().is_empty()).then_some(expected_customer_id.trim());
    let res = resolve_customer_license_at(
        None, // Strictly offline: zero remote HTTP fetch
        OFFICIAL_LICENSE_PUBKEY_HEX,
        expected_opt,
        None,
        Some(&cache),
        Some(DEFAULT_LAUNCHER_GRACE_HOURS),
        now_unix_secs,
    );
    ClientLicenseStatus::from(res)
}

/// Convenience wrapper evaluating `verify_launcher_signed_cache_at` against `now_unix()`.
pub fn verify_launcher_signed_cache(
    cache_dir: &Path,
    expected_customer_id: &str,
) -> ClientLicenseStatus {
    verify_launcher_signed_cache_at(cache_dir, expected_customer_id, now_unix())
}

/// Startup license gate matching `SynaptixLauncher::check_launcher_license` offline semantics:
/// - Zero outbound HTTP.
/// - Checks compile-time `SYNAPTIX_LICENSE_CUSTOMER_ID` or runtime `configured_customer_id`.
/// - Scans `%LOCALAPPDATA%\SynaptixLauncher\license` and `<exe_dir>\Synaptix\Launcher\license`.
/// - When unconfigured: fails closed if `enforce_strict` is true (release / `--enforce-license`),
///   otherwise permits local dev/editor iteration (`outcome_slug: "unconfigured_dev"`).
pub fn verify_startup_license_gate(
    configured_customer_id: Option<&str>,
    exe_dir: Option<&Path>,
    enforce_strict: bool,
) -> ClientLicenseStatus {
    let clean = |v: Option<&str>| v.map(str::trim).filter(|s| !s.is_empty()).map(str::to_owned);
    let resolved_cid = clean(option_env!("SYNAPTIX_LICENSE_CUSTOMER_ID")).or_else(|| clean(configured_customer_id));

    if let Some(ref cid) = resolved_cid {
        if !is_valid_customer_id(cid) {
            return ClientLicenseStatus {
                allowed: false,
                outcome: VerifyOutcome::InvalidKey,
                outcome_slug: "invalid_customer_id".to_string(),
                customer_id: Some(cid.clone()),
                revision: None,
                message: "Configured license customer_id is invalid.".to_string(),
            };
        }
    }

    let candidate_dirs = discover_launcher_license_cache_dirs(exe_dir);
    if let Some(ref cid) = resolved_cid {
        for dir in &candidate_dirs {
            let status = verify_launcher_signed_cache(dir, cid);
            if status.allowed || status.outcome != VerifyOutcome::UnreachableNoCache {
                return status;
            }
        }
        return ClientLicenseStatus {
            allowed: false,
            outcome: VerifyOutcome::UnreachableNoCache,
            outcome_slug: "unreachable_no_cache".to_string(),
            customer_id: Some(cid.clone()),
            revision: None,
            message: "No valid signed SynaptixLauncher license cache found on disk.".to_string(),
        };
    }

    // No explicit customer_id configured: if a Launcher cache exists on disk, verify its signature anyway!
    for dir in &candidate_dirs {
        if dir.join(format!("{LAUNCHER_LICENSE_CACHE_STEM}.json")).is_file() {
            let status = verify_launcher_signed_cache(dir, "");
            if status.allowed || enforce_strict {
                return status;
            }
        }
    }

    if enforce_strict {
        ClientLicenseStatus {
            allowed: false,
            outcome: VerifyOutcome::UnreachableNoCache,
            outcome_slug: "unconfigured".to_string(),
            customer_id: None,
            revision: None,
            message: "Customer license is unconfigured and strict license enforcement is active.".to_string(),
        }
    } else {
        ClientLicenseStatus {
            allowed: true,
            outcome: VerifyOutcome::ValidCached,
            outcome_slug: "unconfigured_dev".to_string(),
            customer_id: None,
            revision: None,
            message: "Offline dev mode (no customer_id configured; zero outbound HTTP).".to_string(),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use synaptix_license_core::{decode_hex, generate_seed_hex, public_key_from_seed_hex, sign_bytes};

    #[test]
    fn official_pubkey_decodes_to_32_bytes() {
        let bytes = decode_hex::<32>(OFFICIAL_LICENSE_PUBKEY_HEX).unwrap();
        assert_eq!(bytes.len(), 32);
    }

    #[test]
    fn tampered_signature_fails_closed_without_network() {
        let fake_json = br#"{"schema":1,"customer_id":"synaptix-dev","display_name":"Dev","status":"active","revision":1,"generated_at":1700000000,"expires_at":0,"offline_grace_hours":24,"salt":"0123456789abcdef","server_hwid_hashes":[],"products":{"launcher":{"enabled":true,"message":""},"auth_server":{"enabled":true,"max_users":500},"guard_server":{"enabled":true,"allowed_mods":[]},"website":{"enabled":true}}}"#;
        let (rogue_seed, rogue_pubkey) = generate_seed_hex().unwrap();
        assert_eq!(public_key_from_seed_hex(&rogue_seed).unwrap(), rogue_pubkey);
        assert_ne!(rogue_pubkey, OFFICIAL_LICENSE_PUBKEY_HEX);
        let rogue_sig = sign_bytes(fake_json, &rogue_seed).unwrap();

        let status = verify_offline_customer_bundle(fake_json, &rogue_sig, "synaptix-dev", 0, 1_700_000_100);
        assert!(!status.allowed);
        assert_eq!(status.outcome, VerifyOutcome::SignatureInvalid);
    }

    #[test]
    fn startup_license_gate_enforces_strict_mode_when_unconfigured() {
        let has_host_cache = discover_launcher_license_cache_dirs(None)
            .iter()
            .any(|d| d.join(format!("{LAUNCHER_LICENSE_CACHE_STEM}.json")).is_file());

        let dev_status = verify_startup_license_gate(None, None, false);
        assert!(dev_status.allowed);
        if has_host_cache {
            assert!(
                dev_status.outcome_slug == "valid_cached"
                    || dev_status.outcome_slug == "unconfigured_dev",
                "unexpected dev outcome with host cache: {}",
                dev_status.outcome_slug
            );
        } else {
            assert_eq!(dev_status.outcome_slug, "unconfigured_dev");
            let strict_status = verify_startup_license_gate(None, None, true);
            assert!(!strict_status.allowed);
        }

        let missing_cid = verify_startup_license_gate(Some("nonexistent-cust-qa"), None, true);
        assert!(!missing_cid.allowed);

        let bad_cid = verify_startup_license_gate(Some("../bad-id!"), None, false);
        assert!(!bad_cid.allowed);
        assert_eq!(bad_cid.outcome_slug, "invalid_customer_id");
    }

    #[test]
    fn launcher_stem_signed_cache_verifies_with_test_keypair_via_core() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let json_bytes = br#"{"schema":1,"customer_id":"novus-prime","display_name":"Novus Prime","status":"active","revision":7,"generated_at":1700000000,"expires_at":0,"offline_grace_hours":24,"salt":"0123456789abcdef","server_hwid_hashes":[],"products":{"launcher":{"enabled":true,"message":"Welcome"},"auth_server":{"enabled":true,"max_users":1000},"guard_server":{"enabled":true,"allowed_mods":[]},"website":{"enabled":true}}}"#;
        let sig_hex = sign_bytes(json_bytes, &seed).unwrap();

        let tmp = std::env::temp_dir().join(format!("synaptix_client_lic_test_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&tmp);
        std::fs::create_dir_all(&tmp).unwrap();

        let cache = SignedCache::new(&tmp, LAUNCHER_LICENSE_CACHE_STEM);
        let online_res = verify_customer_bytes_at(
            json_bytes,
            &sig_hex,
            &pubkey,
            Some("novus-prime"),
            None,
            1_700_000_100,
        );
        assert!(online_res.is_allowed());
        cache.write_verified(json_bytes, &sig_hex, 7, 1_700_000_100).unwrap();

        // Verify offline from `launcher-license.{json,sig,meta,rev}` within 24h grace window
        let cached_res = resolve_customer_license_at(
            None,
            &pubkey,
            Some("novus-prime"),
            None,
            Some(&cache),
            Some(DEFAULT_LAUNCHER_GRACE_HOURS),
            1_700_010_000,
        );
        let status = ClientLicenseStatus::from(cached_res);
        assert!(status.allowed);
        assert_eq!(status.outcome, VerifyOutcome::ValidCached);
        assert_eq!(status.revision, Some(7));

        let _ = std::fs::remove_dir_all(&tmp);
    }
}
