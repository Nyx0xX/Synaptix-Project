//! Milestone 5 (`M5`) Combat, Skill/Force, `SFCont` Buff/Debuff, HP/Vitals, and Death/Revival
//! wire codecs (`[5, x]`, `[6, x]`, `[11, 14]`, `[17, 10..25]`, `[3, 23/37/38]`).
//!
//! Every `#pragma pack(1)` layout is verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe.h`
//! (`zoneserver_index.sqlite`) and `SynaptixClient/docs/PROTOCOL_CONCORDANCE.md` §6–§7.
//! Supports both stock 16-bit `WireMode::Vanilla415` and 32-bit `WireMode::StatUncap32`.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::stat_uncap::_attack_dam_list_t_32;
use crate::{
    check_exact_len, check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError, WireMode,
};

/// Maximum targets per RF AoP 4.15 attack result packet (`DamList[32]`).
pub const MAX_ATTACK_TARGETS: usize = 32;

/// Native: `struct _CHRID` (`sizeof == 7`, `#pragma pack(1)`): `u8 byID`, `u16 wIndex`, `u32 dwSerial`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _CHRID {
    pub byID: u8,
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _CHRID {
    pub const SIZE: usize = 7;

    #[inline]
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            byID: b[0],
            wIndex: u16::from_le_bytes([b[1], b[2]]),
            dwSerial: u32::from_le_bytes([b[3], b[4], b[5], b[6]]),
        }
    }

    #[inline]
    pub fn write_to(&self, dst: &mut BytesMut) {
        dst.put_u8(self.byID);
        dst.put_u16_le(self.wIndex);
        dst.put_u32_le(self.dwSerial);
    }
}

/// Native: `struct _attack_gen_request_clzo` (`[5, 1]` C→S, `8B`, `.h:105322-105331`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_gen_request_clzo {
    pub byID: u8,
    pub wIndex: u16,
    pub byAttPart: u8,
    pub wBulletSerial: u16,
    pub wEffBulletSerial: u16,
}

impl _attack_gen_request_clzo {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 8;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byID: p[0],
            wIndex: u16::from_le_bytes([p[1], p[2]]),
            byAttPart: p[3],
            wBulletSerial: u16::from_le_bytes([p[4], p[5]]),
            wEffBulletSerial: u16::from_le_bytes([p[6], p[7]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_u8(self.byAttPart);
        buf.put_u16_le(self.wBulletSerial);
        buf.put_u16_le(self.wEffBulletSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_skill_request_clzo` (`[5, 2]` C→S, `20B`, `.h:105332-105344`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_skill_request_clzo {
    pub byID: u8,
    pub wIndex: u16,
    pub byEffectCode: u8,
    pub wSkillIndex: u16,
    pub wBulletSerial: u16,
    pub zAreaPos: [i16; 2],
    pub wConsumeItemSerial: [u16; 3],
    pub wEffBulletSerial: u16,
}

impl _attack_skill_request_clzo {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 20;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byID: p[0],
            wIndex: u16::from_le_bytes([p[1], p[2]]),
            byEffectCode: p[3],
            wSkillIndex: u16::from_le_bytes([p[4], p[5]]),
            wBulletSerial: u16::from_le_bytes([p[6], p[7]]),
            zAreaPos: [
                i16::from_le_bytes([p[8], p[9]]),
                i16::from_le_bytes([p[10], p[11]]),
            ],
            wConsumeItemSerial: [
                u16::from_le_bytes([p[12], p[13]]),
                u16::from_le_bytes([p[14], p[15]]),
                u16::from_le_bytes([p[16], p[17]]),
            ],
            wEffBulletSerial: u16::from_le_bytes([p[18], p[19]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_u8(self.byEffectCode);
        buf.put_u16_le(self.wSkillIndex);
        buf.put_u16_le(self.wBulletSerial);
        buf.put_i16_le(self.zAreaPos[0]);
        buf.put_i16_le(self.zAreaPos[1]);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        buf.put_u16_le(self.wEffBulletSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_force_request_clzo` (`[5, 3]` C→S, `17B`, `.h:105346`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_force_request_clzo {
    pub byID: u8,
    pub wIndex: u16,
    pub zAreaPos: [i16; 2],
    pub wForceSerial: u16,
    pub wConsumeItemSerial: [u16; 3],
    pub wEffBulletSerial: u16,
}

impl _attack_force_request_clzo {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 3;
    pub const PAYLOAD_LEN: usize = 17;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byID: p[0],
            wIndex: u16::from_le_bytes([p[1], p[2]]),
            zAreaPos: [
                i16::from_le_bytes([p[3], p[4]]),
                i16::from_le_bytes([p[5], p[6]]),
            ],
            wForceSerial: u16::from_le_bytes([p[7], p[8]]),
            wConsumeItemSerial: [
                u16::from_le_bytes([p[9], p[10]]),
                u16::from_le_bytes([p[11], p[12]]),
                u16::from_le_bytes([p[13], p[14]]),
            ],
            wEffBulletSerial: u16::from_le_bytes([p[15], p[16]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_i16_le(self.zAreaPos[0]);
        buf.put_i16_le(self.zAreaPos[1]);
        buf.put_u16_le(self.wForceSerial);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        buf.put_u16_le(self.wEffBulletSerial);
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

/// Native: `struct _attack_siege_request_clzo` (`[5, 55]` C→S, `12B`, `.h:105364-105374`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _attack_siege_request_clzo {
    pub byID: u8,
    pub wIndex: u16,
    pub zAttackPos: [i16; 2],
    pub byAttPart: u8,
    pub wBulletSerial: u16,
    pub wEffBulletSerial: u16,
}

impl _attack_siege_request_clzo {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 55;
    pub const PAYLOAD_LEN: usize = 12;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byID: p[0],
            wIndex: u16::from_le_bytes([p[1], p[2]]),
            zAttackPos: [
                i16::from_le_bytes([p[3], p[4]]),
                i16::from_le_bytes([p[5], p[6]]),
            ],
            byAttPart: p[7],
            wBulletSerial: u16::from_le_bytes([p[8], p[9]]),
            wEffBulletSerial: u16::from_le_bytes([p[10], p[11]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_i16_le(self.zAttackPos[0]);
        buf.put_i16_le(self.zAttackPos[1]);
        buf.put_u8(self.byAttPart);
        buf.put_u16_le(self.wBulletSerial);
        buf.put_u16_le(self.wEffBulletSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _force_request_clzo` (`[17, 1]` C→S, `16B`, `.h:105375-105383`,
/// `CNetworkEX::ClientLineAnalysis` outer `case 16` => `type0 = 17`, `switch (--v52)` `case 0` => `type1 = 1`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _force_request_clzo {
    pub wForceSerial: u16,
    pub idDst: _CHRID,
    pub byAttackSerial: u8,
    pub wConsumeItemSerial: [u16; 3],
}

impl _force_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wForceSerial: u16::from_le_bytes([p[0], p[1]]),
            idDst: _CHRID::from_bytes(&p[2..9]),
            byAttackSerial: p[9],
            wConsumeItemSerial: [
                u16::from_le_bytes([p[10], p[11]]),
                u16::from_le_bytes([p[12], p[13]]),
                u16::from_le_bytes([p[14], p[15]]),
            ],
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wForceSerial);
        self.idDst.write_to(&mut buf);
        buf.put_u8(self.byAttackSerial);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `_skill_request_clzo` (`[17, 4]` C→S, `15B`, index is one byte, `.h:105385`) and
/// `_class_skill_request_clzo` (`[17, 7]` C→S, `16B`, `.h:105394`). The 4.15 client sends exactly
/// these sizes (`sub_57ED40`, `sub_57F000`,
/// `CNetworkEX::ClientLineAnalysis` outer `case 16` => `type0 = 17`, `switch (--v52)` `case 3/6` => `type1 = 4/7`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _class_skill_request_clzo {
    pub wSkillIndex: u16,
    pub idDst: _CHRID,
    pub byAttackSerial: u8,
    pub wConsumeItemSerial: [u16; 3],
}

impl _class_skill_request_clzo {
    pub const TYPE0: u8 = 17;
    pub const SKILL_TYPE1: u8 = 4;
    pub const CLASS_SKILL_TYPE1: u8 = 7;
    pub const PAYLOAD_LEN: usize = 16;
    pub const SKILL_PAYLOAD_LEN: usize = 15;

    /// A 16-byte `[17, 4]` is also accepted, because the Godot client still sends that form.
    pub fn decode(type1: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        let mut wide = [0u8; Self::PAYLOAD_LEN];
        let p = if type1 == Self::SKILL_TYPE1 && p.len() == Self::SKILL_PAYLOAD_LEN {
            wide[0] = p[0];
            wide[2..].copy_from_slice(&p[1..]);
            &wide[..]
        } else {
            p
        };
        check_exact_len(Self::TYPE0, type1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wSkillIndex: u16::from_le_bytes([p[0], p[1]]),
            idDst: _CHRID::from_bytes(&p[2..9]),
            byAttackSerial: p[9],
            wConsumeItemSerial: [
                u16::from_le_bytes([p[10], p[11]]),
                u16::from_le_bytes([p[12], p[13]]),
                u16::from_le_bytes([p[14], p[15]]),
            ],
        })
    }

    pub fn encode(self, type1: u8) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        if type1 == Self::SKILL_TYPE1 {
            buf.put_u8(self.wSkillIndex as u8);
        } else {
            buf.put_u16_le(self.wSkillIndex);
        }
        self.idDst.write_to(&mut buf);
        buf.put_u8(self.byAttackSerial);
        for s in self.wConsumeItemSerial {
            buf.put_u16_le(s);
        }
        RfFrame::new(Self::TYPE0, type1, buf.freeze())
    }
}

/// Native: `struct _attack_error_result_zocl` (`[5, 6]` S→C, `1B`, `SendMsg_AttackResult_Error` @ `0x1400979D0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _attack_error_result_zocl {
    pub sFailureCode: i8,
}

impl _attack_error_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(1);
        buf.put_i8(self.sFailureCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_gen_result_zocl` (`[5, 7]` S→C, `11B` hdr + `N*(10B|14B)`,
/// `SendMsg_AttackResult_Gen` @ `0x140097A60`, `.h:37732`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _attack_gen_result_zocl {
    pub byAtterID: u8,
    pub dwAtterSerial: u32,
    pub byAttackPart: u8,
    pub wBulletIndex: u16,
    pub bCritical: bool,
    pub bWPActive: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_gen_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 7;
    pub const HEADER_LEN: usize = 11;

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(Self::HEADER_LEN + count * entry_sz);
        buf.put_u8(self.byAtterID);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byAttackPart);
        buf.put_u16_le(self.wBulletIndex);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(u8::from(self.bWPActive));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_skill_result_zocl` (`[5, 8]` S→C, `19B` hdr + `N*(10B|14B)`,
/// `SendMsg_AttackResult_Skill` @ `0x140097C80`, `.h:42307`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _attack_skill_result_zocl {
    pub byAtterID: u8,
    pub dwAtterSerial: u32,
    pub byEffectCode: u8,
    pub wSkillIndex: u16,
    pub bySkillLv: u8,
    pub byAttackPart: u8,
    pub wBulletIndex: u16,
    pub bCritical: bool,
    pub zAttackPos: [i16; 2],
    pub bWPActive: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_skill_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 8;
    pub const HEADER_LEN: usize = 19;

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(Self::HEADER_LEN + count * entry_sz);
        buf.put_u8(self.byAtterID);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byEffectCode);
        buf.put_u16_le(self.wSkillIndex);
        buf.put_u8(self.bySkillLv);
        buf.put_u8(self.byAttackPart);
        buf.put_u16_le(self.wBulletIndex);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_i16_le(self.zAttackPos[0]);
        buf.put_i16_le(self.zAttackPos[1]);
        buf.put_u8(u8::from(self.bWPActive));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_force_result_zocl` (`[5, 9]` S→C, `15B` hdr + `N*(10B|14B)`,
/// `SendMsg_AttackResult_Force` @ `0x140097F20`, `.h:32211`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _attack_force_result_zocl {
    pub byAtterID: u8,
    pub dwAtterSerial: u32,
    pub byForceIndex: u8,
    pub byForceLv: u8,
    pub zAreaPos: [i16; 2],
    pub byAttackPart: u8,
    pub bCritical: bool,
    pub bWPActive: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_force_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 9;
    pub const HEADER_LEN: usize = 15;

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(Self::HEADER_LEN + count * entry_sz);
        buf.put_u8(self.byAtterID);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byForceIndex);
        buf.put_u8(self.byForceLv);
        buf.put_i16_le(self.zAreaPos[0]);
        buf.put_i16_le(self.zAreaPos[1]);
        buf.put_u8(self.byAttackPart);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(u8::from(self.bWPActive));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_siege_result_zocl` (`[5, 122]` S→C, `14B` hdr + `N*10B`,
/// `SendMsg_AttackResult_Siege` @ `0x140098840`, `.h:42457`).
///
/// Narrow in `stat_uncap32` too: `Synaptix.dll` does not switch the entry size for it, so the
/// client (`sub_5834B0` -> `sub_582570`) reads 10 byte entries.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _attack_siege_result_zocl {
    pub byAtterID: u8,
    pub dwAtterSerial: u32,
    pub byAttackPart: u8,
    pub wBulletIndex: u16,
    pub bCritical: bool,
    pub zTar: [i16; 2],
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_siege_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 122;
    pub const HEADER_LEN: usize = 14;

    pub fn encode(&self) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let mut buf = BytesMut::with_capacity(Self::HEADER_LEN + count * 10);
        buf.put_u8(self.byAtterID);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byAttackPart);
        buf.put_u16_le(self.wBulletIndex);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_i16_le(self.zTar[0]);
        buf.put_i16_le(self.zTar[1]);
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_native(&mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _attack_selfdestruction_result_zocl` (`[5, 25]` S→C, `10B` hdr + `N*(10B|14B)`,
/// `SendMsg_AttackResult_SelfDestruction` @ `0x140098570`, `.h:34096`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _attack_selfdestruction_result_zocl {
    pub byAtterID: u8,
    pub dwAtterSerial: u32,
    pub byAttackPart: u8,
    pub wBulletIndex: u16,
    pub bCritical: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_selfdestruction_result_zocl {
    pub const TYPE0: u8 = 5;
    pub const TYPE1: u8 = 25;
    pub const HEADER_LEN: usize = 10;

    pub fn encode_for_mode(&self, mode: WireMode) -> RfFrame {
        let count = self.DamList.len().min(MAX_ATTACK_TARGETS);
        let entry_sz = match mode {
            WireMode::Vanilla415 => 10,
            WireMode::StatUncap32 => 14,
        };
        let mut buf = BytesMut::with_capacity(Self::HEADER_LEN + count * entry_sz);
        buf.put_u8(self.byAtterID);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(self.byAttackPart);
        buf.put_u16_le(self.wBulletIndex);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(count as u8);
        for d in self.DamList.iter().take(count) {
            d.write_for_mode(mode, &mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _effect_add_inform_zocl` (`[17, 10]` S→C, `26B` / `0x1A`,
/// `CPlayer::SendMsg_AddEffect` @ `0x1400A4410`, `.h:107442`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _effect_add_inform_zocl {
    pub byLv: u8,
    pub wEffectCode: u16,
    pub wDurSec: u16,
    pub dwPlayerSerial: u32,
    pub wszPlayerName: String,
}

impl _effect_add_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 10;
    pub const PAYLOAD_LEN: usize = 26;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byLv);
        buf.put_u16_le(self.wEffectCode);
        buf.put_u16_le(self.wDurSec);
        buf.put_u32_le(self.dwPlayerSerial);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszPlayerName));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byLv: p[0],
            wEffectCode: u16::from_le_bytes([p[1], p[2]]),
            wDurSec: u16::from_le_bytes([p[3], p[4]]),
            dwPlayerSerial: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
            wszPlayerName: read_fixed_cstr(&p[9..26]),
        })
    }
}

/// Native: `struct _effect_remove_inform_zocl` (`[17, 11]` S→C, `6B`,
/// `CPlayer::SendMsg_DelEffect` @ `0x1400A4540` & `SendMsg_Circle_DelEffect` @ `0x1400A4630`, `.h:107452`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _effect_remove_inform_zocl {
    pub wEffectCode: u16,
    pub dwPlayerSerial: u32,
}

impl _effect_remove_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 11;
    pub const PAYLOAD_LEN: usize = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wEffectCode);
        buf.put_u32_le(self.dwPlayerSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wEffectCode: u16::from_le_bytes([p[0], p[1]]),
            dwPlayerSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
        })
    }
}

/// Native: `struct _force_result_one_zocl` (`[17, 2]` S→C, `6B`,
/// `CPlayer::SendMsg_ForceResult` @ `0x1400A3100`, `.h:107353-107358`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _force_result_one_zocl {
    pub byErrCode: u8,
    pub dwItemCum: u32,
    pub byAttackSerial: u8,
}

impl _force_result_one_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byErrCode);
        buf.put_u32_le(self.dwItemCum);
        buf.put_u8(self.byAttackSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byErrCode: p[0],
            dwItemCum: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            byAttackSerial: p[5],
        })
    }
}

/// Native: `struct _skill_result_one_zocl` (`[17, 5]` S→C, `2B`,
/// `CPlayer::SendMsg_SkillResult` @ `0x1400A32E0`, `.h:107361-107365`)
/// and `_class_skill_result_one_zocl` (`[17, 8]` S→C, `2B`, `.h:107368-107372`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _skill_result_one_zocl {
    pub byErrCode: u8,
    pub byAttackSerial: u8,
}

impl _skill_result_one_zocl {
    pub const TYPE0: u8 = 17;
    pub const SKILL_TYPE1: u8 = 5;
    pub const CLASS_SKILL_TYPE1: u8 = 8;
    pub const PAYLOAD_LEN: usize = 2;

    pub fn encode(self, type1: u8) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byErrCode);
        buf.put_u8(self.byAttackSerial);
        RfFrame::new(Self::TYPE0, type1, buf.freeze())
    }

    pub fn decode(type1: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, type1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byErrCode: p[0],
            byAttackSerial: p[1],
        })
    }
}

/// What the players around a caster receive when a force or skill succeeds (`18B`).
/// Native: `_force_result_other_zocl` (`[17, 3]`), `_skill_result_other_zocl` (`[17, 6]`,
/// `.h:105881`) and `_class_skill_result_other_zocl` (`[17, 9]`, `.h:105892`).
/// `wEffect` holds index and level bytes for a force or a skill, and a 16-bit index for a class
/// skill. A force puts it right after `byRetCode` (`.h:105870`), the other two after the ids.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _sf_result_other_zocl {
    pub byRetCode: u8,
    pub idPerformer: _CHRID,
    pub idDster: _CHRID,
    pub wEffect: [u8; 2],
    pub byAttackSerial: u8,
}

impl _sf_result_other_zocl {
    pub const TYPE0: u8 = 17;
    pub const FORCE_TYPE1: u8 = 3;
    pub const SKILL_TYPE1: u8 = 6;
    pub const CLASS_SKILL_TYPE1: u8 = 9;
    pub const PAYLOAD_LEN: usize = 18;

    pub fn encode(self, type1: u8) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        if type1 == Self::FORCE_TYPE1 {
            buf.put_slice(&self.wEffect);
        }
        self.idPerformer.write_to(&mut buf);
        self.idDster.write_to(&mut buf);
        if type1 != Self::FORCE_TYPE1 {
            buf.put_slice(&self.wEffect);
        }
        buf.put_u8(self.byAttackSerial);
        RfFrame::new(Self::TYPE0, type1, buf.freeze())
    }
}

/// Native: `struct _effect_start_inform_zocl` (`[17, 25]` S→C, `5B`,
/// `CPlayer::SendMsg_StartContSF` @ `0x1400A4340`, `.h:83763`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _effect_start_inform_zocl {
    pub byLv: u8,
    pub wEffectCode: u16,
    pub wDurSec: u16,
}

impl _effect_start_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 25;
    pub const PAYLOAD_LEN: usize = 5;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byLv);
        buf.put_u16_le(self.wEffectCode);
        buf.put_u16_le(self.wDurSec);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _stun_inform_zocl` (`[17, 16]` S→C, `7B`,
/// `CCharacter::SendMsg_StunInform` @ `0x14011D820`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _stun_inform_zocl {
    pub byID: u8,
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _stun_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 16;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// One gauge value: `u16` as in the original, `u32` for `Synaptix.dll` in `stat_uncap32`.
fn gauge_frame(type0: u8, type1: u8, value: u32, mode: WireMode) -> RfFrame {
    let mut buf = BytesMut::with_capacity(4);
    match mode {
        WireMode::Vanilla415 => buf.put_u16_le(value.min(u32::from(u16::MAX)) as u16),
        WireMode::StatUncap32 => buf.put_u32_le(value),
    }
    RfFrame::new(type0, type1, buf.freeze())
}

/// Native: `struct _alter_sp_inform_zocl` (`[11, 12]` S→C, `2B` Vanilla415 / `4B` StatUncap32,
/// `CPlayer::SendMsg_AlterSPInform` @ `0x1400A2710`, `.h:107268`). Read by `hkUnpackAlterSP`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _alter_sp_inform_zocl {
    pub dwNewSP: u32,
}

impl _alter_sp_inform_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 12;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        gauge_frame(Self::TYPE0, Self::TYPE1, self.dwNewSP, mode)
    }
}

/// Native: `struct _alter_hp_inform_zocl` (`[11, 14]` S→C, `2B` Vanilla415 / `4B` StatUncap32,
/// `CPlayer::SendMsg_AlterHPInform` @ `0x1400A2830`, `.h:107279`). Read by `hkUnpackAlterHP`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _alter_hp_inform_zocl {
    pub dwHP: u32,
}

impl _alter_hp_inform_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 14;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        gauge_frame(Self::TYPE0, Self::TYPE1, self.dwHP, mode)
    }
}

/// Native: `struct _max_dp_zocl` (`[11, 133]` S→C, `2B` Vanilla415 / `4B` StatUncap32,
/// `CPlayer::SendMsg_AlterMaxDP` @ `0x1400A2C10`). Read by `hkUnpackMaxDP`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _max_dp_zocl {
    pub dwMaxDP: u32,
}

impl _max_dp_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 133;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        gauge_frame(Self::TYPE0, Self::TYPE1, self.dwMaxDP, mode)
    }
}

/// Native: `struct _set_hp_inform_zocl` (`[17, 13]` S→C, `2B` Vanilla415 / `4B` StatUncap32,
/// `CPlayer::SendMsg_SetHPInform` @ `0x1400A3BF0`, `.h:107380`). Read by `hkUnpackSetHP`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _set_hp_inform_zocl {
    pub dwHP: u32,
}

impl _set_hp_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 13;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        gauge_frame(Self::TYPE0, Self::TYPE1, self.dwHP, mode)
    }
}

/// Native: `struct _set_sp_inform_zocl` (`[17, 14]` S→C, `2B` Vanilla415 / `4B` StatUncap32,
/// `CPlayer::SendMsg_SetSPInform` @ `0x1400A3C90`, `.h:107386`). Read by `hkUnpackSetSP`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _set_sp_inform_zocl {
    pub dwSP: u32,
}

impl _set_sp_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 14;

    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        gauge_frame(Self::TYPE0, Self::TYPE1, self.dwSP, mode)
    }
}

/// Native: `struct _player_die_zocl` (`[3, 23]` S→C, `6B`,
/// `CPlayer::SendMsg_Die` @ `0x1400991B0`, `.h:106407`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_die_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _player_die_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 23;
    pub const PAYLOAD_LEN: usize = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            dwSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
        })
    }
}

/// Native: `struct _player_revival_request_clzo` (`[3, 37]` C→S, `0B`,
/// `CNetworkEX::Revival` @ `0x140160790`, `.h:105071`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _player_revival_request_clzo;

impl _player_revival_request_clzo {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 37;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 0)?;
        Ok(Self)
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, bytes::Bytes::new())
    }
}

/// Native: `struct _player_revival_zocl` (`[3, 38]` S→C, `17B` / `0x11`,
/// `CPlayer::SendMsg_Revival` @ `0x140099730`, `.h:106455`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_revival_zocl {
    pub byRet: u8,
    pub wStartMapIndex: u16,
    pub zPos: [i16; 3],
    pub byLevel: u8,
    pub wCurHP: u16,
    pub wCurFP: u16,
    pub wCurST: u16,
    pub byZoneCode: u8,
}

impl _player_revival_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 38;
    pub const PAYLOAD_LEN: usize = 17;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRet);
        buf.put_u16_le(self.wStartMapIndex);
        buf.put_i16_le(self.zPos[0]);
        buf.put_i16_le(self.zPos[1]);
        buf.put_i16_le(self.zPos[2]);
        buf.put_u8(self.byLevel);
        buf.put_u16_le(self.wCurHP);
        buf.put_u16_le(self.wCurFP);
        buf.put_u16_le(self.wCurST);
        buf.put_u8(self.byZoneCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byRet: p[0],
            wStartMapIndex: u16::from_le_bytes([p[1], p[2]]),
            zPos: [
                i16::from_le_bytes([p[3], p[4]]),
                i16::from_le_bytes([p[5], p[6]]),
                i16::from_le_bytes([p[7], p[8]]),
            ],
            byLevel: p[9],
            wCurHP: u16::from_le_bytes([p[10], p[11]]),
            wCurFP: u16::from_le_bytes([p[12], p[13]]),
            wCurST: u16::from_le_bytes([p[14], p[15]]),
            byZoneCode: p[16],
        })
    }
}

/// Native: `CCharacter::CalcEffectBit` @ `0x14004F2C0` (RVA `0x4F2C0`).
/// Packs `byEffectCode` (bits 12..15) and `wEffectIndex` (bits 0..11) into a 16-bit effect code.
#[inline]
pub const fn CalcEffectBit(wEffectCode: u16, wEffectIndex: u16) -> u16 {
    (wEffectIndex & 0x0FFF) | (wEffectCode << 12)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn attack_request_codecs_match_exact_native_sizes() {
        let gen = _attack_gen_request_clzo {
            byID: 0,
            wIndex: 12,
            byAttPart: 1,
            wBulletSerial: 0xFFFF,
            wEffBulletSerial: 0xFFFF,
        };
        let f = gen.encode();
        assert_eq!((f.type0, f.type1, f.payload.len()), (5, 1, 8));
        assert_eq!(_attack_gen_request_clzo::decode(&f.payload).ok(), Some(gen));

        let skill = _attack_skill_request_clzo {
            byID: 0,
            wIndex: 7,
            byEffectCode: 0,
            wSkillIndex: 42,
            wBulletSerial: 0xFFFF,
            zAreaPos: [100, -250],
            wConsumeItemSerial: [0xFFFF; 3],
            wEffBulletSerial: 0xFFFF,
        };
        let sf = skill.encode();
        assert_eq!((sf.type0, sf.type1, sf.payload.len()), (5, 2, 20));
        assert_eq!(
            _attack_skill_request_clzo::decode(&sf.payload).ok(),
            Some(skill)
        );

        let force = _attack_force_request_clzo {
            byID: 0,
            wIndex: 9,
            zAreaPos: [50, 75],
            wForceSerial: 15,
            wConsumeItemSerial: [0xFFFF; 3],
            wEffBulletSerial: 0xFFFF,
        };
        let ff = force.encode();
        assert_eq!((ff.type0, ff.type1, ff.payload.len()), (5, 3, 17));
        assert_eq!(
            _attack_force_request_clzo::decode(&ff.payload).ok(),
            Some(force)
        );

        let siege = _attack_siege_request_clzo {
            byID: 0,
            wIndex: 3,
            zAttackPos: [10, 20],
            byAttPart: 2,
            wBulletSerial: 5,
            wEffBulletSerial: 0xFFFF,
        };
        let sgf = siege.encode();
        assert_eq!((sgf.type0, sgf.type1, sgf.payload.len()), (5, 55, 12));
        assert_eq!(
            _attack_siege_request_clzo::decode(&sgf.payload).ok(),
            Some(siege)
        );
    }

    #[test]
    fn attack_result_codecs_match_vanilla415_and_stat_uncap32_sizes() {
        let hit = _attack_dam_list_t_32 {
            byDstID: 0,
            dwDstSerial: 1001,
            dwDamage: 92_500,
            bActive: 1,
            dwActiveDamage: 12_000,
        };

        let gen = _attack_gen_result_zocl {
            byAtterID: 0,
            dwAtterSerial: 500,
            byAttackPart: 0,
            wBulletIndex: 0xFFFF,
            bCritical: true,
            bWPActive: false,
            DamList: vec![hit, hit],
        };
        assert_eq!(
            gen.encode_for_mode(WireMode::Vanilla415).payload.len(),
            11 + 2 * 10
        );
        assert_eq!(
            gen.encode_for_mode(WireMode::StatUncap32).payload.len(),
            11 + 2 * 14
        );

        let skill = _attack_skill_result_zocl {
            byAtterID: 0,
            dwAtterSerial: 500,
            byEffectCode: 0,
            wSkillIndex: 12,
            bySkillLv: 7,
            byAttackPart: 1,
            wBulletIndex: 0xFFFF,
            bCritical: false,
            zAttackPos: [10, -20],
            bWPActive: false,
            DamList: vec![hit],
        };
        assert_eq!(
            skill.encode_for_mode(WireMode::Vanilla415).payload.len(),
            19 + 10
        );
        assert_eq!(
            skill.encode_for_mode(WireMode::StatUncap32).payload.len(),
            19 + 14
        );

        let force = _attack_force_result_zocl {
            byAtterID: 0,
            dwAtterSerial: 500,
            byForceIndex: 4,
            byForceLv: 5,
            zAreaPos: [100, 200],
            byAttackPart: 0,
            bCritical: true,
            bWPActive: false,
            DamList: vec![hit],
        };
        assert_eq!(
            force.encode_for_mode(WireMode::Vanilla415).payload.len(),
            15 + 10
        );
        assert_eq!(
            force.encode_for_mode(WireMode::StatUncap32).payload.len(),
            15 + 14
        );

        let sd = _attack_selfdestruction_result_zocl {
            byAtterID: 0,
            dwAtterSerial: 500,
            byAttackPart: 0,
            wBulletIndex: 0xFFFF,
            bCritical: false,
            DamList: vec![hit],
        };
        assert_eq!(
            sd.encode_for_mode(WireMode::Vanilla415).payload.len(),
            10 + 10
        );
        assert_eq!(
            sd.encode_for_mode(WireMode::StatUncap32).payload.len(),
            10 + 14
        );
    }

    #[test]
    fn force_and_skill_request_codecs_use_native_type0_17() {
        let dst = _CHRID {
            byID: 0,
            wIndex: 1,
            dwSerial: 42,
        };
        let force_req = _force_request_clzo {
            wForceSerial: 7,
            idDst: dst,
            byAttackSerial: 2,
            wConsumeItemSerial: [0xFFFF; 3],
        };
        let ff = force_req.encode();
        assert_eq!((ff.type0, ff.type1, ff.payload.len()), (17, 1, 16));
        assert_eq!(_force_request_clzo::decode(&ff.payload).ok(), Some(force_req));

        let skill_req = _class_skill_request_clzo {
            wSkillIndex: 11,
            idDst: dst,
            byAttackSerial: 3,
            wConsumeItemSerial: [0xFFFF; 3],
        };
        let sf = skill_req.encode(_class_skill_request_clzo::SKILL_TYPE1);
        assert_eq!((sf.type0, sf.type1, sf.payload.len()), (17, 4, 15));
        assert_eq!(&sf.payload[..2], &[11, dst.byID]);
        assert_eq!(
            _class_skill_request_clzo::decode(4, &sf.payload).ok(),
            Some(skill_req)
        );

        let csf = skill_req.encode(_class_skill_request_clzo::CLASS_SKILL_TYPE1);
        assert_eq!((csf.type0, csf.type1, csf.payload.len()), (17, 7, 16));
        assert_eq!(
            _class_skill_request_clzo::decode(7, &csf.payload).ok(),
            Some(skill_req)
        );
    }

    #[test]
    fn sfcont_die_revival_and_hp_packets_match_native_wire_bytes() {
        assert_eq!(CalcEffectBit(1, 0x002A), 0x102A);

        let add = _effect_add_inform_zocl {
            byLv: 7,
            wEffectCode: CalcEffectBit(1, 5),
            wDurSec: 240,
            dwPlayerSerial: 777,
            wszPlayerName: "HealerOne".to_string(),
        };
        let add_f = add.encode();
        assert_eq!((add_f.type0, add_f.type1, add_f.payload.len()), (17, 10, 26));
        assert_eq!(_effect_add_inform_zocl::decode(&add_f.payload).ok(), Some(add));

        let rem = _effect_remove_inform_zocl {
            wEffectCode: CalcEffectBit(1, 5),
            dwPlayerSerial: 777,
        };
        let rem_f = rem.encode();
        assert_eq!((rem_f.type0, rem_f.type1, rem_f.payload.len()), (17, 11, 6));
        assert_eq!(_effect_remove_inform_zocl::decode(&rem_f.payload).ok(), Some(rem));

        let die = _player_die_zocl {
            wIndex: 5,
            dwSerial: 888,
        };
        let die_f = die.encode();
        assert_eq!((die_f.type0, die_f.type1, die_f.payload.len()), (3, 23, 6));
        assert_eq!(_player_die_zocl::decode(&die_f.payload).ok(), Some(die));

        let rev = _player_revival_zocl {
            byRet: 0,
            wStartMapIndex: 1,
            zPos: [100, 20, -50],
            byLevel: 50,
            wCurHP: 5000,
            wCurFP: 1200,
            wCurST: 800,
            byZoneCode: 0,
        };
        let rev_f = rev.encode();
        assert_eq!((rev_f.type0, rev_f.type1, rev_f.payload.len()), (3, 38, 17));
        assert_eq!(_player_revival_zocl::decode(&rev_f.payload).ok(), Some(rev));

        let hp = _alter_hp_inform_zocl { dwHP: 125_000 };
        assert_eq!(hp.encode_for_mode(WireMode::Vanilla415).payload.len(), 2);
        assert_eq!(hp.encode_for_mode(WireMode::StatUncap32).payload.len(), 4);

        let hit = |serial| _attack_dam_list_t_32 {
            byDstID: 0,
            dwDstSerial: serial,
            dwDamage: 85_000,
            bActive: 0,
            dwActiveDamage: 0,
        };
        let siege = _attack_siege_result_zocl {
            byAtterID: 0,
            dwAtterSerial: 1,
            byAttackPart: 0,
            wBulletIndex: 0,
            bCritical: false,
            zTar: [0; 2],
            DamList: vec![hit(500), hit(501)],
        }
        .encode();
        // 10 bytes a target in both modes, where the client reads it.
        assert_eq!(siege.payload.len(), _attack_siege_result_zocl::HEADER_LEN + 2 * 10);
        assert_eq!(siege.payload[25..29], 501u32.to_le_bytes());
    }
}
