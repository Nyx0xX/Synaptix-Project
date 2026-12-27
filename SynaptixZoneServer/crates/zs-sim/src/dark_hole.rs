//! Milestone S5 World & Special Routes:
//! - Force & Animus Inventory Swap (`[13, 2..=5]`)
//! - Patriarch Punishment (`[13, 115]` / `[13, 116]`)
//! - Move To Own Stone Map (`[25, 24]` / `[25, 25]`)
//! - Race Vote System (`[26, 1..=2]`, `[26, 5..=6]`)
//! - Siege Mode Transform & Release (`[28, 1..=2]`, `[28, 4..=5]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::frame::RfFrame;
use zs_protocol::world_special_wire::{
    _release_siege_mode_result_zocl,
    _storage_inven_change_request_clzo, _storage_inven_change_result_zocl,
    _transform_siege_mode_request_clzo,
    _transform_siege_mode_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::animus::exchange;
use crate::effect_param::have;
use crate::inventory::{
    MAX_FORCE_SLOTS, STORAGE_POS_FORCE, STORAGE_POS_INVEN, _STORAGE_LIST_db_con,
};
use crate::{CMainThread, ClientGateCommand};

impl CMainThread {
    // ========================================================================
    // Force & Animus Inventory Swap ([13, 2..=5])
    // ========================================================================

    /// Native: `CPlayer::pc_ForceInvenChange` (`.c:117075`, `[13, 2]` -> `[13, 3]`): moves a force
    /// between the bag and the force window.
    pub fn pc_ForceInvenChangeRequest(
        &mut self,
        slot: u16,
        req: &_storage_inven_change_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bLoad
            || self.players[idx].m_DTrade.m_bTrading
            || !matches!(req.byStorageCode, STORAGE_POS_INVEN | STORAGE_POS_FORCE)
        {
            return;
        }
        let code = self.swap_force(slot, req).err().unwrap_or(0);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _storage_inven_change_result_zocl { byErrCode: code }.encode(3),
        });
    }

    fn swap_force(&mut self, slot: u16, req: &_storage_inven_change_request_clzo) -> Result<(), u8> {
        const FORCE_TABLE: u8 = 15;
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(0xFFu8)?;
        let sealed_map = self
            .maps
            .get(usize::from(self.players[idx].m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nMapType == 1);
        let p = &mut self.players[idx];
        let from_bag = req.byStorageCode == STORAGE_POS_INVEN;
        let bag_size = p.active_inven_capacity();
        let (src, dst, dst_size) = if from_bag {
            (&mut p.m_dbInven, &mut p.m_dbForce, MAX_FORCE_SLOTS)
        } else {
            (&mut p.m_dbForce, &mut p.m_dbInven, bag_size)
        };
        let at = src.find_by_serial(req.wItemSerial).ok_or(1u8)?;
        let item = &src.m_pStorageList[at];
        if item.m_byTableCode != FORCE_TABLE {
            return Err(1);
        }
        if item.m_bLock {
            return Err(11);
        }
        if sealed_map {
            return Err(12);
        }
        let effect = |index: u16| tables.resolve_force_effect_index_from_item(index);
        if req.wReplaceSerial != u16::MAX {
            let other = dst.GetPtrFromSerial(req.wReplaceSerial).ok_or(2u8)?;
            if other.m_byTableCode != FORCE_TABLE {
                return Err(2);
            }
            if other.m_bLock {
                return Err(11);
            }
            if effect(other.m_wItemIndex) != effect(item.m_wItemIndex) {
                return Err(3);
            }
            // The original always undoes a swap of two force items (`.c:117212`).
            return Err(0xFF);
        }
        let to = usize::from(dst.GetIndexEmptyCon(dst_size).ok_or(5u8)?);
        let learned = |i: &_STORAGE_LIST_db_con| {
            i.m_bLoad && effect(i.m_wItemIndex) == effect(item.m_wItemIndex)
        };
        if from_bag && dst.m_pStorageList.iter().any(learned) {
            return Err(4);
        }
        exchange(&mut src.m_pStorageList[at], &mut dst.m_pStorageList[to]);
        Ok(())
    }

    // ========================================================================
    // Siege Mode ([28, 1..=2], [28, 4..=5])
    // ========================================================================

    /// Native: `CPlayer::pc_TransformSiegeModeRequest` (`.c:112664`, `[28, 1]` -> `[28, 2]`).
    pub fn pc_TransformSiegeModeRequest(
        &mut self,
        slot: u16,
        req: &_transform_siege_mode_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bLive {
            return;
        }
        let code = self.siege_kit_error(idx, req.wItemSerial);
        if code == 0 {
            self.set_siege(slot, Some(req.wItemSerial), gate_out);
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _transform_siege_mode_result_zocl { byRetCode: code }.encode(),
        });
        if code == 0 {
            let p = &self.players[idx];
            let kit = p.m_dbInven.GetPtrFromSerial(req.wItemSerial).map_or(0, |i| i.m_wItemIndex);
            let mut body = p.m_dwAvatorSerial.to_le_bytes().to_vec();
            body.extend(p.m_dbEquip.m_pStorageList[6].m_wItemIndex.to_le_bytes());
            body.push(kit as u8);
            body.extend(p.m_wEquipVer.to_le_bytes());
            self.show_siege(slot, 3, body, gate_out);
        }
    }

    /// `[28, 3]` and `[28, 6]`: the players around see the kit open and close (`.c:108960-109011`).
    fn show_siege(&self, slot: u16, sub: u8, body: Vec<u8>, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(p.m_wMapIndex, p.m_fCurPos, Some(slot)),
            except_slot: Some(slot),
            frame: RfFrame::new(28, sub, body),
        });
    }

    fn siege_kit_error(&self, idx: usize, serial: u16) -> u8 {
        let p = &self.players[idx];
        let Some(tables) = self.data_tables.as_deref() else { return 1 };
        let kit = p.m_dbInven.GetPtrFromSerial(serial).filter(|i| i.m_byTableCode == 27);
        let Some((kit, row)) = kit.and_then(|k| Some((k, tables.siege_kit_row(k.m_wItemIndex)?)))
        else {
            return 1;
        };
        if p.m_bSiegeMode {
            return 3;
        }
        if kit.m_dwDur == 0 {
            return 4;
        }
        let weapon = &p.m_dbEquip.m_pStorageList[6];
        let Some(weapon) = tables.weapon_row(weapon.m_wItemIndex).filter(|_| weapon.m_bLoad) else {
            return 5;
        };
        let civil = tables.get_item_proto(kit.m_byTableCode, kit.m_wItemIndex);
        if weapon.m_nType != row.m_nUsableTyoe || weapon.m_nSubType != row.m_nSubType {
            6
        } else if civil.is_some_and(|c| !c.allows_race_sex(p.m_byRaceCode)) {
            7
        } else if !p.is_effectable_equip(tables, kit, p.m_EP.have(have::EQUIP_LEVEL)) {
            8
        } else if p.is_riding() {
            9
        } else if kit.m_bLock {
            10
        } else {
            0
        }
    }

    /// Native: `CPlayer::SetSiege` (`.c:112790`): the kit stays in the bag, locked, and gives its
    /// bonuses while it is open.
    fn set_siege(&mut self, slot: u16, kit: Option<u16>, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let p = &mut self.players[usize::from(slot)];
        let serial = kit.unwrap_or(p.m_wSiegeKitSerial);
        if let Some(item) = p.m_dbInven.GetPtrFromSerialMut(serial) {
            item.m_bLock = kit.is_some();
        }
        p.m_bSiegeMode = kit.is_some();
        p.m_wSiegeKitSerial = kit.unwrap_or(0);
        p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1).max(1);
        p.m_u64SiegeActingUntilMs = now + 2000;
        self.refresh_vitals_after_equip_change(slot, gate_out);
        self.stop_player(slot, gate_out);
    }

    /// The kit is still opening or closing (`m_bIsSiegeActing`).
    pub(crate) fn siege_acting(&self, slot: u16) -> bool {
        self.now_ms() < self.players[usize::from(slot)].m_u64SiegeActingUntilMs
    }

    /// Closes an open kit (`SetSiege(NULL)`), for example at death.
    pub(crate) fn leave_siege_mode(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if self.players[usize::from(slot)].m_bSiegeMode {
            self.set_siege(slot, None, gate_out);
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _release_siege_mode_result_zocl { byRetCode: 0 }.encode(),
            });
            let p = &self.players[usize::from(slot)];
            let mut body = p.m_dwAvatorSerial.to_le_bytes().to_vec();
            body.extend(p.m_wEquipVer.to_le_bytes());
            self.show_siege(slot, 6, body, gate_out);
        }
    }

    /// Native: `CPlayer::pc_ReleaseSiegeModeRequest` (`.c:112764`, `[28, 4]` -> `[28, 5]`).
    pub fn pc_ReleaseSiegeModeRequest(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        if self.players[idx].m_bSiegeMode {
            self.leave_siege_mode(slot, gate_out);
        } else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _release_siege_mode_result_zocl { byRetCode: 11 }.encode(),
            });
        }
    }
}
