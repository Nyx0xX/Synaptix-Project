//! Safe filesystem helpers: NTFS reparse-point/junction rejection, canonical handle
//! verification (`GetFinalPathNameByHandleW`), and admin-only DACL restriction.
use std::fs::{self, File, OpenOptions};
use std::io::{self, Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};

use sha2::{Digest, Sha256};

#[cfg(windows)]
use std::os::windows::fs::{MetadataExt, OpenOptionsExt};
#[cfg(windows)]
use std::os::windows::io::AsRawHandle;
#[cfg(windows)]
use windows_sys::Win32::Storage::FileSystem::{
    GetFileInformationByHandle, GetFinalPathNameByHandleW, BY_HANDLE_FILE_INFORMATION,
    FILE_ATTRIBUTE_REPARSE_POINT, FILE_FLAG_OPEN_REPARSE_POINT, FILE_SHARE_READ,
};

#[cfg(windows)]
fn strip_extended_prefix(p: &Path) -> String {
    let s = p.to_string_lossy();
    if let Some(rest) = s.strip_prefix(r"\\?\UNC\") {
        format!(r"\\{rest}")
    } else if let Some(rest) = s.strip_prefix(r"\\?\") {
        rest.to_owned()
    } else {
        s.into_owned()
    }
}

/// Rejects `path` if it exists and is a reparse point / junction / symlink.
pub fn reject_reparse_point(path: &Path) -> io::Result<()> {
    match fs::symlink_metadata(path) {
        Ok(meta) => {
            #[cfg(windows)]
            let is_reparse = (meta.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            #[cfg(not(windows))]
            let is_reparse = meta.file_type().is_symlink();
            if is_reparse {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidInput,
                    format!("reparse point rejected: {}", path.display()),
                ));
            }
            Ok(())
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(()),
        Err(e) => Err(e),
    }
}

/// Checks `root` and every existing path component between `root` and `target` for reparse points.
pub fn check_ancestors_no_reparse(root: &Path, target: &Path) -> io::Result<()> {
    reject_reparse_point(root)?;
    if let Ok(rel) = target.strip_prefix(root) {
        let mut cur = root.to_path_buf();
        for comp in rel.components() {
            cur.push(comp);
            reject_reparse_point(&cur)?;
        }
        Ok(())
    } else {
        reject_reparse_point(target)
    }
}

/// Creates `dir` under `root` while ensuring no component is a reparse point.
pub fn create_dir_all_safe(root: &Path, dir: &Path) -> io::Result<()> {
    reject_reparse_point(root)?;
    if !root.exists() {
        fs::create_dir_all(root)?;
        reject_reparse_point(root)?;
    }
    if let Ok(rel) = dir.strip_prefix(root) {
        let mut cur = root.to_path_buf();
        for comp in rel.components() {
            cur.push(comp);
            reject_reparse_point(&cur)?;
            if !cur.exists() {
                fs::create_dir(&cur)?;
                reject_reparse_point(&cur)?;
            }
        }
        Ok(())
    } else {
        fs::create_dir_all(dir)?;
        reject_reparse_point(dir)
    }
}

#[cfg(windows)]
fn check_handle_not_reparse(file: &File) -> io::Result<()> {
    let mut info: BY_HANDLE_FILE_INFORMATION = unsafe { std::mem::zeroed() };
    if unsafe { GetFileInformationByHandle(file.as_raw_handle() as _, &mut info) } == 0 {
        return Err(io::Error::last_os_error());
    }
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 {
        return Err(io::Error::new(io::ErrorKind::InvalidInput, "open handle is a reparse point"));
    }
    Ok(())
}

/// Opens an existing regular file for reading with `FILE_FLAG_OPEN_REPARSE_POINT | FILE_SHARE_READ`
/// and rejects reparse points on the open handle.
pub fn open_read_no_reparse(path: &Path) -> io::Result<File> {
    reject_reparse_point(path)?;
    let mut opts = OpenOptions::new();
    opts.read(true);
    #[cfg(windows)]
    opts.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT).share_mode(FILE_SHARE_READ);
    let file = opts.open(path)?;
    #[cfg(windows)]
    check_handle_not_reparse(&file)?;
    Ok(file)
}

/// Opens a regular file for writing with `FILE_FLAG_OPEN_REPARSE_POINT | FILE_SHARE_READ`
/// and rejects reparse points before and after opening.
pub fn open_write_no_reparse(path: &Path, create: bool, append: bool, truncate: bool) -> io::Result<File> {
    reject_reparse_point(path)?;
    let mut opts = OpenOptions::new();
    opts.write(true).create(create).append(append).truncate(truncate);
    #[cfg(windows)]
    opts.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT).share_mode(FILE_SHARE_READ);
    let file = opts.open(path)?;
    #[cfg(windows)]
    check_handle_not_reparse(&file)?;
    Ok(file)
}

/// Returns the normalized final DOS path of an open handle via `GetFinalPathNameByHandleW`.
#[cfg(windows)]
pub fn final_path_of_handle(file: &File) -> io::Result<PathBuf> {
    let mut buf = vec![0u16; 512];
    loop {
        let len = unsafe { GetFinalPathNameByHandleW(file.as_raw_handle() as _, buf.as_mut_ptr(), buf.len() as u32, 0) };
        if len == 0 {
            return Err(io::Error::last_os_error());
        }
        if (len as usize) < buf.len() {
            let raw = String::from_utf16_lossy(&buf[..len as usize]);
            return Ok(PathBuf::from(strip_extended_prefix(Path::new(&raw))));
        }
        buf.resize(len as usize + 1, 0);
    }
}

/// Verifies the open handle is not a reparse point and its canonical final path resides under `root`.
pub fn verify_handle_under(file: &File, root: &Path) -> io::Result<PathBuf> {
    #[cfg(windows)]
    {
        check_handle_not_reparse(file)?;
        let final_p = final_path_of_handle(file)?;
        let canon_root = strip_extended_prefix(&fs::canonicalize(root)?);
        let final_s = strip_extended_prefix(&final_p);
        let f_low = final_s.to_ascii_lowercase();
        let r_low = canon_root.trim_end_matches(['\\', '/']).to_ascii_lowercase();
        let under = f_low == r_low
            || f_low.strip_prefix(&r_low).is_some_and(|rest| rest.starts_with('\\') || rest.starts_with('/'));
        if !under {
            return Err(io::Error::new(
                io::ErrorKind::PermissionDenied,
                format!("handle path '{}' escapes '{}'", final_s, canon_root),
            ));
        }
        Ok(final_p)
    }
    #[cfg(not(windows))]
    {
        let _ = file;
        Ok(root.to_path_buf())
    }
}

pub use super::acl::restrict_admin_only;

/// Computes lowercase hex SHA-256 over an open file handle from offset 0.
pub fn sha256_handle(file: &mut File) -> io::Result<String> {
    file.seek(SeekFrom::Start(0))?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    Ok(hasher.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

#[cfg(test)]
#[path = "safe_fs_tests.rs"]
mod tests;
