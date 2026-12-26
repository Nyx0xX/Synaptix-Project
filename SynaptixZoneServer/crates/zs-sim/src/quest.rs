//! Milestone 9 (`M9`) Quest Manager (`CQuestMgr` @ `0x1401FD100..0x140201440`, Major `24`).
//!
//! Handles NPC quest acceptance (`[24, 17]` -> `[24, 18]`), objective progress (`[24, 1]`),
//! reward selection & completion (`[24, 9]` -> `[24, 2]`), and quest abandonment
//! (`[24, 49]` -> `[24, 50]`).

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashSet;

use zs_protocol::quest_wire::{
    _npc_dialog_request_clzo, _npc_quest_list_request_clzo, _npc_quest_list_result_zocl,
    _npc_quest_request_clzo, _npc_quest_result_zocl, _quest_complete_inform_zocl,
    _quest_give_up_request_clzo, _quest_give_up_result_zocl, _quest_process_inform_zocl,
    _quest_select_reward_repart_clzo, MAX_ACTIVE_QUESTS,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

#[derive(Debug, Clone, Default)]
pub struct ActiveQuestSlot {
    pub m_bLoad: bool,
    pub m_dwQuestIndex: u32,
    pub m_ActCounts: [u16; 3],
    pub m_ActTargets: [u16; 3],
    pub m_dwRewardDalant: u32,
    pub m_dwRewardGold: u32,
    pub m_dwRewardExp: u32,
}

impl ActiveQuestSlot {
    pub fn is_ready_to_complete(&self) -> bool {
        self.m_bLoad
            && self.m_ActCounts[0] >= self.m_ActTargets[0]
            && self.m_ActCounts[1] >= self.m_ActTargets[1]
            && self.m_ActCounts[2] >= self.m_ActTargets[2]
    }
}

/// Native: `class CQuestMgr` (`0x1401FD100`).
#[derive(Debug, Clone)]
pub struct CQuestMgr {
    pub m_Slots: Vec<ActiveQuestSlot>,
    pub m_CompletedQuests: HashSet<u32>,
}

impl Default for CQuestMgr {
    fn default() -> Self {
        Self {
            m_Slots: vec![ActiveQuestSlot::default(); MAX_ACTIVE_QUESTS],
            m_CompletedQuests: HashSet::new(),
        }
    }
}

impl CMainThread {
    /// Native: `CNetworkEX::NPCQuestRequest` -> `CQuestMgr::CheckNPCQuestStartable` (`0x1401FDDF0`).
    pub fn pc_NPCQuestRequest(
        &mut self,
        slot: u16,
        req: &_npc_quest_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let qmgr = &mut self.players[idx].m_QuestMgr;
        if qmgr.m_CompletedQuests.contains(&req.dwNPCQuestIndex)
            || qmgr
                .m_Slots
                .iter()
                .any(|s| s.m_bLoad && s.m_dwQuestIndex == req.dwNPCQuestIndex)
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _npc_quest_result_zocl {
                    byErrCode: 1,
                    byQuestDBSlot: 0xFF,
                    dwQuestIndex: req.dwNPCQuestIndex,
                }
                .encode(),
            });
            return;
        }
        let Some(free_slot) = qmgr.m_Slots.iter().position(|s| !s.m_bLoad) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _npc_quest_result_zocl {
                    byErrCode: 2,
                    byQuestDBSlot: 0xFF,
                    dwQuestIndex: req.dwNPCQuestIndex,
                }
                .encode(),
            });
            return;
        };

        // Default objective target (10 kills) & scaled reward; overridden by Quest.dat when loaded
        let level_scale = u32::from(self.players[idx].m_byLevel.max(1));
        self.players[idx].m_QuestMgr.m_Slots[free_slot] = ActiveQuestSlot {
            m_bLoad: true,
            m_dwQuestIndex: req.dwNPCQuestIndex,
            m_ActCounts: [0, 0, 0],
            m_ActTargets: [10, 0, 0],
            m_dwRewardDalant: 1_000u32.saturating_mul(level_scale),
            m_dwRewardGold: 0,
            m_dwRewardExp: 2_500u32.saturating_mul(level_scale),
        };

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _npc_quest_result_zocl {
                byErrCode: 0,
                byQuestDBSlot: free_slot as u8,
                dwQuestIndex: req.dwNPCQuestIndex,
            }
            .encode(),
        });
    }

    /// Native: `CQuestMgr::CheckReqAct` (`0x1401FEC80`) — advances objective progress and emits `[24, 1]`.
    pub fn advance_quest_progress(
        &mut self,
        slot: u16,
        quest_db_slot: u8,
        act_idx: usize,
        delta: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let q_slot = usize::from(quest_db_slot);
        if idx >= MAX_PLAYER || q_slot >= MAX_ACTIVE_QUESTS || act_idx >= 3 {
            return;
        }
        let q = &mut self.players[idx].m_QuestMgr.m_Slots[q_slot];
        if !q.m_bLoad {
            return;
        }
        let target = q.m_ActTargets[act_idx];
        q.m_ActCounts[act_idx] = q.m_ActCounts[act_idx].saturating_add(delta).min(target);
        let count = q.m_ActCounts[act_idx];
        let ready = q.is_ready_to_complete();

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _quest_process_inform_zocl {
                byQuestDBSlot: quest_db_slot,
                byActIndex: act_idx as u8,
                wCount: count,
                bCompleted: ready,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::QuestSelectRewardReport` (`0x140164640`, `[24, 9]` -> `[24, 2]`).
    pub fn pc_QuestSelectRewardReport(
        &mut self,
        slot: u16,
        req: &_quest_select_reward_repart_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let q_slot = usize::from(req.byQuestDBSlot);
        if idx >= MAX_PLAYER || q_slot >= MAX_ACTIVE_QUESTS {
            return;
        }
        if !self.players[idx].m_QuestMgr.m_Slots[q_slot].is_ready_to_complete() {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _quest_complete_inform_zocl {
                    byQuestDBSlot: req.byQuestDBSlot,
                    byErrCode: 1,
                    dwRewardDalant: 0,
                    dwRewardGold: 0,
                    dwRewardExp: 0,
                }
                .encode(),
            });
            return;
        }

        let finished = std::mem::take(&mut self.players[idx].m_QuestMgr.m_Slots[q_slot]);
        self.players[idx]
            .m_QuestMgr
            .m_CompletedQuests
            .insert(finished.m_dwQuestIndex);
        self.players[idx].m_dwDalant = self.players[idx]
            .m_dwDalant
            .saturating_add(finished.m_dwRewardDalant);
        self.players[idx].m_dwGold = self.players[idx]
            .m_dwGold
            .saturating_add(finished.m_dwRewardGold);
        self.players[idx].m_dExp += f64::from(finished.m_dwRewardExp);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _quest_complete_inform_zocl {
                byQuestDBSlot: req.byQuestDBSlot,
                byErrCode: 0,
                dwRewardDalant: finished.m_dwRewardDalant,
                dwRewardGold: finished.m_dwRewardGold,
                dwRewardExp: finished.m_dwRewardExp,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_QuestGiveupRequest` @ `0x140091B10` (`[24, 49]` -> `[24, 50]`).
    pub fn pc_QuestGiveupRequest(
        &mut self,
        slot: u16,
        req: &_quest_give_up_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let q_slot = usize::from(req.byQuestDBSlot);
        if idx >= MAX_PLAYER || q_slot >= MAX_ACTIVE_QUESTS {
            return;
        }
        if !self.players[idx].m_QuestMgr.m_Slots[q_slot].m_bLoad {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _quest_give_up_result_zocl {
                    byErrCode: 1,
                    byQuestDBSlot: req.byQuestDBSlot,
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_QuestMgr.m_Slots[q_slot] = ActiveQuestSlot::default();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _quest_give_up_result_zocl {
                byErrCode: 0,
                byQuestDBSlot: req.byQuestDBSlot,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::NPCDialogRequest` (`.c:196714-196752`) ->
    /// `CPlayer::pc_RequestDialogWithNPC` (`.c:98473-98504`, `[24, 10]`).
    pub fn pc_RequestDialogWithNPC(
        &mut self,
        slot: u16,
        req: &_npc_dialog_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let p_map = self.players[idx].m_wMapIndex;
        let p_pos = self.players[idx].m_fCurPos;
        let p_race = self.players[idx].race_index();
        let Some(store) = self
            .m_Stores
            .iter()
            .find(|s| s.m_dwStoreIndex == req.dwStoreIndex && s.m_wMapIndex == p_map)
        else {
            return;
        };
        let dx = p_pos[0] - store.m_fCenterPos[0];
        let dy = p_pos[1] - store.m_fCenterPos[1];
        let dz = p_pos[2] - store.m_fCenterPos[2];
        if (dx * dx + dy * dy + dz * dz).sqrt() > 100.0 {
            return;
        }
        if store.m_byNpcRaceCode != 0xFF && store.m_byNpcRaceCode != p_race {
            return;
        }
        let _ = gate_out;
    }

    /// Native: `CNetworkEX::NPCQuestListRequest` (`.c:196486-196524`) ->
    /// `CPlayer::pc_RequestQuestListFromNPC` (`.c:98589-98625`, `[24, 20]` -> `[24, 21]`).
    pub fn pc_RequestQuestListFromNPC(
        &mut self,
        slot: u16,
        req: &_npc_quest_list_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let p_map = self.players[idx].m_wMapIndex;
        let p_pos = self.players[idx].m_fCurPos;
        let p_race = self.players[idx].race_index();
        let Some(store) = self
            .m_Stores
            .iter()
            .find(|s| s.m_dwStoreIndex == req.dwStoreIndex && s.m_wMapIndex == p_map)
        else {
            return;
        };
        let dx = p_pos[0] - store.m_fCenterPos[0];
        let dy = p_pos[1] - store.m_fCenterPos[1];
        let dz = p_pos[2] - store.m_fCenterPos[2];
        if (dx * dx + dy * dy + dz * dz).sqrt() > 100.0 {
            return;
        }
        if store.m_byNpcRaceCode != 0xFF && store.m_byNpcRaceCode != p_race {
            return;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _npc_quest_list_result_zocl::default().encode(),
        });
    }

    /// Native: `CNetworkEX::SelectWaitedQuestReport` (`[24, 3]` -> `[24, 4]`).
    pub fn pc_SelectWaitedQuestReport(
        &mut self,
        slot: u16,
        req: &zs_protocol::quest_wire::_select_waited_quest_report_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let quest_index = u16::from(req.bySelectQuestIndex);
        let db_slot = self.players[idx]
            .m_QuestMgr
            .m_Slots
            .iter()
            .position(|s| !s.m_bLoad);
        let err = if let Some(s_idx) = db_slot {
            self.players[idx].m_QuestMgr.m_Slots[s_idx] = ActiveQuestSlot {
                m_bLoad: true,
                m_dwQuestIndex: u32::from(quest_index),
                m_ActCounts: [0; 3],
                m_ActTargets: [1, 0, 0],
                ..Default::default()
            };
            0u8
        } else {
            1u8
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::frame::RfFrame::new(24, 4, vec![err, req.bySelectQuestIndex]),
        });
    }

    /// Native: `CNetworkEX::NPCWatchingRequest` (`[24, 11]` -> `[24, 12]`) & `BriefPassReport` (`[24, 14]`).
    pub fn pc_NPCWatchingAck(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::frame::RfFrame::new(24, 12, vec![0u8]),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn quest_accept_progress_reward_and_abandon_lifecycle() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        let p = &mut sim.players[0];
        p.m_bLoad = true;
        p.m_bLive = true;
        p.m_bMapIn = true;
        p.m_byLevel = 10;

        let mut out = Vec::new();
        sim.pc_NPCQuestRequest(
            0,
            &_npc_quest_request_clzo {
                dwStoreIndex: 1,
                dwNPCQuestIndex: 501,
            },
            &mut out,
        );
        assert!(sim.players[0].m_QuestMgr.m_Slots[0].m_bLoad);

        // Progress to 10/10
        sim.advance_quest_progress(0, 0, 0, 10, &mut out);
        assert!(sim.players[0].m_QuestMgr.m_Slots[0].is_ready_to_complete());

        // Complete & collect reward
        sim.pc_QuestSelectRewardReport(
            0,
            &_quest_select_reward_repart_clzo {
                byQuestDBSlot: 0,
                bySelectItemSlotIndex: 0,
                byLinkQuestIndex: 255,
            },
            &mut out,
        );
        assert!(!sim.players[0].m_QuestMgr.m_Slots[0].m_bLoad);
        assert!(sim.players[0].m_QuestMgr.m_CompletedQuests.contains(&501));
        assert_eq!(sim.players[0].m_dwDalant, 10_000);
        assert_eq!(sim.players[0].m_dExp, 25_000.0);

        // Accept another quest & abandon it
        sim.pc_NPCQuestRequest(
            0,
            &_npc_quest_request_clzo {
                dwStoreIndex: 1,
                dwNPCQuestIndex: 502,
            },
            &mut out,
        );
        sim.pc_QuestGiveupRequest(0, &_quest_give_up_request_clzo { byQuestDBSlot: 0 }, &mut out);
        assert!(!sim.players[0].m_QuestMgr.m_Slots[0].m_bLoad);
    }
}
