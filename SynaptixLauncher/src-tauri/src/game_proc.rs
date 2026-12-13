//! Native Windows Toolhelp32 game process detection & graceful termination for locked patches.
use std::path::Path;
use std::time::Duration;

use synaptix_core::process::bins;
use windows_sys::Win32::Foundation::{CloseHandle, INVALID_HANDLE_VALUE};
use windows_sys::Win32::System::Diagnostics::ToolHelp::{
    CreateToolhelp32Snapshot, Process32FirstW, Process32NextW, PROCESSENTRY32W, TH32CS_SNAPPROCESS,
};
use windows_sys::Win32::System::Threading::{OpenProcess, TerminateProcess, PROCESS_TERMINATE};

fn target_names(game_dir: &Path) -> Vec<String> {
    let mut names = vec![
        "rf_online.bin".to_owned(),
        "reforged faith online.bin".to_owned(),
        "synaptixclient.exe".to_owned(),
    ];
    for b in bins::discover_bins(game_dir) {
        let lower = b.name.to_ascii_lowercase();
        if !names.contains(&lower) {
            names.push(lower);
        }
    }
    names
}

fn exe_name(buf: &[u16]) -> String {
    let len = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
    String::from_utf16_lossy(&buf[..len])
}

/// Returns `(pid, exe_name)` for any running game client process matching `game_dir` binaries.
pub fn running(game_dir: &Path) -> Vec<(u32, String)> {
    let targets = target_names(game_dir);
    let snap = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if snap == INVALID_HANDLE_VALUE || snap.is_null() {
        return Vec::new();
    }
    let mut out = Vec::new();
    let mut entry: PROCESSENTRY32W = unsafe { std::mem::zeroed() };
    entry.dwSize = std::mem::size_of::<PROCESSENTRY32W>() as u32;
    if unsafe { Process32FirstW(snap, &mut entry) } != 0 {
        loop {
            let name = exe_name(&entry.szExeFile);
            if targets.iter().any(|t| t == &name.to_ascii_lowercase()) {
                out.push((entry.th32ProcessID, name));
            }
            if unsafe { Process32NextW(snap, &mut entry) } == 0 {
                break;
            }
        }
    }
    unsafe { CloseHandle(snap) };
    out
}

/// Terminates running game client processes so locked `.bin` / `.dll` files can be patched.
pub fn close_all(game_dir: &Path) -> usize {
    let procs = running(game_dir);
    let mut closed = 0usize;
    for (pid, name) in procs {
        let h = unsafe { OpenProcess(PROCESS_TERMINATE, 0, pid) };
        if !h.is_null() {
            if unsafe { TerminateProcess(h, 0) } != 0 {
                log::info!("[Patch] closed running game process '{name}' (pid={pid})");
                closed += 1;
            }
            unsafe { CloseHandle(h) };
        }
    }
    if closed > 0 {
        std::thread::sleep(Duration::from_millis(350));
    }
    closed
}
