//! The mount slot of SynaptixGuard (`Hooks.cpp`, `Detour_pc_EquipPart` / `Detour_pc_OffPart`): a
//! sixteenth window slot for a mount item of table 7, beside the cloak. Worn it gives nothing;
//! while the Ride Mount skill runs it gives its effects and its booster speed.

use zs_data::GameDataTables;
use zs_db::MOUNT_SLOT_INDEX;
use zs_protocol::item_wire::{_equip_part_result_zocl, _off_part_result_zocl};
use zs_protocol::mount_wire::_mount_state_zocl;

use crate::battle::OBJ_ID_PLAYER;
use crate::combat::SF_CONT_CODE_ASSIST;
use crate::inventory::{
    _STORAGE_LIST_db_con, CLOAK_PART, STORAGE_POS_EQUIP, STORAGE_POS_INVEN,
};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `Skill.dat` row 48, code `AF1F2`.
pub const RIDE_MOUNT_SKILL_INDEX: u16 = 48;

/// Where a quick slot link finds the mount: storage 1, slot 15 (Guard link key `0x410F`).
pub(crate) const MOUNT_LINK_POSITION: u16 = (STORAGE_POS_EQUIP as u16) << 8 | MOUNT_SLOT_INDEX as u16;

pub(crate) fn is_ride_effect(effect_code: u8, effect_index: u16) -> bool {
    effect_code == 0 && effect_index == RIDE_MOUNT_SKILL_INDEX
}

impl CPlayer {
    /// Index of the running Ride Mount effect in the buff list.
    pub fn ride_effect_slot(&self) -> Option<usize> {
        self.m_SFCont[SF_CONT_CODE_ASSIST]
            .iter()
            .position(|e| e.m_bExist && is_ride_effect(e.m_byEffectCode, e.m_wEffectIndex))
    }

    pub(crate) fn wear_mount(&mut self, mut item: _STORAGE_LIST_db_con) {
        item.m_bLoad = true;
        item.m_byStorageIndex = MOUNT_SLOT_INDEX;
        item.m_byClientIndex = MOUNT_SLOT_INDEX;
        self.m_Mount = Some(item);
    }

    /// A server without the mount slot puts a mount where the cloak goes. It moves to the mount
    /// slot, or to the bag when that slot is taken. With a full bag it stays.
    pub(crate) fn repair_mount_in_cloak_slot(&mut self, tables: &GameDataTables) {
        let cloak = &self.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)];
        if !cloak.m_bLoad || !tables.is_mount_item(cloak.m_byTableCode, cloak.m_wItemIndex) {
            return;
        }
        let taken = self.m_Mount.is_some();
        if taken && self.m_dbInven.GetIndexEmptyCon(self.active_inven_capacity()).is_none() {
            return;
        }
        let Some(item) = self.Emb_DelStorage(STORAGE_POS_EQUIP, CLOAK_PART) else {
            return;
        };
        if taken {
            self.Emb_AddInven(item);
        } else {
            self.wear_mount(item);
        }
    }

    /// `[250, 16]` for this player.
    fn mount_state(&self, slot: u16) -> _mount_state_zocl {
        let mut state = _mount_state_zocl {
            dwCharacterSerial: self.m_dwAvatorSerial,
            wZoneIndex: slot,
            ..Default::default()
        };
        if let Some(m) = &self.m_Mount {
            state.bEquipped = true;
            state.byTableCode = m.m_byTableCode;
            state.wItemIndex = m.m_wItemIndex;
            state.wItemSerial = m.m_wSerial;
            state.u64Durability = m.m_dwDur;
            state.dwUptInfo = m.m_dwLv;
            state.byCsMethod = m.m_byCsMethod;
            state.dwT = m.m_dwT;
        }
        state
    }
}

impl CMainThread {
    /// Sent at login to a player with a mount, and when a timed mount ran out. A client without
    /// the mount slot never gets it otherwise.
    pub(crate) fn send_mount_state(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let frame = self.players[usize::from(slot)].mount_state(slot).encode();
        out.push(Self::frame_for_slot(slot, frame));
    }

    /// Ends a ride, if one runs.
    pub(crate) fn dismount(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let ride = self.players.get(usize::from(slot)).and_then(CPlayer::ride_effect_slot);
        if let Some(at) = ride {
            self.remove_effect(OBJ_ID_PLAYER, slot, SF_CONT_CODE_ASSIST, at, false, out);
        }
    }

    /// `[7, 9]` with a mount item. A worn mount goes back to the bag.
    pub(crate) fn equip_mount(
        &mut self,
        slot: u16,
        item: &_STORAGE_LIST_db_con,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let allowed = self.may_equip(slot, item);
        let worn = self.players[usize::from(slot)].m_Mount.as_ref();
        let byErrCode = if item.m_bLock || worn.is_some_and(|m| m.m_bLock) {
            10
        } else if !allowed {
            2
        } else {
            0
        };
        if byErrCode == 0 {
            self.dismount(slot, out);
            let p = &mut self.players[usize::from(slot)];
            if let Some(new) = p.Emb_DelStorage(STORAGE_POS_INVEN, item.m_byStorageIndex) {
                // The place just freed takes the old mount.
                if let Some(old) = p.m_Mount.take() {
                    p.Emb_AddInven(old);
                }
                p.wear_mount(new);
            }
        }
        out.push(Self::frame_for_slot(slot, _equip_part_result_zocl { byErrCode }.encode()));
    }

    /// `[7, 13]` with the serial of the worn mount.
    pub(crate) fn off_mount(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let Some(mount) = &p.m_Mount else { return };
        let byErrCode = if mount.m_bLock {
            11
        } else if p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_none() {
            5
        } else {
            0
        };
        if byErrCode == 0 {
            self.dismount(slot, out);
            let p = &mut self.players[usize::from(slot)];
            if let Some(item) = p.m_Mount.take() {
                p.Emb_AddInven(item);
            }
        }
        out.push(Self::frame_for_slot(slot, _off_part_result_zocl { byErrCode }.encode()));
    }
}

#[cfg(test)]
mod tests {
    use zs_protocol::combat_wire::{_CHRID, _class_skill_request_clzo};
    use zs_protocol::item_wire::_STORAGE_POS_INDIV;
    use zs_protocol::WireMode;

    use super::*;
    use crate::effect_param::plus;
    use crate::inventory::{INVALID_ITEM_SERIAL, STORAGE_POS_EMBELLISH};
    use crate::test_support::{bodies, fighter, flat_world, live_tables};

    /// `ivevb01`, a Bellato mount of `MountItem.dat` with booster speed 12.
    const MOUNT: u16 = 2509;

    fn item(table: u8, index: u16, serial: u16) -> _STORAGE_LIST_db_con {
        _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_wSerial: serial,
            m_dwDur: 1,
            ..Default::default()
        }
    }

    fn pos(storage: u8, serial: u16) -> _STORAGE_POS_INDIV {
        _STORAGE_POS_INDIV { byStorageCode: storage, wItemSerial: serial, byNum: 1 }
    }

    /// A Bellato player with a cloak on and a mount in the bag, or `None` without `RF_Bin`.
    fn rider() -> Option<CMainThread> {
        let mut sim = flat_world(WireMode::Vanilla415, Some(live_tables()?));
        fighter(&mut sim, 0, 0, 1000, [0.0; 3]);
        let p = &mut sim.players[0];
        p.m_byBagNum = 1;
        p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)] =
            _STORAGE_LIST_db_con { m_byStorageIndex: CLOAK_PART, ..item(7, 0, 11) };
        p.Emb_AddInven(item(7, MOUNT, 12));
        Some(sim)
    }

    fn fill_bag(p: &mut CPlayer) {
        let mut serial = 100;
        while p.Emb_AddInven(item(18, 0, serial)).is_some() {
            serial += 1;
        }
    }

    fn worn(sim: &CMainThread) -> Option<(u16, u16)> {
        sim.players[0].m_Mount.as_ref().map(|m| (m.m_wItemIndex, m.m_wSerial))
    }

    fn cloak(sim: &CMainThread) -> (bool, u16) {
        let c = &sim.players[0].m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)];
        (c.m_bLoad, c.m_wSerial)
    }

    #[test]
    fn mounts_are_told_from_cloaks() {
        let Some(tables) = live_tables() else { return };
        assert!(tables.is_mount_item(7, MOUNT));
        assert!(tables.is_mount_item(7, 2040), "the `ikev` cloaks count as mounts");
        assert!(!tables.is_mount_item(7, 0));
        assert!(!tables.is_mount_item(6, MOUNT));
    }

    #[test]
    fn a_mount_goes_beside_the_cloak_and_back() {
        let Some(mut sim) = rider() else { return };
        let mut out = Vec::new();
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut out);
        assert_eq!(bodies(&out, 0, (7, 10)), [vec![0]]);
        assert_eq!(worn(&sim), Some((MOUNT, 12)));
        assert_eq!(cloak(&sim), (true, 11));
        assert!(!sim.players[0].m_dbInven.contains_serial(12));
        assert!(bodies(&out, 0, (250, 16)).is_empty());

        out.clear();
        sim.pc_OffPart(0, pos(STORAGE_POS_EMBELLISH, 12), &mut out);
        assert_eq!(bodies(&out, 0, (7, 14)), [vec![0]]);
        assert_eq!(worn(&sim), None);
        assert!(sim.players[0].m_dbInven.contains_serial(12));
        assert_eq!(cloak(&sim), (true, 11));
    }

    #[test]
    fn a_full_bag_allows_a_swap_and_no_unequip() {
        let Some(mut sim) = rider() else { return };
        let mut out = Vec::new();
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut out);
        sim.players[0].Emb_AddInven(item(7, MOUNT + 1, 13));
        fill_bag(&mut sim.players[0]);

        out.clear();
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 13), &mut out);
        assert_eq!(bodies(&out, 0, (7, 10)), [vec![0]]);
        assert_eq!(worn(&sim), Some((MOUNT + 1, 13)));
        assert!(sim.players[0].m_dbInven.contains_serial(12));

        out.clear();
        sim.pc_OffPart(0, pos(STORAGE_POS_EQUIP, 13), &mut out);
        assert_eq!(bodies(&out, 0, (7, 14)), [vec![5]]);
        assert_eq!(worn(&sim), Some((MOUNT + 1, 13)));
    }

    #[test]
    fn a_locked_mount_stays() {
        let Some(mut sim) = rider() else { return };
        let mut out = Vec::new();
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut out);
        sim.players[0].m_Mount.as_mut().map(|m| m.m_bLock = true).unwrap_or_default();
        out.clear();
        sim.pc_OffPart(0, pos(STORAGE_POS_EQUIP, 12), &mut out);
        assert_eq!(bodies(&out, 0, (7, 14)), [vec![11]]);
        assert_eq!(worn(&sim), Some((MOUNT, 12)));
    }

    #[test]
    fn the_mount_and_its_quick_slot_survive_a_relog() {
        let Some(mut sim) = rider() else { return };
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut Vec::new());
        let p = &mut sim.players[0];
        p.m_wLinkBoard[0] = crate::link_board::link_key(crate::link_board::LINK_CODE_ITEM, 0);
        p.m_wQLink[0] = 12;
        let rec = p.to_character_record(1, "test");
        assert_eq!(rec.link_board[0], 0x410F);
        let saved = rec.mount.as_ref().map(|m| (m.table_code, m.item_index));
        assert_eq!(saved, Some((7, MOUNT)));
        assert!(rec.items.iter().all(|i| i.item_index != MOUNT));

        let tables = sim.data_tables.clone();
        sim.players[1].Load(&rec, tables.as_deref(), &sim.maps);
        let p = &sim.players[1];
        let Some(mount) = &p.m_Mount else { panic!("no mount after the relog") };
        assert_eq!(mount.m_wItemIndex, MOUNT);
        assert_ne!(mount.m_wSerial, INVALID_ITEM_SERIAL);
        assert!(!p.m_dbEquip.contains_serial(mount.m_wSerial));
        assert!(!p.m_dbInven.contains_serial(mount.m_wSerial));
        assert_eq!(p.m_wQLink[0], mount.m_wSerial);
        let linked = crate::link_board::link_key(crate::link_board::LINK_CODE_ITEM, mount.m_wSerial);
        assert_eq!(p.link_board_for_client()[0], linked);
        assert!(p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)].m_bLoad);
    }

    #[test]
    fn a_mount_in_the_cloak_slot_moves_to_its_own_slot() {
        let Some(mut sim) = rider() else { return };
        let p = &mut sim.players[0];
        p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)] =
            _STORAGE_LIST_db_con { m_byStorageIndex: CLOAK_PART, ..item(7, MOUNT + 1, 11) };
        let rec = p.to_character_record(1, "test");
        let tables = sim.data_tables.clone();
        sim.players[1].Load(&rec, tables.as_deref(), &sim.maps);
        let p = &sim.players[1];
        assert_eq!(p.m_Mount.as_ref().map(|m| m.m_wItemIndex), Some(MOUNT + 1));
        assert!(!p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)].m_bLoad);
        let bag = p.m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
        assert_eq!(bag, 1, "the other mount stays in the bag");

        // With the mount slot taken it goes to the bag.
        let mut rec = p.to_character_record(1, "test");
        rec.items.push(zs_db::PersistedItemRow {
            storage_code: STORAGE_POS_EQUIP,
            slot_index: CLOAK_PART,
            item_serial: 50,
            table_code: 7,
            item_index: MOUNT,
            dur_point: 1,
            upt_info: 0x0FFF_FFFF,
            client_index: CLOAK_PART,
            cs_method: 0,
            expire_t: 0,
            is_locked: false,
        });
        sim.players[2].Load(&rec, tables.as_deref(), &sim.maps);
        let p = &sim.players[2];
        assert_eq!(p.m_Mount.as_ref().map(|m| m.m_wItemIndex), Some(MOUNT + 1));
        assert!(!p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)].m_bLoad);
        let bag = p.m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
        assert_eq!(bag, 2);
    }

    #[test]
    fn mount_state_is_only_sent_to_a_player_with_a_mount() {
        let Some(mut sim) = rider() else { return };
        sim.players[0].m_bMapIn = false;
        let mut out = Vec::new();
        sim.SendMsg_BaseDownloadResult(0, &mut out);
        assert!(!bodies(&out, 0, (3, 4)).is_empty());
        assert!(bodies(&out, 0, (250, 16)).is_empty());

        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut out);
        out.clear();
        sim.SendMsg_BaseDownloadResult(0, &mut out);
        let state = bodies(&out, 0, (250, 16));
        assert_eq!(state.len(), 1);
        assert_eq!(state[0].len(), _mount_state_zocl::SIZE);
        assert_eq!(state[0][6], 1);
        assert_eq!(state[0][10..12], 12u16.to_le_bytes());
    }

    /// Casts Ride Mount on oneself and returns the error code.
    fn ride(sim: &mut CMainThread) -> u8 {
        let req = _class_skill_request_clzo {
            wSkillIndex: RIDE_MOUNT_SKILL_INDEX,
            idDst: _CHRID { byID: OBJ_ID_PLAYER, wIndex: 0, dwSerial: 1000 },
            byAttackSerial: 1,
            wConsumeItemSerial: [u16::MAX; 3],
        };
        // The skill has its own recast time, which these tests are not about.
        let p = &mut sim.players[0];
        p.m_AttDelay = Default::default();
        (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (100_000, 10_000, 10_000);
        let mut out = Vec::new();
        sim.pc_SkillRequest(0, 0, &req, &mut out);
        bodies(&out, 0, (17, 5))[0][0]
    }

    #[test]
    fn riding_adds_the_booster_speed_until_it_ends() {
        let Some(mut sim) = rider() else { return };
        assert_eq!(ride(&mut sim), 22, "no mount");
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut Vec::new());
        let speed = |sim: &CMainThread| sim.players[0].m_EP.plus(plus::MOVE_SPEED);
        let on_foot = speed(&sim);

        assert_eq!(ride(&mut sim), 0);
        assert!(sim.players[0].ride_effect_slot().is_some());
        assert_eq!(speed(&sim), on_foot + 12.0);
        let rec = sim.players[0].to_character_record(1, "test");
        assert!(rec.sf_cont.is_empty(), "a ride is never saved");

        sim.break_cloak_booster(0, &mut Vec::new());
        assert!(sim.players[0].ride_effect_slot().is_none());
        assert_eq!(speed(&sim), on_foot);

        assert_eq!(ride(&mut sim), 0);
        sim.pc_OffPart(0, pos(STORAGE_POS_EQUIP, 12), &mut Vec::new());
        assert!(sim.players[0].ride_effect_slot().is_none());
        assert_eq!(speed(&sim), on_foot);
    }

    #[test]
    fn a_timed_mount_ends_with_an_empty_state() {
        let Some(mut sim) = rider() else { return };
        sim.pc_EquipPart(0, pos(STORAGE_POS_INVEN, 12), &mut Vec::new());
        let p = &mut sim.players[0];
        p.m_wLinkBoard[0] = crate::link_board::link_key(crate::link_board::LINK_CODE_ITEM, 0);
        p.m_wQLink[0] = 12;
        if let Some(m) = p.m_Mount.as_mut() {
            (m.m_byCsMethod, m.m_dwT) = (2, 100);
        }
        let mut out = Vec::new();
        sim.tick_lend_items(101, 0, &mut out);
        assert_eq!(worn(&sim), None);
        let state = bodies(&out, 0, (250, 16));
        assert_eq!(state.len(), 1);
        assert_eq!(state[0][6], 0);
        assert_eq!(sim.players[0].link_board_for_client()[0], crate::link_board::LINK_EMPTY);
        assert_eq!(cloak(&sim), (true, 11));
    }
}
