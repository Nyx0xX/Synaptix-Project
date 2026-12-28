//! Tax, exchange and ore rates, which follow the trade of each race.
//!
//! Native: `_ECONOMY_SYSTEM` (`.c:287521-288215`). The trade is added up per hour, and only when
//! every race had more than ten players on average. The rates change at midnight.

use zs_db::PersistedEconomy;
use zs_protocol::item_wire::{_economy_history_inform_zocl, _economy_rate_inform_zocl};

use crate::clock::LocalTime;
use crate::store_and_trunk::_economy_rate;
use crate::{CMainThread, ClientGateCommand};

/// Base NPC tax in percent (`.c:31846`). A constant: native never reads `Default_TaxVal`.
const BASE_TAX: f64 = 10.0;
/// Base manage value (`.c:31845`). A constant: native never reads `Default_MgrVal`.
const BASE_MANAGE_VALUE: u16 = 1000;

/// One day: money and ore, by race.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Trade {
    pub dalant: [f64; 3],
    pub gold: [f64; 3],
    pub mined: [[f64; 3]; 3],
    pub cut: [[f64; 3]; 3],
}

#[derive(Debug, Clone, PartialEq)]
pub struct Economy {
    /// `Default_OreVal` of `WorldSystem.ini`, in 1/10000.
    pub ore_base: i32,
    pub tax: [u32; 3],
    pub ore_rate: [f32; 3],
    /// Guide values of the last twelve days, oldest first.
    pub guides: [[u16; 3]; 12],
    today: Trade,
    this_hour: Trade,
    hour: u8,
    day: i32,
    next_minute: u32,
    /// Minutes of this hour and the players of each race, added up.
    users: (u32, [u32; 3]),
}

impl Default for Economy {
    fn default() -> Self {
        Self {
            ore_base: 10_000,
            tax: [1_000; 3],
            ore_rate: [1.0; 3],
            // 100 is the value of a race with average trade.
            guides: [[100; 3]; 12],
            today: Trade::default(),
            this_hour: Trade::default(),
            hour: 0xFF,
            day: 0,
            next_minute: 0,
            users: (0, [0; 3]),
        }
    }
}

impl Economy {
    /// `_UpdateNewEconomy` (`.c:288082`). The gold of the day is always 1 there (`.c:287744`).
    fn new_rates(&mut self, day: &Trade) -> _economy_rate {
        let average = |values: &[f64; 3]| values.iter().sum::<f64>() / 3.0;
        let trade = day.dalant.map(|d| (1.0 + d / 1000.0 + 1.0).sqrt().max(1.0));
        let pay: [f64; 3] = std::array::from_fn(|r| {
            let all: f64 = trade.iter().sum();
            ((all - trade[r]) * 0.5 / all * 3000.0 + f64::from(BASE_MANAGE_VALUE)).floor().max(1.0)
        });
        let standard: [f64; 3] =
            std::array::from_fn(|r| (1.0 + day.dalant[r] / pay[r]).max(1.0));
        let middle = average(&standard).max(1.0);
        self.guides.rotate_left(1);
        self.guides[11] = standard.map(|s| (s / middle * 100.0 + 0.5) as u16);
        self.tax = standard.map(|s| (s / middle * BASE_TAX / 100.0 * 10_000.0) as u32);
        let weigh = |ore: &[f64; 3]| {
            let sum = ore[0] * 1.5 + ore[1] * 2.0 + ore[2] * 2.5;
            if sum <= 0.0 { 1.0 } else { sum }
        };
        let ore: [f64; 3] = std::array::from_fn(|r| {
            let share = weigh(&day.cut[r]) / weigh(&day.mined[r]);
            (share + f64::from(self.ore_base) / 10_000.0).min(1.0)
        });
        let middle = average(&ore);
        self.ore_rate = ore.map(|r| {
            if middle <= 0.0 { 1.0 } else { (r / middle * 0.25 + r * 0.75).min(1.0) as f32 }
        });
        _economy_rate { fPayExgRate: pay.map(|p| p as f32) }
    }

    fn end_of_hour(&mut self) {
        let (minutes, users) = std::mem::take(&mut self.users);
        let hour = std::mem::take(&mut self.this_hour);
        if minutes == 0 || users.iter().any(|u| u / minutes <= 10) {
            return;
        }
        for r in 0..3 {
            self.today.dalant[r] = (self.today.dalant[r] + hour.dalant[r]).max(1.0);
            self.today.gold[r] = (self.today.gold[r] + hour.gold[r]).max(1.0);
            for k in 0..3 {
                self.today.mined[r][k] += hour.mined[r][k];
                self.today.cut[r][k] += hour.cut[r][k];
            }
        }
    }

    pub(crate) fn for_db(&self, pay: &_economy_rate) -> PersistedEconomy {
        PersistedEconomy {
            day: self.day,
            tax: self.tax,
            ore_rate: self.ore_rate,
            pay_rate: pay.fPayExgRate,
            guides: self.guides.to_vec(),
            dalant: self.today.dalant,
            gold: self.today.gold,
            mined: self.today.mined,
            cut: self.today.cut,
        }
    }

    pub(crate) fn load(&mut self, db: &PersistedEconomy) {
        (self.day, self.tax, self.ore_rate) = (db.day, db.tax, db.ore_rate);
        for (to, from) in self.guides.iter_mut().zip(&db.guides) {
            *to = *from;
        }
        self.today =
            Trade { dalant: db.dalant, gold: db.gold, mined: db.mined, cut: db.cut };
    }
}

impl CMainThread {
    /// NPC trade tax in 1/10000. Native: `eGetTexRate` (`.c:287915`), limited to 1%..30%.
    pub fn eGetTexRate(&self, race: u8) -> u32 {
        self.m_Economy.tax[usize::from(race.min(2))].clamp(100, 3000)
    }

    /// Money that NPCs took or gave (`eAddDalant`, `.c:287805`). Trades of staff do not count.
    pub(crate) fn economy_trade(&mut self, slot: u16, dalant: i64, gold: i64) {
        let idx = usize::from(slot);
        if self.users[idx].m_byUserDgr != 0 {
            return;
        }
        let race = usize::from(self.players[idx].race_index().min(2));
        let hour = &mut self.m_Economy.this_hour;
        hour.dalant[race] = (hour.dalant[race] + dalant as f64).max(0.0);
        hour.gold[race] += gold as f64;
    }

    /// Mined or cut ore of a level (`eAddMineOre`, `eAddCutOre`).
    pub(crate) fn economy_ore(&mut self, slot: u16, level: i32, amount: u32, cut: bool) {
        let race = usize::from(self.players[usize::from(slot)].race_index().min(2));
        let hour = &mut self.m_Economy.this_hour;
        let list = if cut { &mut hour.cut } else { &mut hour.mined };
        if let Some(count) = usize::try_from(level).ok().and_then(|l| list[race].get_mut(l)) {
            *count += f64::from(amount);
        }
    }

    /// `eUpdateEconomySystem` (`.c:287636`).
    pub(crate) fn tick_economy(
        &mut self,
        now_sec: u32,
        local: &LocalTime,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let races = self.players.iter().filter(|p| p.m_bLive).map(|p| p.race_index());
        let eco = &mut self.m_Economy;
        if now_sec < eco.next_minute {
            return;
        }
        eco.next_minute = now_sec + 60;
        eco.users.0 += 1;
        for race in races {
            eco.users.1[usize::from(race.min(2))] += 1;
        }
        if eco.hour != local.hour {
            if eco.hour != 0xFF {
                eco.end_of_hour();
            }
            eco.hour = local.hour;
        }
        if eco.day == local.day_number {
            return;
        }
        let first = std::mem::replace(&mut eco.day, local.day_number) == 0;
        let day = std::mem::take(&mut eco.today);
        if first || day.dalant.iter().map(|d| d.max(1.0)).sum::<f64>() <= 3.0 {
            return;
        }
        self.m_EconomyRate = eco.new_rates(&day);
        for slot in 0..self.players.len() as u16 {
            if self.players[usize::from(slot)].m_bLive {
                self.SendMsg_EconomyRateInform(slot, false, out);
            }
        }
    }

    /// `[12, 15]`. See [`_economy_rate_inform_zocl`] for what the client does without it.
    fn SendMsg_EconomyRateInform(&self, slot: u16, bStart: bool, out: &mut Vec<ClientGateCommand>) {
        let race = self.players[usize::from(slot)].race_index();
        let rate = _economy_rate_inform_zocl {
            bStart,
            fPayExgRate: self.m_EconomyRate.eGetRate(race) as f32,
            fTexRate: self.eGetTexRate(race) as f32 / 10_000.0,
            wMgrValue: BASE_MANAGE_VALUE,
            wEconomyGuide: self.m_Economy.guides[11],
            fOreSellRate: self.m_Economy.ore_rate[usize::from(race.min(2))],
        };
        out.push(Self::frame_for_slot(slot, rate.encode()));
    }

    /// Native: `SendMsg_EconomyHistoryInform` and `SendMsg_EconomyRateInform` in `CPlayer::Create`
    /// (`.c:50290`).
    pub(crate) fn SendMsg_EconomyInform(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let guides = &self.m_Economy.guides;
        let wEconomyGuide = std::array::from_fn(|r| std::array::from_fn(|h| guides[h][r]));
        out.push(Self::frame_for_slot(slot, _economy_history_inform_zocl { wEconomyGuide }.encode()));
        self.SendMsg_EconomyRateInform(slot, true, out);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_race_that_trades_most_pays_more_tax_and_gets_less_for_gold() {
        let mut eco = Economy { ore_base: 3_500, ..Default::default() };
        let quiet = eco.new_rates(&Trade { dalant: [1.0; 3], ..Default::default() });
        assert_eq!((quiet.fPayExgRate, eco.tax), ([2_000.0; 3], [1_000; 3]));
        assert_eq!(eco.ore_rate, [1.0; 3]);
        let mut day = Trade { dalant: [9_000_000.0, 1_000_000.0, 1_000_000.0], ..Default::default() };
        // Mined much and cut nothing: the race sells its ore for less.
        day.mined[0][0] = 1_000.0;
        let busy = eco.new_rates(&day);
        assert!(busy.fPayExgRate[0] < 2_000.0 && busy.fPayExgRate[1] > 2_000.0);
        assert!(eco.tax[0] > 2_000 && eco.tax[1] < 500, "{:?}", eco.tax);
        assert!(eco.ore_rate[0] < 0.5 && eco.ore_rate[1] == 1.0, "{:?}", eco.ore_rate);
        assert!(eco.guides[11][0] > 200 && eco.guides[10] == [100; 3]);
    }
}
