//! The mining machine of a guild that owns a settlement, `[14, 14..28]`. Only its master uses it.
//!
//! Native: `AutoMineMachine` (`.c:305649-306850`) and `AutoMineMachineMng` (`.c:308160-309000`).

use zs_db::PersistedAutoMine;
use zs_protocol::automine_wire::{
    _INVENKEY, _automine_slot, _pt_automine_charge_clzo, _pt_automine_getoutore_clzo,
    _pt_automine_getoutore_zocl, _pt_automine_info_zocl, _pt_automine_merge_clzo,
    _pt_automine_moveore_clzo, _pt_automine_result_zocl, _pt_automine_selectore_clzo,
    _pt_automine_state_zocl,
};
use zs_protocol::frame::RfFrame;

use crate::mining::{plain_item, TABLE_ORE};
use crate::{CMainThread, ClientGateCommand};

const PAGES: usize = 2;
const SLOTS: usize = 40;
/// The machine keeps the native stack size, which its window shows.
const MAX_STACK: u32 = 99;
const MAX_GAUGE: i32 = 86_400;
/// Gold for a full battery (`_Convert_GoldToGage`).
const FULL_CHARGE_GOLD: i64 = 5_000;
/// Gauge for one ore.
const GAUGE_PER_ORE: i32 = 30;
/// Milliseconds for one ore in the first and in the second settlement.
const MINING_TERM_MS: [u64; 2] = [30_000, 60_000];
/// `s_szOreKind`: the fourth class of each ore.
const ORES: [&str; 5] = ["ioblu04", "iored04", "ioyel04", "iogre04", "iobla04"];
/// Settlement maps by race.
const MAPS: [[&str; 2]; 3] =
    [["NeutralBS1", "NeutralBS2"], ["NeutralCS1", "NeutralCS2"], ["NeutralAS1", "NeutralAS2"]];
/// `m_byMoneyOutputKind` of a charge.
const GUILD_IO_AUTOMINE: u8 = 7;

const OPEN: u8 = 15;
const CLOSE: u8 = 17;
const START: u8 = 18;
const STOP: u8 = 19;
const SELECT: u8 = 20;
const TAKE_OUT: u8 = 21;
const MOVE: u8 = 23;
const CHARGE: u8 = 24;
const MERGE: u8 = 26;

mod code {
    pub const OK: u8 = 0;
    pub const BAD_ORE: u8 = 5;
    pub const NOT_MASTER: u8 = 6;
    pub const NOT_ENOUGH_GOLD: u8 = 7;
    pub const WRONG_CHARGE: u8 = 9;
    pub const NO_BATTERY: u8 = 10;
    pub const FULL: u8 = 11;
    pub const BAD_VALUES: u8 = 12;
}

/// Ore row and amount; an amount of 0 is an empty place.
pub(crate) type OrePlace = (u16, u32);

#[derive(Debug, Clone)]
pub struct AutoMineMachine {
    /// Serial of the guild, 0 without owner.
    pub owner: u32,
    pub running: bool,
    pub ore: u8,
    pub gauge: i32,
    pub open: bool,
    last_ms: u64,
    pub(crate) places: [OrePlace; PAGES * SLOTS],
}

impl Default for AutoMineMachine {
    fn default() -> Self {
        Self {
            owner: 0,
            running: false,
            ore: 0,
            gauge: 0,
            open: false,
            last_ms: 0,
            places: [(0, 0); PAGES * SLOTS],
        }
    }
}

fn place_of(page: u8, slot: u8) -> Option<usize> {
    let (page, slot) = (usize::from(page), usize::from(slot));
    (page < PAGES && slot < SLOTS).then_some(page * SLOTS + slot)
}

fn key(at: usize, row: u16) -> _INVENKEY {
    _INVENKEY { bySlotIndex: (at % SLOTS) as u8, byTableCode: TABLE_ORE, wItemIndex: row }
}

impl AutoMineMachine {
    /// A new owner starts with an empty machine (`.c:305959`).
    pub(crate) fn change_owner(&mut self, guild: u32) {
        if guild == 0 || guild != self.owner {
            *self = Self { owner: guild, ..Default::default() };
        }
    }

    pub(crate) fn for_db(&self) -> PersistedAutoMine {
        PersistedAutoMine {
            guild: self.owner,
            running: self.running,
            ore: self.ore,
            gauge: self.gauge,
            places: (0u8..)
                .zip(&self.places)
                .filter(|(_, p)| p.1 > 0)
                .map(|(at, p)| (at, p.0, p.1))
                .collect(),
        }
    }

    pub(crate) fn load(&mut self, saved: &PersistedAutoMine) {
        *self = Self {
            owner: saved.guild,
            running: saved.running,
            ore: saved.ore,
            gauge: saved.gauge.clamp(0, MAX_GAUGE),
            ..Default::default()
        };
        for &(at, row, amount) in &saved.places {
            if let Some(place) = self.places.get_mut(usize::from(at)) {
                *place = (row, amount.min(MAX_STACK));
            }
        }
    }

    /// The first page is searched for a stack and then for an empty place, then the second.
    fn room_for(&self, row: u16) -> Option<usize> {
        self.places.chunks(SLOTS).enumerate().find_map(|(page, places)| {
            let stack = places.iter().position(|p| p.0 == row && (1..MAX_STACK).contains(&p.1));
            let at = stack.or_else(|| places.iter().position(|p| p.1 == 0))?;
            Some(page * SLOTS + at)
        })
    }

    /// `TInvenSlot::pop`. The original also accepts more than there is and then makes ore out of
    /// nothing; that is refused here.
    fn take(&mut self, page: u8, item: &_INVENKEY, amount: u8) -> Option<usize> {
        let at = place_of(page, item.bySlotIndex)?;
        let place = &mut self.places[at];
        let amount = u32::from(amount);
        let same = item.byTableCode == TABLE_ORE && item.wItemIndex == place.0;
        if !same || amount == 0 || amount > place.1 {
            return None;
        }
        place.1 -= amount;
        Some(at)
    }

    /// `TInventory::swap`: the same ore is put together, anything else changes places.
    fn move_ore(&mut self, src: usize, dst: usize) {
        let (from, to) = (self.places[src], self.places[dst]);
        if from.1 > 0 && to.1 > 0 && from.0 == to.0 {
            let total = from.1 + to.1;
            self.places[dst].1 = total.min(MAX_STACK);
            self.places[src].1 = total - total.min(MAX_STACK);
        } else {
            self.places.swap(src, dst);
        }
    }
}

impl CMainThread {
    fn automine_result(slot: u16, kind: u8, code: u8, out: &mut Vec<ClientGateCommand>) {
        Self::send_to(out, slot, _pt_automine_result_zocl { byType: kind, byRetCode: code }.encode());
    }

    /// Race and number of the machine whose guild this player leads (`get_type`, `.c:308300`).
    fn own_machine(&self, slot: u16) -> Option<(usize, usize)> {
        let race = usize::from(self.players[usize::from(slot)].race_index());
        let (guild, _) = self.guild_of(slot).filter(|_| self.is_guild_master(slot))?;
        let nth = self.m_Settlement.machines.get(race)?.iter().position(|m| m.owner == guild.m_dwSerial)?;
        Some((race, nth))
    }

    /// `[14, 14..26]` (`.c:308350-308560`).
    pub(crate) fn automine_request(
        &mut self,
        slot: u16,
        kind: u8,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bMapIn {
            return;
        }
        let Some((race, nth)) = self.own_machine(slot) else {
            return Self::automine_result(slot, kind, code::NOT_MASTER, out);
        };
        let now = self.now_ms();
        let machine = &mut self.m_Settlement.machines[race][nth];
        match kind {
            OPEN => {
                let map = usize::from(self.players[usize::from(slot)].m_wMapIndex);
                let here = self
                    .maps
                    .get(map)
                    .is_some_and(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(MAPS[race][nth]));
                if !here {
                    return Self::automine_result(slot, OPEN, code::NOT_MASTER, out);
                }
                machine.open = true;
                let frame = self.automine_info(slot, race, nth);
                Self::send_to(out, slot, frame);
            }
            CLOSE => machine.open = false,
            START if machine.gauge < GAUGE_PER_ORE => {
                Self::automine_result(slot, START, code::NO_BATTERY, out);
            }
            // No answer when it works (`.c:306030`).
            START => {
                if !std::mem::replace(&mut machine.running, true) {
                    machine.last_ms = now;
                }
            }
            STOP => {
                machine.running = false;
                Self::automine_result(slot, STOP, code::OK, out);
            }
            SELECT => {
                let Ok(req) = _pt_automine_selectore_clzo::decode(body) else { return };
                let good = usize::from(req.bySelected) < ORES.len();
                if good {
                    machine.ore = req.bySelected;
                }
                let code = if good { code::OK } else { code::BAD_ORE };
                Self::automine_result(slot, SELECT, code, out);
            }
            TAKE_OUT => {
                let Ok(req) = _pt_automine_getoutore_clzo::decode(body) else { return };
                self.take_ore_out(slot, (race, nth), &req, out);
            }
            MOVE => {
                let Ok(req) = _pt_automine_moveore_clzo::decode(body) else { return };
                let src = place_of(req.bySrcPage, req.bySrcSlot);
                let dst = place_of(req.byDstPage, req.byDstSlot);
                let code = match src.zip(dst) {
                    Some((src, dst)) => {
                        if src != dst {
                            machine.move_ore(src, dst);
                        }
                        code::OK
                    }
                    None => code::BAD_VALUES,
                };
                Self::automine_result(slot, MOVE, code, out);
            }
            CHARGE => {
                let Ok(req) = _pt_automine_charge_clzo::decode(body) else { return };
                let code = self.charge_automine(slot, (race, nth), &req, out);
                Self::automine_result(slot, CHARGE, code, out);
            }
            MERGE => {
                let Ok(req) = _pt_automine_merge_clzo::decode(body) else { return };
                // The original only removes the amount (`.c:306495`); the client sends the ore
                // that it has put on another stack.
                let gone = machine.take(req.byPage, &req.item, req.byOverlapNum);
                let code = if gone.is_some() { code::OK } else { code::BAD_VALUES };
                Self::automine_result(slot, MERGE, code, out);
            }
            _ => {}
        }
    }

    fn automine_info(&self, slot: u16, race: usize, nth: usize) -> RfFrame {
        let m = &self.m_Settlement.machines[race][nth];
        _pt_automine_info_zocl {
            byCollisionType: nth as u8,
            byRace: race as u8,
            dwGuildSerial: m.owner,
            dwGMasterSerial: self.players[usize::from(slot)].m_dwAvatorSerial,
            bWorking: u8::from(m.running),
            bySelectedOre: m.ore,
            dwBatteryGage: m.gauge.max(0) as u32,
            slot: m
                .places
                .iter()
                .enumerate()
                .filter(|(_, p)| p.1 > 0)
                .map(|(at, p)| _automine_slot {
                    nLumpIndex: (at / SLOTS) as i32,
                    item: key(at, p.0),
                    nOverlapNum: p.1 as i32,
                })
                .collect(),
        }
        .encode()
    }

    /// `GetOutOreInAutoMine` (`.c:306375`).
    fn take_ore_out(
        &mut self,
        slot: u16,
        (race, nth): (usize, usize),
        req: &_pt_automine_getoutore_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let room = p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_some();
        let machine = &mut self.m_Settlement.machines[race][nth];
        let taken = room.then(|| machine.take(req.bySrcPage, &req.dwSrcK, req.byOverlapNum)).flatten();
        if taken.is_none() {
            return Self::automine_result(slot, TAKE_OUT, code::BAD_VALUES, out);
        }
        let mut item = plain_item(TABLE_ORE, req.dwSrcK.wItemIndex, req.byOverlapNum);
        item.m_byClientIndex = req.dwSrcK.bySlotIndex;
        let at = p.Emb_AddInven(item);
        let serial = at.map_or(u16::MAX, |at| p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial);
        let frame = _pt_automine_getoutore_zocl { byRetCode: 0, wItemSerial: serial };
        Self::send_to(out, slot, frame.encode());
    }

    /// `Charge` (`.c:306140`) and `SubChargeCost` (`.c:306690`), without the time in between.
    fn charge_automine(
        &mut self,
        slot: u16,
        (race, nth): (usize, usize),
        req: &_pt_automine_charge_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> u8 {
        let p = &self.players[usize::from(slot)];
        let (guild, master) = (p.m_dwGuildSerial, p.m_dwAvatorSerial);
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) else {
            return code::NOT_MASTER;
        };
        let gold = f64::from(req.nGold);
        if req.nGold <= 0 || gold > g.m_dTotalGold {
            return code::NOT_ENOUGH_GOLD;
        }
        let worth = i64::from(MAX_GAUGE) * i64::from(req.nGold) / FULL_CHARGE_GOLD;
        if i64::from(req.nCharge) != worth.min(i64::from(MAX_GAUGE)) {
            return code::WRONG_CHARGE;
        }
        g.io_money((master, "AutoMine Charge"), GUILD_IO_AUTOMINE, [0.0, -gold], out);
        let machine = &mut self.m_Settlement.machines[race][nth];
        machine.gauge = (machine.gauge + req.nCharge).min(MAX_GAUGE);
        code::OK
    }

    /// `AutoMineMachine::Loop` (`.c:306660`) and `_Mining` (`.c:306530`).
    pub(crate) fn tick_guild_machines(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for (race, nth) in (0..3).flat_map(|race| (0..2).map(move |nth| (race, nth))) {
            let machine = &mut self.m_Settlement.machines[race][nth];
            let due = now.saturating_sub(machine.last_ms) > MINING_TERM_MS[nth];
            if machine.owner == 0 || !machine.running || !due {
                continue;
            }
            machine.last_ms = now;
            // The gauge falls first, so the last charge of 30 gives nothing.
            machine.gauge = (machine.gauge - GAUGE_PER_ORE).max(0);
            let row = self
                .data_tables
                .as_deref()
                .and_then(|t| t.item_index_by_code(TABLE_ORE, ORES[usize::from(machine.ore) % ORES.len()]));
            let place = row.and_then(|row| Some((row, machine.room_for(row)?)));
            let owner = self.m_GuildMgr.m_Guilds.get(&machine.owner);
            let master = owner.and_then(|g| g.master()).and_then(|m| m.m_wSlot);
            let Some((row, at)) = place.filter(|_| machine.gauge >= GAUGE_PER_ORE) else {
                machine.running = false;
                if let Some(master) = master {
                    let empty = machine.gauge < GAUGE_PER_ORE;
                    let code = if empty { code::NO_BATTERY } else { code::FULL };
                    Self::automine_result(master, STOP, code, out);
                }
                continue;
            };
            machine.places[at] = (row, machine.places[at].1 + 1);
            if let Some(master) = master.filter(|_| machine.open) {
                let state = _pt_automine_state_zocl {
                    bySelectOre: machine.ore,
                    dwGage: machine.gauge as u32,
                    byPage: (at / SLOTS) as u8,
                    item: key(at, row),
                };
                Self::send_to(out, master, state.encode());
            }
        }
    }
}
