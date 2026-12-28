//! Guild battles for the gravity stone: proposal, schedule, the fight and the rewards.
//!
//! Native provenance (`.exe.c`): proposal and answer `CGuild::Manage*GuildBattle`
//! (`.c:252760-252960`, `253595`, `253959`), lists `CPossibleBattleGuildListManager` (`.c:425905`),
//! `CGuildBattleRankManager`, `CGuildBattleReservedScheduleListManager` (`.c:427509`), schedule
//! `CGuildBattleSchedule::Set` (22 start hours, always on the next day, 30 minutes),
//! battle `CNormalGuildBattle*` (`.c:437230-445632`), stone `CGravityStone` (`.c:157480-157790`),
//! points `CGravityStoneRegener` (`.c:136980-137210`) and goals `CCircleZone` (`.c:136370-136500`).
//!
//! Unknown: how the stored procedures of the original order the ranking list. Here it is the
//! score (3 for a win, 1 for a draw), then the number of wins.

#![allow(non_snake_case)]

use zs_db::{current_unix_u32, PersistedGuildBattle};
use zs_protocol::frame::RfFrame;
use zs_protocol::guild_wire::*;

use zs_protocol::summon_wire::OBJ_ID_ANIMUS;

use crate::battle::OBJ_ID_PLAYER;
use crate::clock::LocalTime;
use crate::guild::{BattleRequest, CLASS_COMMITTEE, CLASS_MASTER};
use crate::{CMainThread, ClientGateCommand};

/// Gold that each side pays, and that comes back after a draw or a refusal.
pub const BATTLE_COST_GOLD: f64 = 5_000.0;
const BATTLE_REWARD_GOLD: f64 = 10_000.0;
const BATTLE_REWARD_ITEM: &str = "iyscr01";
const MAX_BATTLE_MEMBERS: u32 = 50;
/// Hours from 1 to 22 can be booked.
const LAST_START_HOUR: u32 = 22;
const LIST_LINES: usize = 4;
const RANK_LINES: usize = 10;
const MAX_SCHEDULE_PAGES: usize = 6;

const NOTIFY_SEC: i64 = 600;
const ASK_JOIN_SEC: i64 = 300;
const COUNT_DOWN_SEC: i64 = 60;
const BATTLE_SEC: i64 = 1_800;
const DIVIDE_SEC: i64 = 8;
const RETURN_SEC: i64 = 8;
const ROUND_START_SEC: i64 = 60;
const ROUND_RETURN_SEC: i64 = 5;
const STONE_CARRY_SEC: i64 = 120;

const REGEN_REACH: f32 = 100.0;
const PICK_UP_REACH: f32 = 30.0;
const GOAL_REACH: f32 = 200.0;
const DROP_MIN: f32 = 100.0;
const DROP_MAX: f32 = 300.0;

const KILL_POINTS: u32 = 10;
const GOAL_POINTS: u32 = 100;

/// `byMapOutType` at the start of a battle and after a goal.
const MAP_IN_BATTLE: u8 = 6;
const MAP_IN_ROUND: u8 = 8;
/// No colour.
pub const NO_COLOR: u8 = 0xFF;

/// Result codes; the negative ones of the original as bytes.
mod code {
    pub const NO_GUILD: u8 = 111;
    pub const SLOT_USED: u8 = 112;
    pub const NO_GOLD: u8 = 116;
    pub const NO_BATTLE: u8 = 141;
    pub const NOT_TODAY: u8 = 142;
    pub const FULL: u8 = 127;
    pub const NOT_RUNNING: u8 = 112u8.wrapping_neg();
    pub const NOT_JOINED: u8 = 111u8.wrapping_neg();
    pub const ALREADY_JOINED: u8 = 110u8.wrapping_neg();
    pub const RIDING: u8 = 117u8.wrapping_neg();
    pub const ANIMUS_OUT: u8 = 85u8.wrapping_neg();
    pub const WRONG_POINT: u8 = 119u8.wrapping_neg();
    pub const NO_STONE_HERE: u8 = 121u8.wrapping_neg();
    pub const TOO_FAR: u8 = 120u8.wrapping_neg();
    pub const STONE_GONE: u8 = 124u8.wrapping_neg();
    pub const STONE_TOO_FAR: u8 = 126u8.wrapping_neg();
    pub const NOT_CARRYING: u8 = 125u8.wrapping_neg();
    pub const WRONG_GOAL: u8 = 118u8.wrapping_neg();
    pub const GOAL_TOO_FAR: u8 = 122u8.wrapping_neg();
}

/// `Initialize/NormalGuildBattle.ini`: a map with its start places, goals and stone points.
struct FieldRow {
    map: &'static str,
    /// Red and blue.
    start: [&'static str; 2],
    goal: [&'static str; 2],
    regen: [&'static str; 3],
}

/// The index is the map number and also the race that may choose the map (`[UseMap]`).
const FIELDS: [FieldRow; 3] = [
    FieldRow {
        map: "NeutralB",
        start: ["bd_sbnr01", "bd_sbnb01"],
        goal: ["dp_zbnr01", "dp_zbnb01"],
        regen: ["dp_gbnh01", "dp_gbnh02", "dp_gbnh03"],
    },
    FieldRow {
        map: "NeutralC",
        start: ["bd_scnr01", "bd_scnb01"],
        goal: ["dp_zcnr01", "dp_zcnb01"],
        regen: ["dp_gcnh01", "dp_gcnh02", "dp_gcnh03"],
    },
    FieldRow {
        map: "NeutralA",
        start: ["bd_sanr01", "bd_sanb01"],
        goal: ["dp_zanr01", "dp_zanb01"],
        regen: ["dp_ganh01", "dp_ganh02", "dp_ganh03"],
    },
];

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Default)]
pub enum BattlePhase {
    #[default]
    Wait,
    /// Ten minutes before the start; the colours are known.
    Notify,
    /// Members were asked to join.
    AskJoin,
    CountDown,
    InBattle,
    Divide,
    Return,
}

#[derive(Debug, Clone, Default)]
struct BattleMember {
    serial: u32,
    slot: Option<u16>,
    /// Told about the start already; a later map-in is the next round.
    started: bool,
}

#[derive(Debug, Clone, Default)]
struct BattleSide {
    guild: u32,
    color: u8,
    members: Vec<BattleMember>,
    kills: u32,
    goals: u32,
}

impl BattleSide {
    fn score(&self) -> u32 {
        self.kills * KILL_POINTS + self.goals * GOAL_POINTS
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Default)]
enum Round {
    /// The stone appears at that second.
    Start(i64),
    #[default]
    Process,
    /// Everybody goes back to the start at that second.
    Return(i64),
}

#[derive(Debug, Clone, Copy, PartialEq, Default)]
enum Stone {
    #[default]
    None,
    /// At a point where it appears.
    AtPoint(usize),
    /// Carried by a player until that second.
    Carried(u16, i64),
    /// On the ground: object serial and place.
    Dropped(u32, [f32; 3]),
}

#[derive(Debug, Clone, Copy)]
struct BattleField {
    map: u16,
    start: [usize; 2],
    goal: [usize; 2],
    regen: [usize; 3],
}

/// `CNormalGuildBattle` with its place in the schedule.
#[derive(Debug, Clone, Default)]
pub struct GuildBattle {
    /// Day number of [`LocalTime`].
    pub m_iDay: i32,
    pub m_byHour: u8,
    pub m_byMapInx: u8,
    /// Players of each side.
    pub m_dwNumber: u32,
    m_Side: [BattleSide; 2],
    pub m_Phase: BattlePhase,
    m_Field: Option<BattleField>,
    m_Round: Round,
    m_Stone: Stone,
    /// Unix second of the start.
    m_iStart: i64,
}

impl GuildBattle {
    fn side_of_guild(&self, guild: u32) -> Option<usize> {
        self.m_Side.iter().position(|s| s.guild == guild)
    }

    fn side_of_slot(&self, slot: u16) -> Option<usize> {
        self.m_Side.iter().position(|s| s.members.iter().any(|m| m.slot == Some(slot)))
    }

    fn colored(&self, color: u8) -> &BattleSide {
        &self.m_Side[usize::from(self.m_Side[0].color != color)]
    }

    fn left_time(&self, now: i64) -> [u8; 3] {
        let left = (self.m_iStart + BATTLE_SEC - now).max(0);
        [(left / 3_600) as u8, (left / 60 % 60) as u8, (left % 60) as u8]
    }

    fn send(&self, frame: &RfFrame, out: &mut Vec<ClientGateCommand>) {
        for slot in self.m_Side.iter().flat_map(|s| &s.members).filter_map(|m| m.slot) {
            out.push(ClientGateCommand::SendFrame { slot, frame: frame.clone() });
        }
    }
}

#[derive(Debug, Clone, Default)]
pub struct CGuildBattleController {
    pub m_Battles: Vec<GuildBattle>,
    /// Version numbers of the lists that clients keep.
    m_dwPossibleVer: u32,
    m_dwRankVer: u32,
    m_dwScheduleVer: u32,
    m_dwStoneSerial: u32,
    m_LastDay: Option<i32>,
    /// Two hashes that tell when a list has to get a new version.
    m_PossibleState: Vec<(u32, u8)>,
}

impl CGuildBattleController {
    pub fn new() -> Self {
        Self { m_dwPossibleVer: 1, m_dwRankVer: 1, m_dwScheduleVer: 1, ..Self::default() }
    }

    /// Battles that have not started. One that runs while the server stops is over.
    pub(crate) fn booked_for_db(&self) -> Vec<PersistedGuildBattle> {
        self.m_Battles
            .iter()
            .filter(|b| b.m_Phase < BattlePhase::InBattle)
            .map(|b| PersistedGuildBattle {
                day: b.m_iDay,
                hour: b.m_byHour,
                map: b.m_byMapInx,
                number: b.m_dwNumber,
                guilds: [b.m_Side[0].guild, b.m_Side[1].guild],
                start_unix: b.m_iStart,
            })
            .collect()
    }

    pub(crate) fn load_booked(&mut self, rows: &[PersistedGuildBattle]) {
        let side = |guild| BattleSide { guild, color: NO_COLOR, ..Default::default() };
        self.m_Battles = rows
            .iter()
            .map(|r| GuildBattle {
                m_iDay: r.day,
                m_byHour: r.hour,
                m_byMapInx: r.map,
                m_dwNumber: r.number,
                m_Side: r.guilds.map(side),
                m_iStart: r.start_unix,
                ..Default::default()
            })
            .collect();
        self.m_dwScheduleVer += 1;
    }

    fn running_battle(&self, slot: u16) -> Option<usize> {
        self.m_Battles
            .iter()
            .position(|b| b.m_Phase == BattlePhase::InBattle && b.side_of_slot(slot).is_some())
    }

    fn slot_used(&self, day: i32, hour: u32, map: u32) -> bool {
        self.m_Battles.iter().any(|b| {
            (b.m_iDay, u32::from(b.m_byHour), u32::from(b.m_byMapInx)) == (day, hour, map)
        })
    }
}

impl CMainThread {
    fn battle_reply(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// The guilds of the battles that the database knew.
    pub(crate) fn restore_booked_guilds(&mut self) {
        let sides = self.m_GuildBattleMgr.m_Battles.iter().flat_map(|b| &b.m_Side);
        for guild in sides.map(|s| s.guild).collect::<Vec<_>>() {
            if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) {
                g.m_BattleRequest = BattleRequest::Booked;
            }
        }
    }

    fn guild_name(&self, guild: u32) -> String {
        self.m_GuildMgr.m_Guilds.get(&guild).map(|g| g.m_wszName.clone()).unwrap_or_default()
    }

    /// Lowest grade for a battle (`.c:430618`).
    fn battle_grade(&self) -> u8 {
        if self.cfg.release_service_mode { 2 } else { 1 }
    }

    /// Everybody in the world whose race is one of the two sides.
    fn send_battle_races(
        &self,
        sides: [u32; 2],
        frame: &RfFrame,
        fighters_too: bool,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let race = |g: u32| self.m_GuildMgr.m_Guilds.get(&g).map(|g| g.m_byRace);
        let races = sides.map(race);
        for p in self.players.iter().filter(|p| p.m_bLoad && p.m_bLive) {
            if races.contains(&Some(p.race_index())) && (fighters_too || !p.m_bInGuildBattle) {
                Self::battle_reply(p.m_wSlotIndex, frame.clone(), out);
            }
        }
    }

    fn move_battle_gold(
        &mut self,
        guild: u32,
        gold: f64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) {
            g.io_money((0, "GuildBattle"), GUILD_IO_NORMAL, [0.0, gold], out);
        }
    }

    // ---- Proposal ---------------------------------------------------------------------------

    /// Order 0 of `[27, 123]` (`.c:253595`). The 5,000 gold are taken at once.
    pub(crate) fn propose_guild_battle(
        &mut self,
        guild: u32,
        req: &_guild_manage_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let (start, number, map) = (req.dwObj1, req.dwObj2, req.dwObj3);
        let tomorrow = LocalTime::at(current_unix_u32()).day_number + 1;
        let guilds = &self.m_GuildMgr.m_Guilds;
        let src = guilds.get(&guild).ok_or(code::NO_GUILD)?;
        if src.m_dTotalGold < BATTLE_COST_GOLD {
            return Err(code::NO_GOLD);
        }
        if guild == req.dwDst {
            return Err(118);
        }
        if number.saturating_add(1).saturating_mul(10) > MAX_BATTLE_MEMBERS {
            return Err(126);
        }
        match src.m_BattleRequest {
            BattleRequest::Idle => {}
            BattleRequest::Asked { .. } => return Err(152),
            BattleRequest::Booked => return Err(153),
        }
        let dst = guilds.get(&req.dwDst).ok_or(code::NO_GUILD)?;
        if map != u32::from(src.m_byRace) {
            return Err(120);
        }
        match start {
            0 => return Err(125),
            s if s > LAST_START_HOUR => return Err(122),
            s if self.m_GuildBattleMgr.slot_used(tomorrow, s, map) => {
                return Err(code::SLOT_USED);
            }
            _ => {}
        }
        let limit = self.battle_grade();
        if src.m_byGrade < limit {
            return Err(113);
        }
        if dst.m_byGrade < limit {
            return Err(114);
        }
        if src.m_byGrade.abs_diff(dst.m_byGrade) > 4 {
            return Err(115);
        }
        if src.m_byRace != dst.m_byRace {
            return Err(117);
        }
        let master = dst.master().ok_or(173u8)?;
        let master = master.m_wSlot.ok_or(179u8)?;
        if dst.m_dTotalGold < BATTLE_COST_GOLD {
            return Err(166);
        }
        match dst.m_BattleRequest {
            BattleRequest::Idle => {}
            BattleRequest::Asked { .. } => return Err(162),
            BattleRequest::Booked => return Err(163),
        }
        let (src_name, dst_name) = (src.m_wszName.clone(), dst.m_wszName.clone());
        let src_master = src.master().and_then(|m| m.m_wSlot);
        self.move_battle_gold(guild, -BATTLE_COST_GOLD, out);
        Self::battle_reply(master, guild_battle_name(92, &src_name), out);
        if let Some(dst) = self.m_GuildMgr.m_Guilds.get_mut(&req.dwDst) {
            dst.m_BattleRequest = BattleRequest::Asked { from: guild, start, number, map };
        }
        if let Some(slot) = src_master {
            Self::battle_reply(slot, guild_battle_result(53, 0, &dst_name), out);
        }
        Ok(())
    }

    /// Order 5 of `[27, 123]` (`.c:253959`).
    pub(crate) fn answer_guild_battle(
        &mut self,
        guild: u32,
        accept: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let g = self.m_GuildMgr.m_Guilds.get_mut(&guild).ok_or(code::NO_GUILD)?;
        let BattleRequest::Asked { from, start, number, map } = g.m_BattleRequest else {
            return Err(code::NO_GUILD);
        };
        g.m_BattleRequest = BattleRequest::Idle;
        let (name, gold) = (g.m_wszName.clone(), g.m_dTotalGold);
        let src_master = self
            .m_GuildMgr
            .m_Guilds
            .get(&from)
            .and_then(|g| g.master())
            .and_then(|m| m.m_wSlot);
        if !accept {
            if let Some(slot) = src_master {
                Self::battle_reply(slot, guild_battle_name(93, &name), out);
            }
            self.move_battle_gold(from, BATTLE_COST_GOLD, out);
            return Ok(());
        }
        let tomorrow = LocalTime::at(current_unix_u32()).day_number + 1;
        let ret = if gold < BATTLE_COST_GOLD {
            code::NO_GOLD
        } else if !self.m_GuildMgr.m_Guilds.contains_key(&from) {
            code::NO_GUILD
        } else if self.m_GuildBattleMgr.slot_used(tomorrow, start, map) {
            119
        } else {
            0
        };
        if ret != 0 {
            self.move_battle_gold(from, BATTLE_COST_GOLD, out);
        } else {
            self.move_battle_gold(guild, -BATTLE_COST_GOLD, out);
            for side in [from, guild] {
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&side) {
                    g.m_BattleRequest = BattleRequest::Booked;
                }
            }
            let side = |guild| BattleSide { guild, color: NO_COLOR, ..Default::default() };
            self.m_GuildBattleMgr.m_Battles.push(GuildBattle {
                m_iDay: tomorrow,
                m_byHour: start as u8,
                m_byMapInx: map as u8,
                m_dwNumber: (number + 1) * 10,
                m_Side: [side(from), side(guild)],
                ..Default::default()
            });
            self.m_GuildBattleMgr.m_dwScheduleVer += 1;
            tracing::info!(from, guild, hour = start, map, "guild battle booked for tomorrow");
        }
        if let Some(slot) = src_master {
            Self::battle_reply(slot, guild_battle_result(54, ret, &name), out);
        }
        if ret == 0 { Ok(()) } else { Err(ret) }
    }

    // ---- Lists ------------------------------------------------------------------------------

    /// `[27, 47]` (`.c:425905`): guilds that can be asked.
    pub fn pc_GuildBattlePossibleListRequest(
        &mut self,
        slot: u16,
        req: &_possible_battle_guild_list_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            return;
        }
        self.refresh_possible_list();
        let race = self.players[usize::from(slot)].race_index();
        let limit = self.battle_grade();
        let list: Vec<_> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .filter(|g| g.m_byRace == race && g.m_byGrade >= limit)
            .filter(|g| g.m_BattleRequest != BattleRequest::Booked)
            .map(|g| _possible_battle_guild {
                wszName: g.m_wszName.clone(),
                byGrade: g.m_byGrade,
                byRace: g.m_byRace,
                dwGuildSerial: g.m_dwSerial,
            })
            .collect();
        let pages = list.len().div_ceil(LIST_LINES);
        let ver = self.m_GuildBattleMgr.m_dwPossibleVer;
        let page = usize::from(req.byPage);
        let ret = if pages == 0 {
            109u8.wrapping_neg()
        } else if page >= pages {
            113u8.wrapping_neg()
        } else if req.dwVer == ver {
            1
        } else {
            let result = _possible_battle_guild_list_result_zocl {
                byPage: req.byPage,
                byMaxPage: pages.min(255) as u8,
                dwCurVer: ver,
                dwBattleCost: BATTLE_COST_GOLD as u32,
                MapInx: vec![race],
                DestGuild: list.into_iter().skip(page * LIST_LINES).take(LIST_LINES).collect(),
            };
            Self::battle_reply(slot, result.encode(), out);
            return;
        };
        Self::battle_reply(slot, guild_byte(48, ret), out);
    }

    fn refresh_possible_list(&mut self) {
        let open = |g: &crate::guild::CGuild| u8::from(g.m_BattleRequest != BattleRequest::Booked);
        let state: Vec<(u32, u8)> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .map(|g| (g.m_dwSerial, g.m_byGrade << 1 | open(g)))
            .collect();
        if state != self.m_GuildBattleMgr.m_PossibleState {
            self.m_GuildBattleMgr.m_PossibleState = state;
            self.m_GuildBattleMgr.m_dwPossibleVer += 1;
        }
    }

    /// `[27, 50]`: the ranking; no answer when the client has the same version.
    pub fn pc_GuildBattleRankListRequest(
        &self,
        slot: u16,
        req: &_guild_battle_rank_list_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let ver = self.m_GuildBattleMgr.m_dwRankVer;
        let loaded = self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad);
        if !loaded || req.dwVer == ver || req.byRace > 2 {
            return;
        }
        let score = |r: &[u32; 3]| r[0] * 3 + r[1];
        let mut list: Vec<_> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .filter(|g| g.m_byRace == req.byRace && g.m_dwBattle != [0; 3])
            .collect();
        list.sort_by_key(|g| std::cmp::Reverse((score(&g.m_dwBattle), g.m_dwBattle[0])));
        let line = |(i, g): (usize, &&crate::guild::CGuild)| _guild_battle_rank_line {
            iRank: i as i32 + 1,
            byGrade: g.m_byGrade,
            wszName: g.m_wszName.clone(),
            dwWin: g.m_dwBattle[0],
            dwLose: g.m_dwBattle[2],
            dwDraw: g.m_dwBattle[1],
            dwScore: score(&g.m_dwBattle),
        };
        let first = usize::from(req.byPage) * RANK_LINES;
        let mut lines: Vec<_> =
            list.iter().enumerate().skip(first).take(RANK_LINES).map(line).collect();
        if lines.is_empty() {
            let empty = _guild_battle_rank_empty_zocl { byRace: req.byRace, dwVer: ver };
            Self::battle_reply(slot, empty.encode(), out);
            return;
        }
        let mine = self.players[usize::from(slot)].m_dwGuildSerial;
        let own = list.iter().enumerate().find(|(_, g)| g.m_dwSerial == mine).map(line);
        let result = _guild_battle_rank_list_result_zocl {
            dwVer: ver,
            byRace: req.byRace,
            byCurPage: req.byPage,
            byMaxPage: list.len().div_ceil(RANK_LINES).min(255) as u8,
            byExistSelfRankInfo: u8::from(own.is_some()),
            List: {
                lines.extend(own);
                lines
            },
        };
        Self::battle_reply(slot, result.encode(), out);
    }

    /// `[27, 58]` (`.c:427650`): the battles of today (0) or tomorrow (1).
    pub fn pc_GuildBattleScheduleRequest(
        &self,
        slot: u16,
        req: &_guild_battle_reserved_schedule_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let ver = self.m_GuildBattleMgr.m_dwScheduleVer;
        if req.dwVer == ver {
            let same = _guild_battle_schedule_same_zocl { dwVer: ver };
            Self::battle_reply(slot, same.encode(), out);
            return;
        }
        let now = current_unix_u32();
        let (today, next) = (LocalTime::at(now), LocalTime::at(now.saturating_add(86_400)));
        let day = today.day_number + i32::from(req.byDay.min(1));
        let mut list: Vec<&GuildBattle> =
            self.m_GuildBattleMgr.m_Battles.iter().filter(|b| b.m_iDay == day).collect();
        list.sort_by_key(|b| (b.m_byHour, b.m_byMapInx));
        let first = usize::from(req.byPage) * LIST_LINES;
        if list.len() <= first {
            let empty = _guild_battle_schedule_empty_zocl {
                byToday: today.day,
                byTomorrow: next.day,
                byDate: req.byDay,
            };
            Self::battle_reply(slot, empty.encode(), out);
            return;
        }
        let race = |g: u32| self.m_GuildMgr.m_Guilds.get(&g).map_or(0xFF, |g| g.m_byRace);
        let line = |b: &&GuildBattle| _guild_battle_schedule_line {
            wsz1PName: self.guild_name(b.m_Side[0].guild),
            by1PRace: race(b.m_Side[0].guild),
            wsz2PName: self.guild_name(b.m_Side[1].guild),
            by2PRace: race(b.m_Side[1].guild),
            byStartHour: b.m_byHour,
            byStartMin: 0,
            byEndHour: b.m_byHour,
            byEndMin: (BATTLE_SEC / 60) as u8,
        };
        let mine = self.players[usize::from(slot)].m_dwGuildSerial;
        let own = list.iter().find(|b| b.side_of_guild(mine).is_some()).map(line);
        let mut lines: Vec<_> = list.iter().skip(first).take(LIST_LINES).map(line).collect();
        let result = _guild_battle_reserved_schedule_result_zocl {
            dwVer: ver,
            byToday: today.day,
            byTomorrow: next.day,
            byDate: req.byDay,
            byPage: req.byPage,
            byMaxPage: list.len().div_ceil(LIST_LINES).min(MAX_SCHEDULE_PAGES) as u8,
            bySelfScheduleInx: u8::from(own.is_some()),
            List: {
                lines.extend(own);
                lines
            },
        };
        Self::battle_reply(slot, result.encode(), out);
    }

    /// `[27, 62]`: the running battle on the map of the own race.
    pub fn pc_GuildBattleCurrentInfoRequest(
        &self,
        slot: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let running = |b: &&GuildBattle| {
            b.m_Phase == BattlePhase::InBattle && b.m_byMapInx == p.race_index()
        };
        let Some(b) = self.m_GuildBattleMgr.m_Battles.iter().find(running) else {
            Self::battle_reply(slot, guild_byte(63, 1), out);
            return;
        };
        let (red, blue) = (b.colored(0), b.colored(1));
        let left = b.left_time(i64::from(current_unix_u32()));
        let info = _guild_battle_current_info_zocl {
            wszRedName: self.guild_name(red.guild),
            wszBlueName: self.guild_name(blue.guild),
            dwRedScore: red.score(),
            dwBlueScore: blue.score(),
            dwRedGoalCnt: red.goals,
            dwBlueGoalCnt: blue.goals,
            byLeftHour: left[0],
            byLeftMin: left[1],
            byLeftSec: left[2],
        };
        Self::battle_reply(slot, info.encode(), out);
    }

    // ---- Members ----------------------------------------------------------------------------

    /// `[27, 56]` (`.c:437600`, `.c:439477`). Who joins a running battle is moved without an
    /// answer.
    pub fn pc_GuildBattleJoinRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad && p.m_bMapIn) {
            return;
        }
        let ret = self.join_guild_battle(slot);
        let Ok(at) = ret else {
            Self::battle_reply(slot, guild_byte(57, ret.err().unwrap_or(0)), out);
            return;
        };
        if self.m_GuildBattleMgr.m_Battles[at].m_Phase == BattlePhase::InBattle {
            self.move_battle_member(at, slot, out);
            self.battle_member_positions(at, slot, out);
        } else {
            Self::battle_reply(slot, guild_byte(57, 0), out);
        }
    }

    fn join_guild_battle(&mut self, slot: u16) -> Result<usize, u8> {
        let p = &self.players[usize::from(slot)];
        let (guild, serial) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        let today = LocalTime::at(current_unix_u32()).day_number;
        let battles = &mut self.m_GuildBattleMgr.m_Battles;
        if guild == 0 || !battles.iter().any(|b| b.side_of_guild(guild).is_some()) {
            return Err(code::NO_BATTLE);
        }
        let open = |b: &GuildBattle| {
            b.m_iDay == today
                && b.m_Phase <= BattlePhase::InBattle
                && b.side_of_guild(guild).is_some()
        };
        let at = battles.iter().position(open).ok_or(code::NOT_TODAY)?;
        let number = battles[at].m_dwNumber as usize;
        let side = battles[at].side_of_guild(guild).ok_or(code::NO_BATTLE)?;
        let members = &mut battles[at].m_Side[side].members;
        if members.len() >= number {
            return Err(code::FULL);
        }
        if members.iter().any(|m| m.serial == serial) {
            return Err(code::ALREADY_JOINED);
        }
        members.push(BattleMember { serial, slot: Some(slot), started: false });
        Ok(at)
    }

    /// `MoveMember` (`.c:438060`): to the start place of the own colour.
    fn move_battle_member(&mut self, at: usize, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let b = &self.m_GuildBattleMgr.m_Battles[at];
        let (Some(side), Some(field)) = (b.side_of_slot(slot), b.m_Field) else {
            return;
        };
        let color = b.m_Side[side].color;
        // Nobody is fetched off the transport ship (`.c:437490`).
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || self.is_ship(p.m_wMapIndex) {
            Self::battle_reply(slot, guild_byte(66, 0xFF), out);
            return;
        }
        // `MoveStartPos` refuses who played too long (`.c:443227`).
        if self.played_too_long(slot) {
            return;
        }
        let p = &mut self.players[usize::from(slot)];
        (p.m_bInGuildBattle, p.m_byBattleColor) = (true, color);
        self.move_to_battle_start(slot, field, color, MAP_IN_BATTLE, out);
    }

    /// Native: `CNormalGuildBattleField::MoveStartPos` (`.c:443204`).
    fn move_to_battle_start(
        &mut self,
        slot: u16,
        field: BattleField,
        color: u8,
        mode: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bLive {
            self.resurrect(slot, false, out);
        }
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let start = field.start[usize::from(color.min(1))];
        let map = &self.maps[usize::from(field.map)];
        let Some(pos) = map.m_pBindDummy.get(start).map(|d| map.rand_pos_in(d, a, b)) else {
            return;
        };
        self.change_map(slot, field.map, 0, pos, mode, out);
        Self::battle_reply(slot, recall_result(field.map, pos, mode), out);
    }

    /// Where a dead fighter comes back.
    pub(crate) fn guild_battle_bind(&mut self, slot: u16) -> Option<(u16, [f32; 3])> {
        let p = &self.players[usize::from(slot)];
        let color = usize::from(p.m_byBattleColor);
        if !p.m_bInGuildBattle {
            return None;
        }
        let at = self.m_GuildBattleMgr.running_battle(slot)?;
        let field = self.m_GuildBattleMgr.m_Battles[at].m_Field?;
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let map = self.maps.get(usize::from(field.map))?;
        let start = map.m_pBindDummy.get(*field.start.get(color)?)?;
        Some((field.map, map.rand_pos_in(start, a, b)))
    }

    /// `[27, 82]`: where the master and the committee stand, for one who comes into the battle
    /// and about this member to the others.
    fn battle_member_positions(&self, at: usize, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let b = &self.m_GuildBattleMgr.m_Battles[at];
        let Some(side) = b.side_of_slot(slot).map(|s| &b.m_Side[s]) else {
            return;
        };
        let place = |of: u16| {
            let p = &self.players[usize::from(of)];
            _guild_battle_notify_committee_member_position_zocl {
                sX: p.m_fCurPos[0] as i16,
                sZ: p.m_fCurPos[2] as i16,
                byColorInx: side.color,
                dwObjSerial: p.m_dwAvatorSerial,
            }
            .encode()
        };
        for other in side.members.iter().filter_map(|m| m.slot).filter(|s| *s != slot) {
            Self::battle_reply(other, place(slot), out);
            let officer = self.guild_of(other).is_some_and(|(_, m)| {
                matches!(m.m_byClassInGuild, CLASS_COMMITTEE | CLASS_MASTER)
            });
            if officer {
                Self::battle_reply(slot, place(other), out);
            }
        }
    }

    /// Native: `CNormalGuildBattleGuild::LogIn` (`.c:437990`).
    pub(crate) fn guild_battle_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let (guild, serial) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        let open = |b: &GuildBattle| {
            (BattlePhase::AskJoin..=BattlePhase::InBattle).contains(&b.m_Phase)
                && b.side_of_guild(guild).is_some()
        };
        let Some(at) = self.m_GuildBattleMgr.m_Battles.iter().position(open) else {
            return;
        };
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        let Some(side) = b.side_of_guild(guild) else {
            return;
        };
        let other = b.m_Side[1 - side].guild;
        if let Some(m) = b.m_Side[side].members.iter_mut().find(|m| m.serial == serial) {
            m.slot = Some(slot);
            if b.m_Phase == BattlePhase::InBattle {
                self.battle_member_positions(at, slot, out);
                self.move_battle_member(at, slot, out);
            }
        } else if b.m_Side[side].members.len() < b.m_dwNumber as usize {
            Self::battle_reply(slot, guild_battle_name(55, &self.guild_name(other)), out);
        }
    }

    /// Native: `CNormalGuildBattle::NetClose` (`.c:440453`): the place in the team stays.
    pub(crate) fn guild_battle_logoff(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        self.drop_gravity_stone(slot, out);
        for b in &mut self.m_GuildBattleMgr.m_Battles {
            for m in b.m_Side.iter_mut().flat_map(|s| &mut s.members) {
                if m.slot == Some(slot) {
                    (m.slot, m.started) = (None, false);
                }
            }
        }
        self.players[usize::from(slot)].m_bInGuildBattle = false;
    }

    /// Native: `CNormalGuildBattle::LeaveGuild` (`.c:440658`).
    pub(crate) fn guild_battle_leaves_guild(
        &mut self,
        slot: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.drop_gravity_stone(slot, out);
        let serial = self.players[usize::from(slot)].m_dwAvatorSerial;
        let gone = _guild_battle_notify_position_member_delete_zocl { dwObjSerial: serial };
        for b in &mut self.m_GuildBattleMgr.m_Battles {
            let Some(side) = b.side_of_slot(slot) else {
                continue;
            };
            b.m_Side[side].members.retain(|m| m.serial != serial);
            if b.m_Phase == BattlePhase::InBattle {
                for to in b.m_Side[side].members.iter().filter_map(|m| m.slot) {
                    Self::battle_reply(to, gone.encode(), out);
                }
                Self::battle_reply(slot, RfFrame::new(MSG_TYPE_GUILD, 91, Vec::new()), out);
            }
        }
        let p = &mut self.players[usize::from(slot)];
        (p.m_bInGuildBattle, p.m_byBattleColor) = (false, NO_COLOR);
    }

    /// A new member hears of a battle that is about to start (`.c:85935`).
    pub(crate) fn guild_battle_joins_guild(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        self.guild_battle_login(slot, out);
    }

    /// The client has loaded the map: `CNormalGuildBattle::Start` / `ReStart` (`.c:439773`).
    pub(crate) fn guild_battle_map_in(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let mode = std::mem::take(&mut self.players[usize::from(slot)].m_byMapInMode);
        if mode != MAP_IN_BATTLE && mode != MAP_IN_ROUND {
            return;
        }
        let Some(at) = self.m_GuildBattleMgr.running_battle(slot) else {
            return;
        };
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        let (Some(side), Some(field)) = (b.side_of_slot(slot), b.m_Field) else {
            return;
        };
        let started = b.m_Side[side]
            .members
            .iter_mut()
            .find(|m| m.slot == Some(slot))
            .is_some_and(|m| std::mem::replace(&mut m.started, true));
        let (red, blue) = (b.colored(0), b.colored(1));
        let left = b.left_time(i64::from(current_unix_u32()));
        let info = _guild_battle_start_info {
            byColorInx: b.m_Side[side].color,
            dwRedScore: red.score(),
            dwBlueScore: blue.score(),
            dwRedGoalCnt: red.goals,
            dwBlueGoalCnt: blue.goals,
            byLeftHour: left[0],
            byLeftMin: left[1],
            byLeftSec: left[2],
            iRedPortalInx: field.goal[0] as i32,
            iBluePortalInx: field.goal[1] as i32,
            iRegenPortalInx: field.regen.map(|i| i as i32),
        };
        let minor = if started && mode == MAP_IN_ROUND { 84 } else { 68 };
        Self::battle_reply(slot, info.frame(minor), out);
    }

    // ---- Stone ------------------------------------------------------------------------------

    /// The answer of `[27, 70]`, `[27, 71]` or `[27, 73]` when it fails.
    fn battle_fail(slot: u16, minor: u8, ret: u8, out: &mut Vec<ClientGateCommand>) {
        let frame = if minor == 74 {
            _guild_battle_goal_result_zocl { byRet: ret, ..Default::default() }.encode()
        } else {
            _guild_battle_get_gravity_stone_result_zocl { byRet: ret, ..Default::default() }
                .encode()
        };
        Self::battle_reply(slot, frame, out);
    }

    /// `[27, 70]` (`.c:442948`): take the stone where it appeared.
    pub fn pc_TakeGravityStone(
        &mut self,
        slot: u16,
        portal: i32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let point = self.stone_carrier_ok(slot, true).and_then(|at| {
            let b = &self.m_GuildBattleMgr.m_Battles[at];
            let field = b.m_Field.ok_or(110u8)?;
            let point = field.regen.iter().position(|i| *i as i32 == portal);
            let point = point.ok_or(code::WRONG_POINT)?;
            if b.m_Stone != Stone::AtPoint(point) {
                return Err(code::NO_STONE_HERE);
            }
            if self.portal_distance(slot, field, field.regen[point]) > REGEN_REACH {
                return Err(code::TOO_FAR);
            }
            Ok((at, field.map, field.regen[point]))
        });
        match point {
            Ok((at, map, index)) => {
                let off = _gravitystone_regener_alter_state_zocl { iPortalInx: portal, byState: 0 };
                self.battle_object_report(map, self.portal_center(map, index), &off.encode(), out);
                self.give_gravity_stone(at, slot, portal, out);
            }
            Err(ret) => Self::battle_fail(slot, 72, ret, out),
        }
    }

    /// `[27, 71]` (`.c:157627`): pick up a stone that fell.
    pub fn pc_GetGravityStone(
        &mut self,
        slot: u16,
        req: &_guild_battle_get_gravity_stone_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let got = self.stone_carrier_ok(slot, false).and_then(|at| {
            let b = &self.m_GuildBattleMgr.m_Battles[at];
            let index = u16::from(b.m_byMapInx);
            let Stone::Dropped(serial, pos) = b.m_Stone else {
                return Err(code::STONE_GONE);
            };
            if (index, serial) != (req.wIndex, req.dwObjSerial) {
                return Err(code::STONE_GONE);
            }
            if self.players[usize::from(slot)].is_riding() {
                return Err(code::RIDING);
            }
            if distance(self.players[usize::from(slot)].m_fCurPos, pos) > PICK_UP_REACH {
                return Err(code::STONE_TOO_FAR);
            }
            Ok(at)
        });
        match got {
            Ok(at) => {
                self.remove_dropped_stone(at, out);
                self.give_gravity_stone(at, slot, -1, out);
            }
            Err(ret) => Self::battle_fail(slot, 72, ret, out),
        }
    }

    /// The running battle of a player who may take the stone.
    fn stone_carrier_ok(&self, slot: u16, check_riding: bool) -> Result<usize, u8> {
        let p = self.players.get(usize::from(slot)).ok_or(code::NOT_JOINED)?;
        if !p.m_bInGuildBattle || !p.m_bLive {
            return Err(code::NOT_RUNNING);
        }
        let at = self.m_GuildBattleMgr.running_battle(slot).ok_or(code::NOT_JOINED)?;
        if check_riding && p.is_riding() {
            return Err(code::RIDING);
        }
        if self.has_animus(slot) {
            return Err(code::ANIMUS_OUT);
        }
        Ok(at)
    }

    /// Native: `CGravityStone::SetOwner` with `CPlayer::TakeGravityStone`: the carrier runs
    /// slowly, loses the helpful effects and the cloak bonus.
    fn give_gravity_stone(
        &mut self,
        at: usize,
        slot: u16,
        portal: i32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let until = i64::from(current_unix_u32()) + STONE_CARRY_SEC;
        self.m_GuildBattleMgr.m_Battles[at].m_Stone = Stone::Carried(slot, until);
        self.remove_help_effects(slot, out);
        self.break_cloak_booster(slot, out);
        let p = &mut self.players[usize::from(slot)];
        p.m_bCarryingGravityStone = true;
        p.recalc_max_vitals(self.data_tables.as_deref());
        let got = _guild_battle_get_gravity_stone_result_zocl {
            byRet: 0,
            wszGuildName: self.guild_name(self.players[usize::from(slot)].m_dwGuildSerial),
            wszCharName: self.players[usize::from(slot)].m_wszAvatorName.clone(),
            iTakePortalInx: portal,
            byColorInx: self.players[usize::from(slot)].m_byBattleColor,
        };
        self.m_GuildBattleMgr.m_Battles[at].send(&got.encode(), out);
        self.SenseState(slot, out);
    }

    fn release_carrier(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if std::mem::take(&mut p.m_bCarryingGravityStone) {
            p.recalc_max_vitals(self.data_tables.as_deref());
            self.SenseState(slot, out);
        }
    }

    /// Native: `CNormalGuildBattle::DropGravityStone` (`.c:440413`): after death, logout or
    /// leaving the guild it falls 100 to 300 away.
    pub(crate) fn drop_gravity_stone(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.players[usize::from(slot)].m_bCarryingGravityStone {
            return;
        }
        let carried = |b: &GuildBattle| matches!(b.m_Stone, Stone::Carried(s, _) if s == slot);
        let at = self.m_GuildBattleMgr.m_Battles.iter().position(carried);
        let (serial, map, pos) = {
            let p = &self.players[usize::from(slot)];
            (p.m_dwAvatorSerial, p.m_wMapIndex, p.m_fCurPos)
        };
        self.release_carrier(slot, out);
        let Some(at) = at else {
            return;
        };
        let place = self.random_place_around(map, pos);
        let mgr = &mut self.m_GuildBattleMgr;
        mgr.m_dwStoneSerial = mgr.m_dwStoneSerial.wrapping_add(1);
        let stone = Stone::Dropped(mgr.m_dwStoneSerial, place);
        mgr.m_Battles[at].m_Stone = stone;
        let create = _gravitystone_create_zocl {
            wIndex: u16::from(mgr.m_Battles[at].m_byMapInx),
            wRecIndex: GRAVITY_STONE_RECORD,
            dwObjSerial: mgr.m_dwStoneSerial,
            sPos: place.map(|v| v as i16),
        };
        let fell = _guild_battle_drop_gravity_stone_zocl { dwOwnerSerial: serial };
        mgr.m_Battles[at].send(&fell.encode(), out);
        self.battle_object_report(map, place, &create.encode(), out);
    }

    fn random_place_around(&mut self, map: u16, pos: [f32; 3]) -> [f32; 3] {
        for _ in 0..10 {
            let turn = self.m_CombatRng.next_f32() * std::f32::consts::TAU;
            let far = DROP_MIN + (DROP_MAX - DROP_MIN) * self.m_CombatRng.next_f32();
            let at = [pos[0] + far * turn.cos(), pos[1], pos[2] + far * turn.sin()];
            let floor = self.maps.get(usize::from(map)).and_then(|m| {
                m.IsMapIn(at).then(|| m.floor_at(at)).flatten()
            });
            if let Some(floor) = floor {
                return floor;
            }
        }
        pos
    }

    fn remove_dropped_stone(&mut self, at: usize, out: &mut Vec<ClientGateCommand>) {
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        let (Stone::Dropped(serial, pos), Some(field)) = (b.m_Stone, b.m_Field) else {
            return;
        };
        b.m_Stone = Stone::None;
        let gone = _gravitystone_destroy_zocl {
            wIndex: u16::from(b.m_byMapInx),
            dwObjSerial: serial,
        };
        self.battle_object_report(field.map, pos, &gone.encode(), out);
    }

    /// `[27, 73]` (`.c:440071`): red scores in the zone of blue and blue in the zone of red.
    pub fn pc_GuildBattleGoal(
        &mut self,
        slot: u16,
        portal: i32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let goal = (|| {
            let p = self.players.get(usize::from(slot)).ok_or(code::NOT_JOINED)?;
            if !p.m_bInGuildBattle {
                return Err(code::NOT_RUNNING);
            }
            let at = self.m_GuildBattleMgr.running_battle(slot).ok_or(code::NOT_JOINED)?;
            let b = &self.m_GuildBattleMgr.m_Battles[at];
            let field = b.m_Field.ok_or(110u8)?;
            if !matches!(b.m_Stone, Stone::Carried(s, _) if s == slot) {
                return Err(code::NOT_CARRYING);
            }
            let zone = field.goal[usize::from(p.m_byBattleColor == 0)];
            if zone as i32 != portal {
                return Err(code::WRONG_GOAL);
            }
            if self.portal_distance(slot, field, zone) > GOAL_REACH {
                return Err(code::GOAL_TOO_FAR);
            }
            Ok((at, field.map, zone))
        })();
        let (at, map, zone) = match goal {
            Ok(goal) => goal,
            Err(ret) => return Self::battle_fail(slot, 74, ret, out),
        };
        let mark = _circlezone_goal_zocl { iPortalInx: portal };
        self.battle_object_report(map, self.portal_center(map, zone), &mark.encode(), out);
        self.release_carrier(slot, out);
        let now = i64::from(current_unix_u32());
        let p = &self.players[usize::from(slot)];
        let (serial, name, guild) =
            (p.m_dwAvatorSerial, p.m_wszAvatorName.clone(), p.m_dwGuildSerial);
        let guild_name = self.guild_name(guild);
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        if let Some(side) = b.side_of_guild(guild) {
            b.m_Side[side].goals += 1;
        }
        b.m_Stone = Stone::None;
        b.m_Round = Round::Return(now + ROUND_RETURN_SEC);
        let (red, blue) = (b.colored(0), b.colored(1));
        let left = b.left_time(now);
        let result = _guild_battle_goal_result_zocl {
            byRet: 0,
            wszGuildName: guild_name,
            dwCharSerial: serial,
            wszCharName: name,
            dwRedScore: red.score(),
            dwBlueScore: blue.score(),
            dwRedGoalCnt: red.goals,
            dwBlueGoalCnt: blue.goals,
            byLeftHour: left[0],
            byLeftMin: left[1],
            byLeftSec: left[2],
        };
        b.send(&result.encode(), out);
    }

    /// Native: `CNormalGuildBattle::Kill` (`.c:440550`), also for the animus of a player. The
    /// notice of the dead carrier is `[27, 86]` (`.c:108915`).
    pub(crate) fn guild_battle_death(
        &mut self,
        slot: u16,
        killer: Option<(u8, u16)>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let me = &self.players[usize::from(slot)];
        if !me.m_bInGuildBattle {
            return;
        }
        if me.m_bCarryingGravityStone {
            let mut body = vec![OBJ_ID_PLAYER];
            body.extend(me.m_dwAvatorSerial.to_le_bytes());
            out.push(ClientGateCommand::CircleReport {
                recipients: self.gather_entity_aoi(me.m_wMapIndex, me.m_fCurPos, Some(slot)),
                except_slot: None,
                frame: RfFrame::new(MSG_TYPE_GUILD, 86, body),
            });
            self.drop_gravity_stone(slot, out);
        }
        let killer = match killer {
            Some((OBJ_ID_PLAYER, k)) => k,
            Some((OBJ_ID_ANIMUS, k)) => match self.animus.get(usize::from(k)) {
                Some(a) => a.m_wMasterSlot,
                None => return,
            },
            _ => return,
        };
        let now = i64::from(current_unix_u32());
        let Some(at) = self.m_GuildBattleMgr.running_battle(slot) else {
            return;
        };
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        let (Some(dead), Some(by)) = (b.side_of_slot(slot), b.side_of_slot(killer)) else {
            return;
        };
        if dead == by {
            return;
        }
        b.m_Side[by].kills += 1;
        let left = b.left_time(now);
        let score = _guild_battle_score_inform_zocl {
            dwRedScore: b.colored(0).score(),
            dwBlueScore: b.colored(1).score(),
            byLeftHour: left[0],
            byLeftMin: left[1],
            byLeftSec: left[2],
        };
        b.send(&score.encode(), out);
    }

    // ---- Objects on the map -----------------------------------------------------------------

    fn portal_center(&self, map: u16, portal: usize) -> [f32; 3] {
        self.maps
            .get(usize::from(map))
            .and_then(|m| m.m_pPortal.get(portal)?.dummy.as_ref())
            .map_or([0.0; 3], |d| d.m_fCenterPos)
    }

    fn portal_distance(&self, slot: u16, field: BattleField, portal: usize) -> f32 {
        let p = &self.players[usize::from(slot)];
        if p.m_wMapIndex != field.map {
            return f32::MAX;
        }
        distance(p.m_fCurPos, self.portal_center(field.map, portal))
    }

    fn battle_object_report(
        &self,
        map: u16,
        pos: [f32; 3],
        frame: &RfFrame,
        out: &mut Vec<ClientGateCommand>,
    ) {
        out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(map, pos, None),
            except_slot: None,
            frame: frame.clone(),
        });
    }

    /// The goal zones, stone points and a dropped stone that come into sight.
    pub(crate) fn guild_battle_objects_in_sight(
        &self,
        slot: u16,
        map: usize,
        old_sec: Option<(usize, usize)>,
        new_sec: (usize, usize),
        out: &mut Vec<ClientGateCommand>,
    ) {
        for b in &self.m_GuildBattleMgr.m_Battles {
            let Some(field) = b.m_Field.filter(|f| usize::from(f.map) == map) else {
                continue;
            };
            let cmap = &self.maps[map];
            let radius = cmap.m_pMapSet.m_nRadius.max(1) as usize;
            let near = |sec: (usize, usize), pos: [f32; 3]| {
                cmap.GetSectorIndex(pos[0], pos[2]).is_some_and(|(x, y, _)| {
                    x.abs_diff(sec.0) <= radius && y.abs_diff(sec.1) <= radius
                })
            };
            let appears = |pos| near(new_sec, pos) && !old_sec.is_some_and(|s| near(s, pos));
            for (color, zone) in field.goal.into_iter().enumerate() {
                if appears(self.portal_center(field.map, zone)) {
                    let zone = _circlezone_fixposition_zocl {
                        iPortalInx: zone as i32,
                        byColorInx: color as u8,
                    };
                    Self::battle_reply(slot, zone.encode(), out);
                }
            }
            for (i, point) in field.regen.into_iter().enumerate() {
                if appears(self.portal_center(field.map, point)) {
                    let point = _gravitystone_regener_fixposition_zocl {
                        iPortalInx: point as i32,
                        byState: u8::from(b.m_Stone == Stone::AtPoint(i)),
                    };
                    Self::battle_reply(slot, point.encode(), out);
                }
            }
            if let Stone::Dropped(serial, pos) = b.m_Stone {
                if appears(pos) {
                    let stone = _gravitystone_fixpositon_zocl {
                        wIndex: u16::from(b.m_byMapInx),
                        wRecIndex: GRAVITY_STONE_RECORD,
                        dwObjSerial: serial,
                        sPos: pos.map(|v| v as i16),
                    };
                    Self::battle_reply(slot, stone.encode(), out);
                }
            }
        }
    }

    // ---- Time -------------------------------------------------------------------------------

    /// Once a second (`CGuildBattleScheduleManager::Loop`).
    pub(crate) fn tick_guild_battles(&mut self, now_sec: u32, out: &mut Vec<ClientGateCommand>) {
        let local = LocalTime::at(now_sec);
        let now = i64::from(now_sec);
        let mgr = &mut self.m_GuildBattleMgr;
        if mgr.m_LastDay.replace(local.day_number).is_some_and(|d| d != local.day_number) {
            self.guild_battle_day_change(local.day_number);
        }
        let midnight = now - i64::from(local.second_of_day());
        for at in 0..self.m_GuildBattleMgr.m_Battles.len() {
            let b = &mut self.m_GuildBattleMgr.m_Battles[at];
            if b.m_iDay != local.day_number {
                continue;
            }
            if b.m_Phase <= BattlePhase::CountDown {
                b.m_iStart = midnight + i64::from(b.m_byHour) * 3_600;
            }
            self.tick_guild_battle(at, now, out);
        }
        let over = |b: &GuildBattle| {
            b.m_Phase == BattlePhase::Return
                && now >= b.m_iStart + BATTLE_SEC + DIVIDE_SEC + RETURN_SEC
        };
        if self.m_GuildBattleMgr.m_Battles.iter().any(over) {
            self.m_GuildBattleMgr.m_Battles.retain(|b| !over(b));
            self.m_GuildBattleMgr.m_dwScheduleVer += 1;
        }
    }

    /// A guild that has fought can be asked again from the next day on.
    fn guild_battle_day_change(&mut self, today: i32) {
        self.m_GuildBattleMgr.m_Battles.retain(|b| b.m_iDay >= today);
        self.m_GuildBattleMgr.m_dwScheduleVer += 1;
        let battles = &self.m_GuildBattleMgr.m_Battles;
        for g in self.m_GuildMgr.m_Guilds.values_mut() {
            let booked = battles.iter().any(|b| b.side_of_guild(g.m_dwSerial).is_some());
            if g.m_BattleRequest == BattleRequest::Booked && !booked {
                g.m_BattleRequest = BattleRequest::Idle;
            }
        }
    }

    fn tick_guild_battle(&mut self, at: usize, now: i64, out: &mut Vec<ClientGateCommand>) {
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        let left = b.m_iStart - now;
        match b.m_Phase {
            // The hour has passed while the server was off.
            BattlePhase::Wait if left <= -BATTLE_SEC => b.m_Phase = BattlePhase::Return,
            BattlePhase::Wait if left <= NOTIFY_SEC => {
                b.m_Phase = BattlePhase::Notify;
                let first = self.m_CombatRng.next_range_u32(2) as u8;
                (b.m_Side[0].color, b.m_Side[1].color) = (first, 1 - first);
                let sides = [b.m_Side[0].guild, b.m_Side[1].guild];
                let (red, blue) = (b.colored(0).guild, b.colored(1).guild);
                let (red, blue) = (self.guild_name(red), self.guild_name(blue));
                let minutes = (NOTIFY_SEC / 60) as u8;
                let notice = guild_battle_notice(88, minutes, &red, &blue);
                self.send_battle_races(sides, &notice, true, out);
            }
            BattlePhase::Notify if left <= ASK_JOIN_SEC => {
                b.m_Phase = BattlePhase::AskJoin;
                let sides = [b.m_Side[0].guild, b.m_Side[1].guild];
                for (guild, other) in [(sides[0], sides[1]), (sides[1], sides[0])] {
                    let ask = guild_battle_name(55, &self.guild_name(other));
                    if let Some(g) = self.m_GuildMgr.m_Guilds.get(&guild) {
                        g.send_all(&ask, out);
                    }
                }
            }
            BattlePhase::AskJoin if left <= COUNT_DOWN_SEC => {
                b.m_Phase = BattlePhase::CountDown;
                b.send(&guild_byte(65, (COUNT_DOWN_SEC / 60) as u8), out);
            }
            BattlePhase::CountDown if left <= 0 => self.start_guild_battle(at, now, out),
            BattlePhase::InBattle if left <= -BATTLE_SEC => self.finish_guild_battle(at, out),
            BattlePhase::InBattle => self.tick_battle_round(at, now, out),
            BattlePhase::Divide if left <= -(BATTLE_SEC + DIVIDE_SEC) => {
                self.reward_guild_battle(at, out);
            }
            BattlePhase::Return if left <= -(BATTLE_SEC + DIVIDE_SEC + RETURN_SEC) => {
                self.leave_battle_field(at, out);
            }
            _ => {}
        }
    }

    fn battle_field(&self, map_inx: u8) -> Option<BattleField> {
        let row = FIELDS.get(usize::from(map_inx))?;
        let (index, map) = self.map_by_code(row.map)?;
        let start = |code: &str| {
            map.m_pBindDummy.iter().position(|d| d.m_szCode.eq_ignore_ascii_case(code))
        };
        let portal = |code: &str| map.GetPortalInx(code);
        Some(BattleField {
            map: index,
            start: [start(row.start[0])?, start(row.start[1])?],
            goal: [portal(row.goal[0])?, portal(row.goal[1])?],
            regen: [portal(row.regen[0])?, portal(row.regen[1])?, portal(row.regen[2])?],
        })
    }

    fn start_guild_battle(&mut self, at: usize, now: i64, out: &mut Vec<ClientGateCommand>) {
        let map_inx = self.m_GuildBattleMgr.m_Battles[at].m_byMapInx;
        let field = self.battle_field(map_inx);
        if field.is_none() {
            tracing::error!(map_inx, "guild battle map or its places are missing");
        }
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        b.m_Field = field;
        b.m_Phase = BattlePhase::InBattle;
        b.m_Round = Round::Start(now + ROUND_START_SEC);
        let slots: Vec<u16> =
            b.m_Side.iter().flat_map(|s| &s.members).filter_map(|m| m.slot).collect();
        if let Some(field) = field {
            for (color, zone) in field.goal.into_iter().enumerate() {
                let zone_pos = self.portal_center(field.map, zone);
                let create = _circlezone_create_zocl {
                    iPortalInx: zone as i32,
                    byColorInx: color as u8,
                };
                self.battle_object_report(field.map, zone_pos, &create.encode(), out);
            }
        }
        for slot in slots {
            self.move_battle_member(at, slot, out);
        }
    }

    /// `CNormalGuildBattleStateRound*` (`.c:445206-445620`).
    fn tick_battle_round(&mut self, at: usize, now: i64, out: &mut Vec<ClientGateCommand>) {
        let b = &self.m_GuildBattleMgr.m_Battles[at];
        let Some(field) = b.m_Field else {
            return;
        };
        match b.m_Round {
            Round::Start(when) if now >= when => {
                let point = self.m_CombatRng.next_range_u32(field.regen.len() as u32) as usize;
                let portal = field.regen[point];
                let iPortalInx = portal as i32;
                let b = &mut self.m_GuildBattleMgr.m_Battles[at];
                (b.m_Round, b.m_Stone) = (Round::Process, Stone::AtPoint(point));
                let inform = _guild_battle_regen_gravity_stone_inform_zocl { iPortalInx };
                b.send(&inform.encode(), out);
                let on = _gravitystone_regener_alter_state_zocl { iPortalInx, byState: 1 };
                let pos = self.portal_center(field.map, portal);
                self.battle_object_report(field.map, pos, &on.encode(), out);
            }
            Round::Process => {
                let Stone::Carried(slot, until) = b.m_Stone else {
                    return;
                };
                let in_town = self
                    .unit(OBJ_ID_PLAYER, slot)
                    .is_some_and(|u| self.in_town(&u));
                if in_town || now >= until {
                    self.release_carrier(slot, out);
                    let b = &mut self.m_GuildBattleMgr.m_Battles[at];
                    b.m_Stone = Stone::None;
                    b.m_Round = Round::Start(now + ROUND_START_SEC);
                    if !in_town {
                        b.send(&guild_byte(85, 0xFF), out);
                    }
                }
            }
            Round::Return(when) if now >= when => {
                let members = |s: &BattleSide| {
                    let color = s.color;
                    let slots: Vec<u16> = s.members.iter().filter_map(|m| m.slot).collect();
                    slots.into_iter().map(move |slot| (slot, color)).collect::<Vec<_>>()
                };
                let all: Vec<(u16, u8)> = b.m_Side.iter().flat_map(members).collect();
                self.m_GuildBattleMgr.m_Battles[at].m_Round = Round::Start(now + ROUND_START_SEC);
                for (slot, color) in all {
                    self.stop_player(slot, out);
                    self.remove_all_effects(slot, out);
                    self.move_to_battle_start(slot, field, color, MAP_IN_ROUND, out);
                }
            }
            _ => {}
        }
    }

    /// `CNormalGuildBattleStateInBattle::Fin` (`.c:444785`): the higher score wins, then more
    /// goals.
    fn finish_guild_battle(&mut self, at: usize, out: &mut Vec<ClientGateCommand>) {
        if let Stone::Carried(slot, _) = self.m_GuildBattleMgr.m_Battles[at].m_Stone {
            self.release_carrier(slot, out);
        }
        self.remove_dropped_stone(at, out);
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        b.m_Stone = Stone::None;
        b.m_Phase = BattlePhase::Divide;
        let winner = b.winner();
        let sides = [b.m_Side[0].guild, b.m_Side[1].guild];
        let names = sides.map(|g| self.guild_name(g));
        let b = &self.m_GuildBattleMgr.m_Battles[at];
        let (red, blue) = (b.colored(0).guild, b.colored(1).guild);
        let result = match winner {
            None => {
                b.send(&guild_battle_names(76, &self.guild_name(red), &self.guild_name(blue)), out);
                0
            }
            Some(win) => {
                let frames = [77, 78].map(|m| guild_battle_names(m, &names[win], &names[1 - win]));
                for (side, frame) in [(win, &frames[0]), (1 - win, &frames[1])] {
                    for slot in b.m_Side[side].members.iter().filter_map(|m| m.slot) {
                        Self::battle_reply(slot, frame.clone(), out);
                    }
                }
                1 + b.m_Side[win].color
            }
        };
        let notice =
            guild_battle_notice(89, result, &self.guild_name(red), &self.guild_name(blue));
        self.send_battle_races(sides, &notice, false, out);
        self.m_GuildBattleMgr.m_dwRankVer += 1;
        for (side, guild) in sides.into_iter().enumerate() {
            let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
                continue;
            };
            let column = match winner {
                None => 1,
                Some(win) if win == side => 0,
                Some(_) => 2,
            };
            g.m_dwBattle[column] += 1;
            self.guild_info_to_all(guild, out);
        }
        tracing::info!(red, blue, result, "guild battle ended");
    }

    /// `CNormalGuildBattleStateDivide::Fin` (`.c:444878`).
    fn reward_guild_battle(&mut self, at: usize, out: &mut Vec<ClientGateCommand>) {
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        b.m_Phase = BattlePhase::Return;
        let winner = b.winner();
        let sides = b.m_Side.clone();
        for (i, side) in sides.iter().enumerate() {
            let (by_win, points, gold) = match winner {
                None => (2, 50.0, BATTLE_COST_GOLD),
                Some(win) if win == i => (1, 200.0, BATTLE_REWARD_GOLD),
                Some(_) => (0, 10.0, 0.0),
            };
            for slot in side.members.iter().filter_map(|m| m.slot) {
                let inform = _guild_battle_pvp_point_inform_zocl {
                    byWin: by_win,
                    dPvpPoint: points,
                };
                Self::battle_reply(slot, inform.encode(), out);
                self.alter_pvp_point(slot, points, out);
            }
            // Counts for the weekly ranking of the guilds as well (`.c:440849-440878`).
            if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&side.guild) {
                g.m_dWeeklyPoint += points;
            }
            if gold > 0.0 {
                self.move_battle_gold(side.guild, gold, out);
            }
        }
    }

    /// `CNormalGuildBattleStateReturn::Fin` (`.c:444920`): home, and an item for everybody.
    fn leave_battle_field(&mut self, at: usize, out: &mut Vec<ClientGateCommand>) {
        let b = &mut self.m_GuildBattleMgr.m_Battles[at];
        b.m_Field = None;
        let slots: Vec<u16> =
            b.m_Side.iter().flat_map(|s| &s.members).filter_map(|m| m.slot).collect();
        b.send(&RfFrame::new(MSG_TYPE_GUILD, 87, Vec::new()), out);
        for slot in slots {
            let p = &mut self.players[usize::from(slot)];
            if !std::mem::take(&mut p.m_bInGuildBattle) {
                continue;
            }
            p.m_byBattleColor = NO_COLOR;
            let (race, serial, live) = (p.race_index(), p.m_dwAvatorSerial, p.m_bLive);
            if !live {
                self.resurrect(slot, false, out);
            }
            self.force_pull_unit(slot, false, out);
            let home = zs_world::CMapOperation::GetPosStartMap(&self.maps, race, serial);
            if let Some((map, pos)) = home {
                self.change_map(slot, map, 0, pos, crate::guild_room::MAP_OUT_RECALL, out);
                let mut body = vec![0, map as u8];
                body.extend(pos.iter().flat_map(|v| (*v as i16).to_le_bytes()));
                Self::battle_reply(slot, RfFrame::new(4, 27, body), out);
            }
            self.reward_class_item(slot, BATTLE_REWARD_ITEM, 1, out);
        }
    }
}

impl GuildBattle {
    fn winner(&self) -> Option<usize> {
        let points = |i: usize| (self.m_Side[i].score(), self.m_Side[i].goals);
        match points(0).cmp(&points(1)) {
            std::cmp::Ordering::Greater => Some(0),
            std::cmp::Ordering::Less => Some(1),
            std::cmp::Ordering::Equal => None,
        }
    }
}

fn distance(a: [f32; 3], b: [f32; 3]) -> f32 {
    ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) + (a[2] - b[2]).powi(2)).sqrt()
}

/// `[4, 29]` (`_goto_avator_result_zocl`): moved by the server.
pub(crate) fn recall_result(map: u16, pos: [f32; 3], mode: u8) -> RfFrame {
    let mut body = vec![0, map as u8];
    body.extend(pos.iter().flat_map(|v| v.to_le_bytes()));
    body.push(mode);
    RfFrame::new(4, 29, body)
}
