//! Canonical hardware identifier (HWID) lookup and display masking.
//!
//! - On Windows: queries `Win32_BaseBoard.SerialNumber` on a fresh MTA worker thread (so COM
//!   apartment initialization never conflicts with an STA UI thread such as `eframe` or
//!   Tauri/WebView2), falling back to `HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid`
//!   (`KEY_WOW64_64KEY` so 32-bit `i686` and 64-bit `x86_64` processes read the exact same view).
//! - On Linux: reads `/etc/machine-id` (falling back to `/var/lib/dbus/machine-id`) so root and
//!   non-root service accounts always derive the exact same stable machine identifier.

use crate::crypto::normalize_value;

/// Fallback HWID returned when no platform hardware identifier (Windows WMI/Registry or Linux
/// machine-id) is readable.
pub const UNKNOWN_HWID: &str = "UNKNOWN-HWID";

/// Returns the canonical normalized HWID (`trim().to_ascii_uppercase()`).
///
/// Order of resolution:
/// - Windows: `Win32_BaseBoard.SerialNumber` → `MachineGuid` → [`UNKNOWN_HWID`].
/// - Linux: `/etc/machine-id` → `/var/lib/dbus/machine-id` → [`UNKNOWN_HWID`].
pub fn get_canonical_hwid() -> String {
    #[cfg(windows)]
    {
        if let Some(serial) = query_baseboard_serial_mta() {
            let normalized = normalize_value(&serial);
            if !normalized.is_empty() {
                return normalized;
            }
        }
        if let Some(guid) = read_machine_guid_fallback() {
            let normalized = normalize_value(&guid);
            if !normalized.is_empty() {
                return normalized;
            }
        }
    }

    #[cfg(target_os = "linux")]
    {
        if let Some(id) = read_linux_machine_id() {
            let normalized = normalize_value(&id);
            if !normalized.is_empty() {
                return normalized;
            }
        }
    }

    UNKNOWN_HWID.to_string()
}

#[cfg(target_os = "linux")]
fn read_linux_machine_id() -> Option<String> {
    for path in ["/etc/machine-id", "/var/lib/dbus/machine-id"] {
        if let Ok(raw) = std::fs::read_to_string(path) {
            let trimmed = raw.trim();
            if !trimmed.is_empty() {
                return Some(trimmed.to_string());
            }
        }
    }
    None
}

/// Masks a raw HWID for safe UI display, keeping at most the final 6 characters visible.
pub fn mask_hwid(hwid: &str) -> String {
    let trimmed = hwid.trim();
    let count = trimmed.chars().count();
    if count > 6 {
        let tail: String = trimmed
            .chars()
            .rev()
            .take(6)
            .collect::<Vec<_>>()
            .into_iter()
            .rev()
            .collect();
        format!("{}{}", "*".repeat(12), tail)
    } else {
        trimmed.to_string()
    }
}

#[cfg(windows)]
fn query_baseboard_serial_mta() -> Option<String> {
    use std::collections::HashMap;
    use wmi::{Variant, WMIConnection};

    let handle = std::thread::spawn(|| -> Option<String> {
        let wmi_con = WMIConnection::new().ok()?;
        let results: Vec<HashMap<String, Variant>> = wmi_con
            .raw_query("SELECT SerialNumber FROM Win32_BaseBoard")
            .ok()?;
        for row in results {
            if let Some(Variant::String(sn)) = row.get("SerialNumber") {
                let trimmed = sn.trim();
                if !trimmed.is_empty() {
                    return Some(trimmed.to_string());
                }
            }
        }
        None
    });

    handle.join().ok().flatten()
}

#[cfg(windows)]
fn read_machine_guid_fallback() -> Option<String> {
    use windows_sys::Win32::System::Registry::{
        RegCloseKey, RegOpenKeyExW, RegQueryValueExW, HKEY, HKEY_LOCAL_MACHINE, KEY_READ,
        KEY_WOW64_64KEY, REG_SZ,
    };

    let subkey: Vec<u16> = "SOFTWARE\\Microsoft\\Cryptography\0"
        .encode_utf16()
        .collect();
    let value_name: Vec<u16> = "MachineGuid\0".encode_utf16().collect();
    let mut hkey: HKEY = std::ptr::null_mut();

    // SAFETY: `subkey` and `value_name` are NUL-terminated UTF-16 buffers, `buf` is a
    // properly aligned stack buffer whose byte capacity is passed in `byte_len`, and `hkey`
    // is closed unconditionally whenever `RegOpenKeyExW` returns `0` (`ERROR_SUCCESS`).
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
        let s = String::from_utf16_lossy(&buf[..u16_len])
            .trim_end_matches('\0')
            .trim()
            .to_string();
        if s.is_empty() {
            None
        } else {
            Some(s)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mask_hwid_hides_prefix_and_preserves_short_values() {
        assert_eq!(mask_hwid("MB-998877665544"), "************665544");
        assert_eq!(mask_hwid("  ABCDEF123456  "), "************123456");
        assert_eq!(mask_hwid("SHORT"), "SHORT");
        assert_eq!(mask_hwid("123456"), "123456");
    }

    #[test]
    fn canonical_hwid_is_non_empty_and_uppercase() {
        let hwid = get_canonical_hwid();
        assert!(!hwid.is_empty());
        assert_eq!(hwid, hwid.trim().to_ascii_uppercase());
    }
}
