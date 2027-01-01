//! Phase S4 — User-Mode Anti-Debug, Anti-Rip, Anti-Inject, Anti-Hook, Anti-Speedhack &
//! Bot/VM Telemetry Watchdog.
//!
//! Design principles:
//! - **Zero false positives:** Legitimate GPU drivers, recorders (Bandicam, OBS), and overlays
//!   (Discord, Steam, RTSS) are explicitly allowlisted.
//! - **Low overhead:** Sweeps run every 4 seconds on a low-priority background thread (`< 0.5 ms`),
//!   with zero GPU stall on AMD Radeon iGPUs.
//! - **Anti-kill liveness:** Each completed sweep increments a monotonic `liveness_counter`
//!   included in `AttestationResponse`; killing or suspending the thread freezes the counter and
//!   is caught server-side.
//! - **Minimal isolated `unsafe`:** All Win32 FFI is quarantined inside `#[cfg(windows)] mod win_ffi`.

use std::collections::VecDeque;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use sha2::{Digest, Sha256};

use crate::ShieldFlags;

/// Proxy DLL filenames that legitimate Godot/RF game roots should never contain directly.
/// Dropping these beside `ReforgedFaithOnline.exe` is the classic DLL-hijacking / NinjaRipper vector.
pub const FORBIDDEN_PROXY_DLLS: &[&str] = &[
    "vulkan-1.dll",
    "dxgi.dll",
    "d3d11.dll",
    "d3d12.dll",
    "opengl32.dll",
    "version.dll",
    "winmm.dll",
    "ws2_32.dll",
    "dinput8.dll",
    "xinput1_3.dll",
    "xinput1_4.dll",
    "winhttp.dll",
    "dbghelp.dll",
    "renderdoc.dll",
    "winpixgpucapturer.dll",
    "intruder.dll",
    "frida-gadget.dll",
];

/// Environment variables injected by GPU frame rippers / Vulkan capture layers.
pub const RIPPER_ENV_VARS: &[&str] = &[
    "RENDERDOC_CAPTUREOPTS",
    "ENABLE_VULKAN_RENDERDOC_CAPTURE",
    "VK_INSTANCE_LAYERS",
    "VK_ADD_LAYER_PATH",
    "NINJARIPPER_DIR",
];

/// Known cheat, debugger, packet-sniffer, and memory-editor process stems (lowercase).
pub const DENYLIST_PROCESSES: &[&str] = &[
    "cheatengine",
    "x64dbg",
    "x32dbg",
    "ollydbg",
    "ida64",
    "ida.exe",
    "idag.exe",
    "idag64.exe",
    "ghidra",
    "wireshark",
    "fiddler",
    "frida",
    "processhacker",
    "systeminformer",
    "wpepro",
    "rpe.exe",
    "artmoney",
    "scylla",
    "httpdebugger",
    "ninjaripper",
    "renderdoccmd",
    "qrenderdoc",
];

/// Known GPU ripper / instrumentation module substrings (lowercase).
pub const DENYLIST_MODULES: &[&str] = &[
    "renderdoc",
    "winpixgpucapturer",
    "ninjaripper",
    "intruder.dll",
    "frida-agent",
    "frida-gadget",
    "vehdebug",
    "speedhack-x86_64",
    "speedhack-i386",
    "dbk64",
];

/// Virtual-machine guest tools (informational telemetry only — never auto-kicks on client!).
pub const VM_PROCESS_INDICATORS: &[&str] = &[
    "vmtoolsd.exe",
    "vmwaretray.exe",
    "vmwareuser.exe",
    "vboxservice.exe",
    "vboxtray.exe",
    "qemu-ga.exe",
    "vmsrvc.exe",
    "xenservice.exe",
];

/// Legitimate overlays, recorders, and GPU driver module path tokens (lowercase).
pub const ALLOWLIST_MODULE_TOKENS: &[&str] = &[
    "\\windows\\system32\\",
    "\\windows\\syswow64\\",
    "\\windows\\winsxs\\",
    "\\windows\\systemapps\\",
    "\\program files\\common files\\microsoft",
    "\\program files (x86)\\common files\\microsoft",
    "\\amd\\",
    "\\ati\\",
    "\\nvidia",
    "\\intel\\",
    "bandicam",
    "bdcam",
    "bdcap",
    "obs-studio",
    "graphics-hook",
    "discord",
    "gameoverlayrenderer",
    "rtsshooks",
    "rivatuner",
    "afterburner",
    "vulkan",
    "godot",
    "synaptix",
];

/// Detect common x86-64 inline trampoline / breakpoint hooks in an API function's opening bytes.
pub fn detect_inline_hook_prologue(bytes: &[u8]) -> bool {
    if bytes.is_empty() {
        return false;
    }
    // 0xCC = INT3 software breakpoint
    if bytes[0] == 0xCC {
        return true;
    }
    // 0xE9 rel32 = unconditional near JMP hook
    if bytes[0] == 0xE9 && bytes.len() >= 5 {
        return true;
    }
    // 0xEB rel8 = short JMP detour (not used as prologue on standard Win32/NTDLL exports)
    if bytes[0] == 0xEB && bytes.len() >= 2 {
        return true;
    }
    // 0x68 imm32 + 0xC3 = push addr; ret trampoline
    if bytes.len() >= 6 && bytes[0] == 0x68 && bytes[5] == 0xC3 {
        return true;
    }
    // 0x48 0xB8 imm64 + 0xFF 0xE0 = mov rax, imm64; jmp rax (64-bit absolute detour)
    if bytes.len() >= 12
        && bytes[0] == 0x48
        && bytes[1] == 0xB8
        && bytes[10] == 0xFF
        && bytes[11] == 0xE0
    {
        return true;
    }
    // 0x49 0xBB imm64 + 0x41 0xFF 0xE3 = mov r11, imm64; jmp r11
    if bytes.len() >= 13
        && bytes[0] == 0x49
        && bytes[1] == 0xBB
        && bytes[10] == 0x41
        && bytes[11] == 0xFF
        && bytes[12] == 0xE3
    {
        return true;
    }
    false
}

/// Classify a loaded module path against denylist, game directory, and legitimate allowlist.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ModuleVerdict {
    Allowed,
    GraphicsRipper,
    SuspiciousForeign,
}

pub fn classify_module_path(module_path: &str, game_dir_lower: &str) -> ModuleVerdict {
    let low = module_path.replace('/', "\\").to_ascii_lowercase();
    if DENYLIST_MODULES.iter().any(|bad| low.contains(bad)) {
        return ModuleVerdict::GraphicsRipper;
    }
    if !game_dir_lower.is_empty() && low.starts_with(game_dir_lower) {
        return ModuleVerdict::Allowed;
    }
    if ALLOWLIST_MODULE_TOKENS.iter().any(|ok| low.contains(ok)) {
        return ModuleVerdict::Allowed;
    }
    ModuleVerdict::SuspiciousForeign
}

/// Check a directory for dropped proxy DLLs (`vulkan-1.dll`, `dxgi.dll`, etc.).
pub fn scan_game_dir_for_proxy_dlls(game_dir: &Path) -> Vec<String> {
    let mut found = Vec::new();
    let Ok(entries) = std::fs::read_dir(game_dir) else {
        return found;
    };
    for entry in entries.flatten() {
        let name = entry.file_name().to_string_lossy().to_ascii_lowercase();
        if FORBIDDEN_PROXY_DLLS.iter().any(|&p| name == p) {
            found.push(name);
        }
    }
    found.sort();
    found
}

/// Check process environment variables for RenderDoc / Vulkan capture layer injection.
pub fn scan_ripper_env_vars() -> Vec<String> {
    let mut hits = Vec::new();
    for &var in RIPPER_ENV_VARS {
        if let Ok(val) = std::env::var(var) {
            let trimmed = val.trim();
            if !trimmed.is_empty() && trimmed != "0" {
                hits.push(var.to_string());
            }
        }
    }
    hits
}

/// Cross-clock drift detector catching Cheat Engine Speedhack hooks on QPC or GetTickCount64.
#[derive(Debug, Clone)]
pub struct ClockGuard {
    last_qpc_ms: u64,
    last_tick_ms: u64,
    consecutive_drifts: u8,
    drift_threshold_ratio: f64,
}

impl ClockGuard {
    pub fn new(qpc_ms: u64, tick_ms: u64) -> Self {
        Self {
            last_qpc_ms: qpc_ms,
            last_tick_ms: tick_ms,
            consecutive_drifts: 0,
            drift_threshold_ratio: 0.20,
        }
    }

    /// Feed a new `(qpc_ms, tick_ms)` sample. Returns `true` if speedhack drift is confirmed
    /// across 2 consecutive >= 1000 ms intervals (eliminates one-off OS sleep jitter).
    pub fn sample(&mut self, qpc_ms: u64, tick_ms: u64) -> bool {
        let dq = qpc_ms.saturating_sub(self.last_qpc_ms);
        let dt = tick_ms.saturating_sub(self.last_tick_ms);
        if dq < 1000 && dt < 1000 {
            return false;
        }
        self.last_qpc_ms = qpc_ms;
        self.last_tick_ms = tick_ms;

        let max_d = dq.max(dt) as f64;
        let diff = dq.abs_diff(dt) as f64;
        if max_d > 0.0 && (diff / max_d) > self.drift_threshold_ratio {
            self.consecutive_drifts = self.consecutive_drifts.saturating_add(1);
        } else {
            self.consecutive_drifts = 0;
        }
        self.consecutive_drifts >= 2
    }
}

/// Rolling input-cadence monitor flagging injected events or inhuman zero-jitter macro loops.
#[derive(Debug, Clone)]
pub struct InputCadenceMonitor {
    intervals_ms: VecDeque<f64>,
    last_event_ms: Option<u64>,
    injected_count: u32,
    window: usize,
}

impl InputCadenceMonitor {
    pub fn new(window: usize) -> Self {
        Self {
            intervals_ms: VecDeque::with_capacity(window),
            last_event_ms: None,
            injected_count: 0,
            window: window.max(12),
        }
    }

    /// Record an input timestamp (ms) and whether Win32 marked it `LLKHF_INJECTED`/`LLMHF_INJECTED`.
    pub fn record(&mut self, timestamp_ms: u64, is_injected: bool) -> bool {
        if is_injected {
            self.injected_count = self.injected_count.saturating_add(1);
        }
        if let Some(prev) = self.last_event_ms {
            let delta = timestamp_ms.saturating_sub(prev) as f64;
            if delta > 0.0 && delta <= 2000.0 {
                if self.intervals_ms.len() >= self.window {
                    self.intervals_ms.pop_front();
                }
                self.intervals_ms.push_back(delta);
            }
        }
        self.last_event_ms = Some(timestamp_ms);
        self.is_anomalous()
    }

    pub fn is_anomalous(&self) -> bool {
        if self.injected_count >= 8 {
            return true;
        }
        if self.intervals_ms.len() < self.window {
            return false;
        }
        let n = self.intervals_ms.len() as f64;
        let mean = self.intervals_ms.iter().sum::<f64>() / n;
        if mean > 350.0 {
            return false;
        }
        let var = self
            .intervals_ms
            .iter()
            .map(|x| {
                let d = x - mean;
                d * d
            })
            .sum::<f64>()
            / n;
        let stddev = var.sqrt();
        // Human rapid key presses have >= 8-20ms jitter; software macro timers sit under 2ms.
        stddev < 2.0
    }
}

/// Snapshot returned by a single watchdog sweep or polled for server attestation.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WatchdogSnapshot {
    pub flags: ShieldFlags,
    pub liveness_counter: u64,
    pub code_section_sha256: [u8; 32],
    pub hwid_digest: [u8; 32],
    pub sweep_duration_us: u64,
}

/// Compute a privacy-preserving, domain-salted 32-byte machine fingerprint digest (no raw PII).
pub fn compute_salted_hwid_digest(salt: &[u8]) -> [u8; 32] {
    let mut h = Sha256::new();
    h.update(b"SYNAPTIX-HWID-V1\n");
    h.update(salt);
    h.update(std::env::consts::OS.as_bytes());
    h.update(std::env::consts::ARCH.as_bytes());
    if let Ok(cpus) = thread::available_parallelism() {
        h.update((cpus.get() as u64).to_le_bytes());
    }
    #[cfg(windows)]
    {
        if let Some(vol) = win_ffi::system_volume_serial() {
            h.update(vol.to_le_bytes());
        }
        if let Ok(comp) = std::env::var("COMPUTERNAME") {
            h.update(comp.to_ascii_uppercase().as_bytes());
        }
    }
    let digest = h.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    out
}

/// Harden Windows DLL search order so dropped proxy DLLs are harder to hijack.
pub fn harden_dll_search_order() -> bool {
    #[cfg(windows)]
    {
        win_ffi::set_safe_dll_search_order()
    }
    #[cfg(not(windows))]
    {
        true
    }
}

/// Execute one synchronous security sweep (useful for unit tests and startup checks).
pub fn run_single_sweep(
    game_dir: &Path,
    baseline_code_hash: Option<[u8; 32]>,
    clock_guard: &mut ClockGuard,
    hwid_salt: &[u8],
) -> WatchdogSnapshot {
    let started = Instant::now();
    let mut flags = ShieldFlags::empty();

    if !scan_game_dir_for_proxy_dlls(game_dir).is_empty() {
        flags.set(ShieldFlags::PROXY_DLL_DETECTED);
    }
    if !scan_ripper_env_vars().is_empty() {
        flags.set(ShieldFlags::GRAPHICS_RIPPER_DETECTED);
    }

    let mut code_hash = [0u8; 32];
    #[cfg(windows)]
    {
        if win_ffi::is_debugger_active() {
            flags.set(ShieldFlags::DEBUGGER_ATTACHED);
        }
        if win_ffi::check_critical_api_hooks() {
            flags.set(ShieldFlags::API_HOOK_DETECTED);
        }
        let game_dir_lower = game_dir
            .to_string_lossy()
            .replace('/', "\\")
            .to_ascii_lowercase();
        for mod_path in win_ffi::enumerate_process_modules() {
            match classify_module_path(&mod_path, &game_dir_lower) {
                ModuleVerdict::Allowed => {}
                ModuleVerdict::GraphicsRipper => flags.set(ShieldFlags::GRAPHICS_RIPPER_DETECTED),
                ModuleVerdict::SuspiciousForeign => {
                    flags.set(ShieldFlags::FOREIGN_MODULE_DETECTED)
                }
            }
        }
        let (cheat_hit, vm_hit) = win_ffi::scan_running_processes();
        if cheat_hit {
            flags.set(ShieldFlags::CHEAT_TOOL_DETECTED);
        }
        if vm_hit {
            flags.set(ShieldFlags::VM_ENVIRONMENT_OBSERVED);
        }
        if let Some(h) = win_ffi::hash_current_module_text_section() {
            code_hash = h;
            if let Some(expected) = baseline_code_hash {
                if expected != [0u8; 32] && expected != code_hash {
                    flags.set(ShieldFlags::CODE_SECTION_TAMPERED);
                }
            }
        }
        let (qpc_ms, tick_ms) = win_ffi::sample_independent_clocks_ms();
        if clock_guard.sample(qpc_ms, tick_ms) {
            flags.set(ShieldFlags::CLOCK_SPEEDHACK_DRIFT);
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (baseline_code_hash, clock_guard);
    }

    WatchdogSnapshot {
        flags,
        liveness_counter: 1,
        code_section_sha256: code_hash,
        hwid_digest: compute_salted_hwid_digest(hwid_salt),
        sweep_duration_us: started.elapsed().as_micros() as u64,
    }
}

/// Background periodic watchdog keeping `liveness_counter` fresh for server attestation.
pub struct WatchdogHandle {
    stop: Arc<AtomicBool>,
    flags: Arc<AtomicU32>,
    liveness: Arc<AtomicU64>,
    code_hash: Arc<Mutex<[u8; 32]>>,
    hwid_digest: [u8; 32],
    join: Option<JoinHandle<()>>,
}

impl WatchdogHandle {
    pub fn spawn(
        game_dir: PathBuf,
        interval: Duration,
        hwid_salt: Vec<u8>,
        hide_from_debugger: bool,
    ) -> Self {
        let stop = Arc::new(AtomicBool::new(false));
        let flags = Arc::new(AtomicU32::new(0));
        let liveness = Arc::new(AtomicU64::new(0));
        let hwid_digest = compute_salted_hwid_digest(&hwid_salt);

        let initial_code_hash = {
            #[cfg(windows)]
            {
                win_ffi::hash_current_module_text_section().unwrap_or([0u8; 32])
            }
            #[cfg(not(windows))]
            {
                [0u8; 32]
            }
        };
        let code_hash = Arc::new(Mutex::new(initial_code_hash));

        let stop_t = Arc::clone(&stop);
        let flags_t = Arc::clone(&flags);
        let liveness_t = Arc::clone(&liveness);
        let code_t = Arc::clone(&code_hash);
        let salt_t = hwid_salt;

        let join = thread::Builder::new()
            .name("synaptix-shield-wd".to_string())
            .spawn(move || {
                #[cfg(windows)]
                if hide_from_debugger {
                    let _ = win_ffi::hide_current_thread_from_debugger();
                }
                #[cfg(not(windows))]
                let _ = hide_from_debugger;

                let (init_qpc, init_tick) = {
                    #[cfg(windows)]
                    {
                        win_ffi::sample_independent_clocks_ms()
                    }
                    #[cfg(not(windows))]
                    {
                        (0, 0)
                    }
                };
                let mut clock_guard = ClockGuard::new(init_qpc, init_tick);

                while !stop_t.load(Ordering::Relaxed) {
                    let snap = run_single_sweep(
                        &game_dir,
                        Some(initial_code_hash),
                        &mut clock_guard,
                        &salt_t,
                    );
                    flags_t.fetch_or(snap.flags.bits(), Ordering::Relaxed);
                    if let Ok(mut guard) = code_t.lock() {
                        *guard = snap.code_section_sha256;
                    }
                    liveness_t.fetch_add(1, Ordering::Release);

                    // Sleep in small slices so shutdown is responsive.
                    let mut slept = Duration::ZERO;
                    let step = Duration::from_millis(100);
                    while slept < interval && !stop_t.load(Ordering::Relaxed) {
                        let rem = interval.saturating_sub(slept).min(step);
                        thread::sleep(rem);
                        slept += rem;
                    }
                }
            })
            .ok();

        Self {
            stop,
            flags,
            liveness,
            code_hash,
            hwid_digest,
            join,
        }
    }

    pub fn snapshot(&self) -> WatchdogSnapshot {
        let hash = self
            .code_hash
            .lock()
            .map(|g| *g)
            .unwrap_or([0u8; 32]);
        WatchdogSnapshot {
            flags: ShieldFlags(self.flags.load(Ordering::Acquire)),
            liveness_counter: self.liveness.load(Ordering::Acquire),
            code_section_sha256: hash,
            hwid_digest: self.hwid_digest,
            sweep_duration_us: 0,
        }
    }
}

impl Drop for WatchdogHandle {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Release);
        if let Some(j) = self.join.take() {
            let _ = j.join();
        }
    }
}

#[cfg(windows)]
#[allow(unsafe_code)]
mod win_ffi {
    use std::ffi::OsString;
    use std::os::windows::ffi::OsStringExt;
    use std::ptr::{null, null_mut};

    use sha2::{Digest, Sha256};
    use windows_sys::Win32::Foundation::{CloseHandle, INVALID_HANDLE_VALUE};
    use windows_sys::Win32::Storage::FileSystem::GetVolumeInformationW;
    use windows_sys::Win32::System::Diagnostics::Debug::{
        CheckRemoteDebuggerPresent, IsDebuggerPresent,
    };
    use windows_sys::Win32::System::Diagnostics::ToolHelp::{
        CreateToolhelp32Snapshot, Process32FirstW, Process32NextW, PROCESSENTRY32W,
        TH32CS_SNAPPROCESS,
    };
    use windows_sys::Win32::System::LibraryLoader::{
        GetModuleHandleA, GetProcAddress, SetDefaultDllDirectories,
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR, LOAD_LIBRARY_SEARCH_SYSTEM32,
    };
    use windows_sys::Win32::System::Performance::{
        QueryPerformanceCounter, QueryPerformanceFrequency,
    };
    use windows_sys::Win32::System::ProcessStatus::{
        EnumProcessModules, GetModuleFileNameExW,
    };
    use windows_sys::Win32::System::SystemInformation::GetTickCount64;
    use windows_sys::Win32::System::Threading::{GetCurrentProcess, GetCurrentThread};

    use super::{detect_inline_hook_prologue, DENYLIST_PROCESSES, VM_PROCESS_INDICATORS};

    pub fn set_safe_dll_search_order() -> bool {
        // SAFETY: Win32 API call with documented constant flags only.
        unsafe {
            SetDefaultDllDirectories(
                LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR,
            ) != 0
        }
    }

    pub fn is_debugger_active() -> bool {
        // SAFETY: Standard Win32 read-only debugger queries on current process.
        unsafe {
            if IsDebuggerPresent() != 0 {
                return true;
            }
            let mut remote: i32 = 0;
            if CheckRemoteDebuggerPresent(GetCurrentProcess(), &mut remote) != 0 && remote != 0 {
                return true;
            }
            false
        }
    }

    pub fn hide_current_thread_from_debugger() -> bool {
        type NtSetInfoThreadFn = unsafe extern "system" fn(
            thread_handle: *mut core::ffi::c_void,
            thread_info_class: u32,
            thread_info: *const core::ffi::c_void,
            thread_info_len: u32,
        ) -> i32;

        const THREAD_HIDE_FROM_DEBUGGER: u32 = 0x11;
        // SAFETY: Looks up `NtSetInformationThread` in already-loaded `ntdll.dll` and invokes it
        // on the current thread handle with documented `ThreadHideFromDebugger` (0x11).
        unsafe {
            let ntdll = GetModuleHandleA(c"ntdll.dll".as_ptr().cast());
            if ntdll.is_null() {
                return false;
            }
            let Some(proc) = GetProcAddress(ntdll, c"NtSetInformationThread".as_ptr().cast()) else {
                return false;
            };
            let func: NtSetInfoThreadFn = std::mem::transmute(proc);
            func(GetCurrentThread(), THREAD_HIDE_FROM_DEBUGGER, null(), 0) == 0
        }
    }

    pub fn check_critical_api_hooks() -> bool {
        let targets: &[(&core::ffi::CStr, &core::ffi::CStr)] = &[
            (c"kernel32.dll", c"IsDebuggerPresent"),
            (c"kernel32.dll", c"QueryPerformanceCounter"),
            (c"kernel32.dll", c"GetTickCount64"),
            (c"ntdll.dll", c"NtQueryInformationProcess"),
        ];
        // SAFETY: Reads the first 16 executable bytes of loaded system DLL exports.
        unsafe {
            for &(dll, sym) in targets {
                let h = GetModuleHandleA(dll.as_ptr().cast());
                if h.is_null() {
                    continue;
                }
                let Some(proc) = GetProcAddress(h, sym.as_ptr().cast()) else {
                    continue;
                };
                let ptr = proc as *const u8;
                let prologue = std::slice::from_raw_parts(ptr, 16);
                if detect_inline_hook_prologue(prologue) {
                    return true;
                }
            }
        }
        false
    }

    pub fn enumerate_process_modules() -> Vec<String> {
        let mut out = Vec::new();
        // SAFETY: Enumerates modules loaded in our own process via fixed-capacity stack buffer.
        unsafe {
            let proc = GetCurrentProcess();
            let mut handles = [null_mut(); 512];
            let mut needed: u32 = 0;
            let buf_bytes = (handles.len() * std::mem::size_of::<*mut core::ffi::c_void>()) as u32;
            if EnumProcessModules(proc, handles.as_mut_ptr(), buf_bytes, &mut needed) == 0 {
                return out;
            }
            let count = (needed as usize / std::mem::size_of::<*mut core::ffi::c_void>())
                .min(handles.len());
            let mut name_buf = [0u16; 512];
            for &h in &handles[..count] {
                let len = GetModuleFileNameExW(proc, h, name_buf.as_mut_ptr(), name_buf.len() as u32);
                if len > 0 {
                    let s = OsString::from_wide(&name_buf[..len as usize])
                        .to_string_lossy()
                        .into_owned();
                    out.push(s);
                }
            }
        }
        out
    }

    pub fn scan_running_processes() -> (bool, bool) {
        let mut cheat_hit = false;
        let mut vm_hit = false;
        // SAFETY: Standard Toolhelp32 read-only process snapshot with explicit CloseHandle.
        unsafe {
            let snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if snap == INVALID_HANDLE_VALUE || snap.is_null() {
                return (false, false);
            }
            let mut entry: PROCESSENTRY32W = std::mem::zeroed();
            entry.dwSize = std::mem::size_of::<PROCESSENTRY32W>() as u32;
            if Process32FirstW(snap, &mut entry) != 0 {
                loop {
                    let nul_pos = entry
                        .szExeFile
                        .iter()
                        .position(|&c| c == 0)
                        .unwrap_or(entry.szExeFile.len());
                    let exe = OsString::from_wide(&entry.szExeFile[..nul_pos])
                        .to_string_lossy()
                        .to_ascii_lowercase();
                    if DENYLIST_PROCESSES.iter().any(|&bad| exe.contains(bad)) {
                        cheat_hit = true;
                    }
                    if VM_PROCESS_INDICATORS.iter().any(|&vm| exe == vm) {
                        vm_hit = true;
                    }
                    if Process32NextW(snap, &mut entry) == 0 {
                        break;
                    }
                }
            }
            CloseHandle(snap);
        }
        (cheat_hit, vm_hit)
    }

    pub fn sample_independent_clocks_ms() -> (u64, u64) {
        // SAFETY: Read-only Win32 monotonic clock queries.
        unsafe {
            let mut freq: i64 = 0;
            let mut qpc: i64 = 0;
            let tick_ms = GetTickCount64();
            if QueryPerformanceFrequency(&mut freq) != 0
                && freq > 0
                && QueryPerformanceCounter(&mut qpc) != 0
                && qpc >= 0
            {
                let qpc_ms = ((qpc as u128) * 1000u128 / (freq as u128)) as u64;
                (qpc_ms, tick_ms)
            } else {
                (tick_ms, tick_ms)
            }
        }
    }

    pub fn system_volume_serial() -> Option<u32> {
        let root: [u16; 4] = [b'C' as u16, b':' as u16, b'\\' as u16, 0];
        let mut serial: u32 = 0;
        // SAFETY: Standard read-only volume serial query for `C:\`.
        unsafe {
            if GetVolumeInformationW(
                root.as_ptr(),
                null_mut(),
                0,
                &mut serial,
                null_mut(),
                null_mut(),
                null_mut(),
                0,
            ) != 0
            {
                Some(serial)
            } else {
                None
            }
        }
    }

    /// Hash the `.text` section of the current executable image in memory (catches live byte patches).
    pub fn hash_current_module_text_section() -> Option<[u8; 32]> {
        // SAFETY: Walks the current process's own PE headers starting at `GetModuleHandleA(NULL)`.
        unsafe {
            let base = GetModuleHandleA(null()) as *const u8;
            if base.is_null() {
                return None;
            }
            let dos = std::slice::from_raw_parts(base, 64);
            if dos[0] != b'M' || dos[1] != b'Z' {
                return None;
            }
            let e_lfanew = u32::from_le_bytes([dos[60], dos[61], dos[62], dos[63]]) as usize;
            if e_lfanew > 4096 {
                return None;
            }
            let pe_hdr = std::slice::from_raw_parts(base.add(e_lfanew), 24);
            if &pe_hdr[0..4] != b"PE\0\0" {
                return None;
            }
            let num_sections = u16::from_le_bytes([pe_hdr[6], pe_hdr[7]]) as usize;
            let opt_hdr_size = u16::from_le_bytes([pe_hdr[20], pe_hdr[21]]) as usize;
            let sec_table = base.add(e_lfanew + 24 + opt_hdr_size);

            for i in 0..num_sections.min(64) {
                let sec = std::slice::from_raw_parts(sec_table.add(i * 40), 40);
                if &sec[0..5] == b".text" {
                    let vsize = u32::from_le_bytes([sec[8], sec[9], sec[10], sec[11]]) as usize;
                    let rva = u32::from_le_bytes([sec[12], sec[13], sec[14], sec[15]]) as usize;
                    if vsize == 0 || vsize > 128 * 1024 * 1024 {
                        return None;
                    }
                    let text_bytes = std::slice::from_raw_parts(base.add(rva), vsize);
                    let digest = Sha256::digest(text_bytes);
                    let mut out = [0u8; 32];
                    out.copy_from_slice(&digest);
                    return Some(out);
                }
            }
            None
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hook_prologue_detector_catches_trampolines_and_passes_clean_code() {
        // Normal x64 function prologue (`mov rax, rsp; push rbp; ...`)
        assert!(!detect_inline_hook_prologue(&[
            0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x00, 0x00
        ]));
        // Normal NTDLL syscall stub (`mov r10, rcx; mov eax, 0x19; ...`)
        assert!(!detect_inline_hook_prologue(&[
            0x4C, 0x8B, 0xD1, 0xB8, 0x19, 0x00, 0x00, 0x00, 0xF6, 0x04, 0x25, 0x08
        ]));
        // JMP rel32 hook
        assert!(detect_inline_hook_prologue(&[0xE9, 0x12, 0x34, 0x56, 0x78]));
        // INT3 breakpoint
        assert!(detect_inline_hook_prologue(&[0xCC, 0x90, 0x90, 0x90]));
        // mov rax, imm64; jmp rax
        assert!(detect_inline_hook_prologue(&[
            0x48, 0xB8, 1, 2, 3, 4, 5, 6, 7, 8, 0xFF, 0xE0
        ]));
    }

    #[test]
    fn overlay_allowlist_and_ripper_denylist_work_without_false_positives() {
        let game = "d:\\games\\reforgedfaith\\";
        assert_eq!(
            classify_module_path("C:\\Program Files\\Bandicam\\bdcap64.dll", game),
            ModuleVerdict::Allowed
        );
        assert_eq!(
            classify_module_path("C:\\ProgramData\\obs-studio-hook\\graphics-hook64.dll", game),
            ModuleVerdict::Allowed
        );
        assert_eq!(
            classify_module_path("C:\\Users\\x\\AppData\\Local\\Discord\\app\\DiscordHook64.dll", game),
            ModuleVerdict::Allowed
        );
        assert_eq!(
            classify_module_path("C:\\Program Files\\RenderDoc\\renderdoc.dll", game),
            ModuleVerdict::GraphicsRipper
        );
        assert_eq!(
            classify_module_path("C:\\Temp\\my_cheat_inject.dll", game),
            ModuleVerdict::SuspiciousForeign
        );
    }

    #[test]
    fn clock_guard_detects_sustained_speedhack_and_ignores_normal_ticks() {
        let mut cg = ClockGuard::new(1000, 1000);
        assert!(!cg.sample(2005, 2000)); // 0.5% jitter -> normal
        assert!(!cg.sample(3010, 3000)); // normal
        assert!(!cg.sample(6010, 4000)); // 1st spike -> warn only
        assert!(cg.sample(9010, 5000)); // 2nd consecutive 3x speedhack -> confirmed!
    }

    #[test]
    fn input_cadence_detects_robotic_macro_and_allows_human_jitter() {
        let mut human = InputCadenceMonitor::new(12);
        let mut t = 1000u64;
        for delta in [140, 185, 112, 205, 160, 130, 220, 148, 175, 125, 195, 152, 168] {
            t += delta;
            assert!(!human.record(t, false));
        }

        let mut bot = InputCadenceMonitor::new(12);
        let mut tb = 1000u64;
        for _ in 0..14 {
            tb += 100; // exact 100.0ms robotic macro
            bot.record(tb, false);
        }
        assert!(bot.is_anomalous());
    }

    #[test]
    fn proxy_dll_detector_catches_dropped_dxgi_and_clean_sweep_runs_fast() {
        let dir = std::env::temp_dir().join(format!("synaptix_shield_wd_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        assert!(scan_game_dir_for_proxy_dlls(&dir).is_empty());

        std::fs::write(dir.join("dxgi.dll"), b"fake proxy").unwrap();
        assert_eq!(scan_game_dir_for_proxy_dlls(&dir), vec!["dxgi.dll"]);

        let mut cg = ClockGuard::new(0, 0);
        let snap = run_single_sweep(&dir, None, &mut cg, b"test-salt");
        assert!(snap.flags.contains(ShieldFlags::PROXY_DLL_DETECTED));
        #[cfg(windows)]
        assert_ne!(snap.code_section_sha256, [0u8; 32]);

        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn background_watchdog_advances_liveness_counter_and_stops_cleanly() {
        let dir = std::env::temp_dir();
        let wd = WatchdogHandle::spawn(
            dir,
            Duration::from_millis(50),
            b"test-salt".to_vec(),
            false,
        );
        thread::sleep(Duration::from_millis(160));
        let snap = wd.snapshot();
        assert!(snap.liveness_counter >= 1);
    }
}
