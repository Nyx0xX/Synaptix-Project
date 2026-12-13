//! Opt-in injection test with a harmless DLL (R-A4, D6). Needs the 32-bit probe first:
//!   cargo build -p inject-probe --target i686-pc-windows-msvc
//!   cargo test -p synaptix-launcher --target i686-pc-windows-msvc -- --ignored injection
use std::path::{Path, PathBuf};

use super::{inject, spawn};

/// 32-bit system folder of this Windows install (never a fixed drive or path).
fn syswow64() -> PathBuf {
    PathBuf::from(std::env::var_os("SystemRoot").expect("SystemRoot is set on Windows")).join("SysWOW64")
}

fn probe_dll() -> PathBuf {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("..").join("target").join("i686-pc-windows-msvc");
    ["debug", "release"]
        .iter()
        .map(|p| root.join(p).join("inject_probe.dll"))
        .find(|p| p.is_file())
        .expect("build the probe first: cargo build -p inject-probe --target i686-pc-windows-msvc")
}

fn suspended_host() -> spawn::Suspended {
    spawn::spawn_suspended(&syswow64().join("cmd.exe"), &syswow64()).expect("cannot start the test host")
}

#[test]
#[ignore]
#[cfg(target_pointer_width = "32")]
fn injection_loads_the_probe_into_a_suspended_process() {
    let dir = tempfile::tempdir().unwrap();
    let marker = dir.path().join("marker.txt");
    std::env::set_var("SYNAPTIX_PROBE_MARKER", &marker);
    let host = suspended_host();
    let result = inject::inject(&host, &probe_dll());
    host.kill();
    result.expect("injection must succeed");
    assert_eq!(std::fs::read(&marker).unwrap(), b"loaded");
}

#[test]
#[ignore]
#[cfg(target_pointer_width = "32")]
fn a_missing_dll_is_reported_as_a_failure() {
    let host = suspended_host();
    let result = inject::inject(&host, Path::new(r"C:\definitely\missing\Synaptix.dll"));
    host.kill();
    assert!(result.is_err(), "a DLL that cannot load must fail the launch");
}
