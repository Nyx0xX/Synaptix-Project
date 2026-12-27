//! PvP ranking of each race and the grade that follows from it
//! (`CPvpUserRankingInfo`, `.c:347820-348610`, `CPlayerDB::CalcCharGrade` `.c:122595`).
//!
//! The original prepares a ranking table in the database at 23:40 and uses it from midnight on.
//! Here the list is made from the known characters at the same times; after a start of the server
//! it is made at once, because the lists themselves are not stored.

#![allow(non_snake_case)]

use std::collections::HashMap;

use zs_data::CRecordData;
use zs_db::CharacterName;
use zs_protocol::council_wire::{
    pvp_grade_inform, pvp_rank_inform, rank_line, rank_list_nodata, rank_list_page,
    rank_list_version_up, _pvp_rank_list_request_clzo,
};

use crate::clock::LocalTime;
use crate::{CMainThread, ClientGateCommand};

const PAGES: u8 = 10;
const LINES: usize = 10;
/// Accounts from here on are staff and stay out of the ranking (`.c:533010`).
const FIRST_STAFF_ACCOUNT: u32 = 200_000_000;
/// Second of the day at which the next ranking is made (`[RankJob]`).
const JOB_TIME: u32 = (23 * 60 + 40) * 60;
/// `m_wRankRate` of a character without a place.
const NO_RATE: u16 = 10_000;

#[derive(Debug, Clone, Default)]
pub struct RankEntry {
    pub m_dwSerial: u32,
    pub m_wszName: String,
    pub m_byLevel: u8,
    pub m_dPvpPoint: f64,
    /// Place, from 1.
    pub m_dwRank: u32,
    /// Place as a share of the race in 1/10000.
    pub m_wRate: u16,
    pub m_byGrade: u8,
    pub m_wszGuildName: String,
}

type RankLists = [Vec<RankEntry>; 3];

#[derive(Debug, Clone, Default)]
pub struct CPvpUserRankingInfo {
    pub m_byVersion: u8,
    pub m_Lists: RankLists,
    m_Places: HashMap<u32, (u8, usize)>,
    /// Made at 23:40, used from midnight on.
    m_Tomorrow: Option<(i32, RankLists)>,
    m_nDay: i32,
}

impl CPvpUserRankingInfo {
    pub fn entry(&self, serial: u32) -> Option<&RankEntry> {
        let (race, at) = self.m_Places.get(&serial)?;
        self.m_Lists.get(usize::from(*race))?.get(*at)
    }

    fn apply(&mut self, lists: RankLists) {
        self.m_Places.clear();
        for (race, list) in lists.iter().enumerate() {
            for (at, e) in list.iter().enumerate() {
                self.m_Places.insert(e.m_dwSerial, (race as u8, at));
            }
        }
        self.m_Lists = lists;
        self.m_byVersion = self.m_byVersion.wrapping_add(1);
    }
}

/// Native: `CPlayerDB::CalcCharGrade`: the first row of the level whose limit covers the place.
pub fn calc_char_grade(table: &CRecordData, level: u8, rate: u16) -> u8 {
    let code = level.to_string();
    let share = f32::from(rate) / 10_000.0;
    (0..table.record_count())
        .filter_map(|i| table.GetRecord(i))
        .filter(|row| row.len() >= 76)
        .filter(|row| row[4..].split(|b| *b == 0).next() == Some(code.as_bytes()))
        .find(|row| f32::from_le_bytes([row[68], row[69], row[70], row[71]]) >= share)
        .map_or(0, |row| i32::from_le_bytes([row[72], row[73], row[74], row[75]]).clamp(0, 7) as u8)
}

impl CMainThread {
    fn char_grade(&self, level: u8, rate: u16) -> u8 {
        self.data_tables.as_deref().map_or(0, |t| calc_char_grade(&t.m_tblGrade, level, rate))
    }

    /// Keeps the list of all characters up to date with a loaded one.
    pub(crate) fn note_character(&mut self, slot: u16) {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        if p.m_dwAvatorSerial == 0 {
            return;
        }
        let known = CharacterName {
            serial: p.m_dwAvatorSerial,
            name: p.m_wszAvatorName.clone(),
            race_sex_code: p.m_byRaceCode,
            account_serial: self.users[idx].m_dwAccountSerial,
            level: p.m_byLevel,
            pvp_point: p.m_dPvpPoint,
        };
        self.m_World.add_character(known);
    }

    fn build_ranking(&mut self) -> RankLists {
        for slot in 0..self.players.len() as u16 {
            if self.players[usize::from(slot)].m_bMapIn {
                self.note_character(slot);
            }
        }
        let guilds: HashMap<u32, &str> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .flat_map(|g| g.m_Members.iter().map(|m| (m.m_dwCharSerial, g.m_wszName.as_str())))
            .collect();
        let mut lists = RankLists::default();
        for c in self.m_World.characters().filter(|c| c.account_serial < FIRST_STAFF_ACCOUNT) {
            if let Some(list) = lists.get_mut(usize::from(c.race_sex_code >> 1)) {
                list.push(RankEntry {
                    m_dwSerial: c.serial,
                    m_wszName: c.name.clone(),
                    m_byLevel: c.level,
                    m_dPvpPoint: c.pvp_point,
                    m_wszGuildName: guilds.get(&c.serial).map_or_else(String::new, |n| n.to_string()),
                    ..Default::default()
                });
            }
        }
        for list in &mut lists {
            // Equal points: the older character first. The original leaves that order open.
            list.sort_by(|a, b| {
                b.m_dPvpPoint.total_cmp(&a.m_dPvpPoint).then(a.m_dwSerial.cmp(&b.m_dwSerial))
            });
            let count = list.len() as u64;
            for (i, e) in list.iter_mut().enumerate() {
                e.m_dwRank = i as u32 + 1;
                e.m_wRate = (u64::from(e.m_dwRank) * 10_000 / count) as u16;
                e.m_byGrade = self.char_grade(e.m_byLevel, e.m_wRate);
            }
        }
        lists
    }

    /// Makes the ranking and uses it at once.
    pub(crate) fn make_ranking(&mut self) {
        let lists = self.build_ranking();
        self.m_Ranking.apply(lists);
    }

    /// Place and grade at the login.
    pub(crate) fn load_grade(&mut self, slot: u16) {
        let p = &self.players[usize::from(slot)];
        let rate = self.m_Ranking.entry(p.m_dwAvatorSerial).map_or(NO_RATE, |e| e.m_wRate);
        let grade = self.char_grade(p.m_byLevel, rate);
        self.players[usize::from(slot)].m_byPvpGrade = grade;
    }

    /// Every second: the job at 23:40 and the change at midnight.
    pub(crate) fn tick_ranking(&mut self, now: &LocalTime, out: &mut Vec<ClientGateCommand>) {
        if !self.m_World.is_loaded() {
            return;
        }
        let day = now.day_number;
        if std::mem::replace(&mut self.m_Ranking.m_nDay, day) != day {
            if let Some((for_day, lists)) = self.m_Ranking.m_Tomorrow.take() {
                if for_day == day {
                    self.m_Ranking.apply(lists);
                    self.tell_ranking(out);
                }
            }
        }
        if now.second_of_day() >= JOB_TIME && self.m_Ranking.m_Tomorrow.is_none() {
            let lists = self.build_ranking();
            self.m_Ranking.m_Tomorrow = Some((day + 1, lists));
        }
    }

    /// New places and grades for everybody who is online (`.c:106362-106405`, `.c:359879`).
    fn tell_ranking(&mut self, out: &mut Vec<ClientGateCommand>) {
        let version = self.m_Ranking.m_byVersion;
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            if !self.players[idx].m_bMapIn {
                continue;
            }
            let old = self.players[idx].m_byPvpGrade;
            self.load_grade(slot);
            let p = &self.players[idx];
            if p.m_byPvpGrade != old {
                let frame = pvp_grade_inform(p.m_byPvpGrade);
                out.push(ClientGateCommand::SendFrame { slot, frame });
            }
            if let Some(e) = self.m_Ranking.entry(p.m_dwAvatorSerial) {
                let frame = pvp_rank_inform(e.m_wRate, e.m_dwRank);
                out.push(ClientGateCommand::SendFrame { slot, frame });
            }
            out.push(ClientGateCommand::SendFrame { slot, frame: rank_list_version_up(version) });
        }
    }

    /// `[13, 18]` -> `[13, 19]` or `[13, 20]` (`.c:348253`).
    pub(crate) fn pc_PvpRankListRequest(
        &self,
        slot: u16,
        req: _pvp_rank_list_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (race, page) = (req.byRace, req.byPage);
        let mut send = |frame| out.push(ClientGateCommand::SendFrame { slot, frame });
        if req.byVersion == self.m_Ranking.m_byVersion {
            return send(rank_list_nodata(race, page, 0));
        }
        let Some(list) = self.m_Ranking.m_Lists.get(usize::from(race)).filter(|_| page < PAGES)
        else {
            return;
        };
        let lines: Vec<rank_line> = list
            .iter()
            .skip(usize::from(page) * LINES)
            .take(LINES)
            .map(|e| rank_line {
                wszName: e.m_wszName.clone(),
                byRank: e.m_dwRank as u8,
                byGrade: e.m_byGrade,
                wszGuildName: e.m_wszGuildName.clone(),
                byBossType: self.m_Patriarch.boss_type(race, e.m_dwSerial).unwrap_or(0xFF),
            })
            .collect();
        if lines.is_empty() {
            send(rank_list_nodata(race, page, 1));
        } else {
            send(rank_list_page(race, self.m_Ranking.m_byVersion, page, &lines));
        }
    }
}
