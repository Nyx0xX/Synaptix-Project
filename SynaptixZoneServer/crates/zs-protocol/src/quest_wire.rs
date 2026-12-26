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

/// S→C `[24, 1]` quest progress counter update (`5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_process_inform_zocl {
    pub byQuestDBSlot: u8,
    pub byActIndex: u8,
    pub wCount: u16,
    pub bCompleted: bool,
}

impl _quest_process_inform_zocl {
    pub const WIRE_SIZE: usize = 5;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byQuestDBSlot);
        out.push(self.byActIndex);
        out.extend_from_slice(&self.wCount.to_le_bytes());
        out.push(u8::from(self.bCompleted));
        RfFrame::new(MSG_TYPE_QUEST, 1, out)
    }
}

/// S→C `[24, 2]` quest complete & reward inform (`14B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_complete_inform_zocl {
    pub byQuestDBSlot: u8,
    pub byErrCode: u8,
    pub dwRewardDalant: u32,
    pub dwRewardGold: u32,
    pub dwRewardExp: u32,
}

impl _quest_complete_inform_zocl {
    pub const WIRE_SIZE: usize = 14;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byQuestDBSlot);
        out.push(self.byErrCode);
        out.extend_from_slice(&self.dwRewardDalant.to_le_bytes());
        out.extend_from_slice(&self.dwRewardGold.to_le_bytes());
        out.extend_from_slice(&self.dwRewardExp.to_le_bytes());
        RfFrame::new(MSG_TYPE_QUEST, 2, out)
    }
}

/// S→C `[24, 18]` NPC quest start result (`6B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _npc_quest_result_zocl {
    pub byErrCode: u8,
    pub byQuestDBSlot: u8,
    pub dwQuestIndex: u32,
}

impl _npc_quest_result_zocl {
    pub const WIRE_SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byErrCode);
        out.push(self.byQuestDBSlot);
        out.extend_from_slice(&self.dwQuestIndex.to_le_bytes());
        RfFrame::new(MSG_TYPE_QUEST, 18, out)
    }
}

/// S→C `[24, 50]` quest giveup result (`2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _quest_give_up_result_zocl {
    pub byErrCode: u8,
    pub byQuestDBSlot: u8,
}

impl _quest_give_up_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_QUEST, 50, vec![self.byErrCode, self.byQuestDBSlot])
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

        let done = _quest_complete_inform_zocl {
            byQuestDBSlot: 1,
            byErrCode: 0,
            dwRewardDalant: 5_000,
            dwRewardGold: 0,
            dwRewardExp: 12_500,
        }
        .encode();
        assert_eq!([done.type0, done.type1], [24, 2]);
        assert_eq!(done.payload.len(), _quest_complete_inform_zocl::WIRE_SIZE);
    }
}
