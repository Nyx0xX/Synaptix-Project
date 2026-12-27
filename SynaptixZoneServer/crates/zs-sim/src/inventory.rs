//! M4 `_STORAGE_LIST` Inventory, Equipment (`8` parts), Embellish (`7` slots), Bags (`1..=5`),
//! Potions, Stack Split/Merge & `CPlayer::dev_loot_item` (`%item`) engine.
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::{GetItemTableCode, IsOverLapItem};
use zs_data::GameDataTables;
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::_inven_download_result_zocl_list;
use zs_protocol::item_wire::{
    _STORAGE_POS_INDIV, _add_bag_result_zocl,
    _alter_item_slot_request_clzo, _delete_storage_inform_zocl, _embellish_request_clzo,
    _embellish_result_zocl, _equip_part_result_zocl, _insert_item_inform_zocl,
    _itembox_take_new_result_zocl, _off_part_result_zocl, _other_shape_change_zocl,
    _res_division_request_clzo, _res_division_result_zocl, _res_separation_request_clzo,
    _res_separation_result_zocl, _use_potion_request_clzo, _use_potion_result_zocl,
};

use crate::upgrade_and_loot::{
    EMPTY_UPT_INFO, GetBitAfterSetLimSocket, GetBitAfterUpgrade, GetItemUpgedLv,
};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Equipment slot of the cloak (`tbl_code_cloak`).
pub const CLOAK_PART: u8 = 7;
pub const STORAGE_POS_INVEN: u8 = 0;
pub const STORAGE_POS_EQUIP: u8 = 1;
pub const STORAGE_POS_EMBELLISH: u8 = 2;
pub const STORAGE_POS_FORCE: u8 = 3;
pub const STORAGE_POS_ANIMUS: u8 = 4;
pub const STORAGE_POS_TRUNK: u8 = 5;

pub const MAX_INVEN_SLOTS: usize = 100;
pub const MAX_EQUIP_SLOTS: usize = 8;
pub const MAX_EMBELLISH_SLOTS: usize = 7;
pub const MAX_FORCE_SLOTS: usize = 88;
pub const MAX_TRUNK_SLOTS: usize = 100;
pub const MAX_BAG_COUNT: u8 = 5;
pub const SLOTS_PER_BAG: usize = 20;
/// Stackable item cap: 200 (RF Online 4.55 / `Synaptix.dll` `MaxStackSize.cpp:9`; native AoP 4.15 was 99).
pub const MAX_OVERLAP_STACK: u64 = 200;
pub const INVALID_ITEM_SERIAL: u16 = 0xFFFF;

/// Native: `struct _STORAGE_LIST::_db_con` (`.h:18530-18565`).
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_STORAGE_LIST_db_con`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _STORAGE_LIST_db_con {
    pub m_bLoad: bool,
    pub m_byStorageIndex: u8,
    pub m_byTableCode: u8,
    pub m_wItemIndex: u16,
    pub m_dwDur: u64,
    pub m_dwLv: u32,
    pub m_wSerial: u16,
    pub m_bLock: bool,
    pub m_byClientIndex: u8,
    pub m_byCsMethod: u8,
    pub m_dwT: u32,
}

impl Default for _STORAGE_LIST_db_con {
    fn default() -> Self {
        Self {
            m_bLoad: false,
            m_byStorageIndex: 0,
            m_byTableCode: 0xFF,
            m_wItemIndex: 0xFFFF,
            m_dwDur: 0,
            m_dwLv: EMPTY_UPT_INFO,
            m_wSerial: INVALID_ITEM_SERIAL,
            m_bLock: false,
            m_byClientIndex: 0,
            m_byCsMethod: 0,
            m_dwT: 0,
        }
    }
}

impl _STORAGE_LIST_db_con {
    pub fn clear_preserving_index(&mut self) {
        let idx = self.m_byStorageIndex;
        *self = Self {
            m_byStorageIndex: idx,
            ..Default::default()
        };
    }

    pub fn to_inven_wire(&self) -> _inven_download_result_zocl_list {
        _inven_download_result_zocl_list {
            byTableCode: self.m_byTableCode,
            wItemIndex: self.m_wItemIndex,
            dwDurPoint: self.m_dwDur,
            sClientIndex: self.m_byClientIndex as i8,
            dwUptInfo: self.m_dwLv,
            byCsMethod: self.m_byCsMethod,
            dwT: self.m_dwT,
        }
    }
}

/// Native: `struct _STORAGE_LIST` (`.h:18570-18630`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _STORAGE_LIST {
    pub m_nListCode: u8,
    pub m_pStorageList: Vec<_STORAGE_LIST_db_con>,
}

impl _STORAGE_LIST {
    pub fn new(list_code: u8, capacity: usize) -> Self {
        let mut list = Vec::with_capacity(capacity);
        for i in 0..capacity {
            list.push(_STORAGE_LIST_db_con {
                m_byStorageIndex: i as u8,
                m_byClientIndex: i as u8,
                ..Default::default()
            });
        }
        Self {
            m_nListCode: list_code,
            m_pStorageList: list,
        }
    }

    /// Native: `_STORAGE_LIST::GetPtrFromSerial` @ `0x1400C75B0` (`.exe.c:123746-123764`).
    /// Serial `0` is valid in native RF Online (`CPlayerDB::GetNewItemSerial` starts at `0`);
    /// only `INVALID_ITEM_SERIAL` (`0xFFFF`) is empty.
    pub fn GetPtrFromSerial(&self, wSerial: u16) -> Option<&_STORAGE_LIST_db_con> {
        if wSerial == INVALID_ITEM_SERIAL {
            return None;
        }
        self.m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_wSerial == wSerial)
    }

    pub fn GetPtrFromSerialMut(&mut self, wSerial: u16) -> Option<&mut _STORAGE_LIST_db_con> {
        if wSerial == INVALID_ITEM_SERIAL {
            return None;
        }
        self.m_pStorageList
            .iter_mut()
            .find(|c| c.m_bLoad && c.m_wSerial == wSerial)
    }

    /// Native: `_STORAGE_LIST::GetIndexEmptyCon`
    pub fn GetIndexEmptyCon(&self, active_limit: usize) -> Option<u8> {
        let lim = active_limit.min(self.m_pStorageList.len());
        self.m_pStorageList[..lim]
            .iter()
            .position(|c| !c.m_bLoad)
            .map(|i| i as u8)
    }

    /// Native: `_STORAGE_LIST::GetNumEmptyCon`
    pub fn GetNumEmptyCon(&self, active_limit: usize) -> usize {
        let lim = active_limit.min(self.m_pStorageList.len());
        self.m_pStorageList[..lim]
            .iter()
            .filter(|c| !c.m_bLoad)
            .count()
    }

    pub fn contains_serial(&self, wSerial: u16) -> bool {
        self.m_pStorageList
            .iter()
            .any(|c| c.m_bLoad && c.m_wSerial == wSerial)
    }

    pub fn find_by_serial(&self, wSerial: u16) -> Option<usize> {
        if wSerial == INVALID_ITEM_SERIAL {
            return None;
        }
        self.m_pStorageList
            .iter()
            .position(|c| c.m_bLoad && c.m_wSerial == wSerial)
    }

    pub fn find_empty_slot(&self, active_limit: usize) -> Option<usize> {
        self.GetIndexEmptyCon(active_limit).map(usize::from)
    }
}

impl CPlayer {
    #[inline]
    pub fn active_inven_capacity(&self) -> usize {
        (usize::from(self.m_byBagNum.clamp(1, MAX_BAG_COUNT)) * SLOTS_PER_BAG).min(MAX_INVEN_SLOTS)
    }

    /// Native: `CPlayerDB::GetNewItemSerial` @ `0x1400C5C60` (`.exe.c:122752-122765`).
    /// Post-increments `m_wNextItemSerial` starting at `0` (`0..=0xFFFE`) so server item
    /// serials stay in 1:1 lockstep with `RF_Online_415.bin`'s local counter during
    /// `[3, 2]` / `[3, 6]` / `[3, 10]` login downloads.
    pub fn GetNewItemSerial(&mut self) -> u16 {
        for _ in 0..u16::MAX {
            let cand = self.m_wNextItemSerial;
            self.m_wNextItemSerial = self.m_wNextItemSerial.wrapping_add(1);
            if cand == INVALID_ITEM_SERIAL {
                continue;
            }
            if !self.m_dbInven.contains_serial(cand)
                && !self.m_dbEquip.contains_serial(cand)
                && !self.m_dbEmbellish.contains_serial(cand)
                && !self.m_dbForce.contains_serial(cand)
                && !self.m_Trunk.m_dbTrunk.contains_serial(cand)
            {
                return cand;
            }
        }
        0
    }

    /// Native: `CPlayerDB::AppointSerialStorageItem` @ `0x1400C54B0` (`.exe.c:122507-122575`).
    /// Resets `m_wNextItemSerial = 0` and assigns sequential 0-based serials across
    /// Equip -> Embellish -> Inven -> Force in the exact order `RF_Online_415.bin` assigns
    /// local serials on `[3, 2]` BaseDownload -> `[3, 6]` InvenDownload -> `[3, 10]` ForceDownload.
    pub fn AppointSerialStorageItem(&mut self) {
        self.m_wNextItemSerial = 0;
        for slot in &mut self.m_dbEquip.m_pStorageList {
            if slot.m_bLoad {
                let s = self.m_wNextItemSerial;
                self.m_wNextItemSerial = self.m_wNextItemSerial.wrapping_add(1);
                slot.m_wSerial = s;
            }
        }
        for slot in &mut self.m_dbEmbellish.m_pStorageList {
            if slot.m_bLoad {
                let s = self.m_wNextItemSerial;
                self.m_wNextItemSerial = self.m_wNextItemSerial.wrapping_add(1);
                slot.m_wSerial = s;
            }
        }
        for slot in &mut self.m_dbInven.m_pStorageList {
            if slot.m_bLoad {
                let s = self.m_wNextItemSerial;
                self.m_wNextItemSerial = self.m_wNextItemSerial.wrapping_add(1);
                slot.m_wSerial = s;
            }
        }
        for slot in &mut self.m_dbForce.m_pStorageList {
            if slot.m_bLoad {
                let s = self.m_wNextItemSerial;
                self.m_wNextItemSerial = self.m_wNextItemSerial.wrapping_add(1);
                slot.m_wSerial = s;
            }
        }
    }

    /// Native: `CPlayer::Emb_EquipLink` @ `0x140031DC0` (`.c:56240-56278`).
    /// Synchronizes `m_EquipKey[0..8]` and `m_EquipUpt[0..8]` from `m_dbEquip`.
    pub fn Emb_EquipLink(&mut self) {
        for i in 0..MAX_EQUIP_SLOTS {
            if let Some(slot) = self.m_dbEquip.m_pStorageList.get(i) {
                if slot.m_bLoad {
                    self.m_EquipKey[i] = slot.m_wItemIndex as i16;
                    self.m_EquipUpt[i] = slot.m_dwLv;
                } else {
                    self.m_EquipKey[i] = -1;
                    self.m_EquipUpt[i] = 0;
                }
            }
        }
    }

    /// Inserts an item into `m_dbInven` at the first free active bag slot.
    pub fn Emb_AddInven(&mut self, mut item: _STORAGE_LIST_db_con) -> Option<u8> {
        let cap = self.active_inven_capacity();
        let idx = self.m_dbInven.GetIndexEmptyCon(cap)?;
        if item.m_wSerial == INVALID_ITEM_SERIAL {
            item.m_wSerial = self.GetNewItemSerial();
        }
        item.m_bLoad = true;
        item.m_byStorageIndex = idx;
        item.m_byClientIndex = idx;
        self.m_dbInven.m_pStorageList[usize::from(idx)] = item;
        Some(idx)
    }

    /// Inserts a Force reaver into `m_dbForce` (`STORAGE_POS_FORCE = 3`, up to 88 slots).
    pub fn Emb_AddForce(&mut self, mut item: _STORAGE_LIST_db_con) -> Option<u8> {
        let idx = self.m_dbForce.GetIndexEmptyCon(MAX_FORCE_SLOTS)?;
        if item.m_wSerial == INVALID_ITEM_SERIAL {
            item.m_wSerial = self.GetNewItemSerial();
        }
        item.m_bLoad = true;
        item.m_byStorageIndex = idx;
        item.m_byClientIndex = idx;
        self.m_dbForce.m_pStorageList[usize::from(idx)] = item;
        Some(idx)
    }

    /// Deletes a slot from a storage container and returns the removed item.
    pub fn Emb_DelStorage(
        &mut self,
        byStorageCode: u8,
        byStorageIndex: u8,
    ) -> Option<_STORAGE_LIST_db_con> {
        let list = match byStorageCode {
            STORAGE_POS_INVEN => &mut self.m_dbInven,
            STORAGE_POS_EQUIP => &mut self.m_dbEquip,
            STORAGE_POS_EMBELLISH => &mut self.m_dbEmbellish,
            STORAGE_POS_FORCE => &mut self.m_dbForce,
            STORAGE_POS_TRUNK => &mut self.m_Trunk.m_dbTrunk,
            _ => return None,
        };
        let slot = list.m_pStorageList.get_mut(usize::from(byStorageIndex))?;
        if !slot.m_bLoad {
            return None;
        }
        let cloned = slot.clone();
        slot.clear_preserving_index();
        if byStorageCode == STORAGE_POS_EQUIP {
            self.Emb_EquipLink();
        }
        Some(cloned)
    }

    /// Mutates stack amount / durability on an item; deletes the slot if an overlap stack hits `0`.
    pub fn Emb_AlterDurPoint(
        &mut self,
        byStorageCode: u8,
        byStorageIndex: u8,
        delta: i64,
    ) -> Option<(u16, u64)> {
        let list = match byStorageCode {
            STORAGE_POS_INVEN => &mut self.m_dbInven,
            STORAGE_POS_EQUIP => &mut self.m_dbEquip,
            STORAGE_POS_EMBELLISH => &mut self.m_dbEmbellish,
            STORAGE_POS_FORCE => &mut self.m_dbForce,
            STORAGE_POS_TRUNK => &mut self.m_Trunk.m_dbTrunk,
            _ => return None,
        };
        let slot = list.m_pStorageList.get_mut(usize::from(byStorageIndex))?;
        if !slot.m_bLoad {
            return None;
        }
        let serial = slot.m_wSerial;
        let tbl = slot.m_byTableCode;
        let next = if delta < 0 {
            slot.m_dwDur.saturating_sub(delta.unsigned_abs())
        } else {
            slot.m_dwDur.saturating_add(delta as u64)
        };
        if next == 0 && IsOverLapItem(tbl) {
            slot.clear_preserving_index();
            Some((serial, 0))
        } else {
            slot.m_dwDur = next;
            Some((serial, next))
        }
    }
}

impl CMainThread {
    #[inline]
    pub fn frame_for_slot(slot: u16, frame: RfFrame) -> ClientGateCommand {
        ClientGateCommand::SendFrame { slot, frame }
    }

    pub fn circle_report_for_map_pos(
        &self,
        map_index: u16,
        pos: [f32; 3],
        except_slot: Option<u16>,
        frame: RfFrame,
    ) -> Option<ClientGateCommand> {
        let map = self.maps.get(usize::from(map_index))?;
        let (sx, sy, _) = map.GetSectorIndex(pos[0], pos[2])?;
        let recipients = map.gather_aoi_players(sx, sy);
        if recipients.count() == 0 {
            return None;
        }
        Some(ClientGateCommand::CircleReport {
            recipients,
            except_slot,
            frame,
        })
    }

    /// Native: `CPlayer::SendMsg_EquipPartChange` @ `0x140098B00` (`.c:101737-101774`).
    /// Broadcasts `[3, 34]` `_other_shape_change_zocl` (`12B`) across AOI via `CircleReport`.
    pub fn SendMsg_EquipPartChange(
        &self,
        slot: u16,
        byPart: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        if !player.m_bLive || !player.m_bMapIn || usize::from(byPart) >= MAX_EQUIP_SLOTS {
            return;
        }
        let eq_slot = &player.m_dbEquip.m_pStorageList[usize::from(byPart)];
        let (wPartIndex, byLv) = if eq_slot.m_bLoad {
            (eq_slot.m_wItemIndex as i16, GetItemUpgedLv(eq_slot.m_dwLv))
        } else if byPart >= 5 {
            (-1i16, 0u8)
        } else {
            let dft = ((player.m_dwBaseShape >> (usize::from(byPart) * 4)) & 0x0F) as i16;
            (dft, 0u8)
        };
        let pkt = _other_shape_change_zocl {
            wIndex: slot,
            dwSerial: player.m_dwAvatorSerial,
            wEquipVer: player.m_wEquipVer,
            byPartIndex: byPart,
            wPartIndex,
            byLv,
        };
        if let Some(cmd) =
            self.circle_report_for_map_pos(player.m_wMapIndex, player.m_fCurPos, None, pkt.encode())
        {
            out.push(cmd);
        }
    }

    /// Native: `loot_item` @ `0x1400874F0` & `CPlayer::dev_loot_item` @ `0x140085550` (`.c:93055-93956`).
    pub fn dev_loot_item(
        &mut self,
        slot: u16,
        pszItemCode: &str,
        nNum: usize,
        pszUpTalCode: Option<&str>,
        nUpNum: u8,
        out: &mut Vec<ClientGateCommand>,
    ) -> usize {
        let Some(nTable) = GetItemTableCode(pszItemCode) else {
            return 0;
        };
        if nTable == 19 {
            return 0;
        }
        let (wItemIndex, dur_default, max_sock) = if let Some(ref tables) = self.data_tables {
            let Some(proto) = tables.get_item_proto_by_code(pszItemCode) else {
                return 0;
            };
            let dur = if IsOverLapItem(nTable) {
                MAX_OVERLAP_STACK
            } else {
                u64::from(proto.dur_unit.max(1))
            };
            (proto.item_index, dur, proto.max_upgrade_sockets)
        } else {
            let dur = if IsOverLapItem(nTable) { MAX_OVERLAP_STACK } else { 1 };
            let sock = if nTable <= 7 { 7 } else { 0 };
            (0u16, dur, sock)
        };

        let mut dwLvBit = GetBitAfterSetLimSocket(max_sock);
        if max_sock > 0 {
            if let Some(tal_code) = pszUpTalCode {
                let tal_idx = self
                    .data_tables
                    .as_ref()
                    .and_then(|t| t.get_item_proto_by_code(tal_code))
                    .and_then(|p| {
                        self.data_tables
                            .as_ref()?
                            .get_upgrade_record_by_res_index(p.item_index)
                    })
                    .map(|u| u.m_dwIndex as u8)
                    .unwrap_or(0);
                if tal_idx < 13 {
                    let apply = nUpNum.min(max_sock);
                    for lv in 0..apply {
                        dwLvBit = GetBitAfterUpgrade(dwLvBit, tal_idx, lv);
                    }
                }
            }
        }

        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return 0;
        };
        let count = nNum.clamp(1, 100);
        let mut minted = 0usize;
        for _ in 0..count {
            let serial = player.GetNewItemSerial();
            let item = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: 0,
                m_byTableCode: nTable,
                m_wItemIndex: wItemIndex,
                m_dwDur: dur_default,
                m_dwLv: dwLvBit,
                m_wSerial: serial,
                m_bLock: false,
                m_byClientIndex: 0,
                m_byCsMethod: 0,
                m_dwT: 0,
            };
            let Some(idx) = player.Emb_AddInven(item) else {
                break;
            };
            let stored = &player.m_dbInven.m_pStorageList[usize::from(idx)];
            let inform = _insert_item_inform_zocl {
                byStorageCode: STORAGE_POS_INVEN,
                byTableCode: stored.m_byTableCode,
                wItemIndex: stored.m_wItemIndex,
                dwDurPoint: stored.m_dwDur.min(u64::from(u32::MAX)) as u32,
                wSerial: stored.m_wSerial,
                dwLv: stored.m_dwLv,
            };
            out.push(Self::frame_for_slot(slot, inform.encode()));
            let take_echo = _itembox_take_new_result_zocl {
                sErrorCode: 0,
                byItemTableCode: stored.m_byTableCode,
                wItemIndex: stored.m_wItemIndex,
                dwCurDurPoint: stored.m_dwDur,
                dwUptInfo: stored.m_dwLv,
                wItemSerial: stored.m_wSerial,
                byCsMethod: stored.m_byCsMethod,
                dwT: stored.m_dwT,
            };
            out.push(Self::frame_for_slot(slot, take_echo.encode()));
            minted += 1;
        }
        minted
    }

    /// Native: `CPlayer::pc_EquipPart` @ `0x140077F80` (`.c:87245-87369`, `[7, 9]` -> `[7, 10]` + `[3, 34]`).
    pub fn pc_EquipPart(
        &mut self,
        slot: u16,
        pItem: _STORAGE_POS_INDIV,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let byErrCode: u8 = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let Some(fixing) = player.m_dbInven.GetPtrFromSerial(pItem.wItemSerial).cloned() else {
                out.push(Self::frame_for_slot(
                    slot,
                    _equip_part_result_zocl { byErrCode: 2 }.encode(),
                ));
                return;
            };
            if fixing.m_byTableCode >= 8 {
                3
            } else if fixing.m_bLock
                || (player.m_dbEquip.m_pStorageList[usize::from(fixing.m_byTableCode)].m_bLoad
                    && player.m_dbEquip.m_pStorageList[usize::from(fixing.m_byTableCode)].m_bLock)
            {
                10
            } else {
                let allowed = self
                    .data_tables
                    .as_ref()
                    .and_then(|t| t.get_item_proto(fixing.m_byTableCode, fixing.m_wItemIndex))
                    .map(|proto| {
                        player.m_byLevel >= proto.level_lim
                            && proto.allows_race_sex(player.m_byRaceCode)
                    })
                    .unwrap_or(true);
                if !allowed {
                    7
                } else {
                    let part = fixing.m_byTableCode;
                    let _ = player.Emb_DelStorage(STORAGE_POS_INVEN, fixing.m_byStorageIndex);
                    if player.m_dbEquip.m_pStorageList[usize::from(part)].m_bLoad {
                        if let Some(prev) = player.Emb_DelStorage(STORAGE_POS_EQUIP, part) {
                            let _ = player.Emb_AddInven(prev);
                        }
                    }
                    let mut eq_item = fixing;
                    eq_item.m_bLoad = true;
                    eq_item.m_byStorageIndex = part;
                    player.m_dbEquip.m_pStorageList[usize::from(part)] = eq_item;
                    player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                    player.Emb_EquipLink();
                    0
                }
            }
        };

        out.push(Self::frame_for_slot(
            slot,
            _equip_part_result_zocl { byErrCode }.encode(),
        ));
        if byErrCode == 0 {
            let part = self
                .players
                .get(usize::from(slot))
                .and_then(|p| {
                    p.m_dbEquip
                        .GetPtrFromSerial(pItem.wItemSerial)
                        .map(|c| c.m_byTableCode)
                });
            if let Some(byPart) = part {
                self.SendMsg_EquipPartChange(slot, byPart, out);
                if byPart == CLOAK_PART {
                    self.break_cloak_booster(slot, out);
                }
            }
            self.refresh_vitals_after_equip_change(slot, out);
        }
    }

    /// Native: `CPlayer::pc_OffPart` @ `0x140078AF0` (`.c:87556-87638`, `[7, 13]` -> `[7, 14]` + `[3, 34]`).
    pub fn pc_OffPart(
        &mut self,
        slot: u16,
        pItem: _STORAGE_POS_INDIV,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mut changed_equip_part: Option<u8> = None;
        let byErrCode: u8 = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            if pItem.byStorageCode != STORAGE_POS_EQUIP
                && pItem.byStorageCode != STORAGE_POS_EMBELLISH
            {
                2
            } else {
                let src_item = if pItem.byStorageCode == STORAGE_POS_EQUIP {
                    player.m_dbEquip.GetPtrFromSerial(pItem.wItemSerial).cloned()
                } else {
                    player
                        .m_dbEmbellish
                        .GetPtrFromSerial(pItem.wItemSerial)
                        .cloned()
                };
                let Some(rel) = src_item else {
                    out.push(Self::frame_for_slot(
                        slot,
                        _off_part_result_zocl { byErrCode: 2 }.encode(),
                    ));
                    return;
                };
                if rel.m_bLock {
                    11
                } else if player
                    .m_dbInven
                    .GetIndexEmptyCon(player.active_inven_capacity())
                    .is_none()
                {
                    3
                } else {
                    let part_idx = rel.m_byStorageIndex;
                    let _ = player.Emb_DelStorage(pItem.byStorageCode, part_idx);
                    let _ = player.Emb_AddInven(rel);
                    if pItem.byStorageCode == STORAGE_POS_EQUIP {
                        player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                        player.Emb_EquipLink();
                        changed_equip_part = Some(part_idx);
                    }
                    0
                }
            }
        };

        out.push(Self::frame_for_slot(
            slot,
            _off_part_result_zocl { byErrCode }.encode(),
        ));
        if let Some(byPart) = changed_equip_part {
            self.SendMsg_EquipPartChange(slot, byPart, out);
            if byPart == CLOAK_PART {
                self.break_cloak_booster(slot, out);
            }
        }
        if byErrCode == 0 {
            self.refresh_vitals_after_equip_change(slot, out);
        }
    }

    /// Native: `CPlayer::pc_EmbellishPart` @ `0x140078440` (`.c:87370-87555`, `[7, 11]` -> `[7, 12]`).
    pub fn pc_EmbellishPart(
        &mut self,
        slot: u16,
        req: _embellish_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let byErrCode: u8 = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let Some(fixing) = player
                .m_dbInven
                .GetPtrFromSerial(req.Item.wItemSerial)
                .cloned()
            else {
                out.push(Self::frame_for_slot(
                    slot,
                    _embellish_result_zocl { byErrCode: 2 }.encode(),
                ));
                return;
            };
            if !matches!(fixing.m_byTableCode, 8..=10) {
                3
            } else if fixing.m_bLock {
                10
            } else {
                // Slots 0..=3 hold Rings/Amulets (tables 8..=9); slots 4..=6 hold Bullets (table 10).
                let slot_range = if fixing.m_byTableCode == 10 {
                    4..7
                } else {
                    0..4
                };
                let target_idx = if req.wChangeSerial != INVALID_ITEM_SERIAL {
                    player
                        .m_dbEmbellish
                        .GetPtrFromSerial(req.wChangeSerial)
                        .map(|c| usize::from(c.m_byStorageIndex))
                        .filter(|idx| slot_range.contains(idx))
                } else {
                    slot_range
                        .clone()
                        .find(|&i| !player.m_dbEmbellish.m_pStorageList[i].m_bLoad)
                };
                if let Some(dst_idx) = target_idx {
                    let _ = player.Emb_DelStorage(STORAGE_POS_INVEN, fixing.m_byStorageIndex);
                    if player.m_dbEmbellish.m_pStorageList[dst_idx].m_bLoad {
                        if let Some(prev) =
                            player.Emb_DelStorage(STORAGE_POS_EMBELLISH, dst_idx as u8)
                        {
                            let _ = player.Emb_AddInven(prev);
                        }
                    }
                    let mut emb = fixing;
                    emb.m_bLoad = true;
                    emb.m_byStorageIndex = dst_idx as u8;
                    player.m_dbEmbellish.m_pStorageList[dst_idx] = emb;
                    0
                } else {
                    4
                }
            }
        };
        out.push(Self::frame_for_slot(
            slot,
            _embellish_result_zocl { byErrCode }.encode(),
        ));
        if byErrCode == 0 {
            self.refresh_vitals_after_equip_change(slot, out);
        }
    }

    /// Native: `CPlayer::pc_UsePotionItem` @ `0x140077A30` (`.c:87090-87244`, `[7, 7]` -> `[7, 8]`).
    pub fn pc_UsePotionItem(
        &mut self,
        slot: u16,
        req: _use_potion_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now_tick = self.tick_count;
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if now_tick.saturating_sub(player.m_u64LastPotionTick) < 8 {
            out.push(Self::frame_for_slot(
                slot,
                _use_potion_result_zocl {
                    byErrCode: 5,
                    wPotionSerial: req.Item.wItemSerial,
                    wHP: player.m_dwHP.min(u32::from(u16::MAX)) as u16,
                    wFP: player.m_dwFP.min(u32::from(u16::MAX)) as u16,
                    wSP: player.m_dwSP.min(u32::from(u16::MAX)) as u16,
                    byLeftNum: 0,
                }
                .encode(),
            ));
            return;
        }
        let Some(pot) = player
            .m_dbInven
            .GetPtrFromSerial(req.Item.wItemSerial)
            .cloned()
        else {
            out.push(Self::frame_for_slot(
                slot,
                _use_potion_result_zocl {
                    byErrCode: 2,
                    wPotionSerial: req.Item.wItemSerial,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        if pot.m_byTableCode != 13 {
            out.push(Self::frame_for_slot(
                slot,
                _use_potion_result_zocl {
                    byErrCode: 3,
                    wPotionSerial: req.Item.wItemSerial,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }

        // Default recovery scaled from potion code / index (HP, FP, SP potions)
        let heal_amt = 250u32.saturating_add(u32::from(pot.m_wItemIndex) * 50);
        player.m_dwHP = (player.m_dwHP.saturating_add(heal_amt)).min(player.m_dwMaxHP);
        if player.m_dwMaxFP > 0 {
            player.m_dwFP = (player.m_dwFP.saturating_add(heal_amt / 2)).min(player.m_dwMaxFP);
        }
        player.m_dwSP = (player.m_dwSP.saturating_add(heal_amt / 2)).min(player.m_dwMaxSP);
        player.m_u64LastPotionTick = now_tick;

        let (_, left) = player
            .Emb_AlterDurPoint(STORAGE_POS_INVEN, pot.m_byStorageIndex, -1)
            .unwrap_or((pot.m_wSerial, 0));

        out.push(Self::frame_for_slot(
            slot,
            _use_potion_result_zocl {
                byErrCode: 0,
                wPotionSerial: pot.m_wSerial,
                wHP: player.m_dwHP.min(u32::from(u16::MAX)) as u16,
                wFP: player.m_dwFP.min(u32::from(u16::MAX)) as u16,
                wSP: player.m_dwSP.min(u32::from(u16::MAX)) as u16,
                byLeftNum: left.min(255) as u8,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_AddBag` (`[7, 21]` -> `[7, 22]`).
    pub fn pc_AddBag(
        &mut self,
        slot: u16,
        wBagItemSerial: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if player.m_byBagNum >= MAX_BAG_COUNT {
            out.push(Self::frame_for_slot(
                slot,
                _add_bag_result_zocl { byErrCode: 4 }.encode(),
            ));
            return;
        }
        let Some(bag) = player.m_dbInven.GetPtrFromSerial(wBagItemSerial).cloned() else {
            out.push(Self::frame_for_slot(
                slot,
                _add_bag_result_zocl { byErrCode: 2 }.encode(),
            ));
            return;
        };
        if bag.m_byTableCode != 12 || bag.m_bLock {
            out.push(Self::frame_for_slot(
                slot,
                _add_bag_result_zocl { byErrCode: 3 }.encode(),
            ));
            return;
        }
        let _ = player.Emb_DelStorage(STORAGE_POS_INVEN, bag.m_byStorageIndex);
        player.m_byBagNum += 1;
        out.push(Self::frame_for_slot(
            slot,
            _delete_storage_inform_zocl {
                byStorageCode: STORAGE_POS_INVEN,
                wSerial: bag.m_wSerial,
            }
            .encode(),
        ));
        out.push(Self::frame_for_slot(
            slot,
            _add_bag_result_zocl { byErrCode: 0 }.encode(),
        ));
    }

    /// Native: `CPlayer::pc_ResSeparation` (`[13, 6]` -> `[13, 7]`).
    pub fn pc_ResSeparation(
        &mut self,
        slot: u16,
        req: _res_separation_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let Some(src) = player
            .m_dbInven
            .GetPtrFromSerial(req.wStartSerial)
            .cloned()
        else {
            out.push(Self::frame_for_slot(
                slot,
                _res_separation_result_zocl {
                    byErrCode: 1,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        let move_amt = u64::from(req.byMoveAmount);
        if !IsOverLapItem(src.m_byTableCode)
            || src.m_bLock
            || move_amt == 0
            || move_amt >= src.m_dwDur
        {
            out.push(Self::frame_for_slot(
                slot,
                _res_separation_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }
        if player
            .m_dbInven
            .GetIndexEmptyCon(player.active_inven_capacity())
            .is_none()
        {
            out.push(Self::frame_for_slot(
                slot,
                _res_separation_result_zocl {
                    byErrCode: 3,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }
        let (_, parent_left) = player
            .Emb_AlterDurPoint(STORAGE_POS_INVEN, src.m_byStorageIndex, -(move_amt as i64))
            .unwrap_or((src.m_wSerial, 0));
        let child_serial = player.GetNewItemSerial();
        let mut child = src.clone();
        child.m_wSerial = child_serial;
        child.m_dwDur = move_amt;
        let _ = player.Emb_AddInven(child);
        out.push(Self::frame_for_slot(
            slot,
            _res_separation_result_zocl {
                byErrCode: 0,
                wParentSerial: src.m_wSerial,
                byParentAmount: parent_left as u8,
                wChildSerial: child_serial,
                byChildAmount: move_amt as u8,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_ResDivision` (`[13, 8]` -> `[13, 9]`).
    pub fn pc_ResDivision(
        &mut self,
        slot: u16,
        req: _res_division_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if req.wStartSerial == req.wTarSerial {
            return;
        }
        let Some(src) = player
            .m_dbInven
            .GetPtrFromSerial(req.wStartSerial)
            .cloned()
        else {
            out.push(Self::frame_for_slot(
                slot,
                _res_division_result_zocl {
                    byErrCode: 1,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        let Some(tar) = player.m_dbInven.GetPtrFromSerial(req.wTarSerial).cloned() else {
            out.push(Self::frame_for_slot(
                slot,
                _res_division_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        let req_amt = u64::from(req.byMoveAmount);
        if !IsOverLapItem(src.m_byTableCode)
            || src.m_byTableCode != tar.m_byTableCode
            || src.m_wItemIndex != tar.m_wItemIndex
            || src.m_bLock
            || tar.m_bLock
            || req_amt == 0
            || req_amt > src.m_dwDur
            || tar.m_dwDur >= MAX_OVERLAP_STACK
        {
            out.push(Self::frame_for_slot(
                slot,
                _res_division_result_zocl {
                    byErrCode: 3,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }
        let actual_move = req_amt.min(MAX_OVERLAP_STACK - tar.m_dwDur);
        let (_, parent_left) = player
            .Emb_AlterDurPoint(
                STORAGE_POS_INVEN,
                src.m_byStorageIndex,
                -(actual_move as i64),
            )
            .unwrap_or((src.m_wSerial, 0));
        let (_, child_new) = player
            .Emb_AlterDurPoint(STORAGE_POS_INVEN, tar.m_byStorageIndex, actual_move as i64)
            .unwrap_or((tar.m_wSerial, tar.m_dwDur));
        out.push(Self::frame_for_slot(
            slot,
            _res_division_result_zocl {
                byErrCode: 0,
                wParentSerial: src.m_wSerial,
                byParentAmount: parent_left as u8,
                wChildSerial: tar.m_wSerial,
                byChildAmount: child_new as u8,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_AlterItemSlotRequest` (`[13, 16]`).
    pub fn pc_AlterItemSlotRequest(&mut self, slot: u16, req: &_alter_item_slot_request_clzo) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        for entry in &req.list {
            if entry.byClientSlotIndex < 100 {
                if let Ok(ser) = u16::try_from(entry.dwItemSerial) {
                    if let Some(item) = player.m_dbInven.GetPtrFromSerialMut(ser) {
                        item.m_byClientIndex = entry.byClientSlotIndex;
                    }
                }
            }
        }
    }

    /// Native: `CPlayer::pc_PotionSocketSeparation` (`[13, 12]` -> `[13, 13]`).
    pub fn pc_PotionSocketSeparation(
        &mut self,
        slot: u16,
        req: zs_protocol::item_wire::_potion_socket_separation_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mut inner_out = Vec::new();
        self.pc_ResSeparation(
            slot,
            _res_separation_request_clzo {
                wStartSerial: req.wStartSerial,
                byMoveAmount: req.byMoveAmount,
            },
            &mut inner_out,
        );
        for cmd in inner_out {
            match cmd {
                ClientGateCommand::SendFrame { slot: s, mut frame }
                    if frame.type0 == 13 && frame.type1 == 7 =>
                {
                    frame.type1 = 13;
                    out.push(ClientGateCommand::SendFrame { slot: s, frame });
                }
                other => out.push(other),
            }
        }
    }

    /// Native: `CPlayer::pc_PotionSocketDivision` (`[13, 14]` -> `[13, 15]`).
    pub fn pc_PotionSocketDivision(
        &mut self,
        slot: u16,
        req: zs_protocol::item_wire::_potion_socket_division_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mut inner_out = Vec::new();
        self.pc_ResDivision(
            slot,
            _res_division_request_clzo {
                wStartSerial: req.wStartSerial,
                wTarSerial: req.wTarSerial,
                byMoveAmount: req.byMoveAmount,
            },
            &mut inner_out,
        );
        for cmd in inner_out {
            match cmd {
                ClientGateCommand::SendFrame { slot: s, mut frame }
                    if frame.type0 == 13 && frame.type1 == 9 =>
                {
                    frame.type1 = 15;
                    out.push(ClientGateCommand::SendFrame { slot: s, frame });
                }
                other => out.push(other),
            }
        }
    }

    /// Utility helper referencing `GameDataTables` for item sellability/groundability checks.
    pub fn item_proto_flags(
        tables: Option<&GameDataTables>,
        table_code: u8,
        item_index: u16,
    ) -> (bool, bool, bool, u32, u32) {
        if let Some(p) = tables.and_then(|t| t.get_item_proto(table_code, item_index)) {
            (
                p.is_sellable,
                p.is_groundable,
                p.is_storage_possible,
                p.std_price,
                p.storage_price,
            )
        } else {
            let ok = table_code != 19;
            (ok, ok, ok, 100, 10)
        }
    }
}
