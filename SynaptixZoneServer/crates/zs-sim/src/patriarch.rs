//! The council of a race (`PatriarchElectProcessor`, `CandidateMgr`, `Voter`, `ClassOrderProcessor`,
//! `.c:292500-298500`) and its tax (`TRC_AutoTrade`, `.c:309243-309585`).
//!
//! A council has nine seats: 0 the patriarch, 1-4 elected, 5-8 appointed by the patriarch. The week
//! runs on the local clock (`TimeCheck`, `.c:296132`): Tuesday to Saturday 17:00 registration,
//! 17:00 the eight best by PvP points go on the paper, 18:00 vote, Sunday 22:00 count, Monday the
//! new council takes office.
//!
//! Votes, sentences, refunds and won elections of characters who are offline are kept here instead
//! of in the character rows.

#![allow(non_snake_case)]

use std::collections::{HashMap, HashSet};

use zs_protocol::notice_wire::{_appoint_accept_patriarch_zocl, _appoint_accept_race_zocl};
use zs_db::{PersistedCandidate, PersistedCouncillor, PersistedPatriarch};
use zs_protocol::chipwar_wire::{
    _pt_request_change_tax_rate_clzo, _pt_result_change_tax_rate_zocl,
};
use zs_protocol::council_wire::{
    appoint_inform, appointed_member, commission_income, elect_result, final_decision,
    first_candidate, first_candidate_list, propose_appoint, query_appoint_result,
    race_leader_inform, tax_rate_inform, vote_paper, vote_paper_line, vote_score,
    _pt_named_request_clzo, COUNCIL_SEATS,
};
use zs_protocol::frame::RfFrame;

use crate::clock::LocalTime;
use crate::store_and_trunk::MAX_DALANT;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Allowed tax of a race in percent.
pub const MIN_RACE_TAX_PCT: u8 = 5;
pub const MAX_RACE_TAX_PCT: u8 = 20;
/// Registration fee, also the amount of a refund (`.c:294400`).
pub const REGISTER_FEE: u32 = 10_000_000;
const REGISTER_GRADE: u8 = 3;
const MAX_CANDIDATES: usize = 500;
const PAPER_LINES: usize = 8;
const ELECTED_SEATS: usize = 5;
/// The appointed seats start here (`sub_patriarch_b`).
const FIRST_APPOINTED: u8 = 5;
/// The seat that sets the tax (`.c:119120`).
const TAX_SEAT: u8 = 5;
const VOTE_LEVEL: u8 = 50;
const VOTE_CLASS_GRADE: u8 = 2;
/// Minutes played since the last count that a voter needs (`m_dwCheatSetPlayTime`).
const VOTE_PLAY_MINUTES: u32 = 600;
const DOUBLE_VOTE_GRADE: u8 = 4;
const CHECK_EVERY_MS: u64 = 60_000;
const OFFER_MS: u64 = 300_000;
const TAX_WAIT_MS: u64 = 60_000;
const PLAY_TIME_EVERY_MS: u64 = 300_000;

mod code {
    pub const DONE: u8 = 1;
    pub const NOT_REGISTER_TIME: u8 = 2;
    pub const REGISTERED: u8 = 3;
    pub const LOW_GRADE: u8 = 4;
    pub const NO_MONEY: u8 = 5;
    pub const NO_ELECTION: u8 = 8;
    pub const NOT_VOTE_TIME: u8 = 9;
    pub const VOTED: u8 = 10;
    pub const NO_VOTE_RIGHT: u8 = 11;
    pub const REFUNDED: u8 = 13;
    pub const TOO_MUCH_MONEY: u8 = 15;
    pub const FULL: u8 = 18;
    pub const NO_SUCH_CANDIDATE: u8 = 19;
    pub const NOT_PATRIARCH: u8 = 20;
    pub const NOT_APPOINT_TIME: u8 = 21;
    pub const WRONG_SEAT: u8 = 22;
    pub const EMPTY_SEAT: u8 = 23;
    pub const OTHER_NAME: u8 = 24;
}

/// `_eProcessType`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ElectStep {
    Register,
    ChooseEight,
    Vote,
    Count,
    TakeOffice,
    Appoint,
    #[default]
    None,
}

impl ElectStep {
    fn from_code(code: u8) -> Self {
        [Self::Register, Self::ChooseEight, Self::Vote, Self::Count, Self::TakeOffice, Self::Appoint]
            .get(usize::from(code))
            .copied()
            .unwrap_or_default()
    }

    /// `TimeCheck`: the step after this one at a time of the week (0 is Sunday), if it changes.
    fn next(self, weekday: u8, hour: u8) -> Option<Self> {
        let to = match (weekday, hour) {
            (0, 22..) => Self::Count,
            (0, _) => return None,
            (1, _) if matches!(self, Self::TakeOffice | Self::Appoint) => Self::Appoint,
            (1, _) => Self::TakeOffice,
            (6, 18..) => Self::Vote,
            (6, 17) => Self::ChooseEight,
            _ => Self::Register,
        };
        (to != self).then_some(to)
    }
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct Councillor {
    pub m_dwSerial: u32,
    pub m_wszName: String,
    pub m_byLevel: u8,
    pub m_dPvpPoint: f64,
}

/// `_candidate_info`.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Candidate {
    pub byRace: u8,
    pub dwSerial: u32,
    pub wszName: String,
    pub wszGuildName: String,
    pub byLevel: u8,
    pub byGrade: u8,
    pub dPvpPoint: f64,
    pub dwWinCnt: u32,
    /// `candidate_2st`: on the vote paper.
    pub bOnPaper: bool,
    pub dwScore: u32,
    pub seat: Option<u8>,
}

#[derive(Debug, Clone)]
struct Offer {
    slot: u16,
    serial: u32,
    race: u8,
    seat: u8,
    until: u64,
}

#[derive(Debug, Clone, Default)]
pub struct PatriarchElectProcessor {
    pub m_eStep: ElectStep,
    pub m_dwElectSerial: u32,
    /// Election of the council in office.
    pub m_dwCouncilElectSerial: u32,
    pub m_Council: [[Option<Councillor>; COUNCIL_SEATS]; 3],
    /// Appointed members that were discharged: shown to the patriarch with level 0.
    m_bDischarged: [[bool; 4]; 3],
    pub m_Candidates: Vec<Candidate>,
    /// Votes, abstentions, votes of high grades.
    pub m_dwVotes: [(u32, u32, u32); 3],
    m_Voted: HashSet<u32>,
    m_byTax: [u8; 3],
    m_byNextTax: [Option<u8>; 3],
    m_dwLastTaxChange: [Option<u64>; 3],
    /// Character and kind: election and minute of the start.
    pub m_Sentences: HashMap<(u32, u8), (u32, u32)>,
    m_Refunds: HashMap<u32, u32>,
    m_Wins: HashMap<u32, u32>,
    /// Patriarch, day, Dalant.
    m_Commissions: Vec<(u32, i32, u32)>,
    m_Offers: Vec<Offer>,
    m_nDay: i32,
    m_dwNextCheck: u64,
    m_dwNextPlayTime: u64,
}

impl PatriarchElectProcessor {
    pub fn boss_serial(&self, race: u8, seat: u8) -> Option<u32> {
        let seat = self.m_Council.get(usize::from(race))?.get(usize::from(seat))?;
        seat.as_ref().map(|c| c.m_dwSerial)
    }

    /// `GetBossType`: the seat of a character.
    pub fn boss_type(&self, race: u8, serial: u32) -> Option<u8> {
        let council = self.m_Council.get(usize::from(race))?;
        let seat = council.iter().position(|c| c.as_ref().is_some_and(|c| c.m_dwSerial == serial));
        seat.filter(|_| serial != 0).map(|s| s as u8)
    }

    pub fn tax_rate(&self, race: u8) -> u8 {
        let rate = self.m_byTax.get(usize::from(race)).copied().unwrap_or(MIN_RACE_TAX_PCT);
        rate.clamp(MIN_RACE_TAX_PCT, MAX_RACE_TAX_PCT)
    }

    /// `SetPatriarchTaxMoney`: goes to the patriarch at the change of day.
    pub(crate) fn add_commission(&mut self, race: u8, dalant: u32, day: i32) {
        let Some(serial) = self.boss_serial(race, 0).filter(|_| dalant > 0) else { return };
        match self.m_Commissions.iter_mut().find(|c| c.0 == serial && c.1 == day) {
            Some(row) => row.2 = row.2.saturating_add(dalant),
            None => self.m_Commissions.push((serial, day, dalant)),
        }
    }

    fn on_paper(&self, race: u8) -> impl Iterator<Item = &Candidate> {
        self.m_Candidates.iter().filter(move |c| c.byRace == race && c.bOnPaper)
    }

    pub(crate) fn for_db(&self) -> PersistedPatriarch {
        // Sorted, so that an unchanged state compares equal.
        let sorted = |map: &HashMap<u32, u32>| {
            let mut list: Vec<_> = map.iter().map(|(k, v)| (*k, *v)).collect();
            list.sort_unstable();
            list
        };
        let mut voted: Vec<u32> = self.m_Voted.iter().copied().collect();
        voted.sort_unstable();
        let mut sentences: Vec<_> =
            self.m_Sentences.iter().map(|(k, v)| (k.0, k.1, v.0, v.1)).collect();
        sentences.sort_unstable();
        let seat = |c: &Option<Councillor>| {
            c.as_ref().map(|c| PersistedCouncillor {
                serial: c.m_dwSerial,
                name: c.m_wszName.clone(),
                level: c.m_byLevel,
                pvp_point: c.m_dPvpPoint,
            })
        };
        PersistedPatriarch {
            step: self.m_eStep as u8,
            election: self.m_dwElectSerial,
            council_election: self.m_dwCouncilElectSerial,
            council: self.m_Council.each_ref().map(|c| c.iter().map(seat).collect()),
            candidates: self
                .m_Candidates
                .iter()
                .map(|c| PersistedCandidate {
                    race: c.byRace,
                    serial: c.dwSerial,
                    name: c.wszName.clone(),
                    guild_name: c.wszGuildName.clone(),
                    level: c.byLevel,
                    grade: c.byGrade,
                    pvp_point: c.dPvpPoint,
                    win_count: c.dwWinCnt,
                    on_paper: c.bOnPaper,
                    score: c.dwScore,
                    seat: c.seat,
                })
                .collect(),
            votes: self.m_dwVotes,
            voted,
            tax: std::array::from_fn(|r| (self.tax_rate(r as u8), self.m_byNextTax[r])),
            sentences,
            refunds: sorted(&self.m_Refunds),
            wins: sorted(&self.m_Wins),
            commissions: self.m_Commissions.clone(),
            day: self.m_nDay,
        }
    }

    pub(crate) fn load(&mut self, s: &PersistedPatriarch, now: u64) {
        let seat = |c: &PersistedCouncillor| Councillor {
            m_dwSerial: c.serial,
            m_wszName: c.name.clone(),
            m_byLevel: c.level,
            m_dPvpPoint: c.pvp_point,
        };
        *self = Self {
            // An empty row comes from a world without any election yet.
            m_eStep: if s.election == 0 { ElectStep::None } else { ElectStep::from_code(s.step) },
            m_dwElectSerial: s.election,
            m_dwCouncilElectSerial: s.council_election,
            m_Council: std::array::from_fn(|r| {
                std::array::from_fn(|i| s.council[r].get(i).and_then(|c| c.as_ref()).map(seat))
            }),
            m_Candidates: s
                .candidates
                .iter()
                .map(|c| Candidate {
                    byRace: c.race,
                    dwSerial: c.serial,
                    wszName: c.name.clone(),
                    wszGuildName: c.guild_name.clone(),
                    byLevel: c.level,
                    byGrade: c.grade,
                    dPvpPoint: c.pvp_point,
                    dwWinCnt: c.win_count,
                    bOnPaper: c.on_paper,
                    dwScore: c.score,
                    seat: c.seat,
                })
                .collect(),
            m_dwVotes: s.votes,
            m_Voted: s.voted.iter().copied().collect(),
            m_byTax: s.tax.map(|t| t.0),
            m_byNextTax: s.tax.map(|t| t.1),
            m_Sentences: s.sentences.iter().map(|v| ((v.0, v.1), (v.2, v.3))).collect(),
            m_Refunds: s.refunds.iter().copied().collect(),
            m_Wins: s.wins.iter().copied().collect(),
            m_Commissions: s.commissions.clone(),
            m_nDay: s.day,
            m_dwNextCheck: now,
            m_dwNextPlayTime: now + PLAY_TIME_EVERY_MS,
            ..Self::default()
        };
    }
}

fn percent(part: u32, whole: u32) -> u8 {
    (u64::from(part) * 100).checked_div(u64::from(whole)).unwrap_or(0) as u8
}

impl CMainThread {
    fn council_send(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// `GetBossType`: seat 0-8 in the council of the own race.
    pub(crate) fn boss_type(&self, p: &CPlayer) -> Option<u8> {
        self.m_Patriarch.boss_type(p.race_index(), p.m_dwAvatorSerial)
    }

    /// `GetCurrentRaceBossSerial(race, 0)`: the patriarch.
    pub(crate) fn is_race_boss(&self, p: &CPlayer) -> bool {
        self.boss_type(p) == Some(0)
    }

    fn online_by_serial(&self, serial: u32) -> Option<u16> {
        let at = self.players.iter().position(|p| p.m_bMapIn && p.m_dwAvatorSerial == serial);
        at.filter(|_| serial != 0).map(|i| i as u16)
    }

    /// Every second.
    pub(crate) fn tick_council(&mut self, now: &LocalTime, out: &mut Vec<ClientGateCommand>) {
        if !self.m_World.is_loaded() {
            return;
        }
        let ms = self.now_ms();
        if ms >= self.m_Patriarch.m_dwNextPlayTime {
            self.m_Patriarch.m_dwNextPlayTime = ms + PLAY_TIME_EVERY_MS;
            for p in self.players.iter_mut().filter(|p| p.m_bMapIn) {
                p.m_dwPlayMinutes += (PLAY_TIME_EVERY_MS / 60_000) as u32;
            }
        }
        self.drop_old_offers(ms, out);
        let day = now.day_number;
        if self.m_Patriarch.m_nDay == 0 {
            self.m_Patriarch.m_nDay = day;
        } else if day > self.m_Patriarch.m_nDay {
            self.m_Patriarch.m_nDay = day;
            self.council_new_day(out);
        }
        if ms >= self.m_Patriarch.m_dwNextCheck {
            self.m_Patriarch.m_dwNextCheck = ms + CHECK_EVERY_MS;
            let weekday = day.rem_euclid(7) as u8;
            if let Some(step) = self.m_Patriarch.m_eStep.next(weekday, now.hour) {
                self.start_elect_step(step, out);
            }
        }
    }

    pub(crate) fn start_elect_step(&mut self, step: ElectStep, out: &mut Vec<ClientGateCommand>) {
        let before = std::mem::replace(&mut self.m_Patriarch.m_eStep, step);
        if (before, step) == (ElectStep::Vote, ElectStep::TakeOffice) {
            // The server was off on Sunday evening.
            self.count_votes(out);
        }
        tracing::info!(?step, election = self.m_Patriarch.m_dwElectSerial, "election step");
        match step {
            ElectStep::Register => self.start_registration(),
            ElectStep::ChooseEight => self.choose_eight(),
            ElectStep::Vote => {
                for slot in 0..self.players.len() as u16 {
                    if self.players[usize::from(slot)].m_bMapIn {
                        self.send_vote_paper(slot, out);
                    }
                }
            }
            ElectStep::Count => self.count_votes(out),
            ElectStep::TakeOffice => self.take_office(out),
            ElectStep::Appoint | ElectStep::None => {}
        }
    }

    /// `InitCandidate` (`.c:294600` area): a new election, in which the patriarch in office (or the
    /// first of the ranking) takes part without registering.
    fn start_registration(&mut self) {
        let elect = &mut self.m_Patriarch;
        elect.m_dwElectSerial = elect.m_dwElectSerial.wrapping_add(1).max(1);
        elect.m_Candidates.clear();
        elect.m_dwVotes = Default::default();
        elect.m_Voted.clear();
        for race in 0..3u8 {
            let boss = self.m_Patriarch.boss_serial(race, 0);
            let first = self.m_Ranking.m_Lists[usize::from(race)].first();
            let entry = boss.and_then(|s| self.m_Ranking.entry(s)).or(first).cloned();
            if let Some(e) = entry {
                let c = self.candidate_from_rank(race, &e);
                self.m_Patriarch.m_Candidates.push(c);
            }
        }
    }

    fn candidate_from_rank(&self, race: u8, e: &crate::ranking::RankEntry) -> Candidate {
        Candidate {
            byRace: race,
            dwSerial: e.m_dwSerial,
            wszName: e.m_wszName.clone(),
            wszGuildName: e.m_wszGuildName.clone(),
            byLevel: e.m_byLevel,
            byGrade: e.m_byGrade,
            dPvpPoint: e.m_dPvpPoint,
            dwWinCnt: self.m_Patriarch.m_Wins.get(&e.m_dwSerial).copied().unwrap_or(0),
            ..Default::default()
        }
    }

    fn character_exists(&self, c: &Candidate) -> bool {
        self.m_World.find_character(&c.wszName).is_some_and(|(serial, _)| serial == c.dwSerial)
    }

    /// `ChangeState_1to2` (`.c:292815`): the first of the list is not sorted; everybody who does
    /// not get on the paper has the fee back at the next login.
    fn choose_eight(&mut self) {
        let mut all = std::mem::take(&mut self.m_Patriarch.m_Candidates);
        let mut kept = Vec::new();
        for race in 0..3u8 {
            let (mut list, rest): (Vec<_>, Vec<_>) = all.into_iter().partition(|c| c.byRace == race);
            all = rest;
            if let Some(others) = list.get_mut(1..) {
                others.sort_by(|a, b| {
                    b.dPvpPoint.total_cmp(&a.dPvpPoint).then(b.byGrade.cmp(&a.byGrade))
                });
            }
            let mut places = PAPER_LINES;
            for c in &mut list {
                if places > 0 && self.character_exists(c) {
                    c.bOnPaper = true;
                    places -= 1;
                } else {
                    *self.m_Patriarch.m_Refunds.entry(c.dwSerial).or_default() += 1;
                }
            }
            kept.append(&mut list);
        }
        self.m_Patriarch.m_Candidates = kept;
    }

    /// `FinalDecision` (`.c:293051`): five winners by score; missing ones come from the first five
    /// of the ranking.
    fn count_votes(&mut self, out: &mut Vec<ClientGateCommand>) {
        let election = self.m_Patriarch.m_dwElectSerial;
        for p in self.players.iter_mut().filter(|p| p.m_bLoad) {
            (p.m_dwPlayMinutes, p.m_dwPlayElection) = (0, election);
        }
        for race in 0..3u8 {
            let list = &self.m_Patriarch.m_Candidates;
            let mut order: Vec<usize> =
                (0..list.len()).filter(|&i| list[i].byRace == race && list[i].bOnPaper).collect();
            order.sort_by(|&a, &b| {
                let (a, b) = (&list[a], &list[b]);
                b.dwScore.cmp(&a.dwScore).then(b.dPvpPoint.total_cmp(&a.dPvpPoint))
            });
            order.retain(|&i| self.character_exists(&self.m_Patriarch.m_Candidates[i]));
            order.truncate(ELECTED_SEATS);
            for (seat, &i) in order.iter().enumerate() {
                self.m_Patriarch.m_Candidates[i].seat = Some(seat as u8);
            }
            let first: Vec<_> = self.m_Ranking.m_Lists[usize::from(race)]
                .iter()
                .take(ELECTED_SEATS)
                .filter(|e| {
                    !self.m_Patriarch.on_paper(race).any(|c| c.dwSerial == e.m_dwSerial)
                })
                .cloned()
                .collect();
            for (seat, e) in (order.len()..ELECTED_SEATS).zip(first) {
                let mut c = self.candidate_from_rank(race, &e);
                c.seat = Some(seat as u8);
                self.m_Patriarch.m_Candidates.push(c);
            }
            self.broadcast_race(race, self.final_decision_frame(race), out);
        }
    }

    fn final_decision_frame(&self, race: u8) -> RfFrame {
        let mut names: [String; ELECTED_SEATS] = Default::default();
        for c in self.m_Patriarch.m_Candidates.iter().filter(|c| c.byRace == race) {
            if let Some(name) = c.seat.and_then(|s| names.get_mut(usize::from(s))) {
                name.clone_from(&c.wszName);
            }
        }
        final_decision(&names)
    }

    /// `_FinalDecisionApply` (`.c:297297`). An elected seat without a winner keeps its member.
    fn take_office(&mut self, out: &mut Vec<ClientGateCommand>) {
        let elect = &mut self.m_Patriarch;
        for council in &mut elect.m_Council {
            council[usize::from(FIRST_APPOINTED)..].fill(None);
        }
        elect.m_bDischarged = Default::default();
        elect.m_Offers.clear();
        for c in &elect.m_Candidates {
            let Some(seat) = c.seat else { continue };
            elect.m_Council[usize::from(c.byRace)][usize::from(seat)] = Some(Councillor {
                m_dwSerial: c.dwSerial,
                m_wszName: c.wszName.clone(),
                m_byLevel: c.byLevel,
                m_dPvpPoint: c.dPvpPoint,
            });
            if seat == 0 {
                *elect.m_Wins.entry(c.dwSerial).or_default() += 1;
            }
        }
        elect.m_dwCouncilElectSerial = elect.m_dwElectSerial;
        // Sentences end with the council that passed them.
        let current = elect.m_dwCouncilElectSerial;
        elect.m_Sentences.retain(|_, s| s.0 == current);
        for race in 0..3 {
            self.broadcast_race(race, self.race_leader_frame(race), out);
        }
        self.new_bosses(out);
    }

    /// `[13, 101]`: council, settlement owners with their masters, and tax.
    pub(crate) fn race_leader_frame(&self, race: u8) -> RfFrame {
        let council = &self.m_Patriarch.m_Council[usize::from(race)];
        let names =
            council.each_ref().map(|c| c.as_ref().map_or_else(String::new, |c| c.m_wszName.clone()));
        race_leader_inform(&names, &self.settlement_names(race), self.m_Patriarch.tax_rate(race))
    }

    // ---- Requests ([56, x]) ------------------------------------------------------------------

    /// `PatriarchElectProcessor::Doit` (`.c:296249`, dispatch `.c:203578`).
    pub(crate) fn election_request(
        &mut self,
        slot: u16,
        minor: u8,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || p.race_index() > 2 {
            return;
        }
        let step = self.m_Patriarch.m_eStep;
        let named = _pt_named_request_clzo::decode(body).ok();
        let result = match (minor, named) {
            (1 | 3, _) if step != ElectStep::Register => Err(code::NOT_REGISTER_TIME),
            (1, _) => {
                self.send_candidate_list(slot, out);
                Ok(())
            }
            (3, _) => self.register_candidate(slot, out),
            (4, Some(req)) if step == ElectStep::Vote => self.vote(slot, &req.wszAvatorName, out),
            (4, Some(_)) => Err(code::NOT_VOTE_TIME),
            (8 | 10, Some(_)) | (12, _) if step != ElectStep::Appoint => {
                Err(code::NOT_APPOINT_TIME)
            }
            (8 | 10, Some(req)) => self.appoint(slot, &req, minor == 10, out),
            (12, _) => {
                if let Some(answer) = body.first() {
                    self.answer_offer(slot, *answer, out);
                }
                Ok(())
            }
            (15, Some(req)) => self.discharge(slot, &req, out),
            (16, _) => {
                Self::council_send(slot, self.appointed_frame(slot), out);
                Ok(())
            }
            _ => Ok(()),
        };
        if let Err(code) = result {
            Self::council_send(slot, elect_result(code), out);
        }
    }

    fn send_candidate_list(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let race = self.players[usize::from(slot)].race_index();
        let list: Vec<_> = self
            .m_Patriarch
            .m_Candidates
            .iter()
            .filter(|c| c.byRace == race)
            .map(|c| first_candidate {
                byGrade: c.byGrade,
                dPvpPoint: c.dPvpPoint,
                dwWinCnt: c.dwWinCnt,
                wszAvatorName: c.wszName.clone(),
                wszGuildName: c.wszGuildName.clone(),
            })
            .collect();
        Self::council_send(slot, first_candidate_list(&list), out);
    }

    /// `CandidateRegister::_Regist` (`.c:294225`).
    fn register_candidate(
        &mut self,
        slot: u16,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        let (race, serial) = (p.race_index(), p.m_dwAvatorSerial);
        let list = &self.m_Patriarch.m_Candidates;
        if p.m_byPvpGrade < REGISTER_GRADE {
            return Err(code::LOW_GRADE);
        }
        if list.iter().any(|c| c.dwSerial == serial) {
            return Err(code::REGISTERED);
        }
        if p.m_dwDalant < REGISTER_FEE {
            return Err(code::NO_MONEY);
        }
        if list.iter().filter(|c| c.byRace == race).count() >= MAX_CANDIDATES {
            return Err(code::FULL);
        }
        let guild = self.guild_of(slot).map(|(g, _)| g.m_wszName.clone());
        let candidate = Candidate {
            byRace: race,
            dwSerial: serial,
            wszName: p.m_wszAvatorName.clone(),
            wszGuildName: guild.unwrap_or_default(),
            byLevel: p.m_byLevel,
            byGrade: p.m_byPvpGrade,
            dPvpPoint: p.m_dPvpPoint,
            dwWinCnt: self.m_Patriarch.m_Wins.get(&serial).copied().unwrap_or(0),
            ..Default::default()
        };
        self.m_Patriarch.m_Candidates.push(candidate);
        let p = &mut self.players[usize::from(slot)];
        p.m_dwDalant -= REGISTER_FEE;
        p.m_bSaveSoon = true;
        self.send_money(slot, out);
        Self::council_send(slot, elect_result(code::DONE), out);
        self.send_candidate_list(slot, out);
        Ok(())
    }

    // ---- Vote --------------------------------------------------------------------------------

    fn may_vote(&self, slot: u16) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        if self.m_Patriarch.on_paper(p.race_index()).count() < 2 {
            return Err(code::NO_ELECTION);
        }
        if self.m_Patriarch.m_Voted.contains(&p.m_dwAvatorSerial) {
            return Err(code::VOTED);
        }
        if p.m_byLevel < VOTE_LEVEL
            || p.m_byLastClassGrade < VOTE_CLASS_GRADE
            || p.m_dwPlayMinutes < VOTE_PLAY_MINUTES
        {
            return Err(code::NO_VOTE_RIGHT);
        }
        Ok(())
    }

    /// `_SendVotePaper` (`.c:298380`): a candidate gets none.
    fn send_vote_paper(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let list: Vec<&Candidate> = self.m_Patriarch.on_paper(p.race_index()).collect();
        if self.may_vote(slot).is_err() || list.iter().any(|c| c.dwSerial == p.m_dwAvatorSerial) {
            return;
        }
        let lines: Vec<_> = list
            .iter()
            .enumerate()
            .map(|(i, c)| vote_paper_line {
                byRank: i as u8,
                wszAvatorName: c.wszName.clone(),
                wszGuildName: c.wszGuildName.clone(),
                dwWinCnt: c.dwWinCnt,
            })
            .collect();
        Self::council_send(slot, vote_paper(&lines), out);
    }

    fn vote_score_frame(&self, race: u8) -> Option<RfFrame> {
        let list: Vec<&Candidate> = self.m_Patriarch.on_paper(race).collect();
        if list.len() < 2 {
            return None;
        }
        let (votes, none, _) = self.m_Patriarch.m_dwVotes[usize::from(race)];
        let lines: Vec<_> = list
            .iter()
            .enumerate()
            .map(|(i, c)| (i as u8, c.wszName.clone(), percent(c.dwScore, votes)))
            .collect();
        let all = votes + none;
        Some(vote_score(race, percent(votes, all), percent(none, all), &lines))
    }

    /// `Voter::_Vote` (`.c:297959`): the own name is an abstention.
    fn vote(
        &mut self,
        slot: u16,
        name: &str,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        self.may_vote(slot)?;
        let p = &self.players[usize::from(slot)];
        let (race, serial) = (p.race_index(), p.m_dwAvatorSerial);
        let high = p.m_byPvpGrade >= DOUBLE_VOTE_GRADE;
        let weight = if high { 2 } else { 1 };
        let abstain = p.m_wszAvatorName == name;
        let elect = &mut self.m_Patriarch;
        let count = &mut elect.m_dwVotes[usize::from(race)];
        if abstain {
            count.1 += weight;
        } else {
            let found = elect
                .m_Candidates
                .iter_mut()
                .find(|c| c.byRace == race && c.bOnPaper && c.wszName == name)
                .ok_or(code::NO_SUCH_CANDIDATE)?;
            found.dwScore += weight;
            count.0 += weight;
            count.2 += u32::from(high);
        }
        elect.m_Voted.insert(serial);
        if let Some(frame) = self.vote_score_frame(race) {
            self.broadcast_race(race, frame, out);
        }
        Ok(())
    }

    // ---- Appointed seats ---------------------------------------------------------------------

    /// `_CheckUserInfo`: 0 when the player may have the seat.
    fn check_appoint(&self, race: u8, seat: u8, target: Option<u16>) -> u8 {
        let Some(p) = target.map(|t| &self.players[usize::from(t)]) else { return 1 };
        if p.race_index() != race {
            1
        } else if self.m_Patriarch.boss_serial(race, seat).is_some() {
            2
        } else if self.boss_type(p).is_some() {
            3
        } else if p.m_byPvpGrade < REGISTER_GRADE {
            4
        } else {
            0
        }
    }

    /// `[56, 8]` asks, `[56, 10]` offers the seat to the player (`[56, 11]`).
    fn appoint(
        &mut self,
        slot: u16,
        req: &_pt_named_request_clzo,
        offer: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        if !self.is_race_boss(p) {
            return Err(code::NOT_PATRIARCH);
        }
        if req.byCode > 3 {
            return Ok(());
        }
        let (race, seat) = (p.race_index(), req.byCode + FIRST_APPOINTED);
        let target = self
            .players
            .iter()
            .find(|p| p.m_bMapIn && p.m_wszAvatorName == req.wszAvatorName)
            .map(|p| (p.m_wSlotIndex, p.m_dwAvatorSerial));
        let result = self.check_appoint(race, seat, target.map(|t| t.0));
        let Some((to, serial)) = target.filter(|_| offer && result == 0) else {
            let frame = query_appoint_result(req.byCode, result, &req.wszAvatorName);
            Self::council_send(slot, frame, out);
            return Ok(());
        };
        let until = self.now_ms() + OFFER_MS;
        self.m_Patriarch.m_Offers.retain(|o| o.slot != to);
        self.m_Patriarch.m_Offers.push(Offer { slot: to, serial, race, seat, until });
        Self::council_send(to, propose_appoint(req.byCode), out);
        Ok(())
    }

    /// Tells the patriarch what became of an offer. Here the original sends the seat number 5-8
    /// instead of 0-3.
    fn offer_result(&self, o: &Offer, ret: u8, name: &str, out: &mut Vec<ClientGateCommand>) {
        let boss = self.m_Patriarch.boss_serial(o.race, 0);
        if let Some(boss) = boss.and_then(|s| self.online_by_serial(s)) {
            Self::council_send(boss, query_appoint_result(o.seat, ret, name), out);
        }
    }

    /// `[56, 12]` (`.c:295070`): 0 accepts, 1 refuses.
    fn answer_offer(&mut self, slot: u16, answer: u8, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let (serial, name) = (p.m_dwAvatorSerial, p.m_wszAvatorName.clone());
        let member = Councillor {
            m_dwSerial: serial,
            m_wszName: name.clone(),
            m_byLevel: p.m_byLevel,
            m_dPvpPoint: p.m_dPvpPoint,
        };
        let offers = &mut self.m_Patriarch.m_Offers;
        let Some(at) = offers.iter().position(|o| o.slot == slot && o.serial == serial) else {
            return;
        };
        let offer = offers.swap_remove(at);
        if answer == 1 {
            return self.offer_result(&offer, 5, &name, out);
        } else if answer != 0 {
            return;
        }
        let check = self.check_appoint(offer.race, offer.seat, Some(slot));
        if check != 0 {
            return self.offer_result(&offer, check, &name, out);
        }
        let (race, seat) = (usize::from(offer.race), usize::from(offer.seat));
        // `.c:296700-296800`: the race and the patriarch learn who it is.
        let byClassType = offer.seat.wrapping_sub(FIRST_APPOINTED);
        let accepted = _appoint_accept_race_zocl { byClassType, wszName: name.clone() };
        let details = _appoint_accept_patriarch_zocl {
            byLevel: member.m_byLevel,
            byClassType,
            dPvpPoint: member.m_dPvpPoint,
            wszName: name,
        };
        self.m_Patriarch.m_Council[race][seat] = Some(member);
        self.broadcast_race(offer.race, accepted.encode(), out);
        self.m_Patriarch.m_bDischarged[race][seat - usize::from(FIRST_APPOINTED)] = false;
        self.broadcast_race(offer.race, self.race_leader_frame(offer.race), out);
        let boss = self.m_Patriarch.boss_serial(offer.race, 0);
        if let Some(boss) = boss.and_then(|s| self.online_by_serial(s)) {
            Self::council_send(boss, details.encode(), out);
            Self::council_send(boss, self.appointed_frame(boss), out);
        }
    }

    fn drop_old_offers(&mut self, now: u64, out: &mut Vec<ClientGateCommand>) {
        while let Some(at) = self.m_Patriarch.m_Offers.iter().position(|o| now >= o.until) {
            let offer = self.m_Patriarch.m_Offers.swap_remove(at);
            let name = self.players[usize::from(offer.slot)].m_wszAvatorName.clone();
            self.offer_result(&offer, 5, &name, out);
        }
    }

    /// `[56, 15]` (`.c:295170`).
    fn discharge(
        &mut self,
        slot: u16,
        req: &_pt_named_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        if !self.is_race_boss(p) {
            return Err(code::NOT_PATRIARCH);
        }
        if req.byCode > 3 {
            return Err(code::WRONG_SEAT);
        }
        let race = p.race_index();
        let seat = usize::from(req.byCode + FIRST_APPOINTED);
        let place = &mut self.m_Patriarch.m_Council[usize::from(race)][seat];
        match place {
            None => return Err(code::EMPTY_SEAT),
            Some(c) if c.m_wszName != req.wszAvatorName => return Err(code::OTHER_NAME),
            Some(_) => *place = None,
        }
        self.m_Patriarch.m_bDischarged[usize::from(race)][usize::from(req.byCode)] = true;
        self.broadcast_race(race, self.race_leader_frame(race), out);
        Self::council_send(slot, self.appointed_frame(slot), out);
        Ok(())
    }

    /// `[56, 17]`: the four appointed members.
    fn appointed_frame(&self, slot: u16) -> RfFrame {
        let race = usize::from(self.players[usize::from(slot)].race_index());
        let list = std::array::from_fn(|i| {
            let member = &self.m_Patriarch.m_Council[race][i + usize::from(FIRST_APPOINTED)];
            let empty = if self.m_Patriarch.m_bDischarged[race][i] { 0 } else { 0xFF };
            appointed_member {
                byLevel: member.as_ref().map_or(empty, |c| c.m_byLevel),
                byClassType: i as u8,
                dPvpPoint: member.as_ref().map_or(0.0, |c| c.m_dPvpPoint),
                wszAvatorName: member.as_ref().map_or_else(String::new, |c| c.m_wszName.clone()),
            }
        });
        appoint_inform(&list)
    }

    // ---- Tax and commission ------------------------------------------------------------------

    fn tax_frame(&self, race: u8) -> RfFrame {
        let now = self.m_Patriarch.tax_rate(race);
        let next = self.m_Patriarch.m_byNextTax[usize::from(race)].unwrap_or(now);
        tax_rate_inform(now, next)
    }

    /// `[13, 118]` -> `[13, 119]`, only for the first appointed member (`.c:119120`).
    pub fn pc_RequestTaxRate(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if p.m_bMapIn && self.boss_type(p) == Some(TAX_SEAT) {
            Self::council_send(slot, self.tax_frame(p.race_index()), out);
        }
    }

    /// `[13, 120]` -> `[13, 121]` (`.c:119149`): the new tax counts from the next day on.
    pub fn pc_RequestChangeTaxRate(
        &mut self,
        slot: u16,
        req: &_pt_request_change_tax_rate_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn {
            return;
        }
        let (race, now) = (usize::from(p.race_index()), self.now_ms());
        let is_seat = self.boss_type(p) == Some(TAX_SEAT);
        let byRet = if !is_seat {
            1
        } else if !(MIN_RACE_TAX_PCT..=MAX_RACE_TAX_PCT).contains(&req.byNextTax) {
            3
        } else if self.m_Patriarch.m_dwLastTaxChange[race].is_some_and(|t| now < t + TAX_WAIT_MS) {
            2
        } else {
            self.m_Patriarch.m_byNextTax[race] = Some(req.byNextTax);
            self.m_Patriarch.m_dwLastTaxChange[race] = Some(now);
            0
        };
        let byNextTax = if byRet == 0 { req.byNextTax } else { 0xFF };
        Self::council_send(slot, _pt_result_change_tax_rate_zocl { byRet, byNextTax }.encode(), out);
    }

    /// `TRC_AutoTrade::ChangeTaxRate` at midnight (`.c:309487`).
    fn council_new_day(&mut self, out: &mut Vec<ClientGateCommand>) {
        for race in 0..3u8 {
            let r = usize::from(race);
            if let Some(next) = self.m_Patriarch.m_byNextTax[r].take() {
                self.m_Patriarch.m_byTax[r] = next;
                self.broadcast_race(race, self.race_leader_frame(race), out);
                let member = self.m_Patriarch.boss_serial(race, TAX_SEAT);
                if let Some(member) = member.and_then(|s| self.online_by_serial(s)) {
                    Self::council_send(member, self.tax_frame(race), out);
                }
            }
            let boss = self.m_Patriarch.boss_serial(race, 0);
            if let Some(boss) = boss.and_then(|s| self.online_by_serial(s)) {
                self.pay_commission(boss, out);
            }
        }
    }

    /// `_db_Load_PatriarchComm` (`.c:182755`): the days before today, until the purse is full.
    fn pay_commission(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let serial = self.players[usize::from(slot)].m_dwAvatorSerial;
        let today = self.m_Patriarch.m_nDay;
        let due = |c: &(u32, i32, u32)| c.0 == serial && c.1 < today;
        while let Some(at) = self.m_Patriarch.m_Commissions.iter().position(due) {
            let (_, day, dalant) = self.m_Patriarch.m_Commissions[at];
            let (month, day) = LocalTime::month_and_day(day);
            let p = &mut self.players[usize::from(slot)];
            let sum = p.m_dwDalant.checked_add(dalant).filter(|s| *s <= MAX_DALANT);
            let Some(sum) = sum else {
                Self::council_send(slot, commission_income(1, month, day, dalant), out);
                return;
            };
            p.m_dwDalant = sum;
            p.m_bSaveSoon = true;
            self.m_Patriarch.m_Commissions.remove(at);
            self.send_money(slot, out);
            Self::council_send(slot, commission_income(0, month, day, dalant), out);
        }
    }

    // ---- Login and logout --------------------------------------------------------------------

    /// `SendMsg_ConnectNewUser` (`.c:296339`) and the notices around it (`.c:50755-50800`).
    pub(crate) fn council_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let race = self.players[idx].race_index();
        if race > 2 {
            return;
        }
        self.load_grade(slot);
        let election = self.m_Patriarch.m_dwElectSerial;
        let p = &mut self.players[idx];
        let serial = p.m_dwAvatorSerial;
        // Play time counts from one count of votes to the next.
        let counted = match self.m_Patriarch.m_eStep {
            ElectStep::Count | ElectStep::TakeOffice | ElectStep::Appoint => election,
            _ => election.saturating_sub(1),
        };
        if p.m_dwPlayElection != counted {
            (p.m_dwPlayMinutes, p.m_dwPlayElection) = (0, counted);
        }
        self.pay_refunds(slot, serial, out);
        match self.m_Patriarch.m_eStep {
            ElectStep::Vote => {
                self.send_vote_paper(slot, out);
                if let Some(frame) = self.vote_score_frame(race) {
                    Self::council_send(slot, frame, out);
                }
            }
            ElectStep::Count => {
                Self::council_send(slot, self.final_decision_frame(race), out);
            }
            _ => {}
        }
        Self::council_send(slot, self.race_leader_frame(race), out);
        self.pay_commission(slot, out);
        self.vote_login(slot, out);
    }

    fn pay_refunds(&mut self, slot: u16, serial: u32, out: &mut Vec<ClientGateCommand>) {
        let Some(count) = self.m_Patriarch.m_Refunds.get(&serial).copied() else { return };
        let p = &mut self.players[usize::from(slot)];
        let sum = count.checked_mul(REGISTER_FEE).and_then(|m| p.m_dwDalant.checked_add(m));
        let Some(sum) = sum.filter(|s| *s <= MAX_DALANT) else {
            return Self::council_send(slot, elect_result(code::TOO_MUCH_MONEY), out);
        };
        p.m_dwDalant = sum;
        p.m_bSaveSoon = true;
        self.m_Patriarch.m_Refunds.remove(&serial);
        self.send_money(slot, out);
        Self::council_send(slot, elect_result(code::REFUNDED), out);
    }

    /// An offer of a seat counts as refused; the list of all characters gets the last values.
    pub(crate) fn council_logout(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        for o in &mut self.m_Patriarch.m_Offers {
            if o.slot == slot {
                o.until = 0;
            }
        }
        self.drop_old_offers(1, out);
        self.note_character(slot);
    }
}

#[cfg(test)]
#[path = "council_tests.rs"]
mod tests;
