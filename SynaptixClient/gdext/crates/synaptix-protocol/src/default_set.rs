//! 93-byte `System/DefaultSet.tmp` launcher handoff reader/writer (`sub_7DBAD0`, `0x007DBAD0`).
//!
//! Verified against:
//! - `RF_Online_415.bin` `sub_7DBAD0` (`C:617180-617250`)
//! - `SynaptixLauncher/crates/synaptix-core/src/process/default_set.rs` (golden 93-byte vector)
//! - Contract `CTR-012` (`launch-and-injection.md`): `SynaptixLauncher` writes plain `0u32` at
//!   offset `87..91` (`adult`), whereas native `sub_7DBAD0` XORs offset `87..91` with `0xD29C283B`
//!   and checks `== 1`. `DefaultSetHandoff::decode` transparently handles both encodings.

use std::net::Ipv4Addr;
use std::path::Path;

use serde::{Deserialize, Serialize};
use thiserror::Error;

pub const DEFAULT_SET_LEN_415: usize = 93;
pub const ACCOUNT_ID_LEN_415: usize = 51;

pub const XOR_IP: u32 = 0xCB9C_4B3A;
pub const XOR_PORT: u16 = 0x4FB6;
pub const XOR_SERIAL: u32 = 0x6E65_E0AF;
pub const XOR_KEYS: [u32; 4] = [0xCFCF_22E6, 0x5BBC_DE6F, 0xACDF_5EDA, 0xBCCD_1B37];
pub const XOR_WORLD: u16 = 0x4B3A;
pub const XOR_ALT_TAB: u32 = 0xC89C_183A;
pub const XOR_ADULT_NATIVE: u32 = 0xD29C_283B;
pub const XOR_NATION: u16 = 0x32D7;

pub const NATION_CODES: [&str; 11] = [
    "KR", "BR", "CN", "GB", "ID", "JP", "PH", "RU", "TW", "US", "TH",
];
pub const NATION_INDEX_PH: u16 = 6;

#[derive(Debug, Error)]
pub enum DefaultSetError {
    #[error("I/O error reading DefaultSet.tmp: {0}")]
    Io(#[from] std::io::Error),
    #[error("DefaultSet.tmp shorter than 93 bytes (got {0} bytes)")]
    TooShort(usize),
    #[error("nation code mismatch: file has {actual}, expected {expected}")]
    NationMismatch { actual: u16, expected: u16 },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DefaultSetHandoff {
    pub gate_ip: Ipv4Addr,
    pub gate_port: u16,
    pub account_id: String,
    pub account_serial: u32,
    pub master_keys: [u32; 4],
    pub world_id: u16,
    pub personal_serial_echo: u32,
    pub premium: u32,
    pub is_adult: bool,
    pub nation_index: u16,
}

impl DefaultSetHandoff {
    pub fn from_file(
        path: &Path,
        expected_nation: Option<u16>,
    ) -> Result<Self, DefaultSetError> {
        let bytes = std::fs::read(path)?;
        Self::decode(&bytes, expected_nation)
    }

    pub fn decode(
        bytes: &[u8],
        expected_nation: Option<u16>,
    ) -> Result<Self, DefaultSetError> {
        if bytes.len() < DEFAULT_SET_LEN_415 {
            return Err(DefaultSetError::TooShort(bytes.len()));
        }

        let ip_le = u32::from_le_bytes(bytes[0..4].try_into().unwrap()) ^ XOR_IP;
        let ip_octets = ip_le.to_le_bytes();
        let gate_ip = Ipv4Addr::from(ip_octets);
        let gate_port = u16::from_le_bytes(bytes[4..6].try_into().unwrap()) ^ XOR_PORT;

        let id_slice = &bytes[6..57];
        let id_end = id_slice
            .iter()
            .position(|&b| b == 0)
            .unwrap_or(ACCOUNT_ID_LEN_415);
        let account_id = String::from_utf8_lossy(&id_slice[..id_end]).into_owned();

        let account_serial = u32::from_le_bytes(bytes[57..61].try_into().unwrap()) ^ XOR_SERIAL;
        let mut master_keys = [0u32; 4];
        for (i, mask) in XOR_KEYS.iter().enumerate() {
            let off = 61 + i * 4;
            master_keys[i] =
                u32::from_le_bytes(bytes[off..off + 4].try_into().unwrap()) ^ mask;
        }

        let world_id = u16::from_le_bytes(bytes[77..79].try_into().unwrap()) ^ XOR_WORLD;
        let personal_serial_echo =
            u32::from_le_bytes(bytes[79..83].try_into().unwrap()) ^ XOR_ALT_TAB;
        let premium = u32::from_le_bytes(bytes[83..87].try_into().unwrap()) ^ XOR_ALT_TAB;

        // CTR-012 dual decode: SynaptixLauncher writes raw `0u32` (or `1u32`); native writes `val ^ 0xD29C283B`.
        let raw_adult = u32::from_le_bytes(bytes[87..91].try_into().unwrap());
        let is_adult = raw_adult == 1 || (raw_adult ^ XOR_ADULT_NATIVE) == 1;

        let nation_index = u16::from_le_bytes(bytes[91..93].try_into().unwrap()) ^ XOR_NATION;
        if let Some(expected) = expected_nation {
            if nation_index != expected {
                return Err(DefaultSetError::NationMismatch {
                    actual: nation_index,
                    expected,
                });
            }
        }

        Ok(Self {
            gate_ip,
            gate_port,
            account_id,
            account_serial,
            master_keys,
            world_id,
            personal_serial_echo,
            premium,
            is_adult,
            nation_index,
        })
    }

    /// Encodes a 93-byte `DefaultSet.tmp` byte-identical to `SynaptixLauncher` (`default_set.rs`).
    pub fn encode_launcher_compat(&self) -> [u8; DEFAULT_SET_LEN_415] {
        let mut out = [0u8; DEFAULT_SET_LEN_415];
        let ip_u32 = u32::from_le_bytes(self.gate_ip.octets()) ^ XOR_IP;
        out[0..4].copy_from_slice(&ip_u32.to_le_bytes());
        out[4..6].copy_from_slice(&(self.gate_port ^ XOR_PORT).to_le_bytes());

        for (slot, unit) in out[6..57].iter_mut().zip(self.account_id.encode_utf16()) {
            *slot = if unit < 0x80 { unit as u8 } else { b'?' };
        }

        out[57..61].copy_from_slice(&(self.account_serial ^ XOR_SERIAL).to_le_bytes());
        for (i, (&key, mask)) in self.master_keys.iter().zip(XOR_KEYS).enumerate() {
            let off = 61 + i * 4;
            out[off..off + 4].copy_from_slice(&(key ^ mask).to_le_bytes());
        }
        out[77..79].copy_from_slice(&(self.world_id ^ XOR_WORLD).to_le_bytes());
        out[79..83].copy_from_slice(&(self.personal_serial_echo ^ XOR_ALT_TAB).to_le_bytes());
        out[83..87].copy_from_slice(&(self.premium ^ XOR_ALT_TAB).to_le_bytes());
        let adult_u32 = u32::from(self.is_adult);
        out[87..91].copy_from_slice(&adult_u32.to_le_bytes());
        out[91..93].copy_from_slice(&(self.nation_index ^ XOR_NATION).to_le_bytes());
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const LAUNCHER_GOLDEN_HEX: &str = "454b9cca32237465737465720000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007de4656ee722cfcf6ddebc5bd95edfac331bcdbc3a4be81c9cc83b189cc800000000d132";

    #[test]
    fn matches_synaptix_launcher_93_byte_golden_vector() {
        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::new(127, 0, 0, 1),
            gate_port: 27780,
            account_id: "tester".to_string(),
            account_serial: 1234,
            master_keys: [1, 2, 3, 4],
            world_id: 0,
            personal_serial_echo: 1234,
            premium: 1,
            is_adult: false,
            nation_index: NATION_INDEX_PH,
        };
        let encoded = handoff.encode_launcher_compat();
        let hex: String = encoded.iter().map(|b| format!("{b:02x}")).collect();
        assert_eq!(hex, LAUNCHER_GOLDEN_HEX);

        let decoded = DefaultSetHandoff::decode(&encoded, Some(NATION_INDEX_PH)).unwrap();
        assert_eq!(decoded, handoff);
    }

    #[test]
    fn ctr012_handles_native_xored_adult_flag() {
        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::new(10, 0, 0, 42),
            gate_port: 27780,
            account_id: "nyx_admin".to_string(),
            account_serial: 777,
            master_keys: [0x11, 0x22, 0x33, 0x44],
            world_id: 0,
            personal_serial_echo: 777,
            premium: 1,
            is_adult: false,
            nation_index: NATION_INDEX_PH,
        };
        let mut raw = handoff.encode_launcher_compat();
        // Native sub_7DBAD0 XOR encoding for adult = 1
        raw[87..91].copy_from_slice(&(1u32 ^ XOR_ADULT_NATIVE).to_le_bytes());
        let decoded = DefaultSetHandoff::decode(&raw, Some(NATION_INDEX_PH)).unwrap();
        assert!(decoded.is_adult);
    }
}
