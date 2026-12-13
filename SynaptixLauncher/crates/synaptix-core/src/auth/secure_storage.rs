//! Remembered logins in Windows Credential Manager (DPAPI-backed) with zeroized memory.
use std::collections::HashMap;
use std::sync::Mutex;

use super::credentials::{Credentials, Secret};

#[derive(Debug, thiserror::Error)]
#[error("credential store failed: {0}")]
pub struct StoreError(pub String);

pub trait CredentialStore: Send + Sync {
    fn load(&self) -> Result<Option<Credentials>, StoreError>;
    fn save(&self, account: &str, password: &Secret) -> Result<(), StoreError>;
    fn clear(&self) -> Result<(), StoreError>;
    fn load_for(&self, account: &str) -> Result<Option<Secret>, StoreError>;
    fn save_for(&self, account: &str, password: &Secret) -> Result<(), StoreError>;
    fn delete_for(&self, account: &str) -> Result<(), StoreError>;
}

#[derive(Default)]
struct MemInner {
    legacy: Option<(String, String)>,
    slots: HashMap<String, String>,
}

/// Test double, also the fallback on platforms without a native store.
#[derive(Default)]
pub struct MemoryStore(Mutex<MemInner>);

impl CredentialStore for MemoryStore {
    fn load(&self) -> Result<Option<Credentials>, StoreError> {
        let held = self.0.lock().expect("store lock");
        Ok(held.legacy.as_ref().map(|(a, p)| Credentials { account: a.clone(), password: Secret::new(p.clone()) }))
    }

    fn save(&self, account: &str, password: &Secret) -> Result<(), StoreError> {
        self.0.lock().expect("store lock").legacy = Some((account.to_owned(), password.expose().to_owned()));
        Ok(())
    }

    fn clear(&self) -> Result<(), StoreError> {
        self.0.lock().expect("store lock").legacy = None;
        Ok(())
    }

    fn load_for(&self, account: &str) -> Result<Option<Secret>, StoreError> {
        let key = account.trim().to_ascii_lowercase();
        let held = self.0.lock().expect("store lock");
        Ok(held.slots.get(&key).map(|p| Secret::new(p.clone())))
    }

    fn save_for(&self, account: &str, password: &Secret) -> Result<(), StoreError> {
        let key = account.trim().to_ascii_lowercase();
        self.0.lock().expect("store lock").slots.insert(key, password.expose().to_owned());
        Ok(())
    }

    fn delete_for(&self, account: &str) -> Result<(), StoreError> {
        let key = account.trim().to_ascii_lowercase();
        self.0.lock().expect("store lock").slots.remove(&key);
        Ok(())
    }
}

#[cfg(windows)]
mod wincred;
#[cfg(windows)]
pub use wincred::WindowsStore;

/// The store the launcher uses on this platform.
pub fn default_store() -> Box<dyn CredentialStore> {
    #[cfg(windows)]
    return Box::new(WindowsStore::new());
    #[cfg(not(windows))]
    Box::new(MemoryStore::default())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip_and_clear() {
        let s = MemoryStore::default();
        assert!(s.load().unwrap().is_none());
        s.save("tester", &Secret::new("pw".into())).unwrap();
        let got = s.load().unwrap().unwrap();
        assert_eq!((got.account.as_str(), got.password.expose()), ("tester", "pw"));
        s.clear().unwrap();
        assert!(s.load().unwrap().is_none());

        s.save_for("Hero1", &Secret::new("pw2".into())).unwrap();
        assert_eq!(s.load_for("hero1").unwrap().unwrap().expose(), "pw2");
        s.delete_for("Hero1").unwrap();
        assert!(s.load_for("Hero1").unwrap().is_none());
    }
}
