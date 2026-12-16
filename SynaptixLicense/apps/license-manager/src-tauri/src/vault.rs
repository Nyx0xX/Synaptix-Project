use std::collections::BTreeMap;
use std::fs;
use std::path::Path;

use serde::{Deserialize, Serialize};

use crate::config::{ensure_path_outside_git_repo, write_atomic_lf};

fn default_vault_version() -> u32 {
    1
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct StudioVaultRecord {
    pub id: String,
    pub label: String,
    pub plaintext_key: String,
    pub plaintext_hwid: String,
    #[serde(default)]
    pub notes: String,
    #[serde(default)]
    pub created_at: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CustomerVaultRecord {
    pub customer_id: String,
    #[serde(default)]
    pub server_hwids: Vec<String>,
    #[serde(default)]
    pub notes: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct OperatorVault {
    #[serde(default = "default_vault_version")]
    pub version: u32,
    #[serde(default)]
    pub studio: BTreeMap<String, StudioVaultRecord>,
    #[serde(default)]
    pub customers: BTreeMap<String, CustomerVaultRecord>,
}

impl Default for OperatorVault {
    fn default() -> Self {
        Self {
            version: default_vault_version(),
            studio: BTreeMap::new(),
            customers: BTreeMap::new(),
        }
    }
}

impl OperatorVault {
    pub fn load(path: &Path) -> Result<Self, String> {
        if !path.exists() {
            return Ok(Self::default());
        }
        let raw = fs::read_to_string(path)
            .map_err(|e| format!("Failed to read local vault {}: {e}", path.display()))?;
        serde_json::from_str(&raw)
            .map_err(|e| format!("Failed to parse local vault {}: {e}", path.display()))
    }

    pub fn save(&self, path: &Path, configured_repo_path: Option<&Path>) -> Result<(), String> {
        ensure_path_outside_git_repo(path, configured_repo_path, "operator vault")?;
        let mut text = serde_json::to_string_pretty(self)
            .map_err(|e| format!("Failed to serialize local vault: {e}"))?;
        text = text.replace("\r\n", "\n");
        if !text.ends_with('\n') {
            text.push('\n');
        }
        write_atomic_lf(path, text.as_bytes())
    }

    /// Collects all sensitive plaintext values from the vault (keys & HWIDs) so publish/dry-run
    /// can guarantee zero accidental plaintext leakage into any published JSON file.
    pub fn sensitive_plaintexts(&self) -> Vec<(String, String)> {
        let mut secrets = Vec::new();
        for rec in self.studio.values() {
            let key = rec.plaintext_key.trim();
            if !key.is_empty() {
                secrets.push((format!("studio key ({})", rec.id), key.to_string()));
            }
            let hwid = rec.plaintext_hwid.trim();
            if hwid.len() >= 6 {
                secrets.push((format!("studio HWID ({})", rec.id), hwid.to_string()));
            }
        }
        for rec in self.customers.values() {
            for hwid in &rec.server_hwids {
                let h = hwid.trim();
                if h.len() >= 6 {
                    secrets.push((
                        format!("customer server HWID ({})", rec.customer_id),
                        h.to_string(),
                    ));
                }
            }
        }
        secrets
    }
}
