//! Milestone S5 World & Special Routes:
//! - Dark Hole Instanced Dungeon (`F-DH`, `CDarkHoleChannel` / `CDarkHoleDungeonQuest`, `[35, 201..=210]`)
//! - Return Gate (`[8, 9]` / `[8, 10]`)
//! - Force & Animus Inventory Swap (`[13, 2..=5]`)
//! - Patriarch Punishment (`[13, 115]` / `[13, 116]`)
//! - Recall Teleport & Decide Recall (`[17, 33..=35]`, `[17, 40..=42]`)
//! - Throw Skill & Throw Unit (`[17, 99]`, `[17, 102]`)
//! - Move To Own Stone Map (`[25, 24]` / `[25, 25]`)
//! - Race Vote System (`[26, 1..=2]`, `[26, 5..=6]`)
//! - Siege Mode Transform & Release (`[28, 1..=2]`, `[28, 4..=5]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_db::{SecurityAuditEvent, AUDIT_SEVERITY_WARN};
use zs_protocol::combat_wire::_attack_error_result_zocl;
use zs_protocol::world_special_wire::{
    _cast_vote_request_clzo, _cast_vote_result_zocl, _darkhole_answer_reenter_request_clzo,
    _darkhole_create_zocl, _darkhole_destroy_zocl, _darkhole_enter_request_clzo,
    _darkhole_enter_result_zocl, _darkhole_open_request_clzo, _darkhole_open_result_zocl,
    _darkhole_out_result_zocl, _decide_recall_request_clzo, _decide_recall_result_zocl,
    _enter_return_gate_request_clzo, _enter_return_gate_result_zocl,
    _move_to_own_stonemap_result_zocl, _propose_vote_request_clzo, _propose_vote_result_zocl,
    _pt_request_punishment_clzo, _pt_result_punishment_zocl, _recall_ask_inform_zocl,
    _recall_teleport_request_clzo, _release_siege_mode_result_zocl,
    _storage_inven_change_request_clzo, _storage_inven_change_result_zocl,
    _thorw_skill_request_clzo, _thorw_unit_request_clzo, _transform_siege_mode_request_clzo,
    _transform_siege_mode_result_zocl,
};
use zs_protocol::MAX_PLAYER;
use zs_world::CMapOperation;

use crate::{CMainThread, ClientGateCommand};

/// Active instanced Dark Hole dungeon channel (`CDarkHoleChannel`).
#[derive(Debug, Clone)]
pub struct DarkHoleChannel {
    pub wHoleIndex: u16,
    pub dwHoleSerial: u32,
    pub wQuestIndex: u16,
    pub dwOpenerSerial: u32,
    pub wszOpenerName: String,
    pub origin_map_index: u16,
    pub origin_pos: [f32; 3],
    pub dungeon_map_index: u16,
    pub dungeon_pos: [f32; 3],
    pub members: Vec<u16>,
    pub cleared: bool,
    pub opened_tick: u64,
}

/// Manages active Dark Hole instances (`F-DH`).
#[derive(Debug, Clone)]
pub struct DarkHoleManager {
    pub channels: Vec<DarkHoleChannel>,
    pub next_serial: u32,
}

impl Default for DarkHoleManager {
    fn default() -> Self {
        Self {
            channels: Vec::new(),
            next_serial: 700_001,
        }
    }
}

/// Active race-wide vote proposal (`g_VoteSys[3]`).
#[derive(Debug, Clone, Default)]
pub struct RaceVoteState {
    pub nVoteSerial: i32,
    pub byLimGrade: u8,
    pub wszContent: String,
    pub wPoint: [u16; 3],
    pub voters: Vec<u32>,
}

/// Pending recall teleport invitation (`[17, 40/41/42]` -> `[17, 33]` -> `[17, 34]`).
#[derive(Debug, Clone)]
pub struct PendingRecall {
    pub wRequestID: u16,
    pub caster_slot: u16,
    pub target_slot: u16,
    pub dst_map: u16,
    pub dst_pos: [f32; 3],
    pub created_tick: u64,
}

#[inline]
fn to_short_pos(pos: [f32; 3]) -> [i16; 3] {
    [
        pos[0].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
        pos[1].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
        pos[2].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
    ]
}

impl CMainThread {
    // ========================================================================
    // Return Gate ([8, 9] / [8, 10])
    // ========================================================================

    /// Native: `CNetworkEX::EnterReturnGateRequest` (`[8, 9]` -> `[8, 10]` + `OutOfMap`).
    pub fn pc_EnterReturnGateRequest(
        &mut self,
        slot: u16,
        req: &_enter_return_gate_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _enter_return_gate_result_zocl { byResult: 1 }.encode(),
            });
            return;
        }
        let _gate_inx = req.wGateInx;
        let race = self.players[idx].race_index();
        let (dst_map, dst_pos) =
            CMapOperation::GetPosStartMap(&self.maps, race, u32::from(slot))
                .unwrap_or((u16::from(race), [0.0, 0.0, 0.0]));
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _enter_return_gate_result_zocl { byResult: 0 }.encode(),
        });
        self.OutOfMap(slot, dst_map, dst_pos, gate_out);
    }

    // ========================================================================
    // Force & Animus Inventory Swap ([13, 2..=5])
    // ========================================================================

    /// Native: `CNetworkEX::ForceInvenChangeRequest` (`[13, 2]` -> `[13, 3]`).
    pub fn pc_ForceInvenChangeRequest(
        &mut self,
        slot: u16,
        req: &_storage_inven_change_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let p = &mut self.players[idx];
        let src_pos = p
            .m_dbForce
            .m_pStorageList
            .iter()
            .position(|it| it.m_bLoad && it.m_wSerial == req.wItemSerial);
        let dst_pos = p
            .m_dbForce
            .m_pStorageList
            .iter()
            .position(|it| it.m_bLoad && it.m_wSerial == req.wReplaceSerial);

        let err = match (src_pos, dst_pos) {
            (Some(a), Some(b)) if a != b => {
                p.m_dbForce.m_pStorageList.swap(a, b);
                0
            }
            (Some(_), None) => {
                // Moving into an empty slot or reordering by serial.
                if let Some(empty_idx) = p.m_dbForce.m_pStorageList.iter().position(|it| !it.m_bLoad) {
                    if let Some(a) = src_pos {
                        p.m_dbForce.m_pStorageList.swap(a, empty_idx);
                    }
                    0
                } else {
                    1
                }
            }
            (Some(a), Some(b)) if a == b => 0,
            _ => 1,
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _storage_inven_change_result_zocl { byErrCode: err }.encode(3),
        });
    }

    /// Native: `CNetworkEX::AnimusInvenChangeRequest` (`[13, 4]` -> `[13, 5]`).
    pub fn pc_AnimusInvenChangeRequest(
        &mut self,
        slot: u16,
        req: &_storage_inven_change_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let p = &mut self.players[idx];
        let a = usize::from(req.wItemSerial);
        let b = usize::from(req.wReplaceSerial);
        let err = if a < p.m_AnimusSlots.len() && b < p.m_AnimusSlots.len() {
            if a != b {
                p.m_AnimusSlots.swap(a, b);
            }
            0
        } else {
            1
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _storage_inven_change_result_zocl { byErrCode: err }.encode(5),
        });
    }

    // ========================================================================
    // Patriarch Punishment ([13, 115] / [13, 116])
    // ========================================================================

    /// Native: `CNetworkEX::RequestPatriarchPunishment` (`[13, 115]` -> `[13, 116]`).
    pub fn pc_RequestPatriarchPunishment(
        &mut self,
        slot: u16,
        req: &_pt_request_punishment_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let caller_race = usize::from(self.players[idx].race_index());
        let caller_serial = self.players[idx].m_dwAvatorSerial;
        let is_patriarch = caller_race < 3
            && self.m_Patriarch.m_dwPatriarchSerial[caller_race] != 0
            && self.m_Patriarch.m_dwPatriarchSerial[caller_race] == caller_serial;
        let is_gm = self.users[idx].m_byUserDgr >= 1;
        if !is_patriarch && !is_gm {
            return;
        }

        if let Some((target_slot, _)) = self.players.iter().enumerate().find(|(_, p)| {
            p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(&req.wszCharName)
        }) {
            // byType == 0 => chat mute (10 minutes = 12000 ticks at 50ms); byType == 1 => wanted/chaos mark.
            if req.byType == 0 {
                self.players[target_slot].m_u64MuteUntilTick = self.tick_count.saturating_add(12_000);
            }
            self.pending_audit_events.push(SecurityAuditEvent::new(
                "patriarch_punishment",
                AUDIT_SEVERITY_WARN,
                self.users[idx].m_dwAccountSerial,
                caller_serial,
                self.users[idx].m_dwIP,
                format!(
                    "{{\"type\":{},\"target\":\"{}\",\"reason\":\"{}\"}}",
                    req.byType,
                    req.wszCharName.replace('"', ""),
                    req.wszContent.chars().take(120).collect::<String>().replace('"', "")
                ),
            ));
            let frame = _pt_result_punishment_zocl {
                byType: req.byType,
                wszCharName: req.wszCharName.clone(),
            }
            .encode();
            self.broadcast_all_online(frame, gate_out);
        }
    }

    // ========================================================================
    // Recall Teleport & Decide Recall ([17, 34], [17, 40/41/42])
    // ========================================================================

    /// Native: `ForceRecallTeleportRequest` / `SkillRecallTeleportRequest` / `ClassSkillRecallTeleportRequest`.
    pub fn pc_RecallTeleportRequest(
        &mut self,
        slot: u16,
        _sub: u8,
        req: &_recall_teleport_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
            return;
        }
        let caster_race = self.players[idx].race_index();
        let Some((t_idx, _)) = self.players.iter().enumerate().find(|(i, p)| {
            *i != idx
                && p.m_bLoad
                && p.m_bMapIn
                && p.race_index() == caster_race
                && p.m_wszAvatorName.eq_ignore_ascii_case(&req.wszRecallName)
        }) else {
            return;
        };
        self.next_recall_request_id = self.next_recall_request_id.wrapping_add(1).max(1);
        let req_id = self.next_recall_request_id;
        let caster_name = self.players[idx].m_wszAvatorName.clone();
        let dst_map = self.players[idx].m_wMapIndex;
        let dst_pos = self.players[idx].m_fCurPos;
        self.pending_recalls.retain(|r| r.target_slot != t_idx as u16);
        self.pending_recalls.push(PendingRecall {
            wRequestID: req_id,
            caster_slot: slot,
            target_slot: t_idx as u16,
            dst_map,
            dst_pos,
            created_tick: self.tick_count,
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: t_idx as u16,
            frame: _recall_ask_inform_zocl {
                wRequestID: req_id,
                wszCasterName: caster_name,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::DecideRecallRequest` (`[17, 34]` -> `[17, 35]` + `OutOfMap`).
    pub fn pc_DecideRecallRequest(
        &mut self,
        slot: u16,
        req: &_decide_recall_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let pos = self
            .pending_recalls
            .iter()
            .position(|r| r.target_slot == slot && r.wRequestID == req.wRequestID);
        let Some(pos) = pos else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _decide_recall_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        };
        let pending = self.pending_recalls.remove(pos);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _decide_recall_result_zocl { byRetCode: 0 }.encode(),
        });
        if req.byAgree != 0 {
            self.OutOfMap(slot, pending.dst_map, pending.dst_pos, gate_out);
        }
    }

    // ========================================================================
    // Throw Skill & Throw Unit ([17, 99], [17, 102])
    // ========================================================================

    /// Native: `CNetworkEX::ThrowSkillRequest` (`[17, 99]`).
    pub fn pc_ThrowSkillRequest(
        &mut self,
        slot: u16,
        req: &_thorw_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bLive {
            return;
        }
        if req.dwDstSerial == 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _attack_error_result_zocl {
                    sFailureCode: crate::combat::ATTACK_ERR_INVALID_TARGET,
                }
                .encode(),
            });
            return;
        }
        let attack_req = zs_protocol::combat_wire::_attack_gen_request_clzo {
            byID: req.byDstID,
            wIndex: req.wDstIndex,
            byAttPart: 0,
            wBulletSerial: req.wBulletSerial,
            wEffBulletSerial: 0xFFFF,
        };
        self.pc_PlayAttack_Gen(slot, &attack_req, gate_out);
    }

    /// Native: `CNetworkEX::ThrowUnitRequest` (`[17, 102]`).
    pub fn pc_ThrowUnitRequest(
        &mut self,
        slot: u16,
        req: &_thorw_unit_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bLive {
            return;
        }
        if self.players[idx].m_MountedUnitSlot.is_none() || req.dwDstSerial == 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _attack_error_result_zocl {
                    sFailureCode: crate::combat::ATTACK_ERR_INVALID_TARGET,
                }
                .encode(),
            });
            return;
        }
        let attack_req = zs_protocol::summon_wire::_attack_unit_request_clzo {
            byID: req.byDstID,
            wIndex: req.wDstIndex,
            byWeaponPart: 0,
        };
        self.pc_PlayAttack_Unit(slot, &attack_req, gate_out);
    }

    // ========================================================================
    // Move To Own Stone Map ([25, 24] / [25, 25])
    // ========================================================================

    /// Native: `CNetworkEX::MoveToOwnStoneMapRequest` (`[25, 24]` -> `[25, 25]` + `OutOfMap`).
    pub fn pc_MoveToOwnStoneMapRequest(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
            return;
        }
        let stone_map = self.m_HolySys.m_wMapIndex;
        let dst_map = if usize::from(stone_map) < self.maps.len() {
            stone_map
        } else {
            self.players[idx].m_wMapIndex
        };
        let dst_pos = self
            .maps
            .get(usize::from(dst_map))
            .and_then(|m| m.m_pStartDummy.first().map(|d| d.m_fCenterPos))
            .unwrap_or([0.0, 0.0, 0.0]);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _move_to_own_stonemap_result_zocl {
                byRetCode: 0,
                byMapIndex: dst_map as u8,
                sNewPos: to_short_pos(dst_pos),
            }
            .encode(),
        });
        self.OutOfMap(slot, dst_map, dst_pos, gate_out);
    }

    // ========================================================================
    // Race Vote System ([26, 1..=2], [26, 5..=6])
    // ========================================================================

    /// Native: `CNetworkEX::ProposeVoteRequest` (`[26, 1]` -> `[26, 2]`).
    pub fn pc_ProposeVoteRequest(
        &mut self,
        slot: u16,
        req: &_propose_vote_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let race = usize::from(self.players[idx].race_index()).min(2);
        let vote = &mut self.m_RaceVotes[race];
        vote.nVoteSerial = vote.nVoteSerial.saturating_add(1).max(1);
        vote.byLimGrade = req.byLimGrade;
        vote.wszContent = req.wszContent.clone();
        vote.wPoint = [0, 0, 0];
        vote.voters.clear();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _propose_vote_result_zocl { byRetCode: 0 }.encode(),
        });
    }

    /// Native: `CNetworkEX::CastVoteRequest` (`[26, 5]` -> `[26, 6]`).
    pub fn pc_CastVoteRequest(
        &mut self,
        slot: u16,
        req: &_cast_vote_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let race = usize::from(self.players[idx].race_index()).min(2);
        let char_serial = self.players[idx].m_dwAvatorSerial;
        let vote = &mut self.m_RaceVotes[race];
        let ret = if vote.nVoteSerial == 0 || vote.nVoteSerial != req.nVoteSerial {
            1
        } else if req.byCode > 2 {
            2
        } else if vote.voters.contains(&char_serial) {
            3
        } else {
            vote.voters.push(char_serial);
            let choice = usize::from(req.byCode);
            vote.wPoint[choice] = vote.wPoint[choice].saturating_add(1);
            0
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _cast_vote_result_zocl {
                byRetCode: ret,
                nVoteSerial: vote.nVoteSerial,
                wPoint: vote.wPoint,
            }
            .encode(),
        });
    }

    // ========================================================================
    // Siege Mode ([28, 1..=2], [28, 4..=5])
    // ========================================================================

    /// Native: `CNetworkEX::TransformSiegeModeRequest` (`[28, 1]` -> `[28, 2]`).
    pub fn pc_TransformSiegeModeRequest(
        &mut self,
        slot: u16,
        req: &_transform_siege_mode_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bLive {
            return;
        }
        let p = &mut self.players[idx];
        let ret = if p.m_bSiegeMode {
            1
        } else {
            p.m_bSiegeMode = true;
            p.m_wSiegeKitSerial = req.wItemSerial;
            0
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _transform_siege_mode_result_zocl { byRetCode: ret }.encode(),
        });
    }

    /// Native: `CNetworkEX::ReleaseSiegeModeRequest` (`[28, 4]` -> `[28, 5]`).
    pub fn pc_ReleaseSiegeModeRequest(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let p = &mut self.players[idx];
        let ret = if p.m_bSiegeMode {
            p.m_bSiegeMode = false;
            p.m_wSiegeKitSerial = 0;
            0
        } else {
            1
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _release_siege_mode_result_zocl { byRetCode: ret }.encode(),
        });
    }

    // ========================================================================
    // Dark Hole Instanced Dungeon (F-DH, [35, 201..=210])
    // ========================================================================

    /// Native: `CNetworkEX::DarkHoleOpenRequest` (`[35, 201]` -> `[35, 202]` + `[3, 202]`).
    pub fn pc_DarkHoleOpenRequest(
        &mut self,
        slot: u16,
        req: &_darkhole_open_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
            return;
        }
        let hole_index = self.m_DarkHoleMgr.channels.len() as u16;
        let hole_serial = self.m_DarkHoleMgr.next_serial;
        self.m_DarkHoleMgr.next_serial = self.m_DarkHoleMgr.next_serial.saturating_add(1);

        let opener_serial = self.players[idx].m_dwAvatorSerial;
        let opener_name = self.players[idx].m_wszAvatorName.clone();
        let origin_map = self.players[idx].m_wMapIndex;
        let origin_pos = self.players[idx].m_fCurPos;

        // Pick a dungeon map if loaded (preferring map_type == 1 or fallback to origin map).
        let dungeon_map = self
            .maps
            .iter()
            .enumerate()
            .find(|(_, m)| m.m_pMapSet.m_nMapType == 1)
            .map(|(i, _)| i as u16)
            .unwrap_or(origin_map);
        let dungeon_pos = self
            .maps
            .get(usize::from(dungeon_map))
            .and_then(|m| m.m_pStartDummy.first().map(|d| d.m_fCenterPos))
            .unwrap_or([0.0, 0.0, 0.0]);

        self.m_DarkHoleMgr.channels.push(DarkHoleChannel {
            wHoleIndex: hole_index,
            dwHoleSerial: hole_serial,
            wQuestIndex: (req.dwItemSerial & 0xFFFF) as u16,
            dwOpenerSerial: opener_serial,
            wszOpenerName: opener_name.clone(),
            origin_map_index: origin_map,
            origin_pos,
            dungeon_map_index: dungeon_map,
            dungeon_pos,
            members: Vec::new(),
            cleared: false,
            opened_tick: self.tick_count,
        });

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _darkhole_open_result_zocl {
                byRetCode: 0,
                wHoleIndex: hole_index,
                dwHoleSerial: hole_serial,
            }
            .encode(),
        });

        let create_frame = _darkhole_create_zocl {
            wQuestIndex: (req.dwItemSerial & 0xFFFF) as u16,
            wIndex: hole_index,
            dwSerial: hole_serial,
            zPos: to_short_pos(origin_pos),
            bHurry: false,
            wszOpenerName: opener_name,
            dwOpenerSerial: opener_serial,
        }
        .encode();
        let aoi = self.current_aoi_for_slot(slot);
        if aoi.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: create_frame,
            });
        } else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: create_frame,
            });
        }
    }

    /// Native: `CNetworkEX::DarkHoleEnterRequest` (`[35, 203]` -> `[35, 204]` + `OutOfMap`).
    pub fn pc_DarkHoleEnterRequest(
        &mut self,
        slot: u16,
        req: &_darkhole_enter_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let Some(ch) = self
            .m_DarkHoleMgr
            .channels
            .iter_mut()
            .find(|c| c.wHoleIndex == req.wHoleIndex && c.dwHoleSerial == req.dwHoleSerial)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _darkhole_enter_result_zocl {
                    byRetCode: 1,
                    dwHoleSerial: 0,
                    byMapCode: 0,
                    zPos: [0, 0, 0],
                }
                .encode(),
            });
            return;
        };
        if !ch.members.contains(&slot) {
            ch.members.push(slot);
        }
        let dst_map = ch.dungeon_map_index;
        let dst_pos = ch.dungeon_pos;
        let serial = ch.dwHoleSerial;
        self.players[idx].m_dwActiveDarkHoleSerial = serial;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _darkhole_enter_result_zocl {
                byRetCode: 0,
                dwHoleSerial: serial,
                byMapCode: dst_map as u8,
                zPos: to_short_pos(dst_pos),
            }
            .encode(),
        });
        self.OutOfMap(slot, dst_map, dst_pos, gate_out);
    }

    /// Native: `CNetworkEX::DarkHoleGiveupOutRequest` (`[35, 205]` -> `[35, 206]`) &
    /// `DarkHoleClearOutRequest` (`[35, 207]` -> `[35, 208]`).
    pub fn pc_DarkHoleExitRequest(
        &mut self,
        slot: u16,
        cleared: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let active_serial = self.players[idx].m_dwActiveDarkHoleSerial;
        let sub = if cleared { 208 } else { 206 };
        let Some(ch_pos) = self
            .m_DarkHoleMgr
            .channels
            .iter()
            .position(|c| c.dwHoleSerial == active_serial && active_serial != 0)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _darkhole_out_result_zocl {
                    byRetCode: 1,
                    wTarMapIndex: 0,
                    zTarPos: [0, 0, 0],
                }
                .encode(sub),
            });
            return;
        };

        let (origin_map, origin_pos, hole_idx, hole_serial, is_empty) = {
            let ch = &mut self.m_DarkHoleMgr.channels[ch_pos];
            if cleared {
                ch.cleared = true;
            }
            ch.members.retain(|&m| m != slot);
            (
                ch.origin_map_index,
                ch.origin_pos,
                ch.wHoleIndex,
                ch.dwHoleSerial,
                ch.members.is_empty(),
            )
        };
        self.players[idx].m_dwActiveDarkHoleSerial = 0;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _darkhole_out_result_zocl {
                byRetCode: 0,
                wTarMapIndex: origin_map,
                zTarPos: to_short_pos(origin_pos),
            }
            .encode(sub),
        });
        self.OutOfMap(slot, origin_map, origin_pos, gate_out);

        if is_empty && cleared {
            self.m_DarkHoleMgr.channels.remove(ch_pos);
            let destroy = _darkhole_destroy_zocl {
                wIndex: hole_idx,
                dwSerial: hole_serial,
            }
            .encode();
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: destroy,
            });
        }
    }

    /// Native: `CNetworkEX::DarkHoleAnswerReenterRequest` (`[35, 210]` -> `[35, 204]`).
    pub fn pc_DarkHoleAnswerReenterRequest(
        &mut self,
        slot: u16,
        req: &_darkhole_answer_reenter_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if !req.bEnter {
            return;
        }
        let enter_req = _darkhole_enter_request_clzo {
            wHoleIndex: req.wChannelIndex,
            dwHoleSerial: req.dwChannelSerial,
        };
        self.pc_DarkHoleEnterRequest(slot, &enter_req, gate_out);
    }
}
