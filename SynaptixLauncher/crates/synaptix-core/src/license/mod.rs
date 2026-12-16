//! Customer-level SynaptixLicense v1 gate for `SynaptixLauncher`.
//!
//! Verifies signed per-customer deployment licenses (`v1/customers/<customer_id>.json`)
//! without collecting player HWIDs (`server_hwid` is always `None`) and without any
//! embedded GitHub PAT. Enforces 24h signed offline grace caching and monotonic
//! anti-rollback via `synaptix-license-core`.

pub mod cache_dir;

use std::path::Path;

use serde::{Deserialize, Serialize};
use synaptix_license_core::{
    default_customer_license_url, is_valid_customer_id, verify_customer_online,
    verify_customer_online_at, CustomerVerifyResult, SignedCache, VerifyOutcome,
    DEFAULT_LAUNCHER_GRACE_HOURS,
};

pub use cache_dir::{prepare_license_cache_dir, validate_cache_dir, LICENSE_CACHE_STEM};

/// Official Ed25519 verifying key for `SynaptixLicense v1` (64-hex, 32 bytes).
pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

/// Serializable launcher license gate status returned to the Tauri backend and UI.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LicenseGateStatus {
    pub allowed: bool,
    pub outcome: String,
    pub customer_id: Option<String>,
    pub display_name: Option<String>,
    pub message: String,
    pub cached: bool,
    pub expires_at: Option<u64>,
    pub revision: Option<u64>,
}

impl LicenseGateStatus {
    fn blocked(outcome: &str, customer_id: Option<String>, message: impl Into<String>) -> Self {
        Self {
            allowed: false,
            outcome: outcome.to_owned(),
            customer_id,
            display_name: None,
            message: message.into(),
            cached: false,
            expires_at: None,
            revision: None,
        }
    }
}

/// Resolves the effective customer ID: compile-time `SYNAPTIX_LICENSE_CUSTOMER_ID`
/// (when non-empty after trimming) overrides `configured`.
pub fn resolve_customer_id(configured: Option<&str>) -> Option<String> {
    let clean = |v: Option<&str>| v.map(str::trim).filter(|s| !s.is_empty()).map(str::to_owned);
    clean(option_env!("SYNAPTIX_LICENSE_CUSTOMER_ID")).or_else(|| clean(configured))
}

fn outcome_slug(outcome: VerifyOutcome) -> &'static str {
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

/// Evaluates a [`CustomerVerifyResult`] against the launcher product entitlement.
pub fn evaluate_customer_verify_result(
    res: CustomerVerifyResult,
    expected_customer_id: Option<&str>,
) -> LicenseGateStatus {
    let lic = res.license.as_ref();
    let launcher_enabled = lic.is_some_and(|l| l.products.launcher.enabled);
    let allowed = res.is_allowed() && launcher_enabled;
    let cached = allowed && res.outcome == VerifyOutcome::ValidCached;

    let outcome = if !allowed && res.is_allowed() && !launcher_enabled {
        "launcher_disabled"
    } else {
        outcome_slug(res.outcome)
    };

    let launcher_msg = lic.map(|l| l.products.launcher.message.trim()).filter(|s| !s.is_empty());
    let res_msg = (!res.message.trim().is_empty()).then_some(res.message.trim());
    let default_msg = if allowed {
        "License verified."
    } else if res.is_allowed() && !launcher_enabled {
        "Launcher access is disabled for this license."
    } else {
        "Launcher license verification failed."
    };

    LicenseGateStatus {
        allowed,
        outcome: outcome.to_owned(),
        customer_id: lic
            .map(|l| l.customer_id.clone())
            .or_else(|| expected_customer_id.map(str::to_owned)),
        display_name: lic.map(|l| l.display_name.clone()),
        message: launcher_msg.or(res_msg).unwrap_or(default_msg).to_owned(),
        cached,
        expires_at: lic.map(|l| l.expires_at),
        revision: res.revision.or_else(|| lic.map(|l| l.revision)),
    }
}

/// Production launcher license check using the official GitHub Pages URL and embedded pubkey.
///
/// When `customer_id` is not configured: release builds fail closed (`allowed: false`);
/// debug builds allow local dev (`outcome: "unconfigured_dev"`).
pub fn check_launcher_license(
    configured_customer_id: Option<&str>,
    exe_dir: Option<&Path>,
) -> LicenseGateStatus {
    let Some(customer_id) = resolve_customer_id(configured_customer_id) else {
        #[cfg(debug_assertions)]
        return LicenseGateStatus {
            allowed: true,
            outcome: "unconfigured_dev".to_owned(),
            customer_id: None,
            display_name: None,
            message: "License customer_id is not configured (allowed in debug build).".to_owned(),
            cached: false,
            expires_at: None,
            revision: None,
        };
        #[cfg(not(debug_assertions))]
        return LicenseGateStatus::blocked(
            "unconfigured",
            None,
            "Launcher license customer_id is not configured.",
        );
    };

    if !is_valid_customer_id(&customer_id) {
        return LicenseGateStatus::blocked(
            "invalid_customer_id",
            Some(customer_id),
            "Configured license customer_id is invalid.",
        );
    }

    let cache = prepare_license_cache_dir(exe_dir).map(|d| SignedCache::new(d, LICENSE_CACHE_STEM));
    let url = default_customer_license_url(&customer_id);
    let res = verify_customer_online(
        &url,
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        Some(&customer_id),
        None,
        cache.as_ref(),
        Some(DEFAULT_LAUNCHER_GRACE_HOURS),
    );
    evaluate_customer_verify_result(res, Some(&customer_id))
}

/// Deterministic, testable launcher license check with custom URL, public key, cache dir, and clock.
pub fn check_launcher_license_with(
    url: &str,
    pubkey_hex: &str,
    customer_id: &str,
    cache_dir: Option<&Path>,
    now_unix: u64,
) -> LicenseGateStatus {
    let cid = customer_id.trim();
    if !is_valid_customer_id(cid) {
        return LicenseGateStatus::blocked(
            "invalid_customer_id",
            Some(cid.to_owned()),
            "Configured license customer_id is invalid.",
        );
    }

    let cache = cache_dir.and_then(|d| {
        validate_cache_dir(d).ok()?;
        Some(SignedCache::new(d, LICENSE_CACHE_STEM))
    });
    let res = verify_customer_online_at(
        url,
        pubkey_hex,
        Some(cid),
        None,
        cache.as_ref(),
        Some(DEFAULT_LAUNCHER_GRACE_HOURS),
        now_unix,
    );
    evaluate_customer_verify_result(res, Some(cid))
}
