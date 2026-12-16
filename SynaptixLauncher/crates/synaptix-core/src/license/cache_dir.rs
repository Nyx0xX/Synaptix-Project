//! Safe local cache directory resolution and NTFS reparse-point validation for launcher licenses.

use std::io;
use std::path::{Path, PathBuf};

use crate::process::safe_fs;

/// File stem used inside the local signed cache directory (`launcher-license.{json,sig,meta,rev}`).
pub const LICENSE_CACHE_STEM: &str = "launcher-license";

const CACHE_EXTS: [&str; 4] = ["json", "sig", "meta", "rev"];

/// Validates that `cache_dir` and any existing cache artifacts are not NTFS reparse points.
pub fn validate_cache_dir(cache_dir: &Path) -> io::Result<()> {
    safe_fs::reject_reparse_point(cache_dir)?;
    for ext in CACHE_EXTS {
        let path = cache_dir.join(format!("{LICENSE_CACHE_STEM}.{ext}"));
        safe_fs::reject_reparse_point(&path)?;
    }
    Ok(())
}

fn prepare_under_root(root: &Path, target: &Path) -> Option<PathBuf> {
    safe_fs::create_dir_all_safe(root, target).ok()?;
    safe_fs::check_ancestors_no_reparse(root, target).ok()?;
    validate_cache_dir(target).ok()?;
    Some(target.to_path_buf())
}

/// Resolves and validates the local license cache directory:
/// primary `%LOCALAPPDATA%\SynaptixLauncher\license`, fallback `<exe_dir>\Synaptix\Launcher\license`.
pub fn prepare_license_cache_dir(exe_dir: Option<&Path>) -> Option<PathBuf> {
    if let Some(local) = std::env::var_os("LOCALAPPDATA") {
        let root = PathBuf::from(local);
        let target = root.join("SynaptixLauncher").join("license");
        if let Some(valid) = prepare_under_root(&root, &target) {
            return Some(valid);
        }
    }
    if let Some(base) = exe_dir {
        let target = base.join("Synaptix").join("Launcher").join("license");
        if let Some(valid) = prepare_under_root(base, &target) {
            return Some(valid);
        }
    }
    None
}
