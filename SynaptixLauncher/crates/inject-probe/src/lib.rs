//! Test-only DLL. When it is loaded into a process it writes a marker file named by the
//! `SYNAPTIX_PROBE_MARKER` environment variable and does nothing else.
use std::ffi::c_void;

const DLL_PROCESS_ATTACH: u32 = 1;

/// # Safety
/// Called by the Windows loader with its own arguments.
#[no_mangle]
pub unsafe extern "system" fn DllMain(_module: *mut c_void, reason: u32, _reserved: *mut c_void) -> i32 {
    if reason == DLL_PROCESS_ATTACH {
        if let Some(path) = std::env::var_os("SYNAPTIX_PROBE_MARKER") {
            let _ = std::fs::write(path, b"loaded");
        }
    }
    1
}
