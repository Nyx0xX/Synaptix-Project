//! Milestone 6 (`M6`) Monster lifecycle, movement, state, target, attack, and Pit Boss
//! announcement wire codecs (`[3, 16]`, `[3, 24]`, `[4, 5]`, `[4, 11]`, `[4, 22]`,
//! `[11, 151..=153]`, `[5, 7]`, `[2, 14]`).
//!
//! Every `#pragma pack(1)` layout and byte size is verified 1:1 against
//! `ZoneServer_Regular_1_0_x64 (Default).exe.h` / `.c` (`ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::chat_wire::_trans_gm_msg_inform_zocl;
use crate::combat_wire::_attack_gen_result_zocl;
use crate::frame::RfFrame;
use crate::stat_uncap::_attack_dam_list_t_32;
use crate::{check_exact_len, ProtocolError, WireMode};

/// Object ID kind for `CMonster` (`obj_id_monster = 1` in native `CGameObject::m_ObjID.m_byID`).
pub const OBJ_ID_MONSTER: u8 = 1;

/// Object ID kind for `CMerchant` / NPC (`obj_id_npc = 2` in native `CGameObject::m_ObjID.m_byID`).
pub const OBJ_ID_NPC: u8 = 2;

/// Destroy reason code: monster killed in combat (`CMonster::SendMsg_Destroy` @ `0x1400F8760`).
pub const MONSTER_DESTROY_DIE: u8 = 0;

/// Destroy reason code: monster despawned / reset (`CMonster::SendMsg_Destroy` @ `0x1400F8760`).
pub const MONSTER_DESTROY_RESPAWN: u8 = 1;

/// Native: `struct _monster_create_zocl` (`[3, 16]` S→C, `17B`, `CMonster::SendMsg_Create` @ `0x1400F8110`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_create_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub bYAngle: u8,
    pub wStateInfo: u16,
}

impl _monster_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 16;
    pub const PAYLOAD_LEN: usize = 17;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for c in self.zPos {
            buf.put_i16_le(c);
        }
        buf.put_u8(self.bYAngle);
        buf.put_u16_le(self.wStateInfo);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wRecIndex: u16::from_le_bytes([p[0], p[1]]),
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            zPos: [
                i16::from_le_bytes([p[8], p[9]]),
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
            ],
            bYAngle: p[14],
            wStateInfo: u16::from_le_bytes([p[15], p[16]]),
        })
    }
}

/// Native: `struct _monster_destroy_zocl` (`[3, 24]` S→C, `7B`, `CMonster::SendMsg_Destroy` @ `0x1400F8760`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub byDestroyCode: u8,
}

impl _monster_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 24;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            dwSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            byDestroyCode: p[6],
        })
    }
}

/// Native: `struct _monster_move_zocl` (`[4, 5]` S→C, `14B`, `CMonster::SendMsg_Move` @ `0x1400F8800`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_move_zocl {
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub zTar: [i16; 2],
}

impl _monster_move_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 5;
    pub const PAYLOAD_LEN: usize = 14;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        for c in self.zCur {
            buf.put_i16_le(c);
        }
        buf.put_i16_le(self.zTar[0]);
        buf.put_i16_le(self.zTar[1]);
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
        })
    }
}

/// Native: `struct _monster_fixpositon_zocl` (`[4, 11]` S→C, `19B`, `CMonster::SendMsg_FixPosition` @ `0x1400F8220`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wLastEffectCode: u16,
    pub zCur: [i16; 3],
    pub bYAngle: u8,
    pub wStateInfo: u16,
}

impl _monster_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 11;
    pub const PAYLOAD_LEN: usize = 19;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wLastEffectCode);
        for c in self.zCur {
            buf.put_i16_le(c);
        }
        buf.put_u8(self.bYAngle);
        buf.put_u16_le(self.wStateInfo);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wRecIndex: u16::from_le_bytes([p[0], p[1]]),
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            wLastEffectCode: u16::from_le_bytes([p[8], p[9]]),
            zCur: [
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
                i16::from_le_bytes([p[14], p[15]]),
            ],
            bYAngle: p[16],
            wStateInfo: u16::from_le_bytes([p[17], p[18]]),
        })
    }
}

/// Native: `struct _monster_real_move_zocl` (`[4, 22]` S→C, `22B`, `CMonster::SendMsg_RealMovePoint` @ `0x1400F8350`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_real_move_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wLastEffectCode: u16,
    pub zCur: [i16; 3],
    pub zTar: [i16; 2],
    pub wStateInfo: u16,
}

impl _monster_real_move_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 22;
    pub const PAYLOAD_LEN: usize = 22;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wLastEffectCode);
        for c in self.zCur {
            buf.put_i16_le(c);
        }
        buf.put_i16_le(self.zTar[0]);
        buf.put_i16_le(self.zTar[1]);
        buf.put_u16_le(self.wStateInfo);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wRecIndex: u16::from_le_bytes([p[0], p[1]]),
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            wLastEffectCode: u16::from_le_bytes([p[8], p[9]]),
            zCur: [
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
                i16::from_le_bytes([p[14], p[15]]),
            ],
            zTar: [
                i16::from_le_bytes([p[16], p[17]]),
                i16::from_le_bytes([p[18], p[19]]),
            ],
            wStateInfo: u16::from_le_bytes([p[20], p[21]]),
        })
    }
}

/// Native: `struct _monster_change_state_zocl` (`[11, 151]` S→C, `6B`, `CMonster::SendMsg_Change_MonsterState` @ `0x1400F8490`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_change_state_zocl {
    pub dwSerial: u32,
    pub wMonsterState: u16,
}

impl _monster_change_state_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 151; // -105i8 as u8
    pub const PAYLOAD_LEN: usize = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wMonsterState);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            wMonsterState: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

/// Native: `struct _monster_change_rotate_zocl` (`[11, 152]` S→C, `5B`, `CMonster::SendMsg_Change_MonsterRotate` @ `0x1400F8520`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_change_rotate_zocl {
    pub dwSerial: u32,
    pub byAngle: u8,
}

impl _monster_change_rotate_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 152; // -104i8 as u8
    pub const PAYLOAD_LEN: usize = 5;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byAngle);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            byAngle: p[4],
        })
    }
}

/// Native: `struct _monster_change_target_player_zocl` (`[11, 153]` S→C, `8B`, `CMonster::SendMsg_Change_MonsterTarget` @ `0x1400F85B0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _monster_change_target_player_zocl {
    pub dwSerial: u32,
    pub dwTargetSerial: u32,
}

impl _monster_change_target_player_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 153; // -103i8 as u8
    pub const PAYLOAD_LEN: usize = 8;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwSerial);
        buf.put_u32_le(self.dwTargetSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            dwTargetSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
        })
    }
}

/// Builds a `[5, 7]` `_attack_gen_result_zocl` frame emitted by `CMonster::SendMsg_Attack_Gen`
/// (`0x1400FC2E0`), supporting both `WireMode::Vanilla415` (`16-bit`) and `WireMode::StatUncap32` (`32-bit`).
pub fn build_monster_attack_gen_frame(
    monster_serial: u32,
    attack_part: u8,
    critical: bool,
    targets: Vec<_attack_dam_list_t_32>,
    wire_mode: WireMode,
) -> RfFrame {
    _attack_gen_result_zocl {
        byAtterID: OBJ_ID_MONSTER,
        dwAtterSerial: monster_serial,
        byAttackPart: attack_part,
        wBulletIndex: 0xFFFF,
        bCritical: critical,
        bWPActive: false,
        DamList: targets,
    }
    .encode_for_mode(wire_mode)
}

/// Builds a world-wide Pit Boss spawn/despawn/kill announcement frame using native `[2, 14]`
/// `_trans_gm_msg_inform_zocl` (`CMainThread::pc_AllUserGMNoticeInform` @ `0x14018AB50`).
pub fn build_pit_boss_announce_frame(message: impl Into<String>) -> RfFrame {
    _trans_gm_msg_inform_zocl {
        wszChatData: message.into(),
    }
    .encode()
}

/// Native: `struct _npc_create_zocl` (`[3, 17]` S→C, `14B`, `CMerchant::SendMsg_Create` @ `0x1400EAA00`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _npc_create_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
}

impl _npc_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 17;
    pub const PAYLOAD_LEN: usize = 14;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for c in self.zPos {
            buf.put_i16_le(c);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wRecIndex: u16::from_le_bytes([p[0], p[1]]),
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            zPos: [
                i16::from_le_bytes([p[8], p[9]]),
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
            ],
        })
    }
}

/// Native: `struct _npc_fixpositon_zocl` (`[4, 12]` S→C, `16B`, `CMerchant::SendMsg_FixPosition` @ `0x1400EB0A0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _npc_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wLastEffectCode: u16,
    pub zCur: [i16; 3],
}

impl _npc_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 12;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wLastEffectCode);
        for c in self.zCur {
            buf.put_i16_le(c);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wRecIndex: u16::from_le_bytes([p[0], p[1]]),
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            wLastEffectCode: u16::from_le_bytes([p[8], p[9]]),
            zCur: [
                i16::from_le_bytes([p[10], p[11]]),
                i16::from_le_bytes([p[12], p[13]]),
                i16::from_le_bytes([p[14], p[15]]),
            ],
        })
    }
}

/// Native: `struct _npc_destroy_zocl` (`[3, 25]` S→C, `6B`, `CMerchant::SendMsg_Destroy` @ `0x1400EAAF0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _npc_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _npc_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 25;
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn npc_lifecycle_and_fix_position_codecs_exact_lengths_roundtrip() {
        let create = _npc_create_zocl {
            wRecIndex: 12,
            wIndex: 5,
            dwSerial: 0x0200_0005,
            zPos: [320, 45, -180],
        };
        let cf = create.encode();
        assert_eq!((cf.type0, cf.type1, cf.payload.len()), (3, 17, 14));
        assert_eq!(_npc_create_zocl::decode(&cf.payload).unwrap(), create);

        let fix = _npc_fixpositon_zocl {
            wRecIndex: 12,
            wIndex: 5,
            dwSerial: 0x0200_0005,
            wLastEffectCode: 0xFFFF,
            zCur: [320, 45, -180],
        };
        let ff = fix.encode();
        assert_eq!((ff.type0, ff.type1, ff.payload.len()), (4, 12, 16));
        assert_eq!(_npc_fixpositon_zocl::decode(&ff.payload).unwrap(), fix);

        let destroy = _npc_destroy_zocl {
            wIndex: 5,
            dwSerial: 0x0200_0005,
        };
        let df = destroy.encode();
        assert_eq!((df.type0, df.type1, df.payload.len()), (3, 25, 6));
        assert_eq!(_npc_destroy_zocl::decode(&df.payload).unwrap(), destroy);
    }

    #[test]
    fn monster_lifecycle_and_move_codecs_exact_lengths_roundtrip() {
        let create = _monster_create_zocl {
            wRecIndex: 42,
            wIndex: 1200,
            dwSerial: 0x0100_0042,
            zPos: [100, 12, -250],
            bYAngle: 128,
            wStateInfo: 0x0003,
        };
        let cf = create.encode();
        assert_eq!((cf.type0, cf.type1, cf.payload.len()), (3, 16, 17));
        assert_eq!(_monster_create_zocl::decode(&cf.payload).unwrap(), create);

        let destroy = _monster_destroy_zocl {
            wIndex: 1200,
            dwSerial: 0x0100_0042,
            byDestroyCode: MONSTER_DESTROY_DIE,
        };
        let df = destroy.encode();
        assert_eq!((df.type0, df.type1, df.payload.len()), (3, 24, 7));
        assert_eq!(_monster_destroy_zocl::decode(&df.payload).unwrap(), destroy);

        let mv = _monster_move_zocl {
            dwSerial: 0x0100_0042,
            zCur: [100, 12, -250],
            zTar: [150, -200],
        };
        let mf = mv.encode();
        assert_eq!((mf.type0, mf.type1, mf.payload.len()), (4, 5, 14));
        assert_eq!(_monster_move_zocl::decode(&mf.payload).unwrap(), mv);

        let fix = _monster_fixpositon_zocl {
            wRecIndex: 42,
            wIndex: 1200,
            dwSerial: 0x0100_0042,
            wLastEffectCode: 0xFFFF,
            zCur: [100, 12, -250],
            bYAngle: 64,
            wStateInfo: 1,
        };
        let ff = fix.encode();
        assert_eq!((ff.type0, ff.type1, ff.payload.len()), (4, 11, 19));
        assert_eq!(_monster_fixpositon_zocl::decode(&ff.payload).unwrap(), fix);

        let rmove = _monster_real_move_zocl {
            wRecIndex: 42,
            wIndex: 1200,
            dwSerial: 0x0100_0042,
            wLastEffectCode: 0xFFFF,
            zCur: [100, 12, -250],
            zTar: [150, -200],
            wStateInfo: 2,
        };
        let rmf = rmove.encode();
        assert_eq!((rmf.type0, rmf.type1, rmf.payload.len()), (4, 22, 22));
        assert_eq!(_monster_real_move_zocl::decode(&rmf.payload).unwrap(), rmove);
    }

    #[test]
    fn monster_state_rotate_target_and_attack_modes_roundtrip() {
        let st = _monster_change_state_zocl {
            dwSerial: 99,
            wMonsterState: 0x0102,
        };
        let stf = st.encode();
        assert_eq!((stf.type0, stf.type1, stf.payload.len()), (11, 151, 6));
        assert_eq!(_monster_change_state_zocl::decode(&stf.payload).unwrap(), st);

        let rot = _monster_change_rotate_zocl {
            dwSerial: 99,
            byAngle: 200,
        };
        let rotf = rot.encode();
        assert_eq!((rotf.type0, rotf.type1, rotf.payload.len()), (11, 152, 5));
        assert_eq!(
            _monster_change_rotate_zocl::decode(&rotf.payload).unwrap(),
            rot
        );

        let tgt = _monster_change_target_player_zocl {
            dwSerial: 99,
            dwTargetSerial: 5001,
        };
        let tgtf = tgt.encode();
        assert_eq!((tgtf.type0, tgtf.type1, tgtf.payload.len()), (11, 153, 8));
        assert_eq!(
            _monster_change_target_player_zocl::decode(&tgtf.payload).unwrap(),
            tgt
        );

        let targets = vec![_attack_dam_list_t_32 {
            byDstID: 0,
            dwDstSerial: 5001,
            dwDamage: 120_000,
            bActive: 0,
            dwActiveDamage: 0,
        }];
        let vanilla = build_monster_attack_gen_frame(99, 0, true, targets.clone(), WireMode::Vanilla415);
        let uncap = build_monster_attack_gen_frame(99, 0, true, targets, WireMode::StatUncap32);
        assert_eq!((vanilla.type0, vanilla.type1), (5, 7));
        assert_eq!((uncap.type0, uncap.type1), (5, 7));
        assert!(uncap.payload.len() > vanilla.payload.len());

        let notice = build_pit_boss_announce_frame("[Pit Boss] Belphegor has spawned!");
        assert_eq!((notice.type0, notice.type1), (2, 14));
    }
}
