//! Milestone 9 (`M9`) Party Simulation (`CPartyPlayer` @ `0x14001C830..0x14001DAC0`, Major `16`).
//!
//! Handles invitation, acceptance, self-leave, leader kick, disband, leader succession,
//! party lock, loot share mode, and HP/FP/SP/position member synchronization.

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::init_wire::float_to_short3;
use zs_protocol::social_wire::{
    _alter_party_loot_share_request_clzo, _alter_party_loot_share_result_zocl,
    _party_disjoint_result_zocl, _party_join_invitation_answer_clzo,
    _party_join_invitation_clzo, _party_join_invitation_question_zocl,
    _party_join_joiner_result_zocl, _party_join_joiner_result_zocl_list,
    _party_join_member_result_zocl, _party_leave_compulsion_request_clzo,
    _party_leave_compulsion_result_zocl, _party_leave_self_result_zocl,
    _party_lock_request_clzo, _party_lock_result_zocl, _party_member_info_upd_zocl,
    _party_succession_request_clzo, _party_succession_result_zocl,
};
use zs_protocol::{WireMode, MAX_PLAYER, _CLID};

use crate::{CMainThread, ClientGateCommand};

impl CMainThread {
    #[inline]
    fn max_party_size(&self) -> usize {
        if self.cfg.wire_mode == WireMode::StatUncap32 {
            12
        } else {
            8
        }
    }

    /// Native: `CNetworkEX::PartyJoinInvitation` @ `0x140162A90` (`[16, 1]` -> `[16, 2]`).
    pub fn pc_PartyJoinInvitation(
        &mut self,
        slot: u16,
        req: &_party_join_invitation_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let boss_idx = usize::from(slot);
        let dst_idx = usize::from(req.wDstIndex);
        if boss_idx >= MAX_PLAYER || dst_idx >= MAX_PLAYER || slot == req.wDstIndex {
            return;
        }
        if !self.players[boss_idx].m_bMapIn || !self.players[dst_idx].m_bMapIn {
            return;
        }
        // Same race only; target must not already be in a party
        if self.players[boss_idx].race_index() != self.players[dst_idx].race_index()
            || self.players[dst_idx].m_wPartyIndex.is_some()
        {
            return;
        }
        // If inviter is already in a party, must be party leader and party not locked/full
        if let Some(p_idx) = self.players[boss_idx].m_wPartyIndex {
            let p = &self.parties[usize::from(p_idx)];
            if p.m_members.first().copied() != Some(slot)
                || p.m_bLock
                || p.m_members.len() >= self.max_party_size()
            {
                return;
            }
        }
        self.players[dst_idx].m_PendingPartyInvite = Some(slot);
        gate_out.push(ClientGateCommand::SendFrame {
            slot: req.wDstIndex,
            frame: _party_join_invitation_question_zocl {
                idBoss: _CLID {
                    wIndex: slot,
                    dwSerial: self.players[boss_idx].m_dwAvatorSerial,
                },
                wszBossName: self.players[boss_idx].m_wszAvatorName.clone(),
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::PartyJoinInvitationAnswer` @ `0x140162BB0` (`[16, 3]` -> `[16, 7/8]`).
    /// Also implements `CPartyPlayer::FoundParty` (`0x14001CD00`) and `InsertPartyMember` (`0x14001CF10`).
    pub fn pc_PartyJoinInvitationAnswer(
        &mut self,
        slot: u16,
        req: &_party_join_invitation_answer_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let joiner_idx = usize::from(slot);
        let boss_slot = req.idBoss.wIndex;
        let boss_idx = usize::from(boss_slot);
        if joiner_idx >= MAX_PLAYER || boss_idx >= MAX_PLAYER {
            return;
        }
        if self.players[joiner_idx].m_PendingPartyInvite != Some(boss_slot) {
            return;
        }
        self.players[joiner_idx].m_PendingPartyInvite = None;

        if !self.players[boss_idx].m_bMapIn
            || self.players[boss_idx].m_dwAvatorSerial != req.idBoss.dwSerial
            || self.players[joiner_idx].m_wPartyIndex.is_some()
        {
            return;
        }

        let max_sz = self.max_party_size();
        let party_id = match self.players[boss_idx].m_wPartyIndex {
            Some(pid) => pid,
            None => {
                // FoundParty (`0x14001CD00`) anchored on boss_slot
                let p = &mut self.parties[boss_idx];
                p.m_members.clear();
                p.m_bLock = false;
                p.m_byLootShareMode = 0;
                p.m_members.push(boss_slot);
                self.players[boss_idx].m_wPartyIndex = Some(boss_slot);
                boss_slot
            }
        };

        let p_idx = usize::from(party_id);
        if self.parties[p_idx].m_bLock
            || !self.parties[p_idx].InsertPartyMember(slot, max_sz)
        {
            return;
        }
        self.players[joiner_idx].m_wPartyIndex = Some(party_id);

        let loot_mode = self.parties[p_idx].m_byLootShareMode;
        let members: Vec<u16> = self.parties[p_idx].m_members.clone();
        let list: Vec<_party_join_joiner_result_zocl_list> = members
            .iter()
            .map(|&m_slot| {
                let mp = &self.players[usize::from(m_slot)];
                _party_join_joiner_result_zocl_list {
                    dwSerial: mp.m_dwAvatorSerial,
                    wszAvatorName: mp.m_wszAvatorName.clone(),
                    wIndex: m_slot,
                }
            })
            .collect();

        // Send full member roster (`[16, 7]`) to joiner (and boss if newly founded)
        let joiner_frame = _party_join_joiner_result_zocl {
            byLootShareMode: loot_mode,
            List: list,
        }
        .encode();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: joiner_frame,
        });

        // Notify existing members (`[16, 8]`) of the new joiner
        let member_notify = _party_join_member_result_zocl {
            dwJoinerSerial: self.players[joiner_idx].m_dwAvatorSerial,
            wszJoinerName: self.players[joiner_idx].m_wszAvatorName.clone(),
            byLootShareMode: loot_mode,
            wIndex: slot,
        }
        .encode();
        for &m_slot in &members {
            if m_slot != slot {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: m_slot,
                    frame: member_notify.clone(),
                });
            }
        }
    }

    /// Native: `CNetworkEX::PartyLeaveSelfRequest` @ `0x140162E80` -> `CPartyPlayer::RemovePartyMember` (`0x14001CFC0`).
    pub fn pc_PartyLeaveSelfRequest(
        &mut self,
        slot: u16,
        b_world_exit: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let exiter_serial = self.players[idx].m_dwAvatorSerial;
        self.players[idx].m_wPartyIndex = None;

        let p_idx = usize::from(party_id);
        let members_before = self.parties[p_idx].m_members.clone();
        self.parties[p_idx].m_members.retain(|&m| m != slot);

        let frame = _party_leave_self_result_zocl {
            dwExiterSerial: exiter_serial,
            bWorldExit: b_world_exit,
        }
        .encode();
        for &m_slot in &members_before {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: frame.clone(),
            });
        }

        // Auto-disband if <= 1 member remains
        if self.parties[p_idx].m_members.len() <= 1 {
            let leftover = std::mem::take(&mut self.parties[p_idx].m_members);
            for m_slot in leftover {
                self.players[usize::from(m_slot)].m_wPartyIndex = None;
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: m_slot,
                    frame: _party_disjoint_result_zocl { bySuccess: 1 }.encode(),
                });
            }
            self.parties[p_idx].m_bLock = false;
        }
    }

    /// Native: `CNetworkEX::PartyLeaveCompulsionRequest` @ `0x140162F20` (`[16, 11]` -> `[16, 12]`).
    pub fn pc_PartyLeaveCompulsionRequest(
        &mut self,
        slot: u16,
        req: &_party_leave_compulsion_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p_idx = usize::from(party_id);
        // Only party leader (index 0) may kick
        if self.parties[p_idx].m_members.first().copied() != Some(slot) {
            return;
        }
        let target_slot = self.parties[p_idx]
            .m_members
            .iter()
            .copied()
            .find(|&m| m != slot && self.players[usize::from(m)].m_dwAvatorSerial == req.dwExiterSerial);
        let Some(target_slot) = target_slot else {
            return;
        };
        let members_before = self.parties[p_idx].m_members.clone();
        self.parties[p_idx].m_members.retain(|&m| m != target_slot);
        self.players[usize::from(target_slot)].m_wPartyIndex = None;

        let kick_frame = _party_leave_compulsion_result_zocl {
            dwExiterSerial: req.dwExiterSerial,
        }
        .encode();
        for &m_slot in &members_before {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: kick_frame.clone(),
            });
        }
    }

    /// Native: `CNetworkEX::PartyDisjointRequest` @ `0x140162FD0` -> `CPartyPlayer::DisjointParty` (`0x14001CDB0`).
    pub fn pc_PartyDisjointRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p_idx = usize::from(party_id);
        if self.parties[p_idx].m_members.first().copied() != Some(slot) {
            return;
        }
        let members = std::mem::take(&mut self.parties[p_idx].m_members);
        self.parties[p_idx].m_bLock = false;
        let frame = _party_disjoint_result_zocl { bySuccess: 1 }.encode();
        for m_slot in members {
            self.players[usize::from(m_slot)].m_wPartyIndex = None;
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: frame.clone(),
            });
        }
    }

    /// Native: `CNetworkEX::PartySuccessionRequest` @ `0x140163070` -> `CPartyPlayer::InheritBoss` (`0x14001D450`).
    pub fn pc_PartySuccessionRequest(
        &mut self,
        slot: u16,
        req: &_party_succession_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p_idx = usize::from(party_id);
        if self.parties[p_idx].m_members.first().copied() != Some(slot) {
            return;
        }
        let Some(pos) = self.parties[p_idx]
            .m_members
            .iter()
            .position(|&m| self.players[usize::from(m)].m_dwAvatorSerial == req.dwSuccessorSerial)
        else {
            return;
        };
        self.parties[p_idx].m_members.swap(0, pos);
        let frame = _party_succession_result_zocl {
            dwSuccessorSerial: req.dwSuccessorSerial,
        }
        .encode();
        for &m_slot in &self.parties[p_idx].m_members {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: frame.clone(),
            });
        }
    }

    /// Native: `CNetworkEX::PartyLockRequest` @ `0x140163120` -> `CPartyPlayer::SetLockMode` (`0x14001D790`).
    pub fn pc_PartyLockRequest(
        &mut self,
        slot: u16,
        req: &_party_lock_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p_idx = usize::from(party_id);
        if self.parties[p_idx].m_members.first().copied() != Some(slot) {
            return;
        }
        self.parties[p_idx].m_bLock = req.bLock;
        let frame = _party_lock_result_zocl { bLock: req.bLock }.encode();
        for &m_slot in &self.parties[p_idx].m_members {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: frame.clone(),
            });
        }
    }

    /// Native: `CNetworkEX::AlterPartyLootShareRequest` (`[16, 28]` -> `[16, 29]`).
    pub fn pc_AlterPartyLootShareRequest(
        &mut self,
        slot: u16,
        req: &_alter_party_loot_share_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || req.byLootShareMode > 3 {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p_idx = usize::from(party_id);
        if self.parties[p_idx].m_members.first().copied() != Some(slot) {
            return;
        }
        self.parties[p_idx].m_byLootShareMode = req.byLootShareMode;
        let frame = _alter_party_loot_share_result_zocl {
            byRetCode: 0,
            byLootShareMode: req.byLootShareMode,
        }
        .encode();
        for &m_slot in &self.parties[p_idx].m_members {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: m_slot,
                frame: frame.clone(),
            });
        }
    }

    /// Broadcasts `[16, 19]` HP/FP/SP/Map/Pos sync for `slot` to all other party members.
    pub fn broadcast_party_member_status(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let Some(party_id) = self.players[idx].m_wPartyIndex else {
            return;
        };
        let p = &self.players[idx];
        let frame = _party_member_info_upd_zocl {
            dwMemSerial: p.m_dwAvatorSerial,
            wHP: p.m_dwHP.min(u32::from(u16::MAX)) as u16,
            wFP: p.m_dwFP.min(u32::from(u16::MAX)) as u16,
            wSP: p.m_dwSP.min(u32::from(u16::MAX)) as u16,
            wMaxHP: p.m_dwMaxHP.min(u32::from(u16::MAX)) as u16,
            byMapCode: p.m_wMapIndex as u8,
            byLevel: p.m_byLevel,
            zPos: float_to_short3(p.m_fCurPos),
        }
        .encode();
        for &m_slot in &self.parties[usize::from(party_id)].m_members {
            if m_slot != slot {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: m_slot,
                    frame: frame.clone(),
                });
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn party_invite_accept_lock_loot_succession_and_kick_lifecycle() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name) in [(0u16, 100u32, "Boss"), (1, 101, "MemberA"), (2, 102, "MemberB")] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_byRaceCode = 0;
        }

        let mut out = Vec::new();
        // Invite & accept MemberA
        sim.pc_PartyJoinInvitation(0, &_party_join_invitation_clzo { wDstIndex: 1 }, &mut out);
        assert!(out.iter().any(|c| c.frame_for_slot(1).is_some_and(|f| [f.type0, f.type1] == [16, 2])));

        out.clear();
        sim.pc_PartyJoinInvitationAnswer(
            1,
            &_party_join_invitation_answer_clzo {
                idBoss: _CLID { wIndex: 0, dwSerial: 100 },
            },
            &mut out,
        );
        assert_eq!(sim.players[0].m_wPartyIndex, Some(0));
        assert_eq!(sim.players[1].m_wPartyIndex, Some(0));
        assert_eq!(sim.parties[0].m_members, vec![0, 1]);

        // Lock blocks new invites
        sim.pc_PartyLockRequest(0, &_party_lock_request_clzo { bLock: true }, &mut out);
        assert!(sim.parties[0].m_bLock);
        out.clear();
        sim.pc_PartyJoinInvitation(0, &_party_join_invitation_clzo { wDstIndex: 2 }, &mut out);
        assert!(out.is_empty());

        // Unlock, add MemberB, change loot share, transfer leadership, kick original boss
        sim.pc_PartyLockRequest(0, &_party_lock_request_clzo { bLock: false }, &mut out);
        sim.pc_PartyJoinInvitation(0, &_party_join_invitation_clzo { wDstIndex: 2 }, &mut out);
        sim.pc_PartyJoinInvitationAnswer(
            2,
            &_party_join_invitation_answer_clzo {
                idBoss: _CLID { wIndex: 0, dwSerial: 100 },
            },
            &mut out,
        );
        assert_eq!(sim.parties[0].m_members.len(), 3);

        sim.pc_AlterPartyLootShareRequest(
            0,
            &_alter_party_loot_share_request_clzo { byLootShareMode: 2 },
            &mut out,
        );
        assert_eq!(sim.parties[0].m_byLootShareMode, 2);

        sim.pc_PartySuccessionRequest(
            0,
            &_party_succession_request_clzo { dwSuccessorSerial: 101 },
            &mut out,
        );
        assert_eq!(sim.parties[0].m_members[0], 1);

        sim.pc_PartyLeaveCompulsionRequest(
            1,
            &_party_leave_compulsion_request_clzo { dwExiterSerial: 100 },
            &mut out,
        );
        assert_eq!(sim.players[0].m_wPartyIndex, None);
        assert_eq!(sim.parties[0].m_members, vec![1, 2]);

        // Status sync sends [16, 19] to peer
        out.clear();
        sim.broadcast_party_member_status(1, &mut out);
        assert!(out.iter().any(|c| c.frame_for_slot(2).is_some_and(|f| [f.type0, f.type1] == [16, 19])));
    }
}
