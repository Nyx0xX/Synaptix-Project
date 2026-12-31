//! Zero-disk, short-lived, single-use launch handoff payload for `NextGenX64` (`SynaptixClient.exe`).
//! Matches `SynaptixClient/security/crates/synaptix-shield/src/handoff.rs` byte-for-byte.
use std::time::{SystemTime, UNIX_EPOCH};

use serde::{Deserialize, Serialize};
use zeroize::{Zeroize, Zeroizing};

pub const HANDOFF_SCHEMA: &str = "synaptix.launch_handoff";
pub const HANDOFF_VERSION: u32 = 1;
pub const DEFAULT_HANDOFF_TTL_SEC: u32 = 45;
pub const MAX_HANDOFF_BYTES: usize = 4096;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct NextGenHandoff {
    pub schema: String,
    pub version: u32,
    pub issued_unix_sec: u64,
    pub ttl_sec: u32,
    /// 16-byte CSPRNG hex nonce (32 lowercase hex chars) generated per launch.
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

pub fn now_unix_sec() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| d.as_secs())
}

#[cfg(windows)]
fn fill_random_bytes(buf: &mut [u8]) -> Result<(), &'static str> {
    use windows_sys::Win32::Security::Cryptography::{BCryptGenRandom, BCRYPT_USE_SYSTEM_PREFERRED_RNG};
    // SAFETY: `buf` is a valid mutable byte slice for its full length.
    let status = unsafe {
        BCryptGenRandom(
            std::ptr::null_mut(),
            buf.as_mut_ptr(),
            buf.len() as u32,
            BCRYPT_USE_SYSTEM_PREFERRED_RNG,
        )
    };
    if status == 0 { Ok(()) } else { Err("launch.nonceFailed") }
}

#[cfg(not(windows))]
fn fill_random_bytes(_buf: &mut [u8]) -> Result<(), &'static str> {
    Err("launch.nonceFailed")
}

pub fn generate_nonce_hex() -> Result<String, &'static str> {
    let mut bytes = [0u8; 16];
    fill_random_bytes(&mut bytes)?;
    let mut out = String::with_capacity(32);
    for b in bytes {
        use std::fmt::Write;
        let _ = write!(&mut out, "{b:02x}");
    }
    bytes.zeroize();
    Ok(out)
}

pub fn serialize_handoff(handoff: &NextGenHandoff) -> Result<Zeroizing<Vec<u8>>, &'static str> {
    let raw = serde_json::to_vec(handoff).map_err(|_| "launch.writeFailed")?;
    let buf = Zeroizing::new(raw);
    if buf.len() > MAX_HANDOFF_BYTES {
        return Err("launch.writeFailed");
    }
    Ok(buf)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn serializes_contract_v1_json_within_limit() {
        let h = NextGenHandoff {
            schema: HANDOFF_SCHEMA.to_owned(),
            version: HANDOFF_VERSION,
            issued_unix_sec: 1_800_000_000,
            ttl_sec: DEFAULT_HANDOFF_TTL_SEC,
            launch_nonce_hex: "00112233445566778899aabbccddeeff".to_owned(),
            zone_ip: "203.0.113.10".to_owned(),
            zone_port: 27780,
            username: "player01".to_owned(),
            account_serial: 12345,
            master_keys: [111, 222, 333, 444],
            world_id: 0,
            premium: true,
            adult: false,
            nation: 6,
        };
        let bytes = serialize_handoff(&h).unwrap();
        assert!(bytes.len() <= MAX_HANDOFF_BYTES);
        let parsed: NextGenHandoff = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(parsed, h);
    }

    #[cfg(windows)]
    #[test]
    fn generates_unique_32_hex_nonces() {
        let a = generate_nonce_hex().unwrap();
        let b = generate_nonce_hex().unwrap();
        assert_eq!(a.len(), 32);
        assert_eq!(b.len(), 32);
        assert_ne!(a, b);
        assert!(a.bytes().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase()));
    }
}
