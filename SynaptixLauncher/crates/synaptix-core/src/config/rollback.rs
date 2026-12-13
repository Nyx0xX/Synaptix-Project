//! Anti-rollback enforcement for signed remote config and patch manifests.
use std::path::Path;
use std::time::{SystemTime, UNIX_EPOCH};

pub fn now_unix() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

/// Rejects documents with a non-zero `expires_at` strictly in the past.
pub fn check_expiry(expires_at: u64, now: u64) -> Result<(), String> {
    if expires_at > 0 && now > expires_at {
        return Err(format!("expired at {expires_at} (now {now})"));
    }
    Ok(())
}

/// Rejects revisions lower than the highest previously seen `min_revision`.
pub fn check_revision(revision: u64, min_revision: u64) -> Result<(), String> {
    if revision < min_revision {
        return Err(format!("rollback rejected: revision {revision} < {min_revision}"));
    }
    Ok(())
}

pub fn load_floor(path: &Path) -> u64 {
    std::fs::read_to_string(path)
        .ok()
        .and_then(|s| s.trim().parse::<u64>().ok())
        .unwrap_or(0)
}

pub fn save_floor(path: &Path, revision: u64) {
    if revision <= load_floor(path) {
        return;
    }
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    let _ = std::fs::write(path, revision.to_string());
}

/// Enforces expiry and monotonic revision against `floor_path`, updating the floor on advance.
pub fn enforce(revision: u64, expires_at: u64, floor_path: &Path, now: u64) -> Result<(), String> {
    check_expiry(expires_at, now)?;
    let floor = load_floor(floor_path);
    check_revision(revision, floor)?;
    if revision > floor {
        save_floor(floor_path, revision);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn enforces_expiry_and_monotonic_revision() {
        let dir = tempfile::tempdir().unwrap();
        let floor = dir.path().join("remote.rev");
        assert!(enforce(5, 2000, &floor, 1000).is_ok());
        assert_eq!(load_floor(&floor), 5);
        assert!(enforce(5, 2000, &floor, 1500).is_ok());
        assert!(enforce(4, 2000, &floor, 1500).is_err());
        assert!(enforce(6, 1400, &floor, 1500).is_err());
        assert!(enforce(0, 0, &dir.path().join("fresh.rev"), 1500).is_ok());
    }
}
