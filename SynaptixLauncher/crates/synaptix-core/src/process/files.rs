//! Writes `System\DefaultSet.tmp` so the game never reads a half-written file.
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

use super::safe_fs;

pub const DEFAULT_SET_RELATIVE: [&str; 2] = ["System", "DefaultSet.tmp"];

pub fn default_set_path(game_dir: &Path) -> PathBuf {
    DEFAULT_SET_RELATIVE.iter().fold(game_dir.to_path_buf(), |p, s| p.join(s))
}

/// Temp file in the same folder, flushed to disk, then renamed over the target.
pub fn write_atomic(path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    write_inner(path, bytes, false)
}

/// Like [`write_atomic`], and the file is restricted to SYSTEM/Administrators/owner before it
/// gets its final name, so it is never visible with the inherited ACL (R-S3).
pub fn write_private(path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    write_inner(path, bytes, true)
}

fn write_inner(path: &Path, bytes: &[u8], private: bool) -> std::io::Result<()> {
    if let Some(dir) = path.parent() {
        fs::create_dir_all(dir)?;
        safe_fs::reject_reparse_point(dir)?;
    }
    safe_fs::reject_reparse_point(path)?;
    let mut tmp = path.as_os_str().to_owned();
    tmp.push(".new");
    let tmp = PathBuf::from(tmp);
    safe_fs::reject_reparse_point(&tmp)?;
    let result = safe_fs::open_write_no_reparse(&tmp, true, false, true).and_then(|mut f| {
        f.write_all(bytes)?;
        f.sync_all()
    });
    let result = match (private, result) {
        (true, Ok(())) => super::acl::restrict_to_owner_and_admins(&tmp),
        (_, r) => r,
    };
    match result.and_then(|()| fs::rename(&tmp, path)) {
        Ok(()) => Ok(()),
        Err(e) => {
            let _ = fs::remove_file(&tmp);
            Err(e)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn creates_folders_and_replaces_content() {
        let dir = tempfile::tempdir().unwrap();
        let path = default_set_path(dir.path());
        write_atomic(&path, &[1, 2, 3]).unwrap();
        write_atomic(&path, &[9; 93]).unwrap();
        assert_eq!(fs::read(&path).unwrap(), vec![9; 93]);
        assert_eq!(path, dir.path().join("System").join("DefaultSet.tmp"));
    }

    #[test]
    fn leaves_no_temp_file_behind() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("a.tmp");
        write_atomic(&path, b"x").unwrap();
        let names: Vec<_> = fs::read_dir(dir.path()).unwrap().map(|e| e.unwrap().file_name()).collect();
        assert_eq!(names.len(), 1);
    }

    #[test]
    fn failure_cleans_up() {
        let dir = tempfile::tempdir().unwrap();
        let blocked = dir.path().join("dir");
        fs::create_dir(&blocked).unwrap(); // renaming a file over a directory fails
        assert!(write_atomic(&blocked, b"x").is_err());
        assert!(!dir.path().join("dir.new").exists());
    }
}
