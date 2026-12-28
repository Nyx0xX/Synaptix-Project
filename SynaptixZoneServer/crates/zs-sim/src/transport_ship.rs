//! The ship between the base of each race and Platform 01.
//!
//! Native: `CTransportShip` (`.c:256783-257720`), `CWorldSchedule` (`.c:446100-446500`),
//! `pc_MovePortal` (`.c:95822-95905`) and `pc_TransShipRenewTicketRequest` (`.c:96784`).
//! `schedule.dat` decides when the ship lands and leaves; each race has its own layer of the map.
//!
//! One difference: when the server starts during a row of the war in `schedule.dat`, the
//! original leaves the ship at the base until the next row; here the last row of the ship counts.

use zs_data::holy_tables::ShipTime;
use zs_protocol::ship_wire::*;

use crate::guild_battle::recall_result;
use crate::inventory::STORAGE_POS_INVEN;
use crate::{CMainThread, ClientGateCommand};

const SHIP_MAP: &str = "Transport01";
const PLATFORM_MAP: &str = "Platform01";
const TABLE_TICKET: u8 = 28;
/// `__mgr_ticket::init` (`.c:257684`).
const TICKETS: u32 = 100;
/// `m_nStore_trade` of the ticket sellers.
const TRADE_TICKETS: i32 = 18;
/// `byMapInMode` of who is put somewhere by the server.
const MAP_OUT_KICK: u8 = 1;
const MAP_IN_RECALL: u8 = 4;

/// Errors of `pc_MovePortal`.
pub(crate) const SAILING: u8 = 9;
pub(crate) const OTHER_PORT: u8 = 11;
pub(crate) const NO_SHIP_TICKET: u8 = 12;
pub(crate) const WRONG_LEVEL: u8 = 14;
pub(crate) const WRONG_PORTAL: u8 = 5;

/// `CTransportShip` of one race.
#[derive(Debug, Clone)]
pub struct TransportShip {
    pub anchored: bool,
    /// 0 is the base of the race and 1 the platform: where it lies or goes to.
    pub direct: u8,
    pub hurry: bool,
    hurry_at: Option<u64>,
    since_ms: u64,
    /// Slot and character of who came aboard since the last landing, and of who was there before.
    pub new_members: Vec<(u16, u32)>,
    pub old_members: Vec<(u16, u32)>,
    /// Who left the game at sea comes back aboard.
    pub logged_off: Vec<u32>,
    pub tickets: [u32; 2],
    refill: [bool; 2],
    told: [u32; 2],
}

impl Default for TransportShip {
    fn default() -> Self {
        Self {
            anchored: true,
            direct: 0,
            hurry: false,
            hurry_at: None,
            since_ms: 0,
            new_members: Vec::new(),
            old_members: Vec::new(),
            logged_off: Vec::new(),
            tickets: [TICKETS; 2],
            refill: [false; 2],
            told: [TICKETS; 2],
        }
    }
}

impl TransportShip {
    /// Where the next ride goes to (`GetCurRideShipThisTicket`, `.c:257481`).
    fn next_port(&self) -> u8 {
        if self.anchored { u8::from(self.direct == 0) } else { self.direct }
    }

    fn forget(&mut self, who: (u16, u32)) {
        self.new_members.retain(|m| *m != who);
        self.old_members.retain(|m| *m != who);
    }
}

#[derive(Debug, Clone, Default)]
pub struct ShipLine {
    pub ships: [TransportShip; 3],
    times: Vec<ShipTime>,
    row: Option<usize>,
    /// Minutes that a GM has moved the clock of the ships.
    ahead: u32,
    map: Option<u16>,
    /// Base of each race.
    bases: [Option<u16>; 3],
    platform: Option<u16>,
}

/// What a ticket needs: races, levels and the port it goes to.
struct Ticket {
    civil: Vec<u8>,
    level: i32,
    max_level: i32,
    map: String,
}

impl CMainThread {
    /// `CMapOperation::Init` (`.c:176672`).
    pub fn load_ships(&mut self) {
        let find = |code: &str| {
            self.maps.iter().position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(code)).map(|i| i as u16)
        };
        let line = ShipLine {
            times: self.data_tables.as_deref().map(|t| t.ship_times.clone()).unwrap_or_default(),
            map: find(SHIP_MAP),
            platform: find(PLATFORM_MAP),
            bases: std::array::from_fn(|race| {
                zs_world::CMapOperation::GetStartMap(&self.maps, race as u8).map(|(i, _)| i)
            }),
            ..Default::default()
        };
        self.m_ShipLine = line;
    }

    fn ticket(&self, index: u16) -> Option<Ticket> {
        let row = self
            .data_tables
            .as_deref()?
            .m_tblItemData
            .get(usize::from(TABLE_TICKET))?
            .GetRecord(usize::from(index))?;
        let text = |at: usize| {
            let raw = row.get(at..at + 64)?;
            Some(raw.split(|b| *b == 0).next().unwrap_or_default().to_vec())
        };
        let number = |at: usize| Some(i32::from_le_bytes(row.get(at..at + 4)?.try_into().ok()?));
        Some(Ticket {
            civil: text(212)?,
            level: number(276)?,
            max_level: number(280)?,
            map: String::from_utf8_lossy(&text(284)?).into_owned(),
        })
    }

    pub(crate) fn is_ship(&self, map: u16) -> bool {
        self.m_ShipLine.map == Some(map)
    }

    fn port(&self, race: u8, direct: u8) -> Option<u16> {
        if direct == 0 { *self.m_ShipLine.bases.get(usize::from(race))? } else { self.m_ShipLine.platform }
    }

    fn port_code(&self, race: u8, direct: u8) -> Option<&str> {
        let map = self.maps.get(usize::from(self.port(race, direct)?))?;
        Some(&map.m_pMapSet.m_strCode)
    }

    /// `GetCurRideShipThisTicket` (`.c:257481`).
    fn is_ticket_for_ride(&self, race: u8, index: u16) -> bool {
        let next = self.m_ShipLine.ships[usize::from(race)].next_port();
        self.ticket(index).is_some_and(|t| {
            t.civil.get(2 * usize::from(race)) == Some(&b'1')
                && self.port_code(race, next).is_some_and(|code| code == t.map)
        })
    }

    /// Levels of the first ticket of the race to that port (`GetRideLimLevel`, `.c:257513`).
    fn may_ride(&self, slot: u16) -> bool {
        let p = &self.players[usize::from(slot)];
        let race = p.race_index();
        let next = self.m_ShipLine.ships[usize::from(race)].next_port();
        let Some(code) = self.port_code(race, next) else { return false };
        let ticket = (0..u16::MAX).map_while(|i| self.ticket(i)).find(|t| {
            t.civil.get(2 * usize::from(race)).is_some_and(|c| *c != b'0') && t.map == code
        });
        let level = i32::from(p.m_byLevel);
        ticket.is_some_and(|t| level >= t.level && (t.max_level == -1 || level <= t.max_level))
    }

    fn ride_ticket(&self, slot: u16) -> Option<(u8, u16)> {
        let p = &self.players[usize::from(slot)];
        let item = p.m_dbInven.m_pStorageList.iter().take(p.active_inven_capacity()).find(|i| {
            i.m_bLoad
                && i.m_byTableCode == TABLE_TICKET
                && self.is_ticket_for_ride(p.race_index(), i.m_wItemIndex)
        })?;
        Some((item.m_byStorageIndex, item.m_wSerial))
    }

    /// The part of `pc_MovePortal` about the ship (`.c:95822-95895`). Gives the layer.
    pub(crate) fn ship_portal(&self, slot: u16, target: u16, portal: u8) -> Result<u16, u8> {
        let p = &self.players[usize::from(slot)];
        let race = p.race_index();
        let Some(ship) = self.m_ShipLine.ships.get(usize::from(race)) else { return Ok(0) };
        let port = self.port(race, ship.direct);
        if self.is_ship(target) {
            if !ship.anchored {
                return Err(SAILING);
            }
            if port != Some(p.m_wMapIndex) {
                return Err(OTHER_PORT);
            }
            if !self.may_ride(slot) {
                return Err(WRONG_LEVEL);
            }
            self.ride_ticket(slot).ok_or(NO_SHIP_TICKET)?;
            return Ok(u16::from(race));
        }
        if self.is_ship(p.m_wMapIndex) {
            if !ship.anchored {
                return Err(SAILING);
            }
            if port != Some(target) {
                return Err(OTHER_PORT);
            }
            if portal != 3 * ship.direct + race {
                return Err(WRONG_PORTAL);
            }
        }
        Ok(0)
    }

    fn ship_state(&self, race: usize, at_login: bool) -> _trans_ship_state_inform_zocl {
        let ship = &self.m_ShipLine.ships[race];
        let passed = self.now_ms().saturating_sub(ship.since_ms) as u32;
        _trans_ship_state_inform_zocl {
            bAnchor: u8::from(ship.anchored),
            bHurry: u8::from(ship.hurry),
            byDirect: ship.direct,
            dwPassSec: if at_login { passed } else { 0 },
        }
    }

    /// `AlterState` (`.c:256883`).
    fn alter_ship(&mut self, race: usize, time: ShipTime, passed_min: u32, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let ship = &mut self.m_ShipLine.ships[race];
        ship.anchored = time.anchor;
        ship.direct = time.direct;
        ship.since_ms = now;
        ship.hurry = false;
        ship.hurry_at = None;
        if time.anchor {
            ship.old_members = std::mem::take(&mut ship.new_members);
            ship.logged_off.clear();
            match time.hurry_minutes.checked_sub(passed_min).filter(|left| *left > 0) {
                Some(left) => ship.hurry_at = Some(now + u64::from(left) * 60_000),
                None => ship.hurry = true,
            }
        } else {
            ship.refill[usize::from(time.direct & 1)] = true;
            self.kick_old_riders(race, u8::from(time.direct == 0), out);
            for who in self.m_ShipLine.ships[race].new_members.clone() {
                if self.rides(who) {
                    self.take_ticket(who.0, out);
                } else {
                    self.m_ShipLine.ships[race].new_members.retain(|m| *m != who);
                }
            }
            self.m_ShipLine.ships[race].old_members.clear();
        }
        self.broadcast_race(race as u8, self.ship_state(race, false).encode(), out);
    }

    fn rides(&self, (slot, serial): (u16, u32)) -> bool {
        let p = &self.players[usize::from(slot)];
        p.m_bLoad && p.m_dwAvatorSerial == serial && self.is_ship(p.m_wMapIndex)
    }

    /// `KickOldMember` (`.c:257021`): who did not renew the ticket goes ashore.
    fn kick_old_riders(&mut self, race: usize, port: u8, out: &mut Vec<ClientGateCommand>) {
        for who in std::mem::take(&mut self.m_ShipLine.ships[race].old_members) {
            if self.rides(who) {
                Self::send_to(out, who.0, _trans_ship_kick_inform_zocl { sDum: 0 }.encode());
                self.put_ashore(who.0, port, out);
            }
        }
    }

    /// Where the exit of the ship to this port leads (`GetOutPortalIndex`, `.c:257507`).
    fn shore(&mut self, race: u8, port: u8) -> Option<(u16, [f32; 3])> {
        let ship = self.maps.get(usize::from(self.m_ShipLine.map?))?;
        let rec = &ship.m_pPortal.get(usize::from(3 * port + race))?.record;
        let (map, portal) = (rec.m_strLinkMapCode.trim().to_string(), rec.m_strLinkPortalCode.clone());
        let map = self.maps.iter().position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(&map))? as u16;
        Some((map, self.random_portal_pos(map, Some(&portal))?))
    }

    /// `CheckTicket_Kick` (`.c:257096`).
    fn put_ashore(&mut self, slot: u16, port: u8, out: &mut Vec<ClientGateCommand>) {
        let race = self.players[usize::from(slot)].race_index();
        if let Some((map, pos)) = self.shore(race, port) {
            self.change_map(slot, map, 0, pos, MAP_OUT_KICK, out);
            Self::send_to(out, slot, recall_result(map, pos, MAP_IN_RECALL));
        }
    }

    /// `Ticketting` (`.c:257136`). Who pays is saved at the port the ship goes to.
    fn take_ticket(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let race = self.players[idx].race_index();
        let direct = self.m_ShipLine.ships[usize::from(race)].direct;
        let ticket = self.ride_ticket(slot);
        let taken = ticket
            .and_then(|(at, _)| self.players[idx].Emb_DelStorage(STORAGE_POS_INVEN, at));
        let check = _trans_ship_ticket_pass_inform_zocl {
            bPass: u8::from(taken.is_some()),
            wTicketSerial: taken.as_ref().map_or(u16::MAX, |t| t.m_wSerial),
        };
        Self::send_to(out, slot, check.encode());
        if taken.is_none() {
            self.put_ashore(slot, u8::from(direct == 0), out);
        } else if let Some(shore) = self.shore(race, direct) {
            self.players[idx].m_SavedPlace = Some(shore);
        }
    }

    fn rider(&self, slot: u16) -> (usize, (u16, u32)) {
        let p = &self.players[usize::from(slot)];
        (usize::from(p.race_index()).min(2), (slot, p.m_dwAvatorSerial))
    }

    /// `EnterMember` (`.c:257229`), when the player appears on the ship.
    pub(crate) fn ship_entered(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.is_ship(self.players[usize::from(slot)].m_wMapIndex) {
            return;
        }
        let (race, who) = self.rider(slot);
        if !self.m_ShipLine.ships[race].anchored {
            self.take_ticket(slot, out);
        }
        let ship = &mut self.m_ShipLine.ships[race];
        ship.forget(who);
        ship.new_members.push(who);
    }

    /// `ExitMember` (`.c:257273`).
    pub(crate) fn ship_left(&mut self, slot: u16, log_off: bool) {
        if !self.is_ship(self.players[usize::from(slot)].m_wMapIndex) {
            return;
        }
        let (race, who) = self.rider(slot);
        let ship = &mut self.m_ShipLine.ships[race];
        if log_off && !ship.anchored && ship.new_members.contains(&who) {
            ship.logged_off.push(who.1);
        }
        ship.forget(who);
    }

    /// `CPlayer::Load` (`.c:49838`): who left at sea is put back aboard.
    pub(crate) fn board_again(&mut self, slot: u16) {
        let (race, who) = self.rider(slot);
        let Some(map) = self.m_ShipLine.map else { return };
        if !self.m_ShipLine.ships[race].logged_off.contains(&who.1) {
            return;
        }
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let ship = &self.maps[usize::from(map)];
        let Some(pos) = ship.m_pStartDummy.first().map(|d| ship.rand_pos_in(d, a, b)) else { return };
        let p = &mut self.players[usize::from(slot)];
        p.m_SavedPlace = Some((p.m_wMapIndex, p.m_fCurPos));
        (p.m_wMapIndex, p.m_wMapLayer) = (map, race as u16);
        (p.m_fCurPos, p.m_fOldPos, p.m_fTarPos) = (pos, pos, pos);
    }

    /// `CPlayer::CreateComplete` (`.c:50353`).
    pub(crate) fn ship_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let (race, who) = self.rider(slot);
        Self::send_to(out, slot, self.ship_state(race, true).encode());
        if self.is_ship(self.players[usize::from(slot)].m_wMapIndex) {
            let ship = &mut self.m_ShipLine.ships[race];
            ship.logged_off.retain(|s| *s != who.1);
            ship.forget(who);
            ship.new_members.push(who);
        }
    }

    /// `[33, 5]` -> `[33, 6]` (`.c:96784`).
    pub(crate) fn pc_TransShipRenewTicketRequest(
        &mut self,
        slot: u16,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _trans_ship_renew_ticket_request_clzo::decode(body) else { return };
        let p = &self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        let (race, who) = self.rider(slot);
        let ship = &self.m_ShipLine.ships[race];
        let ticket = p.m_dbInven.GetPtrFromSerial(req.wTicketItemSerial);
        let byErrCode = if !self.is_ship(p.m_wMapIndex)
            || !ship.old_members.contains(&who)
            || !ship.anchored
        {
            1
        } else if !self.may_ride(slot) {
            WRONG_LEVEL
        } else {
            let good = ticket.is_some_and(|t| {
                t.m_byTableCode == TABLE_TICKET && self.is_ticket_for_ride(race as u8, t.m_wItemIndex)
            });
            u8::from(!good)
        };
        if byErrCode == 0 {
            let ship = &mut self.m_ShipLine.ships[race];
            ship.forget(who);
            ship.new_members.push(who);
        }
        Self::send_to(out, slot, _trans_ship_renew_ticket_result_zocl { byErrCode }.encode());
    }

    /// The tickets of one purchase (`.c:113082-113100`): the race of the ticket and how many the
    /// ship has left for that port.
    pub(crate) fn can_buy_tickets(&self, slot: u16, tickets: &[u16]) -> bool {
        let p = &self.players[usize::from(slot)];
        let race = p.race_index();
        let mut wanted = [0u32; 2];
        tickets.iter().all(|&index| {
            let Some(ticket) = self.ticket(index) else { return false };
            let port = (0..2u8).find(|&d| self.port_code(race, d) == Some(&ticket.map));
            let Some(port) = port.map(usize::from) else { return false };
            wanted[port] += 1;
            ticket.civil.get(usize::from(p.m_byRaceCode)) == Some(&b'1')
                && self.m_ShipLine.ships[usize::from(race)].tickets[port] >= wanted[port]
        })
    }

    pub(crate) fn ticket_bought(&mut self, slot: u16, table: u8, index: u16) {
        let race = self.players[usize::from(slot)].race_index();
        let Some(ticket) = (table == TABLE_TICKET).then(|| self.ticket(index)).flatten() else { return };
        if let Some(port) = (0..2u8).find(|&d| self.port_code(race, d) == Some(&ticket.map)) {
            let left = &mut self.m_ShipLine.ships[usize::from(race)].tickets[usize::from(port)];
            *left = left.saturating_sub(1);
        }
    }

    /// `[33, 4]` of an NPC that sells tickets (`.c:141168`), after its `[4, 12]`.
    pub(crate) fn tickets_of_npc(&self, npc: &crate::store_and_trunk::CMerchant) -> Option<zs_protocol::frame::RfFrame> {
        let store = self.m_Stores.iter().find(|s| s.m_dwStoreIndex == npc.m_dwStoreIndex)?;
        let ship = self.m_ShipLine.ships.get(usize::from(store.m_byNpcRaceCode))?;
        (store.m_nStoreTrade == TRADE_TICKETS).then(|| {
            _trans_ship_ticket_inform_zocl {
                dwNpcSerial: npc.m_dwSerial,
                byToBase: 0,
                wBaseTickets: ship.tickets[0] as u16,
                byToPlatform: 1,
                wPlatformTickets: ship.tickets[1] as u16,
            }
            .encode()
        })
    }

    fn tell_ticket_numbers(&mut self, out: &mut Vec<ClientGateCommand>) {
        let changed: [bool; 3] = std::array::from_fn(|race| {
            let ship = &mut self.m_ShipLine.ships[race];
            std::mem::replace(&mut ship.told, ship.tickets) != ship.tickets
        });
        if changed == [false; 3] {
            return;
        }
        for npc in self.m_Npcs.iter().filter(|n| n.m_bLive) {
            let race = self
                .m_Stores
                .iter()
                .find(|s| s.m_dwStoreIndex == npc.m_dwStoreIndex)
                .map_or(usize::MAX, |s| usize::from(s.m_byNpcRaceCode));
            let Some(frame) = changed.get(race).filter(|c| **c).and_then(|_| self.tickets_of_npc(npc)) else {
                continue;
            };
            let Some(map) = self.maps.get(usize::from(npc.m_wMapIndex)) else { continue };
            let Some((x, y, _)) = map.GetSectorIndex(npc.m_fCurPos[0], npc.m_fCurPos[2]) else { continue };
            for near in map.gather_aoi_players(x, y).iter_slots() {
                if usize::from(self.players[usize::from(near)].race_index()) == race {
                    Self::send_to(out, near, frame.clone());
                }
            }
        }
    }

    /// `CWorldSchedule::CheckSch` and `CTransportShip::Loop`, once per second.
    pub(crate) fn tick_ships(&mut self, minute_of_day: u32, out: &mut Vec<ClientGateCommand>) {
        if self.m_ShipLine.map.is_none() || self.m_ShipLine.times.is_empty() {
            return;
        }
        let minute = (minute_of_day + self.m_ShipLine.ahead) % 1_440;
        let times = &self.m_ShipLine.times;
        let row = times.iter().rposition(|t| u32::from(t.minute) <= minute).unwrap_or(times.len() - 1);
        if self.m_ShipLine.row.replace(row) != Some(row) {
            let time = times[row];
            let passed = (minute + 1_440 - u32::from(time.minute)) % 1_440;
            for race in 0..3 {
                self.alter_ship(race, time, passed, out);
            }
        }
        let now = self.now_ms();
        for race in 0..3 {
            let ship = &mut self.m_ShipLine.ships[race];
            for port in 0..2 {
                if std::mem::take(&mut ship.refill[port]) {
                    ship.tickets[port] = TICKETS;
                }
            }
            if ship.hurry_at.is_some_and(|at| now >= at) {
                (ship.hurry, ship.hurry_at) = (true, None);
                let port = ship.direct;
                self.broadcast_race(race as u8, self.ship_state(race, false).encode(), out);
                self.kick_old_riders(race, port, out);
            }
        }
        self.tell_ticket_numbers(out);
    }

    /// `%ship step`, `%ship ride` and `%ship out <0|1>`. Native: `mgr_pass_sch_one_step`,
    /// `mgr_free_ride_ship` and `mgr_recall_..` (`.c:91870-91960`). A step moves only the ships,
    /// not the war, which has its own commands.
    pub(crate) fn gm_ship(&mut self, slot: u16, args: &[&str], out: &mut Vec<ClientGateCommand>) -> bool {
        let race = self.players[usize::from(slot)].race_index();
        match args {
            ["step"] => {
                let line = &self.m_ShipLine;
                let Some(row) = line.row else { return false };
                let next = line.times[(row + 1) % line.times.len()].minute;
                let here = u32::from(LocalMinutes::now()) + line.ahead;
                self.m_ShipLine.ahead += (u32::from(next) + 1_440 - here % 1_440) % 1_440;
                self.m_ShipLine.ahead %= 1_440;
                true
            }
            ["ride"] => {
                let Some(map) = self.m_ShipLine.map else { return false };
                let ship = &self.maps[usize::from(map)];
                let Some(pos) = ship.m_pStartDummy.first().map(|d| d.m_fCenterPos) else { return false };
                self.change_map(slot, map, u16::from(race), pos, MAP_IN_RECALL, out);
                Self::send_to(out, slot, recall_result(map, pos, MAP_IN_RECALL));
                true
            }
            ["out", port @ ("0" | "1")] => {
                self.put_ashore(slot, u8::from(*port == "1"), out);
                true
            }
            _ => false,
        }
    }
}

struct LocalMinutes;

impl LocalMinutes {
    fn now() -> u16 {
        (crate::clock::LocalTime::at(zs_db::current_unix_u32()).second_of_day() / 60) as u16
    }
}
