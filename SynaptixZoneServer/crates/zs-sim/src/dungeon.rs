//! Battle dungeons: `CDarkHole` (the entrance), `CDarkHoleDungeonQuest` and `CDarkHoleChannel`
//! (`.c:157084-157440`, `.c:257795-260760`, `.c:79175-79540`).
//!
//! A dungeon item opens a hole beside the player for 15 seconds. Whoever goes in is a member of a
//! channel: one layer of the dungeon map with the missions of the script of that item
//! ([`zs_data::dungeon_tables`]). A finished or timed-out dungeon sends everybody back.

use std::sync::Arc;

use zs_data::dungeon_tables::{
    DungeonAction, DungeonArea, DungeonMission, DungeonObject, DungeonQuest, DungeonResult,
    TABLE_DUNGEON,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::_CHRID;
use zs_protocol::world_special_wire::*;

use crate::growth::ExpSource;
use crate::monster::LootDrop;
use crate::store_and_trunk::MAX_DALANT;
use crate::{CMainThread, ClientGateCommand};

const MAX_CHANNEL: usize = 128;
const MAX_QUESTER: usize = 32;
const MAX_PORTAL: usize = 128;
const HOLE_OPEN_MS: u64 = 15_000;
const HOLE_HURRY_MS: u64 = 40_000;
const NEXT_MISSION_WAIT_MS: u64 = 300_000;
const CLOSE_MS: u64 = 10_000;
const NEW_MISSION_NOTICE_MS: u64 = 3_000;
/// `byMapInType` of a player the server moves into, and around in, a dungeon.
const MAP_IN_DUNGEON: u8 = 5;
const MAP_IN_MOVED: u8 = 4;
const MONSTER_DESTROY_GONE: u8 = 1;
const TRAP_DESTROY_DUNGEON: u8 = 4;
const REWARD_REASON: u8 = 2;
const REWARD_FANFARE: u8 = 4;
const MAX_EVENT_ITEMS: usize = 16;
/// Create code of the boxes a dungeon makes: they count for its jobs.
pub(crate) const BOX_OF_DUNGEON: u8 = 5;
/// `_CHRID` of a box nobody threw.
const NOBODY: _CHRID = _CHRID { byID: 0, wIndex: 0, dwSerial: 0 };
/// Everybody of a party has to stand this near to a portal.
const PORTAL_NEAR: f32 = 50.0;

/// Errors of `[35, 202]`, `[35, 204]`, `[35, 206]` and `[35, 208]`.
mod code {
    pub const PLAYED_TOO_LONG: u8 = 28;
    pub const NO_ITEM: u8 = 1;
    pub const WRONG_ITEM: u8 = 2;
    pub const NO_HOLE: u8 = 3;
    pub const HOLE_GONE: u8 = 5;
    pub const NOT_ALLOWED: u8 = 6;
    pub const NO_PLACE: u8 = 7;
    pub const LOADING: u8 = 8;
    pub const NOT_IN_DUNGEON: u8 = 9;
    pub const SPECIAL_MAP: u8 = 11;
    pub const ITEM_LOCKED: u8 = 13;
    pub const BUSY: u8 = 16;
    pub const NO_PARTY: u8 = 17;
    pub const FULL: u8 = 18;
    pub const LEVEL: u8 = 19;
    pub const GUILD_BATTLE: u8 = 20;
    pub const NO_QUEST: u8 = 100;
}

/// Errors of `[8, 2]` for a portal inside a dungeon (`.c:95810-95835`).
mod portal_error {
    pub const OTHER_MAP: u8 = 15;
    pub const NOT_LEADER: u8 = 16;
    pub const CLOSED: u8 = 17;
    pub const NOT_TOGETHER: u8 = 18;
    pub const NO_MISSION: u8 = 8;
}

/// `CDarkHole`.
#[derive(Debug, Clone)]
pub struct CDarkHole {
    pub m_wIndex: u16,
    pub m_dwObjSerial: u32,
    /// Record of the dungeon item.
    pub m_wQuest: u16,
    pub m_wChannel: u16,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwOpenerSerial: u32,
    pub m_wszOpenerName: String,
    close_at: u64,
    hurry_at: u64,
    hurry: bool,
    /// The party the opener leads: the hole closes when it breaks up (`.c:48724`).
    party: Option<u16>,
}

impl CDarkHole {
    fn to_packet(&self) -> _darkhole_create_zocl {
        _darkhole_create_zocl {
            wQuestIndex: self.m_wQuest,
            wIndex: self.m_wIndex,
            dwSerial: self.m_dwObjSerial,
            zPos: float_to_short3(self.m_fCurPos),
            bHurry: self.hurry,
            wszOpenerName: self.m_wszOpenerName.clone(),
            dwOpenerSerial: self.m_dwOpenerSerial,
        }
    }

    fn id(&self) -> _darkhole_destroy_zocl {
        _darkhole_destroy_zocl { wIndex: self.m_wIndex, dwSerial: self.m_dwObjSerial }
    }
}

/// `_dh_player_mgr`.
#[derive(Debug, Clone)]
struct Quester {
    slot: u16,
    serial: u32,
    last_map: u16,
    last_pos: [f32; 3],
    order: u32,
}

/// `_respawn_monster_act`.
#[derive(Debug, Clone)]
struct RespawnRun {
    started: bool,
    last: Option<u64>,
    done: i32,
    /// Slot and serial of the monsters standing now.
    monsters: Vec<Option<(u16, u32)>>,
}

/// `_dh_mission_mgr`.
#[derive(Debug, Clone)]
struct MissionRun {
    index: usize,
    start: u64,
    end: u64,
    add_ms: i64,
    jobs: Vec<(bool, u16)>,
    open: [bool; MAX_PORTAL],
    inner_done: Vec<bool>,
    respawns: Vec<RespawnRun>,
    description: Option<String>,
    complete_msg: Option<String>,
}

impl MissionRun {
    /// `first`: the original never prepares the respawning monsters of the first mission
    /// (`OpenDungeon`, `.c:258519`, does not go through `NextMission`).
    fn new(mission: &DungeonMission, index: usize, now: u64, first: bool) -> Self {
        let respawns = if first { &[][..] } else { &mission.respawns[..] };
        Self {
            index,
            start: now,
            end: now,
            add_ms: 0,
            jobs: vec![(false, 0); mission.jobs.len()],
            open: [false; MAX_PORTAL],
            inner_done: vec![false; mission.inner.len()],
            respawns: respawns
                .iter()
                .map(|r| RespawnRun {
                    started: r.called_by.is_none(),
                    last: None,
                    done: 0,
                    monsters: vec![None; usize::from(r.spawn.count)],
                })
                .collect(),
            description: None,
            complete_msg: None,
        }
    }
}

/// `CDarkHoleChannel`.
#[derive(Debug, Clone)]
pub struct DungeonChannel {
    pub m_wQuest: u16,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    opener: u16,
    opener_serial: u32,
    opener_degree: u8,
    questers: Vec<Quester>,
    leader: Option<u32>,
    next_order: u32,
    start: u64,
    close_at: Option<u64>,
    /// The mission is done; the dungeon waits for the party at a portal.
    waiting: bool,
    notice_at: Option<u64>,
    check_empty: bool,
    /// No `change_monster` happened (`bRealBoss`).
    real_boss: bool,
    run: MissionRun,
}

impl DungeonChannel {
    pub fn members(&self) -> Vec<u16> {
        self.questers.iter().map(|q| q.slot).collect()
    }

    #[cfg(test)]
    pub(crate) fn mission_index(&self) -> usize {
        self.run.index
    }

    fn mission<'a>(&self, quest: &'a DungeonQuest) -> &'a DungeonMission {
        &quest.missions[self.run.index]
    }

    fn limit_ms(&self, quest: &DungeonQuest) -> i64 {
        self.mission(quest).limit_ms as i64 + self.run.add_ms
    }

    fn time_is_over(&self, quest: &DungeonQuest, now: u64) -> bool {
        now.saturating_sub(self.run.start) as i64 > self.limit_ms(quest)
    }

    fn mission_packet(&self, quest: &DungeonQuest, now: u64) -> _darkhole_mission_info_inform_zocl {
        let mission = self.mission(quest);
        let description = self.run.description.as_ref().unwrap_or(&mission.description);
        _darkhole_mission_info_inform_zocl {
            szDescirptCode: description.clone(),
            dwLimTimeSec: (self.limit_ms(quest) / 1000) as u32,
            dwPassTimeSec: (now.saturating_sub(self.run.start) / 1000) as u32,
            byOrder: u8::from(mission.any_job),
            Job: mission
                .jobs
                .iter()
                .zip(&self.run.jobs)
                .map(|(job, (pass, count))| DarkholeJob {
                    byType: u8::from(job.hunt),
                    byTableCode: job.table,
                    wRecordIndex: job.record.unwrap_or(u16::MAX),
                    zNeedCount: job.count as i16,
                    szDescirptCode: job.description.clone(),
                    bPass: *pass,
                    wCurCount: *count,
                })
                .collect(),
        }
    }
}

/// `CDarkHoleDungeonQuest` with the holes.
#[derive(Debug, Clone, Default)]
pub struct DungeonManager {
    /// Only one hole can be open on the whole server (`IsExistDarkHoleOpenGate`, `.c:157434`).
    pub hole: Option<CDarkHole>,
    pub channels: Vec<Option<DungeonChannel>>,
    next_serial: u32,
    next_check: u64,
}

/// What happened in a dungeon (`EM_DH_EVENT`).
pub(crate) enum DungeonEvent {
    /// Monster record and where it died.
    Hunt(u16, [f32; 3]),
    /// Table, record, amount, and where the box was.
    Take(u8, u16, u64, [f32; 3]),
}

fn one_byte(sub: u8) -> RfFrame {
    RfFrame::new(35, sub, vec![0])
}

fn flat_distance(a: [f32; 3], b: [f32; 3]) -> f32 {
    (a[0] - b[0]).hypot(a[2] - b[2])
}

impl CMainThread {
    fn dungeon_quest(&self, record: u16) -> Option<Arc<Vec<Option<DungeonQuest>>>> {
        let quests = self.data_tables.as_ref()?.dungeons.clone();
        quests.get(usize::from(record))?.is_some().then_some(quests)
    }

    fn tell_dungeon(ch: &DungeonChannel, frame: &RfFrame, out: &mut Vec<ClientGateCommand>) {
        for q in &ch.questers {
            Self::send_to(out, q.slot, frame.clone());
        }
    }

    /// The channel the player is in.
    pub fn dungeon_of(&self, slot: u16) -> Option<&DungeonChannel> {
        let at = self.players.get(usize::from(slot))?.m_pDHChannel?;
        self.m_DungeonMgr.channels.get(usize::from(at))?.as_ref()
    }

    /// `pc_DarkHoleOpenRequest` (`.c:79175`), `[35, 201]` -> `[35, 202]` and `[35, 101]`.
    pub fn pc_DarkHoleOpenRequest(
        &mut self,
        slot: u16,
        req: &_darkhole_open_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad && p.m_bMapIn) {
            return;
        }
        if let Err(byRetCode) = self.open_dark_hole(slot, req.dwItemSerial as u16, out) {
            let fail = _darkhole_open_result_zocl {
                byRetCode,
                wHoleIndex: u16::MAX,
                dwHoleSerial: u32::MAX,
            };
            Self::send_to(out, slot, fail.encode());
        }
    }

    fn open_dark_hole(
        &mut self,
        slot: u16,
        serial: u16,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        if self.played_too_long(slot) {
            return Err(code::PLAYED_TOO_LONG);
        }
        let p = &self.players[usize::from(slot)];
        if self.m_DungeonMgr.hole.is_some() {
            return Err(code::NO_HOLE);
        }
        if p.m_DTrade.m_bTrading || !p.m_bLive {
            return Err(code::BUSY);
        }
        if p.m_bInGuildBattle {
            return Err(code::GUILD_BATTLE);
        }
        let item = p.m_dbInven.GetPtrFromSerial(serial).ok_or(code::NO_ITEM)?;
        if item.m_bLock {
            return Err(code::ITEM_LOCKED);
        }
        if item.m_byTableCode != TABLE_DUNGEON {
            return Err(code::WRONG_ITEM);
        }
        let (record, place) = (item.m_wItemIndex, item.m_byStorageIndex);
        let quests = self.dungeon_quest(record).ok_or(code::NO_QUEST)?;
        let quest = quests[usize::from(record)].as_ref().ok_or(code::NO_QUEST)?;
        let map = self
            .maps
            .iter()
            .position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(&quest.map))
            .filter(|&m| self.maps[m].m_pMapSet.m_nMapType == 1)
            .ok_or(code::NO_QUEST)?;
        let channels = &self.m_DungeonMgr.channels;
        let channel = channels.iter().position(Option::is_none).unwrap_or(channels.len());
        let layer = (0..self.maps[map].m_pMapSet.m_nLayerNum.max(1) as u16).find(|&layer| {
            !channels.iter().flatten().any(|c| (c.m_wMapIndex, c.m_wMapLayer) == (map as u16, layer))
        });
        let layer = layer.filter(|_| channel < MAX_CHANNEL).ok_or(code::NO_HOLE)?;
        let p = &self.players[usize::from(slot)];
        if quest.party_only && p.m_wPartyIndex.is_none() {
            return Err(code::NO_PARTY);
        }
        if !(quest.level_min..=quest.level_max).contains(&i32::from(p.m_byLevel)) {
            return Err(code::LEVEL);
        }

        let (at_map, at_layer, pos) = (p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos);
        let (opener_serial, name) = (p.m_dwAvatorSerial, p.m_wszAvatorName.clone());
        let pos = self.rand_pos_in_range(at_map, pos, 10);
        let now = self.now_ms();
        self.m_DungeonMgr.next_serial += 1;
        let hole = CDarkHole {
            m_wIndex: 0,
            m_dwObjSerial: self.m_DungeonMgr.next_serial,
            m_wQuest: record,
            m_wChannel: channel as u16,
            m_wMapIndex: at_map,
            m_wMapLayer: at_layer,
            m_fCurPos: pos,
            m_dwOpenerSerial: opener_serial,
            m_wszOpenerName: name,
            close_at: now + HOLE_OPEN_MS,
            hurry_at: now + HOLE_HURRY_MS,
            hurry: false,
            party: self.party_boss_of(slot).map(|id| id as u16),
        };
        let mut ch = DungeonChannel {
            m_wQuest: record,
            m_wMapIndex: map as u16,
            m_wMapLayer: layer,
            opener: slot,
            opener_serial,
            opener_degree: self.users[usize::from(slot)].m_byUserDgr,
            questers: Vec::new(),
            leader: None,
            next_order: 0,
            start: now,
            close_at: None,
            waiting: false,
            notice_at: None,
            check_empty: false,
            real_boss: true,
            run: MissionRun::new(&quest.missions[quest.start], quest.start, now, true),
        };
        self.fill_dungeon(&ch, out);
        self.start_mission(&mut ch, quest, out);
        if channel == self.m_DungeonMgr.channels.len() {
            self.m_DungeonMgr.channels.push(None);
        }
        self.m_DungeonMgr.channels[channel] = Some(ch);

        let answer = _darkhole_open_result_zocl {
            byRetCode: 0,
            wHoleIndex: hole.m_wIndex,
            dwHoleSerial: hole.m_dwObjSerial,
        };
        let create = hole.to_packet().encode();
        self.m_DungeonMgr.hole = Some(hole);
        if let Some(cmd) = self.circle_report_for_map_pos(at_map, at_layer, pos, None, create) {
            out.push(cmd);
        }
        self.spend_from_bag(slot, place, 1, out);
        // Only the people who may use it hear of a party dungeon (`.c:104030`).
        if quest.party_only {
            for member in self.party_in_circle(slot) {
                Self::send_to(out, member, answer.encode());
            }
        } else if let Some(cmd) =
            self.circle_report_for_map_pos(at_map, at_layer, pos, None, answer.encode())
        {
            out.push(cmd);
        }
        Ok(())
    }

    /// `[35, 203]` -> `[35, 204]` (`.c:79329`).
    pub fn pc_DarkHoleEnterRequest(
        &mut self,
        slot: u16,
        req: &_darkhole_enter_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let byRetCode = self.enter_dark_hole(slot, req, out).err().unwrap_or(0);
        let p = &self.players[usize::from(slot)];
        let answer = _darkhole_enter_result_zocl {
            byRetCode,
            dwHoleSerial: req.dwHoleSerial,
            byMapCode: p.m_wMapIndex as u8,
            zPos: float_to_short3(p.m_fCurPos),
        };
        Self::send_to(out, slot, answer.encode());
    }

    fn enter_dark_hole(
        &mut self,
        slot: u16,
        req: &_darkhole_enter_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        if self.played_too_long(slot) {
            return Err(code::PLAYED_TOO_LONG);
        }
        let p = &self.players[usize::from(slot)];
        if p.m_bInGuildBattle {
            return Err(code::GUILD_BATTLE);
        }
        let hole = self.m_DungeonMgr.hole.as_ref();
        let hole = hole.filter(|h| (h.m_wIndex, h.m_dwObjSerial) == (req.wHoleIndex, req.dwHoleSerial));
        let channel = usize::from(hole.ok_or(code::HOLE_GONE)?.m_wChannel);
        if self.maps.get(usize::from(p.m_wMapIndex)).is_some_and(|m| m.m_pMapSet.m_nMapType != 0) {
            return Err(code::SPECIAL_MAP);
        }
        if !p.m_bMapIn {
            return Err(code::LOADING);
        }
        let ch = self.m_DungeonMgr.channels.get(channel).and_then(Option::as_ref);
        let ch = ch.ok_or(code::HOLE_GONE)?;
        let quests = self.dungeon_quest(ch.m_wQuest).ok_or(code::HOLE_GONE)?;
        let quest = quests[usize::from(ch.m_wQuest)].as_ref().ok_or(code::HOLE_GONE)?;
        if ch.questers.len() as i32 >= quest.max_member {
            return Err(code::FULL);
        }
        if !self.may_enter_dungeon(slot, ch, quest) {
            return Err(code::NOT_ALLOWED);
        }
        let (map, layer) = (ch.m_wMapIndex, ch.m_wMapLayer);
        let start = ch.mission(quest).start_pos.clone();
        let level = i32::from(p.m_byLevel);
        let pos = self.pos_in_dungeon_dummy(map, &start).ok_or(code::NO_PLACE)?;
        if !(quest.level_min..=quest.level_max).contains(&level) {
            return Err(code::LEVEL);
        }
        let p = &self.players[usize::from(slot)];
        let (last_map, last_pos, serial) = (p.m_wMapIndex, p.m_fCurPos, p.m_dwAvatorSerial);
        self.change_map(slot, map, layer, pos, MAP_IN_DUNGEON, out);
        let Some(mut ch) = self.m_DungeonMgr.channels[channel].take() else { return Ok(()) };
        ch.questers.push(Quester { slot, serial, last_map, last_pos, order: ch.next_order });
        ch.next_order += 1;
        self.welcome_quester(slot, &mut ch, quest, out);
        self.players[usize::from(slot)].m_pDHChannel = Some(channel as u16);
        ch.check_empty = true;
        self.m_DungeonMgr.channels[channel] = Some(ch);
        Ok(())
    }

    /// `CanYouEnterHole` (`.c:259658`).
    fn may_enter_dungeon(&self, slot: u16, ch: &DungeonChannel, quest: &DungeonQuest) -> bool {
        let p = &self.players[usize::from(slot)];
        if ch.questers.len() >= MAX_QUESTER || ch.questers.iter().any(|q| q.serial == p.m_dwAvatorSerial)
        {
            return false;
        }
        if quest.party_only {
            let opener = self.players.get(usize::from(ch.opener));
            let there = opener.is_some_and(|o| o.m_dwAvatorSerial == ch.opener_serial);
            return (there && self.party_members(ch.opener).contains(&slot)) || p.m_EP.have(0x32) > 0.0;
        }
        let mine = self.users[usize::from(slot)].m_byUserDgr;
        ch.opener_serial == p.m_dwAvatorSerial
            || match (ch.opener_degree, mine) {
                (a, b) if a == b => true,
                (opener, 0) => opener == 2,
                (0, _) => false,
                _ => true,
            }
    }

    /// What `PushMember` (`.c:259709`) sends.
    fn welcome_quester(
        &self,
        slot: u16,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.now_ms();
        let p = &self.players[usize::from(slot)];
        let serial = p.m_dwAvatorSerial;
        Self::tell_dungeon(ch, &darkhole_new_member(serial, &p.m_wszAvatorName, false), out);
        if ch.opener_serial == serial {
            ch.leader = Some(serial);
        }
        // The original names the opener here, whoever leads (`.c:260098`).
        Self::tell_dungeon(ch, &darkhole_leader_change(ch.opener_serial), out);
        let reward = if ch.opener_serial == serial { &quest.reward_one } else { &quest.reward_other };
        let info = _darkhole_quest_info_inform_zocl {
            szDescirptCode: quest.description.clone(),
            dwLimTimeSec: u32::MAX,
            dwPassTimeSec: (now.saturating_sub(ch.start) / 1000) as u32,
            dRwExp: reward.exp,
            dwRwPvp: reward.pvp as u32,
            dwRwDalant: reward.dalant as u32,
        };
        Self::send_to(out, slot, info.encode());
        Self::send_to(out, slot, ch.mission_packet(quest, now).encode(false));
        let members: Vec<_> = ch
            .questers
            .iter()
            .map(|q| (q.serial, self.players[usize::from(q.slot)].m_wszAvatorName.clone()))
            .collect();
        Self::send_to(out, slot, darkhole_member_info(ch.leader.unwrap_or(u32::MAX), &members));
    }

    /// `[35, 205]` -> `[35, 206]` and `[35, 207]` -> `[35, 208]` (`.c:79442`).
    pub fn pc_DarkHoleExitRequest(
        &mut self,
        slot: u16,
        cleared: bool,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else { return };
        let home = self.dungeon_of(slot).and_then(|ch| {
            let inside = p.m_wMapIndex == ch.m_wMapIndex;
            ch.questers.iter().find(|q| q.slot == slot && inside).map(|q| (q.last_map, q.last_pos))
        });
        let byRetCode = if home.is_some() { 0 } else { code::NOT_IN_DUNGEON };
        if let Some((map, pos)) = home {
            self.change_map(slot, map, 0, pos, MAP_IN_MOVED, out);
            self.leave_dungeon(slot, false, out);
        }
        let p = &self.players[usize::from(slot)];
        let answer = _darkhole_out_result_zocl {
            byRetCode,
            wTarMapIndex: p.m_wMapIndex,
            zTarPos: float_to_short3(p.m_fCurPos),
        };
        Self::send_to(out, slot, answer.encode(if cleared { 208 } else { 206 }));
    }

    /// `[35, 210]` -> `[35, 211]`: nobody can go back in (`IsReEnterable`, `.c:259590`).
    pub fn pc_DarkHoleAnswerReenterRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            let tired = self.played_too_long(slot);
            let code = if tired { code::PLAYED_TOO_LONG } else { code::HOLE_GONE };
            Self::send_to(out, slot, RfFrame::new(35, 211, vec![code]));
        }
    }

    /// `ClearMember` (`.c:259759`). Returns where the player came from.
    pub(crate) fn leave_dungeon(
        &mut self,
        slot: u16,
        disconnect: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<(u16, [f32; 3])> {
        let at = usize::from(self.players[usize::from(slot)].m_pDHChannel.take()?);
        let mut ch = self.m_DungeonMgr.channels.get_mut(at)?.take()?;
        let home = self.drop_quester(&mut ch, slot, disconnect, out);
        self.m_DungeonMgr.channels[at] = Some(ch);
        home
    }

    fn drop_quester(
        &mut self,
        ch: &mut DungeonChannel,
        slot: u16,
        disconnect: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<(u16, [f32; 3])> {
        self.players[usize::from(slot)].m_pDHChannel = None;
        let at = ch.questers.iter().position(|q| q.slot == slot)?;
        let gone = ch.questers.remove(at);
        self.destroy_traps_with(slot, TRAP_DESTROY_DUNGEON, out);
        Self::tell_dungeon(ch, &darkhole_out_of_member(gone.serial, disconnect), out);
        if ch.leader == Some(gone.serial) {
            ch.leader = ch.questers.iter().min_by_key(|q| q.order).map(|q| q.serial);
            if ch.leader.is_some() {
                Self::tell_dungeon(ch, &darkhole_leader_change(ch.opener_serial), out);
            }
        }
        Some((gone.last_map, gone.last_pos))
    }

    /// A random place in a dummy of the dungeon map.
    fn pos_in_dungeon_dummy(&mut self, map: u16, dummy: &str) -> Option<[f32; 3]> {
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let map = self.maps.get(usize::from(map))?;
        Some(map.rand_pos_in(map.dungeon_dummy(dummy)?, a, b))
    }

    fn pos_in_dungeon_area(&mut self, map: u16, area: &DungeonArea) -> Option<[f32; 3]> {
        let at = self.m_CombatRng.next_range_u32((area.len() as u32).max(1)) as usize;
        self.pos_in_dungeon_dummy(map, area.get(at)?)
    }

    fn in_mission_area(&self, map: u16, area: Option<&str>, pos: [f32; 3]) -> bool {
        let Some(area) = area else { return true };
        self.maps
            .get(usize::from(map))
            .is_some_and(|m| m.dungeon_dummy(area).is_none_or(|d| m.is_in_dummy(d, pos)))
    }

    /// The living monsters of the layer inside the area of the mission.
    fn dungeon_monsters(&self, ch: &DungeonChannel, area: Option<&str>) -> Vec<u16> {
        self.active_monster_slots
            .iter()
            .copied()
            .filter(|&m| {
                let m = &self.monsters[usize::from(m)];
                m.m_bLive
                    && (m.m_wMapIndex, m.m_wMapLayer) == (ch.m_wMapIndex, ch.m_wMapLayer)
                    && self.in_mission_area(ch.m_wMapIndex, area, m.m_fCurPos)
            })
            .collect()
    }

    /// `CreateMonster` (`.c:258706`): the monsters that belong to the map.
    fn fill_dungeon(&mut self, ch: &DungeonChannel, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.clone() else { return };
        let mut groups = Vec::new();
        if let Some(map) = self.maps.get(usize::from(ch.m_wMapIndex)) {
            for block in &map.m_pMonBlock {
                for active in block.active_sets.first().into_iter().flatten() {
                    if let Some(rec) = tables.find_monster_record_by_code(&active.m_strCode) {
                        groups.push((rec.m_dwIndex as u16, active.clone(), block.dummies.clone()));
                    }
                }
            }
        }
        for (monster, active, dummies) in groups {
            if dummies.is_empty() || active.m_dwRegenProp <= self.m_CombatRng.next_range_u32(100) {
                continue;
            }
            for _ in 0..active.m_dwRegenLimNum {
                let at = self.m_CombatRng.next_range_u32(dummies.len() as u32) as usize;
                let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
                let place = &dummies[at];
                if let Some(map) = self.maps.get(usize::from(ch.m_wMapIndex)).filter(|_| place.m_bPosAble)
                {
                    let pos = map.rand_pos_in(place, a, b);
                    self.spawn_on_layer(ch.m_wMapIndex, ch.m_wMapLayer, monster, pos, None, None, out);
                }
            }
        }
    }

    /// `CreateRepMonster` or `CreateItemBox` for one object of a script.
    fn put_dungeon_object(
        &mut self,
        ch: &DungeonChannel,
        object: &DungeonObject,
        pos: [f32; 3],
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        let monster = match object {
            DungeonObject::Monster(m) => *m,
            DungeonObject::Group(list) => {
                *list.get(self.m_CombatRng.next_range_u32((list.len() as u32).max(1)) as usize)?
            }
            DungeonObject::Item { table, index } => {
                let drop = LootDrop { table_code: *table, item_index: *index, dur: 1, sockets: 0 };
                let mut item = crate::monster::loot_item(self.data_tables.as_deref(), &drop);
                item.m_dwLv = 0x0FFF_FFFF;
                self.CreateItemBox_OnLayer(
                    item, None, None, NOBODY, 3, BOX_OF_DUNGEON, ch.m_wMapIndex, ch.m_wMapLayer, pos,
                    false, out,
                );
                return None;
            }
        };
        self.spawn_on_layer(ch.m_wMapIndex, ch.m_wMapLayer, monster, pos, None, None, out)
    }

    /// `AddMonster`, `ChangeMonster` and `ShareItemToMonster` of the current mission.
    fn start_mission(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mission = ch.mission(quest);
        for add in &mission.add_monsters {
            // The block picks one dummy for the whole group (`.c:259002`).
            let at = self.m_CombatRng.next_range_u32((add.area.len() as u32).max(1)) as usize;
            let Some(dummy) = add.area.get(at) else { continue };
            for _ in 0..add.count {
                if let Some(pos) = self.pos_in_dungeon_dummy(ch.m_wMapIndex, dummy) {
                    if !matches!(add.object, DungeonObject::Item { .. }) {
                        self.put_dungeon_object(ch, &add.object, pos, out);
                    }
                }
            }
        }
        let area = mission.area.as_deref();
        for change in &mission.changes {
            // Every monster of the area becomes the second one (`.c:258843`).
            if self.m_CombatRng.next_range_u32(100) as i32 > change.percent {
                continue;
            }
            ch.real_boss = false;
            if change.description.is_some() {
                ch.run.description.clone_from(&change.description);
            }
            if change.complete_msg.is_some() {
                ch.run.complete_msg.clone_from(&change.complete_msg);
            }
            for m in self.dungeon_monsters(ch, area) {
                let pos = self.monsters[usize::from(m)].m_fSpawnPos;
                self.despawn_monster(m, MONSTER_DESTROY_GONE, out);
                self.spawn_on_layer(ch.m_wMapIndex, ch.m_wMapLayer, change.to, pos, None, None, out);
            }
        }
        for (table, index, count, carrier) in &mission.loot_items {
            let mut carriers: Vec<u16> = self
                .dungeon_monsters(ch, area)
                .into_iter()
                .filter(|&m| carrier.is_monster(self.monsters[usize::from(m)].m_wRecIndex))
                .collect();
            for _ in 0..carriers.len() {
                let n = carriers.len() as u32;
                let (a, b) = (self.m_CombatRng.next_range_u32(n), self.m_CombatRng.next_range_u32(n));
                carriers.swap(a as usize, b as usize);
            }
            for &m in carriers.iter().cycle().take(*count as usize) {
                let bag = &mut self.monsters[usize::from(m)].m_EventItems;
                if bag.len() < MAX_EVENT_ITEMS {
                    bag.push((*table, *index));
                }
            }
        }
    }

    fn next_mission(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        index: usize,
        out: &mut Vec<ClientGateCommand>,
    ) {
        ch.run = MissionRun::new(&quest.missions[index], index, self.now_ms(), false);
        ch.waiting = false;
        self.start_mission(ch, quest, out);
    }

    /// `CheckEvent` (`.c:258129`): true when the event counted for a job of the dungeon.
    pub(crate) fn dungeon_event(
        &mut self,
        slot: u16,
        event: &DungeonEvent,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(at) = self.players[usize::from(slot)].m_pDHChannel.map(usize::from) else {
            return false;
        };
        let Some(mut ch) = self.m_DungeonMgr.channels.get_mut(at).and_then(Option::take) else {
            return false;
        };
        let counted = self.dungeon_quest(ch.m_wQuest).is_some_and(|quests| {
            quests[usize::from(ch.m_wQuest)]
                .as_ref()
                .is_some_and(|quest| self.count_dungeon_event(&mut ch, quest, event, out))
        });
        self.m_DungeonMgr.channels[at] = Some(ch);
        counted
    }

    fn count_dungeon_event(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        event: &DungeonEvent,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if ch.waiting || ch.close_at.is_some() {
            return false;
        }
        let mission = ch.mission(quest);
        let (hunt, table, record, count, pos) = match *event {
            DungeonEvent::Hunt(monster, pos) => (true, u8::MAX, monster, 1, pos),
            DungeonEvent::Take(table, index, amount, pos) => (false, table, index, amount, pos),
        };
        let mut counted = false;
        for (i, job) in mission.jobs.iter().enumerate() {
            if ch.run.jobs[i].0 || job.hunt != hunt {
                continue;
            }
            let fits = match job.record {
                Some(wanted) => job.table == table && wanted == record,
                // Objects that cannot walk do not count as "any" (`.c:258189`).
                None => !hunt || self.monster_can_move(record),
            };
            if fits {
                ch.run.jobs[i].1 = ch.run.jobs[i].1.wrapping_add(count as u16);
                Self::tell_dungeon(ch, &darkhole_job_count(i as u8, ch.run.jobs[i].1), out);
                counted = true;
            }
        }
        if hunt {
            for (monster, action) in mission.responds.iter().filter(|(m, _)| *m == record) {
                debug_assert_eq!(*monster, record);
                match action {
                    DungeonAction::Spawn(spawn) => {
                        let at = self.m_CombatRng.next_range_u32((spawn.area.len() as u32).max(1));
                        let dummy = spawn.area.get(at as usize);
                        for _ in 0..spawn.count {
                            let to = match dummy {
                                Some(dummy) => self.pos_in_dungeon_dummy(ch.m_wMapIndex, dummy),
                                None => Some(self.rand_pos_in_range(ch.m_wMapIndex, pos, 50)),
                            };
                            if let Some(to) = to {
                                self.put_dungeon_object(ch, &spawn.object, to, out);
                            }
                        }
                    }
                    DungeonAction::Message(msg) => {
                        Self::tell_dungeon(ch, &darkhole_text(18, msg), out);
                    }
                    DungeonAction::CallRespawn(_) => {}
                }
            }
        }
        for (object, seconds, msg) in &mission.add_time {
            let hit = match object {
                DungeonObject::Item { table: t, index } => (*t, *index) == (table, record),
                // The original compares only the record number, for items too (`.c:258305`).
                monsters => monsters.is_monster(record),
            };
            if hit {
                ch.run.add_ms += 1000 * i64::from(*seconds);
                let total = (ch.limit_ms(quest) / 1000) as u32;
                Self::tell_dungeon(ch, &darkhole_add_time(*seconds, total, msg.as_deref()), out);
            }
        }
        counted
    }

    fn monster_can_move(&self, record: u16) -> bool {
        self.data_tables
            .as_deref()
            .and_then(|t| t.decode_monster_record(usize::from(record)))
            .is_some_and(|m| m.m_fMovSpd != 0.0 || m.m_fWarMovSpd != 0.0)
    }

    /// The hole every tick and the channels every second (`CheckQuestOnLoop`, `.c:257899`).
    pub(crate) fn tick_dungeons(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        if let Some(hole) = &mut self.m_DungeonMgr.hole {
            let party_gone = hole.party.is_some_and(|id| {
                self.parties.get(usize::from(id)).is_none_or(|p| p.m_members.is_empty())
            });
            let channel = self.m_DungeonMgr.channels.get(usize::from(hole.m_wChannel));
            if now > hole.close_at || party_gone || channel.is_none_or(Option::is_none) {
                self.close_dark_hole(out);
            } else if !hole.hurry && hole.hurry_at < now {
                hole.hurry = true;
                let (map, layer, pos) = (hole.m_wMapIndex, hole.m_wMapLayer, hole.m_fCurPos);
                let frame = hole.id().encode_state_change(true);
                out.extend(self.circle_report_for_map_pos(map, layer, pos, None, frame));
            }
        }
        if now < self.m_DungeonMgr.next_check {
            return;
        }
        self.m_DungeonMgr.next_check = now + 1000;
        for at in 0..self.m_DungeonMgr.channels.len() {
            let Some(mut ch) = self.m_DungeonMgr.channels[at].take() else { continue };
            let quests = self.dungeon_quest(ch.m_wQuest);
            let quest = quests.as_ref().and_then(|q| q[usize::from(ch.m_wQuest)].as_ref());
            if quest.is_some_and(|quest| self.dungeon_loop(&mut ch, quest, now, out)) {
                self.m_DungeonMgr.channels[at] = Some(ch);
            }
        }
    }

    /// `CDarkHole::Destroy` (`.c:157124`).
    fn close_dark_hole(&mut self, out: &mut Vec<ClientGateCommand>) {
        let Some(hole) = self.m_DungeonMgr.hole.take() else { return };
        let frame = hole.id().encode();
        let quests = self.dungeon_quest(hole.m_wQuest);
        let quest = quests.as_ref().and_then(|q| q[usize::from(hole.m_wQuest)].as_ref());
        if let Some(Some(ch)) = self.m_DungeonMgr.channels.get_mut(usize::from(hole.m_wChannel)) {
            ch.check_empty = true;
            if quest.is_some_and(|q| q.party_only) {
                let opener = ch.opener;
                for member in self.party_members(opener) {
                    Self::send_to(out, member, frame.clone());
                }
                return;
            }
            Self::tell_dungeon(ch, &frame, out);
        }
        out.extend(self.circle_report_for_map_pos(
            hole.m_wMapIndex,
            hole.m_wMapLayer,
            hole.m_fCurPos,
            None,
            frame,
        ));
    }

    /// `CDarkHoleChannel::OnLoop` (`.c:258040`). False when the channel is closed.
    fn dungeon_loop(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        now: u64,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if ch.check_empty && ch.questers.is_empty() {
            ch.close_at = Some(now.saturating_sub(1));
        }
        if let Some(close_at) = ch.close_at {
            // The original sends everybody home at the first loop after the end, and only then
            // waits for the closing time (`.c:258052`).
            for q in ch.questers.clone() {
                if self.players[usize::from(q.slot)].m_bLive {
                    self.change_map(q.slot, q.last_map, 0, q.last_pos, MAP_IN_MOVED, out);
                    Self::send_to(out, q.slot, moved_by_server(q.last_map, q.last_pos));
                    self.drop_quester(ch, q.slot, false, out);
                } else {
                    self.drop_quester(ch, q.slot, false, out);
                    self.revive_at(q.slot, q.last_map, q.last_pos, out);
                }
            }
            if now >= close_at {
                self.empty_dungeon(ch, out);
                return false;
            }
            return true;
        }
        if ch.waiting {
            if now.saturating_sub(ch.run.end) > NEXT_MISSION_WAIT_MS {
                Self::tell_dungeon(ch, &one_byte(16), out);
                ch.close_at = Some(now + CLOSE_MS);
            }
            if ch.time_is_over(quest, now) {
                Self::tell_dungeon(ch, &one_byte(16), out);
                ch.close_at = Some(now + 3);
                return true;
            }
        } else {
            self.check_mission(ch, quest, now, out);
        }
        for q in ch.questers.clone() {
            let p = &self.players[usize::from(q.slot)];
            let there = p.m_bLoad
                && p.m_dwAvatorSerial == q.serial
                && (p.m_wMapIndex, p.m_wMapLayer) == (ch.m_wMapIndex, ch.m_wMapLayer);
            if !there {
                self.drop_quester(ch, q.slot, false, out);
            }
        }
        self.check_inner_events(ch, quest, out);
        self.check_respawns(ch, quest, now, out);
        if ch.notice_at.is_some_and(|at| now > at) {
            ch.notice_at = None;
            Self::tell_dungeon(ch, &ch.mission_packet(quest, now).encode(true), out);
        }
        true
    }

    /// `CheckCurrentMission` (`.c:259068`).
    fn check_mission(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        now: u64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mission = ch.mission(quest);
        for (i, job) in mission.jobs.iter().enumerate() {
            if ch.run.jobs[i].0 {
                continue;
            }
            let passed = if job.count >= 1 {
                i32::from(ch.run.jobs[i].1) >= job.count
            } else {
                let left = self.dungeon_monsters(ch, mission.area.as_deref());
                !left.iter().any(|&m| {
                    let m = &self.monsters[usize::from(m)];
                    job.record.map_or(m.m_fMovSpd > 0.0 || m.m_fWarMovSpd > 0.0, |r| r == m.m_wRecIndex)
                })
            };
            if !passed {
                continue;
            }
            ch.run.jobs[i].0 = true;
            Self::tell_dungeon(ch, &RfFrame::new(35, 9, vec![i as u8]), out);
            for portal in self.dungeon_portals(ch.m_wMapIndex, |code| job.portals.iter().any(|p| p == code))
            {
                ch.run.open[usize::from(portal)] = true;
                Self::tell_dungeon(ch, &darkhole_open_portal(portal.into()), out);
            }
        }
        let mut jobs = ch.run.jobs.iter().map(|j| j.0);
        let done = if mission.any_job { jobs.any(|j| j) } else { jobs.all(|j| j) };
        if !done {
            if ch.time_is_over(quest, now) {
                Self::tell_dungeon(ch, &one_byte(16), out);
                ch.close_at = Some(now + CLOSE_MS);
            }
            return;
        }
        let msg = ch.run.complete_msg.as_ref().unwrap_or(&mission.complete_msg);
        Self::tell_dungeon(ch, &darkhole_text(10, msg), out);
        match mission.result {
            DungeonResult::Complete => {
                Self::tell_dungeon(ch, &one_byte(11), out);
                self.reward_dungeon(ch, quest, out);
                ch.close_at = Some(now + CLOSE_MS);
                self.tame_monsters(ch, mission, now + 3_000);
            }
            DungeonResult::Portal => {
                ch.run.open = [true; MAX_PORTAL];
                let gates = self.dungeon_portals(ch.m_wMapIndex, |code| {
                    mission.gates.iter().any(|gate| code.starts_with(gate.as_str()))
                });
                Self::tell_dungeon(ch, &darkhole_open_all_portals(&gates), out);
                ch.waiting = true;
                ch.run.end = now;
                self.tame_monsters(ch, mission, now + 5_000);
            }
            DungeonResult::Next(index) => {
                self.next_mission(ch, quest, index, out);
                Self::tell_dungeon(ch, &ch.mission_packet(quest, now).encode(true), out);
            }
            DungeonResult::Wait => {
                ch.waiting = true;
                ch.run.end = now;
            }
        }
    }

    fn dungeon_portals(&self, map: u16, wanted: impl Fn(&str) -> bool) -> Vec<u8> {
        let portals = self.maps.get(usize::from(map)).map_or(&[][..], |m| &m.m_pPortal[..]);
        portals
            .iter()
            .take(MAX_PORTAL)
            .enumerate()
            .filter(|(_, p)| p.dummy.as_ref().is_some_and(|d| wanted(&d.m_szCode)))
            .map(|(i, _)| i as u8)
            .collect()
    }

    /// `ChangeMonsterApparition` (`.c:259262`): the rest only misses now, and vanishes soon.
    fn tame_monsters(&mut self, ch: &DungeonChannel, mission: &DungeonMission, gone_at: u64) {
        for m in self.dungeon_monsters(ch, mission.area.as_deref()) {
            let m = &mut self.monsters[usize::from(m)];
            if m.m_fMovSpd > 0.0 || m.m_fWarMovSpd > 0.0 {
                m.m_bApparition = true;
                m.m_u64VanishMs = Some(gone_at);
            }
        }
    }

    /// `CheckInnerEventDummy` (`.c:259307`).
    fn check_inner_events(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mission = ch.mission(quest);
        for (i, (area, action)) in mission.inner.iter().enumerate() {
            let map = &self.maps[usize::from(ch.m_wMapIndex)];
            let inside = |pos: [f32; 3]| {
                area.iter().filter_map(|a| map.dungeon_dummy(a)).any(|d| map.is_in_dummy(d, pos))
            };
            let reached = !ch.run.inner_done[i]
                && ch.questers.iter().any(|q| {
                    let p = &self.players[usize::from(q.slot)];
                    p.m_bMapIn && p.m_wMapIndex == ch.m_wMapIndex && inside(p.m_fCurPos)
                });
            if !reached {
                continue;
            }
            ch.run.inner_done[i] = true;
            match action {
                DungeonAction::Message(msg) => {
                    Self::tell_dungeon(ch, &darkhole_text(18, msg), out);
                }
                DungeonAction::CallRespawn(name) => {
                    for (respawn, run) in mission.respawns.iter().zip(&mut ch.run.respawns) {
                        run.started |= respawn.called_by.as_ref() == Some(name);
                    }
                }
                DungeonAction::Spawn(spawn) => {
                    let at = self.m_CombatRng.next_range_u32((spawn.area.len() as u32).max(1));
                    let Some(dummy) = spawn.area.get(at as usize) else { continue };
                    for _ in 0..spawn.count {
                        if let Some(pos) = self.pos_in_dungeon_dummy(ch.m_wMapIndex, dummy) {
                            self.put_dungeon_object(ch, &spawn.object, pos, out);
                        }
                    }
                }
            }
        }
    }

    /// `CheckRespawnMonster` (`.c:259485`).
    fn check_respawns(
        &mut self,
        ch: &mut DungeonChannel,
        quest: &DungeonQuest,
        now: u64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mut runs = std::mem::take(&mut ch.run.respawns);
        for (respawn, run) in ch.mission(quest).respawns.iter().zip(&mut runs) {
            if run.last.is_some_and(|last| now.saturating_sub(last) < respawn.term_ms) {
                continue;
            }
            run.last = Some(now);
            if !run.started || (respawn.limit > 0 && run.done >= respawn.limit) {
                continue;
            }
            for i in 0..run.monsters.len() {
                let alive = run.monsters[i].is_some_and(|(slot, serial)| {
                    let m = &self.monsters[usize::from(slot)];
                    m.m_bLive && m.m_dwObjSerial == serial
                });
                if alive {
                    continue;
                }
                let Some(pos) = self.pos_in_dungeon_area(ch.m_wMapIndex, &respawn.spawn.area) else {
                    continue;
                };
                let Some(slot) = self.put_dungeon_object(ch, &respawn.spawn.object, pos, out) else {
                    continue;
                };
                run.monsters[i] = Some((slot, self.monsters[usize::from(slot)].m_dwObjSerial));
                run.done += 1;
                // Without a limit this is one monster each time, too (`.c:259572`).
                if run.done >= respawn.limit {
                    break;
                }
            }
        }
        ch.run.respawns = runs;
    }

    /// `_Reward` (`.c:258634`) and `Reward_DarkDungeon` (`.c:99100`).
    fn reward_dungeon(
        &mut self,
        ch: &DungeonChannel,
        quest: &DungeonQuest,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(tables) = self.data_tables.clone() else { return };
        let present: Vec<Quester> = ch
            .questers
            .iter()
            .filter(|q| {
                let p = &self.players[usize::from(q.slot)];
                p.m_bLoad && p.m_bLive && p.m_dwAvatorSerial == q.serial
            })
            .cloned()
            .collect();
        for q in &present {
            let reward =
                if q.serial == ch.opener_serial { &quest.reward_one } else { &quest.reward_other };
            let race_sex = self.players[usize::from(q.slot)].m_byRaceCode;
            let high = self.m_CombatRng.next_range_u32(0x8000) << 16;
            let mut roll = high + self.m_CombatRng.next_range_u32(0x8000);
            if !ch.real_boss {
                roll = roll.wrapping_mul(10);
            }
            let rate = reward.items.iter().map(|i| i.give_percent).filter(|p| roll <= *p).min();
            let items: Vec<_> = reward
                .items
                .iter()
                .filter(|i| Some(i.give_percent) == rate)
                .filter(|i| {
                    let proto = tables.get_item_proto(i.table, i.index);
                    proto.is_none_or(|p| p.allows_race_sex(race_sex))
                })
                .collect();
            let mut won = None;
            if !items.is_empty() && !self.played_too_long(q.slot) {
                let at = self.m_CombatRng.next_range_u32(items.len() as u32) as usize;
                let item = items[at];
                won = Some((item.table, item.index));
                let what = (item.table, item.index, u64::from(item.dur));
                self.give_full_item(q.slot, what, REWARD_REASON, REWARD_FANFARE, out);
            }
            if reward.dalant != 0 {
                let dalant = (f64::from(reward.dalant) * self.play_time_rate(q.slot)) as i32;
                let p = &mut self.players[usize::from(q.slot)];
                p.m_dwDalant = p.m_dwDalant.saturating_add_signed(dalant).min(MAX_DALANT);
                self.send_money(q.slot, out);
            }
            if reward.exp > 0.0 {
                self.alter_exp(q.slot, reward.exp, ExpSource::Quest, out);
            }
            if reward.pvp != 0 {
                self.alter_pvp_point(q.slot, reward.pvp.into(), out);
            }
            let (table, index) = won.unwrap_or((0, 0));
            let frame = darkhole_reward_message(won.is_some(), q.serial, table, index);
            for member in &present {
                Self::send_to(out, member.slot, frame.clone());
            }
        }
    }

    /// `CloseDungeon` (`.c:258549`).
    fn empty_dungeon(&mut self, ch: &DungeonChannel, out: &mut Vec<ClientGateCommand>) {
        Self::tell_dungeon(ch, &one_byte(12), out);
        self.return_towers_of_layer(ch.m_wMapIndex, ch.m_wMapLayer, out);
        for m in self.dungeon_monsters(ch, None) {
            self.despawn_monster(m, MONSTER_DESTROY_GONE, out);
        }
        for bx in &mut self.m_ItemBoxes {
            // The layer starts clean for the next party.
            if bx.m_bLive && (bx.m_wMapIndex, bx.m_wMapLayer) == (ch.m_wMapIndex, ch.m_wMapLayer) {
                bx.m_bLive = false;
            }
        }
    }

    /// A portal inside a dungeon (`.c:95808`). `Ok(None)` outside of one.
    pub(crate) fn dungeon_portal_layer(
        &self,
        slot: u16,
        target: u16,
        portal: u8,
        portal_pos: [f32; 3],
    ) -> Result<Option<u16>, u8> {
        let Some(ch) = self.dungeon_of(slot) else { return Ok(None) };
        if ch.m_wMapIndex != target {
            return Err(portal_error::OTHER_MAP);
        }
        if ch.leader != Some(self.players[usize::from(slot)].m_dwAvatorSerial) {
            return Err(portal_error::NOT_LEADER);
        }
        if !ch.waiting || !ch.run.open.get(usize::from(portal)).is_some_and(|o| *o) {
            return Err(portal_error::CLOSED);
        }
        let near = |q: &Quester| {
            flat_distance(self.players[usize::from(q.slot)].m_fCurPos, portal_pos) <= PORTAL_NEAR
        };
        if !ch.questers.iter().all(near) {
            return Err(portal_error::NOT_TOGETHER);
        }
        Ok(Some(ch.m_wMapLayer))
    }

    /// `SearchMissionFromPos` (`.c:259934`).
    pub(crate) fn dungeon_mission_at(&self, slot: u16, pos: [f32; 3]) -> Result<usize, u8> {
        self.dungeon_of(slot)
            .and_then(|ch| {
                let quests = self.dungeon_quest(ch.m_wQuest)?;
                let quest = quests[usize::from(ch.m_wQuest)].as_ref()?;
                quest.missions.iter().position(|m| {
                    m.area.is_some() && self.in_mission_area(ch.m_wMapIndex, m.area.as_deref(), pos)
                })
            })
            .ok_or(portal_error::NO_MISSION)
    }

    /// The leader went through: the next mission starts and the others follow
    /// (`GotoNextMissionByPosition`, `NextMissionOtherQuester`, `.c:258332`).
    pub(crate) fn dungeon_goes_on(
        &mut self,
        slot: u16,
        mission: usize,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(at) = self.players[usize::from(slot)].m_pDHChannel.map(usize::from) else { return };
        let Some(mut ch) = self.m_DungeonMgr.channels.get_mut(at).and_then(Option::take) else {
            return;
        };
        if let Some(quests) = self.dungeon_quest(ch.m_wQuest) {
            if let Some(quest) = quests[usize::from(ch.m_wQuest)].as_ref() {
                self.next_mission(&mut ch, quest, mission, out);
                ch.notice_at = Some(self.now_ms() + NEW_MISSION_NOTICE_MS);
                let leader_pos = self.players[usize::from(slot)].m_fCurPos;
                let start = quest.missions[mission].start_pos.clone();
                for q in ch.questers.iter().filter(|q| q.slot != slot) {
                    let pos = self.pos_in_dungeon_dummy(ch.m_wMapIndex, &start).unwrap_or(leader_pos);
                    self.change_map(q.slot, ch.m_wMapIndex, ch.m_wMapLayer, pos, MAP_IN_MOVED, out);
                    Self::send_to(out, q.slot, moved_by_server(ch.m_wMapIndex, pos));
                }
            }
        }
        self.m_DungeonMgr.channels[at] = Some(ch);
    }

    /// A GM finishes the current mission (`.c:93385`).
    pub(crate) fn gm_finish_mission(&mut self, slot: u16) -> bool {
        let Some(at) = self.players[usize::from(slot)].m_pDHChannel else { return false };
        let Some(Some(ch)) = self.m_DungeonMgr.channels.get_mut(usize::from(at)) else { return false };
        ch.run.jobs.iter_mut().for_each(|j| j.0 = true);
        ch.run.open = [true; MAX_PORTAL];
        true
    }

    /// `[35, 104]` for a player who arrives near the open hole.
    pub(crate) fn send_dark_hole_to(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if let Some(hole) = &self.m_DungeonMgr.hole {
            if (hole.m_wMapIndex, hole.m_wMapLayer) == (p.m_wMapIndex, p.m_wMapLayer) {
                Self::send_to(out, slot, hole.to_packet().encode_fix_position());
            }
        }
    }

    /// The items a dungeon gave a monster to carry fall when it dies (`.c:145805`).
    pub(crate) fn drop_event_items(
        &mut self,
        monster: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let m = &mut self.monsters[usize::from(monster)];
        let items = std::mem::take(&mut m.m_EventItems);
        let (map, layer, pos) = (m.m_wMapIndex, m.m_wMapLayer, m.m_fCurPos);
        let Some(tables) = self.data_tables.clone() else { return };
        for (table, index) in items {
            let most = tables.get_item_proto(table, index).map_or(0, |p| p.max_upgrade_sockets);
            let sockets = match most {
                0 => 0,
                n => self.m_CombatRng.next_range_u32(n.into()) as u8 + 1,
            };
            let dur = tables.GetItemDurPoint(table, index);
            let drop = LootDrop { table_code: table, item_index: index, dur, sockets };
            let item = crate::monster::loot_item(Some(&tables), &drop);
            self.CreateItemBox_OnLayer(
                item, None, None, NOBODY, 3, BOX_OF_DUNGEON, map, layer, pos, false, out,
            );
        }
    }
}

/// `[4, 29]` with `byMapInType` 4.
fn moved_by_server(map: u16, pos: [f32; 3]) -> RfFrame {
    crate::guild_battle::recall_result(map, pos, MAP_IN_MOVED)
}
