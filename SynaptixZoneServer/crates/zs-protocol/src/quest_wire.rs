//! Milestone 9 (`M9`) Quest Wire Codecs (`CQuestMgr`, Major `24`).
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`CNetworkEX::ClientLineAnalysis`
//! @ `0x14016EE90`, `CQuestMgr` @ `0x1401FD100..0x140201440`, `ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::frame::RfFrame;
use crate::{ProtocolError, Result};

pub const MSG_TYPE_QUEST: u8 = 24;
pub const MAX_ACTIVE_QUESTS: usize = 30;

fn read_u8(buf: &[u8], off: usize) -> Result<u8> {
    buf.get(off)
        .copied()
        .ok_or(ProtocolError::TruncatedFrame {
            expected: off + 1,
            actual: buf.len(),
        })
}

fn read_u32_le(buf: &[u8], off: usize) -> Result<u32> {
    let b = buf.get(off..off + 4).ok_or(ProtocolError::TruncatedFrame {
        expected: off + 4,
        actual: buf.len(),
    })?;
    Ok(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

/// C→S `[24, 9]` `CNetworkEX::QuestSelectRewardReport` (`0x140164640`, `.h:104670`, `3B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_select_reward_repart_clzo {
    pub byQuestDBSlot: u8,
    pub bySelectItemSlotIndex: u8,
    pub byLinkQuestIndex: u8,
}

impl _quest_select_reward_repart_clzo {
    pub const WIRE_SIZE: usize = 3;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byQuestDBSlot: read_u8(buf, 0)?,
            bySelectItemSlotIndex: read_u8(buf, 1)?,
            byLinkQuestIndex: read_u8(buf, 2)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            MSG_TYPE_QUEST,
            9,
            vec![
                self.byQuestDBSlot,
                self.bySelectItemSlotIndex,
                self.byLinkQuestIndex,
            ],
        )
    }
}

/// C→S `[24, 17]` `CNetworkEX::NPCQuestRequest` (`.h:104678`, `8B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _npc_quest_request_clzo {
    pub dwStoreIndex: u32,
    pub dwNPCQuestIndex: u32,
}

impl _npc_quest_request_clzo {
    pub const WIRE_SIZE: usize = 8;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwStoreIndex: read_u32_le(buf, 0)?,
            dwNPCQuestIndex: read_u32_le(buf, 4)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.dwStoreIndex.to_le_bytes());
        out.extend_from_slice(&self.dwNPCQuestIndex.to_le_bytes());
        RfFrame::new(MSG_TYPE_QUEST, 17, out)
    }
}

/// C→S `[24, 49]` `CNetworkEX::QuestGiveupRequest` (`0x140164B60`, `.h:104697`, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_give_up_request_clzo {
    pub byQuestDBSlot: u8,
}

impl _quest_give_up_request_clzo {
    pub const WIRE_SIZE: usize = 1;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byQuestDBSlot: read_u8(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 49, vec![self.byQuestDBSlot])
    }
}

/// `_QUEST_DB_BASE::_LIST` (`13B`), one running quest.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _QUEST_DB_BASE_LIST {
    pub byQuestType: u8,
    pub wIndex: u16,
    /// `0xFFFF` = this part is done or does not exist.
    pub wNum: [u16; 3],
    pub dwPassSec: u32,
}

impl _QUEST_DB_BASE_LIST {
    pub fn to_bytes(&self) -> [u8; 13] {
        let mut out = [0; 13];
        out[0] = self.byQuestType;
        out[1..3].copy_from_slice(&self.wIndex.to_le_bytes());
        for (cell, n) in out[3..9].chunks_exact_mut(2).zip(self.wNum) {
            cell.copy_from_slice(&n.to_le_bytes());
        }
        out[9..].copy_from_slice(&self.dwPassSec.to_le_bytes());
        out
    }
}

fn event_frame(minor: u8, table: u8, row: u32, node: u8) -> RfFrame {
    let mut out = vec![table];
    out.extend(row.to_le_bytes());
    out.push(node);
    RfFrame::new(MSG_TYPE_QUEST, minor, out)
}

/// S→C `[24, 2]` `_select_waited_quest_command_zocl` (`6B`, `.h:107655`): choose one of the quests
/// of an event row; the answer is `[24, 3]`.
pub fn select_waited_quest(table: u8, row: u32, node: u8) -> RfFrame {
    event_frame(2, table, row, node)
}

/// S→C `[24, 4]` `_insert_quest_failure_zocl` (`6B`, `.h:107663`).
pub fn insert_quest_failure(table: u8, row: u32, node: u8) -> RfFrame {
    event_frame(4, table, row, node)
}

/// S→C `[24, 7]` `_quest_fail_inform_zocl` (`2B`, `.h:107685`).
pub fn quest_failure(code: u8, slot: u8) -> RfFrame {
    RfFrame::new(MSG_TYPE_QUEST, 7, vec![code, slot])
}

/// S→C `[24, 8]` `_quest_select_reward_inform_zocl` (`1B`, `.h:107698`); the answer is `[24, 9]`.
pub fn select_quest_reward(slot: u8) -> RfFrame {
    RfFrame::new(MSG_TYPE_QUEST, 8, vec![slot])
}

/// S→C `[24, 111]` `_insert_next_quest_inform_zocl` (`14B`, `.h:107648`).
pub fn insert_next_quest(slot: u8, quest: &_QUEST_DB_BASE_LIST) -> RfFrame {
    let mut out = vec![slot];
    out.extend(quest.to_bytes());
    RfFrame::new(MSG_TYPE_QUEST, 111, out)
}

/// S→C `[24, 19]` `_npc_quest_history_inform_zocl` (`9B`, `.h:107346`).
pub fn npc_quest_history_inform(place: u8, code: &str) -> RfFrame {
    let mut out = vec![0; 9];
    out[0] = place;
    for (cell, byte) in out[1..8].iter_mut().zip(code.bytes()) {
        *cell = byte;
    }
    RfFrame::new(MSG_TYPE_QUEST, 19, out)
}

/// C→S `[24, 11]` (`4B`, `.h:104717`): the store index of the NPC the player looks at.
pub fn decode_npc_watching(buf: &[u8]) -> Result<u32> {
    read_u32_le(buf, 0)
}

/// C→S `[24, 14]` (`1B`): the quest whose briefing was read.
pub fn decode_brief_pass(buf: &[u8]) -> Result<u8> {
    read_u8(buf, 0)
}

/// S→C `[24, 1]` a quest was added (`14B`, `.exe.c:107821`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _insert_new_quest_inform_zocl {
    pub byQuestDBSlot: u8,
    pub NewQuestData: _QUEST_DB_BASE_LIST,
}

impl _insert_new_quest_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byQuestDBSlot];
        out.extend(self.NewQuestData.to_bytes());
        RfFrame::new(MSG_TYPE_QUEST, 1, out)
    }
}

/// S→C `[24, 6]` one part of a quest moved on (`4B`, `.exe.c:107949`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_process_inform_zocl {
    pub byQuestDBSlot: u8,
    pub byActIndex: u8,
    /// `0xFFFF` when this part is done.
    pub wCount: u16,
}

impl _quest_process_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byQuestDBSlot, self.byActIndex];
        out.extend_from_slice(&self.wCount.to_le_bytes());
        RfFrame::new(MSG_TYPE_QUEST, 6, out)
    }
}

/// S→C `[24, 5]` the quest is finished and was removed (`1B`, `.exe.c:107922`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_complete_inform_zocl {
    pub byQuestDBSlot: u8,
}

impl _quest_complete_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 5, vec![self.byQuestDBSlot])
    }
}

/// S→C `[24, 18]` answer to `[24, 17]` (`1B`, `.exe.c:106569`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _npc_quest_result_zocl {
    pub bSuccess: bool,
}

impl _npc_quest_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 18, vec![u8::from(self.bSuccess)])
    }
}

/// S→C `[24, 50]` quest given up, `0xFF` when refused (`1B`, `.exe.c:107992`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_give_up_result_zocl {
    pub byQuestDBSlot: u8,
}

impl _quest_give_up_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 50, vec![self.byQuestDBSlot])
    }
}

/// C→S `[24, 10]` `CNetworkEX::NPCDialogRequest` (`.c:196714-196752`, `.h:104711-104714`, `4B`).
/// Dispatched in `ClientLineAnalysis` (`case 23` => `type0 = 24`, `v58 -= 3` `case 7` => `type1 = 10`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _npc_dialog_request_clzo {
    pub dwStoreIndex: u32,
}

impl _npc_dialog_request_clzo {
    pub const WIRE_SIZE: usize = 4;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwStoreIndex: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 10, self.dwStoreIndex.to_le_bytes().to_vec())
    }
}

/// C→S `[24, 20]` `CNetworkEX::NPCQuestListRequest` (`.c:196486-196524`, `.h:104686-104689`, `4B`).
/// Dispatched in `ClientLineAnalysis` (`case 23` => `type0 = 24`, `v58 -= 3` `case 17` => `type1 = 20`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _npc_quest_list_request_clzo {
    pub dwStoreIndex: u32,
}

impl _npc_quest_list_request_clzo {
    pub const WIRE_SIZE: usize = 4;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwStoreIndex: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 20, self.dwStoreIndex.to_le_bytes().to_vec())
    }
}

/// S→C `[24, 21]` `CPlayer::SendMsg_NpcQuestListResult` (`.c:106597-106619`, `.h:37246-37250`, `121B` = `0x79`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _npc_quest_list_result_zocl {
    pub QuestIndexList: Vec<u32>,
}

impl _npc_quest_list_result_zocl {
    pub const WIRE_SIZE: usize = 121;
    pub const MAX_ENTRIES: usize = 30;

    pub fn encode(&self) -> RfFrame {
        let count = self.QuestIndexList.len().min(Self::MAX_ENTRIES);
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(count as u8);
        for i in 0..Self::MAX_ENTRIES {
            let val = self.QuestIndexList.get(i).copied().unwrap_or(u32::MAX);
            out.extend_from_slice(&val.to_le_bytes());
        }
        RfFrame::new(MSG_TYPE_QUEST, 21, out)
    }

    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: buf.len(),
            });
        }
        let count = usize::from(buf[0]).min(Self::MAX_ENTRIES);
        let mut list = Vec::with_capacity(count);
        for i in 0..count {
            list.push(read_u32_le(buf, 1 + i * 4)?);
        }
        Ok(Self {
            QuestIndexList: list,
        })
    }
}

/// C→S `[24, 3]` `SelectWaitedQuestReport` (1B: `u8 bySelectQuestIndex`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _select_waited_quest_report_clzo {
    pub bySelectQuestIndex: u8,
}

impl _select_waited_quest_report_clzo {
    pub const WIRE_SIZE: usize = 1;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        let idx = *buf.first().ok_or(ProtocolError::TruncatedFrame {
            expected: 1,
            actual: 0,
        })?;
        Ok(Self {
            bySelectQuestIndex: idx,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 3, vec![self.bySelectQuestIndex])
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn quest_wire_codecs_exact_sizes_and_roundtrip() {
        let req = _npc_quest_request_clzo {
            dwStoreIndex: 3,
            dwNPCQuestIndex: 104,
        };
        let frame = req.encode();
        assert_eq!([frame.type0, frame.type1], [24, 17]);
        assert_eq!(frame.payload.len(), _npc_quest_request_clzo::WIRE_SIZE);
        assert_eq!(_npc_quest_request_clzo::decode(&frame.payload).unwrap(), req);

        let rew = _quest_select_reward_repart_clzo {
            byQuestDBSlot: 1,
            bySelectItemSlotIndex: 0,
            byLinkQuestIndex: 255,
        };
        let r_frame = rew.encode();
        assert_eq!([r_frame.type0, r_frame.type1], [24, 9]);
        assert_eq!(
            _quest_select_reward_repart_clzo::decode(&r_frame.payload).unwrap(),
            rew
        );

        let done = _quest_complete_inform_zocl { byQuestDBSlot: 1 }.encode();
        assert_eq!([done.type0, done.type1], [24, 5]);
        let new = _insert_new_quest_inform_zocl {
            byQuestDBSlot: 0,
            NewQuestData: _QUEST_DB_BASE_LIST {
                byQuestType: 1,
                wIndex: 2,
                wNum: [0, 0xFFFF, 0xFFFF],
                dwPassSec: 0,
            },
        }
        .encode();
        assert_eq!([new.type0, new.type1], [24, 1]);
        assert_eq!(new.payload.len(), 14);
    }
}
