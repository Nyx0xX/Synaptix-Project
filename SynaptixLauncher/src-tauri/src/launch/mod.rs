//! Starting the game: suspended spawn, `Synaptix.dll` injection, resume (R-S2).
//! Windows only; the injection trick needs the launcher and the game to have the same bitness.
mod handle;
mod inject;
#[cfg(all(test, target_pointer_width = "32"))]
mod probe_test;
mod spawn;

use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

use synaptix_core::process::client_manifest;
use synaptix_core::process::laa_patch::{self, MACHINE_X64, MACHINE_X86};
use synaptix_core::process::nextgen_handoff::{self, NextGenHandoff};
use windows_sys::Win32::Foundation::GetLastError;

pub const NEXTGEN_EXE: &str = "SynaptixClient.exe";
pub const HOOK_DLL: [&str; 2] = ["Synaptix", "Synaptix.dll"];
const CLIENT_MANIFEST_KEY_FILE: &str = include_str!("../../client_manifest_pubkey.hex");

#[derive(Debug, thiserror::Error)]
pub enum LaunchError {
    #[error("required file is missing: {0}")]
    Missing(PathBuf),
    #[error("the game is 32-bit but this launcher build is not; use the 32-bit launcher build")]
    Bitness,
    #[error("{0}")]
    Message(&'static str),
    #[error("{op} failed (Windows error {code})")]
    Win { op: &'static str, code: u32 },
    #[error(transparent)]
    Exe(#[from] laa_patch::LaaError),
}

impl LaunchError {
    pub fn win(op: &'static str) -> Self {
        // SAFETY: reads the calling thread's last-error value.
        Self::Win { op, code: unsafe { GetLastError() } }
    }

    /// Key into `copy.json` on the UI side.
    pub fn code(&self) -> &'static str {
        match self {
            Self::Missing(_) => "launch.missingFile",
            Self::Bitness => "launch.bitness",
            Self::Message(_) => "launch.inject",
            Self::Win { .. } => "launch.win",
            Self::Exe(_) => "launch.badExe",
        }
    }
}

pub fn nextgen_exe(game_dir: &Path) -> PathBuf {
    game_dir.join(NEXTGEN_EXE)
}

pub fn has_nextgen_x64(game_dir: &Path) -> bool {
    let exe = nextgen_exe(game_dir);
    exe.is_file() && laa_patch::pe_machine(&exe).is_ok_and(|m| m == MACHINE_X64)
}

pub fn hook_dll(game_dir: &Path) -> PathBuf {
    HOOK_DLL.iter().fold(game_dir.to_path_buf(), |p, s| p.join(s))
}

/// Preflight for the 64-bit NextGen client (`SynaptixClient.exe`, PE64 `0x8664`).
/// Verifies `client_manifest.json` + `.sig` when a dedicated Ed25519 key is embedded.
pub fn preflight_nextgen(game_dir: &Path) -> Result<(), LaunchError> {
    let exe = nextgen_exe(game_dir);
    if !exe.is_file() {
        return Err(LaunchError::Missing(exe));
    }
    if laa_patch::pe_machine(&exe)? != MACHINE_X64 {
        return Err(LaunchError::Message("SynaptixClient.exe is not a 64-bit executable"));
    }
    let ring = client_manifest::parse_keyring(CLIENT_MANIFEST_KEY_FILE);
    if !ring.is_empty() {
        client_manifest::verify_client_dir(game_dir, &ring)
            .map_err(|_| LaunchError::Message("Client integrity manifest verification failed"))?;
    }
    Ok(())
}

/// Spawns `SynaptixClient.exe --stdin-handoff start` with piped UTF-8 JSON `NextGenHandoff`
/// and immediately closes child stdin (EOF). Zero disk footprint, zero CLI secret exposure.
pub fn start_nextgen_with_handoff(game_dir: &Path, handoff: &NextGenHandoff) -> Result<(), LaunchError> {
    let payload = nextgen_handoff::serialize_handoff(handoff)
        .map_err(|_| LaunchError::Message("Failed to serialize NextGen launch handoff"))?;
    let mut child = Command::new(nextgen_exe(game_dir))
        .args(["--stdin-handoff", "start"])
        .current_dir(game_dir)
        .stdin(Stdio::piped())
        .spawn()
        .map_err(|e| LaunchError::Win { op: "CreateProcess", code: e.raw_os_error().unwrap_or(0) as u32 })?;
    if let Some(mut stdin) = child.stdin.take() {
        stdin
            .write_all(&payload)
            .and_then(|()| stdin.flush())
            .map_err(|e| LaunchError::Win { op: "WritePipe", code: e.raw_os_error().unwrap_or(0) as u32 })?;
        // Dropping `stdin` closes the write end immediately (EOF).
    } else {
        let _ = child.kill();
        return Err(LaunchError::Message("Child stdin pipe unavailable"));
    }
    Ok(())
}

pub fn preflight_bin(game_dir: &Path, exe: &Path, machine: u16) -> Result<(), LaunchError> {
    if !exe.is_file() {
        return Err(LaunchError::Missing(exe.to_path_buf()));
    }
    if machine == MACHINE_X86 {
        let dll = hook_dll(game_dir);
        if !dll.is_file() {
            return Err(LaunchError::Missing(dll));
        }
        if !cfg!(target_pointer_width = "32") {
            return Err(LaunchError::Bitness);
        }
    }
    Ok(())
}

pub fn start_bin(game_dir: &Path, exe: &Path, machine: u16) -> Result<(), LaunchError> {
    if machine == MACHINE_X64 {
        return start_x64_exe(exe, game_dir);
    }
    let game = spawn::spawn_suspended(exe, game_dir)?;
    let result = inject::inject(&game, &hook_dll(game_dir)).and_then(|()| game.resume());
    if result.is_err() {
        game.kill();
    }
    result
}

fn start_x64_exe(exe: &Path, game_dir: &Path) -> Result<(), LaunchError> {
    std::process::Command::new(exe)
        .arg("start")
        .current_dir(game_dir)
        .spawn()
        .map(|_| ())
        .map_err(|e| LaunchError::Win { op: "CreateProcess", code: e.raw_os_error().unwrap_or(0) as u32 })
}
