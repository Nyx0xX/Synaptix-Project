//! The mining machine that a player puts on a vein, `[14, 42..67]`. It works alone while its
//! owner is in the world, and everybody can destroy it.
//!
//! Native: `AutominePersonal` (`.c:310087-311300`), `AP_BatterySlot` (`.c:309946-310085`) and
//! `AutominePersonalMgr` (`.c:311894-312900`).

use zs_data::native_rows::UnmannedMinerRow;
use zs_protocol::automine_wire::{
    _personal_amine_change, _personal_amine_errmsg_zocl, _personal_amine_fixpos_zocl,
    _personal_amine_infoui_open_zocl, _personal_amine_make_storage_clzo,
    _personal_amine_make_storage_zocl, _personal_amine_mineore_zocl,
    _personal_automine_alter_dur_zocl, _personal_automine_attacked_zocl,
    _personal_automine_battery, _personal_automine_battery_extract_clzo,
    _personal_automine_battery_extract_zocl, _personal_automine_battery_insert_clzo,
    _personal_automine_battery_insert_zocl, _personal_automine_current_state_zocl,
    _personal_automine_delbattery_zocl, _personal_automine_install_clzo,
    _personal_automine_install_zocl, _personal_automine_popore_clzo,
    _personal_automine_popore_zocl, _personal_automine_selore_clzo, _personal_automine_selore_zocl,
    _personal_automine_stop_zocl, _personal_automine_ui_open_clzo,
    _personal_automine_uninstall_circle_zocl, _personal_automine_uninstall_clzo,
    _personal_automine_uninstall_zocl,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::{_personal_automine_download_zocl, _personal_automine_download_zocl_list};
use zs_protocol::item_wire::{_delete_storage_inform_zocl, _CHRID};

use crate::battle::OBJ_ID_PLAYER;
use crate::inventory::{_STORAGE_LIST_db_con, STORAGE_POS_AUTOMINE, STORAGE_POS_INVEN};
use crate::mining::{ore_row, plain_item, HAVE_MINE_SPEED, TABLE_ORE};
use crate::{CMainThread, ClientGateCommand};

/// `_object_id::m_byID` of the machine; its index is the slot of the owner.
pub const OBJ_ID_AUTOMINE: u8 = 11;
/// Places of the storage bag.
pub(crate) const MAX_AUTOMINE_SLOTS: usize = 40;
const TABLE_MACHINE: u8 = 33;
const STORAGE_PRICE_GOLD: u32 = 250;
/// Largest stack in the storage bag.
const MAX_STACK: u64 = 99;
/// `s_szAMPOreKind`: the third class of each ore.
const ORES: [&str; 5] = ["ioblu03", "iored03", "ioyel03", "iogre03", "iobla03"];
/// `AP_BatterySlot::is_private_item`.
const BATTERIES: [&str; 4] = ["itttt04", "itttt05", "itcsa01", "itcsa02"];
/// Second charm effect that makes digs faster; both are multiplied (`.c:312105`).
const HAVE_MINE_SPEED_2: usize = 37;
/// A machine needs this much more time than a player.
const SLOWER: f64 = 1.2;
const STATE_EVERY_MS: u64 = 60_000;
/// Place of the machine around its owner.
const PLACE_RANGE: u32 = 10;

/// `byActType`.
pub(crate) const TAKEN_BACK: u8 = 0;
const DESTROYED: u8 = 1;
pub(crate) const OWNER_LEFT: u8 = 2;

const STOP_NO_ROOM: u8 = 0;
const STOP_NO_BATTERY: u8 = 1;
const STOP_NO_ORE: u8 = 2;

/// `[14, 62]`.
mod code {
    pub const NOT_AT_VEIN: u8 = 1;
    /// Also while the player digs.
    pub const INSTALLED: u8 = 3;
    pub const NOT_INSTALLED: u8 = 4;
    pub const WRONG_ITEM: u8 = 5;
    pub const BAD_ORE: u8 = 9;
    pub const DIG_FAILED: u8 = 10;
    pub const CANNOT_INSTALL: u8 = 15;
    pub const WRONG_MACHINE: u8 = 18;
    pub const HAS_STORAGE: u8 = 19;
    pub const NO_STORAGE: u8 = 20;
    pub const BAG_FULL: u8 = 21;
    pub const WRONG_CHARACTER: u8 = 22;
    pub const NO_GOLD: u8 = 23;
    pub const BATTERY: u8 = 24;
    pub const NO_TICKET: u8 = 26;
    pub const NO_ORE_LEFT: u8 = 27;
    pub const PLAYED_TOO_LONG: u8 = 33;
}

#[derive(Debug, Clone, Default)]
pub struct PersonalMine {
    /// `m_bPersonalAmineInven`: the storage bag was bought.
    pub has_bag: bool,
    pub installed: bool,
    pub running: bool,
    pub serial: u32,
    pub item_serial: u16,
    pub item_index: u16,
    pub map: u16,
    pub layer: u16,
    pub pos: [f32; 3],
    pub row: UnmannedMinerRow,
    delay_ms: u64,
    delay_sec: u32,
    next_ms: u64,
    next_state_ms: u64,
    batteries: [Option<_STORAGE_LIST_db_con>; 2],
    in_use: Option<usize>,
    /// First row of the chosen ore.
    ore: u16,
    bag_open: bool,
    info_open: bool,
    changed: Vec<_personal_amine_change>,
}

impl PersonalMine {
    fn gauge(&self, at: usize) -> u32 {
        let battery = self.batteries.get(at).and_then(Option::as_ref);
        battery.map_or(0, |b| b.m_dwDur.min(u64::from(u32::MAX)) as u32)
    }

    fn total_gauge(&self) -> u32 {
        self.gauge(0).saturating_add(self.gauge(1))
    }

    /// Gives what the battery could not deliver.
    fn drain(&mut self, at: usize, used: u64) -> u64 {
        let Some(battery) = &mut self.batteries[at] else { return used };
        let left = used.saturating_sub(battery.m_dwDur);
        battery.m_dwDur = battery.m_dwDur.saturating_sub(used);
        if battery.m_dwDur == 0 {
            self.batteries[at] = None;
        }
        left
    }

    /// `sub_battery` (`.c:310332`): gives the slot of a battery that became empty.
    fn use_battery(&mut self, used: u32) -> Option<u8> {
        let at = self.in_use?;
        let rest = self.drain(at, u64::from(used));
        let empty = self.batteries[at].is_none();
        if !empty {
            return None;
        }
        self.in_use = Some(1 - at);
        if rest > 0 && self.drain(1 - at, rest) > 0 {
            self.in_use = None;
        }
        Some(at as u8)
    }

    fn extract(&mut self, at: usize) -> Option<_STORAGE_LIST_db_con> {
        let battery = self.batteries.get_mut(at)?.take()?;
        self.in_use = (self.gauge(1 - at) > 0).then_some(1 - at);
        Some(battery)
    }

    fn info(&self) -> RfFrame {
        _personal_amine_infoui_open_zocl {
            dwObjSerial: self.serial,
            dwBattery: [self.gauge(0), self.gauge(1)],
        }
        .encode()
    }
}

impl CMainThread {
    fn automine_error(slot: u16, code: u8, out: &mut Vec<ClientGateCommand>) {
        Self::send_to(out, slot, _personal_amine_errmsg_zocl { byErrCode: code }.encode());
    }

    pub(crate) fn personal_machine(&self, slot: u16) -> Option<&PersonalMine> {
        self.players.get(usize::from(slot)).map(|p| &p.m_APM).filter(|m| m.installed)
    }

    /// To everybody around the machine, the owner included, wherever it is.
    fn machine_report(&self, slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        let m = &self.players[usize::from(slot)].m_APM;
        let circle = self.circle_report_for_map_pos(m.map, m.layer, m.pos, Some(slot), frame.clone());
        out.extend(circle);
        Self::send_to(out, slot, frame);
    }

    fn machine_state(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        p.m_APM.next_state_ms += STATE_EVERY_MS;
        let frame = _personal_automine_current_state_zocl {
            wItemSerial: p.m_APM.item_serial,
            byFilledSlotCnt: p.filled_automine_slots(),
            dwBatteryGage: p.m_APM.total_gauge(),
        };
        Self::send_to(out, slot, frame.encode());
    }

    fn stop_machine(&mut self, slot: u16, why: u8, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        p.m_APM.running = false;
        let frame = _personal_automine_stop_zocl {
            dwObjSerial: p.m_APM.serial,
            dwOwnerSerial: p.m_dwAvatorSerial,
            byStopType: why,
            wItemSerial: p.m_APM.item_serial,
        };
        self.machine_report(slot, frame.encode(), out);
    }

    /// `[3, 55]` (`.c:103528`).
    pub(crate) fn automine_bag(&self, slot: u16) -> RfFrame {
        let p = &self.players[usize::from(slot)];
        let items = p.m_dbAutomine.m_pStorageList.iter().filter(|i| i.m_bLoad);
        _personal_automine_download_zocl {
            byHaveBag: u8::from(p.m_APM.has_bag),
            list: items
                .map(|i| _personal_automine_download_zocl_list {
                    byClientSlotIndex: i.m_byClientIndex,
                    byTblCode: i.m_byTableCode,
                    wItemTblIndex: i.m_wItemIndex,
                    byDur: i.m_dwDur.min(255) as u8,
                })
                .collect(),
        }
        .encode()
    }

    pub(crate) fn personal_automine_request(
        &mut self,
        slot: u16,
        minor: u8,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_bMapIn {
            return;
        }
        let result = match minor {
            42 => _personal_amine_make_storage_clzo::decode(body)
                .map_or(Ok(()), |req| self.make_automine_bag(slot, req.dwAvatorSerial, out)),
            44 => _personal_automine_install_clzo::decode(body)
                .map_or(Ok(()), |req| self.install_machine(slot, &req, out)),
            46 => _personal_automine_uninstall_clzo::decode(body).map_or(Ok(()), |req| {
                self.check_machine(slot, req.dwObjSerial)?;
                // An unknown item passes the check of the original (`.c:311940`).
                let p = &self.players[usize::from(slot)];
                let known = p.m_dbInven.GetPtrFromSerial(req.wItemSerial).is_some();
                if known && req.wItemSerial != p.m_APM.item_serial {
                    return Err(code::WRONG_ITEM);
                }
                self.remove_machine(slot, TAKEN_BACK, out);
                Ok(())
            }),
            48 => _personal_automine_selore_clzo::decode(body)
                .map_or(Ok(()), |req| self.select_machine_ore(slot, &req, out)),
            50 => _personal_automine_battery_insert_clzo::decode(body)
                .map_or(Ok(()), |req| self.insert_machine_battery(slot, &req, out)),
            52 => _personal_automine_battery_extract_clzo::decode(body)
                .map_or(Ok(()), |req| self.extract_machine_battery(slot, &req, out)),
            56 => _personal_automine_popore_clzo::decode(body)
                .map_or(Ok(()), |req| self.take_machine_ore(slot, &req, out)),
            61 => {
                if let Ok(req) = _personal_automine_ui_open_clzo::decode(body) {
                    self.players[usize::from(slot)].m_APM.bag_open = req.bIsOpen != 0;
                    self.send_changed_ore(slot, out);
                }
                Ok(())
            }
            63 => {
                if let Ok(req) = _personal_automine_ui_open_clzo::decode(body) {
                    let m = &mut self.players[usize::from(slot)].m_APM;
                    m.info_open = req.bIsOpen != 0;
                    Self::send_to(out, slot, m.info());
                }
                Ok(())
            }
            _ => Ok(()),
        };
        if let Err(code) = result {
            Self::automine_error(slot, code, out);
        }
    }

    fn check_machine(&self, slot: u16, serial: u32) -> Result<(), u8> {
        let m = self.personal_machine(slot).ok_or(code::NOT_INSTALLED)?;
        if m.serial == serial { Ok(()) } else { Err(code::WRONG_MACHINE) }
    }

    /// `make_storagebox` (`.c:311978`). The bag is saved with the character.
    fn make_automine_bag(
        &mut self,
        slot: u16,
        serial: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &mut self.players[usize::from(slot)];
        if p.m_APM.has_bag {
            return Err(code::HAS_STORAGE);
        }
        if p.m_Mining.m_bMining {
            return Err(code::INSTALLED);
        }
        if serial != p.m_dwAvatorSerial {
            return Err(code::WRONG_CHARACTER);
        }
        p.m_dwGold = p.m_dwGold.checked_sub(STORAGE_PRICE_GOLD).ok_or(code::NO_GOLD)?;
        p.m_APM.has_bag = true;
        let frame = _personal_amine_make_storage_zocl { dwAvatorSerial: serial, dwTotGold: p.m_dwGold };
        Self::send_to(out, slot, frame.encode());
        Ok(())
    }

    /// `install` (`.c:312040`) and `regist_to_map` (`.c:310369`).
    fn install_machine(
        &mut self,
        slot: u16,
        req: &_personal_automine_install_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let idx = usize::from(slot);
        if self.played_too_long(slot) {
            return Err(code::PLAYED_TOO_LONG);
        }
        let p = &self.players[idx];
        if !p.m_APM.has_bag {
            return Err(code::NO_STORAGE);
        }
        if p.m_APM.installed {
            return Err(code::INSTALLED);
        }
        if self.m_OreAmount.m_dwRemain == 0 {
            return Err(code::NO_ORE_LEFT);
        }
        let vein = usize::from(req.byMineDummyIndex);
        let map = self.maps.get(usize::from(p.m_wMapIndex)).ok_or(code::NOT_AT_VEIN)?;
        let quality = map.m_pResDummy.get(vein).ok_or(code::NOT_AT_VEIN)?.m_byQualityGrade;
        let sector = map.GetResDummySector(vein, p.m_fCurPos).ok_or(code::NOT_AT_VEIN)?;
        if quality != 2 && !self.may_mine(slot) {
            return Err(code::NO_TICKET);
        }
        let item = p.m_dbInven.GetPtrFromSerial(req.wItemSerial).ok_or(code::WRONG_ITEM)?;
        if item.m_byTableCode != TABLE_MACHINE || item.m_bLock {
            return Err(code::WRONG_ITEM);
        }
        let (item_serial, item_index) = (item.m_wSerial, item.m_wItemIndex);
        let row = self.data_tables.as_deref().and_then(|t| t.unmanned_miner_row(item_index));
        let row = row.ok_or(code::CANNOT_INSTALL)?;
        // Veins of the last kind pass the ticket check and are refused here (`.c:310404`).
        if quality == 2 || i32::from(p.m_byLevel) < row.m_nLevelLim {
            return Err(code::CANNOT_INSTALL);
        }
        let speed = p.m_EP.have(HAVE_MINE_SPEED) * p.m_EP.have(HAVE_MINE_SPEED_2);
        let speed = speed * self.play_time_rate(slot) as f32;
        let (map, layer, pos, level_owner) = (p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos, p.m_dwAvatorSerial);
        let random = self.m_CombatRng.next_u32();
        let base = self.maps[usize::from(map)].m_pResDummy[vein].GetDelay(sector, random);
        let room = self.room_rate(slot, |r| r.PremiumMiningSpeed, self.mine_speed_rate());
        let mut delay = (f64::from((base as f32 / room) as u32) * SLOWER) as u32;
        if speed > 1.0 {
            delay = (delay as f32 / speed) as u32;
        }
        let place = self.rand_pos_in_range(map, pos, PLACE_RANGE);
        self.m_dwNextMachineSerial = self.m_dwNextMachineSerial.wrapping_add(1);
        let serial = self.m_dwNextMachineSerial;
        let slower = self.play_time_slowdown(slot);
        let p = &mut self.players[idx];
        if let Some(at) = p.m_dbInven.find_by_serial(item_serial) {
            p.m_dbInven.m_pStorageList[at].m_bLock = true;
        }
        p.m_APM = PersonalMine {
            has_bag: true,
            installed: true,
            serial,
            item_serial,
            item_index,
            map,
            layer,
            pos: place,
            row,
            delay_ms: u64::from(delay * slower),
            delay_sec: delay / 1000,
            next_ms: u64::MAX,
            ..PersonalMine::default()
        };
        let frame = _personal_automine_install_zocl {
            dwObjSerial: serial,
            wObjIndex: slot,
            dwOwnerSerial: level_owner,
            wItemTblIndex: item_index,
            wItemSerial: item_serial,
            fPos: place,
            byFilledSlotCnt: p.filled_automine_slots(),
        };
        self.machine_report(slot, frame.encode(), out);
        Ok(())
    }

    /// `unregist_from_map` (`.c:310457`). A destroyed machine takes its batteries with it.
    pub(crate) fn remove_machine(&mut self, slot: u16, why: u8, out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if self.personal_machine(slot).is_none() {
            return;
        }
        let mut battery = Vec::new();
        for at in (0..2).filter(|_| why != DESTROYED) {
            let Some(item) = self.players[idx].m_APM.extract(at) else { continue };
            let p = &mut self.players[idx];
            let dur = item.m_dwDur as u32;
            if p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_none() {
                let race = p.race_index();
                let thrower = _CHRID { byID: OBJ_ID_PLAYER, wIndex: slot, dwSerial: p.m_dwAvatorSerial };
                let (map, layer, pos) = (p.m_APM.map, p.m_APM.layer, p.m_APM.pos);
                self.CreateItemBox_OnLayer(
                    item, Some(slot), None, thrower, race, 1, map, layer, pos, false, out,
                );
            } else if let Some(at) = p.Emb_AddInven(item) {
                let serial = p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial;
                battery.push(_personal_automine_battery { dwDur: dur, wSerial: serial });
            }
        }
        let p = &mut self.players[idx];
        let done = _personal_automine_uninstall_zocl {
            dwObjSerial: p.m_APM.serial,
            byActType: why,
            dwOwnerSerial: p.m_dwAvatorSerial,
            wItemSerial: p.m_APM.item_serial,
            battery,
        };
        Self::send_to(out, slot, done.encode());
        let gone = _personal_automine_uninstall_circle_zocl { dwObjSerial: p.m_APM.serial, byActType: why };
        self.machine_report(slot, gone.encode(), out);
        let p = &mut self.players[idx];
        if let Some(at) = p.m_dbInven.find_by_serial(p.m_APM.item_serial) {
            p.m_dbInven.m_pStorageList[at].m_bLock = false;
        }
        p.m_APM = PersonalMine { has_bag: p.m_APM.has_bag, ..PersonalMine::default() };
    }

    fn select_machine_ore(
        &mut self,
        slot: u16,
        req: &_personal_automine_selore_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        self.check_machine(slot, req.dwObjSerial)?;
        let ore = ORES
            .get(usize::from(req.bySelectOre))
            .and_then(|ore| self.data_tables.as_deref()?.item_index_by_code(TABLE_ORE, ore))
            .ok_or(code::BAD_ORE)?;
        self.players[usize::from(slot)].m_APM.ore = ore;
        let frame = _personal_automine_selore_zocl {
            dwObjSerial: req.dwObjSerial,
            bySelectOre: req.bySelectOre,
        };
        Self::send_to(out, slot, frame.encode());
        Ok(())
    }

    /// `.c:312245` and `.c:310220`: the machine works as soon as it has a battery.
    fn insert_machine_battery(
        &mut self,
        slot: u16,
        req: &_personal_automine_battery_insert_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        self.check_machine(slot, req.dwObjSerial)?;
        let now = self.now_ms();
        let tables = self.data_tables.clone().ok_or(code::BATTERY)?;
        let p = &mut self.players[usize::from(slot)];
        let place = usize::from(req.byInPos);
        if p.m_APM.batteries.get(place).is_none_or(Option::is_some) {
            return Err(code::BATTERY);
        }
        let at = p.m_dbInven.find_by_serial(req.wItemSerial).ok_or(code::BATTERY)?;
        let item = &p.m_dbInven.m_pStorageList[at];
        let fits = tables
            .item_code(item.m_byTableCode, item.m_wItemIndex)
            .is_some_and(|c| BATTERIES.iter().any(|b| c.eq_ignore_ascii_case(b)));
        if !fits || item.m_dwDur == 0 || item.m_bLock {
            return Err(code::BATTERY);
        }
        let item = p.Emb_DelStorage(STORAGE_POS_INVEN, at as u8).ok_or(code::BATTERY)?;
        let m = &mut p.m_APM;
        m.batteries[place] = Some(item);
        m.in_use = Some(place);
        if !std::mem::replace(&mut m.running, true) {
            m.next_ms = now + m.delay_ms;
        }
        let frame = _personal_automine_battery_insert_zocl {
            dwObjSerial: m.serial,
            dwOwnerSerial: p.m_dwAvatorSerial,
            wItemSerial: m.item_serial,
        };
        self.machine_state(slot, out);
        self.players[usize::from(slot)].m_APM.next_state_ms = now + STATE_EVERY_MS;
        self.machine_report(slot, frame.encode(), out);
        Ok(())
    }

    /// `.c:312298`.
    fn extract_machine_battery(
        &mut self,
        slot: u16,
        req: &_personal_automine_battery_extract_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        self.check_machine(slot, req.dwObjSerial)?;
        let p = &mut self.players[usize::from(slot)];
        let room = p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_some();
        let mut result = _personal_automine_battery_extract_zocl {
            dwObjSerial: req.dwObjSerial,
            byRetCode: 1,
            ..Default::default()
        };
        // The original loses the battery when the bag is full; here it stays in the machine.
        let battery = room.then(|| p.m_APM.extract(usize::from(req.byPos))).flatten();
        let Some(mut battery) = battery else {
            Self::send_to(out, slot, result.encode());
            return Ok(());
        };
        battery.m_byClientIndex = req.bySlotIdx;
        result.dwDur = battery.m_dwDur as u32;
        if let Some(at) = p.Emb_AddInven(battery) {
            result.wSerial = p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial;
            result.byRetCode = 0;
        }
        let empty = p.m_APM.total_gauge() == 0;
        self.machine_state(slot, out);
        Self::send_to(out, slot, result.encode());
        if empty {
            self.stop_machine(slot, STOP_NO_BATTERY, out);
        }
        Ok(())
    }

    /// `pop_ore` (`.c:312605`): the whole stack goes into the bag, whatever number was asked.
    fn take_machine_ore(
        &mut self,
        slot: u16,
        req: &_personal_automine_popore_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &mut self.players[usize::from(slot)];
        if p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_none() {
            return Err(code::BAG_FULL);
        }
        let Some(at) = p.m_dbAutomine.find_by_serial(req.wItemSerial) else { return Ok(()) };
        let Some(mut ore) = p.Emb_DelStorage(STORAGE_POS_AUTOMINE, at as u8) else { return Ok(()) };
        ore.m_byClientIndex = req.byStorageIndex_R;
        p.Emb_AddInven(ore);
        let frame = _personal_automine_popore_zocl { wItemSerial: req.wItemSerial, byNum: req.byNum };
        Self::send_to(out, slot, frame.encode());
        if p.m_APM.installed {
            // A machine that stopped because the bag was full goes on.
            p.m_APM.running |= p.m_APM.total_gauge() > 0;
            self.machine_state(slot, out);
        }
        Ok(())
    }

    /// `[14, 55]`.
    fn send_changed_ore(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let m = &mut self.players[usize::from(slot)].m_APM;
        if m.changed.is_empty() {
            return;
        }
        let frame = _personal_amine_mineore_zocl {
            dwObjSerial: m.serial,
            m_byUseBattery: m.in_use.map_or(u8::MAX, |at| at as u8),
            dwBattery: m.total_gauge(),
            change: std::mem::take(&mut m.changed),
        };
        Self::send_to(out, slot, frame.encode());
    }

    /// `AutominePersonal::Loop` (`.c:310906`).
    pub(crate) fn tick_personal_machines(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let running: Vec<u16> = (0u16..)
            .zip(&self.players)
            .filter(|(_, p)| p.m_APM.running && p.m_bMapIn)
            .map(|(slot, _)| slot)
            .collect();
        for slot in running {
            if self.m_OreAmount.m_dwRemain == 0 {
                self.stop_machine(slot, STOP_NO_ORE, out);
                continue;
            }
            let m = &mut self.players[usize::from(slot)].m_APM;
            if now <= m.next_ms {
                continue;
            }
            if m.total_gauge() == 0 {
                // The original still digs once here (`.c:310970`), for nothing.
                self.stop_machine(slot, STOP_NO_BATTERY, out);
                continue;
            }
            m.next_ms = now + m.delay_ms;
            if let Some(empty) = m.use_battery(m.delay_sec) {
                let gone = _personal_automine_delbattery_zocl { dwObjSerial: m.serial, bySlot: empty };
                Self::send_to(out, slot, gone.encode());
            }
            if m.info_open {
                Self::send_to(out, slot, m.info());
            }
            if !self.machine_digs(slot, out) {
                Self::automine_error(slot, code::DIG_FAILED, out);
                self.stop_machine(slot, STOP_NO_ROOM, out);
            }
            let m = &self.players[usize::from(slot)].m_APM;
            let (open, report) = (m.bag_open, now >= m.next_state_ms);
            if open {
                self.send_changed_ore(slot, out);
            }
            if report {
                self.machine_state(slot, out);
            }
        }
    }

    /// `do_automine` (`.c:310668`): one ore of the chosen class or of the next two.
    fn machine_digs(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return false };
        let golden = self.dig_golden_ore();
        let random = self.m_CombatRng.next_range_u32(3) as u16;
        let ore = golden.unwrap_or_else(|| self.players[idx].m_APM.ore.saturating_add(random));
        let Some(level) = ore_row(&tables, ore).map(|o| o.level) else { return false };
        let p = &mut self.players[idx];
        let same = |i: &_STORAGE_LIST_db_con| {
            i.m_bLoad && i.m_byTableCode == TABLE_ORE && i.m_wItemIndex == ore && i.m_dwDur < MAX_STACK
        };
        let list = &p.m_dbAutomine.m_pStorageList;
        let (at, new) = match list.iter().position(same) {
            Some(at) => (at, false),
            None => match p.m_dbAutomine.GetIndexEmptyCon(MAX_AUTOMINE_SLOTS) {
                Some(at) => (usize::from(at), true),
                None => return false,
            },
        };
        if new {
            let mut item = plain_item(TABLE_ORE, ore, 1);
            item.m_wSerial = p.GetNewItemSerial();
            (item.m_byStorageIndex, item.m_byClientIndex) = (at as u8, at as u8);
            p.m_dbAutomine.m_pStorageList[at] = item;
        } else {
            p.m_dbAutomine.m_pStorageList[at].m_dwDur += 1;
        }
        let item = &p.m_dbAutomine.m_pStorageList[at];
        let change = _personal_amine_change {
            wItemIndex: ore,
            dwDur: item.m_dwDur as u32,
            wItemSerial: item.m_wSerial,
        };
        match p.m_APM.changed.iter_mut().find(|c| c.wItemSerial == change.wItemSerial) {
            Some(old) => *old = change,
            None => p.m_APM.changed.push(change),
        }
        if new {
            self.machine_state(slot, out);
        }
        self.economy_ore(slot, level, 1, false);
        self.m_OreAmount.m_dwRemain = self.m_OreAmount.m_dwRemain.saturating_sub(1);
        if let Some(ore) = golden {
            self.golden_ore_dug(ore);
            let item = plain_item(TABLE_ORE, ore, 1);
            self.tell_golden_box(slot, crate::event_points::BOX_MINED, &item, out);
        }
        true
    }

    /// HP of the machine: the durability of its item.
    pub(crate) fn machine_hp(&self, slot: u16) -> u32 {
        let p = &self.players[usize::from(slot)];
        let item = p.m_dbInven.GetPtrFromSerial(p.m_APM.item_serial);
        item.map_or(0, |i| i.m_dwDur.min(u64::from(u32::MAX)) as u32)
    }

    /// `AutominePersonal::SetDamage` (`.c:310632`).
    pub(crate) fn machine_set_damage(&mut self, slot: u16, damage: i32, out: &mut Vec<ClientGateCommand>) {
        if self.personal_machine(slot).is_none() {
            return;
        }
        let p = &mut self.players[usize::from(slot)];
        let serial = p.m_APM.item_serial;
        let Some(at) = p.m_dbInven.find_by_serial(serial) else { return };
        if damage > 1 {
            let item = &mut p.m_dbInven.m_pStorageList[at];
            item.m_dwDur = item.m_dwDur.saturating_sub(damage as u64);
            let left = item.m_dwDur;
            if left == 0 {
                p.Emb_DelStorage(STORAGE_POS_INVEN, at as u8);
                let gone = _delete_storage_inform_zocl { byStorageCode: STORAGE_POS_INVEN, wSerial: serial };
                Self::send_to(out, slot, gone.encode());
                self.remove_machine(slot, DESTROYED, out);
                return;
            }
            Self::send_adjust_amount(slot, serial, left, out);
        }
        let m = &self.players[usize::from(slot)].m_APM;
        let max = u64::from(m.row.m_nMaxHP.max(1) as u32);
        let rate = (u64::from(self.machine_hp(slot)) * 10_000 / max).min(10_000) as u16;
        let hp = _personal_automine_alter_dur_zocl { dwObjSerial: m.serial, wHPRate: rate };
        self.machine_report(slot, hp.encode(), out);
        Self::send_to(out, slot, _personal_automine_attacked_zocl { wItemSerial: serial }.encode());
    }

    /// `[14, 59]` for a player that enters a map (`.c:311159`).
    pub(crate) fn send_machines_to(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let me = &self.players[usize::from(slot)];
        for (index, p) in (0u16..).zip(&self.players) {
            let m = &p.m_APM;
            if !m.installed || (m.map, m.layer) != (me.m_wMapIndex, me.m_wMapLayer) {
                continue;
            }
            let frame = _personal_amine_fixpos_zocl {
                dwObjSerial: m.serial,
                wObjIndex: index,
                fFixPos: m.pos,
                byAct: u8::from(m.running),
                wItemTblIndex: m.item_index,
                wItemSerial: m.item_serial,
                dwOwnerSeiral: p.m_dwAvatorSerial,
            };
            Self::send_to(out, slot, frame.encode());
        }
    }

    /// Machines in the area of the Holy Keeper go back to their owners when it can be attacked
    /// (`UnAllRegisterPerAutoMine`, `.c:265195`).
    pub(crate) fn clear_machines_at_keeper(&mut self, out: &mut Vec<ClientGateCommand>) {
        let map = self.m_HolySys.m_wMapIndex;
        let slots: Vec<u16> = (0u16..)
            .zip(&self.players)
            .filter(|(_, p)| p.m_APM.installed && p.m_APM.map == map && self.in_keeper_area(p.m_APM.pos))
            .map(|(slot, _)| slot)
            .collect();
        for slot in slots {
            self.remove_machine(slot, TAKEN_BACK, out);
        }
    }
}

impl crate::CPlayer {
    fn filled_automine_slots(&self) -> u8 {
        self.m_dbAutomine.m_pStorageList.iter().filter(|i| i.m_bLoad).count() as u8
    }
}
