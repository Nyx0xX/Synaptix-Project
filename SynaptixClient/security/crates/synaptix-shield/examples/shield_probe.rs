//! Minimal release probe binary linking `synaptix-shield` to verify 0 PE path/PDB/secret leaks.
use std::path::Path;
use synaptix_shield::watchdog::{run_single_sweep, ClockGuard};

fn main() {
    let mut cg = ClockGuard::new(0, 0);
    let snap = run_single_sweep(Path::new("."), None, &mut cg, b"probe-salt");
    println!(
        "flags=0x{:08x} sweep_us={}",
        snap.flags.bits(),
        snap.sweep_duration_us
    );
}
