//! Guilds: founding, joining, votes, money, orders of the master, ranks and honour guilds.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - requests: `CPlayer::pc_Guild*` (`.c:84591-87062`)
//! - `CGuild` (`.c:250376-254030`), `CGuildList` (`.c:254700-254933`)
//! - `CHonorGuild` (`.c:254941-255710`), `CGuildMasterEffect` (`.c:446523-446790`)
//! - `CGuildRanking` (`.c:354599-355300`)
//!
//! The original answers most requests after a database round trip and locks the player and the
//! guild money meanwhile. Here the state changes at once, so these waiting codes never appear.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::{BTreeMap, VecDeque};

use zs_db::current_unix_u32;
use zs_protocol::frame::RfFrame;
use zs_protocol::guild_wire::*;

use crate::race_vote::PUNISH_FREE_TARGET;
use crate::clock::LocalTime;
use crate::store_and_trunk::{MAX_DALANT, MAX_GOLD};
use crate::{CMainThread, CPlayer, ClientGateCommand};

pub const MAX_GUILD: usize = 500;
pub const MAX_GUILD_MEMBER: usize = 50;
const MAX_APPLIER: usize = 32;
const MAX_COMMITTEE: usize = 3;
const MAX_MONEY_HISTORY: usize = 100;
/// `CGuildList` pages.
const GUILD_LIST_LINES: usize = 4;
const MAX_GUILD_LIST_PAGE: u8 = 75;

pub const GUILD_ESTABLISH_DALANT: u32 = 24_000_000;
pub const GUILD_EMBLEM_DALANT: u32 = 3_000_000;
const MAX_GUILD_DALANT: f64 = 1_000_000_000.0;
const MAX_GUILD_GOLD: f64 = 500_000.0;
/// Largest amount of one transfer (`0xB2D05E00`).
const MAX_TRANSFER: u32 = 3_000_000_000;

/// `m_byClassInGuild`.
pub const CLASS_MEMBER: u8 = 0;
pub const CLASS_COMMITTEE: u8 = 1;
pub const CLASS_MASTER: u8 = 2;

const MATTER_NEW_MASTER: u8 = 6;
const VOTE_TIME_MS: u64 = 7_200_000;
/// A master who stays away longer can be replaced by a vote.
const MASTER_AWAY_SEC: u32 = 1_814_400;
/// `RankJob` of `WorldSystem.ini`: 23:40.
const RANK_JOB_SECOND: u32 = (23 * 60 + 40) * 60;
/// `[Guild Calc]` defaults (`.c:207016`): the power that grades 2 to 7 need.
const GRADE_POWER: [u32; 6] = [300, 1_500, 3_000, 10_000, 25_000, 30_000];
/// Share of all guilds, in percent, that may have grades 2 to 7.
const GRADE_RATE: [usize; 6] = [95, 85, 65, 35, 15, 5];

/// Result codes that several requests share.
mod code {
    pub const PLAYED_TOO_LONG: u8 = 106;
    pub const NOT_IN_GUILD: u8 = 202;
    pub const NO_RIGHT: u8 = 203;
    pub const NO_APPLIER: u8 = 204;
    pub const FULL: u8 = 206;
    pub const NO_SUCH_GUILD: u8 = 200;
    pub const OTHER_RACE: u8 = 70;
    pub const BAD_AMOUNT: u8 = 101;
    pub const NO_MONEY: u8 = 102;
    pub const GUILD_PURSE_FULL: u8 = 104;
    pub const PLAYER_PURSE_FULL: u8 = 105;
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct GuildMember {
    pub m_dwCharSerial: u32,
    pub m_wszName: String,
    pub m_byClassInGuild: u8,
    pub m_byLv: u8,
    pub m_dwPvpPoint: u32,
    pub m_byRank: u8,
    pub m_byPvpGrade: u8,
    pub m_dwLastConnSec: u32,
    /// Set while the character is in the world.
    pub m_wSlot: Option<u16>,
    pub m_bVote: bool,
}

impl GuildMember {
    fn of(p: &CPlayer) -> Self {
        Self {
            m_dwCharSerial: p.m_dwAvatorSerial,
            m_wszName: p.m_wszAvatorName.clone(),
            m_byLv: p.m_byLevel,
            m_dwPvpPoint: p.m_dPvpPoint as u32,
            m_byPvpGrade: p.m_byPvpGrade,
            m_dwLastConnSec: current_unix_u32(),
            m_wSlot: Some(p.m_wSlotIndex),
            ..Self::default()
        }
    }

    fn is_officer(&self) -> bool {
        matches!(self.m_byClassInGuild, CLASS_COMMITTEE | CLASS_MASTER)
    }
}

#[derive(Debug, Clone)]
pub(crate) struct Applier {
    line: _guild_add_join_applier_inform_zocl,
    slot: u16,
}

/// `_suggested_matter`: the running vote.
#[derive(Debug, Clone, Default)]
pub struct GuildVote {
    pub m_byMatterType: u8,
    pub m_dwMatterDst: u32,
    pub m_dwMatterObj: [u32; 3],
    pub m_dwSynKey: u32,
    pub m_dwSuggesterSerial: u32,
    pub m_wszComment: String,
    pub m_byYes: u8,
    pub m_byNo: u8,
    pub m_Votable: Vec<u32>,
    pub m_u64StartMs: u64,
}

/// `_guild_battle_suggest_matter`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum BattleRequest {
    #[default]
    Idle,
    /// Another guild asks for a battle.
    Asked { from: u32, start: u32, number: u32, map: u32 },
    /// A battle is booked for tomorrow.
    Booked,
}

#[derive(Debug, Clone, Default)]
pub struct CGuild {
    pub m_dwSerial: u32,
    pub m_wszName: String,
    pub m_byRace: u8,
    pub m_byGrade: u8,
    pub m_dwEmblemBack: u32,
    pub m_dwEmblemMark: u32,
    pub m_dTotalDalant: f64,
    pub m_dTotalGold: f64,
    pub m_Members: Vec<GuildMember>,
    pub(crate) m_Appliers: Vec<Applier>,
    pub m_MoneyHistory: VecDeque<GuildMoneyLine>,
    pub m_bPossibleElectMaster: bool,
    pub m_Vote: Option<GuildVote>,
    pub(crate) m_dwVoteSynKey: u32,
    /// Won, draw, lost.
    pub m_dwBattle: [u32; 3],
    pub m_BattleRequest: BattleRequest,
    /// PvP points of this week from guild battles.
    pub m_dWeeklyPoint: f64,
}

impl CGuild {
    pub fn member(&self, serial: u32) -> Option<&GuildMember> {
        self.m_Members.iter().find(|m| m.m_dwCharSerial == serial)
    }

    fn member_mut(&mut self, serial: u32) -> Option<&mut GuildMember> {
        self.m_Members.iter_mut().find(|m| m.m_dwCharSerial == serial)
    }

    pub fn master(&self) -> Option<&GuildMember> {
        self.m_Members.iter().find(|m| m.m_byClassInGuild == CLASS_MASTER)
    }

    fn master_name(&self) -> String {
        self.master().map(|m| m.m_wszName.clone()).unwrap_or_default()
    }

    /// Sends to every member in the world that `who` accepts.
    pub(crate) fn send_to(
        &self,
        frame: &RfFrame,
        who: impl Fn(&GuildMember) -> bool,
        out: &mut Vec<ClientGateCommand>,
    ) {
        for m in self.m_Members.iter().filter(|m| who(m)) {
            if let Some(slot) = m.m_wSlot {
                out.push(ClientGateCommand::SendFrame { slot, frame: frame.clone() });
            }
        }
    }

    pub(crate) fn send_all(&self, frame: &RfFrame, out: &mut Vec<ClientGateCommand>) {
        self.send_to(frame, |_| true, out);
    }

    fn vote_frame(&self, vote: &GuildVote, start: bool, acted: bool) -> RfFrame {
        _guild_vote_process_inform_zocl {
            bStart: start,
            byMatterType: vote.m_byMatterType,
            dwMatterDst: vote.m_dwMatterDst,
            dwMatterObj: vote.m_dwMatterObj,
            dwMatterVoteSynKey: vote.m_dwSynKey,
            dwSuggesterSerial: vote.m_dwSuggesterSerial,
            byLoginSeniorNum: self.votable_online(vote),
            byTotalSeniorNum: vote.m_Votable.len() as u8,
            bActed: acted,
            byApprPoint: vote.m_byYes,
            byOppoPoint: vote.m_byNo,
            DestGuild: Default::default(),
            wszComment: vote.m_wszComment.clone(),
        }
        .encode()
    }

    fn votable_online(&self, vote: &GuildVote) -> u8 {
        let online = |serial: &&u32| self.member(**serial).is_some_and(|m| m.m_wSlot.is_some());
        vote.m_Votable.iter().filter(online).count() as u8
    }

    fn info_frame(&self) -> RfFrame {
        _guild_info_update_inform_zocl {
            dwGuildSerial: self.m_dwSerial,
            byGrade: self.m_byGrade,
            dwEmblemBack: self.m_dwEmblemBack,
            dwEmblemMark: self.m_dwEmblemMark,
            dwTotWin: self.m_dwBattle[0],
            dwTotDraw: self.m_dwBattle[1],
            dwTotLose: self.m_dwBattle[2],
        }
        .encode()
    }

    /// Native: `CGuild::IOMoney` with `SendMsg_IOMoney`. Amounts are negative when paid out.
    pub(crate) fn io_money(
        &mut self,
        who: (u32, &str),
        kind: u8,
        amount: [f64; 2],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let [dalant, gold] = amount;
        self.m_dTotalDalant += dalant;
        self.m_dTotalGold += gold;
        let date = LocalTime::at(current_unix_u32()).stamp();
        self.m_MoneyHistory.push_front(GuildMoneyLine {
            name: who.1.to_string(),
            dalant,
            gold,
            left_dalant: self.m_dTotalDalant,
            left_gold: self.m_dTotalGold,
            date,
        });
        self.m_MoneyHistory.truncate(MAX_MONEY_HISTORY);
        let frame = _guild_io_money_inform_zocl {
            dwIOerSerial: who.0,
            byKind: kind,
            bInPut: dalant > 0.0 || gold > 0.0,
            dIODalant: dalant,
            dIOGold: gold,
            dTotalDalant: self.m_dTotalDalant,
            dTotalGold: self.m_dTotalGold,
            byDate: date,
        }
        .encode();
        self.send_all(&frame, out);
    }

    fn drop_applier(&mut self, serial: u32, del_code: u8, out: &mut Vec<ClientGateCommand>) {
        self.m_Appliers.retain(|a| a.line.dwApplierSerial != serial);
        let gone = _guild_del_join_applier_inform_zocl {
            dwApplierSerial: serial,
            byDelCode: del_code,
        };
        self.send_to(&gone.encode(), GuildMember::is_officer, out);
    }

    /// `SetGrade` of the ranking: total level plus a part of the PvP points.
    fn power(&self) -> u64 {
        let level: u64 = self.m_Members.iter().map(|m| u64::from(m.m_byLv)).sum();
        let pvp: u64 = self.m_Members.iter().map(|m| u64::from(m.m_dwPvpPoint)).sum();
        level + pvp / 10_000
    }
}

/// One honour guild with its part of the auction tax in percent.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct HonorGuild {
    pub serial: u32,
    pub tax: u8,
}

#[derive(Debug, Clone, Default)]
pub struct GuildManager {
    pub m_Guilds: BTreeMap<u32, CGuild>,
    pub m_NextSerial: u32,
    /// Honour guilds of each race, and the list that follows at the next day change.
    pub m_Honor: [Vec<HonorGuild>; 3],
    pub m_NextHonor: [Option<Vec<HonorGuild>>; 3],
    m_LastDay: Option<i32>,
    m_LastRankDay: Option<i32>,
}

impl GuildManager {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn find_by_name(&self, name: &str) -> Option<u32> {
        self.m_Guilds.values().find(|g| g.m_wszName == name).map(|g| g.m_dwSerial)
    }

    /// The place of a guild among the honour guilds of its race; 0xFF: none.
    pub(crate) fn honor_rank(&self, race: u8, serial: u32) -> u8 {
        self.m_Honor
            .get(usize::from(race))
            .and_then(|list| list.iter().position(|h| h.serial == serial))
            .map_or(0xFF, |i| i as u8)
    }

    fn honor_lines(&self, list: &[HonorGuild]) -> Vec<_guild_honor_line> {
        list.iter()
            .filter_map(|h| {
                let g = self.m_Guilds.get(&h.serial)?;
                Some(_guild_honor_line {
                    dwGuildSerial: g.m_dwSerial,
                    dwEmblemBack: g.m_dwEmblemBack,
                    dwEmblemMark: g.m_dwEmblemMark,
                    wszGuildName: g.m_wszName.clone(),
                    wszMasterName: g.master_name(),
                    byTaxRate: h.tax,
                })
            })
            .collect()
    }
}

/// Bonus of a guild master in percent (`CGuildMasterEffect`, `.c:446523`): attack and defence.
pub(crate) fn master_bonus_percent(grade: u8) -> u8 {
    match grade {
        3 => 3,
        4 => 6,
        5 => 9,
        6 => 12,
        7 => 16,
        8 => 20,
        _ => 0,
    }
}

/// The original accepts what the national code page calls a normal string.
fn is_guild_name(name: &str) -> bool {
    !name.is_empty() && name.len() < GUILD_NAME_LEN && name.chars().all(char::is_alphanumeric)
}

impl CMainThread {
    fn guild_reply(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    fn in_world(&self, slot: u16) -> bool {
        self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad && p.m_bMapIn)
    }

    /// The guild of a player and the membership line.
    pub(crate) fn guild_of(&self, slot: u16) -> Option<(&CGuild, &GuildMember)> {
        let p = &self.players[usize::from(slot)];
        let guild = self.m_GuildMgr.m_Guilds.get(&p.m_dwGuildSerial)?;
        Some((guild, guild.member(p.m_dwAvatorSerial)?))
    }

    pub(crate) fn is_guild_master(&self, slot: u16) -> bool {
        self.guild_of(slot).is_some_and(|(_, me)| me.m_byClassInGuild == CLASS_MASTER)
    }

    /// `[27, 1]` (`.c:84591`).
    pub fn pc_GuildEstablishRequest(
        &mut self,
        slot: u16,
        req: &_guild_establish_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) || self.players[usize::from(slot)].m_DTrade.m_bTrading {
            return;
        }
        if is_guild_name(&req.wszGuildName)
            && self.is_punished_and_told(slot, PUNISH_FREE_TARGET, out)
        {
            return;
        }
        if self.played_too_long(slot) {
            return Self::guild_reply(slot, guild_byte(2, code::PLAYED_TOO_LONG), out);
        }
        match self.guild_founders(slot, &req.wszGuildName) {
            Ok(founders) => self.found_guild(slot, &req.wszGuildName, &founders, out),
            Err(code) => Self::guild_reply(slot, guild_byte(2, code), out),
        }
    }

    /// Checks everything in the native order and returns the party members who found the guild.
    fn guild_founders(&self, slot: u16, name: &str) -> Result<Vec<u16>, u8> {
        let idx = usize::from(slot);
        let me = &self.players[idx];
        let release = self.cfg.release_service_mode;
        let staff = self.users[idx].m_byUserDgr != 0;
        if !is_guild_name(name) {
            return Err(15);
        }
        let party = self.party_members(slot);
        if party.is_empty() {
            return Err(1);
        }
        if party[0] != slot {
            return Err(2);
        }
        if release && staff {
            return Err(13);
        }
        if me.m_dwDalant < GUILD_ESTABLISH_DALANT {
            return Err(12);
        }
        if self.m_GuildMgr.m_Guilds.len() >= MAX_GUILD {
            return Err(10);
        }
        let wanted = if release { 8 } else { 2 };
        let founders: Vec<u16> = party.into_iter().take(wanted).collect();
        for &m in &founders {
            let p = &self.players[usize::from(m)];
            if !p.m_bLive || !p.m_bMapIn {
                return Err(9);
            }
            if self.is_punished(m, PUNISH_FREE_TARGET) {
                return Err(70);
            }
            if p.m_dwGuildSerial != 0 {
                return Err(7);
            }
            if p.m_dwApplyGuild != 0 {
                return Err(8);
            }
            if p.m_byLastClassGrade < 1 {
                return Err(11);
            }
            if p.race_index() != me.race_index() {
                return Err(code::OTHER_RACE);
            }
        }
        // With `ReleaseType` other than Release, staff accounts need only two members.
        if founders.len() < 8 && (release || !staff) {
            return Err(9);
        }
        if self.m_GuildMgr.find_by_name(name).is_some() {
            return Err(4);
        }
        Ok(founders)
    }

    /// Native: `Guild_Insert_Complete` (`.c:85540`). A new guild has no master: the members elect
    /// one.
    fn found_guild(
        &mut self,
        slot: u16,
        name: &str,
        founders: &[u16],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let founder = &mut self.players[usize::from(slot)];
        founder.m_dwDalant -= GUILD_ESTABLISH_DALANT;
        let race = founder.race_index();
        let serial = self.m_GuildMgr.m_NextSerial.max(1);
        self.m_GuildMgr.m_NextSerial = serial.saturating_add(1);
        let member = |(rank, m): (usize, &u16)| GuildMember {
            m_byRank: rank as u8,
            ..GuildMember::of(&self.players[usize::from(*m)])
        };
        let guild = CGuild {
            m_dwSerial: serial,
            m_wszName: name.to_string(),
            m_byRace: race,
            m_byGrade: 1,
            m_dwEmblemBack: u32::MAX,
            m_dwEmblemMark: u32::MAX,
            m_Members: founders.iter().enumerate().map(member).collect(),
            m_bPossibleElectMaster: true,
            ..CGuild::default()
        };
        self.m_GuildMgr.m_Guilds.insert(serial, guild);
        tracing::info!(slot, serial, name, "guild founded");
        for &m in founders {
            self.players[usize::from(m)].m_dwGuildSerial = serial;
            self.send_guild_download(m, GUILD_DOWN_ESTABLISH, out);
            self.guild_changed_inform(m, out);
        }
        self.SendMsg_AlterMoneyInform(slot, 0, out);
    }

    /// `UpdateVisualVer` and `[27, 39]`: the people around see another guild.
    fn guild_changed_inform(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1).max(1);
        let frame = _guild_join_other_inform_zocl {
            dwAvatorSerial: p.m_dwAvatorSerial,
            dwGuildSerial: if p.m_dwGuildSerial == 0 { u32::MAX } else { p.m_dwGuildSerial },
            wVisualVersion: p.m_wEquipVer,
        };
        out.push(ClientGateCommand::CircleReport {
            recipients: self.current_aoi_for_slot(slot),
            except_slot: Some(slot),
            frame: frame.encode(),
        });
    }

    fn member_place(&self, serial: u32, slot: u16) -> _guild_member_login_inform_zocl {
        let map = self.players[usize::from(slot)].m_wMapIndex;
        let byRegionIndex = self.players[usize::from(slot)].region_code();
        _guild_member_login_inform_zocl { dwSerial: serial, wMapCode: map, byRegionIndex }
    }

    /// `[27, 5]` (`.c:84878`), once in a login.
    pub fn pc_GuildDownloadRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(p) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if p.m_bLoad && !std::mem::replace(&mut p.m_bGuildDownload, true) {
            self.send_guild_download(slot, GUILD_DOWN_LOGIN, out);
        }
    }

    /// Native: `CGuild::SendMsg_DownPacket` (`.c:251835`).
    fn send_guild_download(&self, slot: u16, kind: u8, out: &mut Vec<ClientGateCommand>) {
        let Some((g, me)) = self.guild_of(slot) else {
            return;
        };
        let room = self.m_GuildRooms.room_of(g.m_byRace, g.m_dwSerial);
        let now = current_unix_u32();
        let download = _guild_member_download_zocl {
            byDownType: kind,
            dwGuildSerial: g.m_dwSerial,
            byGuildGrade: g.m_byGrade,
            dwEmblemBack: g.m_dwEmblemBack,
            dwEmblemMark: g.m_dwEmblemMark,
            dDalant: g.m_dTotalDalant,
            dGold: g.m_dTotalGold,
            byGuildRoomType: room.map_or(2, |r| r.room_type),
            GuildRoomRestTime: room.map_or(0, |r| r.until.saturating_sub(now) as i32),
            byCurTax: 0xFF,
            dwTotWin: g.m_dwBattle[0],
            dwTotDraw: g.m_dwBattle[1],
            dwTotLose: g.m_dwBattle[2],
            bPossibleElectMaster: g.m_bPossibleElectMaster,
            wszGuildName: g.m_wszName.clone(),
            Members: g
                .m_Members
                .iter()
                .map(|m| GuildMemberLine {
                    name: m.m_wszName.clone(),
                    serial: m.m_dwCharSerial,
                    level: m.m_byLv,
                    pvp_point: m.m_dwPvpPoint,
                    class: m.m_byClassInGuild,
                    rank: m.m_byRank,
                })
                .collect(),
        };
        Self::guild_reply(slot, download.encode(), out);
        if me.is_officer() {
            let lines: Vec<_> = g.m_Appliers.iter().map(|a| a.line.clone()).collect();
            Self::guild_reply(slot, guild_applier_download(&lines), out);
        }
        if let Some(vote) = &g.m_Vote {
            Self::guild_reply(slot, g.vote_frame(vote, false, me.m_bVote), out);
        }
        Self::guild_reply(slot, guild_money_download(g.m_MoneyHistory.iter()), out);
        let places: Vec<_> = g
            .m_Members
            .iter()
            .filter_map(|m| Some(self.member_place(m.m_dwCharSerial, m.m_wSlot?)))
            .collect();
        Self::guild_reply(slot, guild_buddy_download(&places), out);
    }

    /// `[27, 6]` (`.c:84896`).
    pub fn pc_GuildJoinApplyRequest(
        &mut self,
        slot: u16,
        req: &_guild_join_apply_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) || self.is_punished_and_told(slot, PUNISH_FREE_TARGET, out) {
            return;
        }
        let idx = usize::from(slot);
        let me = &self.players[idx];
        let serial = self.m_GuildMgr.find_by_name(&req.wszGuildName);
        let guild = serial.and_then(|s| self.m_GuildMgr.m_Guilds.get(&s));
        let ret = match guild {
            _ if self.played_too_long(slot) => code::PLAYED_TOO_LONG,
            None => code::NO_SUCH_GUILD,
            Some(_) if me.m_dwGuildSerial != 0 => 22,
            Some(_) if me.m_dwApplyGuild != 0 => 23,
            Some(g) if g.m_Members.len() >= MAX_GUILD_MEMBER => 24,
            Some(g) if g.m_Appliers.len() >= MAX_APPLIER => 25,
            Some(g) if g.m_byRace != me.race_index() => code::OTHER_RACE,
            Some(_) if self.cfg.release_service_mode && self.users[idx].m_byUserDgr != 0 => 255,
            Some(_) => 0,
        };
        let result = _guild_join_apply_result_zocl {
            byRetCode: ret,
            dwRemainingTime: 0,
            dwGuildSerial: guild.map_or(u32::MAX, |g| g.m_dwSerial),
            wszGuildName: guild.map(|g| g.m_wszName.clone()).unwrap_or_default(),
        };
        if let (0, Some(serial)) = (ret, serial) {
            let line = _guild_add_join_applier_inform_zocl {
                dwApplierSerial: me.m_dwAvatorSerial,
                wszName: me.m_wszAvatorName.clone(),
                byLv: me.m_byLevel,
                dwPvpPoint: me.m_dPvpPoint as u32,
                dwApplyTime: self.now_ms() as u32,
            };
            self.players[idx].m_dwApplyGuild = serial;
            if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&serial) {
                g.send_to(&line.encode(), GuildMember::is_officer, out);
                g.m_Appliers.push(Applier { line, slot });
            }
        }
        Self::guild_reply(slot, result.encode(), out);
    }

    /// `[27, 10]` (`.c:84986`).
    pub fn pc_GuildJoinApplyCancelRequest(
        &mut self,
        slot: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if self.in_world(slot) {
            let ret = if self.played_too_long(slot) {
                code::PLAYED_TOO_LONG
            } else if self.withdraw_application(slot, out) { 0 } else { code::NO_APPLIER };
            Self::guild_reply(slot, guild_byte(11, ret), out);
        }
    }

    fn withdraw_application(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        let p = &mut self.players[usize::from(slot)];
        let guild = std::mem::take(&mut p.m_dwApplyGuild);
        let serial = p.m_dwAvatorSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return false;
        };
        g.drop_applier(serial, 2, out);
        true
    }

    /// `[27, 13]` (`.c:85028`).
    pub fn pc_GuildJoinAcceptRequest(
        &mut self,
        slot: u16,
        req: &_guild_join_accept_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) {
            return;
        }
        match self.applier_slot(slot, req.dwApplierSerial) {
            Err(ret) => {
                let fail = _guild_join_accept_fail_zocl {
                    byRetCode: ret,
                    dwApplierSerial: req.dwApplierSerial,
                };
                Self::guild_reply(slot, fail.encode(), out);
            }
            Ok(applier) if req.bAccept => self.guild_member_joins(slot, applier, out),
            Ok(applier) => {
                Self::guild_reply(applier, guild_byte(12, 0), out);
                self.players[usize::from(applier)].m_dwApplyGuild = 0;
                let guild = self.players[usize::from(slot)].m_dwGuildSerial;
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) {
                    g.drop_applier(req.dwApplierSerial, 1, out);
                }
            }
        }
    }

    fn applier_slot(&self, slot: u16, applier: u32) -> Result<u16, u8> {
        if self.played_too_long(slot) {
            return Err(code::PLAYED_TOO_LONG);
        }
        let (g, me) = self.guild_of(slot).ok_or(code::NOT_IN_GUILD)?;
        let found = g.m_Appliers.iter().find(|a| a.line.dwApplierSerial == applier);
        let applier = found.ok_or(code::NO_APPLIER)?;
        if !me.is_officer() {
            return Err(code::NO_RIGHT);
        }
        if g.m_Members.len() >= MAX_GUILD_MEMBER {
            return Err(code::FULL);
        }
        if self.players[usize::from(applier.slot)].race_index() != g.m_byRace {
            return Err(code::OTHER_RACE);
        }
        Ok(applier.slot)
    }

    /// Native: `Guild_Join_Accept_Complete` (`.c:85930`).
    fn guild_member_joins(&mut self, slot: u16, applier: u16, out: &mut Vec<ClientGateCommand>) {
        let accepter = self.players[usize::from(slot)].m_dwAvatorSerial;
        let guild = self.players[usize::from(slot)].m_dwGuildSerial;
        let mut new = GuildMember::of(&self.players[usize::from(applier)]);
        let serial = new.m_dwCharSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return;
        };
        g.drop_applier(serial, 0, out);
        new.m_byRank = g.m_Members.len() as u8;
        let inform = _guild_join_accept_inform_zocl {
            dwAccepterSerial: accepter,
            dwApplierSerial: serial,
            wszName: new.m_wszName.clone(),
            byClassInGuild: CLASS_MEMBER,
            byLv: new.m_byLv,
            dwPvpPoint: new.m_dwPvpPoint,
            byGuildRank: new.m_byRank,
        };
        g.send_all(&inform.encode(), out);
        g.m_Members.push(new);
        let p = &mut self.players[usize::from(applier)];
        p.m_dwApplyGuild = 0;
        p.m_dwGuildSerial = guild;
        p.m_bGuildDownload = true;
        self.send_guild_download(applier, GUILD_DOWN_JOINED, out);
        self.guild_changed_inform(applier, out);
        self.guild_member_inform(applier, out);
        self.guild_battle_joins_guild(applier, out);
    }

    /// `[27, 44]` to the whole guild.
    fn guild_member_inform(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if let Some((g, me)) = self.guild_of(slot) {
            g.send_all(&self.member_place(me.m_dwCharSerial, slot).encode(), out);
        }
    }

    /// `[27, 16]` (`.c:85144`).
    pub fn pc_GuildSelfLeaveRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.in_world(slot) {
            return;
        }
        if self.played_too_long(slot) {
            return Self::guild_reply(slot, guild_byte(17, code::PLAYED_TOO_LONG), out);
        }
        if self.guild_of(slot).is_none() {
            Self::guild_reply(slot, guild_byte(17, code::NOT_IN_GUILD), out);
            return;
        }
        let p = &self.players[usize::from(slot)];
        let (guild, serial) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        self.guild_member_leaves(guild, serial, true, out);
        Self::guild_reply(slot, guild_byte(17, 0), out);
    }

    /// Native: `Guild_Self_Leave_Complete` and `Guild_Force_Leave_Complete` (`.c:85700-85860`).
    fn guild_member_leaves(
        &mut self,
        guild: u32,
        serial: u32,
        by_self: bool,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(m) = self.m_GuildMgr.m_Guilds.get(&guild).and_then(|g| g.member(serial)) else {
            return;
        };
        let (slot, was_master) = (m.m_wSlot, m.m_byClassInGuild == CLASS_MASTER);
        if let Some(slot) = slot {
            self.guild_battle_leaves_guild(slot, out);
            self.put_out_of_guild_room(slot, out);
            self.players[usize::from(slot)].m_dwGuildSerial = 0;
            self.guild_changed_inform(slot, out);
        }
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return;
        };
        g.m_Members.retain(|m| m.m_dwCharSerial != serial);
        let left = _guild_leave_inform_zocl {
            bSelf: by_self,
            bPunised: false,
            dwMemberSerial: serial,
        };
        g.send_all(&left.encode(), out);
        let about = |v: &GuildVote| v.m_dwSuggesterSerial == serial || v.m_dwMatterDst == serial;
        if let Some(vote) = g.m_Vote.take_if(|v| about(v)) {
            // The original sends the serial of the member when the candidate left (`.c:251240`);
            // the client then keeps the vote window open. Here it is always the key of the vote.
            let stop = _guild_vote_stop_zocl { dwMatterVoteSynKey: vote.m_dwSynKey };
            g.send_all(&stop.encode(), out);
        }
        if was_master {
            g.m_bPossibleElectMaster = true;
        }
        if g.m_Members.is_empty() {
            self.disband_guild(guild, out);
        }
        if let Some(slot) = slot {
            self.guild_master_effect(slot, out);
        }
    }

    fn recalc_after_guild_change(&mut self, slot: u16) {
        let grade = self
            .guild_of(slot)
            .filter(|(_, m)| m.m_byClassInGuild == CLASS_MASTER)
            .map_or(0, |(g, _)| g.m_byGrade);
        let p = &mut self.players[usize::from(slot)];
        if p.m_byGuildMasterGrade != grade {
            p.m_byGuildMasterGrade = grade;
            p.recalc_max_vitals(self.data_tables.as_deref());
        }
    }

    /// Native: `CGuildMasterEffect::in_player` / `out_player` / `change_player`: works out the
    /// bonus again and tells the player with `[27, 120]` when it changed.
    fn guild_master_effect(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let old = self.players[usize::from(slot)].m_byGuildMasterGrade;
        self.recalc_after_guild_change(slot);
        let new = self.players[usize::from(slot)].m_byGuildMasterGrade;
        let (sub, add) = (master_bonus_percent(old), master_bonus_percent(new));
        if sub == add {
            return;
        }
        let state = match (sub, add) {
            (0, _) => 0,
            (_, 0) => 1,
            _ => 2,
        };
        let frame = _guild_master_info_zocl {
            byState: state,
            byGrade: if add == 0 { old } else { new },
            byEffSubAttack: sub,
            byEffSubDefence: sub,
            byEffAddAttack: add,
            byEffAddDefence: add,
        };
        Self::guild_reply(slot, frame.encode(), out);
        self.SenseState(slot, out);
    }

    /// Native: `Guild_Disjoint_Complete` (`.c:86330`): the last member left.
    fn disband_guild(&mut self, guild: u32, out: &mut Vec<ClientGateCommand>) {
        let Some(g) = self.m_GuildMgr.m_Guilds.remove(&guild) else {
            return;
        };
        let gone = _guild_disjoint_inform_zocl { dwGuildSerial: guild }.encode();
        for a in &g.m_Appliers {
            self.players[usize::from(a.slot)].m_dwApplyGuild = 0;
            Self::guild_reply(a.slot, gone.clone(), out);
        }
        self.release_guild_room(guild, out);
        tracing::info!(guild, name = g.m_wszName, "guild closed, no members left");
    }

    /// `[27, 19]` (`.c:85222`): only the election of a master is open to a vote (`.c:193250`).
    pub fn pc_GuildOfferSuggestRequest(
        &mut self,
        slot: u16,
        req: &_guild_offer_suggest_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) || req.byMatterType != MATTER_NEW_MASTER {
            return;
        }
        let ret = match self.guild_of(slot) {
            _ if self.played_too_long(slot) => code::PLAYED_TOO_LONG,
            None => code::NOT_IN_GUILD,
            Some((g, _)) if g.m_Vote.is_some() => 61,
            Some((g, _)) => match g.member(req.dwMatterDst) {
                None => 63,
                Some(m) if m.m_byClassInGuild == CLASS_MASTER => 67,
                Some(_) if !g.m_bPossibleElectMaster => 178,
                Some(_) => 0,
            },
        };
        if ret == 0 {
            let now = self.now_ms();
            let p = &self.players[usize::from(slot)];
            let suggester = p.m_dwAvatorSerial;
            if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&p.m_dwGuildSerial) {
                g.m_dwVoteSynKey = g.m_dwVoteSynKey.wrapping_add(1);
                g.m_Members.iter_mut().for_each(|m| m.m_bVote = false);
                let vote = GuildVote {
                    m_byMatterType: req.byMatterType,
                    m_dwMatterDst: req.dwMatterDst,
                    m_dwMatterObj: req.dwMatterObj,
                    m_dwSynKey: g.m_dwVoteSynKey,
                    m_dwSuggesterSerial: suggester,
                    m_wszComment: req.wszComment.clone(),
                    // The proposal itself counts as one yes; the proposer may still vote.
                    m_byYes: 1,
                    m_byNo: 0,
                    m_Votable: g.m_Members.iter().map(|m| m.m_dwCharSerial).collect(),
                    m_u64StartMs: now,
                };
                g.send_all(&g.vote_frame(&vote, true, false), out);
                g.m_Vote = Some(vote);
            }
        }
        Self::guild_reply(slot, guild_byte(20, ret), out);
    }

    /// `[27, 21]` (`.c:85298`).
    pub fn pc_GuildCancelSuggestRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.in_world(slot) {
            return;
        }
        let p = &self.players[usize::from(slot)];
        let (guild, serial) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        let tired = self.played_too_long(slot);
        let ret = match self.m_GuildMgr.m_Guilds.get_mut(&guild) {
            _ if tired => code::PLAYED_TOO_LONG,
            None => code::NOT_IN_GUILD,
            Some(g) => match g.m_Vote.take_if(|v| v.m_dwSuggesterSerial == serial) {
                None => code::NO_RIGHT,
                Some(vote) => {
                    let frame =
                        _guild_cancel_suggest_inform_zocl { dwMatterVoteSynKey: vote.m_dwSynKey };
                    let votable = |m: &GuildMember| {
                        m.m_dwCharSerial != serial && vote.m_Votable.contains(&m.m_dwCharSerial)
                    };
                    g.send_to(&frame.encode(), votable, out);
                    0
                }
            },
        };
        Self::guild_reply(slot, guild_byte(22, ret), out);
    }

    /// `[27, 25]` (`.c:85335`).
    pub fn pc_GuildVoteRequest(
        &mut self,
        slot: u16,
        req: &_guild_vote_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) || req.byVoteCode > 1 {
            return;
        }
        let p = &self.players[usize::from(slot)];
        let (guild, serial) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        let tired = self.played_too_long(slot);
        let ret = match self.m_GuildMgr.m_Guilds.get_mut(&guild) {
            _ if tired => code::PLAYED_TOO_LONG,
            None => code::NOT_IN_GUILD,
            Some(g) => g.cast_vote(serial, req, out),
        };
        let result = _guild_vote_result_zocl {
            dwMatterVoteSynKey: req.dwMatterVoteSynKey,
            byRetCode: ret,
        };
        Self::guild_reply(slot, result.encode(), out);
    }

    /// `[27, 33]` (`.c:85394`): no answer for an unknown guild.
    pub fn pc_GuildQueryInfoRequest(
        &self,
        slot: u16,
        guild: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(g) = self.m_GuildMgr.m_Guilds.get(&guild) else {
            return;
        };
        let info = _guild_query_info_result_zocl {
            dwGuildSerial: g.m_dwSerial,
            wszGuildName: g.m_wszName.clone(),
            byGuildGrade: g.m_byGrade,
            dwEmblemBack: g.m_dwEmblemBack,
            dwEmblemMark: g.m_dwEmblemMark,
            dwTotWin: g.m_dwBattle[0],
            dwTotDraw: g.m_dwBattle[1],
            dwTotLose: g.m_dwBattle[2],
            byCurTax: 0xFF,
        };
        Self::guild_reply(slot, info.encode(), out);
    }

    /// `[27, 35]` (`.c:85418`).
    pub fn pc_GuildPushMoneyRequest(
        &mut self,
        slot: u16,
        req: &_guild_push_money_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) || self.players[usize::from(slot)].m_DTrade.m_bTrading {
            return;
        }
        let (dalant, gold) = (req.dwAddDalant, req.dwAddGold);
        let p = &mut self.players[usize::from(slot)];
        let ret = match self.m_GuildMgr.m_Guilds.get_mut(&p.m_dwGuildSerial) {
            None => code::NOT_IN_GUILD,
            Some(_) if dalant > MAX_TRANSFER || gold > MAX_TRANSFER => code::BAD_AMOUNT,
            Some(_) if p.m_dwDalant < dalant || p.m_dwGold < gold => code::NO_MONEY,
            Some(g)
                if g.m_dTotalDalant + f64::from(dalant) > MAX_GUILD_DALANT
                    || g.m_dTotalGold + f64::from(gold) > MAX_GUILD_GOLD =>
            {
                code::GUILD_PURSE_FULL
            }
            Some(g) => {
                p.m_dwDalant -= dalant;
                p.m_dwGold -= gold;
                let who = (p.m_dwAvatorSerial, p.m_wszAvatorName.as_str());
                g.io_money(who, GUILD_IO_NORMAL, [f64::from(dalant), f64::from(gold)], out);
                0
            }
        };
        let result = _guild_push_money_result_zocl {
            byRetCode: ret,
            dwLeftDalant: p.m_dwDalant,
            dwLeftGold: p.m_dwGold,
        };
        if ret == 0 {
            self.SendMsg_AlterMoneyInform(slot, 0, out);
        }
        Self::guild_reply(slot, result.encode(), out);
    }

    /// `[27, 123]` (`.c:86853`): the orders of the master.
    pub fn pc_GuildManageRequest(
        &mut self,
        slot: u16,
        req: &_guild_manage_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot) {
            return;
        }
        let guild = match self.guild_of(slot) {
            None => Err(code::NOT_IN_GUILD),
            Some((_, m)) if m.m_byClassInGuild != CLASS_MASTER => Err(code::NO_RIGHT),
            Some((g, _)) => Ok(g.m_dwSerial),
        };
        let done = guild.and_then(|guild| match req.byType {
            0 => self.propose_guild_battle(guild, req, out),
            1 => self.expel_guild_member(guild, req.dwDst, out),
            2 => self.pay_guild_money(guild, req.dwDst, [req.dwObj1, req.dwObj2], out),
            3 => self.buy_guild_emblem(guild, req, out),
            4 => self.set_guild_committee(guild, req.dwDst, req.dwObj1 != 0, out),
            5 => self.answer_guild_battle(guild, req.dwDst != 0, out),
            _ => Ok(()),
        });
        Self::guild_reply(slot, guild_byte(124, done.err().unwrap_or(0)), out);
    }

    /// `.c:253453`. The original lets the master expel himself too.
    fn expel_guild_member(
        &mut self,
        guild: u32,
        serial: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let known = self.m_GuildMgr.m_Guilds.get(&guild).is_some_and(|g| g.member(serial).is_some());
        if !known {
            return Err(code::NOT_IN_GUILD);
        }
        self.guild_member_leaves(guild, serial, false, out);
        Ok(())
    }

    /// `.c:253486`: the receiver must be in the world.
    fn pay_guild_money(
        &mut self,
        guild: u32,
        serial: u32,
        [dalant, gold]: [u32; 2],
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let g = self.m_GuildMgr.m_Guilds.get_mut(&guild).ok_or(code::NOT_IN_GUILD)?;
        let slot = g.member(serial).and_then(|m| m.m_wSlot).ok_or(code::NOT_IN_GUILD)?;
        if dalant > MAX_TRANSFER || gold > MAX_TRANSFER {
            return Err(code::BAD_AMOUNT);
        }
        if f64::from(dalant) > g.m_dTotalDalant || f64::from(gold) > g.m_dTotalGold {
            return Err(code::NO_MONEY);
        }
        let p = &mut self.players[usize::from(slot)];
        let room = |have: u32, add: u32, max: u32| have.checked_add(add).filter(|v| *v <= max);
        let new_dalant = room(p.m_dwDalant, dalant, MAX_DALANT).ok_or(code::PLAYER_PURSE_FULL)?;
        let new_gold = room(p.m_dwGold, gold, MAX_GOLD).ok_or(code::PLAYER_PURSE_FULL)?;
        (p.m_dwDalant, p.m_dwGold) = (new_dalant, new_gold);
        let who = (serial, p.m_wszAvatorName.as_str());
        g.io_money(who, GUILD_IO_NORMAL, [-f64::from(dalant), -f64::from(gold)], out);
        self.SendMsg_AlterMoneyInform(slot, 0, out);
        Ok(())
    }

    /// `.c:253539`.
    fn buy_guild_emblem(
        &mut self,
        guild: u32,
        req: &_guild_manage_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let (back, mark) = (req.dwObj1, req.dwObj2);
        let same = |g: &CGuild| g.m_dwEmblemBack == back && g.m_dwEmblemMark == mark;
        let taken = self.m_GuildMgr.m_Guilds.values().any(same);
        let g = self.m_GuildMgr.m_Guilds.get_mut(&guild).ok_or(code::NOT_IN_GUILD)?;
        if g.m_byGrade < 2 {
            return Err(code::NO_RIGHT);
        }
        let price = f64::from(GUILD_EMBLEM_DALANT);
        if g.m_dTotalDalant < price {
            return Err(code::NO_MONEY);
        }
        if taken {
            return Err(65);
        }
        (g.m_dwEmblemBack, g.m_dwEmblemMark) = (back, mark);
        g.io_money((req.dwDst, ""), GUILD_IO_EMBLEM, [-price, 0.0], out);
        self.guild_info_to_all(guild, out);
        Ok(())
    }

    /// `[27, 40]` to everybody in the world (`.c:251945`).
    pub(crate) fn guild_info_to_all(&self, guild: u32, out: &mut Vec<ClientGateCommand>) {
        let Some(g) = self.m_GuildMgr.m_Guilds.get(&guild) else {
            return;
        };
        let frame = g.info_frame();
        for p in self.players.iter().filter(|p| p.m_bLoad && p.m_bMapIn) {
            Self::guild_reply(p.m_wSlotIndex, frame.clone(), out);
        }
    }

    /// `.c:253652`.
    fn set_guild_committee(
        &mut self,
        guild: u32,
        serial: u32,
        appoint: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let g = self.m_GuildMgr.m_Guilds.get_mut(&guild).ok_or(code::NOT_IN_GUILD)?;
        let committee = |m: &&GuildMember| m.m_byClassInGuild == CLASS_COMMITTEE;
        let seats = g.m_Members.iter().filter(committee).count();
        let m = g.member_mut(serial).ok_or(code::NOT_IN_GUILD)?;
        match (appoint, m.m_byClassInGuild) {
            (true, CLASS_COMMITTEE) => return Err(174),
            (true, CLASS_MASTER) => return Err(175),
            (true, _) if seats >= MAX_COMMITTEE => return Err(176),
            (false, class) if class != CLASS_COMMITTEE => return Err(177),
            _ => {}
        }
        m.m_byClassInGuild = if appoint { CLASS_COMMITTEE } else { CLASS_MEMBER };
        let line = _guild_member_grade {
            dwMemberSerial: serial,
            byRank: m.m_byRank,
            byGrade: m.m_byClassInGuild,
        };
        let inform = _guild_manage_committee_inform_zocl {
            bAppoint: appoint,
            wszName: m.m_wszName.clone(),
        };
        let grades = _guild_alter_member_grade_inform_zocl { MemberList: vec![line] };
        g.send_all(&grades.encode(), out);
        g.send_all(&inform.encode(), out);
        Ok(())
    }

    /// `[27, 115]` (`.c:254801`): the guilds of the race, for its leader.
    pub fn pc_GuildListRequest(&self, slot: u16, page: u8, out: &mut Vec<ClientGateCommand>) {
        if !self.in_world(slot) || page >= MAX_GUILD_LIST_PAGE {
            return;
        }
        let me = &self.players[usize::from(slot)];
        if !self.is_race_boss(me) {
            return;
        }
        let guilds: Vec<&CGuild> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .filter(|g| g.m_byRace == me.race_index())
            .collect();
        let last = (guilds.len().saturating_sub(1) / GUILD_LIST_LINES) as u8;
        let page = page.min(last);
        let line = |g: &&CGuild| _guild_list_line {
            byGrade: g.m_byGrade,
            wszGuildName: g.m_wszName.clone(),
            wszMasterName: g.master_name(),
        };
        let lines = guilds.iter().skip(usize::from(page) * GUILD_LIST_LINES).take(GUILD_LIST_LINES);
        let list = _guild_list_result_zocl {
            byPage: page,
            byMaxPage: last + 1,
            GuildList: lines.map(line).collect(),
        };
        Self::guild_reply(slot, list.encode(), out);
    }

    /// `[27, 111]` -> `[27, 112]`: the honour guilds of the own race.
    pub fn pc_GuildHonorListRequest(&self, slot: u16, ui: u8, out: &mut Vec<ClientGateCommand>) {
        if self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            let race = usize::from(self.players[usize::from(slot)].race_index()).min(2);
            let lines = self.m_GuildMgr.honor_lines(&self.m_GuildMgr.m_Honor[race]);
            Self::guild_reply(slot, guild_honor_list(112, ui, &lines), out);
        }
    }

    /// `[27, 118]` -> `[27, 119]`: the list of tomorrow, or the current one without a change.
    pub fn pc_GuildNextHonorListRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.in_world(slot) || !self.is_race_boss(&self.players[usize::from(slot)]) {
            return;
        }
        let race = usize::from(self.players[usize::from(slot)].race_index()).min(2);
        let mgr = &self.m_GuildMgr;
        let list = mgr.m_NextHonor[race].as_ref().unwrap_or(&mgr.m_Honor[race]);
        Self::guild_reply(slot, guild_honor_list(119, 0, &mgr.honor_lines(list)), out);
    }

    /// `[27, 113]` (`.c:255090`): 3 unknown guild, 2 more than 50 % tax in total.
    pub fn pc_GuildSetHonorRequest(
        &mut self,
        slot: u16,
        req: &_guild_honor_set_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.in_world(slot)
            || !self.is_race_boss(&self.players[usize::from(slot)])
            || req.GuildList.len() > 5
        {
            return;
        }
        let race = usize::from(self.players[usize::from(slot)].race_index()).min(2);
        let find = |e: &_guild_honor_set_entry| {
            let serial = self.m_GuildMgr.find_by_name(&e.wszGuildName)?;
            Some(HonorGuild { serial, tax: e.byTaxRate })
        };
        let list: Option<Vec<HonorGuild>> = req.GuildList.iter().map(find).collect();
        let ret = match list {
            None => 3,
            Some(l) if l.iter().map(|h| u32::from(h.tax)).sum::<u32>() > 50 => 2,
            Some(l) => {
                self.m_GuildMgr.m_NextHonor[race] = Some(l);
                0
            }
        };
        Self::guild_reply(slot, guild_byte(114, ret), out);
    }

    /// Native: `CHonorGuild::SetGuildMaintainMoney` (`.c:255170`): a part of the sales tax.
    pub(crate) fn pay_honor_guilds(
        &mut self,
        race: u8,
        tax: u32,
        seller: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(list) = self.m_GuildMgr.m_Honor.get(usize::from(race)).cloned() else {
            return;
        };
        for h in list {
            let pay = (u64::from(h.tax) * u64::from(tax) / 100) as f64;
            if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&h.serial) {
                let pay = pay.min(MAX_GUILD_DALANT - g.m_dTotalDalant);
                if pay >= 1.0 {
                    g.io_money((seller, ""), GUILD_IO_TRADER_TAX, [pay, 0.0], out);
                }
            }
        }
    }

    /// Native: `CHonorGuild::ChangeHonorGuild` at the day change (`.c:255270`).
    fn change_honor_guilds(&mut self, out: &mut Vec<ClientGateCommand>) {
        for race in 0..3u8 {
            let r = usize::from(race);
            let Some(next) = self.m_GuildMgr.m_NextHonor[r].take() else {
                continue;
            };
            let old = std::mem::replace(&mut self.m_GuildMgr.m_Honor[r], next.clone());
            let lines = self.m_GuildMgr.honor_lines(&next);
            let list = guild_honor_list(112, 0xFF, &lines);
            for p in self.players.iter().filter(|p| p.m_bLoad && p.m_bMapIn) {
                if p.race_index() != race {
                    continue;
                }
                if self.is_race_boss(p) {
                    Self::guild_reply(p.m_wSlotIndex, guild_byte(117, 0), out);
                }
                Self::guild_reply(p.m_wSlotIndex, list.clone(), out);
                let has = |l: &[HonorGuild]| l.iter().any(|h| h.serial == p.m_dwGuildSerial);
                if has(&old) || has(&next) {
                    let mut body = vec![self.m_GuildMgr.honor_rank(race, p.m_dwGuildSerial)];
                    body.extend(p.m_dwAvatorSerial.to_le_bytes());
                    out.push(ClientGateCommand::CircleReport {
                        recipients: self.current_aoi_for_slot(p.m_wSlotIndex),
                        except_slot: None,
                        frame: RfFrame::new(MSG_TYPE_GUILD, 122, body),
                    });
                }
            }
        }
    }

    /// The character came into the world: the guild learns it (`.c:50303`).
    pub(crate) fn guild_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let me = GuildMember::of(&self.players[usize::from(slot)]);
        let serial = me.m_dwCharSerial;
        let mut guilds = self.m_GuildMgr.m_Guilds.values_mut();
        let Some((guild, m)) =
            guilds.find_map(|g| Some((g.m_dwSerial, g.member_mut(serial)?)))
        else {
            return;
        };
        (m.m_wSlot, m.m_byLv) = (Some(slot), me.m_byLv);
        (m.m_dwPvpPoint, m.m_byPvpGrade) = (me.m_dwPvpPoint, me.m_byPvpGrade);
        m.m_dwLastConnSec = me.m_dwLastConnSec;
        self.players[usize::from(slot)].m_dwGuildSerial = guild;
        self.guild_member_inform(slot, out);
        self.guild_battle_login(slot, out);
        self.guild_master_effect(slot, out);
    }

    /// The character leaves the world (`.c:51110`).
    pub(crate) fn guild_logoff(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if self.players[usize::from(slot)].m_dwApplyGuild != 0 {
            self.withdraw_application(slot, out);
        }
        self.guild_battle_logoff(slot, out);
        self.forget_guild_room_guest(slot);
        let me = GuildMember::of(&self.players[usize::from(slot)]);
        let guild = self.players[usize::from(slot)].m_dwGuildSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return;
        };
        if let Some(m) = g.member_mut(me.m_dwCharSerial) {
            (m.m_wSlot, m.m_byLv) = (None, me.m_byLv);
            (m.m_dwPvpPoint, m.m_byPvpGrade) = (me.m_dwPvpPoint, me.m_byPvpGrade);
            m.m_dwLastConnSec = me.m_dwLastConnSec;
        }
        let off = _guild_member_logoff_inform_zocl { dwSerial: me.m_dwCharSerial };
        g.send_all(&off.encode(), out);
    }

    /// `[27, 46]` after a change of the map or the region.
    pub(crate) fn guild_pos_inform(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if let Some((g, me)) = self.guild_of(slot) {
            let at = _guild_member_pos_inform_zocl {
                dwSerial: me.m_dwCharSerial,
                wMapCode: self.players[usize::from(slot)].m_wMapIndex,
                byRegionIndex: self.players[usize::from(slot)].region_code(),
            };
            g.send_all(&at.encode(), out);
        }
    }

    /// Once a second: votes, day change and the ranking hour (`OnLoop_GuildSystem`).
    pub(crate) fn tick_guilds(&mut self, now_sec: u32, out: &mut Vec<ClientGateCommand>) {
        let now = LocalTime::at(now_sec);
        let today = now.day_number;
        if self.m_GuildMgr.m_LastDay.replace(today).is_some_and(|d| d != today) {
            self.check_absent_masters(now_sec, out);
            self.change_honor_guilds(out);
            // The week of the ranking ends in the night to Monday (`.c:304480`).
            if today % 7 == 1 {
                self.choose_settlement_owners(out);
                self.m_Settlement.week_kills.clear();
                self.m_GuildMgr.m_Guilds.values_mut().for_each(|g| g.m_dWeeklyPoint = 0.0);
            }
        }
        let ranking_done = self.m_GuildMgr.m_LastRankDay == Some(today);
        if now.second_of_day() >= RANK_JOB_SECOND && !ranking_done {
            // A server that starts after the hour waits for the next day, like the original.
            if self.m_GuildMgr.m_LastRankDay.is_some() {
                self.guild_rank_job(out);
            }
            self.m_GuildMgr.m_LastRankDay = Some(today);
        } else if self.m_GuildMgr.m_LastRankDay.is_none() {
            self.m_GuildMgr.m_LastRankDay = Some(today - 1);
        }
        self.tick_guild_votes(out);
        self.tick_guild_rooms(now_sec, out);
    }

    /// `[27, 126]` when the master was away for 21 days (`.c:250976`).
    fn check_absent_masters(&mut self, now: u32, out: &mut Vec<ClientGateCommand>) {
        for g in self.m_GuildMgr.m_Guilds.values_mut() {
            let away = g.master().is_some_and(|m| {
                m.m_wSlot.is_none() && now.saturating_sub(m.m_dwLastConnSec) > MASTER_AWAY_SEC
            });
            if away && !g.m_bPossibleElectMaster {
                g.m_bPossibleElectMaster = true;
                g.send_all(&guild_byte(126, 1), out);
            }
        }
    }

    /// Native: `CGuild::Loop` (`.c:250976`): more than half yes passes, half no fails, and after
    /// two hours the larger side wins.
    fn tick_guild_votes(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let mut new_masters = Vec::new();
        for g in self.m_GuildMgr.m_Guilds.values_mut() {
            let result = |v: &GuildVote| {
                let all = u32::from(v.m_Votable.len() as u8);
                let (yes, no) = (u32::from(v.m_byYes), u32::from(v.m_byNo));
                if no * 2 >= all {
                    Some(false)
                } else if yes * 2 > all {
                    Some(true)
                } else {
                    (now.saturating_sub(v.m_u64StartMs) > VOTE_TIME_MS).then_some(yes > no)
                }
            };
            let Some(passed) = g.m_Vote.as_ref().and_then(result) else {
                continue;
            };
            let Some(vote) = g.m_Vote.take() else {
                continue;
            };
            let done = _guild_vote_complete_zocl {
                dwMatterVoteSynKey: vote.m_dwSynKey,
                byApprPoint: vote.m_byYes,
                byOppoPoint: vote.m_byNo,
                bPassed: passed,
            };
            g.send_all(&done.encode(), out);
            if passed {
                new_masters.push((g.m_dwSerial, vote.m_dwMatterDst));
            }
        }
        for (guild, serial) in new_masters {
            self.set_guild_master(guild, serial, out);
        }
    }

    /// Native: `DB_Update_GuildMaster_Complete` (`.c:250790`).
    pub(crate) fn set_guild_master(
        &mut self,
        guild: u32,
        serial: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return;
        };
        if g.member(serial).is_none() {
            return;
        }
        let mut lines = Vec::new();
        let mut slots = Vec::new();
        for (from, to) in [(true, CLASS_MEMBER), (false, CLASS_MASTER)] {
            let pick = |m: &&mut GuildMember| match from {
                true => m.m_byClassInGuild == CLASS_MASTER && m.m_dwCharSerial != serial,
                false => m.m_dwCharSerial == serial,
            };
            if let Some(m) = g.m_Members.iter_mut().find(pick) {
                m.m_byClassInGuild = to;
                slots.extend(m.m_wSlot);
                lines.push(_guild_member_grade {
                    dwMemberSerial: m.m_dwCharSerial,
                    byRank: m.m_byRank,
                    byGrade: to,
                });
            }
        }
        g.m_bPossibleElectMaster = false;
        g.send_all(&_guild_alter_member_grade_inform_zocl { MemberList: lines }.encode(), out);
        for slot in slots {
            self.guild_master_effect(slot, out);
        }
    }

    /// Native: `CGuildRanking` (`.c:354599-355300`): grades of the guilds, ranks of the members.
    fn guild_rank_job(&mut self, out: &mut Vec<ClientGateCommand>) {
        let lines: Vec<(u32, GuildMember)> = self
            .players
            .iter()
            .filter(|p| p.m_bLoad && p.m_dwGuildSerial != 0)
            .map(|p| (p.m_dwGuildSerial, GuildMember::of(p)))
            .collect();
        for (guild, now) in lines {
            let g = self.m_GuildMgr.m_Guilds.get_mut(&guild);
            if let Some(m) = g.and_then(|g| g.member_mut(now.m_dwCharSerial)) {
                m.m_byLv = now.m_byLv;
                (m.m_dwPvpPoint, m.m_byPvpGrade) = (now.m_dwPvpPoint, now.m_byPvpGrade);
            }
        }
        let mut order: Vec<(u64, u32)> =
            self.m_GuildMgr.m_Guilds.values().map(|g| (g.power(), g.m_dwSerial)).collect();
        order.sort_by(|a, b| b.0.cmp(&a.0).then(a.1.cmp(&b.1)));
        let count = order.len().max(1);
        for (i, (power, serial)) in order.into_iter().enumerate() {
            self.set_guild_grade(serial, grade_for(power, (i + 1) * 100 / count), out);
        }
        for g in self.m_GuildMgr.m_Guilds.values_mut() {
            let mut order: Vec<usize> = (0..g.m_Members.len()).collect();
            order.sort_by_key(|&i| {
                let m = &g.m_Members[i];
                std::cmp::Reverse((m.m_byPvpGrade, m.m_dwPvpPoint))
            });
            for (rank, i) in order.into_iter().enumerate() {
                g.m_Members[i].m_byRank = rank as u8;
            }
            let states = g.m_Members.iter().map(|m| _guild_member_state {
                dwMemberSerial: m.m_dwCharSerial,
                byLv: m.m_byLv,
                dwPvpPoint: m.m_dwPvpPoint,
            });
            let states = _guild_alter_member_state_inform_zocl { MemberList: states.collect() };
            let grades = g.m_Members.iter().map(|m| _guild_member_grade {
                dwMemberSerial: m.m_dwCharSerial,
                byRank: m.m_byRank,
                byGrade: m.m_byClassInGuild,
            });
            let grades = _guild_alter_member_grade_inform_zocl { MemberList: grades.collect() };
            g.send_all(&states.encode(), out);
            g.send_all(&grades.encode(), out);
        }
    }

    /// Native: `CGuild::UpdateGrade` (`.c:250700`).
    pub(crate) fn set_guild_grade(
        &mut self,
        guild: u32,
        grade: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return;
        };
        if g.m_byGrade == grade {
            return;
        }
        g.m_byGrade = grade;
        g.send_all(&g.info_frame(), out);
        if let Some(slot) = g.master().and_then(|m| m.m_wSlot) {
            self.guild_master_effect(slot, out);
        }
    }
}

impl CGuild {
    fn cast_vote(
        &mut self,
        serial: u32,
        req: &_guild_vote_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> u8 {
        let Some(vote) = self.m_Vote.as_mut() else {
            return 62;
        };
        if vote.m_dwSynKey != req.dwMatterVoteSynKey {
            return 63;
        }
        if !vote.m_Votable.contains(&serial) {
            return code::NO_RIGHT;
        }
        let Some(m) = self.m_Members.iter_mut().find(|m| m.m_dwCharSerial == serial) else {
            return code::NO_RIGHT;
        };
        if std::mem::replace(&mut m.m_bVote, true) {
            return 66;
        }
        match req.byVoteCode {
            0 => vote.m_byYes += 1,
            _ => vote.m_byNo += 1,
        }
        if let Some(vote) = &self.m_Vote {
            let state = _guild_vote_state_zocl {
                dwMatterVoteSynKey: vote.m_dwSynKey,
                byApprPoint: vote.m_byYes,
                byOppoPoint: vote.m_byNo,
                byLoginSeniorNum: self.votable_online(vote),
                byTotalSeniorNum: vote.m_Votable.len() as u8,
            };
            self.send_all(&state.encode(), out);
        }
        0
    }
}

/// `Update_GuildRank_Step2`: the highest grade whose power and share are both reached.
fn grade_for(power: u64, rate: usize) -> u8 {
    let reached = |i: &usize| power >= u64::from(GRADE_POWER[*i]) && rate <= GRADE_RATE[*i];
    (0..GRADE_POWER.len()).rev().find(reached).map_or(1, |i| i as u8 + 2)
}

impl CMainThread {
    /// All requests of major 27 (`.c:193028-193800`).
    pub(crate) fn guild_request(
        &mut self,
        slot: u16,
        minor: u8,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = current_unix_u32();
        macro_rules! with {
            ($packet:ident, |$req:ident| $call:expr) => {
                if let Ok($req) = $packet::decode(body) {
                    $call
                }
            };
        }
        match minor {
            1 => with!(_guild_establish_request_clzo, |r| self.pc_GuildEstablishRequest(slot, &r, out)),
            5 => self.pc_GuildDownloadRequest(slot, out),
            6 => with!(_guild_join_apply_request_clzo, |r| self.pc_GuildJoinApplyRequest(slot, &r, out)),
            10 => self.pc_GuildJoinApplyCancelRequest(slot, out),
            13 => with!(_guild_join_accept_request_clzo, |r| self.pc_GuildJoinAcceptRequest(slot, &r, out)),
            16 => self.pc_GuildSelfLeaveRequest(slot, out),
            19 => with!(_guild_offer_suggest_request_clzo, |r| self.pc_GuildOfferSuggestRequest(slot, &r, out)),
            21 => self.pc_GuildCancelSuggestRequest(slot, out),
            25 => with!(_guild_vote_request_clzo, |r| self.pc_GuildVoteRequest(slot, &r, out)),
            33 => with!(_guild_query_info_request_clzo, |r| self.pc_GuildQueryInfoRequest(slot, r.dwGuildSerial, out)),
            35 => with!(_guild_push_money_request_clzo, |r| self.pc_GuildPushMoneyRequest(slot, &r, out)),
            47 => with!(_possible_battle_guild_list_request_clzo, |r| self.pc_GuildBattlePossibleListRequest(slot, &r, out)),
            50 => with!(_guild_battle_rank_list_request_clzo, |r| self.pc_GuildBattleRankListRequest(slot, &r, out)),
            56 => self.pc_GuildBattleJoinRequest(slot, out),
            58 => with!(_guild_battle_reserved_schedule_request_clzo, |r| self.pc_GuildBattleScheduleRequest(slot, &r, out)),
            62 => self.pc_GuildBattleCurrentInfoRequest(slot, out),
            70 => with!(_guild_battle_take_gravity_stone_request_clzo, |r| self.pc_TakeGravityStone(slot, r.iPortalInx, out)),
            71 => with!(_guild_battle_get_gravity_stone_request_clzo, |r| self.pc_GetGravityStone(slot, &r, out)),
            73 => with!(_guild_battle_goal_request_clzo, |r| self.pc_GuildBattleGoal(slot, r.iPortalInx, out)),
            102 => with!(_guildroom_rent_request_clzo, |r| self.pc_GuildRoomRentRequest(slot, &r, now, out)),
            104 => with!(_guildroom_enter_request_clzo, |r| self.pc_GuildRoomEnterRequest(slot, &r, now, out)),
            106 => with!(_guildroom_enter_request_clzo, |r| self.pc_GuildRoomOutRequest(slot, &r, out)),
            // The rest of the rent: the original never answers.
            108 => {}
            111 => with!(_guild_honor_list_request_clzo, |r| self.pc_GuildHonorListRequest(slot, r.byUI, out)),
            113 => with!(_guild_honor_set_request_clzo, |r| self.pc_GuildSetHonorRequest(slot, &r, out)),
            115 => with!(_guild_list_request_clzo, |r| self.pc_GuildListRequest(slot, r.byPage, out)),
            118 => self.pc_GuildNextHonorListRequest(slot, out),
            123 => with!(_guild_manage_request_clzo, |r| self.pc_GuildManageRequest(slot, &r, out)),
            _ => tracing::debug!(slot, minor, "unknown guild request"),
        }
    }
}

impl CMainThread {
    /// `[13, 37]` all time and `[13, 39]` this week (`.c:302760`, `.c:303560`): the ten best guilds
    /// of a race and the own guild. Nothing is sent when the client has the same version.
    pub fn pc_GuildRankListRequest(
        &self,
        slot: u16,
        weekly: bool,
        req: &_guild_rank_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bLoad || req.byRace > 2 {
            return;
        }
        let points = |g: &CGuild| if weekly { g.m_dWeeklyPoint as u64 } else { g.power() };
        let ranked = |race: u8| {
            let mut list: Vec<&CGuild> = self
                .m_GuildMgr
                .m_Guilds
                .values()
                .filter(|g| g.m_byRace == race && (!weekly || points(g) > 0))
                .collect();
            list.sort_by_key(|g| std::cmp::Reverse(points(g)));
            list
        };
        let list = ranked(req.byRace);
        let line = |list: &[&CGuild], g: &CGuild| _guild_rank_line {
            // Equal points share a rank.
            byRank: list.iter().filter(|o| points(o) > points(g)).count().min(254) as u8 + 1,
            wszGuildName: g.m_wszName.clone(),
            byGrade: g.m_byGrade,
            dwPvpPoint: points(g).min(u64::from(u32::MAX)) as u32,
            wszMasterName: g.master_name(),
        };
        let lines: Vec<_> = list.iter().take(10).map(|g| line(&list, g)).collect();
        let own_list = ranked(p.race_index());
        let own = own_list.iter().find(|g| g.m_dwSerial == p.m_dwGuildSerial);
        let own = own.map(|g| line(&own_list, g));
        // A number that changes with the content, never 0.
        let mut hash = std::collections::hash_map::DefaultHasher::new();
        std::hash::Hash::hash(&format!("{lines:?}"), &mut hash);
        let dwVer = (std::hash::Hasher::finish(&hash) as u32).max(1);
        if req.dwVer == dwVer {
            return;
        }
        let frame = match (lines.is_empty(), weekly) {
            (true, false) => return,
            (true, true) => _weekly_guild_rank_empty_zocl { dwVer, byRace: req.byRace }.encode(),
            _ => guild_rank_result(weekly, dwVer, req.byRace, &lines, own),
        };
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }
}
