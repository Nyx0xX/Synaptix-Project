//! `SynaptixLicense v1` startup verification, HWID masking, signed 72-hour offline grace cache,
//! `max_users <= min(2532, license.max_users)` clamping, and 6-hour background refresh.

use std::fmt;
use std::sync::Arc;
use std::time::Duration;

use parking_lot::RwLock;
use serde::Serialize;
use synaptix_license_core::{
    default_customer_license_url, get_canonical_hwid, is_valid_customer_id, mask_hwid, now_unix,
    url_allowed, verify_customer_online, CustomerVerifyResult, SignedCache, VerifyOutcome,
    DEFAULT_SERVER_GRACE_HOURS, MAX_AUTH_SERVER_USERS,
};
use tokio::sync::watch;

use crate::config::LicenseSection;

/// Official embedded `SynaptixLicense v1` Ed25519 verifying public key (64 lowercase hex).
pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

/// Signed cache stem inside `[license].cache_dir`.
pub const ZONE_LICENSE_CACHE_STEM: &str = "zone-server-license";

/// Clamps configured world capacity into `1..=min(2532, license_cap)` matching `auth-core`.
#[inline]
pub fn clamp_zone_max_users_with_cap(configured: u32, license_cap: u32) -> u32 {
    let base = configured.clamp(1, MAX_AUTH_SERVER_USERS);
    let effective_cap = license_cap.clamp(1, MAX_AUTH_SERVER_USERS);
    base.min(effective_cap)
}

#[derive(Debug, Clone, Serialize)]
pub struct ZoneLicenseSnapshot {
    pub allowed: bool,
    pub outcome: String,
    pub customer_id: Option<String>,
    pub effective_max_users: u32,
    pub grace_cached: bool,
    pub masked_hwid: String,
    pub checked_at: u64,
    pub message: String,
}

/// Shared runtime license gate state. Implements `Debug` manually so `raw_hwid` is never logged.
pub struct ZoneLicenseGate {
    raw_hwid: String,
    masked_hwid: String,
    snapshot: RwLock<ZoneLicenseSnapshot>,
}

impl fmt::Debug for ZoneLicenseGate {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("ZoneLicenseGate")
            .field("masked_hwid", &self.masked_hwid)
            .field("snapshot", &*self.snapshot.read())
            .finish()
    }
}

impl ZoneLicenseGate {
    pub fn initialize(cfg: &LicenseSection, force_dev_mock: bool) -> Self {
        let raw_hwid = get_canonical_hwid();
        let masked_hwid = mask_hwid(&raw_hwid);

        if force_dev_mock || cfg.dev_mock_bypass {
            let snap = ZoneLicenseSnapshot {
                allowed: true,
                outcome: "dev_mock_bypass".to_string(),
                customer_id: Some(cfg.customer_id.clone()),
                effective_max_users: MAX_AUTH_SERVER_USERS,
                grace_cached: false,
                masked_hwid: masked_hwid.clone(),
                checked_at: now_unix(),
                message: "Development mock license bypass active.".to_string(),
            };
            return Self {
                raw_hwid,
                masked_hwid,
                snapshot: RwLock::new(snap),
            };
        }

        let snap = verify_zone_license_blocking(cfg, &raw_hwid);
        Self {
            raw_hwid,
            masked_hwid,
            snapshot: RwLock::new(snap),
        }
    }

    pub fn snapshot(&self) -> ZoneLicenseSnapshot {
        self.snapshot.read().clone()
    }

    #[allow(dead_code)]
    pub fn is_allowed(&self) -> bool {
        self.snapshot.read().allowed
    }

    pub fn effective_max_users(&self, configured_max_users: u32) -> u32 {
        let snap = self.snapshot.read();
        if !snap.allowed {
            0
        } else {
            clamp_zone_max_users_with_cap(configured_max_users, snap.effective_max_users)
        }
    }

    /// Spawns the 6-hour background license refresh task (`refresh_interval_secs = 21600`).
    pub fn spawn_background_refresh(
        self: &Arc<Self>,
        cfg: LicenseSection,
        mut shutdown_rx: watch::Receiver<bool>,
    ) {
        if cfg.dev_mock_bypass {
            return;
        }
        let gate = Arc::clone(self);
        let interval_secs = cfg.refresh_interval_secs.max(300);
        tokio::spawn(async move {
            let mut ticker = tokio::time::interval(Duration::from_secs(interval_secs));
            ticker.tick().await; // skip immediate tick (already verified at startup)
            loop {
                tokio::select! {
                    _ = shutdown_rx.changed() => {
                        if *shutdown_rx.borrow() {
                            break;
                        }
                    }
                    _ = ticker.tick() => {
                        let cfg_clone = cfg.clone();
                        let hwid_clone = gate.raw_hwid.clone();
                        if let Ok(next) = tokio::task::spawn_blocking(move || {
                            verify_zone_license_blocking(&cfg_clone, &hwid_clone)
                        }).await {
                            tracing::info!(
                                allowed = next.allowed,
                                outcome = %next.outcome,
                                max_users = next.effective_max_users,
                                masked_hwid = %next.masked_hwid,
                                "SynaptixLicense v1 periodic refresh completed"
                            );
                            *gate.snapshot.write() = next;
                        }
                    }
                }
            }
        });
    }
}

pub fn verify_zone_license_blocking(cfg: &LicenseSection, hwid: &str) -> ZoneLicenseSnapshot {
    let checked_at = now_unix();
    let masked = mask_hwid(hwid);
    let cid = cfg.customer_id.trim();

    if !is_valid_customer_id(cid) {
        return ZoneLicenseSnapshot {
            allowed: false,
            outcome: "invalid_customer_id".to_string(),
            customer_id: None,
            effective_max_users: 0,
            grace_cached: false,
            masked_hwid: masked,
            checked_at,
            message: format!("Invalid [license].customer_id '{cid}'."),
        };
    }

    let url = if cfg.license_url.trim().is_empty() {
        default_customer_license_url(cid)
    } else {
        cfg.license_url.trim().to_string()
    };

    if !url_allowed(&url) {
        return ZoneLicenseSnapshot {
            allowed: false,
            outcome: "disallowed_license_url".to_string(),
            customer_id: Some(cid.to_string()),
            effective_max_users: 0,
            grace_cached: false,
            masked_hwid: masked,
            checked_at,
            message: "HTTPS license URL required in release builds.".to_string(),
        };
    }

    let cache = SignedCache::new(cfg.cache_dir.trim(), ZONE_LICENSE_CACHE_STEM);
    let res: CustomerVerifyResult = verify_customer_online(
        &url,
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        Some(cid),
        Some(hwid),
        Some(&cache),
        Some(DEFAULT_SERVER_GRACE_HOURS),
    );

    let (product_ok, max_users) = match &res.license {
        Some(lic) => {
            let enabled = lic.products.auth_server.enabled || lic.products.guard_server.enabled;
            let raw_cap = if lic.products.auth_server.max_users > 0 {
                lic.products.auth_server.max_users
            } else {
                MAX_AUTH_SERVER_USERS
            };
            (enabled, raw_cap.clamp(1, MAX_AUTH_SERVER_USERS))
        }
        None => (false, 0),
    };

    if res.is_allowed() && product_ok {
        let grace_cached = res.outcome == VerifyOutcome::ValidCached;
        ZoneLicenseSnapshot {
            allowed: true,
            outcome: if grace_cached {
                "valid_cached".to_string()
            } else {
                "valid_online".to_string()
            },
            customer_id: Some(cid.to_string()),
            effective_max_users: max_users,
            grace_cached,
            masked_hwid: masked,
            checked_at,
            message: res.message,
        }
    } else {
        ZoneLicenseSnapshot {
            allowed: false,
            outcome: format!("{:?}", res.outcome),
            customer_id: Some(cid.to_string()),
            effective_max_users: 0,
            grace_cached: false,
            masked_hwid: masked,
            checked_at,
            message: res.message,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn max_users_clamping_respects_both_2532_and_license_ceiling() {
        assert_eq!(clamp_zone_max_users_with_cap(5000, 2532), 2532);
        assert_eq!(clamp_zone_max_users_with_cap(2532, 500), 500);
        assert_eq!(clamp_zone_max_users_with_cap(0, 500), 1);
    }
}
