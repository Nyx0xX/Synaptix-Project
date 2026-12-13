//! Persistent authentication mode preference (`Native` RF binary TCP vs `SynaptixAuth` HTTP API).
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use super::launcher_ini::ClientEngine;

pub const DEFAULT_AUTH_API_URL: &str = "http://127.0.0.1:28080";

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum AuthMode {
    #[default]
    Native,
    SynaptixAuth,
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum AfterLaunch {
    #[default]
    Close,
    Tray,
    Keep,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AuthModeSettings {
    #[serde(default)]
    pub mode: AuthMode,
    #[serde(default = "default_api_url")]
    pub api_url: String,
    #[serde(default)]
    pub client_engine: ClientEngine,
    #[serde(default)]
    pub after_launch: AfterLaunch,
    #[serde(default)]
    pub preferred_bin: Option<String>,
}

fn default_api_url() -> String {
    DEFAULT_AUTH_API_URL.to_owned()
}

impl Default for AuthModeSettings {
    fn default() -> Self {
        Self {
            mode: AuthMode::Native,
            api_url: default_api_url(),
            client_engine: ClientEngine::Classic,
            after_launch: AfterLaunch::Close,
            preferred_bin: None,
        }
    }
}

pub fn is_valid_api_url(url: &str) -> bool {
    let lower = url.trim().to_ascii_lowercase();
    if let Some(rest) = lower.strip_prefix("https://") {
        return !rest.is_empty();
    }
    if cfg!(debug_assertions) || cfg!(test) {
        return ["http://127.0.0.1", "http://localhost", "http://[::1]"]
            .iter()
            .any(|p| lower.strip_prefix(p).is_some_and(|rest| rest.is_empty() || rest.starts_with([':', '/'])));
    }
    false
}

impl AuthModeSettings {
    pub fn normalized(&self) -> Self {
        let trimmed = self.api_url.trim().trim_end_matches('/');
        let bin = self.preferred_bin.as_deref().map(str::trim).filter(|s| !s.is_empty()).map(str::to_owned);
        Self {
            mode: self.mode,
            api_url: if trimmed.is_empty() {
                default_api_url()
            } else {
                trimmed.to_owned()
            },
            client_engine: self.client_engine,
            after_launch: self.after_launch,
            preferred_bin: bin,
        }
    }

    pub fn validate(&self) -> Result<(), &'static str> {
        if self.mode == AuthMode::SynaptixAuth && !is_valid_api_url(&self.api_url) {
            return Err("auth.invalidUrl");
        }
        Ok(())
    }
}

pub fn settings_path(exe_dir: &Path) -> PathBuf {
    if let Ok(local) = std::env::var("LOCALAPPDATA") {
        let t = local.trim();
        if !t.is_empty() {
            return PathBuf::from(t).join("SynaptixLauncher").join("auth_mode.json");
        }
    }
    exe_dir.join("Synaptix").join("Launcher").join("auth_mode.json")
}

pub fn load_from_path(path: &Path) -> AuthModeSettings {
    let Ok(raw) = std::fs::read_to_string(path) else {
        return AuthModeSettings::default();
    };
    serde_json::from_str::<AuthModeSettings>(&raw)
        .map(|s| s.normalized())
        .unwrap_or_default()
}

pub fn save_to_path(path: &Path, settings: &AuthModeSettings) -> std::io::Result<()> {
    if let Some(parent) = path.parent() {
        if !parent.as_os_str().is_empty() {
            std::fs::create_dir_all(parent)?;
        }
    }
    let norm = settings.normalized();
    let json = serde_json::to_string_pretty(&norm).map_err(std::io::Error::other)?;
    std::fs::write(path, json)
}

pub fn load(exe_dir: &Path) -> AuthModeSettings {
    load_from_path(&settings_path(exe_dir))
}

pub fn save(exe_dir: &Path, settings: &AuthModeSettings) -> std::io::Result<()> {
    save_to_path(&settings_path(exe_dir), settings)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn defaults_to_native_and_round_trips() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("auth_mode.json");
        assert_eq!(load_from_path(&path).mode, AuthMode::Native);

        let cfg = AuthModeSettings {
            mode: AuthMode::SynaptixAuth,
            api_url: "http://127.0.0.1:28080/".into(),
            client_engine: ClientEngine::NextGenX64,
            after_launch: AfterLaunch::Tray,
            preferred_bin: Some("Reforged Faith Online.bin".into()),
        };
        assert!(cfg.validate().is_ok());
        save_to_path(&path, &cfg).unwrap();
        let loaded = load_from_path(&path);
        assert_eq!(loaded.mode, AuthMode::SynaptixAuth);
        assert_eq!(loaded.api_url, "http://127.0.0.1:28080");
        assert_eq!(loaded.client_engine, ClientEngine::NextGenX64);
        assert_eq!(loaded.after_launch, AfterLaunch::Tray);
    }
}
