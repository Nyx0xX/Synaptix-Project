//! File hashing and the "which files are out of date" scan (R-B2). Files are compared by
//! size first (cheap), then by hash, on a few worker threads.
use std::fs::File;
use std::io::{self, Read};
use std::path::Path;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::Mutex;

use md5::Md5;
use sha2::{Digest, Sha256};

use super::manifest::{Entry, Hash};
use super::path_guard::safe_join;
use super::PatchError;

fn digest_file<D: Digest>(path: &Path) -> io::Result<Vec<u8>> {
    let mut file = File::open(path)?;
    let mut hasher = D::new();
    let mut buf = vec![0u8; 64 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            return Ok(hasher.finalize().to_vec());
        }
        hasher.update(&buf[..n]);
    }
}

pub fn sha256_file(path: &Path) -> io::Result<[u8; 32]> {
    Ok(digest_file::<Sha256>(path)?.try_into().expect("sha256 is 32 bytes"))
}

/// True when `path` exists with the manifest's size and hash.
pub fn matches(path: &Path, entry: &Entry) -> bool {
    if std::fs::metadata(path).map(|m| m.len()).ok() != Some(entry.size) {
        return false;
    }
    match &entry.hash {
        Hash::Sha256(want) => digest_file::<Sha256>(path).is_ok_and(|got| got == want),
        Hash::Md5(want) => digest_file::<Md5>(path).is_ok_and(|got| got == want),
    }
}

/// Entries whose local file is missing or different. `on_checked` gets the running count.
pub fn find_outdated(
    game_dir: &Path,
    entries: &[Entry],
    workers: usize,
    cancel: &AtomicBool,
    on_checked: &(dyn Fn(usize) + Sync),
) -> Result<Vec<Entry>, PatchError> {
    let next = AtomicUsize::new(0);
    let checked = AtomicUsize::new(0);
    let outdated = Mutex::new(Vec::new());
    let failure = Mutex::new(None);
    std::thread::scope(|scope| {
        for _ in 0..workers.max(1) {
            scope.spawn(|| loop {
                let i = next.fetch_add(1, Ordering::SeqCst);
                if i >= entries.len() || cancel.load(Ordering::SeqCst) {
                    return;
                }
                match safe_join(game_dir, &entries[i].path) {
                    Ok(path) if matches(&path, &entries[i]) => {}
                    Ok(_) => outdated.lock().expect("lock").push(i),
                    Err(e) => {
                        *failure.lock().expect("lock") = Some(e);
                        return;
                    }
                }
                on_checked(checked.fetch_add(1, Ordering::SeqCst) + 1);
            });
        }
    });
    if let Some(e) = failure.into_inner().expect("lock") {
        return Err(e);
    }
    if cancel.load(Ordering::SeqCst) {
        return Err(PatchError::Cancelled);
    }
    let mut indexes = outdated.into_inner().expect("lock");
    indexes.sort_unstable();
    Ok(indexes.into_iter().map(|i| entries[i].clone()).collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn entry(path: &str, body: &[u8]) -> Entry {
        Entry { path: path.into(), size: body.len() as u64, hash: Hash::Sha256(Sha256::digest(body).into()) }
    }

    #[test]
    fn detects_missing_changed_and_good_files() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("good.bin"), b"good").unwrap();
        std::fs::write(dir.path().join("bad.bin"), b"baad").unwrap(); // same size, other content
        let entries = vec![entry("good.bin", b"good"), entry("bad.bin", b"good"), entry("gone.bin", b"x")];
        let out = find_outdated(dir.path(), &entries, 2, &AtomicBool::new(false), &|_| {}).unwrap();
        let names: Vec<_> = out.iter().map(|e| e.path.as_str()).collect();
        assert_eq!(names, ["bad.bin", "gone.bin"]);
    }

    #[test]
    fn hostile_manifest_path_is_refused_before_any_io() {
        let dir = tempfile::tempdir().unwrap();
        let hostile = Entry { path: "../evil.dll".into(), size: 1, hash: Hash::Sha256([0; 32]) };
        let err = find_outdated(dir.path(), &[hostile], 1, &AtomicBool::new(false), &|_| {}).unwrap_err();
        assert_eq!(err.code(), "patch.path");
    }

    #[test]
    fn cancel_stops_the_scan() {
        let dir = tempfile::tempdir().unwrap();
        let err = find_outdated(dir.path(), &[entry("a", b"a")], 1, &AtomicBool::new(true), &|_| {}).unwrap_err();
        assert_eq!(err.code(), "patch.cancelled");
    }
}
