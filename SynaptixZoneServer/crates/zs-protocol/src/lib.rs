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
pub mod world_special_wire;

use serde::{Deserialize, Serialize};
use thiserror::Error;
use zs_crypto::ZsCryptoError;

/// Native hard world capacity (`g_Player[2532]` @ `.c:33432`, `0x9E4`).
pub const MAX_PLAYER: usize = 2532;

/// Canonical 32-byte MD5 client version check key (`CMainThread::ms_szClientVerCheck`, `.c:197376`).
pub const DEFAULT_CLIENT_VER_CHECK_KEY: &str = "4ec74e3e8d40705eaf389410eb131999";

/// Default protocol version sent by `SynaptixClient` (and `CUserDB::Enter_Account`, `.c:124353`).
pub const PROTOCOL_VER_DEFAULT_415: u32 = 126_455;

/// Literal protocol version sent by the native `RF_Online_415.bin` client (NOT `SynaptixClient`).
pub const PROTOCOL_VER_NATIVE_CLIENT_415: u32 = 100_644;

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

#[cfg(test)]
mod s3_contract_tests {
    use crate::economy_social_wire::{
        _d_trade_add_request_clzo, _d_trade_bet_request_clzo, _post_serial_request_clzo,
        _unmannedtrader_buy_item_request_clzo,
    };
    use crate::item_wire::{
        _exchange_gold_for_dalant_request_clzo, _trunk_io_move_request_clzo,
    };

    #[test]
    fn s3_golden_hex_fixtures_match_contract() {
        // 1. [12, 11] exchange_gold_for_dalant_12_11: 64 00 00 00 (dwGold = 100)
        let f1 = _exchange_gold_for_dalant_request_clzo { dwGold: 100 }.encode();
        assert_eq!((f1.type0, f1.type1), (12, 11));
        assert_eq!(f1.payload.as_ref(), &[0x64, 0x00, 0x00, 0x00]);
        assert_eq!(
            _exchange_gold_for_dalant_request_clzo::decode(&f1.payload).unwrap().dwGold,
            100
        );

        // 2. [34, 14] trunk_io_move_34_14: 00 01 0a 00 00
        let f2 = _trunk_io_move_request_clzo {
            byStartStorageIndex: 0,
            byTarStorageIndex: 1,
            wItemSerial: 10,
            byClientSlotIndex: 0,
        }
        .encode();
        assert_eq!((f2.type0, f2.type1), (34, 14));
        assert_eq!(f2.payload.as_ref(), &[0x00, 0x01, 0x0a, 0x00, 0x00]);
        assert_eq!(
            _trunk_io_move_request_clzo::decode(&f2.payload).unwrap().wItemSerial,
            10
        );

        // 3. [18, 13] dtrade_add_18_13: 00 0c 00 00 00 00 01
        let f3 = _d_trade_add_request_clzo {
            byStorageCode: 0,
            dwSerial: 12,
            bySlotIndex: 0,
            byAmount: 1,
        }
        .encode();
        assert_eq!((f3.type0, f3.type1), (18, 13));
        assert_eq!(f3.payload.as_ref(), &[0x00, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x01]);
        assert_eq!(
            _d_trade_add_request_clzo::decode(&f3.payload).unwrap().dwSerial,
            12
        );

        // 4. [18, 19] dtrade_bet_18_19: 00 88 13 00 00 (dalant = 5000)
        let f4 = _d_trade_bet_request_clzo {
            byMoneyUnit: 0,
            dwBetAmount: 5_000,
        }
        .encode();
        assert_eq!((f4.type0, f4.type1), (18, 19));
        assert_eq!(f4.payload.as_ref(), &[0x00, 0x88, 0x13, 0x00, 0x00]);
        assert_eq!(
            _d_trade_bet_request_clzo::decode(&f4.payload).unwrap().dwBetAmount,
            5_000
        );

        // 5. [30, 30] atrade_buy_30_30: 01 00 00 00 50 c3 00 00 (serial=1, price=50000)
        let f5 = _unmannedtrader_buy_item_request_clzo {
            dwRegistSerial: 1,
            dwExpectedPrice: 50_000,
        }
        .encode();
        assert_eq!((f5.type0, f5.type1), (30, 30));
        assert_eq!(
            f5.payload.as_ref(),
            &[0x01, 0x00, 0x00, 0x00, 0x50, 0xc3, 0x00, 0x00]
        );
        assert_eq!(
            _unmannedtrader_buy_item_request_clzo::decode(&f5.payload)
                .unwrap()
                .dwExpectedPrice,
            50_000
        );

        // 6. [58, 9] post_claim_58_9: 01 00 00 00 (post_serial=1)
        let f6 = _post_serial_request_clzo { dwPostSerial: 1 }.encode(9);
        assert_eq!((f6.type0, f6.type1), (58, 9));
        assert_eq!(f6.payload.as_ref(), &[0x01, 0x00, 0x00, 0x00]);
        assert_eq!(
            _post_serial_request_clzo::decode(&f6.payload)
                .unwrap()
                .dwPostSerial,
            1
        );
    }
}

#[cfg(test)]
mod s4_contract_tests {
    use crate::chat_wire::_chat_far_request_clzo;
    use crate::quest_wire::_npc_quest_request_clzo;
    use crate::social_wire::{
        _alter_party_loot_share_request_clzo, _buddy_add_answer_clzo,
        _guild_battle_suggest_request_clzo, _guild_establish_request_clzo,
    };

    #[test]
    fn s4_golden_hex_fixtures_match_contract() {
        // 1. [2, 3] chat_whisper_2_3 (21B): dst="Alice", text="Hi"
        let f1 = _chat_far_request_clzo {
            wszName: "Alice".to_string(),
            wszChatData: "Hi".to_string(),
        }
        .encode(3);
        assert_eq!((f1.type0, f1.type1), (2, 3));
        let mut expected_f1 = vec![0u8; 21];
        expected_f1[0..5].copy_from_slice(b"Alice");
        expected_f1[17] = 3;
        expected_f1[18..20].copy_from_slice(b"Hi");
        assert_eq!(f1.payload.as_ref(), expected_f1.as_slice());
        let d1 = _chat_far_request_clzo::decode(3, &f1.payload).unwrap();
        assert_eq!(d1.wszName, "Alice");
        assert_eq!(d1.wszChatData, "Hi");

        // 2. [16, 28] party_loot_share_16_28 (1B): mode=2
        let f2 = _alter_party_loot_share_request_clzo { byLootShareMode: 2 }.encode();
        assert_eq!((f2.type0, f2.type1), (16, 28));
        assert_eq!(f2.payload.as_ref(), &[0x02]);
        assert_eq!(
            _alter_party_loot_share_request_clzo::decode(&f2.payload)
                .unwrap()
                .byLootShareMode,
            2
        );

        // 3. [27, 1] guild_establish_27_1 (17B): "Vanguard"
        let f3 = _guild_establish_request_clzo {
            wszGuildName: "Vanguard".to_string(),
        }
        .encode();
        assert_eq!((f3.type0, f3.type1), (27, 1));
        let mut expected_f3 = vec![0u8; 17];
        expected_f3[0..8].copy_from_slice(b"Vanguard");
        assert_eq!(f3.payload.as_ref(), expected_f3.as_slice());
        assert_eq!(
            _guild_establish_request_clzo::decode(&f3.payload)
                .unwrap()
                .wszGuildName,
            "Vanguard"
        );

        // 4. [27, 56] guild_battle_suggest_27_56 (5B): dest=2, map=1
        let f4 = _guild_battle_suggest_request_clzo {
            dwDestGuildSerial: 2,
            byMapIdx: 1,
        }
        .encode();
        assert_eq!((f4.type0, f4.type1), (27, 56));
        assert_eq!(f4.payload.as_ref(), &[0x02, 0x00, 0x00, 0x00, 0x01]);
        let d4 = _guild_battle_suggest_request_clzo::decode(&f4.payload).unwrap();
        assert_eq!((d4.dwDestGuildSerial, d4.byMapIdx), (2, 1));

        // 5. [31, 12] buddy_add_answer_31_12 (7B): accept=true, asker_idx=0, asker_serial=1001
        let f5 = _buddy_add_answer_clzo {
            bAccept: true,
            wAskerIndex: 0,
            dwAskerSerial: 1001,
        }
        .encode();
        assert_eq!((f5.type0, f5.type1), (31, 12));
        assert_eq!(
            f5.payload.as_ref(),
            &[0x01, 0x00, 0x00, 0xE9, 0x03, 0x00, 0x00]
        );
        let d5 = _buddy_add_answer_clzo::decode(&f5.payload).unwrap();
        assert_eq!((d5.bAccept, d5.wAskerIndex, d5.dwAskerSerial), (true, 0, 1001));

        // 6. [24, 17] quest_npc_accept_24_17 (8B): store=1, quest=10
        let f6 = _npc_quest_request_clzo {
            dwStoreIndex: 1,
            dwNPCQuestIndex: 10,
        }
        .encode();
        assert_eq!((f6.type0, f6.type1), (24, 17));
        assert_eq!(
            f6.payload.as_ref(),
            &[0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00]
        );
        let d6 = _npc_quest_request_clzo::decode(&f6.payload).unwrap();
        assert_eq!((d6.dwStoreIndex, d6.dwNPCQuestIndex), (1, 10));
    }
}

#[cfg(test)]
mod s5_contract_tests {
    use crate::atmosphere_wire::{
        AtmosphereSyncRequest, WorldTimeSync, ATMOSPHERE_CONTRACT_VERSION,
    };
    use crate::world_special_wire::{
        _cast_vote_request_clzo, _darkhole_enter_request_clzo, _darkhole_open_request_clzo,
        _enter_return_gate_request_clzo, _storage_inven_change_request_clzo,
        _transform_siege_mode_request_clzo,
    };

    #[test]
    fn s5_golden_hex_fixtures_match_contract() {
        // 1. [35, 201] darkhole_open_35_201 (4B): dwItemSerial=100
        let f1 = _darkhole_open_request_clzo { dwItemSerial: 100 }.encode();
        assert_eq!((f1.type0, f1.type1), (35, 201));
        assert_eq!(f1.payload.as_ref(), &[0x64, 0x00, 0x00, 0x00]);
        assert_eq!(
            _darkhole_open_request_clzo::decode(&f1.payload)
                .unwrap()
                .dwItemSerial,
            100
        );

        // 2. [35, 203] darkhole_enter_35_203 (6B): wHoleIndex=1, dwHoleSerial=500
        let f2 = _darkhole_enter_request_clzo {
            wHoleIndex: 1,
            dwHoleSerial: 500,
        }
        .encode();
        assert_eq!((f2.type0, f2.type1), (35, 203));
        assert_eq!(f2.payload.as_ref(), &[0x01, 0x00, 0xF4, 0x01, 0x00, 0x00]);
        let d2 = _darkhole_enter_request_clzo::decode(&f2.payload).unwrap();
        assert_eq!((d2.wHoleIndex, d2.dwHoleSerial), (1, 500));

        // 3. [28, 1] siege_transform_28_1 (2B): wItemSerial=42
        let f3 = _transform_siege_mode_request_clzo { wItemSerial: 42 }.encode();
        assert_eq!((f3.type0, f3.type1), (28, 1));
        assert_eq!(f3.payload.as_ref(), &[0x2A, 0x00]);
        assert_eq!(
            _transform_siege_mode_request_clzo::decode(&f3.payload)
                .unwrap()
                .wItemSerial,
            42
        );

        // 4. [26, 5] cast_vote_26_5 (5B): nVoteSerial=7, byCode=1
        let f4 = _cast_vote_request_clzo {
            nVoteSerial: 7,
            byCode: 1,
        }
        .encode();
        assert_eq!((f4.type0, f4.type1), (26, 5));
        assert_eq!(f4.payload.as_ref(), &[0x07, 0x00, 0x00, 0x00, 0x01]);
        let d4 = _cast_vote_request_clzo::decode(&f4.payload).unwrap();
        assert_eq!((d4.nVoteSerial, d4.byCode), (7, 1));

        // 5. [8, 9] enter_return_gate_8_9 (2B): wGateInx=3
        let f5 = _enter_return_gate_request_clzo { wGateInx: 3 }.encode();
        assert_eq!((f5.type0, f5.type1), (8, 9));
        assert_eq!(f5.payload.as_ref(), &[0x03, 0x00]);
        assert_eq!(
            _enter_return_gate_request_clzo::decode(&f5.payload)
                .unwrap()
                .wGateInx,
            3
        );

        // 6. [13, 2] force_inven_change_13_2 (6B): storage=0, serial=10, num=1, replace=20
        let f6 = _storage_inven_change_request_clzo {
            byStorageCode: 0,
            wItemSerial: 10,
            byNum: 1,
            wReplaceSerial: 20,
        }
        .encode(2);
        assert_eq!((f6.type0, f6.type1), (13, 2));
        assert_eq!(f6.payload.as_ref(), &[0x00, 0x0A, 0x00, 0x01, 0x14, 0x00]);
        let d6 = _storage_inven_change_request_clzo::decode(2, &f6.payload).unwrap();
        assert_eq!(
            (d6.byStorageCode, d6.wItemSerial, d6.byNum, d6.wReplaceSerial),
            (0, 10, 1, 20)
        );

        // 7. [251, 10] & [251, 1] Atmosphere Sync gated wire parity
        let pull = AtmosphereSyncRequest {
            version: ATMOSPHERE_CONTRACT_VERSION,
            map_id: "resources".to_string(),
        }
        .encode();
        assert_eq!((pull.type0, pull.type1, pull.payload.len()), (251, 10, 11));
        let wt = WorldTimeSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            slew: true,
            day_fraction: 0.5,
            day_length_sec: 6000.0,
            server_unix_ms: Some(1_700_000_000_000),
        }
        .encode();
        assert_eq!((wt.type0, wt.type1, wt.payload.len()), (251, 1, 18));
    }
}
