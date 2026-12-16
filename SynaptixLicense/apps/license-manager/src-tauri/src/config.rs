use std::fs;
use std::path::{Component, Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ManagerConfig {
    pub repo_path: String,
    pub signing_key_path: String,
}

impl Default for ManagerConfig {
    fn default() -> Self {
        Self {
            repo_path: default_repo_path().to_string_lossy().into_owned(),
            signing_key_path: default_signing_key_path().to_string_lossy().into_owned(),
        }
    }
}

pub fn user_home_dir() -> PathBuf {
    if let Some(profile) = std::env::var_os("USERPROFILE") {
        if !profile.is_empty() {
            return PathBuf::from(profile);
        }
    }
    if let Some(home) = std::env::var_os("HOME") {
        if !home.is_empty() {
            return PathBuf::from(home);
        }
    }
    std::env::current_dir().unwrap_or_else(|_| PathBuf::from("."))
}

pub fn default_signing_key_path() -> PathBuf {
    user_home_dir()
        .join(".synaptix-keys")
        .join("license-master.key")
}

pub fn default_repo_path() -> PathBuf {
    user_home_dir().join("synaptix-licenses")
}

pub fn default_app_data_dir() -> PathBuf {
    if let Some(appdata) = std::env::var_os("APPDATA") {
        if !appdata.is_empty() {
            return PathBuf::from(appdata).join("SynaptixLicenseManager");
        }
    }
    user_home_dir()
        .join("AppData")
        .join("Roaming")
        .join("SynaptixLicenseManager")
}

pub fn default_config_path() -> PathBuf {
    default_app_data_dir().join("config.json")
}

pub fn default_vault_path() -> PathBuf {
    default_app_data_dir().join("vault.json")
}

pub fn now_unix_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

pub fn mask_hwid_display(hwid: &str) -> String {
    let trimmed = hwid.trim();
    let chars: Vec<char> = trimmed.chars().collect();
    if chars.is_empty() {
        return String::new();
    }
    if chars.len() <= 4 {
        return "*".repeat(chars.len());
    }
    if chars.len() <= 8 {
        let prefix: String = chars[..2].iter().collect();
        let suffix: String = chars[chars.len() - 2..].iter().collect();
        return format!("{prefix}****{suffix}");
    }
    let prefix: String = chars[..4].iter().collect();
    let suffix: String = chars[chars.len() - 4..].iter().collect();
    format!("{prefix}••••{suffix}")
}

/// Normalizes a path lexically without requiring it to exist on disk.
fn normalize_lexical(path: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                out.pop();
            }
            other => out.push(other.as_os_str()),
        }
    }
    out
}

fn path_to_comparable(path: &Path) -> String {
    let abs = if path.is_absolute() {
        normalize_lexical(path)
    } else if let Ok(cwd) = std::env::current_dir() {
        normalize_lexical(&cwd.join(path))
    } else {
        normalize_lexical(path)
    };
    let s = abs.to_string_lossy().replace('/', "\\");
    let trimmed = s.trim_end_matches('\\');
    if cfg!(windows) {
        trimmed.to_ascii_lowercase()
    } else {
        trimmed.to_string()
    }
}

/// Ensures that sensitive files (private signing keys, local operator vault) are never
/// stored inside the configured license repository or inside any Git repository worktree.
pub fn ensure_path_outside_git_repo(
    sensitive_path: &Path,
    configured_repo_path: Option<&Path>,
    label: &str,
) -> Result<(), String> {
    let target_cmp = path_to_comparable(sensitive_path);

    if let Some(repo) = configured_repo_path {
        if !repo.as_os_str().is_empty() {
            let repo_cmp = path_to_comparable(repo);
            if !repo_cmp.is_empty()
                && (target_cmp == repo_cmp
                    || target_cmp.starts_with(&format!("{repo_cmp}\\")))
            {
                return Err(format!(
                    "Security violation: {label} ({}) must never reside inside the license repository ({}).",
                    sensitive_path.display(),
                    repo.display()
                ));
            }
        }
    }

    let abs = if sensitive_path.is_absolute() {
        normalize_lexical(sensitive_path)
    } else if let Ok(cwd) = std::env::current_dir() {
        normalize_lexical(&cwd.join(sensitive_path))
    } else {
        normalize_lexical(sensitive_path)
    };

    let mut cursor = abs.parent();
    while let Some(dir) = cursor {
        if dir.join(".git").exists() {
            return Err(format!(
                "Security violation: {label} ({}) must never reside inside a Git repository ({}).",
                sensitive_path.display(),
                dir.display()
            ));
        }
        cursor = dir.parent();
    }

    Ok(())
}

impl ManagerConfig {
    pub fn load(path: &Path) -> Result<Self, String> {
        if !path.exists() {
            return Ok(Self::default());
        }
        let raw = fs::read_to_string(path)
            .map_err(|e| format!("Failed to read config {}: {e}", path.display()))?;
        let mut cfg: Self = serde_json::from_str(&raw)
            .map_err(|e| format!("Failed to parse config {}: {e}", path.display()))?;
        if cfg.signing_key_path.trim().is_empty() {
            cfg.signing_key_path = default_signing_key_path().to_string_lossy().into_owned();
        }
        Ok(cfg)
    }

    pub fn save(&self, path: &Path) -> Result<(), String> {
        ensure_path_outside_git_repo(path, None, "manager config")?;
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent).map_err(|e| {
                format!(
                    "Failed to create config directory {}: {e}",
                    parent.display()
                )
            })?;
        }
        let mut text = serde_json::to_string_pretty(self)
            .map_err(|e| format!("Failed to serialize config: {e}"))?;
        text = text.replace("\r\n", "\n");
        if !text.ends_with('\n') {
            text.push('\n');
        }
        write_atomic_lf(path, text.as_bytes())
    }
}

pub fn write_atomic_lf(path: &Path, bytes: &[u8]) -> Result<(), String> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)
            .map_err(|e| format!("Failed to create directory {}: {e}", parent.display()))?;
    }
    let mut tmp_os = path.as_os_str().to_os_string();
    tmp_os.push(".tmp");
    let tmp = PathBuf::from(tmp_os);
    fs::write(&tmp, bytes)
        .map_err(|e| format!("Failed to write temp file {}: {e}", tmp.display()))?;
    if path.exists() {
        if let Err(rename_err) = fs::rename(&tmp, path) {
            // Fallback for Windows when target already exists and rename cannot replace.
            let _ = fs::remove_file(path);
            fs::rename(&tmp, path).map_err(|e| {
                let _ = fs::remove_file(&tmp);
                format!(
                    "Failed to replace {} (first error: {rename_err}; retry error: {e})",
                    path.display()
                )
            })?;
        }
    } else {
        fs::rename(&tmp, path).map_err(|e| {
            let _ = fs::remove_file(&tmp);
            format!("Failed to finalize {}: {e}", path.display())
        })?;
    }
    Ok(())
}
