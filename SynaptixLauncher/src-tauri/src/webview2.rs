//! The window is a WebView2 page. Windows 11 and current Windows 10 ship the runtime, but an
//! old or stripped machine may not: say so plainly instead of failing with a blank window.
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::ERROR_SUCCESS;
use windows_sys::Win32::System::Registry::{RegGetValueW, HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE, RRF_RT_REG_SZ};
use windows_sys::Win32::UI::WindowsAndMessaging::{MessageBoxW, MB_ICONERROR, MB_OK};

/// Evergreen runtime client id; the `pv` value is its installed version ("0.0.0.0" = none).
const CLIENT: &str = r"SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
const CLIENT_WOW: &str = r"SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
const DOWNLOAD: &str = "https://go.microsoft.com/fwlink/p/?LinkId=2124703";

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(Some(0)).collect()
}

fn version_at(root: windows_sys::Win32::System::Registry::HKEY, subkey: &str) -> Option<String> {
    let (key, value) = (wide(subkey), wide("pv"));
    let mut buf = [0u16; 64];
    let mut bytes = std::mem::size_of_val(&buf) as u32;
    // SAFETY: valid NUL-terminated names; `buf`/`bytes` describe the same writable buffer.
    let status = unsafe { RegGetValueW(root, key.as_ptr(), value.as_ptr(), RRF_RT_REG_SZ, null_mut(), buf.as_mut_ptr().cast(), &mut bytes) };
    if status != ERROR_SUCCESS {
        return None;
    }
    let len = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
    Some(String::from_utf16_lossy(&buf[..len]))
}

pub fn installed() -> bool {
    [(HKEY_LOCAL_MACHINE, CLIENT_WOW), (HKEY_LOCAL_MACHINE, CLIENT), (HKEY_CURRENT_USER, CLIENT)]
        .into_iter()
        .filter_map(|(root, key)| version_at(root, key))
        .any(|v| !v.is_empty() && v != "0.0.0.0")
}

/// Shows the problem and where to get the runtime. Returns after the user dismisses it.
pub fn explain_missing() {
    let text = wide(&format!("The launcher needs the Microsoft Edge WebView2 Runtime, which is not installed on this PC.\n\nDownload it from:\n{DOWNLOAD}\n\nThen start the launcher again."));
    let title = wide("Reforged Faith Online");
    // SAFETY: both strings are NUL-terminated and outlive the call.
    unsafe { MessageBoxW(null_mut(), text.as_ptr(), title.as_ptr(), MB_OK | MB_ICONERROR) };
}

#[cfg(test)]
mod tests {
    #[test]
    fn this_machine_has_the_runtime_the_launcher_already_runs_on() {
        assert!(super::installed());
    }
}
