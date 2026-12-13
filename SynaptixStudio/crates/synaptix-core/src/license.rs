use crate::settings::AppSettings;
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;
use std::time::Duration;
use wmi::{Variant, WMIConnection};

const API_ACTIVATE_URL: &str = "https://www.nyx-dev.my.id/api/keys/activate";
const API_VERIFY_URL: &str = "https://www.nyx-dev.my.id/api/keys/verify";
#[cfg(debug_assertions)]
const DEV_AUTH_DIGEST: u64 = 0x8611_d79c_2c29_a36b;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LicenseApiResult {
    pub success: bool,
    pub message: String,
}

#[derive(Debug, Serialize)]
struct LicensePayload<'a> {
    license_key: &'a str,
    hwid: &'a str,
}

#[derive(Debug, Deserialize)]
struct ApiResponseBody {
    #[serde(default)]
    success: bool,
    #[serde(default)]
    message: Option<String>,
}

#[derive(Debug, Clone)]
pub struct LicenseManager {
    pub hwid: String,
}

impl Default for LicenseManager {
    fn default() -> Self {
        Self::new()
    }
}

impl LicenseManager {
    pub fn new() -> Self {
        Self {
            hwid: Self::get_hwid(),
        }
    }

    /// Queries `Win32_BaseBoard.SerialNumber` on a fresh MTA worker thread so COM apartment mode
    /// never conflicts with an STA GUI thread (`eframe`/`rfd`), falling back to Windows `MachineGuid`.
    pub fn get_hwid() -> String {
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

        if let Ok(Some(sn)) = handle.join() {
            return sn;
        }
        Self::read_machine_guid_fallback().unwrap_or_else(|| "UNKNOWN-HWID".to_string())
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
            let u16_len = (byte_len as usize) / 2;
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

    #[cfg(not(windows))]
    fn read_machine_guid_fallback() -> Option<String> {
        None
    }

    pub fn license_file_path() -> PathBuf {
        AppSettings::appdata_dir().join("license.dat")
    }

    pub fn get_local_key(&self) -> Option<String> {
        let raw = fs::read_to_string(Self::license_file_path()).ok()?;
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            None
        } else {
            Some(trimmed.to_string())
        }
    }

    pub fn save_local_key(&self, key: &str) -> std::io::Result<()> {
        let path = Self::license_file_path();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        fs::write(path, key.trim())
    }

    pub fn delete_local_key(&self) -> std::io::Result<()> {
        let path = Self::license_file_path();
        if path.exists() {
            fs::remove_file(path)?;
        }
        Ok(())
    }

    pub fn masked_hwid(&self) -> String {
        let len = self.hwid.chars().count();
        if len > 6 {
            let tail: String = self
                .hwid
                .chars()
                .rev()
                .take(6)
                .collect::<Vec<_>>()
                .into_iter()
                .rev()
                .collect();
            format!("{}{}", "*".repeat(12), tail)
        } else {
            self.hwid.clone()
        }
    }

    pub fn api_activate(&self, key: &str) -> LicenseApiResult {
        self.post_license_api(API_ACTIVATE_URL, key)
    }

    pub fn api_verify(&self, key: &str) -> LicenseApiResult {
        self.post_license_api(API_VERIFY_URL, key)
    }

    fn post_license_api(&self, url: &str, key: &str) -> LicenseApiResult {
        let config = ureq::Agent::config_builder()
            .timeout_global(Some(Duration::from_secs(15)))
            .http_status_as_error(false)
            .build();
        let agent = ureq::Agent::new_with_config(config);

        let payload = LicensePayload {
            license_key: key.trim(),
            hwid: &self.hwid,
        };

        let mut resp = match agent.post(url).send_json(&payload) {
            Ok(r) => r,
            Err(_) => {
                return LicenseApiResult {
                    success: false,
                    message: "Failed to connect to license server. Please check your internet connection.".to_string(),
                };
            }
        };

        let status = resp.status().as_u16();
        match resp.body_mut().read_json::<ApiResponseBody>() {
            Ok(body) => {
                if (200..300).contains(&status) {
                    LicenseApiResult {
                        success: body.success,
                        message: body
                            .message
                            .unwrap_or_else(|| "Verification completed.".to_string()),
                    }
                } else {
                    LicenseApiResult {
                        success: false,
                        message: body
                            .message
                            .unwrap_or_else(|| format!("Server error: {}", status)),
                    }
                }
            }
            Err(_) => LicenseApiResult {
                success: false,
                message: format!("Endpoint error (HTTP {})", status),
            },
        }
    }

    #[cfg(debug_assertions)]
    pub fn verify_dev_code(code: &str) -> bool {
        let mut hash: u64 = 0xcbf2_9ce4_8422_2325;
        for byte in code.trim().to_ascii_lowercase().as_bytes() {
            hash ^= u64::from(*byte);
            hash = hash.wrapping_mul(0x0100_0000_01b3);
        }
        hash == DEV_AUTH_DIGEST
    }

    #[cfg(not(debug_assertions))]
    pub fn verify_dev_code(_code: &str) -> bool {
        false
    }
}
