//! Votes of a race (`CVoteSystem`, `.c:291870-292297`) and the punishments that the patriarch lets
//! his race vote on (`.c:119051`, `CPlayer::IsPunished` `.c:62231`).

#![allow(non_snake_case)]

use std::collections::HashSet;

use zs_db::current_unix_u32;
use zs_protocol::council_wire::{
    punishment_inform, started_vote, starting_vote, vote_process, vote_stop,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::world_special_wire::{
    _cast_vote_request_clzo, _cast_vote_result_zocl, _propose_vote_request_clzo,
    _propose_vote_result_zocl, _pt_request_punishment_clzo, _pt_result_punishment_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

const VOTE_MS: u64 = 300_000;
const HURRY_MS: u64 = 240_000;
const COUNT_EVERY_MS: u64 = 10_000;
/// Longest content of a vote (`.c:201010`).
const MAX_CONTENT: usize = 0x4FF;
/// A sentence lasts three days, but never longer than the council (`.c:62231`).
pub const SENTENCE_MINUTES: u32 = 4_320;

/// Kinds of a sentence.
pub const PUNISH_CHAT: u8 = 0;
pub const PUNISH_FREE_TARGET: u8 = 1;
pub const PUNISH_PARTY: u8 = 2;

mod code {
    pub const NOT_THE_BOSS: u8 = 1;
    pub const VOTE_RUNNING: u8 = 2;
    pub const NO_VOTE: u8 = 3;
    pub const OTHER_VOTE: u8 = 4;
    pub const VOTED: u8 = 5;
    pub const LOW_GRADE: u8 = 6;
    pub const NO_SUCH_NAME: u8 = 8;
    /// The original refuses votes on a party ban.
    pub const NO_PARTY_BAN: u8 = 9;
}

#[derive(Debug, Clone, Default)]
pub struct CVoteSystem {
    pub m_bActive: bool,
    pub m_nSerial: i32,
    pub m_byLimGrade: u8,
    pub m_wszContent: String,
    /// Yes, no, abstention.
    pub m_dwPoint: [u16; 3],
    m_dwStartVoteTime: u64,
    m_dwLastBroadcastTime: u64,
    m_listVote: HashSet<u32>,
    /// Kind, name and character of a proposed punishment.
    m_Punishment: Option<(u8, String, u32)>,
}

impl CVoteSystem {
    fn left_seconds(&self, now: u64) -> u16 {
        (VOTE_MS.saturating_sub(now.saturating_sub(self.m_dwStartVoteTime)) / 1000) as u16
    }

    fn is_hurry(&self, now: u64) -> bool {
        now.saturating_sub(self.m_dwStartVoteTime) > HURRY_MS
    }

    fn started_frame(&self, now: u64, acted: bool) -> RfFrame {
        started_vote(
            self.m_nSerial,
            self.m_byLimGrade,
            self.left_seconds(now),
            acted,
            self.m_dwPoint,
            self.is_hurry(now),
            &self.m_wszContent,
        )
    }
}

impl CMainThread {
    pub(crate) fn broadcast_race(&self, race: u8, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        let mut all = zs_world::PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate().take(MAX_PLAYER) {
            if p.m_bMapIn && p.race_index() == race {
                all.insert(i as u16);
            }
        }
        if all.count() > 0 {
            out.push(ClientGateCommand::CircleReport { recipients: all, except_slot: None, frame });
        }
    }

    fn vote_result(slot: u16, byRetCode: u8, out: &mut Vec<ClientGateCommand>) {
        let frame = _propose_vote_result_zocl { byRetCode }.encode();
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// The patriarch, or anybody on a test server; the race and why not.
    fn may_start_vote(&self, slot: u16) -> Result<u8, u8> {
        let p = &self.players[usize::from(slot)];
        if self.cfg.release_service_mode && !self.is_race_boss(p) {
            return Err(code::NOT_THE_BOSS);
        }
        let race = p.race_index();
        match self.m_VoteSys.get(usize::from(race)) {
            Some(vote) if !vote.m_bActive => Ok(race),
            _ => Err(code::VOTE_RUNNING),
        }
    }

    fn start_vote(
        &mut self,
        race: u8,
        lim_grade: u8,
        content: &str,
        punishment: Option<(u8, String, u32)>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.now_ms();
        let council_only = punishment.is_some();
        let vote = &mut self.m_VoteSys[usize::from(race)];
        *vote = CVoteSystem {
            m_bActive: true,
            m_nSerial: vote.m_nSerial.wrapping_add(1),
            m_byLimGrade: lim_grade,
            m_wszContent: content.to_string(),
            m_dwStartVoteTime: now,
            m_dwLastBroadcastTime: now,
            m_Punishment: punishment,
            ..Default::default()
        };
        let vote = &self.m_VoteSys[usize::from(race)];
        let open = starting_vote(vote.m_nSerial, lim_grade, (VOTE_MS / 1000) as u16, content);
        if !council_only {
            return self.broadcast_race(race, open, out);
        }
        // Only the council votes on a punishment, the others watch.
        let watch = vote.started_frame(now, true);
        for p in self.players.iter().filter(|p| p.m_bMapIn && p.race_index() == race) {
            let frame = if self.boss_type(p).is_some() { open.clone() } else { watch.clone() };
            out.push(ClientGateCommand::SendFrame { slot: p.m_wSlotIndex, frame });
        }
    }

    /// `[26, 1]` -> `[26, 2]` and `[26, 3]` to the race (`.c:121560`).
    pub fn pc_ProposeVoteRequest(
        &mut self,
        slot: u16,
        req: &_propose_vote_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bMapIn || req.wszContent.len() > MAX_CONTENT {
            return;
        }
        let result = self.may_start_vote(slot);
        if let Ok(race) = result {
            self.start_vote(race, req.byLimGrade, &req.wszContent, None, out);
        }
        Self::vote_result(slot, result.err().unwrap_or(0), out);
    }

    /// `[13, 115]` (`.c:119051`): the race votes on a punishment. An error comes as `[26, 2]`.
    pub fn pc_RequestPatriarchPunishment(
        &mut self,
        slot: u16,
        req: &_pt_request_punishment_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bMapIn
            || req.byType > PUNISH_PARTY
            || !(1..=MAX_CONTENT).contains(&req.wszContent.len())
        {
            return;
        }
        let checked = self.may_start_vote(slot).and_then(|race| {
            if req.byType == PUNISH_PARTY {
                return Err(code::NO_PARTY_BAN);
            }
            let (serial, _) =
                self.m_World.find_character(&req.wszCharName).ok_or(code::NO_SUCH_NAME)?;
            Ok((race, serial))
        });
        match checked {
            Ok((race, serial)) => {
                let what = Some((req.byType, req.wszCharName.clone(), serial));
                self.start_vote(race, 0, &req.wszContent, what, out);
            }
            Err(code) => Self::vote_result(slot, code, out),
        }
    }

    /// `[26, 5]` -> `[26, 6]` (`.c:121630`). Serial and points are filled only on success.
    pub fn pc_CastVoteRequest(
        &mut self,
        slot: u16,
        req: &_cast_vote_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        let (serial, grade) = (p.m_dwAvatorSerial, p.m_byPvpGrade);
        let Some(vote) = self.m_VoteSys.get_mut(usize::from(p.race_index())) else { return };
        if !p.m_bMapIn || req.byCode > 2 {
            return;
        }
        let byRetCode = if !vote.m_bActive {
            code::NO_VOTE
        } else if vote.m_nSerial != req.nVoteSerial {
            code::OTHER_VOTE
        } else if vote.m_listVote.contains(&serial) {
            code::VOTED
        } else if grade < vote.m_byLimGrade {
            code::LOW_GRADE
        } else {
            0
        };
        let mut result = _cast_vote_result_zocl { byRetCode, ..Default::default() };
        if byRetCode == 0 {
            vote.m_listVote.insert(serial);
            let points = &mut vote.m_dwPoint[usize::from(req.byCode)];
            *points = points.saturating_add(1);
            result.nVoteSerial = vote.m_nSerial;
            result.wPoint = vote.m_dwPoint;
        }
        out.push(ClientGateCommand::SendFrame { slot, frame: result.encode() });
    }

    /// `OnLoop_VoteSystem`, every second.
    pub(crate) fn tick_race_votes(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for race in 0..3u8 {
            let vote = &mut self.m_VoteSys[usize::from(race)];
            if !vote.m_bActive {
                continue;
            }
            if now.saturating_sub(vote.m_dwStartVoteTime) > VOTE_MS {
                vote.m_bActive = false;
                let frame = vote_stop(vote.m_nSerial, vote.m_dwPoint);
                let passed = vote.m_dwPoint[0] > vote.m_dwPoint[1];
                let punish = vote.m_Punishment.take().filter(|_| passed);
                self.broadcast_race(race, frame, out);
                if let Some((kind, name, serial)) = punish {
                    self.punish(race, kind, name, serial, out);
                }
            } else if now.saturating_sub(vote.m_dwLastBroadcastTime) > COUNT_EVERY_MS {
                vote.m_dwLastBroadcastTime = now;
                let frame = vote_process(vote.m_nSerial, vote.m_dwPoint, vote.is_hurry(now));
                self.broadcast_race(race, frame, out);
            }
        }
    }

    /// `CVoteSystem::ProcessPunishment` (`.c:292080` area). The character may be offline.
    fn punish(
        &mut self,
        race: u8,
        kind: u8,
        name: String,
        serial: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let start = (self.m_Patriarch.m_dwCouncilElectSerial, current_unix_u32() / 60);
        self.m_Patriarch.m_Sentences.insert((serial, kind), start);
        let frame = _pt_result_punishment_zocl { byType: kind, wszCharName: name }.encode();
        self.broadcast_race(race, frame, out);
    }

    /// Tells a player who logs in about the running vote.
    pub(crate) fn vote_login(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if let Some(vote) = self.m_VoteSys.get(usize::from(p.race_index())).filter(|v| v.m_bActive)
        {
            let acted = vote.m_listVote.contains(&p.m_dwAvatorSerial);
            let frame = vote.started_frame(self.now_ms(), acted);
            out.push(ClientGateCommand::SendFrame { slot, frame });
        }
    }

    /// Minutes until the end of a sentence (`CPlayer::IsPunished`).
    fn sentence_left(&self, slot: u16, kind: u8) -> Option<u32> {
        let idx = usize::from(slot);
        if self.cfg.release_service_mode && self.users[idx].m_byUserDgr == 2 {
            return None;
        }
        let serial = self.players[idx].m_dwAvatorSerial;
        let (election, start) = *self.m_Patriarch.m_Sentences.get(&(serial, kind))?;
        let gone = (current_unix_u32() / 60).saturating_sub(start);
        (election == self.m_Patriarch.m_dwCouncilElectSerial && gone < SENTENCE_MINUTES)
            .then(|| SENTENCE_MINUTES - gone)
    }

    pub(crate) fn is_punished(&self, slot: u16, kind: u8) -> bool {
        self.sentence_left(slot, kind).is_some()
    }

    /// [`Self::is_punished`] with `[13, 117]` to the player.
    pub(crate) fn is_punished_and_told(
        &self,
        slot: u16,
        kind: u8,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(left) = self.sentence_left(slot, kind) else { return false };
        let frame = punishment_inform(kind, left as i32);
        out.push(ClientGateCommand::SendFrame { slot, frame });
        true
    }

    /// `CPlayer::IsChaosMode`: the chaos potion works.
    pub(crate) fn is_chaos(&self, slot: u16) -> bool {
        self.players[usize::from(slot)].m_ChaosUntil.is_some_and(|end| self.now_ms() < end)
    }
}
