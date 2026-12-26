//! Milestone S5 World & Special Routes wire codecs (RF Online AoP 4.15, RE-verified against
//! `ZoneServer_Regular_1_0_x64 (Default).exe.{c,h}`):
//! - Return Gate (`[8, 9]` / `[8, 10]`)
//! - Force / Animus Inventory Swap (`[13, 2..=5]`)
//! - Patriarch Punishment (`[13, 115]` / `[13, 116]`)
//! - Recall Teleport & Decide Recall (`[17, 33..=35]`, `[17, 40..=42]`)
//! - Throw Skill / Throw Unit (`[17, 99]`, `[17, 102]`)
//! - Move To Own Stone Map (`[25, 24]` / `[25, 25]`)
//! - Race Vote Propose / Cast (`[26, 1..=2]`, `[26, 5..=6]`)
//! - Siege Mode Transform / Release (`[28, 1..=2]`, `[28, 4..=5]`)
//! - Dark Hole Instanced Dungeon (`F-DH`, `[35, 201..=210]`, `[3, 202..=203]`)

#![allow(non_snake_case, non_camel_case_types)]

use crate::frame::RfFrame;
use crate::{ProtocolError, Result};

fn read_u16_le(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

fn read_u32_le(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

fn read_i32_le(b: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

fn read_cstr(slice: &[u8]) -> String {
    let end = slice.iter().position(|&c| c == 0).unwrap_or(slice.len());
    String::from_utf8_lossy(&slice[..end]).into_owned()
}

fn push_fixed_cstr(out: &mut Vec<u8>, s: &str, width: usize) {
    let bytes = s.as_bytes();
    let max_copy = width.saturating_sub(1);
    let n = bytes.len().min(max_copy);
    out.extend_from_slice(&bytes[..n]);
    out.resize(out.len() + (width - n), 0);
}

// ============================================================================
// Return Gate ([8, 9] / [8, 10])
// ============================================================================

/// `[8, 9]` `_enter_return_gate_request_clzo` (2B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _enter_return_gate_request_clzo {
    pub wGateInx: u16,
}

impl _enter_return_gate_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(8, 9, self.wGateInx.to_le_bytes().to_vec())
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 2 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 8,
                type1: 9,
                expected: 2,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wGateInx: read_u16_le(payload, 0),
        })
    }
}

/// `[8, 10]` `_enter_return_gate_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _enter_return_gate_result_zocl {
    pub byResult: u8,
}

impl _enter_return_gate_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(8, 10, vec![self.byResult])
    }
}

// ============================================================================
// Force & Animus Inventory Swap ([13, 2..=5])
// ============================================================================

/// `[13, 2]` `_force_inven_change_request_clzo` (6B) & `[13, 4]` `_animus_inven_change_request_clzo` (6B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _storage_inven_change_request_clzo {
    pub byStorageCode: u8,
    pub wItemSerial: u16,
    pub byNum: u8,
    pub wReplaceSerial: u16,
}

impl _storage_inven_change_request_clzo {
    pub fn encode(&self, sub: u8) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.push(self.byStorageCode);
        out.extend_from_slice(&self.wItemSerial.to_le_bytes());
        out.push(self.byNum);
        out.extend_from_slice(&self.wReplaceSerial.to_le_bytes());
        RfFrame::new(13, sub, out)
    }

    pub fn decode(sub: u8, payload: &[u8]) -> Result<Self> {
        if payload.len() < 6 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 13,
                type1: sub,
                expected: 6,
                actual: payload.len(),
            });
        }
        Ok(Self {
            byStorageCode: payload[0],
            wItemSerial: read_u16_le(payload, 1),
            byNum: payload[3],
            wReplaceSerial: read_u16_le(payload, 4),
        })
    }
}

/// `[13, 3]` `_force_inven_change_result_zocl` (1B) / `[13, 5]` `_animus_inven_change_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _storage_inven_change_result_zocl {
    pub byErrCode: u8,
}

impl _storage_inven_change_result_zocl {
    pub fn encode(&self, sub: u8) -> RfFrame {
        RfFrame::new(13, sub, vec![self.byErrCode])
    }
}

// ============================================================================
// Patriarch Punishment ([13, 115] / [13, 116])
// ============================================================================

/// `[13, 115]` `_pt_request_punishment_clzo` (20B + `wContentSize`B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _pt_request_punishment_clzo {
    pub byType: u8,
    pub wszCharName: String,
    pub wszContent: String,
}

impl _pt_request_punishment_clzo {
    pub fn encode(&self) -> RfFrame {
        let content_bytes = self.wszContent.as_bytes();
        let content_len = content_bytes.len().min(1279);
        let w_size = (content_len + 1) as u16;
        let mut out = Vec::with_capacity(20 + usize::from(w_size));
        out.push(self.byType);
        out.extend_from_slice(&w_size.to_le_bytes());
        push_fixed_cstr(&mut out, &self.wszCharName, 17);
        out.extend_from_slice(&content_bytes[..content_len]);
        out.push(0);
        RfFrame::new(13, 115, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 20 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 13,
                type1: 115,
                expected: 20,
                actual: payload.len(),
            });
        }
        let byType = payload[0];
        let wContentSize = usize::from(read_u16_le(payload, 1)).min(1280);
        let wszCharName = read_cstr(&payload[3..20]);
        let avail = payload.len().saturating_sub(20);
        let take = wContentSize.min(avail);
        let wszContent = read_cstr(&payload[20..20 + take]);
        Ok(Self {
            byType,
            wszCharName,
            wszContent,
        })
    }
}

/// `[13, 116]` `_pt_result_punishment_zocl` (18B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _pt_result_punishment_zocl {
    pub byType: u8,
    pub wszCharName: String,
}

impl _pt_result_punishment_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(18);
        out.push(self.byType);
        push_fixed_cstr(&mut out, &self.wszCharName, 17);
        RfFrame::new(13, 116, out)
    }
}

// ============================================================================
// Recall Teleport & Throw Skill / Unit ([17, 33..=35, 40..=42, 99, 102])
// ============================================================================

/// `[17, 34]` `_decide_recall_request_clzo` (3B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _decide_recall_request_clzo {
    pub wRequestID: u16,
    pub byAgree: u8,
}

impl _decide_recall_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(3);
        out.extend_from_slice(&self.wRequestID.to_le_bytes());
        out.push(self.byAgree);
        RfFrame::new(17, 34, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 3 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 17,
                type1: 34,
                expected: 3,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wRequestID: read_u16_le(payload, 0),
            byAgree: payload[2],
        })
    }
}

/// `[17, 33]` `_recall_ask_inform_zocl` (19B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _recall_ask_inform_zocl {
    pub wRequestID: u16,
    pub wszCasterName: String,
}

impl _recall_ask_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(19);
        out.extend_from_slice(&self.wRequestID.to_le_bytes());
        push_fixed_cstr(&mut out, &self.wszCasterName, 17);
        RfFrame::new(17, 33, out)
    }
}

/// `[17, 35]` `_decide_recall_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _decide_recall_result_zocl {
    pub byRetCode: u8,
}

impl _decide_recall_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(17, 35, vec![self.byRetCode])
    }
}

/// `[17, 40]` ForceRecallTeleport / `[17, 41]` SkillRecallTeleport / `[17, 42]` ClassSkillRecallTeleport (25B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _recall_teleport_request_clzo {
    pub wIndexOrSerial: u16,
    pub wszRecallName: String,
    pub wConsumeItemSerial: [u16; 3],
}

impl _recall_teleport_request_clzo {
    pub fn encode(&self, sub: u8) -> RfFrame {
        let mut out = Vec::with_capacity(25);
        out.extend_from_slice(&self.wIndexOrSerial.to_le_bytes());
        push_fixed_cstr(&mut out, &self.wszRecallName, 17);
        for s in self.wConsumeItemSerial {
            out.extend_from_slice(&s.to_le_bytes());
        }
        RfFrame::new(17, sub, out)
    }

    pub fn decode(sub: u8, payload: &[u8]) -> Result<Self> {
        if payload.len() < 25 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 17,
                type1: sub,
                expected: 25,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wIndexOrSerial: read_u16_le(payload, 0),
            wszRecallName: read_cstr(&payload[2..19]),
            wConsumeItemSerial: [
                read_u16_le(payload, 19),
                read_u16_le(payload, 21),
                read_u16_le(payload, 23),
            ],
        })
    }
}

/// `[17, 99]` `_thorw_skill_request_clzo` (16B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _thorw_skill_request_clzo {
    pub wBulletSerial: u16,
    pub byDstID: u8,
    pub wDstIndex: u16,
    pub dwDstSerial: u32,
    pub byAttackSerial: u8,
    pub wConsumeItemSerial: [u16; 3],
}

impl _thorw_skill_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(16);
        out.extend_from_slice(&self.wBulletSerial.to_le_bytes());
        out.push(self.byDstID);
        out.extend_from_slice(&self.wDstIndex.to_le_bytes());
        out.extend_from_slice(&self.dwDstSerial.to_le_bytes());
        out.push(self.byAttackSerial);
        for s in self.wConsumeItemSerial {
            out.extend_from_slice(&s.to_le_bytes());
        }
        RfFrame::new(17, 99, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 16 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 17,
                type1: 99,
                expected: 16,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wBulletSerial: read_u16_le(payload, 0),
            byDstID: payload[2],
            wDstIndex: read_u16_le(payload, 3),
            dwDstSerial: read_u32_le(payload, 5),
            byAttackSerial: payload[9],
            wConsumeItemSerial: [
                read_u16_le(payload, 10),
                read_u16_le(payload, 12),
                read_u16_le(payload, 14),
            ],
        })
    }
}

/// `[17, 102]` `_thorw_unit_request_clzo` (14B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _thorw_unit_request_clzo {
    pub byDstID: u8,
    pub wDstIndex: u16,
    pub dwDstSerial: u32,
    pub byAttackSerial: u8,
    pub wConsumeItemSerial: [u16; 3],
}

impl _thorw_unit_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(14);
        out.push(self.byDstID);
        out.extend_from_slice(&self.wDstIndex.to_le_bytes());
        out.extend_from_slice(&self.dwDstSerial.to_le_bytes());
        out.push(self.byAttackSerial);
        for s in self.wConsumeItemSerial {
            out.extend_from_slice(&s.to_le_bytes());
        }
        RfFrame::new(17, 102, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 14 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 17,
                type1: 102,
                expected: 14,
                actual: payload.len(),
            });
        }
        Ok(Self {
            byDstID: payload[0],
            wDstIndex: read_u16_le(payload, 1),
            dwDstSerial: read_u32_le(payload, 3),
            byAttackSerial: payload[7],
            wConsumeItemSerial: [
                read_u16_le(payload, 8),
                read_u16_le(payload, 10),
                read_u16_le(payload, 12),
            ],
        })
    }
}

// ============================================================================
// Move To Own Stone Map ([25, 24] / [25, 25])
// ============================================================================

/// `[25, 25]` `_move_to_own_stonemap_result_zocl` (8B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _move_to_own_stonemap_result_zocl {
    pub byRetCode: u8,
    pub byMapIndex: u8,
    pub sNewPos: [i16; 3],
}

impl _move_to_own_stonemap_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(8);
        out.push(self.byRetCode);
        out.push(self.byMapIndex);
        for c in self.sNewPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        RfFrame::new(25, 25, out)
    }
}

// ============================================================================
// Race Vote System ([26, 1..=2], [26, 5..=6])
// ============================================================================

/// `[26, 1]` `_propose_vote_request_clzo` (3B + `wContentSize`B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _propose_vote_request_clzo {
    pub byLimGrade: u8,
    pub wszContent: String,
}

impl _propose_vote_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let content_bytes = self.wszContent.as_bytes();
        let content_len = content_bytes.len().min(1279);
        let w_size = (content_len + 1) as u16;
        let mut out = Vec::with_capacity(3 + usize::from(w_size));
        out.push(self.byLimGrade);
        out.extend_from_slice(&w_size.to_le_bytes());
        out.extend_from_slice(&content_bytes[..content_len]);
        out.push(0);
        RfFrame::new(26, 1, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 3 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 26,
                type1: 1,
                expected: 3,
                actual: payload.len(),
            });
        }
        let byLimGrade = payload[0];
        let wContentSize = usize::from(read_u16_le(payload, 1)).min(1280);
        let avail = payload.len().saturating_sub(3);
        let take = wContentSize.min(avail);
        let wszContent = read_cstr(&payload[3..3 + take]);
        Ok(Self {
            byLimGrade,
            wszContent,
        })
    }
}

/// `[26, 2]` `_propose_vote_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _propose_vote_result_zocl {
    pub byRetCode: u8,
}

impl _propose_vote_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(26, 2, vec![self.byRetCode])
    }
}

/// `[26, 5]` `_cast_vote_request_clzo` (5B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _cast_vote_request_clzo {
    pub nVoteSerial: i32,
    pub byCode: u8,
}

impl _cast_vote_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(5);
        out.extend_from_slice(&self.nVoteSerial.to_le_bytes());
        out.push(self.byCode);
        RfFrame::new(26, 5, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 5 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 26,
                type1: 5,
                expected: 5,
                actual: payload.len(),
            });
        }
        Ok(Self {
            nVoteSerial: read_i32_le(payload, 0),
            byCode: payload[4],
        })
    }
}

/// `[26, 6]` `_cast_vote_result_zocl` (11B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _cast_vote_result_zocl {
    pub byRetCode: u8,
    pub nVoteSerial: i32,
    pub wPoint: [u16; 3],
}

impl _cast_vote_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(11);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.nVoteSerial.to_le_bytes());
        for p in self.wPoint {
            out.extend_from_slice(&p.to_le_bytes());
        }
        RfFrame::new(26, 6, out)
    }
}

// ============================================================================
// Siege Mode ([28, 1..=2], [28, 4..=5])
// ============================================================================

/// `[28, 1]` `_transform_siege_mode_request_clzo` (2B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _transform_siege_mode_request_clzo {
    pub wItemSerial: u16,
}

impl _transform_siege_mode_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(28, 1, self.wItemSerial.to_le_bytes().to_vec())
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 2 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 28,
                type1: 1,
                expected: 2,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wItemSerial: read_u16_le(payload, 0),
        })
    }
}

/// `[28, 2]` `_transform_siege_mode_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _transform_siege_mode_result_zocl {
    pub byRetCode: u8,
}

impl _transform_siege_mode_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(28, 2, vec![self.byRetCode])
    }
}

/// `[28, 4]` `_release_siege_mode_request_clzo` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _release_siege_mode_request_clzo {
    pub sDum: i8,
}

impl _release_siege_mode_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(28, 4, vec![self.sDum as u8])
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        let sDum = payload.first().copied().unwrap_or(0) as i8;
        Ok(Self { sDum })
    }
}

/// `[28, 5]` `_release_siege_mode_result_zocl` (1B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _release_siege_mode_result_zocl {
    pub byRetCode: u8,
}

impl _release_siege_mode_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(28, 5, vec![self.byRetCode])
    }
}

// ============================================================================
// Dark Hole Instanced Dungeon (F-DH, [35, 201..=210], [3, 202..=203])
// ============================================================================

/// `[35, 201]` `_darkhole_open_request_clzo` (4B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_open_request_clzo {
    pub dwItemSerial: u32,
}

impl _darkhole_open_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(35, 201, self.dwItemSerial.to_le_bytes().to_vec())
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 4 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 35,
                type1: 201,
                expected: 4,
                actual: payload.len(),
            });
        }
        Ok(Self {
            dwItemSerial: read_u32_le(payload, 0),
        })
    }
}

/// `[35, 202]` `_darkhole_open_result_zocl` (7B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_open_result_zocl {
    pub byRetCode: u8,
    pub wHoleIndex: u16,
    pub dwHoleSerial: u32,
}

impl _darkhole_open_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.wHoleIndex.to_le_bytes());
        out.extend_from_slice(&self.dwHoleSerial.to_le_bytes());
        RfFrame::new(35, 202, out)
    }
}

/// `[35, 203]` `_darkhole_enter_request_clzo` (6B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_enter_request_clzo {
    pub wHoleIndex: u16,
    pub dwHoleSerial: u32,
}

impl _darkhole_enter_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.extend_from_slice(&self.wHoleIndex.to_le_bytes());
        out.extend_from_slice(&self.dwHoleSerial.to_le_bytes());
        RfFrame::new(35, 203, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 6 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 35,
                type1: 203,
                expected: 6,
                actual: payload.len(),
            });
        }
        Ok(Self {
            wHoleIndex: read_u16_le(payload, 0),
            dwHoleSerial: read_u32_le(payload, 2),
        })
    }
}

/// `[35, 204]` `_darkhole_enter_result_zocl` (12B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_enter_result_zocl {
    pub byRetCode: u8,
    pub dwHoleSerial: u32,
    pub byMapCode: u8,
    pub zPos: [i16; 3],
}

impl _darkhole_enter_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(12);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.dwHoleSerial.to_le_bytes());
        out.push(self.byMapCode);
        for c in self.zPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        RfFrame::new(35, 204, out)
    }
}

/// `[35, 206]` `_darkhole_giveup_out_result_zocl` (9B) & `[35, 208]` `_darkhole_clear_out_result_zocl` (9B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_out_result_zocl {
    pub byRetCode: u8,
    pub wTarMapIndex: u16,
    pub zTarPos: [i16; 3],
}

impl _darkhole_out_result_zocl {
    pub fn encode(&self, sub: u8) -> RfFrame {
        let mut out = Vec::with_capacity(9);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.wTarMapIndex.to_le_bytes());
        for c in self.zTarPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        RfFrame::new(35, sub, out)
    }
}

/// `[35, 210]` `_darkhole_answer_reenter_request_clzo` (7B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_answer_reenter_request_clzo {
    pub bEnter: bool,
    pub wChannelIndex: u16,
    pub dwChannelSerial: u32,
}

impl _darkhole_answer_reenter_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        out.push(u8::from(self.bEnter));
        out.extend_from_slice(&self.wChannelIndex.to_le_bytes());
        out.extend_from_slice(&self.dwChannelSerial.to_le_bytes());
        RfFrame::new(35, 210, out)
    }

    pub fn decode(payload: &[u8]) -> Result<Self> {
        if payload.len() < 7 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 35,
                type1: 210,
                expected: 7,
                actual: payload.len(),
            });
        }
        Ok(Self {
            bEnter: payload[0] != 0,
            wChannelIndex: read_u16_le(payload, 1),
            dwChannelSerial: read_u32_le(payload, 3),
        })
    }
}

/// `[3, 202]` `_darkhole_create_zocl` (36B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _darkhole_create_zocl {
    pub wQuestIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub bHurry: bool,
    pub wszOpenerName: String,
    pub dwOpenerSerial: u32,
}

impl _darkhole_create_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(36);
        out.extend_from_slice(&self.wQuestIndex.to_le_bytes());
        out.extend_from_slice(&self.wIndex.to_le_bytes());
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        for c in self.zPos {
            out.extend_from_slice(&c.to_le_bytes());
        }
        out.push(u8::from(self.bHurry));
        push_fixed_cstr(&mut out, &self.wszOpenerName, 17);
        out.extend_from_slice(&self.dwOpenerSerial.to_le_bytes());
        RfFrame::new(3, 202, out)
    }
}

/// `[3, 203]` `_darkhole_destroy_zocl` (6B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _darkhole_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _darkhole_destroy_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.extend_from_slice(&self.wIndex.to_le_bytes());
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        RfFrame::new(3, 203, out)
    }
}
