//! Domain-separated client HWID hash for `SynaptixAuthServer` simultaneous window limits.
//!
//! Sent ONLY to our own `SynaptixAuthServer` during login; never used by or sent to
//! `SynaptixLicense` (which verifies operator deployment licenses only, never player HWIDs).

use sha2::{Digest, Sha256};

const DOMAIN_PREFIX: &str = "SYNAPTIX-CLIENT-HWID-V1|";

/// Computes `hex_lower(SHA-256("SYNAPTIX-CLIENT-HWID-V1|" + normalized))`.
/// Returns `None` if `raw` trims to empty.
pub fn hash_client_hwid(raw: &str) -> Option<String> {
    let normalized = raw.trim().to_ascii_uppercase();
    if normalized.is_empty() {
        return None;
    }
    let mut hasher = Sha256::new();
    hasher.update(DOMAIN_PREFIX.as_bytes());
    hasher.update(normalized.as_bytes());
    let digest = hasher.finalize();
    let mut out = String::with_capacity(64);
    for byte in digest {
        use std::fmt::Write;
        let _ = write!(&mut out, "{byte:02x}");
    }
    Some(out)
}

/// Returns the current PC's SHA-256 client HWID hash (64 lowercase hex chars),
/// or `None` if the OS machine GUID cannot be read. Never panics.
pub fn client_hwid_hash() -> Option<String> {
    read_machine_guid().and_then(|guid| hash_client_hwid(&guid))
}

#[cfg(windows)]
fn read_machine_guid() -> Option<String> {
    use windows_sys::Win32::System::Registry::{
        RegCloseKey, RegOpenKeyExW, RegQueryValueExW, HKEY, HKEY_LOCAL_MACHINE, KEY_READ,
        KEY_WOW64_64KEY, REG_SZ,
    };

    let subkey: Vec<u16> = "SOFTWARE\\Microsoft\\Cryptography\0".encode_utf16().collect();
    let value_name: Vec<u16> = "MachineGuid\0".encode_utf16().collect();
    let mut hkey: HKEY = std::ptr::null_mut();

    // SAFETY: NUL-terminated UTF-16 buffers, bounded stack buffer capacity passed in
    // `byte_len`, and `hkey` closed unconditionally whenever `RegOpenKeyExW` succeeds.
    unsafe {
        let status = RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            subkey.as_ptr(),
            0,
            KEY_READ | KEY_WOW64_64KEY,
            &mut hkey,
        );
        if status != 0 {
            return None;
        }

        let mut buf = [0u16; 128];
        let mut byte_len = (buf.len() * 2) as u32;
        let mut reg_type = 0u32;
        let q_status = RegQueryValueExW(
            hkey,
            value_name.as_ptr(),
            std::ptr::null(),
            &mut reg_type,
            buf.as_mut_ptr() as *mut u8,
            &mut byte_len,
        );
        RegCloseKey(hkey);

        if q_status != 0 || reg_type != REG_SZ {
            return None;
        }

        let u16_len = ((byte_len as usize) / 2).min(buf.len());
        let guid = String::from_utf16_lossy(&buf[..u16_len])
            .trim_end_matches('\0')
            .trim()
            .to_string();
        (!guid.is_empty()).then_some(guid)
    }
}

#[cfg(not(windows))]
fn read_machine_guid() -> Option<String> {
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normalizes_and_hashes_deterministically_with_domain_prefix() {
        let a = hash_client_hwid("  abc-123-def  ").unwrap();
        let b = hash_client_hwid("ABC-123-DEF").unwrap();
        assert_eq!(a, b);
        assert_eq!(a.len(), 64);
        assert!(a.bytes().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase()));

        let mut plain_hasher = Sha256::new();
        plain_hasher.update(b"ABC-123-DEF");
        let plain_hex = format!("{:x}", plain_hasher.finalize());
        assert_ne!(a, plain_hex, "domain prefix must separate client HWID hash");
    }

    #[test]
    fn empty_input_returns_none() {
        assert!(hash_client_hwid("").is_none());
        assert!(hash_client_hwid("   \t  ").is_none());
    }

    #[cfg(windows)]
    #[test]
    fn reads_windows_machine_guid_as_64_hex() {
        let h = client_hwid_hash().expect("Windows MachineGuid should be readable");
        assert_eq!(h.len(), 64);
        assert!(h.bytes().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase()));
    }
}
