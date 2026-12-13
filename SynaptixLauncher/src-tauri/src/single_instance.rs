//! One launcher per Windows session. Two copies would fight over the saved login, the patch
//! run and `DefaultSet.tmp`, so a second start brings the running window to the front and exits.
use std::ptr::null;

use windows_sys::Win32::Foundation::{CloseHandle, GetLastError, ERROR_ACCESS_DENIED, ERROR_ALREADY_EXISTS};
use windows_sys::Win32::System::Threading::CreateMutexW;
use windows_sys::Win32::UI::WindowsAndMessaging::{FindWindowW, IsIconic, SetForegroundWindow, ShowWindow, SW_RESTORE};

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(Some(0)).collect()
}

/// `true` when this is the first launcher. The mutex lives until the process ends (never closed).
pub fn acquire(name: &str) -> bool {
    let name = wide(name);
    // SAFETY: `name` is NUL-terminated and outlives the call; no security attributes are passed.
    let handle = unsafe { CreateMutexW(null(), 0, name.as_ptr()) };
    // SAFETY: reads this thread's last error right after the call above.
    let error = unsafe { GetLastError() };
    // A null handle with "access denied" means another (elevated) copy already owns the name.
    let taken = error == ERROR_ALREADY_EXISTS || (handle.is_null() && error == ERROR_ACCESS_DENIED);
    if taken && !handle.is_null() {
        // Our extra handle would keep the name alive after the owner exits and block later retries.
        // SAFETY: `handle` was just returned by CreateMutexW and is not used again.
        unsafe { CloseHandle(handle) };
    }
    !taken
}

/// Like [`acquire`], but retries `tries` times (100 ms apart) when another copy still holds the name.
pub fn acquire_waiting(name: &str, tries: u32) -> bool {
    (0..=tries).any(|i| {
        if i > 0 {
            std::thread::sleep(std::time::Duration::from_millis(100));
        }
        acquire(name)
    })
}

/// Raises the running launcher's window (title as in `tauri.conf.json`), restoring it if minimised.
/// Silent when the window cannot be found: the second copy just exits.
pub fn focus_running(title: &str) {
    let title = wide(title);
    // SAFETY: `title` is NUL-terminated and outlives the call; a null class name matches any class.
    let window = unsafe { FindWindowW(null(), title.as_ptr()) };
    if window.is_null() {
        return;
    }
    // SAFETY: `window` is a handle just returned by FindWindowW; both calls tolerate a stale handle.
    unsafe {
        if IsIconic(window) != 0 {
            ShowWindow(window, SW_RESTORE);
        }
        SetForegroundWindow(window);
    }
}

#[cfg(test)]
mod tests {
    use super::acquire;

    #[test]
    fn the_second_claim_on_a_name_is_refused() {
        let name = format!(r"Local\Synaptix.Launcher.Test.{}", std::process::id());
        assert!(acquire(&name));
        assert!(!acquire(&name));
    }
}
