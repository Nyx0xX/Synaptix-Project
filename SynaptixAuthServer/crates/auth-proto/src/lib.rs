//! 100% 1:1 binary wire protocol codecs for RF Online 4.15 (`Login` `[21, x]` and `Zone/Account` `[1, x]`, `[20, 1]`, `[50, x]`).

pub mod frame;
pub mod login_wire;
pub mod zone_wire;

use serde::{Deserialize, Serialize};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum ProtoError {
    #[error("Invalid RF frame length: {0}")]
    InvalidFrameLength(u16),
    #[error("Truncated payload for opcode [{type0}, {type1}]: expected >= {expected}, got {actual}")]
    TruncatedPayload {
        type0: u8,
        type1: u8,
        expected: usize,
        actual: usize,
    },
    #[error("Unsupported login request payload length: {0}")]
    UnsupportedLoginPayload(usize),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

/// Wire `_CLID` (`sizeof == 6`, `#pragma pack(1)`): `wIndex (u16 LE)` + `dwSerial (u32 LE)`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
pub struct ClId {
    pub index: u16,
    pub serial: u32,
}

impl ClId {
    pub const NONE: Self = Self {
        index: u16::MAX,
        serial: u32::MAX,
    };

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            index: u16::from_le_bytes([b[0], b[1]]),
            serial: u32::from_le_bytes([b[2], b[3], b[4], b[5]]),
        }
    }

    pub fn to_bytes(self) -> [u8; 6] {
        let idx = self.index.to_le_bytes();
        let ser = self.serial.to_le_bytes();
        [idx[0], idx[1], ser[0], ser[1], ser[2], ser[3]]
    }
}

/// Wire `_GLBID` (`sizeof == 8`, `#pragma pack(1)`): `dwIndex (u32 LE)` + `dwSerial (u32 LE)`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
pub struct GlbId {
    pub index: u32,
    pub serial: u32,
}

impl GlbId {
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            index: u32::from_le_bytes([b[0], b[1], b[2], b[3]]),
            serial: u32::from_le_bytes([b[4], b[5], b[6], b[7]]),
        }
    }

    pub fn to_bytes(self) -> [u8; 8] {
        let idx = self.index.to_le_bytes();
        let ser = self.serial.to_le_bytes();
        [
            idx[0], idx[1], idx[2], idx[3], ser[0], ser[1], ser[2], ser[3],
        ]
    }
}

/// Win32 `SYSTEMTIME` (`sizeof == 16`, 8 x `u16 LE`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct WinSystemTime {
    pub year: u16,
    pub month: u16,
    pub day_of_week: u16,
    pub day: u16,
    pub hour: u16,
    pub minute: u16,
    pub second: u16,
    pub milliseconds: u16,
}

impl WinSystemTime {
    pub fn to_bytes(self) -> [u8; 16] {
        let mut out = [0u8; 16];
        out[0..2].copy_from_slice(&self.year.to_le_bytes());
        out[2..4].copy_from_slice(&self.month.to_le_bytes());
        out[4..6].copy_from_slice(&self.day_of_week.to_le_bytes());
        out[6..8].copy_from_slice(&self.day.to_le_bytes());
        out[8..10].copy_from_slice(&self.hour.to_le_bytes());
        out[10..12].copy_from_slice(&self.minute.to_le_bytes());
        out[12..14].copy_from_slice(&self.second.to_le_bytes());
        out[14..16].copy_from_slice(&self.milliseconds.to_le_bytes());
        out
    }
}

/// Copies up to `N - 1` bytes of `s` into a NUL-terminated fixed-size wire buffer.
pub fn write_cstr<const N: usize>(s: &str) -> [u8; N] {
    let mut out = [0u8; N];
    if N == 0 {
        return out;
    }
    let bytes = s.as_bytes();
    let take = bytes.len().min(N - 1);
    out[..take].copy_from_slice(&bytes[..take]);
    out
}

/// Reads a NUL-terminated ASCII/lossy UTF-8 string from a fixed-size wire buffer.
pub fn read_cstr(bytes: &[u8]) -> String {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}
