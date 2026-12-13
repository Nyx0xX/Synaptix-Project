//! Progress numbers for the UI: percent, speed (smoothed) and ETA, emitted at most 10 Hz (R-B4).
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

use serde::Serialize;

const EMIT_EVERY: Duration = Duration::from_millis(100);
const SMOOTHING: f64 = 0.3;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "camelCase")]
pub enum Phase {
    Idle,
    Checking,
    Downloading,
    /// Patch server unreachable or not configured (R-B5).
    Offline,
    /// Refused or failed; `error` holds the copy key.
    Failed,
}

/// Same shape as `PatchProgress` in `src/core/types/ipc.ts`.
#[derive(Debug, Clone, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Progress {
    pub phase: Phase,
    pub percent: f64,
    pub file: String,
    pub done: usize,
    pub total: usize,
    pub speed_bps: f64,
    pub eta_sec: u64,
    /// Copy key explaining `Offline`/`Failed`.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub error: Option<String>,
    /// True when the game must not be started in this state.
    pub blocking: bool,
}

impl Progress {
    pub fn new(phase: Phase, percent: f64, done: usize, total: usize) -> Self {
        Self { phase, percent, file: String::new(), done, total, speed_bps: 0.0, eta_sec: 0, error: None, blocking: false }
    }

    /// Offline/Failed state with its copy key.
    pub fn problem(phase: Phase, error: &str, blocking: bool) -> Self {
        Self { error: Some(error.to_owned()), blocking, ..Self::new(phase, 0.0, 0, 0) }
    }
}

struct Speed {
    at: Instant,
    bytes: u64,
    bps: f64,
}

pub struct Tracker {
    total_bytes: u64,
    total_files: usize,
    bytes: AtomicU64,
    files: AtomicUsize,
    last_emit: Mutex<Instant>,
    speed: Mutex<Speed>,
}

impl Tracker {
    pub fn new(total_bytes: u64, total_files: usize) -> Self {
        let now = Instant::now();
        Self {
            total_bytes,
            total_files,
            bytes: AtomicU64::new(0),
            files: AtomicUsize::new(0),
            last_emit: Mutex::new(now.checked_sub(EMIT_EVERY).unwrap_or(now)),
            speed: Mutex::new(Speed { at: now, bytes: 0, bps: 0.0 }),
        }
    }

    pub fn add_bytes(&self, n: u64) {
        self.bytes.fetch_add(n, Ordering::Relaxed);
    }

    pub fn file_done(&self) {
        self.files.fetch_add(1, Ordering::Relaxed);
    }

    /// True at most once per 100 ms, so a fast download does not flood the UI.
    pub fn should_emit(&self) -> bool {
        let mut last = self.last_emit.lock().expect("lock");
        if last.elapsed() < EMIT_EVERY {
            return false;
        }
        *last = Instant::now();
        true
    }

    pub fn snapshot(&self, file: &str) -> Progress {
        let bytes = self.bytes.load(Ordering::Relaxed);
        let mut s = self.speed.lock().expect("lock");
        let dt = s.at.elapsed().as_secs_f64();
        if dt >= 0.2 {
            let instant = bytes.saturating_sub(s.bytes) as f64 / dt;
            s.bps = if s.bps == 0.0 { instant } else { s.bps + SMOOTHING * (instant - s.bps) };
            (s.at, s.bytes) = (Instant::now(), bytes);
        }
        let left = self.total_bytes.saturating_sub(bytes);
        let eta = if s.bps > 1.0 { (left as f64 / s.bps).ceil() as u64 } else { 0 };
        let percent = if self.total_bytes == 0 { 100.0 } else { (bytes as f64 / self.total_bytes as f64 * 100.0).min(100.0) };
        Progress {
            phase: Phase::Downloading,
            percent,
            file: file.to_owned(),
            done: self.files.load(Ordering::Relaxed),
            total: self.total_files,
            speed_bps: s.bps,
            eta_sec: eta,
            error: None,
            blocking: true,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn percent_and_counts_follow_the_totals() {
        let t = Tracker::new(200, 2);
        t.add_bytes(50);
        t.file_done();
        let p = t.snapshot("a.bin");
        assert_eq!((p.percent, p.done, p.total, p.file.as_str()), (25.0, 1, 2, "a.bin"));
        t.add_bytes(500);
        assert_eq!(t.snapshot("a.bin").percent, 100.0);
    }

    #[test]
    fn emits_at_most_ten_times_a_second() {
        let t = Tracker::new(1, 1);
        assert!(t.should_emit());
        assert!(!t.should_emit());
        std::thread::sleep(Duration::from_millis(120));
        assert!(t.should_emit());
    }

    #[test]
    fn empty_work_is_complete() {
        assert_eq!(Tracker::new(0, 0).snapshot("").percent, 100.0);
    }
}
