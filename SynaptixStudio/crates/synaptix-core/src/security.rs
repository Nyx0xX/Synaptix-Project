use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

#[cfg(all(windows, not(debug_assertions)))]
fn is_debugger_attached() -> bool {
    use windows_sys::Win32::System::Diagnostics::Debug::{
        CheckRemoteDebuggerPresent, IsDebuggerPresent,
    };
    use windows_sys::Win32::System::Threading::GetCurrentProcess;

    unsafe {
        if IsDebuggerPresent() != 0 {
            return true;
        }
        let mut remote_present: i32 = 0;
        if CheckRemoteDebuggerPresent(GetCurrentProcess(), &mut remote_present) != 0
            && remote_present != 0
        {
            return true;
        }
    }
    false
}

#[cfg(any(not(windows), debug_assertions))]
fn is_debugger_attached() -> bool {
    false
}

/// Starts a lightweight anti-debugger check loop in release builds.
/// Skips enforcement once developer authorization is unlocked.
pub fn init_security_guard(dev_unlocked: Arc<AtomicBool>) {
    if !dev_unlocked.load(Ordering::Relaxed) && is_debugger_attached() {
        std::process::exit(0);
    }

    std::thread::spawn(move || {
        std::thread::sleep(Duration::from_secs(5));
        loop {
            if !dev_unlocked.load(Ordering::Relaxed) && is_debugger_attached() {
                std::process::exit(0);
            }
            std::thread::sleep(Duration::from_secs(4));
        }
    });
}
