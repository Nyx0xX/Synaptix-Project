//! Multi-account MRU index (up to 5 accounts) paired with DPAPI `CredentialStore` slots.
//! No passwords are ever written to disk; only account names live in `saved_accounts.json`.
use std::fs;
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use super::credentials::Secret;
use super::secure_storage::{CredentialStore, StoreError};

pub const MAX_SAVED_ACCOUNTS: usize = 5;

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct SavedAccountsIndex {
    pub active: Option<String>,
    pub accounts: Vec<String>,
}

pub fn index_path(exe_dir: &Path) -> PathBuf {
    if let Ok(local) = std::env::var("LOCALAPPDATA") {
        let t = local.trim();
        if !t.is_empty() {
            return PathBuf::from(t).join("SynaptixLauncher").join("saved_accounts.json");
        }
    }
    exe_dir.join("Synaptix").join("Launcher").join("saved_accounts.json")
}

pub fn load_index(path: &Path) -> SavedAccountsIndex {
    let Ok(raw) = fs::read_to_string(path) else {
        return SavedAccountsIndex::default();
    };
    serde_json::from_str::<SavedAccountsIndex>(&raw).unwrap_or_default()
}

pub fn save_index(path: &Path, idx: &SavedAccountsIndex) -> Result<(), StoreError> {
    if let Some(parent) = path.parent() {
        if !parent.as_os_str().is_empty() {
            fs::create_dir_all(parent).map_err(|e| StoreError(e.to_string()))?;
        }
    }
    let json = serde_json::to_string_pretty(idx).map_err(|e| StoreError(e.to_string()))?;
    fs::write(path, json).map_err(|e| StoreError(e.to_string()))
}

pub fn migrate_if_needed(path: &Path, store: &dyn CredentialStore) {
    if path.is_file() {
        return;
    }
    if let Ok(Some(cred)) = store.load() {
        if store.save_for(&cred.account, &cred.password).is_ok() {
            let idx = SavedAccountsIndex {
                active: Some(cred.account.clone()),
                accounts: vec![cred.account],
            };
            let _ = save_index(path, &idx);
            let _ = store.clear();
        }
    }
}

pub fn list_at(path: &Path, store: &dyn CredentialStore) -> SavedAccountsIndex {
    migrate_if_needed(path, store);
    load_index(path)
}

pub fn remember_at(
    path: &Path,
    store: &dyn CredentialStore,
    account: &str,
    password: &Secret,
) -> Result<SavedAccountsIndex, StoreError> {
    migrate_if_needed(path, store);
    let clean = account.trim();
    if clean.is_empty() {
        return Ok(load_index(path));
    }
    store.save_for(clean, password)?;
    let mut idx = load_index(path);
    idx.accounts.retain(|a| !a.eq_ignore_ascii_case(clean));
    idx.accounts.insert(0, clean.to_owned());
    while idx.accounts.len() > MAX_SAVED_ACCOUNTS {
        if let Some(evicted) = idx.accounts.pop() {
            let _ = store.delete_for(&evicted);
        }
    }
    idx.active = Some(clean.to_owned());
    save_index(path, &idx)?;
    Ok(idx)
}

pub fn forget_at(
    path: &Path,
    store: &dyn CredentialStore,
    account: &str,
) -> Result<SavedAccountsIndex, StoreError> {
    migrate_if_needed(path, store);
    let clean = account.trim();
    store.delete_for(clean)?;
    let mut idx = load_index(path);
    idx.accounts.retain(|a| !a.eq_ignore_ascii_case(clean));
    if idx.active.as_deref().is_some_and(|a| a.eq_ignore_ascii_case(clean)) {
        idx.active = idx.accounts.first().cloned();
    }
    save_index(path, &idx)?;
    Ok(idx)
}

pub fn resolve_secret_at(path: &Path, store: &dyn CredentialStore, account: &str) -> Result<Option<Secret>, StoreError> {
    migrate_if_needed(path, store);
    store.load_for(account)
}

pub fn list(exe_dir: &Path, store: &dyn CredentialStore) -> SavedAccountsIndex {
    list_at(&index_path(exe_dir), store)
}

pub fn remember(
    exe_dir: &Path,
    store: &dyn CredentialStore,
    account: &str,
    password: &Secret,
) -> Result<SavedAccountsIndex, StoreError> {
    remember_at(&index_path(exe_dir), store, account, password)
}

pub fn forget(exe_dir: &Path, store: &dyn CredentialStore, account: &str) -> Result<SavedAccountsIndex, StoreError> {
    forget_at(&index_path(exe_dir), store, account)
}

pub fn resolve_secret(exe_dir: &Path, store: &dyn CredentialStore, account: &str) -> Result<Option<Secret>, StoreError> {
    resolve_secret_at(&index_path(exe_dir), store, account)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::auth::secure_storage::MemoryStore;

    #[test]
    fn migrates_legacy_and_caps_at_five_accounts() {
        let dir = tempfile::tempdir().unwrap();
        let idx_path = dir.path().join("saved_accounts.json");
        let store = MemoryStore::default();
        store.save("LegacyUser", &Secret::new("oldpw".into())).unwrap();

        let first = list_at(&idx_path, &store);
        assert_eq!(first.active.as_deref(), Some("LegacyUser"));
        assert_eq!(resolve_secret_at(&idx_path, &store, "legacyuser").unwrap().unwrap().expose(), "oldpw");

        for i in 1..=6 {
            remember_at(&idx_path, &store, &format!("Acc{i}"), &Secret::new(format!("pw{i}"))).unwrap();
        }
        let after = list_at(&idx_path, &store);
        assert_eq!(after.accounts.len(), 5);
        assert_eq!(after.active.as_deref(), Some("Acc6"));
        assert!(!after.accounts.iter().any(|a| a == "LegacyUser"));
        assert!(!after.accounts.iter().any(|a| a == "Acc1"));

        let removed = forget_at(&idx_path, &store, "Acc6").unwrap();
        assert_eq!(removed.accounts.len(), 4);
        assert_eq!(removed.active.as_deref(), Some("Acc5"));
    }
}
