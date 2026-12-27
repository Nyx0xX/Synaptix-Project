//! The nuclear bombs of the council (`CNuclearBombMgr`, `CNuclearBomb`, `.c:141427-142880`).
//!
//! Patriarch, first elected and first appointed member may each have one bomb in the air. They
//! need the control stick of `Initialize/NuclearBomb.ini` in the hand and a bomb item in the bag,
//! and it only works on the war map `resources`.

#![allow(non_snake_case)]

use zs_protocol::chipwar_wire::{
    _enable_nuclear_control_request_clzo, _nuclear_bomb_drop_result_zocl,
    _nuclear_bomb_explosion_result_zocl, _nuclear_bomb_position_inform_zocl,
    _nuclear_explosion_success_zocl, _nuclear_find_rader_result_zocl, _nuclear_result_code_zocl,
    _select_nuclear_pos_request_clzo,
};
use zs_protocol::council_wire::{nuclear_master_died, nuclear_position, nuclear_state};
use zs_protocol::frame::RfFrame;

use crate::battle::{dist_3d, Unit, OBJ_ID_PLAYER};
use crate::{CMainThread, ClientGateCommand};

const WAR_MAP: &str = "resources";
const TABLE_TRAP: u8 = 26;
const TABLE_WEAPON: u8 = 6;
const EQUIP_WEAPON: usize = 6;
const OBJ_ID_BOMB: u8 = 8;
/// `[NuclearBomb]` of the shipped `NuclearBomb.ini`.
const STICK_CODE: &str = "iwnew00";
const WARNING_MS: u64 = 10_000;
const DROP_POS_INFORM_MS: u64 = 6_000;
const SHOW_MS: u64 = 4_000;
const HITS_PER_LOOP: usize = 30;
const MAX_VICTIMS: usize = 300;
const MAX_SHAKEN: usize = 400;
const GESTURE_CALL: u8 = 14;

mod code {
    pub const READY: u8 = 0;
    pub const LAUNCHED: u8 = 2;
    pub const NOT_ALLOWED: u8 = 5;
    pub const IN_USE: u8 = 6;
    pub const NO_STICK: u8 = 7;
    pub const WRONG_MAP: u8 = 9;
    pub const HIDDEN: u8 = 10;
    pub const NO_ITEM: u8 = 11;
    pub const DEAD: u8 = 12;
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Default)]
pub enum BombState {
    #[default]
    Flying,
    Warned,
    PlaceKnown,
    Shown,
    Exploded,
}

/// A bomb in the air or burning.
#[derive(Debug, Clone, Default)]
pub struct CNuclearBomb {
    pub m_wMaster: u16,
    pub m_dwMasterSerial: u32,
    pub m_wMapIndex: u16,
    pub m_fDropPos: [f32; 3],
    pub m_byBombState: BombState,
    pub m_wItemIndex: u16,
    m_dwStartTime: u64,
    m_dwDurTime: u64,
    m_dwDelayTime: u64,
    m_fRadius: f32,
    m_nDamage: i32,
    m_bMasterGone: bool,
    /// Slot and serial of everybody who is still to be hit.
    m_DamList: Vec<(u16, u32)>,
}

#[derive(Debug, Clone, Default)]
pub struct CNuclearBombMgr {
    /// By race and user class.
    pub m_Missile: [[Option<CNuclearBomb>; 3]; 3],
    /// Bag serial and item of the bomb that a member took the control for.
    m_Control: [[Option<(u16, u16)>; 3]; 3],
}

impl CMainThread {
    fn is_war_map(&self, map: u16) -> bool {
        self.maps.get(usize::from(map)).is_some_and(|m| m.m_pMapSet.m_strCode == WAR_MAP)
    }

    /// `CNuclearBombMgr::GetBossType`: seats 0, 1 and 5.
    fn bomb_class(&self, slot: u16) -> Option<u8> {
        match self.boss_type(&self.players[usize::from(slot)])? {
            0 => Some(0),
            1 => Some(1),
            5 => Some(2),
            _ => None,
        }
    }

    fn bomb_send(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    fn bomb_result(slot: u16, byRetCode: u8, out: &mut Vec<ClientGateCommand>) {
        Self::bomb_send(slot, _nuclear_result_code_zocl { byRetCode }.encode(), out);
    }

    /// `[60, 1]` -> `[60, 0]` (`.c:141700`).
    pub fn Request_EnableNuclearControl(
        &mut self,
        slot: u16,
        req: &_enable_nuclear_control_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if self.players[usize::from(slot)].m_bMapIn {
            let result = self.take_bomb_control(slot, req.wNuclearSerial);
            Self::bomb_result(slot, result.err().unwrap_or(code::READY), out);
        }
    }

    fn take_bomb_control(&mut self, slot: u16, item_serial: u16) -> Result<(), u8> {
        let class = usize::from(self.bomb_class(slot).ok_or(code::NOT_ALLOWED)?);
        let p = &self.players[usize::from(slot)];
        let race = usize::from(p.race_index());
        if !self.is_war_map(p.m_wMapIndex) {
            return Err(code::WRONG_MAP);
        }
        let weapon = p.m_dbEquip.m_pStorageList.get(EQUIP_WEAPON).filter(|i| i.m_bLoad);
        let stick = weapon.zip(self.data_tables.as_deref()).is_some_and(|(w, t)| {
            t.item_code(TABLE_WEAPON, w.m_wItemIndex).is_some_and(|c| c == STICK_CODE)
        });
        if !stick {
            return Err(code::NO_STICK);
        }
        if self.m_NuclearMgr.m_Missile[race][class].is_some() {
            return Err(code::IN_USE);
        }
        if self.is_hidden(slot, true) {
            return Err(code::HIDDEN);
        }
        // The original takes any item of the bag and reads its row in the trap table.
        let bomb = p.m_dbInven.GetPtrFromSerial(item_serial);
        let bomb = bomb.filter(|i| i.m_byTableCode == TABLE_TRAP).ok_or(code::NO_ITEM)?;
        self.m_NuclearMgr.m_Control[race][class] = Some((item_serial, bomb.m_wItemIndex));
        Ok(())
    }

    /// `[60, 2]` -> `[60, 0]`, and `[60, 3]` / `[60, 4]` to the own race (`.c:141770`).
    pub fn Request_SelectDropPosition(
        &mut self,
        slot: u16,
        req: &_select_nuclear_pos_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let result = self.launch_bomb(slot, req.zPos, out);
        Self::bomb_result(slot, result.err().unwrap_or(code::LAUNCHED), out);
        if result.is_ok() {
            let p = &self.players[usize::from(slot)];
            let mut body = p.m_dwAvatorSerial.to_le_bytes().to_vec();
            body.push(GESTURE_CALL);
            let frame = RfFrame::new(13, 23, body);
            out.extend(self.circle_report_for_map_pos(p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos, None, frame));
        }
    }

    fn launch_bomb(
        &mut self,
        slot: u16,
        to: [f32; 3],
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || !p.m_bLive {
            return Err(code::DEAD);
        }
        if !self.is_war_map(p.m_wMapIndex) {
            return Err(code::WRONG_MAP);
        }
        let (race, map) = (p.race_index(), p.m_wMapIndex);
        let class = self.bomb_class(slot).ok_or(code::NO_ITEM)?;
        let place = (usize::from(race), usize::from(class));
        let control = self.m_NuclearMgr.m_Control[place.0][place.1];
        let (serial, index) = control.ok_or(code::NO_ITEM)?;
        if self.m_NuclearMgr.m_Missile[place.0][place.1].is_some()
            || !to.iter().all(|v| v.is_finite())
        {
            return Err(code::NO_ITEM);
        }
        let at = p.m_dbInven.m_pStorageList.iter().position(|i| {
            i.m_bLoad && i.m_wSerial == serial && i.m_byTableCode == TABLE_TRAP
        });
        let at = at.ok_or(code::NO_ITEM)? as u8;
        let tables = self.data_tables.clone().ok_or(code::NO_ITEM)?;
        let table = tables.m_tblItemData.get(usize::from(TABLE_TRAP));
        let row = table.and_then(|t| t.GetRecord(usize::from(index)));
        let row = row.filter(|r| r.len() >= 396).ok_or(code::NO_ITEM)?;
        let word = |o: usize| [row[o], row[o + 1], row[o + 2], row[o + 3]];
        let seconds = |o: usize| u64::from(u32::from_le_bytes(word(o))) * 1000;
        let bomb = CNuclearBomb {
            m_wMaster: slot,
            m_dwMasterSerial: p.m_dwAvatorSerial,
            m_wMapIndex: map,
            m_fDropPos: [to[0], p.m_fCurPos[1], to[2]],
            m_wItemIndex: index,
            m_dwStartTime: self.now_ms(),
            m_dwDurTime: seconds(348),
            m_dwDelayTime: seconds(356),
            m_fRadius: f32::from_le_bytes(word(364)),
            m_nDamage: i32::from_le_bytes(word(392)),
            ..Default::default()
        };
        let master = bomb.m_dwMasterSerial;
        self.m_NuclearMgr.m_Missile[place.0][place.1] = Some(bomb);
        self.m_NuclearMgr.m_Control[place.0][place.1] = None;

        let found = _nuclear_find_rader_result_zocl { byRaceCode: race, byUseClass: class };
        for other in self.on_war_map(true) {
            if self.players[usize::from(other)].race_index() != race {
                continue;
            }
            Self::bomb_send(other, found.encode(), out);
            let leads_guild = self.players[usize::from(other)].m_byGuildMasterGrade > 0;
            if self.bomb_class(other).is_some() || leads_guild {
                Self::bomb_send(other, nuclear_position(master, to, class), out);
            }
        }
        self.spend_from_bag(slot, at, 1, out);
        Ok(())
    }

    /// Everybody on the war map, without the dead ones when asked for.
    fn on_war_map(&self, living: bool) -> Vec<u16> {
        self.players
            .iter()
            .filter(|p| p.m_bMapIn && (!living || p.m_bLive) && self.is_war_map(p.m_wMapIndex))
            .map(|p| p.m_wSlotIndex)
            .collect()
    }

    /// Native: `CNuclearBombMgr::Loop` with `CNuclearBomb::Loop` (`.c:142000-142110`).
    pub fn tick_nuclear_bombs(&mut self, out: &mut Vec<ClientGateCommand>) {
        for race in 0..3u8 {
            for class in 0..3u8 {
                let place = &mut self.m_NuclearMgr.m_Missile[usize::from(race)][usize::from(class)];
                let Some(mut bomb) = place.take() else { continue };
                if self.move_bomb(&mut bomb, race, class, out) {
                    self.m_NuclearMgr.m_Missile[usize::from(race)][usize::from(class)] = Some(bomb);
                }
            }
        }
    }

    /// `false` when the bomb is gone.
    fn move_bomb(
        &mut self,
        bomb: &mut CNuclearBomb,
        race: u8,
        class: u8,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let age = self.now_ms().saturating_sub(bomb.m_dwStartTime);
        let before = |ms: u64| age >= bomb.m_dwDurTime.saturating_sub(ms);
        let (byRaceCode, byUseClass) = (race, class);
        if !bomb.m_bMasterGone && bomb.m_byBombState > BombState::Flying {
            let p = &self.players[usize::from(bomb.m_wMaster)];
            if p.m_dwAvatorSerial != bomb.m_dwMasterSerial || !p.m_bLive {
                bomb.m_bMasterGone = true;
                for slot in self.on_war_map(false) {
                    Self::bomb_send(slot, nuclear_master_died(race, class), out);
                }
            }
        }
        match bomb.m_byBombState {
            BombState::Flying if before(WARNING_MS) => {
                bomb.m_byBombState = BombState::Warned;
                let frame = _nuclear_find_rader_result_zocl { byRaceCode, byUseClass }.encode();
                for slot in self.on_war_map(false) {
                    if self.players[usize::from(slot)].race_index() != race {
                        Self::bomb_send(slot, frame.clone(), out);
                    }
                }
            }
            BombState::Warned if before(DROP_POS_INFORM_MS) => {
                bomb.m_byBombState = BombState::PlaceKnown;
                let zPos = bomb.m_fDropPos;
                let frame = _nuclear_bomb_position_inform_zocl { byRaceCode, byUseClass, zPos };
                for slot in self.on_war_map(true) {
                    Self::bomb_send(slot, frame.encode(), out);
                }
            }
            BombState::PlaceKnown if before(SHOW_MS) => {
                bomb.m_byBombState = BombState::Shown;
                let frame = _nuclear_bomb_drop_result_zocl {
                    byRaceCode,
                    byItemTableCode: TABLE_TRAP,
                    wItemRecIndex: bomb.m_wItemIndex,
                    byUseClass,
                }
                .encode();
                out.extend(self.circle_report_for_map_pos(
                    bomb.m_wMapIndex,
                    0,
                    bomb.m_fDropPos,
                    None,
                    frame,
                ));
            }
            BombState::Shown if before(0) => {
                bomb.m_byBombState = BombState::Exploded;
                let near = |u: &Unit, r: f32| dist_3d(u.pos, bomb.m_fDropPos) <= r + u.width / 2.0;
                let shake = _nuclear_bomb_explosion_result_zocl { byRaceCode, byUseClass }.encode();
                let boom = _nuclear_explosion_success_zocl { byRaceCode, byUseClass }.encode();
                let all: Vec<Unit> = (0..self.players.len() as u16)
                    .filter_map(|s| self.player_unit(s, true))
                    .filter(|u| u.map == bomb.m_wMapIndex && self.can_be_attacked(u, true))
                    .filter(|u| !self.in_town(u))
                    .collect();
                for u in all.iter().filter(|u| near(u, bomb.m_fRadius + 100.0)).take(MAX_SHAKEN) {
                    Self::bomb_send(u.index, shake.clone(), out);
                }
                for slot in self.on_war_map(true) {
                    Self::bomb_send(slot, boom.clone(), out);
                }
                bomb.m_DamList = all
                    .iter()
                    .filter(|u| u.race != race && self.players[usize::from(u.index)].m_bLive)
                    .filter(|u| near(u, bomb.m_fRadius))
                    .take(MAX_VICTIMS)
                    .map(|u| (u.index, u.serial))
                    .collect();
            }
            BombState::Exploded => {
                self.burn(bomb, race, out);
                return age < bomb.m_dwDelayTime;
            }
            _ => {}
        }
        true
    }

    fn burn(&mut self, bomb: &mut CNuclearBomb, race: u8, out: &mut Vec<ClientGateCommand>) {
        let count = bomb.m_DamList.len().min(HITS_PER_LOOP);
        // The kill counts for the player who called the bomb, as long as that one is here.
        let master = &self.players[usize::from(bomb.m_wMaster)];
        let owner = (master.m_bMapIn && master.m_dwAvatorSerial == bomb.m_dwMasterSerial)
            .then_some(bomb.m_wMaster);
        let att = Unit {
            id: OBJ_ID_BOMB,
            index: 0,
            serial: bomb.m_dwMasterSerial,
            race,
            map: bomb.m_wMapIndex,
            layer: 0,
            pos: bomb.m_fDropPos,
            old_pos: bomb.m_fDropPos,
            width: 0.0,
            level: i32::from(master.m_byLevel),
            attack_dp: 0,
            hp: 1,
            max_hp: 1,
            owner,
        };
        for (slot, serial) in bomb.m_DamList.drain(..count) {
            if self.unit(OBJ_ID_PLAYER, slot).is_some_and(|u| u.serial == serial) {
                self.player_set_damage(slot, bomb.m_nDamage, Some(&att), 0, out);
            }
        }
    }

    /// `[60, 10]` for a player who enters the war map (`.c:141640`).
    pub(crate) fn send_bombs_in_the_air(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.is_war_map(self.players[usize::from(slot)].m_wMapIndex) {
            return;
        }
        let mut list = Vec::new();
        for (race, row) in self.m_NuclearMgr.m_Missile.iter().enumerate() {
            for (class, bomb) in row.iter().enumerate() {
                if let Some(b) = bomb.as_ref().filter(|b| b.m_byBombState < BombState::Exploded) {
                    list.push((race as u8, class as u8, b.m_fDropPos));
                }
            }
        }
        if !list.is_empty() {
            Self::bomb_send(slot, nuclear_state(&list), out);
        }
    }
}
