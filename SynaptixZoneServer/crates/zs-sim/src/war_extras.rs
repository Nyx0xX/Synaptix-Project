//! What a chip war does outside of its own map: the battle record of the race leaders
//! (`CRaceBossWinRate`, `.c:247900-248420`) and the evacuation of Elan
//! (`CMoveMapLimitInfoPortal`, `.c:407060-407435`).

#![allow(non_snake_case)]

use std::collections::HashMap;

use zs_db::PersistedBossRecord;
use zs_protocol::frame::RfFrame;
use zs_protocol::notice_wire::_race_boss_win_rate_zocl;

use crate::{CMainThread, ClientGateCommand};

const ELAN: &str = "Elan";
const ELAN_START: &str = "dp_elan_start";
const ELAN_WARNING_MS: u64 = 4_000;
const ELAN_MOVE_MS: u64 = 10_000;

const ELAN_SOON: u8 = 0;
const ELAN_MOVED: u8 = 1;
const ELAN_NO_RIGHT: u8 = 2;

/// Battles and wins.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct BossRecord {
    /// Since the last election.
    total: u8,
    wins: [u8; 3],
    /// What each present leader had when he took office.
    all: [(u32, u32); 3],
    /// Every leader so far, by character.
    history: HashMap<u32, (u32, u32)>,
}

impl BossRecord {
    pub(crate) fn for_db(&self) -> PersistedBossRecord {
        let mut history: Vec<_> = self.history.iter().map(|(k, v)| (*k, v.0, v.1)).collect();
        history.sort_unstable();
        PersistedBossRecord { total: self.total, wins: self.wins, history }
    }
}

/// The evacuation of Elan, with the time of the next step.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub enum Evacuation {
    #[default]
    None,
    Warn(u64),
    Move(u64),
}

fn elan_msg(kind: u8) -> RfFrame {
    RfFrame::new(59, 1, vec![kind])
}

impl CMainThread {
    pub(crate) fn load_boss_record(&mut self, saved: &PersistedBossRecord) {
        self.m_BossRecord = BossRecord {
            total: saved.total,
            wins: saved.wins,
            all: Default::default(),
            history: saved.history.iter().map(|h| (h.0, (h.1, h.2))).collect(),
        };
        self.recall_boss_record();
    }

    fn recall_boss_record(&mut self) {
        let of = |race: u8| self.m_Patriarch.boss_serial(race, 0);
        let bosses = [of(0), of(1), of(2)];
        let record = &mut self.m_BossRecord;
        record.all = bosses.map(|b| b.and_then(|s| record.history.get(&s).copied()).unwrap_or_default());
    }

    /// `UpdateRaceBossWinRate`: a new council.
    pub(crate) fn new_bosses(&mut self, out: &mut Vec<ClientGateCommand>) {
        (self.m_BossRecord.total, self.m_BossRecord.wins) = (0, [0; 3]);
        self.recall_boss_record();
        self.tell_boss_records(out);
    }

    /// `UpdateWinCnt` (`.c:266397`) and `UpdateTotalCnt` (`.c:265514`, nobody won).
    pub(crate) fn count_battle(&mut self, winner: Option<u8>, out: &mut Vec<ClientGateCommand>) {
        for race in 0..3u8 {
            let won = winner == Some(race);
            if let Some(boss) = self.m_Patriarch.boss_serial(race, 0) {
                let all = self.m_BossRecord.history.entry(boss).or_default();
                *all = (all.0 + 1, all.1 + u32::from(won));
            }
            let wins = &mut self.m_BossRecord.wins[usize::from(race)];
            *wins = wins.saturating_add(u8::from(won));
        }
        self.m_BossRecord.total = self.m_BossRecord.total.saturating_add(1);
        self.tell_boss_records(out);
    }

    fn tell_boss_records(&self, out: &mut Vec<ClientGateCommand>) {
        for slot in 0..self.players.len() as u16 {
            let p = &self.players[usize::from(slot)];
            if p.m_bLoad && p.m_bMapIn {
                self.tell_boss_record(slot, out);
            }
        }
    }

    /// `[13, 123]` (`.c:248053`).
    pub(crate) fn tell_boss_record(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let race = usize::from(self.players[usize::from(slot)].race_index()).min(2);
        let record = &self.m_BossRecord;
        let told = _race_boss_win_rate_zocl {
            byTotalCnt: record.total,
            byCurWinCnt: record.wins[race],
            dwAccTotalCnt: record.all[race].0,
            dwAccWinCnt: record.all[race].1,
        };
        Self::send_to(out, slot, told.encode());
    }

    // --------------------------------------------------------- Elan

    fn elan(&self) -> Option<u16> {
        let at = self.maps.iter().position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(ELAN))?;
        Some(at as u16)
    }

    /// `RequestElanMapUserForceMoveHQ` (`.c:265468`): a war begins.
    pub(crate) fn evacuate_elan(&mut self) {
        self.m_Evacuation = Evacuation::Warn(self.now_ms() + ELAN_WARNING_MS);
    }

    pub(crate) fn tick_elan(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let (warn, next) = match self.m_Evacuation {
            Evacuation::Warn(at) if now >= at => (true, Evacuation::Move(now + ELAN_MOVE_MS)),
            Evacuation::Move(at) if now >= at => (false, Evacuation::None),
            _ => return,
        };
        self.m_Evacuation = next;
        let Some(elan) = self.elan() else { return };
        for slot in 0..self.players.len() as u16 {
            let p = &self.players[usize::from(slot)];
            if !p.m_bLoad || p.m_wMapIndex != elan {
                continue;
            }
            if warn {
                Self::send_to(out, slot, elan_msg(ELAN_SOON));
                continue;
            }
            if !p.m_bLive {
                self.resurrect(slot, false, out);
            }
            self.force_pull_unit(slot, false, out);
            self.go_home(slot, out);
            Self::send_to(out, slot, elan_msg(ELAN_MOVED));
        }
    }

    /// `CMoveMapLimitInfoPortal::Load` (`.c:407129`): who logs in on Elan without the ticket of the
    /// last war starts at its entrance.
    pub(crate) fn elan_login(&mut self, slot: u16) {
        let at = usize::from(slot);
        self.players[at].m_bElanNoRight = false;
        if self.elan() != Some(self.players[at].m_wMapIndex) || self.may_mine(slot) {
            return;
        }
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let map = &self.maps[usize::from(self.players[at].m_wMapIndex)];
        let start = map.GetPortal(ELAN_START).and_then(|p| p.dummy.as_ref());
        let Some(pos) = start.or(map.m_pStartDummy.first()).map(|d| map.rand_pos_in(d, a, b)) else { return };
        let p = &mut self.players[at];
        (p.m_fCurPos, p.m_fOldPos, p.m_fTarPos) = (pos, pos, pos);
        p.m_bElanNoRight = true;
    }

    /// `CMoveMapLimitRightPortal::CreateComplete` (`.c:411148`).
    pub(crate) fn elan_told(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if std::mem::take(&mut self.players[usize::from(slot)].m_bElanNoRight) {
            Self::send_to(out, slot, elan_msg(ELAN_NO_RIGHT));
        }
    }
}
