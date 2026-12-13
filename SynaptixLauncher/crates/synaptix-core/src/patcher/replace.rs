//! Resilient file installation for patcher downloads: AV backoff retry + `.old` rename-aside swap.
use std::fs;
use std::io::{self, ErrorKind};
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use crate::process::safe_fs;

const RETRY_DELAYS_MS: &[u64] = &[0, 250, 500, 1000];

fn is_lock_error(err: &io::Error) -> bool {
    err.kind() == ErrorKind::PermissionDenied || matches!(err.raw_os_error(), Some(5) | Some(32))
}

fn old_sibling(dest: &Path, suffix: &str) -> PathBuf {
    let mut name = dest.as_os_str().to_owned();
    name.push(suffix);
    PathBuf::from(name)
}

fn rename_aside_swap(part: &Path, dest: &Path) -> io::Result<()> {
    let mut old = old_sibling(dest, ".old");
    safe_fs::reject_reparse_point(&old)?;
    if old.exists() && fs::remove_file(&old).is_err() {
        let ts = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_millis()).unwrap_or(0);
        old = old_sibling(dest, &format!(".old.{ts}"));
        safe_fs::reject_reparse_point(&old)?;
    }
    fs::rename(dest, &old)?;
    if let Err(e) = fs::rename(part, dest) {
        let _ = fs::rename(&old, dest);
        return Err(e);
    }
    let _ = fs::remove_file(&old);
    Ok(())
}

/// Installs a verified `.part` file over `dest` with AV-scan backoff and `.old` rename-aside fallback.
pub fn install_file(part: &Path, dest: &Path) -> io::Result<()> {
    safe_fs::reject_reparse_point(part)?;
    safe_fs::reject_reparse_point(dest)?;
    let mut last_err = None;
    for &delay_ms in RETRY_DELAYS_MS {
        if delay_ms > 0 {
            std::thread::sleep(Duration::from_millis(delay_ms));
        }
        match fs::rename(part, dest) {
            Ok(()) => return Ok(()),
            Err(e) if is_lock_error(&e) && dest.exists() => {
                if rename_aside_swap(part, dest).is_ok() {
                    return Ok(());
                }
                last_err = Some(e);
            }
            Err(e) if is_lock_error(&e) => last_err = Some(e),
            Err(e) => return Err(e),
        }
    }
    Err(last_err.unwrap_or_else(|| io::Error::other("rename failed")))
}

pub fn is_old_backup(name: &str) -> bool {
    if name.ends_with(".old") {
        return true;
    }
    if let Some((_, tail)) = name.rsplit_once(".old.") {
        return !tail.is_empty() && tail.bytes().all(|b| b.is_ascii_digit());
    }
    false
}

/// Best-effort cleanup of leftover `.old` files in `game_dir` and `game_dir\Synaptix`.
pub fn cleanup_old_files(game_dir: &Path) {
    if safe_fs::reject_reparse_point(game_dir).is_err() {
        return;
    }
    for dir in [game_dir.to_path_buf(), game_dir.join("Synaptix")] {
        if safe_fs::reject_reparse_point(&dir).is_err() {
            continue;
        }
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        for e in entries.flatten() {
            let p = e.path();
            if p.is_file() && safe_fs::reject_reparse_point(&p).is_ok() {
                if let Some(name) = p.file_name().and_then(|s| s.to_str()) {
                    if is_old_backup(name) {
                        let _ = fs::remove_file(&p);
                    }
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn installs_over_existing_and_cleans_old_files() {
        let dir = tempfile::tempdir().unwrap();
        let dest = dir.path().join("RF_Online.bin");
        let part = dir.path().join("RF_Online.bin.part");
        fs::write(&dest, b"old-bin").unwrap();
        fs::write(&part, b"new-bin").unwrap();

        install_file(&part, &dest).unwrap();
        assert_eq!(fs::read(&dest).unwrap(), b"new-bin");
        assert!(!part.exists());

        let old1 = dir.path().join("RF_Online.bin.old");
        let old2 = dir.path().join("Synaptix/Synaptix.dll.old.12345");
        fs::create_dir_all(old2.parent().unwrap()).unwrap();
        fs::write(&old1, b"x").unwrap();
        fs::write(&old2, b"y").unwrap();
        cleanup_old_files(dir.path());
        assert!(!old1.exists() && !old2.exists());
        assert!(dest.is_file());
    }
}
