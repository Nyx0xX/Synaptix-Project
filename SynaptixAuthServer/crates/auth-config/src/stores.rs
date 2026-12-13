//! Persistent JSON stores for `TrafficGuard` firewall rules and `Launcher Hub` signed remote config.

use std::path::Path;

use auth_crypto::ed25519_sign::{generate_keypair_hex, public_key_hex_from_secret_hex, sign_hex};
use serde::{Deserialize, Serialize};

use crate::ConfigError;

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct FirewallRulesStore {
    pub blocked_ips: Vec<String>,
    pub whitelist_cidrs: Vec<String>,
    pub dev_allowed_cidrs: Vec<String>,
}

impl FirewallRulesStore {
    pub fn load_or_default(path: &Path) -> Self {
        Self::load_reporting(path).0
    }

    /// Loads the store; an unparseable file is copied to `<name>.corrupt` and reported
    /// instead of being silently replaced by an empty rule set.
    pub fn load_reporting(path: &Path) -> (Self, Option<String>) {
        let Ok(text) = std::fs::read_to_string(path) else {
            return (Self::default(), None);
        };
        match serde_json::from_str::<Self>(&text) {
            Ok(parsed) => (parsed, None),
            Err(e) => {
                let kept = preserve_corrupt(path);
                (
                    Self::default(),
                    Some(format!(
                        "{} is not valid JSON ({e}); starting with empty firewall rules, original kept at {}",
                        path.display(),
                        kept.display()
                    )),
                )
            }
        }
    }

    pub fn save(&self, path: &Path) -> Result<(), ConfigError> {
        let json = serde_json::to_string_pretty(self)?;
        write_atomic(path, json.as_bytes())?;
        Ok(())
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct RemoteNewsItem {
    pub tag: String,
    pub date: String,
    pub title: String,
    pub body: String,
    pub url: String,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct RemoteGateEntry {
    pub name: String,
    pub ip: String,
    pub port: u16,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherUpdateSpec {
    pub version: String,
    pub url: String,
    pub size: u64,
    pub sha256: String,
}

/// 1:1 compatible with `Synaptix Launcher/crates/synaptix-core/src/config/remote.rs`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherRemoteConfig {
    pub theme: Option<String>,
    pub news: Vec<RemoteNewsItem>,
    pub gates: Vec<RemoteGateEntry>,
    pub login_ip: Option<String>,
    pub login_port: Option<u16>,
    pub patch_url: Option<String>,
    pub race_online_url: Option<String>,
    pub website_url: Option<String>,
    pub discord_url: Option<String>,
    pub support_url: Option<String>,
    pub register_url: Option<String>,
    pub forgot_url: Option<String>,
    pub launcher_version: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub launcher_update: Option<LauncherUpdateSpec>,
}

impl Default for LauncherRemoteConfig {
    fn default() -> Self {
        Self {
            theme: Some("ether-of-heaven".into()),
            news: vec![RemoteNewsItem {
                tag: "SYSTEM".into(),
                date: "2026-11-26".into(),
                title: "Synaptix AuthServer Online".into(),
                body: "Unified Rust authentication gateway active.".into(),
                url: String::new(),
            }],
            gates: vec![RemoteGateEntry {
                name: "Main Gate".into(),
                ip: "127.0.0.1".into(),
                port: 10001,
            }],
            login_ip: Some("127.0.0.1".into()),
            login_port: Some(10001),
            patch_url: Some("http://127.0.0.1:28080/patches".into()),
            race_online_url: Some("http://127.0.0.1:28080/launcher/race-online.json".into()),
            website_url: None,
            discord_url: Some("https://discord.gg/9UaGDGg7CR".into()),
            support_url: None,
            register_url: None,
            forgot_url: None,
            launcher_version: None,
            launcher_update: None,
        }
    }
}

#[derive(Debug, Clone)]
pub struct SignedLauncherHub {
    pub config: LauncherRemoteConfig,
    pub json_bytes: Vec<u8>,
    pub sig_hex: String,
    pub public_key_hex: String,
    pub load_warnings: Vec<String>,
    secret_key_hex: String,
}

impl SignedLauncherHub {
    pub fn load_or_init(cfg_path: &Path, key_path: &Path) -> Result<Self, ConfigError> {
        let mut load_warnings = Vec::new();
        let secret_key_hex = match std::fs::read_to_string(key_path) {
            Ok(s) => {
                let trimmed = s.trim().to_owned();
                if public_key_hex_from_secret_hex(&trimmed).is_err() {
                    return Err(ConfigError::InvalidKeyFile(key_path.display().to_string()));
                }
                trimmed
            }
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
                let (sk, _) = generate_keypair_hex();
                write_atomic(key_path, sk.as_bytes())?;
                sk
            }
            Err(e) => return Err(e.into()),
        };

        let config = match std::fs::read(cfg_path) {
            Ok(bytes) => match serde_json::from_slice(&bytes) {
                Ok(cfg) => cfg,
                Err(e) => {
                    let kept = preserve_corrupt(cfg_path);
                    load_warnings.push(format!(
                        "{} is not valid JSON ({e}); serving the default launcher config, original kept at {}",
                        cfg_path.display(),
                        kept.display()
                    ));
                    LauncherRemoteConfig::default()
                }
            },
            Err(_) => LauncherRemoteConfig::default(),
        };

        let public_key_hex = public_key_hex_from_secret_hex(&secret_key_hex)?;
        let json_bytes = serde_json::to_vec_pretty(&config)?;
        let sig_hex = sign_hex(&secret_key_hex, &json_bytes)?;

        if !cfg_path.exists() {
            write_atomic(cfg_path, &json_bytes)?;
            let sig_path = cfg_path.with_extension("json.sig");
            write_atomic(&sig_path, sig_hex.as_bytes())?;
        }

        Ok(Self {
            config,
            json_bytes,
            sig_hex,
            public_key_hex,
            load_warnings,
            secret_key_hex,
        })
    }

    pub fn update_and_sign(
        &mut self,
        new_cfg: LauncherRemoteConfig,
        cfg_path: &Path,
    ) -> Result<(), ConfigError> {
        let json_bytes = serde_json::to_vec_pretty(&new_cfg)?;
        let sig_hex = sign_hex(&self.secret_key_hex, &json_bytes)?;
        write_atomic(cfg_path, &json_bytes)?;
        write_atomic(&cfg_path.with_extension("json.sig"), sig_hex.as_bytes())?;
        self.config = new_cfg;
        self.json_bytes = json_bytes;
        self.sig_hex = sig_hex;
        Ok(())
    }

    pub fn rotate_keypair(
        &mut self,
        cfg_path: &Path,
        key_path: &Path,
    ) -> Result<String, ConfigError> {
        let (sk, pk) = generate_keypair_hex();
        write_atomic(key_path, sk.as_bytes())?;
        self.secret_key_hex = sk;
        self.public_key_hex = pk.clone();
        let sig_hex = sign_hex(&self.secret_key_hex, &self.json_bytes)?;
        write_atomic(&cfg_path.with_extension("json.sig"), sig_hex.as_bytes())?;
        self.sig_hex = sig_hex;
        Ok(pk)
    }
}

/// Writes `bytes` to a sibling temp file and renames it over `path`, so a crash
/// mid-write never leaves a truncated store behind.
pub fn write_atomic(path: &Path, bytes: &[u8]) -> Result<(), std::io::Error> {
    if let Some(parent) = path.parent() {
        if !parent.as_os_str().is_empty() {
            std::fs::create_dir_all(parent)?;
        }
    }
    // Unique per writer, so two writers racing on the same target never share a temp file.
    static SEQ: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
    let seq = SEQ.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
    let mut tmp = path.as_os_str().to_owned();
    tmp.push(format!(".{}.{seq}.tmp", std::process::id()));
    let tmp = std::path::PathBuf::from(tmp);
    std::fs::write(&tmp, bytes)?;
    std::fs::rename(&tmp, path).inspect_err(|_| {
        let _ = std::fs::remove_file(&tmp);
    })
}

fn preserve_corrupt(path: &Path) -> std::path::PathBuf {
    let mut kept = path.as_os_str().to_owned();
    kept.push(".corrupt");
    let kept = std::path::PathBuf::from(kept);
    let _ = std::fs::copy(path, &kept);
    kept
}
