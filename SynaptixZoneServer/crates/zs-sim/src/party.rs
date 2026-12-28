//! Party (`CPartyPlayer`, `CPlayer::pc_Party*`, `.exe.c:48503-49480` and `94729-95380`, Major `16`).
//!
//! Not simulated: the item or money cost of an invitation by name. It is off in the stock
//! `Initialize/ItemConsume.ini` as well: it says `true`, and the original only accepts `TRUE`
//! (`.exe.c:206190`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::combat_wire::CalcEffectBit;
use zs_protocol::frame::RfFrame;
use zs_protocol::social_wire::{
    _alter_party_loot_share_request_clzo, _alter_party_loot_share_result_zocl,
    _away_party_invitation_request_clzo, _away_party_invitation_result_zocl,
    _away_party_join_invitation_answer_clzo, _away_party_join_invitation_question_zocl,
    _party_disjoint_result_zocl, _party_join_application_answer_clzo, _party_join_application_clzo,
    _party_join_application_question_zocl, _party_join_invitation_answer_clzo,
    _party_join_invitation_clzo, _party_join_invitation_question_zocl,
    _party_join_joiner_result_zocl, _party_join_joiner_result_zocl_list,
    _party_join_member_result_zocl, _party_leave_compulsion_request_clzo,
    _party_leave_compulsion_result_zocl, _party_leave_self_result_zocl, _party_lock_request_clzo,
    _party_lock_result_zocl, _party_member_info_upd_zocl, _party_member_upd,
    _party_succession_request_clzo, _party_succession_result_zocl,
    _release_group_target_object_request_clzo, _set_group_target_object_request_clzo,
    _set_group_target_object_result_zocl, party_join_fail_level_inform,
};
use zs_protocol::notice_wire::{_refresh_group_target_position_inform_zocl, group_target_inform};
use zs_protocol::{WireMode, _CLID};

use crate::time_limit::penalty;
use crate::effect_param::have;
use crate::race_vote::PUNISH_PARTY;
use crate::target::GroupTarget;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `CPartyPlayer::IsJoinPartyLevel` (`.exe.c:49099`).
const MAX_PARTY_LEVEL_GAP: u8 = 10;
/// A rate is sent again after it moved by more than this (`.exe.c:118505`).
const PARTY_RATE_STEP: u16 = 500;
/// `PARTY_ITEM_AUTHOR_TYPE_NUM` (`.exe.c:195716`).
const LOOT_SHARE_MODE_NUM: u8 = 3;
/// `SendMsg_JadeEffectErr`, `[59, 4]`: 1 party, 3 trade.
pub(crate) fn jade_refuses(code: u8) -> RfFrame {
    RfFrame::new(59, 4, vec![code])
}

/// "Nobody" in the refused answers.
const NO_SERIAL: u32 = u32::MAX;

const AWAY_NO_SUCH_NAME: u8 = 1;
const AWAY_OTHER_RACE: u8 = 2;
const AWAY_NOT_ABLE: u8 = 3;
const AWAY_IN_PARTY: u8 = 4;
const AWAY_LEVEL: u8 = 5;
const AWAY_BLOCKED: u8 = 6;
const AWAY_LOCKED: u8 = 7;
const AWAY_NOT_BOSS: u8 = 8;
const AWAY_REFUSED: u8 = 10;

fn rate(cur: u32, max: u32) -> u16 {
    if max == 0 {
        return 0;
    }
    let r = u64::from(cur.min(max)) * 10_000 / u64::from(max);
    u16::try_from(r).unwrap_or(10_000)
}

impl CPlayer {
    /// `CalcCurHPRate` / `CalcCurFPRate` / `CalcCurSPRate`.
    fn party_rates(&self) -> [u16; 3] {
        [
            rate(self.m_dwHP, self.m_dwMaxHP),
            rate(self.m_dwFP, self.m_dwMaxFP),
            rate(self.m_dwSP, self.m_dwMaxSP),
        ]
    }

    fn party_pos(&self) -> [i16; 2] {
        [self.m_fCurPos[0] as i16, self.m_fCurPos[2] as i16]
    }

    fn party_info(&self) -> _party_member_info_upd_zocl {
        let [wHPRate, wFPRate, wSPRate] = self.party_rates();
        _party_member_info_upd_zocl {
            dwMemSerial: self.m_dwAvatorSerial,
            wHPRate,
            wFPRate,
            wSPRate,
            byLv: self.m_byLevel,
            byMapCode: self.m_wMapIndex as u8,
            zPos: self.party_pos(),
            Effect: self
                .m_SFCont
                .iter()
                .flatten()
                .filter(|e| e.m_bExist)
                .map(|e| {
                    let code = CalcEffectBit(u16::from(e.m_byEffectCode), e.m_wEffectIndex);
                    (code, e.m_byLv)
                })
                .collect(),
        }
    }

    pub(crate) fn clid(&self, slot: u16) -> _CLID {
        _CLID {
            wIndex: slot,
            dwSerial: self.m_dwAvatorSerial,
        }
    }
}

impl CMainThread {
    pub(crate) fn send_to(out: &mut Vec<ClientGateCommand>, slot: u16, frame: RfFrame) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    #[inline]
    fn max_party_size(&self) -> usize {
        if self.cfg.wire_mode == WireMode::StatUncap32 {
            12
        } else {
            8
        }
    }

    fn party_member(&self, slot: u16) -> Option<&CPlayer> {
        self.players
            .get(usize::from(slot))
            .filter(|p| p.m_bLoad && p.m_bLive && p.m_bMapIn)
    }

    /// Members of the party of `slot`, the leader first. Empty without a party.
    pub(crate) fn party_members(&self, slot: u16) -> Vec<u16> {
        self.players
            .get(usize::from(slot))
            .and_then(|p| p.m_wPartyIndex)
            .and_then(|id| self.parties.get(usize::from(id)))
            .map(|p| p.m_members.clone())
            .unwrap_or_default()
    }

    pub(crate) fn is_party_mode(&self, slot: u16) -> bool {
        self.players
            .get(usize::from(slot))
            .is_some_and(|p| p.m_wPartyIndex.is_some())
    }

    /// The party index when `slot` leads it (`IsPartyBoss`).
    pub(crate) fn party_boss_of(&self, slot: u16) -> Option<usize> {
        let id = usize::from(self.players.get(usize::from(slot))?.m_wPartyIndex?);
        let boss = self.parties.get(id)?.m_members.first()?;
        (*boss == slot).then_some(id)
    }

    pub(crate) fn party_locked(&self, slot: u16) -> bool {
        self.players
            .get(usize::from(slot))
            .and_then(|p| p.m_wPartyIndex)
            .and_then(|id| self.parties.get(usize::from(id)))
            .is_some_and(|p| p.m_bLock)
    }

    /// Same race, and operators only party with operators (`.exe.c:94764`).
    fn party_same_side(&self, a: u16, b: u16) -> bool {
        let (a, b) = (usize::from(a), usize::from(b));
        self.players[a].race_index() == self.players[b].race_index()
            && (self.users[a].m_byUserDgr == 0) == (self.users[b].m_byUserDgr == 0)
    }

    /// Native: `CPartyPlayer::IsJoinPartyLevel`.
    /// The joiner's charm 53 widens the gap; every member and the leader are checked.
    fn is_join_party_level(&self, boss: u16, joiner: u16) -> bool {
        let level = |s: u16| self.players[usize::from(s)].m_byLevel;
        let joiner_level = level(joiner);
        let wider = self.players[usize::from(joiner)].m_EP.have(have::PARTY_LEVEL);
        let too_far = |a: u8| f32::from(a.abs_diff(joiner_level)) > f32::from(MAX_PARTY_LEVEL_GAP) + wider;
        let (boss_level, members) = (level(boss), self.party_members(boss));
        if members.is_empty() {
            return !too_far(boss_level);
        }
        let min = members.iter().map(|&m| level(m)).min().unwrap_or(0);
        let max = members.iter().map(|&m| level(m)).max().unwrap_or(0);
        !(joiner_level > max && too_far(min) || joiner_level < min && too_far(max) || too_far(boss_level))
    }

    fn send_party(
        &self,
        members: &[u16],
        except: Option<u16>,
        frame: &RfFrame,
        out: &mut Vec<ClientGateCommand>,
    ) {
        for &m in members {
            if Some(m) != except {
                Self::send_to(out, m, frame.clone());
            }
        }
    }

    /// `[16, 1]` -> `[16, 2]` to the invited player (`.exe.c:94729`).
    pub fn pc_PartyJoinInvitation(
        &mut self,
        slot: u16,
        req: &_party_join_invitation_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let dst = req.wDstIndex;
        let (Some(me), Some(target)) = (self.party_member(slot), self.party_member(dst)) else {
            return;
        };
        // Under a jade that hides the player there are no parties (`.c:195456`, `.c:94765`).
        if me.m_EP.have(have::STATE_44) > 0.0 || target.m_EP.have(have::STATE_44) > 0.0 {
            return Self::send_to(gate_out, slot, jade_refuses(1));
        }
        if self.party_time_over(slot, Some(dst), gate_out) {
            return;
        }
        if self.is_punished_and_told(slot, PUNISH_PARTY, gate_out)
            || self.is_punished(dst, PUNISH_PARTY)
            || slot == dst
            || me.m_wMapIndex != target.m_wMapIndex
            || !self.party_same_side(slot, dst)
            || self.is_party_mode(dst)
            || self.party_locked(slot)
        {
            return;
        }
        if !self.is_join_party_level(slot, dst) {
            Self::send_to(gate_out, slot, party_join_fail_level_inform());
            return;
        }
        if self.is_party_mode(slot) && self.party_boss_of(slot).is_none() {
            return;
        }
        let idBoss = me.clid(slot);
        self.players[usize::from(dst)].m_PendingPartyInvite = Some(slot);
        Self::send_to(
            gate_out,
            dst,
            _party_join_invitation_question_zocl { idBoss }.encode(),
        );
    }

    /// Native: `wa_PartyJoin` (`.exe.c:49232`). Returns whether `joiner` is in the party now.
    pub(crate) fn party_join(&mut self, boss: u16, joiner: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        if boss == joiner || self.is_party_mode(joiner) || self.party_locked(boss) {
            return false;
        }
        let id = if self.is_party_mode(boss) {
            let Some(id) = self.party_boss_of(boss) else {
                return false;
            };
            id
        } else {
            // A party keeps its number when the founder leaves, so the founder's own number may
            // still be in use.
            let own = usize::from(boss);
            let free = |p: &crate::CPartyPlayer| p.m_members.is_empty();
            let id = if self.parties.get(own).is_some_and(free) {
                Some(own)
            } else {
                self.parties.iter().position(free)
            };
            let Some(id) = id else {
                return false;
            };
            let p = &mut self.parties[id];
            p.m_bLock = false;
            p.m_byLootShareMode = 0;
            p.m_members.push(boss);
            self.players[own].m_wPartyIndex = Some(id as u16);
            id
        };
        let max = self.max_party_size();
        if !self.parties[id].InsertPartyMember(joiner, max) {
            return false;
        }
        self.players[usize::from(joiner)].m_wPartyIndex = Some(id as u16);

        let byLootShareMode = self.parties[id].m_byLootShareMode;
        let members = self.parties[id].m_members.clone();
        let j = &self.players[usize::from(joiner)];
        let notice = _party_join_member_result_zocl {
            dwJoinerSerial: j.m_dwAvatorSerial,
            wszJoinerName: j.m_wszAvatorName.clone(),
            byLootShareMode,
            wIndex: joiner,
        }
        .encode();
        self.send_party(&members, Some(joiner), &notice, out);

        // The list leaves the joiner out (`.exe.c:105395`).
        let others: Vec<u16> = members.iter().copied().filter(|&m| m != joiner).collect();
        let List = others
            .iter()
            .map(|&m| {
                let p = &self.players[usize::from(m)];
                _party_join_joiner_result_zocl_list {
                    dwSerial: p.m_dwAvatorSerial,
                    wszAvatorName: p.m_wszAvatorName.clone(),
                    wIndex: m,
                }
            })
            .collect();
        let list = _party_join_joiner_result_zocl {
            byLootShareMode,
            List,
        };
        Self::send_to(out, joiner, list.encode());
        for &m in &others {
            let info = self.players[usize::from(m)].party_info().encode();
            Self::send_to(out, joiner, info);
        }
        let info = self.players[usize::from(joiner)].party_info().encode();
        self.send_party(&others, None, &info, out);
        true
    }

    /// `[16, 3]` -> `[16, 7]` / `[16, 8]` / `[16, 19]` (`.exe.c:94802`).
    ///
    /// Deviation: the invitation must really have been sent; the original does not check that.
    pub fn pc_PartyJoinInvitationAnswer(
        &mut self,
        slot: u16,
        req: &_party_join_invitation_answer_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let boss = req.idBoss.wIndex;
        let (Some(me), Some(b)) = (self.party_member(slot), self.party_member(boss)) else {
            return;
        };
        if self.party_time_over(slot, None, gate_out) {
            return;
        }
        if self.is_punished_and_told(slot, PUNISH_PARTY, gate_out) || self.is_punished(boss, PUNISH_PARTY) {
            return;
        }
        if me.m_PendingPartyInvite != Some(boss) || b.m_dwAvatorSerial != req.idBoss.dwSerial {
            return;
        }
        self.players[usize::from(slot)].m_PendingPartyInvite = None;
        if !self.party_same_side(slot, boss) || self.is_party_mode(slot) || self.party_locked(boss)
        {
            return;
        }
        if self.is_join_party_level(boss, slot) {
            self.party_join(boss, slot, gate_out);
        } else {
            Self::send_to(gate_out, slot, party_join_fail_level_inform());
        }
    }

    /// Whether somebody played too long for a party; told with `[13, 147]` (`.c:94746`).
    fn party_time_over(&self, slot: u16, other: Option<u16>, out: &mut Vec<ClientGateCommand>) -> bool {
        let code = if self.played_too_long(slot) {
            penalty::PARTY
        } else if other.is_some_and(|o| self.played_too_long(o)) {
            penalty::OTHER_PARTY
        } else {
            return false;
        };
        Self::time_penalty(slot, code, out);
        true
    }

    /// `[16, 4]` -> `[16, 5]` to the leader (`.exe.c:94873`).
    pub fn pc_PartyJoinApplication(
        &mut self,
        slot: u16,
        req: &_party_join_application_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let boss = req.wBossIndex;
        let (Some(me), Some(_)) = (self.party_member(slot), self.party_member(boss)) else {
            return;
        };
        if self.party_time_over(slot, Some(boss), gate_out) {
            return;
        }
        if self.is_punished_and_told(slot, PUNISH_PARTY, gate_out)
            || self.is_punished(boss, PUNISH_PARTY)
            || self.is_party_mode(slot)
            || self.party_boss_of(boss).is_none()
            || self.party_locked(boss)
            || !self.party_same_side(slot, boss)
        {
            return;
        }
        if self.is_join_party_level(boss, slot) {
            let idApplicant = me.clid(slot);
            let frame = _party_join_application_question_zocl { idApplicant }.encode();
            Self::send_to(gate_out, boss, frame);
        } else {
            Self::send_to(gate_out, slot, party_join_fail_level_inform());
        }
    }

    /// `[16, 6]`: the leader accepts an applicant (`.exe.c:94938`).
    pub fn pc_PartyJoinApplicationAnswer(
        &mut self,
        slot: u16,
        req: &_party_join_application_answer_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let joiner = req.idApplicant.wIndex;
        let (Some(me), Some(j)) = (self.party_member(slot), self.party_member(joiner)) else {
            return;
        };
        if self.party_time_over(slot, None, gate_out) {
            return;
        }
        if self.is_punished_and_told(slot, PUNISH_PARTY, gate_out) || self.is_punished(joiner, PUNISH_PARTY) {
            return;
        }
        if j.m_dwAvatorSerial != req.idApplicant.dwSerial
            || j.m_wMapIndex != me.m_wMapIndex
            || !self.party_same_side(slot, joiner)
            || self.party_locked(slot)
        {
            return;
        }
        if self.is_join_party_level(slot, joiner) {
            self.party_join(slot, joiner, gate_out);
        } else {
            Self::send_to(gate_out, slot, party_join_fail_level_inform());
        }
    }

    /// Native: `CPartyPlayer::RemovePartyMember` (`.exe.c:48773`). A party of two dissolves without
    /// a message of its own. Returns the members before, and whether the leader changed.
    fn party_remove(&mut self, slot: u16) -> Option<(Vec<u16>, bool)> {
        let id = usize::from(self.players[usize::from(slot)].m_wPartyIndex?);
        let before = self.parties[id].m_members.clone();
        self.players[usize::from(slot)].m_wPartyIndex = None;
        if before.len() <= 2 {
            self.party_dissolve(id);
            return Some((before, false));
        }
        self.parties[id].m_members.retain(|&m| m != slot);
        let new_boss = before.first() == Some(&slot);
        if new_boss {
            // The next leader starts with his own, open lock.
            self.parties[id].m_bLock = false;
        }
        Some((before, new_boss))
    }

    fn party_dissolve(&mut self, id: usize) -> Vec<u16> {
        let party = &mut self.parties[id];
        party.m_bLock = false;
        party.m_byLootShareMode = 0;
        let members = std::mem::take(&mut party.m_members);
        for &m in &members {
            self.players[usize::from(m)].m_wPartyIndex = None;
        }
        members
    }

    /// `[16, 9]` -> `[16, 10]` (`.exe.c:94997`), and the logout path `wa_ExitWorld`
    /// (`.exe.c:49181`), where the rest also learns the new leader by `[16, 16]`.
    pub fn pc_PartyLeaveSelfRequest(
        &mut self,
        slot: u16,
        b_world_exit: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(serial) = self
            .players
            .get(usize::from(slot))
            .map(|p| p.m_dwAvatorSerial)
        else {
            return;
        };
        let removed = self.party_remove(slot);
        if removed.is_none() && b_world_exit {
            return;
        }
        let frame = |dwExiterSerial| {
            _party_leave_self_result_zocl {
                dwExiterSerial,
                bWorldExit: b_world_exit,
            }
            .encode()
        };
        let Some((before, new_boss)) = removed else {
            Self::send_to(gate_out, slot, frame(NO_SERIAL));
            return;
        };
        let except = b_world_exit.then_some(slot);
        self.send_party(&before, except, &frame(serial), gate_out);
        if b_world_exit && new_boss {
            let successor = self.players[usize::from(before[1])].m_dwAvatorSerial;
            let notice = _party_succession_result_zocl {
                dwSuccessorSerial: successor,
            }
            .encode();
            self.send_party(&before[1..], None, &notice, gate_out);
        }
    }

    /// The other member of the party led by `slot` with this serial.
    fn party_member_by_serial(&self, slot: u16, serial: u32) -> Option<(usize, u16)> {
        let id = self.party_boss_of(slot)?;
        let member = self.parties[id]
            .m_members
            .iter()
            .copied()
            .find(|&m| self.players[usize::from(m)].m_dwAvatorSerial == serial)?;
        Some((id, member))
    }

    /// `[16, 11]` -> `[16, 12]` (`.exe.c:95016`).
    pub fn pc_PartyLeaveCompulsionRequest(
        &mut self,
        slot: u16,
        req: &_party_leave_compulsion_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let removed = self
            .party_member_by_serial(slot, req.dwExiterSerial)
            .and_then(|(_, member)| self.party_remove(member));
        let frame =
            |dwExiterSerial| _party_leave_compulsion_result_zocl { dwExiterSerial }.encode();
        match removed {
            Some((before, _)) => {
                self.send_party(&before, None, &frame(req.dwExiterSerial), gate_out);
            }
            None => Self::send_to(gate_out, slot, frame(NO_SERIAL)),
        }
    }

    /// `[16, 13]` -> `[16, 14]` (`.exe.c:95041`).
    pub fn pc_PartyDisjointRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(id) = self.party_boss_of(slot) else {
            let refused = _party_disjoint_result_zocl { bySuccess: 0 }.encode();
            Self::send_to(gate_out, slot, refused);
            return;
        };
        let members = self.party_dissolve(id);
        let frame = _party_disjoint_result_zocl { bySuccess: 1 }.encode();
        self.send_party(&members, None, &frame, gate_out);
    }

    /// `[16, 15]` -> `[16, 16]` (`.exe.c:95060`). The new leader moves to the front and the others
    /// keep their order.
    pub fn pc_PartySuccessionRequest(
        &mut self,
        slot: u16,
        req: &_party_succession_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let frame =
            |dwSuccessorSerial| _party_succession_result_zocl { dwSuccessorSerial }.encode();
        let Some((id, member)) = self.party_member_by_serial(slot, req.dwSuccessorSerial) else {
            Self::send_to(gate_out, slot, frame(NO_SERIAL));
            return;
        };
        let party = &mut self.parties[id];
        party.m_members.retain(|&m| m != member);
        party.m_members.insert(0, member);
        party.m_bLock = false;
        let members = party.m_members.clone();
        self.send_party(&members, None, &frame(req.dwSuccessorSerial), gate_out);
    }

    /// `[16, 17]` -> `[16, 18]`, `0xFF` when refused (`.exe.c:95085`).
    pub fn pc_PartyLockRequest(
        &mut self,
        slot: u16,
        req: &_party_lock_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let id = self
            .party_boss_of(slot)
            .filter(|&id| self.parties[id].m_bLock != req.bLock);
        let Some(id) = id else {
            let refused = _party_lock_result_zocl { byLock: 0xFF }.encode();
            Self::send_to(gate_out, slot, refused);
            return;
        };
        self.parties[id].m_bLock = req.bLock;
        let frame = _party_lock_result_zocl {
            byLock: u8::from(req.bLock),
        }
        .encode();
        let members = self.parties[id].m_members.clone();
        self.send_party(&members, None, &frame, gate_out);
    }

    /// `[16, 28]` -> `[16, 29]`, `0xFF` when refused (`.exe.c:95104`). An unchanged mode is not
    /// answered (`SetLootShareMode`).
    pub fn pc_AlterPartyLootShareRequest(
        &mut self,
        slot: u16,
        req: &_alter_party_loot_share_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if req.byLootShareMode >= LOOT_SHARE_MODE_NUM {
            return;
        }
        let frame =
            |byLootShareMode| _alter_party_loot_share_result_zocl { byLootShareMode }.encode();
        let Some(id) = self.party_boss_of(slot) else {
            Self::send_to(gate_out, slot, frame(0xFF));
            return;
        };
        if self.parties[id].m_byLootShareMode == req.byLootShareMode {
            return;
        }
        self.parties[id].m_byLootShareMode = req.byLootShareMode;
        let members = self.parties[id].m_members.clone();
        self.send_party(&members, None, &frame(req.byLootShareMode), gate_out);
    }

    fn check_away_party(&self, slot: u16, dst: u16) -> Result<(), u8> {
        let target = &self.players[usize::from(dst)];
        if self.players[usize::from(slot)].race_index() != target.race_index() {
            return Err(AWAY_OTHER_RACE);
        }
        if self.party_member(dst).is_none() || !self.party_same_side(slot, dst) {
            return Err(AWAY_NOT_ABLE);
        }
        if self.is_party_mode(dst) {
            return Err(AWAY_IN_PARTY);
        }
        if self.is_party_mode(slot) && self.party_boss_of(slot).is_none() {
            return Err(AWAY_NOT_BOSS);
        }
        if self.party_locked(slot) {
            return Err(AWAY_LOCKED);
        }
        if !self.is_join_party_level(slot, dst) {
            return Err(AWAY_LEVEL);
        }
        if target.m_bBlockParty {
            return Err(AWAY_BLOCKED);
        }
        Ok(())
    }

    /// `[16, 31]` -> `[16, 32]` back and `[16, 33]` to the invited player (`.exe.c:95123`).
    pub fn pc_AwayPartyInvitation(
        &mut self,
        slot: u16,
        req: &_away_party_invitation_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if self.played_too_long(slot) || self.is_punished_and_told(slot, PUNISH_PARTY, gate_out) {
            return;
        }
        let Some(me) = self.party_member(slot) else {
            return;
        };
        let (idBoss, wszCharName) = (me.clid(slot), me.m_wszAvatorName.clone());
        let found = self
            .players
            .iter()
            .position(|p| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(&req.wszCharName))
            .and_then(|i| u16::try_from(i).ok())
            .filter(|&dst| dst != slot);
        if found.is_some_and(|dst| self.is_punished(dst, PUNISH_PARTY)) {
            return;
        }
        let result = found
            .ok_or(AWAY_NO_SUCH_NAME)
            .and_then(|dst| self.check_away_party(slot, dst).map(|()| dst));
        let byRetCode = result.err().unwrap_or(0);
        Self::send_to(
            gate_out,
            slot,
            _away_party_invitation_result_zocl { byRetCode }.encode(),
        );
        if let Ok(dst) = result {
            self.players[usize::from(dst)].m_PendingPartyInvite = Some(slot);
            let ask = _away_party_join_invitation_question_zocl {
                idBoss,
                wszCharName,
            };
            Self::send_to(gate_out, dst, ask.encode());
        }
    }

    fn check_away_answer(&self, slot: u16, boss: u16) -> Result<(), u8> {
        if self.party_locked(boss) {
            return Err(AWAY_LOCKED);
        }
        if self.is_party_mode(boss) && self.party_boss_of(boss).is_none() {
            return Err(AWAY_NOT_BOSS);
        }
        if self.is_party_mode(slot) {
            return Err(AWAY_IN_PARTY);
        }
        if !self.is_join_party_level(boss, slot) {
            return Err(AWAY_LEVEL);
        }
        Ok(())
    }

    /// `[16, 34]` -> join, or `[16, 32]` with the reason (`.exe.c:95237`).
    pub fn pc_AwayPartyInvitationAnswer(
        &mut self,
        slot: u16,
        req: &_away_party_join_invitation_answer_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let boss = req.idBoss.wIndex;
        let (Some(me), Some(b)) = (self.party_member(slot), self.party_member(boss)) else {
            return;
        };
        if self.is_punished_and_told(slot, PUNISH_PARTY, gate_out)
            || self.is_punished(boss, PUNISH_PARTY)
        {
            return;
        }
        if me.m_PendingPartyInvite != Some(boss)
            || b.m_dwAvatorSerial != req.idBoss.dwSerial
            || !self.party_same_side(slot, boss)
        {
            return;
        }
        self.players[usize::from(slot)].m_PendingPartyInvite = None;
        let refuse = |byRetCode| _away_party_invitation_result_zocl { byRetCode }.encode();
        let result = self.check_away_answer(slot, boss);
        if result.is_ok() && req.byRetCode != 0 {
            Self::send_to(gate_out, boss, refuse(AWAY_REFUSED));
            return;
        }
        let code = match result {
            Err(code) => code,
            Ok(()) if self.party_join(boss, slot, gate_out) => return,
            Ok(()) => AWAY_LOCKED,
        };
        Self::send_to(gate_out, slot, refuse(code));
        Self::send_to(gate_out, boss, refuse(code));
    }

    /// Who follows the marks of a leader: his party (0), his guild (1) or his race (2). `None`: `slot`
    /// does not lead such a group.
    fn group_followers(&self, slot: u16, group: u8) -> Option<Vec<u16>> {
        let me = self.players.get(usize::from(slot))?;
        let online = |who: &dyn Fn(u16) -> bool| {
            let all = 0..self.players.len() as u16;
            Some(all.filter(|s| self.players[usize::from(*s)].m_bMapIn && who(*s)).collect())
        };
        match group {
            0 => self.party_boss_of(slot).map(|_| self.party_members(slot)),
            1 if self.is_guild_master(slot) => {
                online(&|s| self.players[usize::from(s)].m_dwGuildSerial == me.m_dwGuildSerial)
            }
            2 if self.is_race_boss(me) => {
                online(&|s| self.players[usize::from(s)].race_index() == me.race_index())
            }
            _ => None,
        }
    }

    /// The leader whose marks `slot` follows.
    fn group_leader(&self, slot: u16, group: u8) -> Option<u16> {
        let me = &self.players[usize::from(slot)];
        let by_serial = |serial: u32| {
            let at = self.players.iter().position(|p| p.m_bLoad && p.m_dwAvatorSerial == serial)?;
            Some(at as u16)
        };
        match group {
            0 => self.party_members(slot).first().copied(),
            1 => by_serial(self.guild_of(slot)?.0.master()?.m_dwCharSerial),
            _ => by_serial(self.m_Patriarch.boss_serial(me.race_index(), 0)?),
        }
    }

    fn group_target_frame(target: &GroupTarget, group: u8, map: u16, pos: [f32; 3]) -> RfFrame {
        _set_group_target_object_result_zocl {
            byGroupType: group,
            byMapCode: map as u8,
            byID: target.id,
            dwSerial: target.serial,
            fPos: pos,
            ..Default::default()
        }
        .encode()
    }

    /// `[13, 106]` -> `[13, 107]` (`.exe.c:117919`): a leader marks a target for his group on the
    /// same map.
    pub fn pc_SetGroupTargetObjectRequest(
        &mut self,
        slot: u16,
        req: &_set_group_target_object_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if self.party_member(slot).is_none() || req.byGroupType > 2 {
            return;
        }
        let hidden = || {
            let target = self.players.get(usize::from(req.wIndex)).filter(|_| req.byID == 0);
            target.is_some_and(|p| p.m_EP.state(crate::effect_param::state::TRANSPARENT))
        };
        let place = match self.object_place(req.byID, req.wIndex) {
            None => Err(1),
            Some(p) if !p.live => Err(2),
            Some(p) if p.serial != req.dwSerial => Err(3),
            Some(_) if req.byID == 2 || hidden() => Err(4),
            Some(p) => Ok(p),
        };
        let group = req.byGroupType;
        let place = match place {
            Ok(place) => place,
            Err(byRetCode) => {
                let refused =
                    _set_group_target_object_result_zocl { byRetCode, byGroupType: group, ..Default::default() };
                return Self::send_to(gate_out, slot, refused.encode());
            }
        };
        let Some(followers) = self.group_followers(slot, group) else { return };
        let target = GroupTarget { id: req.byID, index: req.wIndex, serial: req.dwSerial };
        let name = (group == 2 && req.byID == 0)
            .then(|| self.players[usize::from(req.wIndex)].m_wszAvatorName.clone());
        let me = &self.players[usize::from(slot)];
        let here = (me.m_wMapIndex, me.m_wMapLayer);
        let frame = Self::group_target_frame(&target, group, place.map, place.pos);
        for m in followers {
            let p = &mut self.players[usize::from(m)];
            if let Some(name) = name.as_ref().filter(|_| p.m_byLevel >= 25) {
                Self::send_to(gate_out, m, group_target_inform(group, name));
            }
            if p.m_bMapIn && (p.m_wMapIndex, p.m_wMapLayer) == here {
                p.m_GroupTarget[usize::from(group)] = Some(target);
                Self::send_to(gate_out, m, frame.clone());
            }
        }
    }

    /// `[13, 108]` -> `[13, 109]` (`.exe.c:118108`).
    pub fn pc_ReleaseGroupTargetObjectRequest(
        &mut self,
        slot: u16,
        req: &_release_group_target_object_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        self.release_group_target(slot, req.byGroupType, gate_out);
    }

    fn release_group_target(&mut self, slot: u16, group: u8, out: &mut Vec<ClientGateCommand>) {
        let at = usize::from(group);
        if at > 2 || self.players[usize::from(slot)].m_GroupTarget[at].is_none() {
            return;
        }
        for m in self.group_followers(slot, group).unwrap_or_default() {
            if self.players[usize::from(m)].m_GroupTarget[at].take().is_some() {
                Self::send_to(out, m, RfFrame::new(13, 109, vec![group]));
            }
        }
    }

    /// `_check_party_target_object` and its two sisters (`.c:118622-118735`), every ten seconds: a
    /// target that is gone is released, and who cannot see it learns where it is (`[13, 110]`).
    pub(crate) fn tick_group_targets(&mut self, out: &mut Vec<ClientGateCommand>) {
        for slot in 0..self.players.len() as u16 {
            for group in 0..3u8 {
                let p = &self.players[usize::from(slot)];
                let Some(target) = p.m_GroupTarget[usize::from(group)].filter(|_| p.m_bMapIn) else { continue };
                let Some(followers) = self.group_followers(slot, group) else { continue };
                let place = self.object_place(target.id, target.index);
                let Some(place) = place.filter(|p| p.live && p.serial == target.serial) else {
                    self.release_group_target(slot, group, out);
                    continue;
                };
                for m in followers {
                    let p = &self.players[usize::from(m)];
                    let follows = p.m_GroupTarget[usize::from(group)].is_some()
                        && p.m_bMapIn
                        && (p.m_wMapIndex, p.m_wMapLayer) == (place.map, place.layer);
                    if follows && !self.sees_place(m, place.pos) {
                        let at = _refresh_group_target_position_inform_zocl {
                            byGroupType: group,
                            byMapCode: place.map as u8,
                            byID: target.id,
                            dwSerial: target.serial,
                            fPos: place.pos,
                        };
                        Self::send_to(out, m, at.encode());
                    }
                }
            }
        }
    }

    /// `IsCircleObject` with the sight range of the map.
    fn sees_place(&self, slot: u16, pos: [f32; 3]) -> bool {
        let p = &self.players[usize::from(slot)];
        let Some(map) = self.maps.get(usize::from(p.m_wMapIndex)) else { return false };
        let range = map.m_pMapSet.m_nRadius.max(1) as usize;
        let sector = |at: [f32; 3]| map.GetSectorIndex(at[0], at[2]);
        sector(p.m_fCurPos).zip(sector(pos)).is_some_and(|(a, b)| {
            a.0.abs_diff(b.0) <= range && a.1.abs_diff(b.1) <= range
        })
    }

    /// `CheckGroupTargeting` (`.c:118325`): a new map takes over the marks of the leaders.
    pub(crate) fn check_group_targets(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let me = &self.players[usize::from(slot)];
        let here = (me.m_wMapIndex, me.m_wMapLayer);
        for group in 0..3u8 {
            let Some(leader) = self.group_leader(slot, group) else { continue };
            let at = usize::from(group);
            let mark = self.players[usize::from(leader)].m_GroupTarget[at];
            let own = &mut self.players[usize::from(slot)].m_GroupTarget[at];
            let Some(target) = mark else {
                if own.take().is_some() {
                    Self::send_to(out, slot, RfFrame::new(13, 109, vec![group]));
                }
                continue;
            };
            let place = self.object_place(target.id, target.index);
            if let Some(place) = place.filter(|p| (p.map, p.layer) == here) {
                self.players[usize::from(slot)].m_GroupTarget[at] = Some(target);
                Self::send_to(out, slot, Self::group_target_frame(&target, group, place.map, place.pos));
            }
        }
    }

    /// Sends one update about `slot` to the other members (`SendData_PartyMember*`).
    pub fn send_party_member_upd(
        &self,
        slot: u16,
        upd: _party_member_upd,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let members = self.party_members(slot);
        if members.is_empty() {
            return;
        }
        let frame = upd.encode(self.players[usize::from(slot)].m_dwAvatorSerial);
        self.send_party(&members, Some(slot), &frame, gate_out);
    }

    /// Native: `SendData_PartyMemberPos`, on every new sector and map.
    pub fn send_party_member_pos(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if let Some(p) = self.players.get(usize::from(slot)) {
            let upd = _party_member_upd::Pos(p.m_wMapIndex as u8, p.party_pos());
            self.send_party_member_upd(slot, upd, gate_out);
        }
    }

    /// Native: `CPlayer::_check_hp_send_party` (`.exe.c:118487`), once a second here.
    pub fn check_hp_send_party(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        for idx in 0..self.players.len() {
            if self.players[idx].m_wPartyIndex.is_none() {
                continue;
            }
            let rates = self.players[idx].party_rates();
            for (i, now) in rates.into_iter().enumerate() {
                let last = self.players[idx].m_wPointRate_PartySend[i];
                if now.abs_diff(last) <= PARTY_RATE_STEP {
                    continue;
                }
                self.players[idx].m_wPointRate_PartySend[i] = now;
                let upd = match i {
                    0 => _party_member_upd::HpRate(now),
                    1 => _party_member_upd::FpRate(now),
                    _ => _party_member_upd::SpRate(now),
                };
                self.send_party_member_upd(idx as u16, upd, gate_out);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dtrade::tests::frames;
    use crate::SimConfig;

    fn world(levels: &[u8]) -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (i, &level) in levels.iter().enumerate() {
            let p = &mut sim.players[i];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 100 + i as u32;
            p.m_wszAvatorName = format!("Member{i}");
            p.m_byLevel = level;
            p.m_dwHP = 100;
            p.m_dwMaxHP = 100;
        }
        sim
    }

    fn join(sim: &mut CMainThread, boss: u16, joiner: u16) -> Vec<(u16, u8, Vec<u8>)> {
        let mut out = Vec::new();
        sim.pc_PartyJoinInvitation(
            boss,
            &_party_join_invitation_clzo { wDstIndex: joiner },
            &mut out,
        );
        let idBoss = sim.players[usize::from(boss)].clid(boss);
        sim.pc_PartyJoinInvitationAnswer(
            joiner,
            &_party_join_invitation_answer_clzo { idBoss },
            &mut out,
        );
        frames(out)
    }

    #[test]
    fn join_sends_the_native_packets_and_checks_the_level() {
        let mut sim = world(&[30, 35, 41]);
        let sent = join(&mut sim, 0, 1);
        let shape: Vec<_> = sent.iter().map(|f| (f.0, f.1, f.2.len())).collect();
        assert_eq!(
            shape,
            vec![(1, 2, 6), (0, 8, 24), (1, 7, 25), (1, 19, 17), (0, 19, 17)]
        );
        // Full health is 10000.
        assert_eq!(sent[3].2[4..6], 10_000u16.to_le_bytes());
        // 41 is 11 above the lowest member.
        assert_eq!(join(&mut sim, 0, 2), vec![(0, 66, vec![0])]);
        assert_eq!(sim.parties[0].m_members, vec![0, 1]);
    }

    #[test]
    fn leader_changes_keep_the_order_and_the_old_leader_can_found_again() {
        let mut sim = world(&[30; 5]);
        join(&mut sim, 0, 1);
        join(&mut sim, 0, 2);
        join(&mut sim, 0, 3);
        let mut out = Vec::new();
        let req = _party_succession_request_clzo {
            dwSuccessorSerial: 102,
        };
        sim.pc_PartySuccessionRequest(0, &req, &mut out);
        assert_eq!(sim.parties[0].m_members, vec![2, 0, 1, 3]);

        // Founder leaves; his number is still used by the others.
        sim.pc_PartyLeaveSelfRequest(0, false, &mut out);
        join(&mut sim, 0, 4);
        assert_eq!(sim.parties[0].m_members, vec![2, 1, 3]);
        assert_eq!(sim.players[0].m_wPartyIndex, sim.players[4].m_wPartyIndex);
        assert_ne!(sim.players[0].m_wPartyIndex, Some(0));

        // The leader logs out: the others learn the new one.
        out.clear();
        sim.pc_PartyLeaveSelfRequest(2, true, &mut out);
        let kinds: Vec<_> = frames(out).iter().map(|f| (f.0, f.1)).collect();
        assert_eq!(kinds, vec![(1, 10), (3, 10), (1, 16), (3, 16)]);

        // Two members: a kick dissolves the party.
        let mut out = Vec::new();
        let kick = _party_leave_compulsion_request_clzo {
            dwExiterSerial: 103,
        };
        sim.pc_PartyLeaveCompulsionRequest(1, &kick, &mut out);
        assert_eq!(sim.players[1].m_wPartyIndex, None);
        assert_eq!(sim.players[3].m_wPartyIndex, None);
        assert!(sim.parties[0].m_members.is_empty());
    }

    #[test]
    fn lock_loot_mode_and_health_updates() {
        let mut sim = world(&[30; 3]);
        join(&mut sim, 0, 1);
        let mut out = Vec::new();
        sim.pc_PartyLockRequest(1, &_party_lock_request_clzo { bLock: true }, &mut out);
        sim.pc_PartyLockRequest(0, &_party_lock_request_clzo { bLock: true }, &mut out);
        let loot = _alter_party_loot_share_request_clzo { byLootShareMode: 2 };
        sim.pc_AlterPartyLootShareRequest(0, &loot, &mut out);
        assert_eq!(
            frames(out),
            vec![
                (1, 18, vec![0xFF]),
                (0, 18, vec![1]),
                (1, 18, vec![1]),
                (0, 29, vec![2]),
                (1, 29, vec![2]),
            ]
        );
        assert!(join(&mut sim, 0, 2).is_empty());

        let mut out = Vec::new();
        sim.check_hp_send_party(&mut out);
        sim.players[0].m_dwHP = 50;
        out.clear();
        sim.check_hp_send_party(&mut out);
        let half = [&100u32.to_le_bytes()[..], &5_000u16.to_le_bytes()].concat();
        assert_eq!(frames(out), vec![(1, 20, half)]);
    }

    #[test]
    fn invitation_by_name_answers_with_native_codes() {
        let mut sim = world(&[30; 2]);
        let mut out = Vec::new();
        let ask = |name: &str| _away_party_invitation_request_clzo {
            wszCharName: name.to_string(),
        };
        sim.pc_AwayPartyInvitation(0, &ask("Nobody"), &mut out);
        sim.pc_AwayPartyInvitation(0, &ask("Member1"), &mut out);
        let sent = frames(out);
        assert_eq!(sent[0], (0, 32, vec![AWAY_NO_SUCH_NAME]));
        assert_eq!(sent[1], (0, 32, vec![0]));
        assert_eq!((sent[2].0, sent[2].1, sent[2].2.len()), (1, 33, 23));
        let mut out = Vec::new();
        let no = _away_party_join_invitation_answer_clzo {
            byRetCode: 1,
            idBoss: sim.players[0].clid(0),
        };
        sim.pc_AwayPartyInvitationAnswer(1, &no, &mut out);
        assert_eq!(frames(out), vec![(0, 32, vec![AWAY_REFUSED])]);
    }
}
