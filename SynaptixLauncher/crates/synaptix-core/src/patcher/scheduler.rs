//! Runs download jobs on a few threads with retries (R-B2: up to 4 in parallel).
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::Duration;

use super::PatchError;

pub const WORKERS: usize = 4;
pub const RETRIES: u32 = 2;

/// Runs `job` for every item. Returns the failures as `(index, error)`; empty means success.
/// A cancelled job is never retried.
pub fn run<T: Sync>(
    items: &[T],
    workers: usize,
    retries: u32,
    cancel: &AtomicBool,
    job: &(dyn Fn(&T) -> Result<(), PatchError> + Sync),
) -> Vec<(usize, PatchError)> {
    let next = AtomicUsize::new(0);
    let failures = Mutex::new(Vec::new());
    std::thread::scope(|scope| {
        for _ in 0..workers.clamp(1, WORKERS.max(workers)) {
            scope.spawn(|| loop {
                let i = next.fetch_add(1, Ordering::SeqCst);
                if i >= items.len() || cancel.load(Ordering::SeqCst) {
                    return;
                }
                let mut attempt = 0;
                let outcome = loop {
                    match job(&items[i]) {
                        Err(PatchError::Cancelled) => break Err(PatchError::Cancelled),
                        Err(e) if attempt >= retries => break Err(e),
                        Err(_) => {
                            attempt += 1;
                            std::thread::sleep(Duration::from_millis(300 * u64::from(attempt)));
                        }
                        Ok(()) => break Ok(()),
                    }
                };
                if let Err(e) = outcome {
                    failures.lock().expect("lock").push((i, e));
                }
            });
        }
    });
    let mut out = failures.into_inner().expect("lock");
    out.sort_by_key(|(i, _)| *i);
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn runs_every_item_once() {
        let count = AtomicUsize::new(0);
        let items: Vec<u32> = (0..20).collect();
        let failed = run(&items, 4, 0, &AtomicBool::new(false), &|_| {
            count.fetch_add(1, Ordering::SeqCst);
            Ok(())
        });
        assert!(failed.is_empty());
        assert_eq!(count.load(Ordering::SeqCst), 20);
    }

    #[test]
    fn retries_then_succeeds_and_reports_hard_failures() {
        let tries = AtomicUsize::new(0);
        let items = [0u8, 1];
        let failed = run(&items, 1, 2, &AtomicBool::new(false), &|n| {
            if *n == 1 {
                return Err(PatchError::Http("down".into()));
            }
            if tries.fetch_add(1, Ordering::SeqCst) < 2 { Err(PatchError::Http("flaky".into())) } else { Ok(()) }
        });
        assert_eq!(failed.len(), 1);
        assert_eq!(failed[0].0, 1);
        assert_eq!(tries.load(Ordering::SeqCst), 3);
    }

    #[test]
    fn cancel_is_not_retried() {
        let calls = AtomicUsize::new(0);
        let failed = run(&[0u8], 1, 5, &AtomicBool::new(false), &|_| {
            calls.fetch_add(1, Ordering::SeqCst);
            Err(PatchError::Cancelled)
        });
        assert_eq!((calls.load(Ordering::SeqCst), failed.len()), (1, 1));
    }
}
