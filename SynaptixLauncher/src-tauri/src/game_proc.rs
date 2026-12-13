//! Native Windows Toolhelp32 game process detection & graceful termination for locked patches.
//! Verifies full image path via `QueryFullProcessImageNameW` to ensure only processes inside `game_dir` match.
use std::path::{Path, PathBuf};
use std::time::Duration;

use synaptix_core::process::bins;
use windows_sys::Win32::Foundation::{CloseHandle, INVALID_HANDLE_VALUE};
use windows_sys::Win32::System::Diagnostics::ToolHelp::{
    CreateToolhelp32Snapshot, Process32FirstW, Process32NextW, PROCESSENTRY32W, TH32CS_SNAPPROCESS,
};
use windows_sys::Win32::System::Threading::{
    OpenProcess, QueryFullProcessImageNameW, TerminateProcess, PROCESS_NAME_WIN32,
    PROCESS_QUERY_LIMITED_INFORMATION, PROCESS_TERMINATE,
};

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

fn strip_extended(p: &Path) -> String {
    let s = p.to_string_lossy();
    s.strip_prefix(r"\\?\UNC\")
        .map(|r| format!(r"\\{r}"))
        .or_else(|| s.strip_prefix(r"\\?\").map(str::to_owned))
        .unwrap_or_else(|| s.into_owned())
}

fn process_image_path(pid: u32) -> Option<PathBuf> {
    let h = unsafe { OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid) };
    if h.is_null() {
        return None;
    }
    let mut buf = vec![0u16; 512];
    let mut len = buf.len() as u32;
    let ok = unsafe { QueryFullProcessImageNameW(h, PROCESS_NAME_WIN32, buf.as_mut_ptr(), &mut len) };
    unsafe { CloseHandle(h) };
    if ok == 0 || len == 0 {
        return None;
    }
    Some(PathBuf::from(String::from_utf16_lossy(&buf[..len as usize])))
}

pub fn is_path_inside_dir(image: &Path, game_dir: &Path) -> bool {
    let Ok(canon_dir) = std::fs::canonicalize(game_dir) else { return false };
    let dir_s = strip_extended(&canon_dir).trim_end_matches(['\\', '/']).to_ascii_lowercase();
    let img_norm = std::fs::canonicalize(image).unwrap_or_else(|_| image.to_path_buf());
    let img_s = strip_extended(&img_norm).to_ascii_lowercase();
    img_s
        .strip_prefix(&dir_s)
        .is_some_and(|rest| rest.starts_with('\\') || rest.starts_with('/'))
}

/// Returns `(pid, exe_name)` for any running game client process inside `game_dir`.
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
                if let Some(img) = process_image_path(entry.th32ProcessID) {
                    if is_path_inside_dir(&img, game_dir) {
                        out.push((entry.th32ProcessID, name));
                    }
                }
            }
            if unsafe { Process32NextW(snap, &mut entry) } == 0 {
                break;
            }
        }
    }
    unsafe { CloseHandle(snap) };
    out
}

/// Terminates running game client processes inside `game_dir` so locked files can be patched.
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
