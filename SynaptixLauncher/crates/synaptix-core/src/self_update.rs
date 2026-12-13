//! Replacing the running launcher executable (R-B7), hardened against TOCTOU / junction
//! hijacking: downloads are staged in admin-only `%ProgramData%\SynaptixLauncher\staging`,
//! opened with `FILE_FLAG_OPEN_REPARSE_POINT | FILE_SHARE_READ`, verified via
//! `GetFinalPathNameByHandleW`, and re-hashed on the open handle before swap and exec.
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

use sha2::{Digest, Sha256};

use crate::config::remote::LauncherUpdate;
use crate::config::remote_fetch::{fetch_file, url_allowed};
use crate::process::safe_fs;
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

pub fn new_path(exe: &Path) -> PathBuf { sibling(exe, ".new") }
pub fn old_path(exe: &Path) -> PathBuf { sibling(exe, ".old") }

pub fn staging_dir() -> PathBuf {
    let base = std::env::var_os("ProgramData")
        .filter(|v| !v.is_empty())
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from(r"C:\ProgramData"));
    base.join("SynaptixLauncher").join("staging")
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

pub fn prepare_staging_dir(dir: &Path) -> Result<(), UpdateError> {
    if let Some(parent) = dir.parent() {
        safe_fs::reject_reparse_point(parent)?;
    }
    std::fs::create_dir_all(dir)?;
    safe_fs::reject_reparse_point(dir)?;
    safe_fs::restrict_admin_only(dir, true)?;
    Ok(())
}

/// Downloads the offered exe to `dest` and keeps it only if size and SHA-256 match the offer.
pub fn download(offer: &LauncherUpdate, dest: &Path) -> Result<(), UpdateError> {
    let bytes = fetch_file(&offer.url, offer.size).ok_or(UpdateError::Download)?;
    let hash: String = Sha256::digest(&bytes).iter().map(|b| format!("{b:02x}")).collect();
    if bytes.len() as u64 != offer.size || !hash.eq_ignore_ascii_case(&offer.sha256) {
        return Err(UpdateError::Mismatch);
    }
    let mut f = safe_fs::open_write_no_reparse(dest, true, false, true)?;
    f.write_all(&bytes)?;
    f.sync_all()?;
    Ok(())
}

/// Downloads `offer` into `staging_root` with admin-only DACL and handle verification.
pub fn stage_download(offer: &LauncherUpdate, staging_root: &Path) -> Result<PathBuf, UpdateError> {
    prepare_staging_dir(staging_root)?;
    let bytes = fetch_file(&offer.url, offer.size).ok_or(UpdateError::Download)?;
    let hash: String = Sha256::digest(&bytes).iter().map(|b| format!("{b:02x}")).collect();
    if bytes.len() as u64 != offer.size || !hash.eq_ignore_ascii_case(&offer.sha256) {
        return Err(UpdateError::Mismatch);
    }
    let staged = staging_root.join(format!("SynaptixLauncher-{}.new", std::process::id()));
    let mut f = safe_fs::open_write_no_reparse(&staged, true, false, true)?;
    f.write_all(&bytes)?;
    f.sync_all()?;
    drop(f);
    safe_fs::restrict_admin_only(&staged, false)?;
    let _ = verify_handle(&staged, staging_root, offer.size, &offer.sha256)?;
    Ok(staged)
}

/// Opens `path` with `FILE_FLAG_OPEN_REPARSE_POINT | FILE_SHARE_READ`, verifies it lives
/// under `root` via `GetFinalPathNameByHandleW`, and re-verifies size + SHA-256 on the handle.
pub fn verify_handle(path: &Path, root: &Path, expected_size: u64, expected_sha256: &str) -> Result<File, UpdateError> {
    let mut f = safe_fs::open_read_no_reparse(path)?;
    safe_fs::verify_handle_under(&f, root)?;
    if f.metadata()?.len() != expected_size {
        return Err(UpdateError::Mismatch);
    }
    let hash = safe_fs::sha256_handle(&mut f)?;
    if !hash.eq_ignore_ascii_case(expected_sha256) {
        return Err(UpdateError::Mismatch);
    }
    f.seek(SeekFrom::Start(0))?;
    Ok(f)
}

/// Copies the verified staged file into `exe.new`, re-verifies on handle, and swaps into `exe`.
pub fn install_verified(exe: &Path, staged: &Path, staging_root: &Path, offer: &LauncherUpdate) -> Result<(), UpdateError> {
    let exe_dir = exe.parent().unwrap_or(Path::new("."));
    safe_fs::reject_reparse_point(exe_dir)?;
    safe_fs::reject_reparse_point(exe)?;
    let new = new_path(exe);
    safe_fs::reject_reparse_point(&new)?;
    safe_fs::reject_reparse_point(&old_path(exe))?;

    let mut src = verify_handle(staged, staging_root, offer.size, &offer.sha256)?;
    let mut dst = safe_fs::open_write_no_reparse(&new, true, false, true)?;
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = src.read(&mut buf)?;
        if n == 0 {
            break;
        }
        dst.write_all(&buf[..n])?;
    }
    dst.sync_all()?;
    drop(dst);
    drop(src);
    let _ = verify_handle(&new, exe_dir, offer.size, &offer.sha256)?;
    swap(exe, &new)?;
    Ok(())
}

/// `exe` -> `exe.old`, `new` -> `exe`. If the second step fails the old exe is put back.
pub fn swap(exe: &Path, new: &Path) -> std::io::Result<()> {
    safe_fs::reject_reparse_point(exe)?;
    safe_fs::reject_reparse_point(new)?;
    let old = old_path(exe);
    safe_fs::reject_reparse_point(&old)?;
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

    #[test]
    fn verify_handle_checks_sha256_and_size() {
        let dir = tempfile::tempdir().unwrap();
        let p = dir.path().join("staged.bin");
        let payload = b"synaptix-update-payload";
        std::fs::write(&p, payload).unwrap();
        let sha: String = Sha256::digest(payload).iter().map(|b| format!("{b:02x}")).collect();
        assert!(verify_handle(&p, dir.path(), payload.len() as u64, &sha).is_ok());
        assert!(verify_handle(&p, dir.path(), payload.len() as u64, &"0".repeat(64)).is_err());
        assert!(verify_handle(&p, dir.path(), 1, &sha).is_err());
    }
}
