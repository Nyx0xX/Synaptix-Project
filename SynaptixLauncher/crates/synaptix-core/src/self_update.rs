//! Replacing the running launcher executable (R-B7). The offer comes from the signed remote
//! config, so the URL, size and SHA-256 cannot be swapped by whoever hosts the file. Windows will
//! not overwrite a running exe but allows renaming it, hence: download to `<exe>.new`, check,
//! rename `<exe>` to `<exe>.old`, rename `.new` into place; the caller then starts the new exe.
use std::path::{Path, PathBuf};

use sha2::{Digest, Sha256};

use crate::config::remote::LauncherUpdate;
use crate::config::remote_fetch::{fetch_file, url_allowed};
use crate::update::should_install;

pub const MAX_EXE_BYTES: u64 = 64 * 1024 * 1024;

#[derive(Debug, thiserror::Error)]
pub enum UpdateError {
    #[error("download failed")]
    Download,
    #[error("downloaded file does not match the signed size or hash")]
    Mismatch,
    #[error("file error: {0}")]
    Io(#[from] std::io::Error),
}

fn sibling(exe: &Path, suffix: &str) -> PathBuf {
    let mut name = exe.as_os_str().to_owned();
    name.push(suffix);
    PathBuf::from(name)
}

pub fn new_path(exe: &Path) -> PathBuf {
    sibling(exe, ".new")
}

pub fn old_path(exe: &Path) -> PathBuf {
    sibling(exe, ".old")
}

/// True only for a strictly newer version with a usable, safe offer.
pub fn wanted(current: &str, offer: &LauncherUpdate) -> bool {
    should_install(current, &offer.version)
        && url_allowed(&offer.url)
        && offer.size > 0
        && offer.size <= MAX_EXE_BYTES
        && offer.sha256.len() == 64
        && offer.sha256.bytes().all(|b| b.is_ascii_hexdigit())
}

/// Downloads the offered exe to `dest` and keeps it only if size and SHA-256 match the offer.
pub fn download(offer: &LauncherUpdate, dest: &Path) -> Result<(), UpdateError> {
    let bytes = fetch_file(&offer.url, offer.size).ok_or(UpdateError::Download)?;
    let hash: String = Sha256::digest(&bytes).iter().map(|b| format!("{b:02x}")).collect();
    if bytes.len() as u64 != offer.size || !hash.eq_ignore_ascii_case(&offer.sha256) {
        return Err(UpdateError::Mismatch);
    }
    std::fs::write(dest, &bytes)?;
    Ok(())
}

/// `exe` -> `exe.old`, `new` -> `exe`. If the second step fails the old exe is put back.
pub fn swap(exe: &Path, new: &Path) -> std::io::Result<()> {
    let old = old_path(exe);
    let _ = std::fs::remove_file(&old);
    std::fs::rename(exe, &old)?;
    if let Err(e) = std::fs::rename(new, exe) {
        let _ = std::fs::rename(&old, exe);
        return Err(e);
    }
    Ok(())
}

/// Removes leftovers of a finished update (best effort; the old exe may still be closing).
pub fn cleanup(exe: &Path) {
    let _ = std::fs::remove_file(old_path(exe));
    let _ = std::fs::remove_file(new_path(exe));
}

#[cfg(test)]
mod tests {
    use super::*;

    fn offer(version: &str, url: &str, size: u64, sha: &str) -> LauncherUpdate {
        LauncherUpdate { version: version.into(), url: url.into(), size, sha256: sha.into() }
    }

    #[test]
    fn only_a_newer_safe_complete_offer_is_wanted() {
        let sha = "a".repeat(64);
        assert!(wanted("0.1.0", &offer("0.1.1", "https://x.example/a.exe", 10, &sha)));
        assert!(!wanted("0.1.1", &offer("0.1.1", "https://x.example/a.exe", 10, &sha)));
        assert!(!wanted("0.2.0", &offer("0.1.9", "https://x.example/a.exe", 10, &sha)));
        assert!(!wanted("0.1.0", &offer("0.1.1", "http://x.example/a.exe", 10, &sha)));
        assert!(!wanted("0.1.0", &offer("0.1.1", "https://x.example/a.exe", 0, &sha)));
        assert!(!wanted("0.1.0", &offer("0.1.1", "https://x.example/a.exe", MAX_EXE_BYTES + 1, &sha)));
        assert!(!wanted("0.1.0", &offer("0.1.1", "https://x.example/a.exe", 10, "short")));
    }

    #[test]
    fn swap_keeps_the_old_exe_aside_and_cleanup_removes_it() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("Launcher.exe");
        std::fs::write(&exe, b"old").unwrap();
        std::fs::write(new_path(&exe), b"new").unwrap();
        swap(&exe, &new_path(&exe)).unwrap();
        assert_eq!(std::fs::read(&exe).unwrap(), b"new");
        assert_eq!(std::fs::read(old_path(&exe)).unwrap(), b"old");
        cleanup(&exe);
        assert!(!old_path(&exe).exists() && !new_path(&exe).exists());
    }

    #[test]
    fn a_failed_swap_restores_the_running_exe() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("Launcher.exe");
        std::fs::write(&exe, b"old").unwrap();
        assert!(swap(&exe, &dir.path().join("missing.new")).is_err());
        assert_eq!(std::fs::read(&exe).unwrap(), b"old");
    }
}
