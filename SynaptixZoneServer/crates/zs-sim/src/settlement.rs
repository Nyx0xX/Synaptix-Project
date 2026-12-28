//! The guilds that own the two settlements of each race for a week.
//!
//! Native: `CWeeklyGuildRankInfo` / `CWeeklyGuildRankManager` (`.c:303400-305360`, SQL
//! `.c:539560-539640`). In the night to Monday the best five guilds of the guild battles are
//! ordered by their points of the week; the first two become the owners. The first one also owns
//! the market, and each one gets a mining machine.

use std::collections::HashMap;

use zs_db::PersistedSettlement;

use crate::automine::AutoMineMachine;
use crate::guild::CGuild;
use crate::{CMainThread, ClientGateCommand};

/// `SETTLEMENT_AREA_MANAGE_OWNER_LIMIT_GRADE`.
const OWNER_GRADE: u8 = 2;
/// Guilds that the guild battles let into the choice.
const CANDIDATES: usize = 5;

#[derive(Debug, Clone, Default)]
pub struct Settlement {
    /// One machine for each settlement; its guild is the owner of the settlement.
    pub machines: [[AutoMineMachine; 2]; 3],
    /// PvP points of the members this week, by guild. Part of `m_dWeeklyPoint`.
    pub week_kills: HashMap<u32, f64>,
}

impl Settlement {
    pub(crate) fn for_db(&self) -> PersistedSettlement {
        let mut week_kills: Vec<_> =
            self.week_kills.iter().map(|(guild, points)| (*guild, points.to_bits())).collect();
        week_kills.sort_unstable();
        PersistedSettlement {
            machines: self.machines.iter().flatten().map(AutoMineMachine::for_db).collect(),
            week_kills,
        }
    }

    pub(crate) fn load(&mut self, saved: &PersistedSettlement) {
        for (machine, row) in self.machines.iter_mut().flatten().zip(&saved.machines) {
            machine.load(row);
        }
        self.week_kills =
            saved.week_kills.iter().map(|(guild, bits)| (*guild, f64::from_bits(*bits))).collect();
    }
}

impl CMainThread {
    pub(crate) fn settlement_owner(&self, race: u8, nth: usize) -> Option<&CGuild> {
        let machine = self.m_Settlement.machines.get(usize::from(race))?.get(nth)?;
        self.m_GuildMgr.m_Guilds.get(&machine.owner)
    }

    /// Guild and master of both settlements, for `[13, 101]` (`.c:131086`).
    pub(crate) fn settlement_names(&self, race: u8) -> [String; 4] {
        std::array::from_fn(|i| {
            let guild = self.settlement_owner(race, i / 2);
            match (guild, i % 2) {
                (Some(g), 0) => g.m_wszName.clone(),
                (Some(g), _) => g.master().map(|m| m.m_wszName.clone()).unwrap_or_default(),
                (None, _) => String::new(),
            }
        })
    }

    fn best_guilds(&self, race: u8) -> [u32; 2] {
        // Score, won, drawn and few lost (`.c:539584`).
        let battles = |g: &CGuild| {
            let [won, drawn, lost] = g.m_dwBattle;
            (won * 3 + drawn, won, drawn, std::cmp::Reverse(lost))
        };
        let mut list: Vec<&CGuild> = self
            .m_GuildMgr
            .m_Guilds
            .values()
            .filter(|g| g.m_byRace == race && g.m_byGrade >= OWNER_GRADE && g.m_dwBattle != [0; 3])
            .collect();
        list.sort_by_key(|g| (std::cmp::Reverse(battles(g)), g.m_dwSerial));
        list.truncate(CANDIDATES);
        let kills = |g: &CGuild| self.m_Settlement.week_kills.get(&g.m_dwSerial).copied().unwrap_or(0.0);
        let levels = |g: &CGuild| g.m_Members.iter().map(|m| u32::from(m.m_byLv)).sum::<u32>();
        list.sort_by(|a, b| {
            b.m_dWeeklyPoint
                .total_cmp(&a.m_dWeeklyPoint)
                .then(kills(b).total_cmp(&kills(a)))
                .then(levels(b).cmp(&levels(a)))
        });
        std::array::from_fn(|i| list.get(i).map_or(0, |g| g.m_dwSerial))
    }

    /// `.c:304920-304960`: called before the points of the week are cleared.
    pub(crate) fn choose_settlement_owners(&mut self, out: &mut Vec<ClientGateCommand>) {
        for race in 0..3u8 {
            for (nth, guild) in self.best_guilds(race).into_iter().enumerate() {
                self.m_Settlement.machines[usize::from(race)][nth].change_owner(guild);
            }
            self.tell_settlement_owners(race, out);
        }
    }

    fn tell_settlement_owners(&self, race: u8, out: &mut Vec<ClientGateCommand>) {
        tracing::info!(race, owners = ?self.settlement_names(race), "settlement owners");
        self.broadcast_race(race, self.race_leader_frame(race), out);
    }

    /// `%settlement set <0|1> <guild>` and `%settlement clear [race] [0|1]`. Native:
    /// `ct_SetSettleOwnerGuild`, `ct_ClearSettleOwnerGuild` (`.c:282330-282500`).
    pub(crate) fn gm_settlement(&mut self, args: &[&str], out: &mut Vec<ClientGateCommand>) -> bool {
        let number = |at: usize| args.get(at).and_then(|a| a.parse::<usize>().ok());
        match (args.first().copied(), number(1)) {
            (Some("set"), Some(nth @ 0..=1)) => {
                let Some(guild) = args.get(2).and_then(|name| self.m_GuildMgr.find_by_name(name)) else {
                    return false;
                };
                let Some(race) = self.m_GuildMgr.m_Guilds.get(&guild).map(|g| g.m_byRace) else {
                    return false;
                };
                let Some(machines) = self.m_Settlement.machines.get_mut(usize::from(race)) else {
                    return false;
                };
                machines[nth].change_owner(guild);
                self.tell_settlement_owners(race, out);
            }
            (Some("clear"), None) => {
                self.m_Settlement.machines.iter_mut().flatten().for_each(|m| m.change_owner(0));
                (0..3).for_each(|race| self.tell_settlement_owners(race, out));
            }
            (Some("clear"), Some(race @ 0..=2)) => {
                let Some(nth @ 0..=1) = number(2) else { return false };
                self.m_Settlement.machines[race][nth].change_owner(0);
                self.tell_settlement_owners(race as u8, out);
            }
            _ => return false,
        }
        true
    }
}
