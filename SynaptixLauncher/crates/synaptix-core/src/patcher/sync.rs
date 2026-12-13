//! One patch run: signed manifest -> scan -> download what differs -> done.
//! The manifest signature is checked before any file is touched (R-B1).
use std::path::PathBuf;
use std::sync::atomic::AtomicBool;

use super::manifest::{self, Entry};
use super::path_guard::safe_join;
use super::progress::{Phase, Progress, Tracker};
use super::{downloader, hasher, scheduler, signature, PatchError};
use crate::config::remote_fetch::fetch_limited;

const MAX_MANIFEST_BYTES: u64 = 8 * 1024 * 1024;

pub struct SyncConfig {
    /// `https://host/path`: serves `manifest.json`, `manifest.json.sig` and `files/<path>`.
    pub base_url: String,
    pub game_dir: PathBuf,
    pub public_key_hex: String,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Outcome {
    UpToDate,
    Updated(usize),
}

/// Percent-encodes a manifest path for the URL, keeping `/` between segments.
fn encode(path: &str) -> String {
    path.bytes()
        .map(|b| match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'_' | b'.' | b'~' | b'/' => char::from(b).to_string(),
            _ => format!("%{b:02X}"),
        })
        .collect()
}

pub fn sync(cfg: &SyncConfig, cancel: &AtomicBool, emit: &(dyn Fn(Progress) + Sync)) -> Result<Outcome, PatchError> {
    emit(Progress::new(Phase::Checking, 0.0, 0, 0));
    let base = cfg.base_url.trim_end_matches('/');
    let base = base.strip_suffix("/manifest.json").unwrap_or(base);
    let url = format!("{base}/manifest.json");
    let body = fetch_limited(&url, MAX_MANIFEST_BYTES).ok_or_else(|| PatchError::Http("manifest not reachable".into()))?;
    let sig = fetch_limited(&format!("{url}.sig"), 1024).ok_or_else(|| PatchError::Http("manifest signature not reachable".into()))?;
    signature::verify_hex(&body, String::from_utf8_lossy(&sig).trim(), &cfg.public_key_hex)?;
    let manifest = manifest::parse(&body, false)?;
    let floor_path = cfg.game_dir.join("Synaptix").join("Launcher").join("manifest.rev");
    crate::config::rollback::enforce(manifest.revision, manifest.expires_at, &floor_path, crate::config::rollback::now_unix())
        .map_err(PatchError::manifest)?;

    let total = manifest.entries.len();
    let outdated = hasher::find_outdated(&cfg.game_dir, &manifest.entries, scheduler::WORKERS, cancel, &|n| {
        emit(Progress::new(Phase::Checking, n as f64 / total.max(1) as f64 * 100.0, n, total));
    })?;
    if outdated.is_empty() {
        emit(Progress::new(Phase::Idle, 100.0, total, total));
        return Ok(Outcome::UpToDate);
    }

    let tracker = Tracker::new(outdated.iter().map(|e| e.size).sum(), outdated.len());
    let job = |entry: &Entry| -> Result<(), PatchError> {
        let dest = safe_join(&cfg.game_dir, &entry.path)?;
        let file_url = format!("{base}/files/{}", encode(&entry.path));
        downloader::download(&file_url, &dest, entry, cancel, &|n| {
            tracker.add_bytes(n);
            if tracker.should_emit() {
                emit(tracker.snapshot(&entry.path));
            }
        })?;
        tracker.file_done();
        Ok(())
    };
    let failures = scheduler::run(&outdated, scheduler::WORKERS, scheduler::RETRIES, cancel, &job);
    if let Some((_, first)) = failures.into_iter().next() {
        return Err(first);
    }
    emit(Progress::new(Phase::Idle, 100.0, outdated.len(), outdated.len()));
    Ok(Outcome::Updated(outdated.len()))
}
