//! Milestone 3 (`M3`) Movement (`[4, x]`), Portal Teleportation (`[8, 1..2]`),
//! and GM Vitals/Level/Money (`[11, 1..2]`, `[12, 13]`) wire structs & codecs.
//!
//! Every opcode, `DeCrypt_Move` / `EnCrypt_Move` key offset, and `#pragma pack(1)` layout
//! is verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`zoneserver_index.sqlite`)
//! and Track 7 `SynaptixClient` (`packets.rs`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};
use zs_crypto::{DeCrypt_Move, EnCrypt_Move};

use crate::frame::RfFrame;
use crate::{
    check_exact_len, check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError, WireMode,
};

/// Native: `struct _move_request_clzo` (`[4, 1]` C→S, `22B` stock 4.15 / `26B` `SynaptixClient`).
/// Handled by `CNetworkEX::NextPoint` @ `0x1401634E0` (RVA `0x1634E0`, `.c:195817-195887`),
/// which invokes `DeCrypt_Move((char*)pRecv, 22, pOne->m_byPlusKey + 1, pOne->m_wXorKey + 1)`.
#[derive(Debug, Clone, PartialEq)]
pub struct _move_request_clzo {
    pub byMoveType: u8,
    pub fCur: [f32; 3],
    pub dwSerial: u32,
    pub zTar: [i16; 2],
    pub byDirect: u8,
}

impl _move_request_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 1;
    pub const MIN_PAYLOAD_LEN: usize = 22;

    pub fn decode_encrypted(
        p: &[u8],
        by_plus_key: u8,
        w_xor_key: u16,
    ) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::MIN_PAYLOAD_LEN)?;
        let mut buf = [0u8; 22];
        buf.copy_from_slice(&p[..22]);
        DeCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        Ok(Self {
            byMoveType: buf[0],
            fCur: [
                f32::from_le_bytes([buf[1], buf[2], buf[3], buf[4]]),
                f32::from_le_bytes([buf[5], buf[6], buf[7], buf[8]]),
                f32::from_le_bytes([buf[9], buf[10], buf[11], buf[12]]),
            ],
            dwSerial: u32::from_le_bytes([buf[13], buf[14], buf[15], buf[16]]),
            zTar: [
                i16::from_le_bytes([buf[17], buf[18]]),
                i16::from_le_bytes([buf[19], buf[20]]),
            ],
            byDirect: buf[21],
        })
    }

    pub fn encode_encrypted(&self, by_plus_key: u8, w_xor_key: u16) -> RfFrame {
        let mut buf = [0u8; 22];
        buf[0] = self.byMoveType;
        buf[1..5].copy_from_slice(&self.fCur[0].to_le_bytes());
        buf[5..9].copy_from_slice(&self.fCur[1].to_le_bytes());
        buf[9..13].copy_from_slice(&self.fCur[2].to_le_bytes());
        buf[13..17].copy_from_slice(&self.dwSerial.to_le_bytes());
        buf[17..19].copy_from_slice(&self.zTar[0].to_le_bytes());
        buf[19..21].copy_from_slice(&self.zTar[1].to_le_bytes());
        buf[21] = self.byDirect;
        EnCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.to_vec())
    }
}

/// Native: `struct _real_movpos_request_clzo` (`[4, 2]` C→S, `16B`) @ `.h:104756-104762`.
/// Handled by `CNetworkEX::RealMovPosRequest` @ `0x1401637F0` (`DeCrypt_Move(..., +1, +2)`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _real_movpos_request_clzo {
    pub dwSerial: u32,
    pub fCur: [f32; 3],
}

impl _real_movpos_request_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn decode_encrypted(
        p: &[u8],
        by_plus_key: u8,
        w_xor_key: u16,
    ) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let mut buf = [0u8; 16];
        buf.copy_from_slice(&p[..16]);
        DeCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        Ok(Self {
            dwSerial: u32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]),
            fCur: [
                f32::from_le_bytes([buf[4], buf[5], buf[6], buf[7]]),
                f32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]),
                f32::from_le_bytes([buf[12], buf[13], buf[14], buf[15]]),
            ],
        })
    }

    pub fn encode_encrypted(&self, by_plus_key: u8, w_xor_key: u16) -> RfFrame {
        let mut buf = [0u8; 16];
        buf[0..4].copy_from_slice(&self.dwSerial.to_le_bytes());
        buf[4..8].copy_from_slice(&self.fCur[0].to_le_bytes());
        buf[8..12].copy_from_slice(&self.fCur[1].to_le_bytes());
        buf[12..16].copy_from_slice(&self.fCur[2].to_le_bytes());
        EnCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.to_vec())
    }
}

/// Native: `struct _player_stop_clzo` (`[4, 19]` C→S, `16B`) @ `.h:104763-104769`.
/// Handled by `CNetworkEX::Stop` @ `0x140163A20` (`DeCrypt_Move(..., +1, +19)`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _player_stop_clzo {
    pub dwSerial: u32,
    pub fCur: [f32; 3],
}

impl _player_stop_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 19;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn decode_encrypted(
        p: &[u8],
        by_plus_key: u8,
        w_xor_key: u16,
    ) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let mut buf = [0u8; 16];
        buf.copy_from_slice(&p[..16]);
        DeCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        Ok(Self {
            dwSerial: u32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]),
            fCur: [
                f32::from_le_bytes([buf[4], buf[5], buf[6], buf[7]]),
                f32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]),
                f32::from_le_bytes([buf[12], buf[13], buf[14], buf[15]]),
            ],
        })
    }

    pub fn encode_encrypted(&self, by_plus_key: u8, w_xor_key: u16) -> RfFrame {
        let mut buf = [0u8; 16];
        buf[0..4].copy_from_slice(&self.dwSerial.to_le_bytes());
        buf[4..8].copy_from_slice(&self.fCur[0].to_le_bytes());
        buf[8..12].copy_from_slice(&self.fCur[1].to_le_bytes());
        buf[12..16].copy_from_slice(&self.fCur[2].to_le_bytes());
        EnCrypt_Move(
            &mut buf,
            by_plus_key.wrapping_add(1),
            w_xor_key.wrapping_add(u16::from(Self::TYPE1)),
        );
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.to_vec())
    }
}

/// Native: `struct _move_error_result_zocl` (`[4, 3]` S→C, `13B` = `0xD`)
/// Sent by `CPlayer::SendMsg_MoveError` @ `0x140099B40` (`.c:102173-102194`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _move_error_result_zocl {
    pub byErrCode: u8,
    pub fCur: [f32; 3],
}

impl _move_error_result_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 3;
    pub const PAYLOAD_LEN: usize = 13;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byErrCode);
        for f in self.fCur {
            buf.put_f32_le(f);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byErrCode: p[0],
            fCur: [
                f32::from_le_bytes([p[1], p[2], p[3], p[4]]),
                f32::from_le_bytes([p[5], p[6], p[7], p[8]]),
                f32::from_le_bytes([p[9], p[10], p[11], p[12]]),
            ],
        })
    }
}

/// Native: `struct _player_move_zocl` (`[4, 4]` S→C, `17B` = `0x11`)
/// Broadcast by `CPlayer::SendMsg_MoveNext` @ `0x1400995C0` (`.c:102039-102072`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_move_zocl {
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub zTar: [i16; 2],
    pub nAddSpeed: i16,
    pub byDirect: u8,
}

impl _player_move_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 4;
    pub const PAYLOAD_LEN: usize = 17;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        for z in self.zCur {
            buf.put_i16_le(z);
        }
        for t in self.zTar {
            buf.put_i16_le(t);
        }
        buf.put_i16_le(self.nAddSpeed);
        buf.put_u8(self.byDirect);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            zCur: [
                i16::from_le_bytes([p[4], p[5]]),
                i16::from_le_bytes([p[6], p[7]]),
                i16::from_le_bytes([p[8], p[9]]),
            ],
            zTar: [
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
            ],
            nAddSpeed: i16::from_le_bytes([p[14], p[15]]),
            byDirect: p[16],
        })
    }
}

/// Native: `struct _player_stop_zocl` (`[4, 20]` S→C, `10B` = `0xA`)
/// Broadcast by `CPlayer::SendMsg_Stop` @ `0x140099A40` (`.c:102148-102172`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_stop_zocl {
    pub dwSerial: u32,
    pub zCur: [i16; 3],
}

impl _player_stop_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 20;
    pub const PAYLOAD_LEN: usize = 10;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        for z in self.zCur {
            buf.put_i16_le(z);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            zCur: [
                i16::from_le_bytes([p[4], p[5]]),
                i16::from_le_bytes([p[6], p[7]]),
                i16::from_le_bytes([p[8], p[9]]),
            ],
        })
    }
}

/// Native: `struct _player_real_move_zocl` (`[4, 21]` S→C, `41B` = `0x29`)
/// Sent by `CPlayer::SendMsg_RealMovePoint` @ `0x1400993D0` (`.c:102003-102038`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_real_move_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub dwEquipVer: u16,
    pub byRaceCode: u8,
    pub zCur: [i16; 3],
    pub zTar: [i16; 2],
    pub nAddSpeed: i16,
    pub wLastEffectCode: u16,
    pub dwStateFlag: u64,
    pub dwStateFlagEx: u64,
    pub byDirect: u8,
    pub byColor: u8,
}

impl _player_real_move_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 21;
    pub const PAYLOAD_LEN: usize = 41;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.dwEquipVer);
        buf.put_u8(self.byRaceCode);
        for z in self.zCur {
            buf.put_i16_le(z);
        }
        for t in self.zTar {
            buf.put_i16_le(t);
        }
        buf.put_i16_le(self.nAddSpeed);
        buf.put_u16_le(self.wLastEffectCode);
        buf.put_u64_le(self.dwStateFlag);
        buf.put_u64_le(self.dwStateFlagEx);
        buf.put_u8(self.byDirect);
        buf.put_u8(self.byColor);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native `CPlayer::SetStateFlag` (`0x14003CF10`, `.c:60496-60638`) bitmask constants for
/// `_state_inform_zocl.dwState` (`[4, 25]`) and `dwStateFlag` in movement/appear frames.
pub const STATE_FLAG_RUN: u64 = 1 << 0;
pub const STATE_FLAG_COMBAT_MODE: u64 = 1 << 1;
pub const STATE_FLAG_STEALTH: u64 = 1 << 2;
pub const STATE_FLAG_STUN: u64 = 1 << 3;
pub const STATE_FLAG_PARTY: u64 = 1 << 4;
pub const STATE_FLAG_CORPSE: u64 = 1 << 5;
pub const STATE_FLAG_PARTY_BOSS: u64 = 1 << 6;
pub const STATE_FLAG_DTRADE: u64 = 1 << 7;
pub const STATE_FLAG_MINE_MODE: u64 = 1 << 11;
pub const STATE_FLAG_SIT: u64 = 1 << 13;
/// Carries the stone of a guild battle (`.c:60546`).
pub const STATE_FLAG_GRAVITY_STONE: u64 = 1 << 23;
pub const STATE_FLAG_GUILD_BATTLE: u64 = 1 << 24;
pub const STATE_FLAG_FLY: u64 = 1 << 26;

/// Native: `struct _state_inform_zocl` (`[4, 25]` S→C, `12B` = `0xC`)
/// Broadcast by `CPlayer::SendMsg_StateInform` @ `0x14009A1F0` (`.c:102391-102412`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _state_inform_zocl {
    pub dwSerial: u32,
    pub dwState: u64,
}

impl _state_inform_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 25;
    pub const PAYLOAD_LEN: usize = 12;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        buf.put_u64_le(self.dwState);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            dwState: u64::from_le_bytes([p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11]]),
        })
    }
}

/// Native: `struct _goto_baseportal_request_clzo` (`[4, 26]` C→S, `2B`) @ `.h:104770-104775`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _goto_baseportal_request_clzo {
    pub wItemSerial: u16,
}

impl _goto_baseportal_request_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 26;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 2)?;
        Ok(Self {
            wItemSerial: u16::from_le_bytes([p[0], p[1]]),
        })
    }
}

/// Native: `struct _goto_avator_request_clzo` (`[4, 28]` C→S, `17B`) @ `.h:104776-104781`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _goto_avator_request_clzo {
    pub wszAvatorName: String,
}

impl _goto_avator_request_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 28;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 16)?;
        let take = p.len().min(17);
        Ok(Self {
            wszAvatorName: read_fixed_cstr(&p[..take]),
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(17);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszAvatorName));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _move_type_change_request_clzo` (`[4, 31]` C→S, `1B`) @ `.h:104782-104787`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _move_type_change_request_clzo {
    pub byMoveType: u8,
}

impl _move_type_change_request_clzo {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 31;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { byMoveType: p[0] })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byMoveType])
    }
}

/// Native: `struct _move_potal_request_clzo` (`[8, 1]` C→S, preserves CCR typo `potal`)
/// Handled by `CNetworkEX::MovePortalRequest` @ `0x140162730` (`.c:195282-195304`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _move_potal_request_clzo {
    pub byPotalIndex: u8,
    pub wConsumeItemSerial: [u16; 3],
}

impl _move_potal_request_clzo {
    pub const TYPE0: u8 = 8;
    pub const TYPE1: u8 = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let consume = if p.len() >= 7 {
            [
                u16::from_le_bytes([p[1], p[2]]),
                u16::from_le_bytes([p[3], p[4]]),
                u16::from_le_bytes([p[5], p[6]]),
            ]
        } else {
            [u16::MAX; 3]
        };
        Ok(Self {
            byPotalIndex: p[0],
            wConsumeItemSerial: consume,
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(7);
        buf.put_u8(self.byPotalIndex);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _move_potal_result_zocl` (`[8, 2]` S→C, `15B` = `0xF`, preserves CCR typo `potal`)
/// Sent by `CPlayer::SendMsg_MovePortal` @ `0x14009D890` (`.c:103850-103879`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _move_potal_result_zocl {
    pub byRet: u8,
    pub byMapIndex: u8,
    pub fStartPos: [f32; 3],
    pub byZoneCode: u8,
}

impl _move_potal_result_zocl {
    pub const TYPE0: u8 = 8;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 15;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRet);
        buf.put_u8(self.byMapIndex);
        for f in self.fStartPos {
            buf.put_f32_le(f);
        }
        buf.put_u8(self.byZoneCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byRet: p[0],
            byMapIndex: p[1],
            fStartPos: [
                f32::from_le_bytes([p[2], p[3], p[4], p[5]]),
                f32::from_le_bytes([p[6], p[7], p[8], p[9]]),
                f32::from_le_bytes([p[10], p[11], p[12], p[13]]),
            ],
            byZoneCode: p[14],
        })
    }
}

/// Native: `struct _level_up_zocl` (`[11, 1]` S→C, `5B`)
/// Broadcast by `CPlayer::SendMsg_Level` @ `0x140099BF0` (`.c:102195-102216`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _level_up_zocl {
    pub dwSerial: u32,
    pub byLevel: u8,
}

impl _level_up_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 1;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(5);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byLevel);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _recover_zocl` (`[11, 2]` S→C, `8B` `Vanilla415` / `16B` `StatUncap32`)
/// Sent by `CPlayer::SendMsg_Recover` @ `0x140099D40` (`.c:102240-102263`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _recover_zocl {
    pub dwHP: u32,
    pub dwFP: u32,
    pub dwST: u32,
    pub dwDP: u32,
}

impl _recover_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 2;

    pub fn encode(self, mode: WireMode) -> RfFrame {
        match mode {
            WireMode::Vanilla415 => {
                let mut buf = BytesMut::with_capacity(8);
                buf.put_u16_le(self.dwHP.min(u32::from(u16::MAX)) as u16);
                buf.put_u16_le(self.dwFP.min(u32::from(u16::MAX)) as u16);
                buf.put_u16_le(self.dwST.min(u32::from(u16::MAX)) as u16);
                buf.put_u16_le(self.dwDP.min(u32::from(u16::MAX)) as u16);
                RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
            }
            WireMode::StatUncap32 => {
                let mut buf = BytesMut::with_capacity(16);
                buf.put_u32_le(self.dwHP);
                buf.put_u32_le(self.dwFP);
                buf.put_u32_le(self.dwST);
                buf.put_u32_le(self.dwDP);
                RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
            }
        }
    }
}

/// Native: `struct _exchange_money_result_zocl` (`[12, 13]` S→C, `9B`)
/// Sent by `CPlayer::SendMsg_ExchangeMoneyResult` @ `0x14009AFA0` (`.c:102777-102799`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _exchange_money_result_zocl {
    pub byErrCode: u8,
    pub dwLeftDalant: u32,
    pub dwLeftGold: u32,
}

impl _exchange_money_result_zocl {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 13;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(9);
        buf.put_u8(self.byErrCode);
        buf.put_u32_le(self.dwLeftDalant);
        buf.put_u32_le(self.dwLeftGold);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _mode_change_request_clzo` (`[13, 21]` C→S, `2B`) @ `.h:104236-104240`
/// Dispatched in `CNetworkEX::ClientLineAnalysis` (`switch (--v39)` `case 12` => `type0 = 13`,
/// `v48 -= 2; switch (v48)` `case 19` => `type1 = 21`) to `CNetworkEX::ModeChangeRequest` @
/// `0x14016B8A0` (`.c:200507-200555`); sent by `RF_Online_415.bin` `sub_56B880` -> `sub_569CB0(21, Src, 2)`.
/// - `byModeCode`: `0` = Peace Mode, `1` = Combat Mode
/// - `byStandCode`: `0` = Stand, `1` = Sit
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _mode_change_request_clzo {
    pub byModeCode: u8,
    pub byStandCode: u8,
}

impl _mode_change_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 21;
    pub const PAYLOAD_LEN: usize = 2;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byModeCode: p[0],
            byStandCode: p[1],
        })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byModeCode, self.byStandCode])
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mode_change_request_and_state_inform_roundtrip() {
        let req = _mode_change_request_clzo {
            byModeCode: 1,
            byStandCode: 0,
        };
        let frame = req.encode();
        assert_eq!((frame.type0, frame.type1), (13, 21));
        assert_eq!(frame.payload.len(), 2);
        assert_eq!(_mode_change_request_clzo::decode(&frame.payload).unwrap(), req);

        let st = _state_inform_zocl {
            dwSerial: 42,
            dwState: STATE_FLAG_RUN | STATE_FLAG_COMBAT_MODE,
        };
        let st_frame = st.encode();
        assert_eq!((st_frame.type0, st_frame.type1), (4, 25));
        assert_eq!(_state_inform_zocl::decode(&st_frame.payload).unwrap(), st);
    }

    #[test]
    fn move_realmove_and_stop_encrypt_decrypt_roundtrip_both_22b_and_26b() {
        let req = _move_request_clzo {
            byMoveType: 1,
            fCur: [-3800.5, 762.0, -2850.25],
            dwSerial: 7,
            zTar: [-3750, -2800],
            byDirect: 3,
        };
        let f22 = req.encode_encrypted(0x2A, 0x1357);
        assert_eq!(f22.payload.len(), 22);
        assert_eq!(
            _move_request_clzo::decode_encrypted(&f22.payload, 0x2A, 0x1357).unwrap(),
            req
        );

        // Also verify 26B SynaptixClient extended payload decodes identically!
        let mut p26 = f22.payload.to_vec();
        p26.extend_from_slice(&[0xAA, 0xBB, 0xCC, 0xDD]);
        assert_eq!(
            _move_request_clzo::decode_encrypted(&p26, 0x2A, 0x1357).unwrap(),
            req
        );

        let real = _real_movpos_request_clzo {
            dwSerial: 8,
            fCur: [-3780.0, 762.0, -2830.0],
        };
        let f_real = real.encode_encrypted(0x2A, 0x1357);
        assert_eq!(
            _real_movpos_request_clzo::decode_encrypted(&f_real.payload, 0x2A, 0x1357).unwrap(),
            real
        );

        let stop = _player_stop_clzo {
            dwSerial: 9,
            fCur: [-3750.0, 762.0, -2800.0],
        };
        let f_stop = stop.encode_encrypted(0x2A, 0x1357);
        assert_eq!(
            _player_stop_clzo::decode_encrypted(&f_stop.payload, 0x2A, 0x1357).unwrap(),
            stop
        );
    }

    #[test]
    fn s2c_move_stop_realmove_error_and_portal_sizes_match_native_415() {
        let mv = _player_move_zocl {
            dwSerial: 101,
            zCur: [-3800, 762, -2850],
            zTar: [-3750, -2800],
            nAddSpeed: 0,
            byDirect: 2,
        };
        let f_mv = mv.encode();
        assert_eq!((f_mv.type0, f_mv.type1, f_mv.payload.len()), (4, 4, 17));
        assert_eq!(_player_move_zocl::decode(&f_mv.payload).unwrap(), mv);

        let st = _player_stop_zocl {
            dwSerial: 101,
            zCur: [-3750, 762, -2800],
        };
        let f_st = st.encode();
        assert_eq!((f_st.type0, f_st.type1, f_st.payload.len()), (4, 20, 10));
        assert_eq!(_player_stop_zocl::decode(&f_st.payload).unwrap(), st);

        let rm = _player_real_move_zocl {
            wIndex: 0,
            dwSerial: 101,
            dwEquipVer: 1,
            byRaceCode: 0,
            zCur: [-3780, 762, -2830],
            zTar: [-3750, -2800],
            nAddSpeed: 0,
            wLastEffectCode: 0xFFFF,
            dwStateFlag: 0,
            dwStateFlagEx: 0,
            byDirect: 1,
            byColor: 0xFF,
        };
        assert_eq!(rm.encode().payload.len(), 41);

        let err = _move_error_result_zocl {
            byErrCode: 4,
            fCur: [-3800.0, 762.0, -2850.0],
        };
        let f_err = err.encode();
        assert_eq!((f_err.type0, f_err.type1, f_err.payload.len()), (4, 3, 13));
        assert_eq!(_move_error_result_zocl::decode(&f_err.payload).unwrap(), err);

        let pot = _move_potal_result_zocl {
            byRet: 0,
            byMapIndex: 2,
            fStartPos: [100.0, 20.0, -50.0],
            byZoneCode: 0,
        };
        let f_pot = pot.encode();
        assert_eq!((f_pot.type0, f_pot.type1, f_pot.payload.len()), (8, 2, 15));
        assert_eq!(_move_potal_result_zocl::decode(&f_pot.payload).unwrap(), pot);
    }
}
