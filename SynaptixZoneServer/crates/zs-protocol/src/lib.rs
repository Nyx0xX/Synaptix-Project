//! RF Online AoP 4.15 ZoneServer wire primitives, `VCAES` outer encrypted framing (`3 + 16k` B),
//! plain `_MSG_HEADER` framing (`4 + N` B), Gate `:27780` bootstrap codecs, Anti-SpeedHack
//! `[102, 2..3]`, and `SynaptixGuard` / `StatUncap32` wire extensions.

#![allow(non_snake_case, non_camel_case_types)]

pub mod atmosphere_wire;
pub mod chat_wire;
pub mod chipwar_wire;
pub mod combat_wire;
pub mod economy_social_wire;
pub mod frame;
pub mod gate_wire;
pub mod init_wire;
pub mod item_wire;
pub mod monster_wire;
pub mod move_wire;
pub mod quest_wire;
pub mod social_wire;
pub mod stat_uncap;
pub mod summon_wire;

use serde::{Deserialize, Serialize};
use thiserror::Error;
use zs_crypto::ZsCryptoError;

/// Native hard world capacity (`g_Player[2532]` @ `.c:33432`, `0x9E4`).
pub const MAX_PLAYER: usize = 2532;

/// Canonical 32-byte MD5 client version check key (`CMainThread::ms_szClientVerCheck`, `.c:197376`).
pub const DEFAULT_CLIENT_VER_CHECK_KEY: &str = "4ec74e3e8d40705eaf389410eb131999";

/// Native `ZoneServer_Regular_1_0_x64 (Default).exe` protocol version (`CUserDB::Enter_Account`, `.c:124353`).
pub const PROTOCOL_VER_DEFAULT_415: u32 = 126_455;

/// Native `ZoneServer_Regular_1_0_x64 (4GAMEID).exe` / PH client & `SynaptixClient` protocol version.
pub const PROTOCOL_VER_4GAMEID_PH: u32 = 100_644;

pub type Result<T, E = ProtocolError> = std::result::Result<T, E>;

#[derive(Debug, Error)]
pub enum ProtocolError {
    #[error("truncated frame: expected >= {expected} bytes, got {actual}")]
    TruncatedFrame { expected: usize, actual: usize },
    #[error("invalid payload: {0}")]
    InvalidPayload(&'static str),
    #[error("invalid plain RF frame length {0} (valid 4..=32768)")]
    InvalidPlainLength(u16),
    #[error("invalid encrypted VCAES envelope length {0}")]
    InvalidEncryptedLength(u16),
    #[error("invalid VCAES envelope padding byte {0} (must be 0..=15)")]
    InvalidEnvelopePadding(u8),
    #[error("decrypted inner _MSG_HEADER size {inner} does not fit unpadded block length {available}")]
    InnerSizeMismatch { inner: u16, available: usize },
    #[error("truncated payload for [{type0}, {type1}]: expected >= {expected} bytes, got {actual}")]
    TruncatedPayload {
        type0: u8,
        type1: u8,
        expected: usize,
        actual: usize,
    },
    #[error("exact payload size mismatch for [{type0}, {type1}]: expected {expected} bytes, got {actual}")]
    ExactPayloadMismatch {
        type0: u8,
        type1: u8,
        expected: usize,
        actual: usize,
    },
    #[error("crypto error: {0}")]
    Crypto(#[from] ZsCryptoError),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

/// Wire framing width mode supporting both stock 16-bit AoP 4.15 and Synaptix 32-bit `StatUncapProtocol.h`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum WireMode {
    #[default]
    Vanilla415,
    StatUncap32,
}

/// Native: `struct _MSG_HEADER` @ `.h:30483-30489` (`sizeof == 4`, `#pragma pack(1)`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _MSG_HEADER {
    pub m_wSize: u16,
    pub m_byType: [u8; 2],
}

impl _MSG_HEADER {
    pub const SIZE: usize = 4;

    #[inline]
    pub fn new(payload_len: usize, type0: u8, type1: u8) -> Result<Self, ProtocolError> {
        let total = Self::SIZE.saturating_add(payload_len);
        if total > u16::MAX as usize {
            return Err(ProtocolError::InvalidPlainLength(u16::MAX));
        }
        Ok(Self {
            m_wSize: total as u16,
            m_byType: [type0, type1],
        })
    }

    #[inline]
    pub fn from_bytes(b: &[u8; 4]) -> Self {
        Self {
            m_wSize: u16::from_le_bytes([b[0], b[1]]),
            m_byType: [b[2], b[3]],
        }
    }

    #[inline]
    pub fn to_bytes(self) -> [u8; 4] {
        let sz = self.m_wSize.to_le_bytes();
        [sz[0], sz[1], self.m_byType[0], self.m_byType[1]]
    }
}

/// Native: `struct _CLID` @ `.h:17184-17188` (`sizeof == 6`, `wIndex: u16` + `dwSerial: u32`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
pub struct _CLID {
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _CLID {
    pub const SIZE: usize = 6;
    pub const NONE: Self = Self {
        wIndex: u16::MAX,
        dwSerial: u32::MAX,
    };

    #[inline]
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            wIndex: u16::from_le_bytes([b[0], b[1]]),
            dwSerial: u32::from_le_bytes([b[2], b[3], b[4], b[5]]),
        }
    }

    #[inline]
    pub fn to_bytes(self) -> [u8; 6] {
        let idx = self.wIndex.to_le_bytes();
        let ser = self.dwSerial.to_le_bytes();
        [idx[0], idx[1], ser[0], ser[1], ser[2], ser[3]]
    }
}

/// Native: `struct _GLBID` @ `.h:17034-17040` (`sizeof == 8`, `dwIndex: u32` + `dwSerial: u32`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
pub struct _GLBID {
    pub dwIndex: u32,
    pub dwSerial: u32,
}

impl _GLBID {
    pub const SIZE: usize = 8;

    #[inline]
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            dwIndex: u32::from_le_bytes([b[0], b[1], b[2], b[3]]),
            dwSerial: u32::from_le_bytes([b[4], b[5], b[6], b[7]]),
        }
    }

    #[inline]
    pub fn to_bytes(self) -> [u8; 8] {
        let idx = self.dwIndex.to_le_bytes();
        let ser = self.dwSerial.to_le_bytes();
        [idx[0], idx[1], idx[2], idx[3], ser[0], ser[1], ser[2], ser[3]]
    }
}

/// Cross-platform wire representation of Win32 `_SYSTEMTIME` (`sizeof == 16`, 8 x `u16 LE`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub struct _SYSTEMTIME {
    pub wYear: u16,
    pub wMonth: u16,
    pub wDayOfWeek: u16,
    pub wDay: u16,
    pub wHour: u16,
    pub wMinute: u16,
    pub wSecond: u16,
    pub wMilliseconds: u16,
}

impl _SYSTEMTIME {
    pub const SIZE: usize = 16;

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            wYear: u16::from_le_bytes([b[0], b[1]]),
            wMonth: u16::from_le_bytes([b[2], b[3]]),
            wDayOfWeek: u16::from_le_bytes([b[4], b[5]]),
            wDay: u16::from_le_bytes([b[6], b[7]]),
            wHour: u16::from_le_bytes([b[8], b[9]]),
            wMinute: u16::from_le_bytes([b[10], b[11]]),
            wSecond: u16::from_le_bytes([b[12], b[13]]),
            wMilliseconds: u16::from_le_bytes([b[14], b[15]]),
        }
    }

    pub fn to_bytes(self) -> [u8; 16] {
        let mut out = [0u8; 16];
        out[0..2].copy_from_slice(&self.wYear.to_le_bytes());
        out[2..4].copy_from_slice(&self.wMonth.to_le_bytes());
        out[4..6].copy_from_slice(&self.wDayOfWeek.to_le_bytes());
        out[6..8].copy_from_slice(&self.wDay.to_le_bytes());
        out[8..10].copy_from_slice(&self.wHour.to_le_bytes());
        out[10..12].copy_from_slice(&self.wMinute.to_le_bytes());
        out[12..14].copy_from_slice(&self.wSecond.to_le_bytes());
        out[14..16].copy_from_slice(&self.wMilliseconds.to_le_bytes());
        out
    }
}

/// Native: `struct _EQUIPKEY` @ `.h:19278-19281` (`sizeof == 2`, `zItemIndex: i16`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub struct _EQUIPKEY {
    pub zItemIndex: i16,
}

impl _EQUIPKEY {
    pub const EMPTY: Self = Self { zItemIndex: -1 };
}

/// Writes a NUL-terminated fixed-length ASCII/UTF-8 C string buffer (`[u8; N]`),
/// preserving at least 1 trailing NUL byte.
#[inline]
pub fn write_fixed_cstr<const N: usize>(s: &str) -> [u8; N] {
    let mut out = [0u8; N];
    if N == 0 {
        return out;
    }
    let bytes = s.as_bytes();
    let take = bytes.len().min(N - 1);
    out[..take].copy_from_slice(&bytes[..take]);
    out
}

/// Reads a NUL-terminated string from a fixed-size wire slice.
#[inline]
pub fn read_fixed_cstr(bytes: &[u8]) -> String {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}

#[inline]
pub fn check_min_len(type0: u8, type1: u8, payload: &[u8], expected: usize) -> Result<(), ProtocolError> {
    if payload.len() < expected {
        return Err(ProtocolError::TruncatedPayload {
            type0,
            type1,
            expected,
            actual: payload.len(),
        });
    }
    Ok(())
}

#[inline]
pub fn check_exact_len(type0: u8, type1: u8, payload: &[u8], expected: usize) -> Result<(), ProtocolError> {
    if payload.len() != expected {
        return Err(ProtocolError::ExactPayloadMismatch {
            type0,
            type1,
            expected,
            actual: payload.len(),
        });
    }
    Ok(())
}
