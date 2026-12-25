//! Milestone 7 (`M7`) Cora Animus, Bellato MAU (`CUnitFrame` / `CParkingUnit`),
//! Guard Tower (`CGuardTower`), and Trap (`CTrap`) wire codecs.
//!
//! Every `#pragma pack(1)` layout and `[major, minor]` opcode is verified 1:1 against
//! `ZoneServer_Regular_1_0_x64 (Default).exe.h` / `.c` (`ImageBase = 0x140000000`).
//! Supports both stock 16-bit `WireMode::Vanilla415` and 32-bit `WireMode::StatUncap32`
//! where HP/FP/damage fields widen.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::combat_wire::MAX_ATTACK_TARGETS;
use crate::frame::RfFrame;
use crate::stat_uncap::_attack_dam_list_t_32;
use crate::{check_exact_len, check_min_len, ProtocolError, WireMode};

/// Native `CGameObject::m_ObjID.m_byID` object kind constants.
pub const OBJ_ID_ANIMUS: u8 = 3;
pub const OBJ_ID_TOWER: u8 = 4;
pub const OBJ_ID_TRAP: u8 = 7;
pub const OBJ_ID_PARKING_UNIT: u8 = 8;

/// Maximum Bellato MAU slots per character (`_UNIT_DB_BASE::m_List[4]`).
pub const MAX_UNIT_SLOTS: usize = 4;
/// Maximum Bellato MAU equipment parts (`byPart[6]`: Head, Upper, Lower, Arms, Shoulder, Back).
pub const MAX_UNIT_PARTS: usize = 6;
/// Maximum Bellato MAU spare ammo pack slots (`dwSpare[8]`).
pub const MAX_UNIT_SPARE_PACKS: usize = 8;

/// Animus AI command modes (`_animus_command_request_clzo::byCommandCode`).
pub const ANIMUS_CMD_FOLLOW: u8 = 0;
pub const ANIMUS_CMD_ATTACK: u8 = 1;
pub const ANIMUS_CMD_GUARD: u8 = 2;

/// Animus destroy reason codes (`_animus_destroy_zocl::byDestroyCode`).
pub const ANIMUS_DESTROY_RETURN: u8 = 0;
pub const ANIMUS_DESTROY_DIE: u8 = 1;

/// Tower/Trap destroy reason codes.
pub const TOWER_DESTROY_DIE: u8 = 0;
pub const TOWER_DESTROY_BACK: u8 = 1;
pub const TOWER_DESTROY_EXPIRE: u8 = 2;

pub const TRAP_DESTROY_TRIGGER: u8 = 0;
pub const TRAP_DESTROY_BACK: u8 = 1;
pub const TRAP_DESTROY_EXPIRE: u8 = 2;

#[inline]
fn read_i16_3(p: &[u8]) -> [i16; 3] {
    [
        i16::from_le_bytes([p[0], p[1]]),
        i16::from_le_bytes([p[2], p[3]]),
        i16::from_le_bytes([p[4], p[5]]),
    ]
}

#[inline]
fn write_i16_3(buf: &mut BytesMut, v: [i16; 3]) {
    for c in v {
        buf.put_i16_le(c);
    }
}

// ============================================================================
// 1. CORA ANIMUS WIRE CODECS ([22, *], [3, 18/26], [4, 7/13])
// ============================================================================

/// Native: `struct _animus_recall_request_clzo` (`[22, 1]` C→S, `8B`, `.h:104605-104612`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_recall_request_clzo {
    pub dwAnimusItemSerial: u32,
    pub wAnimusClientHP: u16,
    pub wAnimusClientFP: u16,
}

impl _animus_recall_request_clzo {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 8;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwAnimusItemSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            wAnimusClientHP: u16::from_le_bytes([p[4], p[5]]),
            wAnimusClientFP: u16::from_le_bytes([p[6], p[7]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwAnimusItemSerial);
        buf.put_u16_le(self.wAnimusClientHP);
        buf.put_u16_le(self.wAnimusClientFP);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_recall_result_zocl` (`[22, 2]` S→C, `19B` Vanilla / `25B` StatUncap32,
/// `.h:106890-106898`, `CPlayer::SendMsg_AnimusRecallResult` @ `0x14009F1D0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_recall_result_zocl {
    pub byResultCode: u8,
    pub dwAnimusSerial: u32,
    pub dwAnimusHP: u32,
    pub dwAnimusFP: u32,
    pub dwAnimusExp: u64,
    pub dwLeftFP: u32,
}

impl _animus_recall_result_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN_VANILLA: usize = 19;
    pub const PAYLOAD_LEN_UNCAP32: usize = 25;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        match mode {
            WireMode::Vanilla415 => {
                let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN_VANILLA);
                buf.put_u8(self.byResultCode);
                buf.put_u32_le(self.dwAnimusSerial);
                buf.put_u16_le(self.dwAnimusHP.min(u32::from(u16::MAX)) as u16);
                buf.put_u16_le(self.dwAnimusFP.min(u32::from(u16::MAX)) as u16);
                buf.put_u64_le(self.dwAnimusExp);
                buf.put_u16_le(self.dwLeftFP.min(u32::from(u16::MAX)) as u16);
                RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
            }
            WireMode::StatUncap32 => {
                let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN_UNCAP32);
                buf.put_u8(self.byResultCode);
                buf.put_u32_le(self.dwAnimusSerial);
                buf.put_u32_le(self.dwAnimusHP);
                buf.put_u32_le(self.dwAnimusFP);
                buf.put_u64_le(self.dwAnimusExp);
                buf.put_u32_le(self.dwLeftFP);
                RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
            }
        }
    }
}

/// Native: `struct _animus_return_request_clzo` (`[22, 3]` C→S, `0B`, `.h:104613-104617`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_return_request_clzo;

impl _animus_return_request_clzo {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 3;

    pub fn decode(_p: &[u8]) -> Result<Self, ProtocolError> {
        Ok(Self)
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, bytes::Bytes::new())
    }
}

/// Native: `struct _animus_return_result_zocl` (`[22, 4]` S→C, `4B`, `.h:106900-106907`,
/// `CPlayer::SendMsg_AnimusReturnResult` @ `0x14009F2E0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_return_result_zocl {
    pub byResultCode: u8,
    pub wAnimusItemSerial: u16,
    pub byReturnType: u8,
}

impl _animus_return_result_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 4;
    pub const PAYLOAD_LEN: usize = 4;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byResultCode);
        buf.put_u16_le(self.wAnimusItemSerial);
        buf.put_u8(self.byReturnType);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_command_request_clzo` (`[22, 5]` C→S, `1B`, `.h:104618-104623`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_command_request_clzo {
    pub byCommandCode: u8,
}

impl _animus_command_request_clzo {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 5;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byCommandCode: p[0],
        })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byCommandCode]),
        )
    }
}

/// Native: `struct _animus_command_inform_zocl` (`[22, 6]` S→C, `1B`, `.h:106935-106940`,
/// `CPlayer::SendMsg_AnimusModeInform` @ `0x14009F6A0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_command_inform_zocl {
    pub byStateCode: u8,
}

impl _animus_command_inform_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 6;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byStateCode]),
        )
    }
}

/// Native: `struct _animus_target_request_clzo` (`[22, 7]` C→S, `7B`, `.h:104625-104630`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_target_request_clzo {
    pub byObjectID: u8,
    pub wObjectIndex: u16,
    pub dwObjectSerial: u32,
}

impl _animus_target_request_clzo {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 7;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byObjectID: p[0],
            wObjectIndex: u16::from_le_bytes([p[1], p[2]]),
            dwObjectSerial: u32::from_le_bytes([p[3], p[4], p[5], p[6]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byObjectID);
        buf.put_u16_le(self.wObjectIndex);
        buf.put_u32_le(self.dwObjectSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_target_result_zocl` (`[22, 8]` S→C, `1B`, `.h:106908-106913`,
/// `CPlayer::SendMsg_AnimusTargetResult` @ `0x14009F390`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_target_result_zocl {
    pub byResultCode: u8,
}

impl _animus_target_result_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 8;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byResultCode]),
        )
    }
}

/// Native: `struct _animus_hp_inform_zocl` (`[22, 9]` S→C, `4B` Vanilla / `6B` StatUncap32,
/// `.h:106914-106920`, `CPlayer::SendMsg_AnimusHPInform` @ `0x14009F420`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_hp_inform_zocl {
    pub wAnimusItemSerial: u16,
    pub dwLeftHP: u32,
}

impl _animus_hp_inform_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 9;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        let mut buf = BytesMut::with_capacity(6);
        buf.put_u16_le(self.wAnimusItemSerial);
        match mode {
            WireMode::Vanilla415 => buf.put_u16_le(self.dwLeftHP.min(u32::from(u16::MAX)) as u16),
            WireMode::StatUncap32 => buf.put_u32_le(self.dwLeftHP),
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_fp_inform_zocl` (`[22, 10]` S→C, `4B` Vanilla / `6B` StatUncap32,
/// `.h:106921-106927`, `CPlayer::SendMsg_AnimusFPInform` @ `0x14009F4F0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_fp_inform_zocl {
    pub wAnimusItemSerial: u16,
    pub dwLeftFP: u32,
}

impl _animus_fp_inform_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 10;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        let mut buf = BytesMut::with_capacity(6);
        buf.put_u16_le(self.wAnimusItemSerial);
        match mode {
            WireMode::Vanilla415 => buf.put_u16_le(self.dwLeftFP.min(u32::from(u16::MAX)) as u16),
            WireMode::StatUncap32 => buf.put_u32_le(self.dwLeftFP),
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_exp_inform_zocl` (`[22, 11]` S→C, `10B`, `.h:106929-106933`,
/// `CPlayer::SendMsg_AnimusExpInform` @ `0x14009F5C0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_exp_inform_zocl {
    pub wAnimusItemSerial: u16,
    pub dwExp: u64,
}

impl _animus_exp_inform_zocl {
    pub const TYPE0: u8 = 22;
    pub const TYPE1: u8 = 11;
    pub const PAYLOAD_LEN: usize = 10;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wAnimusItemSerial);
        buf.put_u64_le(self.dwExp);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_create_zocl` (`[3, 18]` S→C, `19B`, `.h:106237-106245`,
/// `CAnimus::SendMsg_Create` @ `0x1400DEC70`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_create_zocl {
    pub wIndex: u16,
    pub wRecIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub byLv: u8,
    pub dwMasterSerial: u32,
}

impl _animus_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 18;
    pub const PAYLOAD_LEN: usize = 19;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u8(self.byLv);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_destroy_zocl` (`[3, 26]` S→C, `7B`, `.h:106248-106253`,
/// `CAnimus::SendMsg_Destroy` @ `0x1400DEDA0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub byDestroyCode: u8,
}

impl _animus_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 26;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_move_zocl` (`[4, 7]` S→C, `18B`, `.h:106256-106262`,
/// `CAnimus::SendMsg_Move` @ `0x1400DEE50`).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _animus_move_zocl {
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub zTar: [i16; 2],
    pub fSpeed: f32,
}

impl _animus_move_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 7;
    pub const PAYLOAD_LEN: usize = 18;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zCur);
        buf.put_i16_le(self.zTar[0]);
        buf.put_i16_le(self.zTar[1]);
        buf.put_f32_le(self.fSpeed);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_fixpositon_zocl` (`[4, 13]` S→C, `21B`, `.h:106265-106274`,
/// `CAnimus::SendMsg_FixPosition` @ `0x1400DEF60`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub byLv: u8,
    pub wLastEffectCode: u16,
    pub dwMasterSerial: u32,
}

impl _animus_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 13;
    pub const PAYLOAD_LEN: usize = 21;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zCur);
        buf.put_u8(self.byLv);
        buf.put_u16_le(self.wLastEffectCode);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

// ============================================================================
// 2. BELLATO MAU / UNIT WIRE CODECS ([23, *], [5, 4/10], [3, 21/29/35], [4, 16])
// ============================================================================

/// Native: `struct _UNIT_DB_BASE::_LIST` (`62B` packed wire payload inside `[3, 14]`, `.h:18032-18043`).
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_UNIT_DB_BASE_LIST`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _UNIT_DB_BASE_LIST {
    pub bySlotIndex: u8,
    pub byFrame: u8,
    pub dwGauge: u32,
    pub byPart: [u8; MAX_UNIT_PARTS],
    pub dwBullet: [u32; 2],
    pub dwSpare: [u32; MAX_UNIT_SPARE_PACKS],
    pub nPullingFee: i32,
    pub dwCutTime: u32,
    pub wBooster: u16,
}

impl Default for _UNIT_DB_BASE_LIST {
    fn default() -> Self {
        Self {
            bySlotIndex: 0,
            byFrame: 0xFF,
            dwGauge: 0,
            byPart: [0xFF; MAX_UNIT_PARTS],
            dwBullet: [0; 2],
            dwSpare: [0; MAX_UNIT_SPARE_PACKS],
            nPullingFee: 0,
            dwCutTime: 0,
            wBooster: 0,
        }
    }
}

impl _UNIT_DB_BASE_LIST {
    pub const SIZE: usize = 62;

    pub fn to_bytes(&self) -> [u8; Self::SIZE] {
        let mut out = [0u8; Self::SIZE];
        out[0] = self.bySlotIndex;
        out[1] = self.byFrame;
        out[2..6].copy_from_slice(&self.dwGauge.to_le_bytes());
        out[6..12].copy_from_slice(&self.byPart);
        out[12..16].copy_from_slice(&self.dwBullet[0].to_le_bytes());
        out[16..20].copy_from_slice(&self.dwBullet[1].to_le_bytes());
        for i in 0..MAX_UNIT_SPARE_PACKS {
            let off = 20 + i * 4;
            out[off..off + 4].copy_from_slice(&self.dwSpare[i].to_le_bytes());
        }
        out[52..56].copy_from_slice(&self.nPullingFee.to_le_bytes());
        out[56..60].copy_from_slice(&self.dwCutTime.to_le_bytes());
        out[60..62].copy_from_slice(&self.wBooster.to_le_bytes());
        out
    }

    pub fn from_bytes(b: &[u8; Self::SIZE]) -> Self {
        let mut byPart = [0u8; MAX_UNIT_PARTS];
        byPart.copy_from_slice(&b[6..12]);
        let mut dwSpare = [0u32; MAX_UNIT_SPARE_PACKS];
        for (i, slot) in dwSpare.iter_mut().enumerate() {
            let off = 20 + i * 4;
            *slot = u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]]);
        }
        Self {
            bySlotIndex: b[0],
            byFrame: b[1],
            dwGauge: u32::from_le_bytes([b[2], b[3], b[4], b[5]]),
            byPart,
            dwBullet: [
                u32::from_le_bytes([b[12], b[13], b[14], b[15]]),
                u32::from_le_bytes([b[16], b[17], b[18], b[19]]),
            ],
            dwSpare,
            nPullingFee: i32::from_le_bytes([b[52], b[53], b[54], b[55]]),
            dwCutTime: u32::from_le_bytes([b[56], b[57], b[58], b[59]]),
            wBooster: u16::from_le_bytes([b[60], b[61]]),
        }
    }
}

/// Native: `struct _unit_frame_buy_request_clzo` (`[23, 1]` C→S, `5B`, `.h:104121-104125`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_frame_buy_request_clzo {
    pub byFrameCode: u8,
    pub bUseNPCLinkIntem: i32,
}

impl _unit_frame_buy_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 5;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byFrameCode: p[0],
            bUseNPCLinkIntem: i32::from_le_bytes([p[1], p[2], p[3], p[4]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byFrameCode);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_frame_buy_result_zocl` (`[23, 2]` S→C, `62B`, `.h:106772-106781`,
/// `CPlayer::SendMsg_UnitFrameBuyResult` @ `0x14009E510`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_frame_buy_result_zocl {
    pub byRetCode: u8,
    pub byFrameCode: u8,
    pub byAddUnitSlot: u8,
    pub byKeyIndex: u8,
    pub wKeySerial: u16,
    pub dwLeftMoney: [u32; 7],
    pub dwConsumMoney: [u32; 7],
}

impl _unit_frame_buy_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 62;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.byFrameCode);
        buf.put_u8(self.byAddUnitSlot);
        buf.put_u8(self.byKeyIndex);
        buf.put_u16_le(self.wKeySerial);
        for m in self.dwLeftMoney {
            buf.put_u32_le(m);
        }
        for c in self.dwConsumMoney {
            buf.put_u32_le(c);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_sell_request_clzo` (`[23, 3]` C→S, `5B`, `.h:104128-104132`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_sell_request_clzo {
    pub bySlotIndex: u8,
    pub bUseNPCLinkIntem: i32,
}

impl _unit_sell_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 3;
    pub const PAYLOAD_LEN: usize = 5;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            bUseNPCLinkIntem: i32::from_le_bytes([p[1], p[2], p[3], p[4]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.bySlotIndex);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_sell_result_zocl` (`[23, 4]` S→C, `64B`, `.h:106783-106793`,
/// `CPlayer::SendMsg_UnitSellResult` @ `0x14009E640`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_sell_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub wKeySerial: u16,
    pub dwNonPayDalant: u32,
    pub nAddMoney: [i32; 7],
    pub dwLeftMoney: [u32; 7],
}

impl _unit_sell_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 4;
    pub const PAYLOAD_LEN: usize = 64;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_u16_le(self.wKeySerial);
        buf.put_u32_le(self.dwNonPayDalant);
        for m in self.nAddMoney {
            buf.put_i32_le(m);
        }
        for m in self.dwLeftMoney {
            buf.put_u32_le(m);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _tuning_data` (`2B`, `.h:40337-40341`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _tuning_data {
    pub byPartCode: u8,
    pub byPartIndex: u8,
}

/// Native: `struct _unit_part_tuning_request_clzo` (`[23, 5]` C→S, `6 + 2*N` B, `.h:41077-41083`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unit_part_tuning_request_clzo {
    pub bySlotIndex: u8,
    pub bUseNPCLinkIntem: i32,
    pub TuningList: Vec<_tuning_data>,
}

impl _unit_part_tuning_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 5;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 6)?;
        let bySlotIndex = p[0];
        let count = usize::from(p[1]).min(MAX_UNIT_PARTS);
        let bUseNPCLinkIntem = i32::from_le_bytes([p[2], p[3], p[4], p[5]]);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 6 + count * 2)?;
        let mut TuningList = Vec::with_capacity(count);
        for i in 0..count {
            let off = 6 + i * 2;
            TuningList.push(_tuning_data {
                byPartCode: p[off],
                byPartIndex: p[off + 1],
            });
        }
        Ok(Self {
            bySlotIndex,
            bUseNPCLinkIntem,
            TuningList,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let count = self.TuningList.len().min(MAX_UNIT_PARTS);
        let mut buf = BytesMut::with_capacity(6 + count * 2);
        buf.put_u8(self.bySlotIndex);
        buf.put_u8(count as u8);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        for t in self.TuningList.iter().take(count) {
            buf.put_u8(t.byPartCode);
            buf.put_u8(t.byPartIndex);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_part_tuning_result_zocl` (`[23, 6]` S→C, `72B`, `.h:106794-106804`,
/// `CPlayer::SendMsg_UnitPartTuningResult` @ `0x14009E730`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_part_tuning_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub byPart: [u8; MAX_UNIT_PARTS],
    pub dwBullet: [u32; 2],
    pub nCost: [i32; 7],
    pub dwLeftMoney: [u32; 7],
}

impl _unit_part_tuning_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 6;
    pub const PAYLOAD_LEN: usize = 72;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_slice(&self.byPart);
        buf.put_u32_le(self.dwBullet[0]);
        buf.put_u32_le(self.dwBullet[1]);
        for c in self.nCost {
            buf.put_i32_le(c);
        }
        for m in self.dwLeftMoney {
            buf.put_u32_le(m);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_frame_repair_request_clzo` (`[23, 7]` C→S, `9B`, `.h:104135-104140`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_frame_repair_request_clzo {
    pub bySlotIndex: u8,
    pub bUseNPCLinkIntem: i32,
    pub bUnitRepairOut: i32,
}

impl _unit_frame_repair_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 7;
    pub const PAYLOAD_LEN: usize = 9;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            bUseNPCLinkIntem: i32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            bUnitRepairOut: i32::from_le_bytes([p[5], p[6], p[7], p[8]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.bySlotIndex);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        buf.put_i32_le(self.bUnitRepairOut);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_frame_repair_result_zocl` (`[23, 8]` S→C, `14B`, `.h:106806-106813`,
/// `CPlayer::SendMsg_UnitFrameRepairResult` @ `0x14009E8B0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_frame_repair_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub dwNewGauge: u32,
    pub dwConsumDalant: u32,
    pub dwLeftDalant: u32,
}

impl _unit_frame_repair_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 8;
    pub const PAYLOAD_LEN: usize = 14;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_u32_le(self.dwNewGauge);
        buf.put_u32_le(self.dwConsumDalant);
        buf.put_u32_le(self.dwLeftDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_bullet_fill_request_clzo` (`[23, 9]` C→S, `9B`, `.h:104143-104148`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_bullet_fill_request_clzo {
    pub bySlotIndex: u8,
    pub bUseNPCLinkIntem: i32,
    pub wBulletIndex: [u16; 2],
}

impl _unit_bullet_fill_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 9;
    pub const PAYLOAD_LEN: usize = 9;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            bUseNPCLinkIntem: i32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            wBulletIndex: [
                u16::from_le_bytes([p[5], p[6]]),
                u16::from_le_bytes([p[7], p[8]]),
            ],
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.bySlotIndex);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        buf.put_u16_le(self.wBulletIndex[0]);
        buf.put_u16_le(self.wBulletIndex[1]);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_bullet_fill_result_zocl` (`[23, 10]` S→C, `62B`, `.h:106816-106823`,
/// `CPlayer::SendMsg_UnitBulletFillResult` @ `0x14009E990`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_bullet_fill_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub wBulletIndex: [u16; 2],
    pub dwComsumMoney: [u32; 7],
    pub dwLeftMoney: [u32; 7],
}

impl _unit_bullet_fill_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 10;
    pub const PAYLOAD_LEN: usize = 62;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_u16_le(self.wBulletIndex[0]);
        buf.put_u16_le(self.wBulletIndex[1]);
        for c in self.dwComsumMoney {
            buf.put_u32_le(c);
        }
        for m in self.dwLeftMoney {
            buf.put_u32_le(m);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_pack_fill_request_clzo::__list` (`3B`, `.h:36861-36865`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_pack_fill_list {
    pub bySpareIndex: u8,
    pub wBulletIndex: u16,
}

/// Native: `struct _unit_pack_fill_request_clzo` (`[23, 11]` C→S, `6 + 3*N` B, `.h:42136-42142`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unit_pack_fill_request_clzo {
    pub bySlotIndex: u8,
    pub bUseNPCLinkIntem: i32,
    pub List: Vec<_unit_pack_fill_list>,
}

impl _unit_pack_fill_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 11;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 6)?;
        let bySlotIndex = p[0];
        let count = usize::from(p[1]).min(MAX_UNIT_SPARE_PACKS);
        let bUseNPCLinkIntem = i32::from_le_bytes([p[2], p[3], p[4], p[5]]);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 6 + count * 3)?;
        let mut List = Vec::with_capacity(count);
        for i in 0..count {
            let off = 6 + i * 3;
            List.push(_unit_pack_fill_list {
                bySpareIndex: p[off],
                wBulletIndex: u16::from_le_bytes([p[off + 1], p[off + 2]]),
            });
        }
        Ok(Self {
            bySlotIndex,
            bUseNPCLinkIntem,
            List,
        })
    }
}

/// Native: `struct _unit_pack_fill_result_zocl` (`[23, 12]` S→C, `59 + 3*N` B, `.h:36868-36876`,
/// `CPlayer::SendMsg_UnitPackFillResult` @ `0x14009EAD0`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unit_pack_fill_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub dwComsumMoney: [u32; 7],
    pub dwLeftMoney: [u32; 7],
    pub List: Vec<_unit_pack_fill_list>,
}

impl _unit_pack_fill_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 12;

    pub fn encode(&self) -> RfFrame {
        let count = self.List.len().min(MAX_UNIT_SPARE_PACKS);
        let mut buf = BytesMut::with_capacity(59 + count * 3);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        for c in self.dwComsumMoney {
            buf.put_u32_le(c);
        }
        for m in self.dwLeftMoney {
            buf.put_u32_le(m);
        }
        buf.put_u8(count as u8);
        for item in self.List.iter().take(count) {
            buf.put_u8(item.bySpareIndex);
            buf.put_u16_le(item.wBulletIndex);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_delivery_request_clzo` (`[23, 13]` C→S, `15B`, `.h:104151-104157`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_delivery_request_clzo {
    pub bySlotIndex: u8,
    pub dwStoreIndex: u32,
    pub zUnitNewPos: [i16; 3],
    pub bUseNPCLinkIntem: i32,
}

impl _unit_delivery_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 13;
    pub const PAYLOAD_LEN: usize = 15;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            dwStoreIndex: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            zUnitNewPos: read_i16_3(&p[5..11]),
            bUseNPCLinkIntem: i32::from_le_bytes([p[11], p[12], p[13], p[14]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.bySlotIndex);
        buf.put_u32_le(self.dwStoreIndex);
        write_i16_3(&mut buf, self.zUnitNewPos);
        buf.put_i32_le(self.bUseNPCLinkIntem);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_delivery_result_zocl` (`[23, 14]` S→C, `15B`, `.h:106826-106834`,
/// `CPlayer::SendMsg_UnitDeliveryResult` @ `0x14009EC10`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_delivery_result_zocl {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub byTransDistCode: u8,
    pub dwParkingUnitSerial: u32,
    pub dwPayDalant: u32,
    pub dwLeftDalant: u32,
}

impl _unit_delivery_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 14;
    pub const PAYLOAD_LEN: usize = 15;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_u8(self.byTransDistCode);
        buf.put_u32_le(self.dwParkingUnitSerial);
        buf.put_u32_le(self.dwPayDalant);
        buf.put_u32_le(self.dwLeftDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_return_result_zocl` (`[23, 16]` S→C, `9B`, `.h:106837-106842`,
/// `CPlayer::SendMsg_UnitReturnResult` @ `0x14009ECF0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_return_result_zocl {
    pub byRetCode: u8,
    pub dwPayDalant: u32,
    pub dwNewDalant: u32,
}

impl _unit_return_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 16;
    pub const PAYLOAD_LEN: usize = 9;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u32_le(self.dwPayDalant);
        buf.put_u32_le(self.dwNewDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_take_result_zocl` (`[23, 18]` S→C, `1B`, `.h:106844-106849`,
/// `CPlayer::SendMsg_UnitTakeResult` @ `0x14009EDB0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_take_result_zocl {
    pub byRetCode: u8,
}

impl _unit_take_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 18;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byRetCode]),
        )
    }
}

/// Native: `struct _unit_leave_request_clzo` (`[23, 19]` C→S, `6B`, `.h:104169-104174`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_leave_request_clzo {
    pub zPlayerNewPos: [i16; 3],
}

impl _unit_leave_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 19;
    pub const PAYLOAD_LEN: usize = 6;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            zPlayerNewPos: read_i16_3(p),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        write_i16_3(&mut buf, self.zPlayerNewPos);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_leave_result_zocl` (`[23, 20]` S→C, `1B`, `.h:106850-106855`,
/// `CPlayer::SendMsg_UnitLeaveResult` @ `0x14009EE40`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_leave_result_zocl {
    pub byRetCode: u8,
}

impl _unit_leave_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 20;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byRetCode]),
        )
    }
}

/// Native: `struct _unit_bullet_replace_request_clzo` (`[23, 23]` C→S, `3B`, `.h:104175-104182`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_bullet_replace_request_clzo {
    pub bySlotIndex: u8,
    pub byPackIndex: u8,
    pub byBulletPart: u8,
}

impl _unit_bullet_replace_request_clzo {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 23;
    pub const PAYLOAD_LEN: usize = 3;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            byPackIndex: p[1],
            byBulletPart: p[2],
        })
    }
}

/// Native: `struct _unit_bullet_replace_result_zocl` (`[23, 24]` S→C, `1B`, `.h:106863-106868`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_bullet_replace_result_zocl {
    pub byRetCode: u8,
}

impl _unit_bullet_replace_result_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 24;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byRetCode]),
        )
    }
}

/// Native: `struct _unit_destroy_inform_zocl` (`[23, 26]` S→C, `1B`, `.h:106869-106874`,
/// `CPlayer::SendMsg_UnitDestroy` @ `0x14009F000`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unit_destroy_inform_zocl {
    pub bySlotIndex: u8,
}

impl _unit_destroy_inform_zocl {
    pub const TYPE0: u8 = 23;
    pub const TYPE1: u8 = 26;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.bySlotIndex]),
        )
    }
}

/// Native: `struct _other_unit_ride_change_zocl` (`[3, 35]` S→C, `19B`, `.h:106381-106389`,
/// `CPlayer::SendMsg_UnitRideChange` @ `0x140098C60`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _other_unit_ride_change_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub bTake: bool,
    pub dwUnitSerial: u32,
    pub zNewPos: [i16; 3],
}

impl _other_unit_ride_change_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 35;
    pub const PAYLOAD_LEN: usize = 19;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wEquipVer);
        buf.put_u8(u8::from(self.bTake));
        buf.put_u32_le(self.dwUnitSerial);
        write_i16_3(&mut buf, self.zNewPos);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _parkingunit_create_zocl` (`[3, 21]` S→C, `25B`, `.h:105762-105772`,
/// `CParkingUnit::SendMsg_Create` @ `0x140110390`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _parkingunit_create_zocl {
    pub wObjIndex: u16,
    pub dwObjSerial: u32,
    pub byCreateType: u8,
    pub byFrame: u8,
    pub byPart: [u8; MAX_UNIT_PARTS],
    pub dwOwerSerial: u32,
    pub zPos: [i16; 3],
    pub byTransDistCode: u8,
}

impl _parkingunit_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 21;
    pub const PAYLOAD_LEN: usize = 25;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wObjIndex);
        buf.put_u32_le(self.dwObjSerial);
        buf.put_u8(self.byCreateType);
        buf.put_u8(self.byFrame);
        buf.put_slice(&self.byPart);
        buf.put_u32_le(self.dwOwerSerial);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u8(self.byTransDistCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _parkingunit_destroy_zocl` (`[3, 29]` S→C, `7B`, `.h:105775-105780`,
/// `CParkingUnit::SendMsg_Destroy` @ `0x1401104D0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _parkingunit_destroy_zocl {
    pub wObjIndex: u16,
    pub dwObjSerial: u32,
    pub byDestroyCode: u8,
}

impl _parkingunit_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 29;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wObjIndex);
        buf.put_u32_le(self.dwObjSerial);
        buf.put_u8(self.byDestroyCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _parkingunit_fixpositon_zocl` (`[4, 16]` S→C, `23B`, `.h:105793-105801`,
/// `CParkingUnit::SendMsg_FixPosition` @ `0x140110680`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _parkingunit_fixpositon_zocl {
    pub wObjIndex: u16,
    pub dwObjSerial: u32,
    pub byFrame: u8,
    pub byPart: [u8; MAX_UNIT_PARTS],
    pub zPos: [i16; 3],
    pub dwMasterSerial: u32,
}

impl _parkingunit_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 16;
    pub const PAYLOAD_LEN: usize = 23;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wObjIndex);
        buf.put_u32_le(self.dwObjSerial);
        buf.put_u8(self.byFrame);
        buf.put_slice(&self.byPart);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_unit_request_clzo` (`[5, 4]` C→S, `4B`, `.h:105356-105363`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_unit_request_clzo {
    pub byID: u8,
    pub wIndex: u16,
    pub byWeaponPart: u8,
}

impl _attack_unit_request_clzo {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 4;
    pub const PAYLOAD_LEN: usize = 4;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byID: p[0],
            wIndex: u16::from_le_bytes([p[1], p[2]]),
            byWeaponPart: p[3],
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_u8(self.byWeaponPart);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_unit_result_zocl` (`[5, 10]` S→C, `.h:33932-33944`,
/// `CPlayer::SendMsg_AttackResult_Unit` @ `0x1400981A0`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _attack_unit_result_zocl {
    pub dwAtterSerial: u32,
    pub byWeaponPart: u8,
    pub wWeaponIndex: u16,
    pub wBulletIndex: u16,
    pub byAttackPart: u8,
    pub bCritical: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_unit_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 10;

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(12 + count * entry_sz);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byWeaponPart);
        buf.put_u16_le(self.wWeaponIndex);
        buf.put_u16_le(self.wBulletIndex);
        buf.put_u8(self.byAttackPart);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

// ============================================================================
// 3. GUARD TOWER WIRE CODECS ([17, 18..23], [3, 19/27], [4, 14], [5, 15])
// ============================================================================

/// Native: `struct _make_tower_request_clzo::__material` (`4B`, `.h:33693-33700`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _make_tower_material {
    pub wItemSerial: u16,
    pub byMaterSlotIndex: u8,
    pub byAmount: u8,
}

/// Native: `struct _make_tower_request_clzo` (`[17, 18]` C→S, `17 + 4*N` B, `.h:33702-33710`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _make_tower_request_clzo {
    pub wSkillIndex: u16,
    pub zPos: [i16; 3],
    pub wTowerItemSerial: u16,
    pub wConsumeItemSerial: [u16; 3],
    pub Material: Vec<_make_tower_material>,
}

impl _make_tower_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 18;
    pub const MAX_MATERIAL: usize = 30;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 17)?;
        let wSkillIndex = u16::from_le_bytes([p[0], p[1]]);
        let zPos = read_i16_3(&p[2..8]);
        let wTowerItemSerial = u16::from_le_bytes([p[8], p[9]]);
        let wConsumeItemSerial = [
            u16::from_le_bytes([p[10], p[11]]),
            u16::from_le_bytes([p[12], p[13]]),
            u16::from_le_bytes([p[14], p[15]]),
        ];
        let count = usize::from(p[16]).min(Self::MAX_MATERIAL);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 17 + count * 4)?;
        let mut Material = Vec::with_capacity(count);
        for i in 0..count {
            let off = 17 + i * 4;
            Material.push(_make_tower_material {
                wItemSerial: u16::from_le_bytes([p[off], p[off + 1]]),
                byMaterSlotIndex: p[off + 2],
                byAmount: p[off + 3],
            });
        }
        Ok(Self {
            wSkillIndex,
            zPos,
            wTowerItemSerial,
            wConsumeItemSerial,
            Material,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let count = self.Material.len().min(Self::MAX_MATERIAL);
        let mut buf = BytesMut::with_capacity(17 + count * 4);
        buf.put_u16_le(self.wSkillIndex);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u16_le(self.wTowerItemSerial);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        buf.put_u8(count as u8);
        for m in self.Material.iter().take(count) {
            buf.put_u16_le(m.wItemSerial);
            buf.put_u8(m.byMaterSlotIndex);
            buf.put_u8(m.byAmount);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _make_tower_result_zocl` (`[17, 19]` S→C, `7B`, `.h:107419-107424`,
/// `CPlayer::SendMsg_CreateTowerResult` @ `0x1400A3F80`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _make_tower_result_zocl {
    pub byErrCode: u8,
    pub dwTowerObjSerial: u32,
    pub wLeftFP: u16,
}

impl _make_tower_result_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 19;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byErrCode);
        buf.put_u32_le(self.dwTowerObjSerial);
        buf.put_u16_le(self.wLeftFP);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _back_tower_request_clzo` (`[17, 20]` C→S, `4B`, `.h:105419-105424`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _back_tower_request_clzo {
    pub dwTowerObjSerial: u32,
}

impl _back_tower_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 20;
    pub const PAYLOAD_LEN: usize = 4;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwTowerObjSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&self.dwTowerObjSerial.to_le_bytes()),
        )
    }
}

/// Native: `struct _back_tower_result_zocl` (`[17, 21]` S→C, `5B` Vanilla / `7B` StatUncap32,
/// `.h:107427-107432`, `CPlayer::SendMsg_BackTowerResult` @ `0x1400A4030`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _back_tower_result_zocl {
    pub byErrCode: u8,
    pub wItemSerial: u16,
    pub dwLeftHP: u32,
}

impl _back_tower_result_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 21;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        let mut buf = BytesMut::with_capacity(7);
        buf.put_u8(self.byErrCode);
        buf.put_u16_le(self.wItemSerial);
        match mode {
            WireMode::Vanilla415 => buf.put_u16_le(self.dwLeftHP.min(u32::from(u16::MAX)) as u16),
            WireMode::StatUncap32 => buf.put_u32_le(self.dwLeftHP),
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _alter_tower_hp_zocl` (`[17, 22]` S→C, `4B` Vanilla / `6B` StatUncap32,
/// `.h:107434-107440`, `CPlayer::SendMsg_AlterTowerHP` @ `0x1400A40E0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_tower_hp_zocl {
    pub wItemSerial: u16,
    pub dwLeftHP: u32,
}

impl _alter_tower_hp_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 22;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        let mut buf = BytesMut::with_capacity(6);
        buf.put_u16_le(self.wItemSerial);
        match mode {
            WireMode::Vanilla415 => buf.put_u16_le(self.dwLeftHP.min(u32::from(u16::MAX)) as u16),
            WireMode::StatUncap32 => buf.put_u32_le(self.dwLeftHP),
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _tower_complete_inform_zocl` (`[17, 23]` S→C, `8B`, `.h:106195-106201`,
/// `CGuardTower::SendMsg_TowerCompleteInform` @ `0x1400E3EA0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _tower_complete_inform_zocl {
    pub dwTowerObjSerial: u32,
    pub dwMasterSerial: u32,
}

impl _tower_complete_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 23;
    pub const PAYLOAD_LEN: usize = 8;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwTowerObjSerial);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _tower_create_zocl` (`[3, 19]` S→C, `18B`, `.h:106155-106162`,
/// `CGuardTower::SendMsg_Create` @ `0x1400E3AA0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _tower_create_zocl {
    pub wIndex: u16,
    pub wRecIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub dwMasterSerial: u32,
}

impl _tower_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 19;
    pub const PAYLOAD_LEN: usize = 18;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _tower_destroy_zocl` (`[3, 27]` S→C, `11B`, `.h:106165-106171`,
/// `CGuardTower::SendMsg_Destroy` @ `0x1400E3BA0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _tower_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub byDestroyCode: u8,
    pub dwMasterSerial: u32,
}

impl _tower_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 27;
    pub const PAYLOAD_LEN: usize = 11;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _tower_fixpositon_zocl` (`[4, 14]` S→C, `20B`, `.h:106184-106194`,
/// `CGuardTower::SendMsg_FixPosition` @ `0x1400E3D50`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _tower_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub wCompLeftSec: u16,
    pub dwMasterSerial: u32,
}

impl _tower_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 14;
    pub const PAYLOAD_LEN: usize = 20;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zCur);
        buf.put_u16_le(self.wCompLeftSec);
        buf.put_u32_le(self.dwMasterSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_tower_inform_zocl` (`[5, 15]` S→C, `13B` Vanilla / `15B` StatUncap32,
/// `.h:106174-106182`, `CGuardTower::SendMsg_Attack` @ `0x1400E3C60`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_tower_inform_zocl {
    pub dwAtterSerial: u32,
    pub byAttackPart: u8,
    pub bCritical: bool,
    pub byDstID: u8,
    pub dwDstSerial: u32,
    pub dwDamage: u32,
}

impl _attack_tower_inform_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 15;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        let mut buf = BytesMut::with_capacity(15);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byAttackPart);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(self.byDstID);
        buf.put_u32_le(self.dwDstSerial);
        match mode {
            WireMode::Vanilla415 => buf.put_u16_le(self.dwDamage.min(u32::from(u16::MAX)) as u16),
            WireMode::StatUncap32 => buf.put_u32_le(self.dwDamage),
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

// ============================================================================
// 4. TRAP WIRE CODECS ([17, 27..29, 38..39, 231], [3, 213/208], [4, 168/35], [5, 152])
// ============================================================================

/// Native: `struct _make_trap_request_clzo` (`[17, 27]` C→S, `16B`, `.h:105425-105433`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _make_trap_request_clzo {
    pub wSkillIndex: u16,
    pub zPos: [i16; 3],
    pub wTrapItemSerial: u16,
    pub wConsumeItemSerial: [u16; 3],
}

impl _make_trap_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 27;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wSkillIndex: u16::from_le_bytes([p[0], p[1]]),
            zPos: read_i16_3(&p[2..8]),
            wTrapItemSerial: u16::from_le_bytes([p[8], p[9]]),
            wConsumeItemSerial: [
                u16::from_le_bytes([p[10], p[11]]),
                u16::from_le_bytes([p[12], p[13]]),
                u16::from_le_bytes([p[14], p[15]]),
            ],
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wSkillIndex);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u16_le(self.wTrapItemSerial);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _make_trap_result_zocl` (`[17, 28]` S→C, `7B`, `.h:107459-107464`,
/// `CPlayer::SendMsg_CreateTrapResult` @ `0x1400A4700`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _make_trap_result_zocl {
    pub byErrCode: u8,
    pub dwTrapObjSerial: u32,
    pub wLeftFP: u16,
}

impl _make_trap_result_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 28;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byErrCode);
        buf.put_u32_le(self.dwTrapObjSerial);
        buf.put_u16_le(self.wLeftFP);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _made_trap_num_inform_zocl` (`[17, 29]` S→C, `1B`, `.h:107466-107471`,
/// `CPlayer::SendMsg_MadeTrapNumInform` @ `0x1400A47B0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _made_trap_num_inform_zocl {
    pub byNum: u8,
}

impl _made_trap_num_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 29;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byNum]),
        )
    }
}

/// Native: `struct _back_trap_request_clzo` (`[17, 38]` C→S, `6B`, `.h:105442-105446`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _back_trap_request_clzo {
    pub dwTrapObjSerial: u32,
    pub wAddSerial: u16,
}

impl _back_trap_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 38;
    pub const PAYLOAD_LEN: usize = 6;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwTrapObjSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            wAddSerial: u16::from_le_bytes([p[4], p[5]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwTrapObjSerial);
        buf.put_u16_le(self.wAddSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _back_trap_result_zocl` (`[17, 39]` S→C, `1B`, `.h:107481-107486`,
/// `CPlayer::SendMsg_BackTrapResult` @ `0x1400A4910`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _back_trap_result_zocl {
    pub byErrCode: u8,
}

impl _back_trap_result_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 39;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&[self.byErrCode]),
        )
    }
}

/// Native: `struct _trap_create_zocl` (`[3, 213]` (`-43i8 as u8`) S→C, `19B`, `.h:105983-105991`,
/// `CTrap::SendMsg_Create` @ `0x1400EFDA0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trap_create_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub dwMasterSerial: u32,
    pub byRaceCode: u8,
}

impl _trap_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 213; // -43i8 as u8
    pub const PAYLOAD_LEN: usize = 19;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zPos);
        buf.put_u32_le(self.dwMasterSerial);
        buf.put_u8(self.byRaceCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _trap_destroy_zocl` (`[3, 208]` (`-48i8 as u8`) S→C, `5B`, `.h:105994-105998`,
/// `CTrap::SendMsg_Destroy` @ `0x1400EFEB0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trap_destroy_zocl {
    pub dwSerial: u32,
    pub byDestroyCode: u8,
}

impl _trap_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 208; // -48i8 as u8
    pub const PAYLOAD_LEN: usize = 5;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _trap_fixpositon_zocl` (`[4, 168]` (`-88i8 as u8`) S→C, `22B`, `.h:106001-106011`,
/// `CTrap::SendMsg_FixPosition` @ `0x1400F0130`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trap_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub wCompLeftSec: u16,
    pub dwMasterSerial: u32,
    pub bTranspar: bool,
    pub byRaceCode: u8,
}

impl _trap_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 168; // -88i8 as u8
    pub const PAYLOAD_LEN: usize = 22;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        write_i16_3(&mut buf, self.zCur);
        buf.put_u16_le(self.wCompLeftSec);
        buf.put_u32_le(self.dwMasterSerial);
        buf.put_u8(u8::from(self.bTranspar));
        buf.put_u8(self.byRaceCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _trap_complete_inform_zocl` (`[17, 231]` (`-25i8 as u8`) S→C, `4B`,
/// `.h:106013-106018`, `CTrap::SendMsg_TrapCompleteInform` @ `0x1400F02C0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trap_complete_inform_zocl {
    pub dwTrapObjSerial: u32,
}

impl _trap_complete_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 231; // -25i8 as u8
    pub const PAYLOAD_LEN: usize = 4;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            bytes::Bytes::copy_from_slice(&self.dwTrapObjSerial.to_le_bytes()),
        )
    }
}

/// Native: `struct _trap_alter_transpar_inform_zocl` (`[4, 35]` S→C, `5B`, `.h:106020-106024`,
/// `CTrap::SendMsg_AlterTranspar` @ `0x1400F0340`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trap_alter_transpar_inform_zocl {
    pub dwTrapSerial: u32,
    pub bTranspar: bool,
}

impl _trap_alter_transpar_inform_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 35;
    pub const PAYLOAD_LEN: usize = 5;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwTrapSerial);
        buf.put_u8(u8::from(self.bTranspar));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_trap_inform_zocl` (`[5, 152]` (`-104i8 as u8`) S→C, `.h:37620-37626`,
/// `CTrap::SendMsg_Attack` @ `0x1400EFFB0`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _attack_trap_inform_zocl {
    pub dwAtterSerial: u32,
    pub bCritical: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_trap_inform_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 152; // -104i8 as u8

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(6 + count * entry_sz);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn animus_wire_sizes_and_uncap32_roundtrip() {
        let req = _animus_recall_request_clzo {
            dwAnimusItemSerial: 42,
            wAnimusClientHP: 1200,
            wAnimusClientFP: 500,
        };
        let frame = req.encode();
        assert_eq!((frame.type0, frame.type1), (22, 1));
        assert_eq!(frame.payload.len(), 8);
        assert_eq!(_animus_recall_request_clzo::decode(&frame.payload).unwrap(), req);

        let res = _animus_recall_result_zocl {
            byResultCode: 0,
            dwAnimusSerial: 0x3000_0001,
            dwAnimusHP: 120_000,
            dwAnimusFP: 80_000,
            dwAnimusExp: 999_999,
            dwLeftFP: 5_000,
        };
        let v_frame = res.encode_for_mode(WireMode::Vanilla415);
        assert_eq!((v_frame.type0, v_frame.type1), (22, 2));
        assert_eq!(v_frame.payload.len(), _animus_recall_result_zocl::PAYLOAD_LEN_VANILLA);
        let u_frame = res.encode_for_mode(WireMode::StatUncap32);
        assert_eq!(u_frame.payload.len(), _animus_recall_result_zocl::PAYLOAD_LEN_UNCAP32);

        let create = _animus_create_zocl {
            wIndex: 7,
            wRecIndex: 2,
            dwSerial: 0x3000_0001,
            zPos: [100, 10, -200],
            byLv: 45,
            dwMasterSerial: 1001,
        }
        .encode();
        assert_eq!((create.type0, create.type1), (3, 18));
        assert_eq!(create.payload.len(), 19);

        let mov = _animus_move_zocl {
            dwSerial: 0x3000_0001,
            zCur: [100, 10, -200],
            zTar: [120, -180],
            fSpeed: 6.5,
        }
        .encode();
        assert_eq!((mov.type0, mov.type1), (4, 7));
        assert_eq!(mov.payload.len(), 18);
    }

    #[test]
    fn mau_unit_db_base_62b_and_request_codecs() {
        let entry = _UNIT_DB_BASE_LIST {
            bySlotIndex: 1,
            byFrame: 0,
            dwGauge: 45_000,
            byPart: [1, 2, 3, 4, 5, 6],
            dwBullet: [500, 250],
            dwSpare: [100, 200, 0, 0, 0, 0, 0, 0],
            nPullingFee: 1500,
            dwCutTime: 300,
            wBooster: 800,
        };
        let raw = entry.to_bytes();
        assert_eq!(raw.len(), 62);
        assert_eq!(_UNIT_DB_BASE_LIST::from_bytes(&raw), entry);

        let tune = _unit_part_tuning_request_clzo {
            bySlotIndex: 1,
            bUseNPCLinkIntem: 0,
            TuningList: vec![
                _tuning_data {
                    byPartCode: 0,
                    byPartIndex: 4,
                },
                _tuning_data {
                    byPartCode: 3,
                    byPartIndex: 7,
                },
            ],
        };
        let t_frame = tune.encode();
        assert_eq!((t_frame.type0, t_frame.type1), (23, 5));
        assert_eq!(_unit_part_tuning_request_clzo::decode(&t_frame.payload).unwrap(), tune);

        let ride = _other_unit_ride_change_zocl {
            wIndex: 3,
            dwSerial: 1001,
            wEquipVer: 2,
            bTake: true,
            dwUnitSerial: 0x4000_0001,
            zNewPos: [10, 0, 20],
        }
        .encode();
        assert_eq!((ride.type0, ride.type1), (3, 35));
        assert_eq!(ride.payload.len(), 19);
    }

    #[test]
    fn tower_and_trap_wire_sizes_and_signed_minors() {
        let mk_tower = _make_tower_request_clzo {
            wSkillIndex: 1,
            zPos: [50, 0, -50],
            wTowerItemSerial: 11,
            wConsumeItemSerial: [0xFFFF; 3],
            Material: vec![_make_tower_material {
                wItemSerial: 12,
                byMaterSlotIndex: 0,
                byAmount: 2,
            }],
        };
        let f_t = mk_tower.encode();
        assert_eq!((f_t.type0, f_t.type1), (17, 18));
        assert_eq!(_make_tower_request_clzo::decode(&f_t.payload).unwrap(), mk_tower);

        let att_t = _attack_tower_inform_zocl {
            dwAtterSerial: 0x5000_0001,
            byAttackPart: 0,
            bCritical: true,
            byDstID: 1,
            dwDstSerial: 0x1000_0001,
            dwDamage: 85_000,
        };
        assert_eq!(att_t.encode_for_mode(WireMode::Vanilla415).payload.len(), 13);
        assert_eq!(att_t.encode_for_mode(WireMode::StatUncap32).payload.len(), 15);

        let trap_create = _trap_create_zocl {
            wRecIndex: 5,
            wIndex: 1,
            dwSerial: 0x6000_0001,
            zPos: [10, 0, 10],
            dwMasterSerial: 1001,
            byRaceCode: 0,
        }
        .encode();
        assert_eq!((trap_create.type0, trap_create.type1), (3, 213));
        assert_eq!(trap_create.payload.len(), 19);

        let trap_destroy = _trap_destroy_zocl {
            dwSerial: 0x6000_0001,
            byDestroyCode: TRAP_DESTROY_TRIGGER,
        }
        .encode();
        assert_eq!((trap_destroy.type0, trap_destroy.type1), (3, 208));
        assert_eq!(trap_destroy.payload.len(), 5);

        let trap_att = _attack_trap_inform_zocl {
            dwAtterSerial: 0x6000_0001,
            bCritical: false,
            DamList: vec![_attack_dam_list_t_32 {
                byDstID: 1,
                dwDstSerial: 0x1000_0001,
                dwDamage: 4_500,
                bActive: 0,
                dwActiveDamage: 0,
            }],
        };
        let f_ta = trap_att.encode_for_mode(WireMode::Vanilla415);
        assert_eq!((f_ta.type0, f_ta.type1), (5, 152));
        assert_eq!(f_ta.payload.len(), 16);
    }
}
