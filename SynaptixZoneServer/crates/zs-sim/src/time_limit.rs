//! The play time limit of accounts with an age limit (`TimeLimitMgr`, `.c:459001-459830`), and
//! the better rates of a PC room (`PCBANG_PRIMIUM_FAVOR`).
//!
//! Fatigue goes from 0 to 100 while a player is in the world. It lowers EXP, money, loot and
//! mining by period, and at 100 the player can do almost nothing until a long enough pause.

use zs_data::ini::TimeLimitIni;
use zs_protocol::penalty_wire::{_tl_status_info_zocl, _tl_status_penalty_zocl};

use crate::{CMainThread, ClientGateCommand};

/// `byTL_Status` of a player whose time is over.
pub(crate) const TIME_OVER: u8 = 99;
const MAX_FATIGUE: u32 = 100;

/// `[13, 147]`.
pub(crate) mod penalty {
    /// The player cannot join a party.
    pub const PARTY: u8 = 1;
    pub const LEFT_PARTY: u8 = 2;
    /// The other player cannot join a party.
    pub const OTHER_PARTY: u8 = 3;
    pub const LOOT: u8 = 4;
    pub const MINING: u8 = 5;
    pub const GUILD_BATTLE: u8 = 6;
    pub const SENT_HOME: u8 = 7;
}

/// `m_wEnable`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Enabled {
    #[default]
    Off,
    On,
    /// The effects stay, the clock stands still.
    Suspended,
}

#[derive(Debug, Clone, Default)]
pub struct TimeLimit {
    pub enabled: Enabled,
    pub ini: TimeLimitIni,
    next_ms: u64,
}

impl TimeLimit {
    pub fn new(ini: &TimeLimitIni) -> Self {
        let enabled = if ini.enabled { Enabled::On } else { Enabled::Off };
        Self { enabled, ini: ini.clone(), next_ms: 0 }
    }

    /// Milliseconds of play for one point of fatigue (`.c:459177`).
    fn play_step_ms(&self) -> u64 {
        (60_000 * u64::from(self.ini.end_minutes()) / 100).max(1)
    }

    /// Status and rate of a fatigue below 100.
    fn period(&self, fatigue: u32) -> (u8, f64) {
        let last = u64::from(self.ini.end_minutes()).max(1);
        let begins = |minutes: &u16| u64::from(*minutes) * 100 / last <= u64::from(fatigue);
        let at = self.ini.minutes.iter().rposition(begins).unwrap_or(0);
        (at as u8, self.ini.rates.get(at).copied().unwrap_or(1.0))
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Fatigue {
    pub fatigue: u32,
    pub status: u8,
    pub rate: f64,
}

impl Default for Fatigue {
    fn default() -> Self {
        Self { fatigue: 0, status: 0, rate: 1.0 }
    }
}

impl CMainThread {
    pub(crate) fn in_pc_room(&self, slot: u16) -> bool {
        self.users.get(usize::from(slot)).is_some_and(|u| u.m_bPcBang)
    }

    /// `better` in a PC room, otherwise `normal`.
    pub(crate) fn room_rate(
        &self,
        slot: u16,
        better: fn(&zs_data::ini::_server_rate_ini_data) -> f32,
        normal: f32,
    ) -> f32 {
        match self.data_tables.as_deref() {
            Some(t) if self.in_pc_room(slot) => better(&t.server_rate_ini),
            _ => normal,
        }
    }

    /// `GetPlayerPenalty` (`.c:459739`).
    pub(crate) fn play_time_rate(&self, slot: u16) -> f64 {
        let at = usize::from(slot);
        let limited = self.m_TimeLimit.enabled != Enabled::Off && self.users[at].m_bAgeLimit;
        if limited { self.players[at].m_Fatigue.rate } else { 1.0 }
    }

    /// `GetPlayerStatus` (`.c:459762`) is 99.
    pub(crate) fn played_too_long(&self, slot: u16) -> bool {
        let at = usize::from(slot);
        self.m_TimeLimit.enabled != Enabled::Off
            && self.users[at].m_bAgeLimit
            && self.players[at].m_Fatigue.status == TIME_OVER
    }

    /// Money that a player earns, after the play time limit (`AddDalant`, `.c:54196`).
    pub(crate) fn earned(&self, slot: u16, money: u32) -> u32 {
        (f64::from(money) * self.play_time_rate(slot)) as u32
    }

    /// `(int)(1 / rate)`; the original stops the clock of a player with rate 0.
    pub(crate) fn play_time_slowdown(&self, slot: u16) -> u32 {
        let rate = self.play_time_rate(slot);
        if rate > 0.0 { (1.0 / rate) as u32 } else { 0 }
    }

    /// `MineSpeedRate` of the server.
    pub(crate) fn mine_speed_rate(&self) -> f32 {
        self.data_tables.as_deref().map_or(1.0, |t| t.server_rate_ini.MineSpeedRate)
    }

    pub(crate) fn time_penalty(slot: u16, code: u8, out: &mut Vec<ClientGateCommand>) {
        Self::send_to(out, slot, _tl_status_penalty_zocl { byRetCode: code }.encode());
    }

    /// `[13, 143]` at login, `[13, 144]` after every change (`.c:111202-111285`).
    fn send_time_info(&self, slot: u16, login: bool, out: &mut Vec<ClientGateCommand>) {
        let f = &self.players[usize::from(slot)].m_Fatigue;
        let played = (self.m_TimeLimit.play_step_ms() / 1000) as u32 * f.fatigue;
        let end = 60 * u32::from(self.m_TimeLimit.ini.end_minutes());
        let info = _tl_status_info_zocl {
            dwFatigue: f.fatigue,
            wStatus: u16::from(f.status),
            dwRemainTime: end.saturating_sub(played),
            dwAccumPlayTime: played,
        };
        Self::send_to(out, slot, if login { info.encode() } else { info.encode_update() });
    }

    /// `CheckPlayerStatus` (`.c:459614`): only a pause long enough for all 100 points helps.
    pub(crate) fn time_limit_login(&mut self, slot: u16, now: u32, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        let away = if p.m_dwLastConnUnix == 0 { 0 } else { now.saturating_sub(p.m_dwLastConnUnix) };
        let step_ms = (60_000 * u64::from(self.m_TimeLimit.ini.logout_minutes) / 100).max(1);
        let rested = u64::from(away) * 1000 / step_ms;
        let f = &mut p.m_Fatigue;
        if rested >= 100 && u64::from(f.fatigue) <= rested {
            *f = Fatigue::default();
        } else if f.fatigue >= MAX_FATIGUE {
            let rate = self.m_TimeLimit.ini.rates.last().copied().unwrap_or(0.0);
            *f = Fatigue { fatigue: MAX_FATIGUE, status: TIME_OVER, rate };
        } else {
            (f.status, f.rate) = self.m_TimeLimit.period(f.fatigue);
        }
        self.send_time_info(slot, true, out);
    }

    /// `ReSetPercent` (`.c:459211`).
    pub(crate) fn set_fatigue(&mut self, slot: u16, fatigue: u32, out: &mut Vec<ClientGateCommand>) {
        let f = &mut self.players[usize::from(slot)].m_Fatigue;
        f.fatigue = fatigue.min(MAX_FATIGUE);
        (f.status, f.rate) = if f.fatigue >= MAX_FATIGUE {
            (TIME_OVER, 0.0)
        } else {
            self.m_TimeLimit.period(f.fatigue)
        };
        self.send_time_info(slot, false, out);
    }

    /// `Chack_Time` (`.c:459554`).
    pub(crate) fn tick_time_limit(&mut self, out: &mut Vec<ClientGateCommand>) {
        if self.m_TimeLimit.enabled == Enabled::Off {
            return;
        }
        let now = self.now_ms();
        let step = now >= self.m_TimeLimit.next_ms;
        if step {
            self.m_TimeLimit.next_ms = now + self.m_TimeLimit.play_step_ms();
        }
        for at in 0..self.players.len() {
            if !self.players[at].m_bMapIn || !self.users[at].m_bAgeLimit {
                continue;
            }
            let slot = at as u16;
            if step && self.m_TimeLimit.enabled == Enabled::On {
                let fatigue = self.players[at].m_Fatigue.fatigue + 1;
                self.set_fatigue(slot, fatigue, out);
            }
            if self.players[at].m_Fatigue.status == TIME_OVER {
                self.stop_tired_player(slot, out);
            }
        }
    }

    /// `CPlayer::Loop` of a player whose time is over (`.c:53858-53955`).
    fn stop_tired_player(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let at = usize::from(slot);
        if self.dungeon_of(slot).is_some() {
            if self.players[at].m_bLive {
                self.force_pull_unit(slot, false, out);
                self.leave_dungeon(slot, false, out);
                self.go_home(slot, out);
            } else {
                self.pc_Revival(slot, out);
            }
            Self::time_penalty(slot, penalty::SENT_HOME, out);
        }
        if self.is_party_mode(slot) {
            self.pc_PartyLeaveSelfRequest(slot, false, out);
            Self::time_penalty(slot, penalty::LEFT_PARTY, out);
        }
        if self.players[at].m_bInGuildBattle {
            self.guild_battle_leaves_guild(slot, out);
            Self::time_penalty(slot, penalty::GUILD_BATTLE, out);
        }
        if self.players[at].m_Mining.m_bMining {
            self.pc_MineCancle(slot, out);
            Self::time_penalty(slot, penalty::MINING, out);
        }
        if self.personal_machine(slot).is_some_and(|m| m.running) {
            self.remove_machine(slot, crate::personal_automine::TAKEN_BACK, out);
            Self::time_penalty(slot, penalty::MINING, out);
        }
    }

    /// `%timelimit <0 off|1 on|2 suspend>` and `%fatigue [0..100]` (`.c:284551-284740`).
    pub(crate) fn gm_time_limit(&mut self, args: &[&str]) -> bool {
        self.m_TimeLimit.enabled = match args.first().copied() {
            Some("0") => Enabled::Off,
            Some("1") => Enabled::On,
            Some("2") => Enabled::Suspended,
            _ => return false,
        };
        true
    }

    pub(crate) fn gm_fatigue(
        &mut self,
        slot: u16,
        args: &[&str],
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<String> {
        if let Some(value) = args.first() {
            self.set_fatigue(slot, value.parse().ok()?, out);
        }
        let f = &self.players[usize::from(slot)].m_Fatigue;
        let limited = self.users[usize::from(slot)].m_bAgeLimit;
        let Fatigue { fatigue, status, rate } = f;
        Some(format!("fatigue {fatigue}, status {status}, rate {rate}, age limit {limited}"))
    }
}
