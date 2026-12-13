//! Streams one file to `<name>.part`, resumes an interrupted part with a Range request,
//! verifies size and hash, and only then renames over the target (R-B2). A half-downloaded
//! or tampered file therefore never replaces a good one.
use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

use crate::process::safe_fs;

use super::hasher;
use super::manifest::Entry;
use super::PatchError;

const CHUNK: usize = 64 * 1024;

fn part_path(dest: &Path) -> PathBuf {
    let mut p = dest.as_os_str().to_owned();
    p.push(".part");
    PathBuf::from(p)
}

fn agent() -> ureq::Agent {
    ureq::Agent::config_builder()
        .timeout_connect(Some(Duration::from_secs(10)))
        .timeout_recv_response(Some(Duration::from_secs(15)))
        .max_redirects(0)
        .build()
        .into()
}

/// `on_bytes` receives every chunk written, and the already-present part size when resuming.
pub fn download(url: &str, dest: &Path, entry: &Entry, cancel: &AtomicBool, on_bytes: &dyn Fn(u64)) -> Result<(), PatchError> {
    if let Some(dir) = dest.parent() {
        fs::create_dir_all(dir).map_err(|e| PatchError::io(&e))?;
        safe_fs::reject_reparse_point(dir).map_err(|e| PatchError::io(&e))?;
    }
    safe_fs::reject_reparse_point(dest).map_err(|e| PatchError::io(&e))?;
    let part = part_path(dest);
    safe_fs::reject_reparse_point(&part).map_err(|e| PatchError::io(&e))?;
    let mut have = fs::metadata(&part).map(|m| m.len()).unwrap_or(0);
    if have >= entry.size {
        let _ = fs::remove_file(&part);
        have = 0;
    }
    let mut request = agent().get(url);
    if have > 0 {
        request = request.header("Range", &format!("bytes={have}-"));
    }
    let mut response = request.call().map_err(|e| PatchError::Http(e.to_string()))?;
    let resumed = have > 0 && response.status().as_u16() == 206;
    if !resumed {
        have = 0;
    }
    let mut file = safe_fs::open_write_no_reparse(&part, true, resumed, !resumed)
        .map_err(|e| PatchError::io(&e))?;
    on_bytes(have);
    let mut written = have;
    let mut reader = response.body_mut().as_reader();
    let mut buf = vec![0u8; CHUNK];
    loop {
        if cancel.load(Ordering::SeqCst) {
            return Err(PatchError::Cancelled); // the part is kept so the next run can resume
        }
        let n = reader.read(&mut buf).map_err(|e| PatchError::Http(e.to_string()))?;
        if n == 0 {
            break;
        }
        written += n as u64;
        if written > entry.size {
            drop(file);
            let _ = fs::remove_file(&part);
            return Err(PatchError::Hash(entry.path.clone()));
        }
        file.write_all(&buf[..n]).map_err(|e| PatchError::io(&e))?;
        on_bytes(n as u64);
    }
    file.sync_all().map_err(|e| PatchError::io(&e))?;
    drop(file);
    if !hasher::matches(&part, entry) {
        let _ = fs::remove_file(&part);
        return Err(PatchError::Hash(entry.path.clone()));
    }
    super::replace::install_file(&part, dest).map_err(|e| PatchError::io(&e))
}
