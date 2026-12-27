//! Party packets (`CPartyPlayer`, Major `16`), buddies, targets and gestures. The guild packets
//! are in [`crate::guild_wire`].
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`CNetworkEX::ClientLineAnalysis`
//! @ `0x14016EE90`, `ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::frame::RfFrame;
use crate::{ProtocolError, Result, _CLID};

pub const MSG_TYPE_PARTY: u8 = 16;

/// Native max character/guild name length (`17B` null-terminated).
pub const MAX_NAME_LEN: usize = 17;

/// Party loot sharing (`m_byLootShareSystem`, `CPartyPlayer::GetLootAuthor`, `.exe.c:49019`).
pub const LOOT_SHARE_FREE: u8 = 0;
pub const LOOT_SHARE_LEADER: u8 = 1;
pub const LOOT_SHARE_ORDER: u8 = 2;

fn read_u16_le(buf: &[u8], off: usize) -> Result<u16> {
    let b = buf.get(off..off + 2).ok_or(ProtocolError::TruncatedFrame {
        expected: off + 2,
        actual: buf.len(),
    })?;
    Ok(u16::from_le_bytes([b[0], b[1]]))
}

fn read_u32_le(buf: &[u8], off: usize) -> Result<u32> {
    let b = buf.get(off..off + 4).ok_or(ProtocolError::TruncatedFrame {
        expected: off + 4,
        actual: buf.len(),
    })?;
    Ok(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn write_cstr(out: &mut Vec<u8>, s: &str, fixed_len: usize) {
    let bytes = s.as_bytes();
    let copy_len = bytes.len().min(fixed_len.saturating_sub(1));
    out.extend_from_slice(&bytes[..copy_len]);
    for _ in copy_len..fixed_len {
        out.push(0);
    }
}

// ============================================================================
// 1. Party Wire Codecs (Major `16`)
// ============================================================================

/// C→S `[16, 1]` `CNetworkEX::PartyJoinInvitation` (`0x140162A90`, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_invitation_clzo {
    pub wDstIndex: u16,
}

impl _party_join_invitation_clzo {
    pub const WIRE_SIZE: usize = 2;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            wDstIndex: read_u16_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 1, self.wDstIndex.to_le_bytes().to_vec())
    }
}

/// S→C `[16, 2]` party invitation, sent to the invited player (`6B`, `.exe.c:105335`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_invitation_question_zocl {
    pub idBoss: _CLID,
}

impl _party_join_invitation_question_zocl {
    pub const WIRE_SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 2, clid_bytes(self.idBoss))
    }
}

/// S→C `[16, 5]` somebody asks to join, sent to the leader (`6B`, `.exe.c:105432`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_application_question_zocl {
    pub idApplicant: _CLID,
}

impl _party_join_application_question_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 5, clid_bytes(self.idApplicant))
    }
}

/// S→C `[16, 66]` the level gap is too big (`1B` dummy, `.exe.c:105452`).
pub fn party_join_fail_level_inform() -> RfFrame {
    RfFrame::new(MSG_TYPE_PARTY, 66, vec![0u8])
}

/// S→C `[16, 32]` answer to an invitation by name (`1B`, `.exe.c:110332`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _away_party_invitation_result_zocl {
    pub byRetCode: u8,
}

impl _away_party_invitation_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 32, vec![self.byRetCode])
    }
}

/// S→C `[16, 33]` invitation by name, sent to the invited player (`23B`, `.exe.c:110357`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _away_party_join_invitation_question_zocl {
    pub idBoss: _CLID,
    pub wszCharName: String,
}

impl _away_party_join_invitation_question_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = clid_bytes(self.idBoss);
        write_cstr(&mut out, &self.wszCharName, MAX_NAME_LEN);
        RfFrame::new(MSG_TYPE_PARTY, 33, out)
    }
}

fn clid_bytes(id: _CLID) -> Vec<u8> {
    let mut out = Vec::with_capacity(6);
    out.extend_from_slice(&id.wIndex.to_le_bytes());
    out.extend_from_slice(&id.dwSerial.to_le_bytes());
    out
}

/// C→S `[16, 3]` `CNetworkEX::PartyJoinInvitationAnswer` (`0x140162BB0`, `6B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_invitation_answer_clzo {
    pub idBoss: _CLID,
}

impl _party_join_invitation_answer_clzo {
    pub const WIRE_SIZE: usize = 6;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            idBoss: _CLID {
                wIndex: read_u16_le(buf, 0)?,
                dwSerial: read_u32_le(buf, 2)?,
            },
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.idBoss.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idBoss.dwSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_PARTY, 3, out)
    }
}

/// Flattened nested struct `_party_join_joiner_result_zocl::_list` (`.h:30098`, `23B`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _party_join_joiner_result_zocl_list {
    pub dwSerial: u32,
    pub wszAvatorName: String,
    pub wIndex: u16,
}

/// S→C `[16, 7]` `_party_join_joiner_result_zocl` (supports stock 8 or Synaptix 12 members).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _party_join_joiner_result_zocl {
    pub byLootShareMode: u8,
    pub List: Vec<_party_join_joiner_result_zocl_list>,
}

impl _party_join_joiner_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let count = self.List.len().min(12);
        let mut out = Vec::with_capacity(2 + count * 23);
        out.push(self.byLootShareMode);
        out.push(count as u8);
        for item in self.List.iter().take(count) {
            out.extend_from_slice(&item.dwSerial.to_le_bytes());
            write_cstr(&mut out, &item.wszAvatorName, MAX_NAME_LEN);
            out.extend_from_slice(&item.wIndex.to_le_bytes());
        }
        RfFrame::new(MSG_TYPE_PARTY, 7, out)
    }
}

/// S→C `[16, 8]` `_party_join_member_result_zocl` (`.h:107073`, `24B`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _party_join_member_result_zocl {
    pub dwJoinerSerial: u32,
    pub wszJoinerName: String,
    pub byLootShareMode: u8,
    pub wIndex: u16,
}

impl _party_join_member_result_zocl {
    pub const WIRE_SIZE: usize = 24;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.dwJoinerSerial.to_le_bytes());
        write_cstr(&mut out, &self.wszJoinerName, MAX_NAME_LEN);
        out.push(self.byLootShareMode);
        out.extend_from_slice(&self.wIndex.to_le_bytes());
        RfFrame::new(MSG_TYPE_PARTY, 8, out)
    }
}

/// S→C `[16, 10]` party leave self result (`5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_leave_self_result_zocl {
    pub dwExiterSerial: u32,
    pub bWorldExit: bool,
}

impl _party_leave_self_result_zocl {
    pub const WIRE_SIZE: usize = 5;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.dwExiterSerial.to_le_bytes());
        out.push(u8::from(self.bWorldExit));
        RfFrame::new(MSG_TYPE_PARTY, 10, out)
    }
}

/// C→S `[16, 11]` `CNetworkEX::PartyLeaveCompulsionRequest` (`0x140162F20`, `4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_leave_compulsion_request_clzo {
    pub dwExiterSerial: u32,
}

impl _party_leave_compulsion_request_clzo {
    pub const WIRE_SIZE: usize = 4;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwExiterSerial: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 11, self.dwExiterSerial.to_le_bytes().to_vec())
    }
}

/// S→C `[16, 12]` party kick result (`4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_leave_compulsion_result_zocl {
    pub dwExiterSerial: u32,
}

impl _party_leave_compulsion_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 12, self.dwExiterSerial.to_le_bytes().to_vec())
    }
}

/// S→C `[16, 14]` party disband result (`1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_disjoint_result_zocl {
    pub bySuccess: u8,
}

impl _party_disjoint_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 14, vec![self.bySuccess])
    }
}

/// C→S `[16, 15]` `CNetworkEX::PartySuccessionRequest` (`0x140163070`, `4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_succession_request_clzo {
    pub dwSuccessorSerial: u32,
}

impl _party_succession_request_clzo {
    pub const WIRE_SIZE: usize = 4;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwSuccessorSerial: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            MSG_TYPE_PARTY,
            15,
            self.dwSuccessorSerial.to_le_bytes().to_vec(),
        )
    }
}

/// S→C `[16, 16]` party leader succession broadcast (`4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_succession_result_zocl {
    pub dwSuccessorSerial: u32,
}

impl _party_succession_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            MSG_TYPE_PARTY,
            16,
            self.dwSuccessorSerial.to_le_bytes().to_vec(),
        )
    }
}

/// C→S `[16, 17]` `CNetworkEX::PartyLockRequest` (`0x140163120`, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_lock_request_clzo {
    pub bLock: bool,
}

impl _party_lock_request_clzo {
    pub const WIRE_SIZE: usize = 1;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        let b = *buf.first().ok_or(ProtocolError::TruncatedFrame {
            expected: 1,
            actual: buf.len(),
        })?;
        Ok(Self { bLock: b != 0 })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 17, vec![u8::from(self.bLock)])
    }
}

/// S→C `[16, 18]` party lock result (`1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_lock_result_zocl {
    /// 0 open, 1 locked, `0xFF` refused.
    pub byLock: u8,
}

impl _party_lock_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 18, vec![self.byLock])
    }
}

/// S→C `[16, 19]` everything about one party member (`17B` + 3 for each effect, `.exe.c:105571`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _party_member_info_upd_zocl {
    pub dwMemSerial: u32,
    /// Rates run from 0 to 10000.
    pub wHPRate: u16,
    pub wFPRate: u16,
    pub wSPRate: u16,
    pub byLv: u8,
    pub byMapCode: u8,
    /// x and z.
    pub zPos: [i16; 2],
    /// `(wEffectCode, byEffectLv)`, at most 16.
    pub Effect: Vec<(u16, u8)>,
}

impl _party_member_info_upd_zocl {
    pub const HEAD_SIZE: usize = 17;

    pub fn encode(&self) -> RfFrame {
        let count = self.Effect.len().min(16);
        let mut out = Vec::with_capacity(Self::HEAD_SIZE + count * 3);
        out.extend_from_slice(&self.dwMemSerial.to_le_bytes());
        out.extend_from_slice(&self.wHPRate.to_le_bytes());
        out.extend_from_slice(&self.wFPRate.to_le_bytes());
        out.extend_from_slice(&self.wSPRate.to_le_bytes());
        out.push(self.byLv);
        out.push(self.byMapCode);
        for c in self.zPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        out.push(count as u8);
        for (code, lv) in self.Effect.iter().take(count) {
            out.extend_from_slice(&code.to_le_bytes());
            out.push(*lv);
        }
        RfFrame::new(MSG_TYPE_PARTY, 19, out)
    }
}

/// S→C small updates about one party member (`.exe.c:105689-105955`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum _party_member_upd {
    /// `[16, 20]`, 6B.
    HpRate(u16),
    /// `[16, 21]`, 6B.
    FpRate(u16),
    /// `[16, 22]`, 6B.
    SpRate(u16),
    /// `[16, 23]`, 5B.
    Lv(u8),
    /// `[16, 24]`, 9B: map code, x and z.
    Pos(u8, [i16; 2]),
    /// `[16, 26]`, 8B: `byAlterCode` 0 = added, 1 = removed, effect code, level.
    Effect(u8, u16, u8),
}

impl _party_member_upd {
    pub fn encode(&self, dwMemSerial: u32) -> RfFrame {
        let mut out = dwMemSerial.to_le_bytes().to_vec();
        let minor = match *self {
            Self::HpRate(v) => {
                out.extend_from_slice(&v.to_le_bytes());
                20
            }
            Self::FpRate(v) => {
                out.extend_from_slice(&v.to_le_bytes());
                21
            }
            Self::SpRate(v) => {
                out.extend_from_slice(&v.to_le_bytes());
                22
            }
            Self::Lv(v) => {
                out.push(v);
                23
            }
            Self::Pos(map, pos) => {
                out.push(map);
                for c in pos {
                    out.extend_from_slice(&c.to_le_bytes());
                }
                24
            }
            Self::Effect(alter, code, lv) => {
                out.push(alter);
                out.extend_from_slice(&code.to_le_bytes());
                out.push(lv);
                26
            }
        };
        RfFrame::new(MSG_TYPE_PARTY, minor, out)
    }
}

/// C→S `[16, 28]` `CNetworkEX::AlterPartyLootShareRequest` (`1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _alter_party_loot_share_request_clzo {
    pub byLootShareMode: u8,
}

impl _alter_party_loot_share_request_clzo {
    pub const WIRE_SIZE: usize = 1;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        let b = *buf.first().ok_or(ProtocolError::TruncatedFrame {
            expected: 1,
            actual: buf.len(),
        })?;
        Ok(Self { byLootShareMode: b })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 28, vec![self.byLootShareMode])
    }
}

/// S→C `[16, 29]` party loot share change result (`2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _alter_party_loot_share_result_zocl {
    pub byLootShareMode: u8,
}

impl _alter_party_loot_share_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 29, vec![self.byLootShareMode])
    }
}

// ============================================================================
// Milestone S4 Social, Party, Buddy, Guild, Gesture & Group Target Wire Codecs
// ============================================================================

/// C→S `[16, 4]` `PartyJoinApplication` (2B: `u16 wBossIndex`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_application_clzo {
    pub wBossIndex: u16,
}
impl _party_join_application_clzo {
    pub const WIRE_SIZE: usize = 2;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            wBossIndex: read_u16_le(buf, 0)?,
        })
    }
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_PARTY, 4, self.wBossIndex.to_le_bytes().to_vec())
    }
}

/// C→S `[16, 6]` `PartyJoinApplicatiohAnswer` (6B: `_CLID idApplicant`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_join_application_answer_clzo {
    pub idApplicant: _CLID,
}
impl _party_join_application_answer_clzo {
    pub const WIRE_SIZE: usize = 6;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            idApplicant: _CLID {
                wIndex: read_u16_le(buf, 0)?,
                dwSerial: read_u32_le(buf, 2)?,
            },
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.extend_from_slice(&self.idApplicant.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idApplicant.dwSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_PARTY, 6, out)
    }
}

/// C→S `[16, 31]` `AwayPartyInvitation` (17B: `char wszCharName[17]`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _away_party_invitation_request_clzo {
    pub wszCharName: String,
}
impl _away_party_invitation_request_clzo {
    pub const WIRE_SIZE: usize = 17;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: buf.len(),
            });
        }
        let end = buf[..17].iter().position(|&b| b == 0).unwrap_or(17);
        Ok(Self {
            wszCharName: String::from_utf8_lossy(&buf[..end]).into_owned(),
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![0u8; 17];
        let b = self.wszCharName.as_bytes();
        let n = b.len().min(16);
        out[..n].copy_from_slice(&b[..n]);
        RfFrame::new(MSG_TYPE_PARTY, 31, out)
    }
}

/// C→S `[16, 34]` `AwayPartyInvitationAnswer` (7B: `u8 byRetCode`, `_CLID idBoss`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _away_party_join_invitation_answer_clzo {
    pub byRetCode: u8,
    pub idBoss: _CLID,
}
impl _away_party_join_invitation_answer_clzo {
    pub const WIRE_SIZE: usize = 7;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: buf.len(),
            });
        }
        Ok(Self {
            byRetCode: buf[0],
            idBoss: _CLID {
                wIndex: read_u16_le(buf, 1)?,
                dwSerial: read_u32_le(buf, 3)?,
            },
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.idBoss.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idBoss.dwSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_PARTY, 34, out)
    }
}

/// C→S `[31, 8]` `BuddyAddRequest` (23B: `u16 wDstIndex`, `u32 dwDstSerial`, `char wszDstName[17]`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _buddy_add_request_clzo {
    pub wDstIndex: u16,
    pub dwDstSerial: u32,
    pub wszDstName: String,
}
impl _buddy_add_request_clzo {
    pub const WIRE_SIZE: usize = 23;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: buf.len(),
            });
        }
        let end = buf[6..23].iter().position(|&b| b == 0).unwrap_or(17);
        Ok(Self {
            wDstIndex: read_u16_le(buf, 0)?,
            dwDstSerial: read_u32_le(buf, 2)?,
            wszDstName: String::from_utf8_lossy(&buf[6..6 + end]).into_owned(),
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![0u8; 23];
        out[0..2].copy_from_slice(&self.wDstIndex.to_le_bytes());
        out[2..6].copy_from_slice(&self.dwDstSerial.to_le_bytes());
        let b = self.wszDstName.as_bytes();
        let n = b.len().min(16);
        out[6..6 + n].copy_from_slice(&b[..n]);
        RfFrame::new(31, 8, out)
    }
}

/// C→S `[31, 12]` `BuddyAddAnswer` (7B: `bool bAccept`, `u16 wAskerIndex`, `u32 dwAskerSerial`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _buddy_add_answer_clzo {
    pub bAccept: bool,
    pub wAskerIndex: u16,
    pub dwAskerSerial: u32,
}
impl _buddy_add_answer_clzo {
    pub const WIRE_SIZE: usize = 7;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: buf.len(),
            });
        }
        Ok(Self {
            bAccept: buf[0] != 0,
            wAskerIndex: read_u16_le(buf, 1)?,
            dwAskerSerial: read_u32_le(buf, 3)?,
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        out.push(u8::from(self.bAccept));
        out.extend_from_slice(&self.wAskerIndex.to_le_bytes());
        out.extend_from_slice(&self.dwAskerSerial.to_le_bytes());
        RfFrame::new(31, 12, out)
    }
}

/// C→S `[31, 15]` `BuddyDelRequest` (4B: `u32 dwSerial`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _buddy_del_request_clzo {
    pub dwSerial: u32,
}
impl _buddy_del_request_clzo {
    pub const WIRE_SIZE: usize = 4;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwSerial: read_u32_le(buf, 0)?,
        })
    }
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(31, 15, self.dwSerial.to_le_bytes().to_vec())
    }
}

/// S→C `[31, 1]` buddy came online (`6B`) and `[31, 5]` buddy moved (`6B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _buddy_pos_inform_zocl {
    pub dwSerial: u32,
    pub byMapIndex: u8,
    pub byPositionCode: u8,
}

impl _buddy_pos_inform_zocl {
    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut out = self.dwSerial.to_le_bytes().to_vec();
        out.push(self.byMapIndex);
        out.push(self.byPositionCode);
        RfFrame::new(31, minor, out)
    }
}

/// S→C `[31, 2]` buddy went offline (`4B`, `.exe.c:109141`).
pub fn buddy_logoff_inform(dwSerial: u32) -> RfFrame {
    RfFrame::new(31, 2, dwSerial.to_le_bytes().to_vec())
}

/// S→C `[31, 10]` the request was refused (`18B`, `.exe.c:109190`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _buddy_add_fail_zocl {
    pub byRetCode: u8,
    pub wszDstName: String,
}

impl _buddy_add_fail_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byRetCode];
        write_cstr(&mut out, &self.wszDstName, MAX_NAME_LEN);
        RfFrame::new(31, 10, out)
    }
}

/// S→C `[31, 11]` somebody wants to be your buddy (`23B`, `.exe.c:109168`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _buddy_add_ask_zocl {
    pub idAsker: _CLID,
    pub wszAskerName: String,
}

impl _buddy_add_ask_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = clid_bytes(self.idAsker);
        write_cstr(&mut out, &self.wszAskerName, MAX_NAME_LEN);
        RfFrame::new(31, 11, out)
    }
}

/// S→C `[31, 13]` the answer, sent to both sides (`29B`, `.exe.c:109227`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _buddy_add_result_zocl {
    pub byRetCode: u8,
    pub bAccept: bool,
    pub dwAskerSerial: u32,
    pub idAdder: _CLID,
    pub wszAdderName: String,
}

impl _buddy_add_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byRetCode, u8::from(self.bAccept)];
        out.extend_from_slice(&self.dwAskerSerial.to_le_bytes());
        out.extend_from_slice(&clid_bytes(self.idAdder));
        write_cstr(&mut out, &self.wszAdderName, MAX_NAME_LEN);
        RfFrame::new(31, 13, out)
    }
}

/// S→C `[31, 16]` buddy removed (`5B`, `.exe.c:109249`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _buddy_del_result_zocl {
    pub byRetCode: u8,
    pub dwSerial: u32,
}

impl _buddy_del_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byRetCode];
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        RfFrame::new(31, 16, out)
    }
}

/// C→S `[13, 22]` `GustureRequest` (1B: `u8 byGestureType`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _gesture_request_clzo {
    pub byGestureType: u8,
}
impl _gesture_request_clzo {
    pub const WIRE_SIZE: usize = 1;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        let g = *buf.first().ok_or(ProtocolError::TruncatedFrame {
            expected: 1,
            actual: 0,
        })?;
        Ok(Self { byGestureType: g })
    }
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(13, 22, vec![self.byGestureType])
    }
}

/// C→S `[13, 106]` `SetGroupTargetObjectRequest` (8B: `byGroupType`, `byID`, `wIndex`, `dwSerial`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _set_group_target_object_request_clzo {
    pub byGroupType: u8,
    pub byID: u8,
    pub wIndex: u16,
    pub dwSerial: u32,
}
impl _set_group_target_object_request_clzo {
    pub const WIRE_SIZE: usize = 8;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < 8 {
            return Err(ProtocolError::TruncatedFrame {
                expected: 8,
                actual: buf.len(),
            });
        }
        Ok(Self {
            byGroupType: buf[0],
            byID: buf[1],
            wIndex: read_u16_le(buf, 2)?,
            dwSerial: read_u32_le(buf, 4)?,
        })
    }
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(8);
        out.push(self.byGroupType);
        out.push(self.byID);
        out.extend_from_slice(&self.wIndex.to_le_bytes());
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        RfFrame::new(13, 106, out)
    }
}

/// S→C `[13, 107]` (`20B`, `.exe.c:109530`). With an error only `byRetCode` counts.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _set_group_target_object_result_zocl {
    pub byRetCode: u8,
    /// 0 party, 1 guild, 2 race.
    pub byGroupType: u8,
    pub byMapCode: u8,
    pub byID: u8,
    pub dwSerial: u32,
    pub fPos: [f32; 3],
}
impl _set_group_target_object_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byRetCode, self.byGroupType, self.byMapCode, self.byID];
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        for c in self.fPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        RfFrame::new(13, 107, out)
    }
}

/// C→S `[13, 108]` `ReleaseGroupTargetObjectRequest` (1B: `u8 byGroupType`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _release_group_target_object_request_clzo {
    pub byGroupType: u8,
}
impl _release_group_target_object_request_clzo {
    pub const WIRE_SIZE: usize = 1;
    pub fn decode(buf: &[u8]) -> Result<Self> {
        let g = *buf.first().ok_or(ProtocolError::TruncatedFrame {
            expected: 1,
            actual: 0,
        })?;
        Ok(Self { byGroupType: g })
    }
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(13, 108, vec![self.byGroupType])
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn party_wire_codecs_exact_sizes_and_roundtrip() {
        let inv = _party_join_invitation_clzo { wDstIndex: 42 };
        let frame = inv.encode();
        assert_eq!([frame.type0, frame.type1], [16, 1]);
        assert_eq!(frame.payload.len(), 2);
        assert_eq!(_party_join_invitation_clzo::decode(&frame.payload).unwrap(), inv);

        let ans = _party_join_invitation_answer_clzo {
            idBoss: _CLID {
                wIndex: 7,
                dwSerial: 9001,
            },
        };
        let a_frame = ans.encode();
        assert_eq!([a_frame.type0, a_frame.type1], [16, 3]);
        assert_eq!(a_frame.payload.len(), 6);
        assert_eq!(
            _party_join_invitation_answer_clzo::decode(&a_frame.payload).unwrap(),
            ans
        );

        let upd = _party_member_info_upd_zocl {
            dwMemSerial: 123,
            wHPRate: 10_000,
            wFPRate: 400,
            wSPRate: 300,
            byLv: 50,
            byMapCode: 1,
            zPos: [10, -30],
            Effect: vec![(7, 2)],
        };
        let u_frame = upd.encode();
        assert_eq!([u_frame.type0, u_frame.type1], [16, 19]);
        assert_eq!(u_frame.payload.len(), _party_member_info_upd_zocl::HEAD_SIZE + 3);
    }
}
