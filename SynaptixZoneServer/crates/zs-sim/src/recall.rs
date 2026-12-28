//! Recall and teleport between players (`CRecallRequest` and `CRecallEffectController`,
//! `.c:248418-249500`, `SF_TeleportToDestination`, `.c:82945`).

#![allow(non_snake_case)]

use zs_protocol::combat_wire::{_class_skill_request_clzo, _force_request_clzo, _CHRID};
use zs_protocol::frame::RfFrame;
use zs_protocol::item_wire::_STORAGE_POS_INDIV;
use zs_protocol::move_wire::_move_potal_result_zocl;
use zs_protocol::world_special_wire::{
    _decide_recall_request_clzo, _recall_ask_inform_zocl, _recall_teleport_request_clzo,
};

use crate::chipwar::Runner;
use crate::sf_rules::{EFFECT_CLASS_SKILL, EFFECT_SKILL};
use crate::{CMainThread, CPlayer, ClientGateCommand};

const ANSWER_MS: u64 = 60_000;
/// A map that nobody may be called to or teleport into.
const CLOSED_DUNGEON: &str = "Dungeon06";
/// How long a player cannot act after the "stone" kinds of the potions.
const STONE_SEC: u32 = 10;

mod code {
    pub const NO_TARGET: u8 = 3;
    pub const REFUSED: u8 = 4;
    pub const TOO_LATE: u8 = 5;
    pub const BAD_ANSWER: u8 = 6;
    pub const GUILD_BATTLE: u8 = 9;
    pub const CARRIES_STONE: u8 = 10;
    pub const OTHER_MAP: u8 = 11;
    pub const CALLER_LEFT: u8 = 12;
    pub const TARGET_LEFT: u8 = 13;
    pub const NO_SUCH_NAME: u8 = 17;
    pub const BATTLE_MODE: u8 = 18;
    pub const LEVEL: u8 = 19;
    pub const DESTROYER: u8 = 20;
    pub const LOADING: u8 = 21;
    pub const CALLER_IN_DUNGEON: u8 = 22;
    pub const CLOSED: u8 = 23;
    pub const OTHER_BATTLE: u8 = 25;
    pub const SIEGE: u8 = 26;
}

/// What kind of recall was asked for.
#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct RecallKind {
    pub party: bool,
    pub stone: bool,
    pub battle_mode: bool,
}

#[derive(Debug, Clone)]
pub struct CRecallRequest {
    id: u16,
    owner: (u16, u32),
    dest: (u16, u32),
    until: u64,
    kind: RecallKind,
}

impl CMainThread {
    fn recall_send(slot: u16, minor: u8, body: Vec<u8>, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(17, minor, body) });
    }

    /// `[17, 32]` to the caster. The original writes the name of the receiver itself.
    fn recall_result(&self, slot: u16, ret: u8, out: &mut Vec<ClientGateCommand>) {
        let mut body = vec![ret];
        let name = self.players[usize::from(slot)].m_wszAvatorName.as_bytes();
        body.extend(name.iter().take(16));
        body.resize(18, 0);
        Self::recall_send(slot, 32, body, out);
    }

    /// `[17, 35]`, only for errors.
    fn recall_answer_error(slot: u16, ret: u8, map: i32, out: &mut Vec<ClientGateCommand>) {
        let mut body = vec![ret];
        body.extend(map.to_le_bytes());
        Self::recall_send(slot, 35, body, out);
    }

    pub(crate) fn is_war_runner(&self, p: &CPlayer) -> bool {
        self.m_HolySys.m_Runner == Runner::OnTheWay
            && self.m_HolySys.m_dwDestroyerSerial == p.m_dwAvatorSerial
    }

    /// Whether the level of a player fits the map of another one.
    fn may_enter_map(&self, p: &CPlayer, map: u16) -> bool {
        self.maps.get(usize::from(map)).is_some_and(|m| {
            let (low, high) = (m.m_pMapSet.m_nLevelLimit, m.m_pMapSet.m_nUpLevelLim);
            let level = i32::from(p.m_byLevel);
            level >= low && (high == -1 || level <= high)
        })
    }

    fn is_closed_dungeon(&self, map: u16) -> bool {
        self.maps.get(usize::from(map)).is_some_and(|m| m.m_pMapSet.m_strCode == CLOSED_DUNGEON)
    }

    /// Somebody in a guild room may only be joined by members of the guild.
    fn blocked_by_guild_room(&self, host: &CPlayer, guest: &CPlayer) -> bool {
        host.m_dwGuildSerial != 0
            && host.m_dwGuildSerial != guest.m_dwGuildSerial
            && self.is_guild_room_map(host.m_wMapIndex)
    }

    /// Both in the same dungeon or both outside (`.c:248478`, `.c:248997`).
    fn check_dungeons(caller: &CPlayer, target: &CPlayer) -> Result<(), u8> {
        match (caller.m_pDHChannel, target.m_pDHChannel) {
            (a, b) if a == b => Ok(()),
            (Some(_), None) => Err(code::CLOSED),
            _ => Err(code::CALLER_IN_DUNGEON),
        }
    }

    /// `CRecallRequest::Regist` (`.c:248418`).
    fn check_recall(&self, owner: u16, dest: u16, kind: RecallKind) -> Result<(), u8> {
        let me = &self.players[usize::from(owner)];
        let him = self.players.get(usize::from(dest)).ok_or(code::NO_TARGET)?;
        if owner == dest || !him.m_bLoad {
            return Err(code::NO_TARGET);
        }
        if him.m_bInGuildBattle && him.m_bCarryingGravityStone {
            return Err(code::CARRIES_STONE);
        }
        if kind.party {
            if !him.m_bMapIn || me.m_wPartyIndex.is_none() || me.m_wPartyIndex != him.m_wPartyIndex {
                return Err(code::NO_TARGET);
            }
            if !kind.battle_mode && him.m_byModeType == 1 {
                return Err(code::BATTLE_MODE);
            }
            Self::check_dungeons(me, him)?;
            match (me.m_bInGuildBattle, him.m_bInGuildBattle) {
                (true, false) => return Err(code::OTHER_BATTLE),
                // Two fighters as well: the test of the original (`.c:248497`) never lets them by.
                (_, true) => return Err(code::GUILD_BATTLE),
                _ => {}
            }
        }
        if self.is_war_runner(him) {
            return Err(code::DESTROYER);
        }
        if kind.party {
            if me.m_wMapIndex != him.m_wMapIndex {
                return Err(code::OTHER_MAP);
            }
            if !self.may_enter_map(him, me.m_wMapIndex) {
                return Err(code::LEVEL);
            }
            if self.is_closed_dungeon(me.m_wMapIndex) {
                return Err(code::CLOSED);
            }
        }
        if self.blocked_by_guild_room(me, him) {
            return Err(code::NO_TARGET);
        }
        Ok(())
    }

    /// `RequestRecall`: asks the target with `[17, 33]`.
    pub(crate) fn request_recall(
        &mut self,
        owner: u16,
        dest: u16,
        kind: RecallKind,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if let Err(ret) = self.check_recall(owner, dest, kind) {
            self.recall_result(owner, ret, out);
            return false;
        }
        self.next_recall_request_id = self.next_recall_request_id.wrapping_add(1).max(1);
        let id = self.next_recall_request_id;
        let who = |slot: u16| (slot, self.players[usize::from(slot)].m_dwAvatorSerial);
        let request = CRecallRequest {
            id,
            owner: who(owner),
            dest: who(dest),
            until: self.now_ms() + ANSWER_MS,
            kind,
        };
        self.pending_recalls.push(request);
        let ask = _recall_ask_inform_zocl {
            wRequestID: id,
            wszCasterName: self.players[usize::from(owner)].m_wszAvatorName.clone(),
        };
        out.push(ClientGateCommand::SendFrame { slot: dest, frame: ask.encode() });
        true
    }

    /// Requests end after a minute, or when one of the two leaves.
    pub(crate) fn tick_recalls(&mut self) {
        let now = self.now_ms();
        let here = |(slot, serial): (u16, u32)| {
            let p = &self.players[usize::from(slot)];
            p.m_bLoad && p.m_dwAvatorSerial == serial
        };
        self.pending_recalls.retain(|r| now < r.until && here(r.owner) && here(r.dest));
    }

    /// `[17, 34]` (`DecideRecall`, `.c:248892`): 0 agrees, 1 refuses.
    pub fn pc_DecideRecallRequest(
        &mut self,
        slot: u16,
        req: &_decide_recall_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bMapIn {
            return;
        }
        if req.byAgree > 1 {
            return Self::recall_answer_error(slot, code::BAD_ANSWER, -1, out);
        }
        self.tick_recalls();
        let found = |r: &CRecallRequest| r.id == req.wRequestID && r.dest.0 == slot;
        let Some(at) = self.pending_recalls.iter().position(found) else {
            return Self::recall_answer_error(slot, code::TOO_LATE, -1, out);
        };
        let request = self.pending_recalls[at].clone();
        let owner = request.owner.0;
        if req.byAgree == 1 {
            self.pending_recalls.swap_remove(at);
            return self.recall_result(owner, code::REFUSED, out);
        }
        let (me, him) = (&self.players[usize::from(slot)], &self.players[usize::from(owner)]);
        let party = request.kind.party;
        let error = if me.m_bSiegeMode {
            code::SIEGE
        } else if self.is_war_runner(me) {
            code::DESTROYER
        } else if !him.m_bMapIn {
            code::LOADING
        } else if party && me.m_wMapIndex != him.m_wMapIndex {
            let map = i32::from(him.m_wMapIndex);
            Self::recall_answer_error(slot, code::CALLER_LEFT, map, out);
            self.recall_result(owner, code::TARGET_LEFT, out);
            self.pending_recalls.swap_remove(at);
            return;
        } else if party && !request.kind.battle_mode && me.m_byModeType == 1 {
            code::BATTLE_MODE
        } else if party && !self.may_enter_map(me, him.m_wMapIndex) {
            code::LEVEL
        } else if let (true, Err(error)) = (party, Self::check_dungeons(me, him)) {
            error
        } else if party && me.m_bInGuildBattle && !him.m_bInGuildBattle {
            code::OTHER_BATTLE
        } else if party && him.m_bInGuildBattle {
            code::GUILD_BATTLE
        } else if me.m_bInGuildBattle && (!party || me.m_bCarryingGravityStone) {
            code::CARRIES_STONE
        } else {
            0
        };
        if error != 0 {
            return Self::recall_answer_error(slot, error, -1, out);
        }
        self.pending_recalls.swap_remove(at);
        self.move_next_to(slot, owner, request.kind.stone, out);
    }

    /// Within 15 units of `host`, on the same layer.
    fn move_next_to(&mut self, slot: u16, host: u16, stone: bool, out: &mut Vec<ClientGateCommand>) {
        let host = &self.players[usize::from(host)];
        let (map, layer, pos) = (host.m_wMapIndex, host.m_wMapLayer, host.m_fCurPos);
        let pos = self.rand_pos_in_range(map, pos, 30);
        self.change_map(slot, map, layer, pos, 3, out);
        let moved = _move_potal_result_zocl {
            byRet: 0,
            byMapIndex: map as u8,
            fStartPos: pos,
            byZoneCode: 2,
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: moved.encode() });
        if stone {
            let until = zs_db::current_unix_u32() + STONE_SEC;
            self.players[usize::from(slot)].m_dwMoveStoneUntil = Some(until);
            self.refresh_vitals_after_equip_change(slot, out);
            self.SenseState(slot, out);
            Self::recall_send(slot, 45, vec![1], out);
        }
    }

    /// `SF_TeleportToDestination`: the player goes to `host`. Errors with `[17, 43]`.
    pub(crate) fn teleport_to_player(
        &mut self,
        slot: u16,
        host: u16,
        stone: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let (me, him) = (&self.players[usize::from(slot)], &self.players[usize::from(host)]);
        let map = him.m_wMapIndex;
        let error = match (me.m_bInGuildBattle, him.m_bInGuildBattle) {
            (true, false) => 10,
            // `.c:82990`: two fighters end here too.
            (_, true) => 9,
            _ if !him.m_bMapIn => 7,
            _ if me.m_pDHChannel.is_some() && him.m_pDHChannel.is_none() => 8,
            _ if me.m_pDHChannel != him.m_pDHChannel => 6,
            _ if !self.may_enter_map(me, map) || self.is_closed_dungeon(map) => 2,
            _ if self.is_war_runner(me) => 4,
            _ if self.blocked_by_guild_room(him, me) => 11,
            _ => 0,
        };
        if error != 0 {
            let mut body = vec![error];
            body.extend(u32::from(map).to_le_bytes());
            Self::recall_send(slot, 43, body, out);
            return false;
        }
        self.move_next_to(slot, host, stone, out);
        true
    }

    fn player_by_name(&self, name: &str) -> Option<u16> {
        let at = self.players.iter().position(|p| p.m_bLoad && p.m_wszAvatorName == name)?;
        u16::try_from(at).ok()
    }

    /// `[17, 40]` force, `[17, 41]` skill, `[17, 42]` class skill on a player named by the client:
    /// the normal request with its costs and checks (`.c:196300` area).
    pub fn pc_RecallTeleportRequest(
        &mut self,
        slot: u16,
        sub: u8,
        req: &_recall_teleport_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || !p.m_bLive || p.m_DTrade.m_bTrading {
            return;
        }
        let Some(dst) = self.player_by_name(&req.wszRecallName) else {
            return self.recall_result(slot, code::NO_SUCH_NAME, out);
        };
        let dwSerial = self.players[usize::from(dst)].m_dwAvatorSerial;
        let idDst = _CHRID { byID: 0, wIndex: dst, dwSerial };
        let wConsumeItemSerial = req.wConsumeItemSerial;
        if sub == 40 {
            let req = _force_request_clzo {
                wForceSerial: req.wIndexOrSerial,
                idDst,
                byAttackSerial: 0,
                wConsumeItemSerial,
            };
            return self.pc_ForceRequest(slot, &req, out);
        }
        let effect_code = if sub == 41 { EFFECT_SKILL } else { EFFECT_CLASS_SKILL };
        let req = _class_skill_request_clzo {
            wSkillIndex: req.wIndexOrSerial,
            idDst,
            byAttackSerial: 0,
            wConsumeItemSerial,
        };
        self.pc_SkillRequest(slot, effect_code, &req, out);
    }

    /// `[7, 63]` (`UseRecallTeleportItemRequest`, `.c:195121`): a potion on a player by name.
    pub(crate) fn pc_UseRecallTeleportItem(
        &mut self,
        slot: u16,
        payload: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (Some(item), Some(name)) = (payload.get(..4), payload.get(4..21)) else { return };
        let item = _STORAGE_POS_INDIV {
            byStorageCode: item[0],
            wItemSerial: u16::from_le_bytes([item[1], item[2]]),
            byNum: item[3],
        };
        let name = String::from_utf8_lossy(name.split(|b| *b == 0).next().unwrap_or(&[]));
        match self.player_by_name(&name) {
            Some(dst) => self.use_potion(slot, dst, item, out),
            None => self.recall_result(slot, code::NO_SUCH_NAME, out),
        }
    }
}
