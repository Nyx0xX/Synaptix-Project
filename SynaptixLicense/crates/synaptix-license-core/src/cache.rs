//! Signed local offline grace cache and monotonic anti-rollback revision floor.
//!
//! Stores four files inside `cache_dir` using a caller-selected `stem` (e.g. `"license"`):
//! - `<stem>.json`: exact signed raw JSON bytes
//! - `<stem>.sig`: detached lowercase hex Ed25519 signature
//! - `<stem>.meta`: JSON metadata containing `fetched_at` (Unix seconds)
//! - `<stem>.rev`: monotonic `u64` revision floor preventing downgrade/rollback attacks
//!
//! Every cache read re-verifies the Ed25519 signature over `<stem>.json` before parsing.

use std::fs;
use std::io::ErrorKind;
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};
use thiserror::Error;

use crate::crypto::{verify_detached_signature, CryptoError};

/// Metadata persisted alongside a verified cached license document.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct CacheMeta {
    pub fetched_at: u64,
}

/// Verified raw payload loaded from a [`SignedCache`].
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CachedPayload {
    pub raw_json: Vec<u8>,
    pub sig_hex: String,
    pub fetched_at: u64,
}

/// Errors produced while reading, verifying, or writing the signed offline cache.
#[derive(Debug, Error)]
pub enum CacheError {
    /// No cached license files exist on disk.
    #[error("no cached license found")]
    NotFound,

    /// Underlying filesystem error.
    #[error("cache I/O error: {0}")]
    Io(#[from] std::io::Error),

    /// Cached `.meta` file could not be parsed.
    #[error("corrupted cache metadata: {0}")]
    InvalidMeta(#[from] serde_json::Error),

    /// Cached `.rev` file exists but is not a valid `u64` (fails closed).
    #[error("corrupted revision floor file")]
    CorruptRevisionFloor,

    /// Cached JSON failed Ed25519 signature verification (tampered or wrong public key).
    #[error("cached license failed signature verification: {0}")]
    SignatureInvalid(#[from] CryptoError),

    /// System clock is earlier than `fetched_at`.
    #[error("system clock rollback detected (now {now_unix} < cached fetched_at {fetched_at})")]
    ClockRollback { fetched_at: u64, now_unix: u64 },

    /// Offline grace period has elapsed since `fetched_at`.
    #[error("offline grace window of {grace_hours}h expired (fetched_at={fetched_at}, now={now_unix})")]
    GraceExpired {
        fetched_at: u64,
        now_unix: u64,
        grace_hours: u32,
    },

    /// Document revision is lower than the persisted monotonic floor.
    #[error("license revision rollback detected: revision {revision} < floor {floor}")]
    RollbackDetected { revision: u64, floor: u64 },
}

/// Manages a signed local offline grace cache and monotonic revision floor on disk.
#[derive(Debug, Clone)]
pub struct SignedCache {
    dir: PathBuf,
    stem: String,
}

impl SignedCache {
    /// Creates a cache handle rooted at `dir` with file stem `stem` (e.g. `"license"`).
    pub fn new(dir: impl Into<PathBuf>, stem: impl Into<String>) -> Self {
        Self {
            dir: dir.into(),
            stem: stem.into(),
        }
    }

    /// Returns the directory containing cached license files.
    pub fn dir(&self) -> &Path {
        &self.dir
    }

    /// Returns `<dir>/<stem>.json`.
    pub fn json_path(&self) -> PathBuf {
        self.dir.join(format!("{}.json", self.stem))
    }

    /// Returns `<dir>/<stem>.sig`.
    pub fn sig_path(&self) -> PathBuf {
        self.dir.join(format!("{}.sig", self.stem))
    }

    /// Returns `<dir>/<stem>.meta`.
    pub fn meta_path(&self) -> PathBuf {
        self.dir.join(format!("{}.meta", self.stem))
    }

    /// Returns `<dir>/<stem>.rev`.
    pub fn rev_path(&self) -> PathBuf {
        self.dir.join(format!("{}.rev", self.stem))
    }

    /// Reads the monotonic revision floor (`0` if `<stem>.rev` does not yet exist).
    ///
    /// Fails closed with [`CacheError::CorruptRevisionFloor`] if `<stem>.rev` exists but
    /// contains non-numeric/corrupted content.
    pub fn load_revision_floor(&self) -> Result<u64, CacheError> {
        match fs::read_to_string(self.rev_path()) {
            Ok(raw) => raw
                .trim()
                .parse::<u64>()
                .map_err(|_| CacheError::CorruptRevisionFloor),
            Err(err) if err.kind() == ErrorKind::NotFound => Ok(0),
            Err(err) => Err(CacheError::Io(err)),
        }
    }

    /// Enforces `revision >= floor` against the persisted monotonic revision floor.
    pub fn check_revision(&self, revision: u64) -> Result<(), CacheError> {
        let floor = self.load_revision_floor()?;
        if revision < floor {
            return Err(CacheError::RollbackDetected { revision, floor });
        }
        Ok(())
    }

    /// Advances `<stem>.rev` monotonically whenever `revision` exceeds the persisted floor.
    pub fn update_revision_floor(&self, revision: u64) -> Result<(), CacheError> {
        let floor = self.load_revision_floor()?;
        if revision <= floor && self.rev_path().exists() {
            return Ok(());
        }
        fs::create_dir_all(&self.dir)?;
        fs::write(self.rev_path(), format!("{revision}\n"))?;
        Ok(())
    }

    /// Persists a freshly verified `(raw_json, sig_hex)` pair, updates `<stem>.meta`, and
    /// monotonically advances `<stem>.rev`.
    pub fn write_verified(
        &self,
        raw_json: &[u8],
        sig_hex: &str,
        revision: u64,
        fetched_at: u64,
    ) -> Result<(), CacheError> {
        self.check_revision(revision)?;
        fs::create_dir_all(&self.dir)?;
        fs::write(self.json_path(), raw_json)?;
        fs::write(self.sig_path(), format!("{}\n", sig_hex.trim()))?;
        let meta = serde_json::to_string(&CacheMeta { fetched_at })?;
        fs::write(self.meta_path(), format!("{meta}\n"))?;
        self.update_revision_floor(revision)?;
        Ok(())
    }

    /// Reads `<stem>.json`, `<stem>.sig`, and `<stem>.meta`, immediately re-verifying the
    /// Ed25519 signature over the exact cached JSON bytes and checking for clock rollback.
    pub fn read_verified_raw(
        &self,
        pubkey_hex: &str,
        now_unix: u64,
    ) -> Result<CachedPayload, CacheError> {
        let raw_json = match fs::read(self.json_path()) {
            Ok(bytes) => bytes,
            Err(err) if err.kind() == ErrorKind::NotFound => return Err(CacheError::NotFound),
            Err(err) => return Err(CacheError::Io(err)),
        };

        let sig_hex = match fs::read_to_string(self.sig_path()) {
            Ok(sig) => sig,
            Err(err) if err.kind() == ErrorKind::NotFound => return Err(CacheError::NotFound),
            Err(err) => return Err(CacheError::Io(err)),
        };

        let meta_raw = match fs::read_to_string(self.meta_path()) {
            Ok(meta) => meta,
            Err(err) if err.kind() == ErrorKind::NotFound => return Err(CacheError::NotFound),
            Err(err) => return Err(CacheError::Io(err)),
        };

        // Re-verify Ed25519 signature over exact cached bytes before trusting anything.
        verify_detached_signature(&raw_json, &sig_hex, pubkey_hex)?;

        let meta: CacheMeta = serde_json::from_str(&meta_raw)?;
        if now_unix < meta.fetched_at {
            return Err(CacheError::ClockRollback {
                fetched_at: meta.fetched_at,
                now_unix,
            });
        }

        Ok(CachedPayload {
            raw_json,
            sig_hex: sig_hex.trim().to_string(),
            fetched_at: meta.fetched_at,
        })
    }
}

/// Validates that `now_unix` is not earlier than `fetched_at` and remains within `grace_hours`.
pub fn check_grace_window(
    fetched_at: u64,
    now_unix: u64,
    grace_hours: u32,
) -> Result<(), CacheError> {
    if now_unix < fetched_at {
        return Err(CacheError::ClockRollback {
            fetched_at,
            now_unix,
        });
    }
    let max_age_secs = u64::from(grace_hours).saturating_mul(3600);
    if now_unix - fetched_at > max_age_secs {
        return Err(CacheError::GraceExpired {
            fetched_at,
            now_unix,
            grace_hours,
        });
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::crypto::{generate_seed_hex, sign_bytes};

    #[test]
    fn cache_roundtrip_tamper_grace_and_monotonic_floor() {
        let dir = tempfile::tempdir().unwrap();
        let cache = SignedCache::new(dir.path(), "license");
        let (seed, pubkey) = generate_seed_hex().unwrap();

        let json = br#"{"schema":1,"revision":5}"#;
        let sig = sign_bytes(json, &seed).unwrap();

        cache.write_verified(json, &sig, 5, 1_000_000).unwrap();
        assert_eq!(cache.load_revision_floor().unwrap(), 5);
        assert!(cache.check_revision(5).is_ok());
        assert!(matches!(
            cache.check_revision(4),
            Err(CacheError::RollbackDetected {
                revision: 4,
                floor: 5
            })
        ));

        let loaded = cache.read_verified_raw(&pubkey, 1_003_600).unwrap();
        assert_eq!(loaded.raw_json, json);
        assert_eq!(loaded.fetched_at, 1_000_000);
        assert!(check_grace_window(loaded.fetched_at, 1_003_600, 24).is_ok());
        assert!(matches!(
            check_grace_window(loaded.fetched_at, 1_000_000 + 24 * 3600 + 1, 24),
            Err(CacheError::GraceExpired { .. })
        ));
        assert!(matches!(
            cache.read_verified_raw(&pubkey, 999_999),
            Err(CacheError::ClockRollback { .. })
        ));

        // Tampering with cached JSON must fail signature verification on read.
        fs::write(cache.json_path(), br#"{"schema":1,"revision":99}"#).unwrap();
        assert!(matches!(
            cache.read_verified_raw(&pubkey, 1_000_100),
            Err(CacheError::SignatureInvalid(_))
        ));
    }
}
