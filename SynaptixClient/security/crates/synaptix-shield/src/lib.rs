//! `synaptix-shield`: Defense-in-depth client security crate for `SynaptixClient`
//! (`ReforgedFaithOnline.exe` / `SynaptixCore.dll`).
//!
//! Security design invariants:
//! - **Zero private secrets in the client binary:** Only Ed25519 verifying public keys and
//!   X25519 log-sealing public keys are embedded in client builds.
//! - **Server-authoritative enforcement:** Watchdog detections and integrity hashes produce
//!   compact, cryptographically bound telemetry (`ShieldFlags` + `AttestationResponse`) sent to
//!   `SynaptixZoneServer`; the server decides enforcement policy.
//! - **Zero `.unwrap()` / `.expect()`** on production code paths.
//! - **Memory hygiene:** Ephemeral secrets and handoff buffers are wiped with `zeroize`.

#![deny(unsafe_code)]

pub mod handoff;
pub mod integrity;
pub mod sealed_log;
pub mod server_pin;
pub mod watchdog;

use serde::{Deserialize, Serialize};
use thiserror::Error;
use zeroize::Zeroize;

/// Structured security telemetry bitmask reported to `SynaptixZoneServer` during attestation.
///
/// Each bit represents an independent observation; never assume a single telemetry flag alone
/// warrants a permanent ban (server applies progressive policy).
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct ShieldFlags(pub u32);

impl ShieldFlags {
    pub const NONE: u32 = 0;
    /// Active user-mode or remote debugger detected (`IsDebuggerPresent` / `CheckRemoteDebuggerPresent`).
    pub const DEBUGGER_ATTACHED: u32 = 1 << 0;
    /// Suspicious or unsigned foreign DLL loaded from outside Windows System32 / game directory.
    pub const FOREIGN_MODULE_DETECTED: u32 = 1 << 1;
    /// Potential proxy DLL (`vulkan-1.dll`, `dxgi.dll`, `d3d11.dll`, `version.dll`, etc.) in game dir.
    pub const PROXY_DLL_DETECTED: u32 = 1 << 2;
    /// GPU/graphics frame ripper or capture layer active (RenderDoc, PIX, NinjaRipper, VK capture env).
    pub const GRAPHICS_RIPPER_DETECTED: u32 = 1 << 3;
    /// Inline JMP/trampoline hook detected on critical NTDLL / Kernel32 security APIs.
    pub const API_HOOK_DETECTED: u32 = 1 << 4;
    /// Known cheat/RE/packet-injection process or window detected (Cheat Engine, x64dbg, Frida, WPE, etc.).
    pub const CHEAT_TOOL_DETECTED: u32 = 1 << 5;
    /// Cross-clock drift exceeded speedhack tolerance (`QPC` vs `GetTickCount64` / wall clock).
    pub const CLOCK_SPEEDHACK_DRIFT: u32 = 1 << 6;
    /// Runtime `.text` section hash of `SynaptixCore.dll` diverged from baseline (memory byte patch).
    pub const CODE_SECTION_TAMPERED: u32 = 1 << 7;
    /// Client file manifest signature invalid, missing, tampered, or NTFS reparse point detected.
    pub const MANIFEST_INTEGRITY_FAILED: u32 = 1 << 8;
    /// Server identity handshake signature did not match pinned official Synaptix server key.
    pub const SERVER_PIN_MISMATCH: u32 = 1 << 9;
    /// Synthetic/injected input (`LLKHF_INJECTED`/`LLMHF_INJECTED`) or zero-jitter macro cadence detected.
    pub const SYNTHETIC_INPUT_ANOMALY: u32 = 1 << 10;
    /// Virtual machine / sandbox farm indicators observed (informational server policy signal).
    pub const VM_ENVIRONMENT_OBSERVED: u32 = 1 << 11;
    /// Watchdog thread failed to advance liveness counter within expected window.
    pub const WATCHDOG_STALLED: u32 = 1 << 12;

    #[inline]
    pub const fn empty() -> Self {
        Self(0)
    }

    #[inline]
    pub fn set(&mut self, bit: u32) {
        self.0 |= bit;
    }

    #[inline]
    pub const fn contains(self, bit: u32) -> bool {
        (self.0 & bit) != 0
    }

    #[inline]
    pub const fn bits(self) -> u32 {
        self.0
    }

    #[inline]
    pub const fn is_clean(self) -> bool {
        self.0 == 0
    }
}

#[derive(Debug, Error)]
pub enum ShieldError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("JSON serialization/deserialization error: {0}")]
    Json(#[from] serde_json::Error),
    #[error("invalid hex encoding: {0}")]
    Hex(#[from] hex::FromHexError),
    #[error("invalid cryptographic key material: {0}")]
    InvalidKey(String),
    #[error("cryptographic operation failed: {0}")]
    Crypto(String),
    #[error("signature verification failed: {0}")]
    SignatureInvalid(String),
    #[error("integrity check failed for '{path}': {reason}")]
    IntegrityFailed { path: String, reason: String },
    #[error("NTFS reparse point or symlink rejected: {0}")]
    ReparsePointRejected(String),
    #[error("key ID '{0}' is not trusted")]
    UntrustedKeyId(String),
    #[error("sealed log format error: {0}")]
    LogFormat(String),
    #[error("server identity challenge expired or invalid: {0}")]
    ServerPinFailed(String),
}

/// Fill OS cryptographically secure random bytes into `dest`.
pub fn fill_random(dest: &mut [u8]) -> Result<(), ShieldError> {
    getrandom::fill(dest).map_err(|e| ShieldError::Crypto(format!("OS CSPRNG failed: {e}")))
}

/// Decode a fixed 32-byte hex string into `[u8; 32]`.
pub fn decode_hex_32(input: &str) -> Result<[u8; 32], ShieldError> {
    let trimmed = input.trim();
    let bytes = hex::decode(trimmed)?;
    if bytes.len() != 32 {
        return Err(ShieldError::InvalidKey(format!(
            "expected 32 bytes (64 hex chars), got {} bytes",
            bytes.len()
        )));
    }
    let mut out = [0u8; 32];
    out.copy_from_slice(&bytes);
    Ok(out)
}

/// Securely wipe a file on disk by overwriting its contents with zeros before unlinking.
/// Used for single-use handoff artifacts such as `System/DefaultSet.tmp`.
pub fn secure_wipe_and_delete(path: &std::path::Path) -> Result<(), ShieldError> {
    use std::fs::OpenOptions;
    use std::io::{Seek, SeekFrom, Write};

    if integrity::is_reparse_or_symlink(path)? {
        return Err(ShieldError::ReparsePointRejected(
            path.display().to_string(),
        ));
    }
    let meta = std::fs::metadata(path)?;
    let len = meta.len();
    if len > 0 {
        let mut f = OpenOptions::new().write(true).open(path)?;
        f.seek(SeekFrom::Start(0))?;
        let mut zeros = [0u8; 4096];
        let mut remaining = len;
        while remaining > 0 {
            let chunk = (remaining as usize).min(zeros.len());
            f.write_all(&zeros[..chunk])?;
            remaining -= chunk as u64;
        }
        f.sync_all()?;
        zeros.zeroize();
    }
    std::fs::remove_file(path)?;
    Ok(())
}
