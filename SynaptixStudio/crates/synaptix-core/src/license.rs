use crate::settings::AppSettings;
use std::fs;
use std::path::PathBuf;
use synaptix_license_core::{
    default_studio_registry_url, get_canonical_hwid, mask_hwid, resolve_studio_license_at,
    verify_studio_online, verify_studio_online_at, SignedCache, StudioVerifyResult, VerifyOutcome,
    DEFAULT_STUDIO_GRACE_HOURS,
};

/// Embedded Ed25519 master public key (lowercase 64-hex) for verifying signed `SynaptixLicense v1`
/// Studio registry payloads.
pub const OFFICIAL_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

#[cfg(debug_assertions)]
const DEV_AUTH_DIGEST: u64 = 0x8611_d79c_2c29_a36b;

const STUDIO_CACHE_STEM: &str = "studio-license";

#[derive(Debug, Clone)]
pub struct LicenseManager {
    pub hwid: String,
    registry_url: String,
    pubkey_hex: String,
    cache_dir: PathBuf,
}

impl Default for LicenseManager {
    fn default() -> Self {
        Self::new()
    }
}

impl LicenseManager {
    pub fn new() -> Self {
        Self::with_config(
            default_studio_registry_url(),
            OFFICIAL_LICENSE_PUBKEY_HEX,
            Self::cache_dir_path(),
            Self::get_hwid(),
        )
    }

    pub fn with_config(
        registry_url: impl Into<String>,
        pubkey_hex: impl Into<String>,
        cache_dir: impl Into<PathBuf>,
        hwid: impl Into<String>,
    ) -> Self {
        Self {
            hwid: hwid.into(),
            registry_url: registry_url.into(),
            pubkey_hex: pubkey_hex.into(),
            cache_dir: cache_dir.into(),
        }
    }

    /// Returns the canonical uppercase hardware identifier from `synaptix-license-core`.
    pub fn get_hwid() -> String {
        get_canonical_hwid()
    }

    pub fn canonical_hwid(&self) -> &str {
        &self.hwid
    }

    pub fn masked_hwid(&self) -> String {
        mask_hwid(&self.hwid)
    }

    pub fn license_file_path() -> PathBuf {
        AppSettings::appdata_dir().join("license.dat")
    }

    pub fn cache_dir_path() -> PathBuf {
        AppSettings::appdata_dir().join("license")
    }

    pub fn signed_cache(&self) -> SignedCache {
        SignedCache::new(&self.cache_dir, STUDIO_CACHE_STEM)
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

    /// Deletes `license.dat` only. Never removes the monotonic revision floor (`.rev`).
    pub fn delete_local_key(&self) -> std::io::Result<()> {
        let path = Self::license_file_path();
        if path.exists() {
            fs::remove_file(path)?;
        }
        Ok(())
    }

    pub fn verify_license(&self, key: &str) -> StudioVerifyResult {
        let trimmed = key.trim();
        if trimmed.is_empty() {
            return Self::empty_key_result();
        }
        let cache = self.signed_cache();
        verify_studio_online(
            &self.registry_url,
            &self.pubkey_hex,
            trimmed,
            &self.hwid,
            Some(&cache),
            Some(DEFAULT_STUDIO_GRACE_HOURS),
        )
    }

    pub fn verify_license_at(&self, key: &str, now_unix: u64) -> StudioVerifyResult {
        let trimmed = key.trim();
        if trimmed.is_empty() {
            return Self::empty_key_result();
        }
        let cache = self.signed_cache();
        verify_studio_online_at(
            &self.registry_url,
            &self.pubkey_hex,
            trimmed,
            &self.hwid,
            Some(&cache),
            Some(DEFAULT_STUDIO_GRACE_HOURS),
            now_unix,
        )
    }

    pub fn verify_signed_bytes_at(
        &self,
        fetched: Option<(&[u8], &str)>,
        key: &str,
        now_unix: u64,
    ) -> StudioVerifyResult {
        let cache = self.signed_cache();
        resolve_studio_license_at(
            fetched,
            &self.pubkey_hex,
            key.trim(),
            &self.hwid,
            Some(&cache),
            Some(DEFAULT_STUDIO_GRACE_HOURS),
            now_unix,
        )
    }

    fn empty_key_result() -> StudioVerifyResult {
        StudioVerifyResult {
            outcome: VerifyOutcome::InvalidKey,
            entry: None,
            revision: None,
            cached_at: None,
            message: VerifyOutcome::InvalidKey.ui_message().to_string(),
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
