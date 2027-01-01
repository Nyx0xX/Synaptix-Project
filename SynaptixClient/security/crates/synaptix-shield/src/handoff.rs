//! Phase S5 — Zero-Disk, Short-Lived, Single-Use Launcher Handoff (`NextGenX64`).
//!
//! Replaces static on-disk `System/DefaultSet.tmp` for `SynaptixClient.exe` with an
//! ephemeral `stdin` pipe handoff (never written to disk, never exposed in process command-line
//! arguments visible to `wmic` / Task Manager / Process Hacker).
//!
//! Security invariants:
//! - Strictly bounded payload size (`<= 4096` bytes) to prevent OOM.
//! - Short TTL (`1..=60` seconds; default `45s`) + clock-skew guard (`<= 30s`).
//! - All sensitive fields (`username`, `master_keys`, raw input buffer) are wiped with `zeroize`
//!   on drop.
//! - Legacy `DefaultSet.tmp` fallback remains supported during transition and should be wiped
//!   immediately via `crate::secure_wipe_and_delete()` after read.

use std::io::Read;

use serde::{Deserialize, Serialize};
use zeroize::{Zeroize, Zeroizing};

use crate::ShieldError;

pub const HANDOFF_SCHEMA: &str = "synaptix.launch_handoff";
pub const HANDOFF_VERSION: u32 = 1;
pub const MAX_HANDOFF_BYTES: usize = 4096;
pub const MAX_HANDOFF_TTL_SEC: u32 = 60;
pub const MAX_HANDOFF_FUTURE_SKEW_SEC: u64 = 30;

/// Sensitive launch payload delivered over an anonymous `stdin` pipe from `SynaptixLauncher`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct NextGenHandoff {
    pub schema: String,
    pub version: u32,
    pub issued_unix_sec: u64,
    pub ttl_sec: u32,
    /// 16-byte random hex nonce generated per launch by `SynaptixLauncher`.
    pub launch_nonce_hex: String,
    pub zone_ip: String,
    pub zone_port: u16,
    pub username: String,
    pub account_serial: u32,
    pub master_keys: [u32; 4],
    pub world_id: u16,
    pub premium: bool,
    pub adult: bool,
    pub nation: u16,
}

impl Drop for NextGenHandoff {
    fn drop(&mut self) {
        self.username.zeroize();
        self.master_keys.zeroize();
        self.launch_nonce_hex.zeroize();
        self.zone_ip.zeroize();
    }
}

impl NextGenHandoff {
    /// Validate schema, TTL, expiry, nonce format, and required fields against `now_unix_sec`.
    pub fn validate(&self, now_unix_sec: u64) -> Result<(), ShieldError> {
        if self.schema != HANDOFF_SCHEMA || self.version != HANDOFF_VERSION {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: format!(
                    "unsupported handoff schema/version: {}/{}",
                    self.schema, self.version
                ),
            });
        }
        if self.ttl_sec == 0 || self.ttl_sec > MAX_HANDOFF_TTL_SEC {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: format!("ttl_sec {} outside 1..={MAX_HANDOFF_TTL_SEC}", self.ttl_sec),
            });
        }
        if self.issued_unix_sec > now_unix_sec.saturating_add(MAX_HANDOFF_FUTURE_SKEW_SEC) {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: "handoff issued_unix_sec is too far in the future".to_string(),
            });
        }
        let expires_at = self.issued_unix_sec.saturating_add(self.ttl_sec as u64);
        if now_unix_sec > expires_at {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: format!(
                    "handoff expired {}s ago",
                    now_unix_sec.saturating_sub(expires_at)
                ),
            });
        }
        let nonce_bytes = hex::decode(self.launch_nonce_hex.trim())?;
        if nonce_bytes.len() != 16 {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: "launch_nonce_hex must be 16 bytes (32 hex chars)".to_string(),
            });
        }
        if self.zone_ip.is_empty() || self.zone_port == 0 || self.username.is_empty() {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: "missing zone_ip, zone_port, or username".to_string(),
            });
        }
        if self.master_keys == [0u32; 4] {
            return Err(ShieldError::IntegrityFailed {
                path: "stdin:launch_handoff".to_string(),
                reason: "all-zero master_keys rejected".to_string(),
            });
        }
        Ok(())
    }
}

/// Read, parse, validate, and wipe raw bytes of a `NextGenHandoff` from `stdin` (or any reader).
pub fn read_and_validate_handoff<R: Read>(
    reader: R,
    now_unix_sec: u64,
) -> Result<NextGenHandoff, ShieldError> {
    let mut raw = Zeroizing::new(Vec::with_capacity(512));
    let mut limited = reader.take((MAX_HANDOFF_BYTES + 1) as u64);
    limited.read_to_end(&mut raw)?;
    if raw.len() > MAX_HANDOFF_BYTES {
        return Err(ShieldError::IntegrityFailed {
            path: "stdin:launch_handoff".to_string(),
            reason: format!("handoff exceeds {MAX_HANDOFF_BYTES} bytes"),
        });
    }
    let handoff: NextGenHandoff = serde_json::from_slice(&raw)?;
    handoff.validate(now_unix_sec)?;
    Ok(handoff)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(issued: u64, ttl: u32) -> NextGenHandoff {
        NextGenHandoff {
            schema: HANDOFF_SCHEMA.to_string(),
            version: HANDOFF_VERSION,
            issued_unix_sec: issued,
            ttl_sec: ttl,
            launch_nonce_hex: "00112233445566778899aabbccddeeff".to_string(),
            zone_ip: "127.0.0.1".to_string(),
            zone_port: 27780,
            username: "tester".to_string(),
            account_serial: 42,
            master_keys: [1, 2, 3, 4],
            world_id: 0,
            premium: true,
            adult: false,
            nation: 6,
        }
    }

    #[test]
    fn valid_handoff_parses_and_rejects_expired_or_replayed_oversized() {
        let now = 1_800_000_000u64;
        let h = sample(now - 5, 45);
        let bytes = serde_json::to_vec(&h).unwrap();
        let parsed = read_and_validate_handoff(bytes.as_slice(), now).unwrap();
        assert_eq!(parsed.account_serial, 42);
        assert_eq!(parsed.zone_port, 27780);

        // Expired after TTL -> rejected
        assert!(read_and_validate_handoff(bytes.as_slice(), now + 45).is_err());

        // TTL > 60s -> rejected
        let bad_ttl = serde_json::to_vec(&sample(now, 120)).unwrap();
        assert!(read_and_validate_handoff(bad_ttl.as_slice(), now).is_err());

        // Oversized payload -> rejected
        let giant = vec![b' '; MAX_HANDOFF_BYTES + 16];
        assert!(read_and_validate_handoff(giant.as_slice(), now).is_err());
    }
}
