//! M4 Item Upgrade (`+1..+7` + Talics & Jewels), Downgrade (Restoration Talic),
//! and 5,064-slot `CItemBox` Ground Loot Arena (`CreateItemBox`, Throw, Pickup, TTL).
//!
//! Every bitpacking mask and `11 x 7` probability matrix is decoded 1:1 from
//! `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`, `.c:46534-46632`,
//! `.c:88724-89850`, `.c:158314-158544`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::{
    _CHRID, _STORAGE_POS_INDIV, _delete_storage_inform_zocl, _downgrade_item_request_clzo,
    _downgrade_item_result_zocl, _itembox_create_zocl, _itembox_destroy_zocl,
    _itembox_take_add_result_zocl, _itembox_take_new_result_zocl, _itembox_take_request_clzo,
    _throw_storage_result_zocl, _upgrade_item_request_clzo, _upgrade_item_result_zocl,
};

use crate::inventory::{
    INVALID_ITEM_SERIAL, MAX_OVERLAP_STACK, STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP,
    STORAGE_POS_INVEN, _STORAGE_LIST_db_con,
};
use crate::{CMainThread, ClientGateCommand};

pub const EMPTY_UPT_INFO: u32 = 0x0FFF_FFFF;
pub const MAX_ITEMBOX: usize = 5064;
pub const ITEMBOX_OWNER_LOCK_TICKS: u64 = 400; // 20s @ 20 Hz
pub const ITEMBOX_EXPIRE_TICKS: u64 = 2400; // 120s @ 20 Hz
pub const MAX_LOOT_PICKUP_DIST: f32 = 100.0;

/// Native `s_dwItemUpgSucRate[11][7]` decoded from x64 QWORD constants in
/// `CPlayer::pc_UpgradeItem` @ `0x14007BA10` (`.c:88955-88999`).
pub const S_DW_ITEM_UPG_SUC_RATE: [[u32; 7]; 11] = [
    [1000, 750, 500, 250, 100, 50, 0], // Grade 0 (Normal / White)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 1 (Intense / Type B)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 2 (Purple / Type A)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 3 (Orange / Type C)
    [328, 246, 164, 82, 49, 16, 0],    // Grade 4 (Relic)
    [640, 480, 320, 160, 96, 32, 0],   // Grade 5 (Set / Rare)
    [512, 384, 256, 128, 77, 26, 0],   // Grade 6
    [410, 307, 205, 102, 61, 20, 0],   // Grade 7
    [800, 600, 400, 200, 120, 40, 0],  // Grade 8 (Leon / Hora)
    [262, 197, 131, 66, 39, 13, 0],    // Grade 9
    [210, 157, 105, 52, 31, 10, 0],    // Grade 10
];

/// Native `s_dwItemMissRate[11][7]` (destruction rate out of `10,000` on upgrade failure)
/// @ `.c:89012-89054`.
pub const S_DW_ITEM_MISS_RATE: [[u32; 7]; 11] = [
    [0, 0, 0, 0, 1600, 3200, 6400],
    [0, 0, 1200, 1600, 3000, 4400, 6800],
    [0, 0, 0, 1000, 2250, 3500, 5750],
    [0, 750, 1125, 1500, 2375, 3250, 4625],
    [2400, 3940, 6170, 6790, 7470, 8220, 9040],
    [7000, 7700, 8470, 9320, 10000, 10000, 10000],
    [4900, 6160, 7620, 8390, 9220, 10000, 10000],
    [3430, 4930, 6860, 7550, 8300, 9130, 10000],
    [10000, 10000, 10000, 10000, 10000, 10000, 10000],
    [1680, 3150, 5560, 6110, 6720, 7400, 8140],
    [1180, 2520, 5000, 5500, 6050, 6660, 7320],
];

/// Native `s_dwTalikMissRate[11][7]` (all-Talic wipe rate out of `10,000` when item survives)
/// @ `.c:89055-89097`.
pub const S_DW_TALIK_MISS_RATE: [[u32; 7]; 11] = [
    [0, 0, 0, 0, 2000, 4000, 8000],
    [0, 0, 2400, 3200, 6000, 8800, 9500],
    [0, 0, 0, 2000, 4500, 7000, 9500],
    [0, 3000, 4500, 6000, 9500, 9500, 9500],
    [0, 7300, 9500, 9500, 9500, 9500, 9500],
    [0, 4300, 6400, 8600, 9500, 9500, 9500],
    [0, 5100, 7600, 9500, 9500, 9500, 9500],
    [0, 6100, 9100, 9500, 9500, 9500, 9500],
    [0, 3600, 5400, 7200, 9500, 9500, 9500],
    [0, 8700, 9500, 9500, 9500, 9500, 9500],
    [0, 9500, 9500, 9500, 9500, 9500, 9500],
];

/// Native: `GetBitAfterSetLimSocket` @ `0x140018F00` (RVA `0x18F00`, `.c:46620-46632`).
#[inline]
pub fn GetBitAfterSetLimSocket(byLimSocketNum: u8) -> u32 {
    (u32::from(byLimSocketNum.min(7)) << 28) | EMPTY_UPT_INFO
}

/// Native: `GetItemUpgLimSocket` @ `0x140018D20` (RVA `0x18D20`, `.c:46562-46577`).
#[inline]
pub fn GetItemUpgLimSocket(dwLvBit: u32) -> u8 {
    if dwLvBit != 0 {
        ((dwLvBit >> 28) & 0x0F).min(7) as u8
    } else {
        0
    }
}

/// Native: `GetItemUpgedLv` @ `0x140018C90` (RVA `0x18C90`, `.c:46534-46561`).
#[inline]
pub fn GetItemUpgedLv(dwLvBit: u32) -> u8 {
    if dwLvBit == 0 {
        return 0;
    }
    let mut lv = 0u8;
    for g in 0..7u32 {
        if ((dwLvBit >> (4 * g)) & 0x0F) == 0x0F {
            break;
        }
        lv += 1;
    }
    lv
}

/// Native: `GetTalikFromSocket` @ `0x140018D70` (RVA `0x18D70`, `.c:46578-46593`).
#[inline]
pub fn GetTalikFromSocket(dwLvBit: u32, bySocketIndex: u8) -> u8 {
    if dwLvBit != 0 && bySocketIndex < 7 {
        ((dwLvBit >> (4 * u32::from(bySocketIndex))) & 0x0F) as u8
    } else {
        0x0F
    }
}

/// Native: `GetBitAfterUpgrade` @ `0x140018DD0` (RVA `0x18DD0`, `.c:46594-46606`).
#[inline]
pub fn GetBitAfterUpgrade(dwCurBit: u32, byTalikCode: u8, byCurLv: u8) -> u32 {
    if byCurLv >= 7 {
        return dwCurBit;
    }
    let shift = 4 * u32::from(byCurLv);
    let cleared = dwCurBit & !(0x0Fu32 << shift);
    cleared | (u32::from(byTalikCode & 0x0F) << shift)
}

/// Native: `GetBitAfterDowngrade` @ `0x140018E90` (RVA `0x18E90`, `.c:46607-46619`).
#[inline]
pub fn GetBitAfterDowngrade(dwCurBit: u32, byCurLv: u8) -> u32 {
    if byCurLv == 0 || byCurLv > 7 {
        return dwCurBit;
    }
    let shift = 4 * u32::from(byCurLv - 1);
    dwCurBit | (0x0Fu32 << shift)
}

/// Deterministic Xorshift64* PRNG for simulation tick upgrade rolls & reproducible unit tests.
#[derive(Debug, Clone)]
pub struct UpgradeRng {
    state: u64,
}

impl UpgradeRng {
    pub fn new(seed: u64) -> Self {
        Self {
            state: if seed == 0 { 0x9E37_79B9_7F4A_7C15 } else { seed },
        }
    }

    #[inline]
    pub fn next_u32(&mut self) -> u32 {
        let mut x = self.state;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        self.state = x;
        ((x.wrapping_mul(0x2545_F491_4F6C_DD1D)) >> 32) as u32
    }
}

/// Native: `class CItemBox` (`g_ItemBox[5064]` @ `.c:158431-158544`).
#[derive(Debug, Clone)]
pub struct CItemBox {
    pub m_wBoxIndex: u16,
    pub m_bLive: bool,
    pub m_Item: _STORAGE_LIST_db_con,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwOwnerSerial: u32,
    pub m_wOwnerIndex: u16,
    pub m_idThrower: _CHRID,
    pub m_byThrowerRaceCode: u8,
    pub m_byCreateCode: u8,
    pub m_byStateCode: u8,
    pub m_bHide: bool,
    pub m_u64OwnerUnlockTick: u64,
    pub m_u64ExpireTick: u64,
}

impl CItemBox {
    pub fn empty(index: u16) -> Self {
        Self {
            m_wBoxIndex: index,
            m_bLive: false,
            m_Item: _STORAGE_LIST_db_con::default(),
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
            m_dwOwnerSerial: u32::MAX,
            m_wOwnerIndex: u16::MAX,
            m_idThrower: _CHRID::default(),
            m_byThrowerRaceCode: 0xFF,
            m_byCreateCode: 0,
            m_byStateCode: 0,
            m_bHide: false,
            m_u64OwnerUnlockTick: 0,
            m_u64ExpireTick: 0,
        }
    }

    /// Native: `CItemBox::IsTakeRight`
    #[inline]
    pub fn IsTakeRight(&self, taker_serial: u32, cur_tick: u64) -> bool {
        self.m_byStateCode != 0
            || self.m_dwOwnerSerial == u32::MAX
            || self.m_dwOwnerSerial == taker_serial
            || cur_tick >= self.m_u64OwnerUnlockTick
    }

    pub fn to_create_packet(&self) -> _itembox_create_zocl {
        _itembox_create_zocl {
            byItemTableCode: self.m_Item.m_byTableCode,
            wItemRecIndex: self.m_Item.m_wItemIndex,
            byAmount: self.m_Item.m_dwDur.min(255) as u8,
            wBoxIndex: self.m_wBoxIndex,
            dwOwerSerial: self.m_dwOwnerSerial,
            idDumber: self.m_idThrower,
            byState: self.m_byStateCode,
            zPos: float_to_short3(self.m_fCurPos),
            byThrowerRace: self.m_byThrowerRaceCode,
        }
    }
}

#[inline]
fn dist3(a: [f32; 3], b: [f32; 3]) -> f32 {
    let dx = a[0] - b[0];
    let dy = a[1] - b[1];
    let dz = a[2] - b[2];
    (dx * dx + dy * dy + dz * dz).sqrt()
}

impl CMainThread {
    /// Computes native upgrade success threshold out of `100,000` (`0x186A0`).
    /// Native: `CPlayer::pc_UpgradeItem` @ `0x14007BA10` (`.c:88935-89008`).
    pub fn compute_upgrade_total_rate_100k(
        byItemGrade: u8,
        byUgrLv: u8,
        byEquipLv: u8,
        jewel_values: &[Option<f32>; 4],
    ) -> u32 {
        if byUgrLv >= 7 {
            return 0;
        }
        let g = usize::from(byItemGrade.min(10));
        let u = usize::from(byUgrLv);
        let mut fRate = 0.0f32;
        for j in jewel_values {
            fRate += j.unwrap_or(0.125f32);
        }
        let base = S_DW_ITEM_UPG_SUC_RATE[g][u] as f32;
        let mut total = ((base * fRate / 4.0) * 100.0) as u32;
        if byEquipLv > 0 {
            total = ((total as f32) * (30.0 / f32::from(byEquipLv))) as u32;
        }
        total
    }

    /// Native: `CPlayer::pc_UpgradeItem` @ `0x14007BA10` (`[7, 17]` -> `[7, 18]`).
    pub fn pc_UpgradeItem(
        &mut self,
        slot: u16,
        req: &_upgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if req.byJewelNum > 4 {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 7 }.encode(),
            ));
            return;
        }

        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        if !player.m_bMapIn || !player.m_bLive || player.m_DTrade.m_bTrading {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 13 }.encode(),
            ));
            return;
        }
        let target_opt = match req.m_posUpgItem.byStorageCode {
            STORAGE_POS_INVEN => player
                .m_dbInven
                .GetPtrFromSerial(req.m_posUpgItem.wItemSerial)
                .cloned(),
            STORAGE_POS_EQUIP => player
                .m_dbEquip
                .GetPtrFromSerial(req.m_posUpgItem.wItemSerial)
                .cloned(),
            _ => None,
        };
        let Some(dst_item) = target_opt else {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 5 }.encode(),
            ));
            return;
        };
        if dst_item.m_bLock {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 13 }.encode(),
            ));
            return;
        }
        if dst_item.m_byTableCode > 7 {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 9 }.encode(),
            ));
            return;
        }
        let lim_sock = GetItemUpgLimSocket(dst_item.m_dwLv);
        let cur_ugr_lv = GetItemUpgedLv(dst_item.m_dwLv);
        if lim_sock == 0 {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 9 }.encode(),
            ));
            return;
        }
        if cur_ugr_lv >= lim_sock {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 10 }.encode(),
            ));
            return;
        }

        let Some(talik_prop) = player
            .m_dbInven
            .GetPtrFromSerial(req.m_posTalik.wItemSerial)
            .cloned()
        else {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 1 }.encode(),
            ));
            return;
        };
        if talik_prop.m_byTableCode != 18 || talik_prop.m_bLock {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 2 }.encode(),
            ));
            return;
        }
        let Some(tool_prop) = player
            .m_dbInven
            .GetPtrFromSerial(req.m_posToolItem.wItemSerial)
            .cloned()
        else {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 3 }.encode(),
            ));
            return;
        };
        if tool_prop.m_byTableCode != 11 || tool_prop.m_bLock {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 4 }.encode(),
            ));
            return;
        }

        // Validate distinct Jewels & resolve ItemUpgrade.dat parameters
        let mut jewel_props = Vec::with_capacity(usize::from(req.byJewelNum));
        let mut jewel_vals = [None; 4];
        for (jv, jewel_pos) in jewel_vals
            .iter_mut()
            .zip(req.m_posUpgJewel.iter())
            .take(usize::from(req.byJewelNum))
        {
            let jser = jewel_pos.wItemSerial;
            let Some(jp) = player.m_dbInven.GetPtrFromSerial(jser).cloned() else {
                out.push(Self::frame_for_slot(
                    slot,
                    _upgrade_item_result_zocl { byErrCode: 6 }.encode(),
                ));
                return;
            };
            if jp.m_byTableCode != 18
                || jp.m_bLock
                || jp.m_wSerial == talik_prop.m_wSerial
                || jewel_props
                    .iter()
                    .any(|prev: &_STORAGE_LIST_db_con| prev.m_wSerial == jp.m_wSerial || prev.m_wItemIndex == jp.m_wItemIndex)
            {
                out.push(Self::frame_for_slot(
                    slot,
                    _upgrade_item_result_zocl { byErrCode: 7 }.encode(),
                ));
                return;
            }
            let jval = self
                .data_tables
                .as_ref()
                .and_then(|t| t.get_upgrade_record_by_res_index(jp.m_wItemIndex))
                .map(|u| u.m_fJewelFieldValue)
                .unwrap_or(0.5f32);
            *jv = Some(jval);
            jewel_props.push(jp);
        }

        let (talik_idx, compat) = if let Some(ref tables) = self.data_tables {
            if let Some(u) = tables.get_upgrade_record_by_res_index(talik_prop.m_wItemIndex) {
                (u.m_dwIndex as u8, u.m_dwIndex < 13 && u.allows_table_code(dst_item.m_byTableCode))
            } else {
                (0xFF, false)
            }
        } else {
            ((talik_prop.m_wItemIndex & 0x0F) as u8, (talik_prop.m_wItemIndex & 0x0F) < 13)
        };
        if !compat {
            out.push(Self::frame_for_slot(
                slot,
                _upgrade_item_result_zocl { byErrCode: 11 }.encode(),
            ));
            return;
        }

        let (item_grade, equip_lv) = self
            .data_tables
            .as_ref()
            .and_then(|t| t.get_item_proto(dst_item.m_byTableCode, dst_item.m_wItemIndex))
            .map(|p| (p.item_grade, p.level_lim))
            .unwrap_or((0, 30));

        let total_rate =
            Self::compute_upgrade_total_rate_100k(item_grade, cur_ugr_lv, equip_lv, &jewel_vals);
        let roll_100k = self.m_UpgradeRng.next_u32() % 100_000;
        let destroy_roll = self.m_UpgradeRng.next_u32() % 10_000;
        let wipe_roll = self.m_UpgradeRng.next_u32() % 10_000;

        let mut changed_equip_part: Option<u8> = None;
        let result_code: u8 = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, talik_prop.m_byStorageIndex, -1);
            for jp in &jewel_props {
                let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, jp.m_byStorageIndex, -1);
            }

            let force_succ = player.m_bCheat_100SuccMake;
            if force_succ || total_rate > roll_100k {
                let new_upt = GetBitAfterUpgrade(dst_item.m_dwLv, talik_idx, cur_ugr_lv);
                let container = if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                    &mut player.m_dbEquip
                } else {
                    &mut player.m_dbInven
                };
                if let Some(target_mut) = container.GetPtrFromSerialMut(dst_item.m_wSerial) {
                    target_mut.m_dwLv = new_upt;
                }
                if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                    player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                    player.Emb_EquipLink();
                    changed_equip_part = Some(dst_item.m_byTableCode);
                }
                0
            } else {
                let g = usize::from(item_grade.min(10));
                let u = usize::from(cur_ugr_lv);
                if destroy_roll < S_DW_ITEM_MISS_RATE[g][u] {
                    let _ = player.Emb_DelStorage(
                        req.m_posUpgItem.byStorageCode,
                        dst_item.m_byStorageIndex,
                    );
                    out.push(Self::frame_for_slot(
                        slot,
                        _delete_storage_inform_zocl {
                            byStorageCode: req.m_posUpgItem.byStorageCode,
                            wSerial: dst_item.m_wSerial,
                        }
                        .encode(),
                    ));
                    if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                        player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                        player.Emb_EquipLink();
                        changed_equip_part = Some(dst_item.m_byTableCode);
                    }
                    102
                } else if wipe_roll < S_DW_TALIK_MISS_RATE[g][u] {
                    let wiped = GetBitAfterSetLimSocket(lim_sock);
                    let container = if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                        &mut player.m_dbEquip
                    } else {
                        &mut player.m_dbInven
                    };
                    if let Some(target_mut) = container.GetPtrFromSerialMut(dst_item.m_wSerial) {
                        target_mut.m_dwLv = wiped;
                    }
                    if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                        player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                        player.Emb_EquipLink();
                        changed_equip_part = Some(dst_item.m_byTableCode);
                    }
                    101
                } else {
                    100
                }
            }
        };

        out.push(Self::frame_for_slot(
            slot,
            _upgrade_item_result_zocl {
                byErrCode: result_code,
            }
            .encode(),
        ));
        if let Some(byPart) = changed_equip_part {
            self.SendMsg_EquipPartChange(slot, byPart, out);
        }
    }

    /// Native: `CPlayer::pc_DowngradeItem` @ `0x14007D100` (`[7, 19]` -> `[7, 20]`).
    pub fn pc_DowngradeItem(
        &mut self,
        slot: u16,
        req: &_downgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let is_restoration = |res_idx: u16| -> bool {
            self.data_tables
                .as_ref()
                .map(|t| {
                    t.get_upgrade_record_by_res_index(res_idx)
                        .is_some_and(|u| u.m_nDataEffect == 14)
                })
                .unwrap_or(true)
        };

        let mut changed_equip_part: Option<u8> = None;
        let byErrCode: u8 = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let dst_opt = match req.m_posUpgItem.byStorageCode {
                STORAGE_POS_INVEN => player
                    .m_dbInven
                    .GetPtrFromSerial(req.m_posUpgItem.wItemSerial)
                    .cloned(),
                STORAGE_POS_EQUIP => player
                    .m_dbEquip
                    .GetPtrFromSerial(req.m_posUpgItem.wItemSerial)
                    .cloned(),
                _ => None,
            };
            let Some(dst) = dst_opt else {
                out.push(Self::frame_for_slot(
                    slot,
                    _downgrade_item_result_zocl { byErrCode: 5 }.encode(),
                ));
                return;
            };
            let cur_lv = GetItemUpgedLv(dst.m_dwLv);
            if dst.m_bLock {
                13
            } else if dst.m_byTableCode > 7 {
                9
            } else if cur_lv == 0 {
                12
            } else {
                let Some(talik) = player
                    .m_dbInven
                    .GetPtrFromSerial(req.m_posTalik.wItemSerial)
                    .cloned()
                else {
                    out.push(Self::frame_for_slot(
                        slot,
                        _downgrade_item_result_zocl { byErrCode: 1 }.encode(),
                    ));
                    return;
                };
                let Some(tool) = player
                    .m_dbInven
                    .GetPtrFromSerial(req.m_posToolItem.wItemSerial)
                    .cloned()
                else {
                    out.push(Self::frame_for_slot(
                        slot,
                        _downgrade_item_result_zocl { byErrCode: 3 }.encode(),
                    ));
                    return;
                };
                if talik.m_byTableCode != 18 || talik.m_bLock || !is_restoration(talik.m_wItemIndex)
                {
                    2
                } else if tool.m_byTableCode != 11 || tool.m_bLock {
                    4
                } else {
                    let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, talik.m_byStorageIndex, -1);
                    let down = GetBitAfterDowngrade(dst.m_dwLv, cur_lv);
                    let container = if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                        &mut player.m_dbEquip
                    } else {
                        &mut player.m_dbInven
                    };
                    if let Some(target_mut) = container.GetPtrFromSerialMut(dst.m_wSerial) {
                        target_mut.m_dwLv = down;
                    }
                    if req.m_posUpgItem.byStorageCode == STORAGE_POS_EQUIP {
                        player.m_wEquipVer = player.m_wEquipVer.wrapping_add(1).max(1);
                        player.Emb_EquipLink();
                        changed_equip_part = Some(dst.m_byTableCode);
                    }
                    0
                }
            }
        };

        out.push(Self::frame_for_slot(
            slot,
            _downgrade_item_result_zocl { byErrCode }.encode(),
        ));
        if let Some(byPart) = changed_equip_part {
            self.SendMsg_EquipPartChange(slot, byPart, out);
        }
    }

    /// Native: `CreateItemBox` @ `0x14010F840` (`CItemBox::SendMsg_Create` @ `0x14010F3D0`, `[3, 20]`).
    #[allow(clippy::too_many_arguments)]
    pub fn CreateItemBox(
        &mut self,
        item: _STORAGE_LIST_db_con,
        owner_slot: Option<u16>,
        owner_serial: Option<u32>,
        thrower: _CHRID,
        thrower_race: u8,
        create_code: u8,
        map_index: u16,
        pos: [f32; 3],
        b_hide: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        let idx = self.m_ItemBoxes.iter().position(|b| !b.m_bLive)?;
        let box_idx = idx as u16;
        let now = self.tick_count;
        let owner_lock = if owner_serial.is_some() {
            now + ITEMBOX_OWNER_LOCK_TICKS
        } else {
            now
        };
        let state_code = if owner_serial.is_some() { 0 } else { 1 };
        let bx = CItemBox {
            m_wBoxIndex: box_idx,
            m_bLive: true,
            m_Item: item,
            m_wMapIndex: map_index,
            m_fCurPos: pos,
            m_dwOwnerSerial: owner_serial.unwrap_or(u32::MAX),
            m_wOwnerIndex: owner_slot.unwrap_or(u16::MAX),
            m_idThrower: thrower,
            m_byThrowerRaceCode: thrower_race,
            m_byCreateCode: create_code,
            m_byStateCode: state_code,
            m_bHide: b_hide,
            m_u64OwnerUnlockTick: owner_lock,
            m_u64ExpireTick: now + ITEMBOX_EXPIRE_TICKS,
        };
        let pkt = bx.to_create_packet();
        self.m_ItemBoxes[idx] = bx;

        if b_hide {
            if let Some(oslot) = owner_slot {
                out.push(Self::frame_for_slot(oslot, pkt.encode()));
            }
        } else if let Some(cmd) = self.circle_report_for_map_pos(map_index, pos, None, pkt.encode())
        {
            out.push(cmd);
        }
        Some(box_idx)
    }

    /// Periodic tick loop for `g_ItemBox[5064]` unlocking owner priority & expiring stale ground loot.
    pub fn OnLoop_ItemBoxes(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.tick_count;
        let mut expired: Vec<(u16, u16, [f32; 3])> = Vec::new();
        for bx in &mut self.m_ItemBoxes {
            if !bx.m_bLive {
                continue;
            }
            if bx.m_byStateCode == 0 && now >= bx.m_u64OwnerUnlockTick {
                bx.m_byStateCode = 1;
            }
            if now >= bx.m_u64ExpireTick {
                bx.m_bLive = false;
                expired.push((bx.m_wBoxIndex, bx.m_wMapIndex, bx.m_fCurPos));
            }
        }
        for (wIndex, map_idx, pos) in expired {
            let pkt = _itembox_destroy_zocl { wIndex }.encode();
            if let Some(cmd) = self.circle_report_for_map_pos(map_idx, pos, None, pkt) {
                out.push(cmd);
            }
        }
    }

    /// Native: `CPlayer::pc_ThrowStorageItem` @ `0x14007E500` (`[7, 5]` -> `[7, 6]` + `[3, 20]`).
    pub fn pc_ThrowStorageItem(
        &mut self,
        slot: u16,
        pos_req: _STORAGE_POS_INDIV,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (dropped_opt, map_idx, pos, thrower, race) = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let container = match pos_req.byStorageCode {
                STORAGE_POS_INVEN => &player.m_dbInven,
                STORAGE_POS_EQUIP => &player.m_dbEquip,
                STORAGE_POS_EMBELLISH => &player.m_dbEmbellish,
                _ => {
                    out.push(Self::frame_for_slot(
                        slot,
                        _throw_storage_result_zocl { byErrCode: 2 }.encode(),
                    ));
                    return;
                }
            };
            let Some(item) = container.GetPtrFromSerial(pos_req.wItemSerial).cloned() else {
                out.push(Self::frame_for_slot(
                    slot,
                    _throw_storage_result_zocl { byErrCode: 2 }.encode(),
                ));
                return;
            };
            let (_, groundable, _, _, _) = Self::item_proto_flags(
                self.data_tables.as_deref(),
                item.m_byTableCode,
                item.m_wItemIndex,
            );
            if item.m_bLock || !groundable {
                out.push(Self::frame_for_slot(
                    slot,
                    _throw_storage_result_zocl { byErrCode: 4 }.encode(),
                ));
                return;
            }
            let removed = if IsOverLapItem(item.m_byTableCode)
                && pos_req.byNum > 0
                && u64::from(pos_req.byNum) < item.m_dwDur
            {
                let drop_amt = u64::from(pos_req.byNum);
                let _ = player.Emb_AlterDurPoint(
                    pos_req.byStorageCode,
                    item.m_byStorageIndex,
                    -(drop_amt as i64),
                );
                let mut partial = item.clone();
                partial.m_dwDur = drop_amt;
                Some(partial)
            } else {
                player.Emb_DelStorage(pos_req.byStorageCode, item.m_byStorageIndex)
            };
            (
                removed,
                player.m_wMapIndex,
                player.m_fCurPos,
                _CHRID {
                    byID: 0,
                    wIndex: slot,
                    dwSerial: player.m_dwAvatorSerial,
                },
                player.race_index(),
            )
        };

        if let Some(dropped) = dropped_opt {
            out.push(Self::frame_for_slot(
                slot,
                _throw_storage_result_zocl { byErrCode: 0 }.encode(),
            ));
            let _ = self.CreateItemBox(
                dropped,
                None,
                None,
                thrower,
                race,
                1,
                map_idx,
                pos,
                false,
                out,
            );
        }
    }

    /// Native: `CNetworkEX::UseFireCrackerItemRequest` @ `0x140161D50` (`.exe.c:194924-194971`)
    /// + `CPlayer::pc_UseFireCracker` @ `0x14007EC50` (`.exe.c:89944-90008`).
    ///
    /// Consumes 1 firecracker (`table_code == 32`, `FIRECRACKER.dat`), replies with `[7, 38]`
    /// `_use_fire_cracker_item_result_zocl`, and broadcasts `[7, 39]` `_use_fire_cracker_item_inform_zocl`
    /// to surrounding AOI peers via `CircleReport`.
    pub fn pc_UseFireCrackerItem(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_use_fire_cracker_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= zs_protocol::MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let result: Result<(u32, u16), i8> = {
            let player = &mut self.players[idx];
            if !player.m_bLive {
                Err(-2)
            } else if player.m_MountedUnitSlot.is_some() {
                Err(-5)
            } else if player.calc_sfcont_modifiers().stunned {
                Err(-6)
            } else if let Some(item) = player.m_dbInven.GetPtrFromSerial(req.wSerial).cloned() {
                if item.m_byTableCode != 32 {
                    Err(-7)
                } else if item.m_bLock {
                    Err(-8)
                } else {
                    let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, item.m_byStorageIndex, -1);
                    Ok((player.m_dwAvatorSerial, item.m_wItemIndex))
                }
            } else {
                Err(-7)
            }
        };

        match result {
            Ok((user_serial, item_index)) => {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_use_fire_cracker_item_result_zocl {
                        cRet: 0,
                        wSerial: req.wSerial,
                    }
                    .encode(),
                ));
                let aoi = self.current_aoi_for_slot(slot);
                out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: zs_protocol::item_wire::_use_fire_cracker_item_inform_zocl {
                        dwUserObjSerial: user_serial,
                        wItemIndex: item_index,
                    }
                    .encode(),
                });
            }
            Err(err_code) => {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_use_fire_cracker_item_result_zocl {
                        cRet: err_code,
                        wSerial: req.wSerial,
                    }
                    .encode(),
                ));
            }
        }
    }

    /// Native: `CPlayer::pc_TakeGroundingItem` @ `0x14007D7E0` (`[7, 2]` -> `[7, 3]` / `[7, 4]` + `[3, 28]`).
    pub fn pc_TakeGroundingItem(
        &mut self,
        slot: u16,
        req: _itembox_take_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.tick_count;
        let Some(bx) = self.m_ItemBoxes.get(usize::from(req.wItemBoxIndex)).cloned() else {
            out.push(Self::frame_for_slot(
                slot,
                _itembox_take_new_result_zocl {
                    sErrorCode: 4,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        if !bx.m_bLive {
            out.push(Self::frame_for_slot(
                slot,
                _itembox_take_new_result_zocl {
                    sErrorCode: 4,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }

        let mut destroy_broadcast: Option<(u16, [f32; 3])> = None;
        {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            if now.saturating_sub(player.m_u64LastTakeItemTick) < 8 {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 9,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if !bx.IsTakeRight(player.m_dwAvatorSerial, now) {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 5,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if bx.m_wMapIndex != player.m_wMapIndex
                || dist3(bx.m_fCurPos, player.m_fCurPos) > MAX_LOOT_PICKUP_DIST
            {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 6,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if bx.m_Item.m_byTableCode == 19 {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 8,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }

            // Stack merge path (`wAddSerial != 0xFFFF`)
            if req.wAddSerial != INVALID_ITEM_SERIAL && IsOverLapItem(bx.m_Item.m_byTableCode) {
                if let Some(existing) = player.m_dbInven.GetPtrFromSerial(req.wAddSerial).cloned() {
                    if existing.m_byTableCode == bx.m_Item.m_byTableCode
                        && existing.m_wItemIndex == bx.m_Item.m_wItemIndex
                        && existing.m_dwDur + bx.m_Item.m_dwDur <= MAX_OVERLAP_STACK
                    {
                        let (_, new_amt) = player
                            .Emb_AlterDurPoint(
                                STORAGE_POS_INVEN,
                                existing.m_byStorageIndex,
                                bx.m_Item.m_dwDur as i64,
                            )
                            .unwrap_or((existing.m_wSerial, existing.m_dwDur));
                        player.m_u64LastTakeItemTick = now;
                        self.m_ItemBoxes[usize::from(req.wItemBoxIndex)].m_bLive = false;
                        destroy_broadcast = Some((bx.m_wMapIndex, bx.m_fCurPos));
                        out.push(Self::frame_for_slot(
                            slot,
                            _itembox_take_add_result_zocl {
                                sErrorCode: 0,
                                wItemSerial: existing.m_wSerial,
                                byAmount: new_amt as u8,
                            }
                            .encode(),
                        ));
                    }
                }
            }

            if destroy_broadcast.is_none() {
                let mut new_item = bx.m_Item.clone();
                new_item.m_wSerial = player.GetNewItemSerial();
                let Some(idx) = player.Emb_AddInven(new_item) else {
                    out.push(Self::frame_for_slot(
                        slot,
                        _itembox_take_new_result_zocl {
                            sErrorCode: 11,
                            ..Default::default()
                        }
                        .encode(),
                    ));
                    return;
                };
                player.m_u64LastTakeItemTick = now;
                self.m_ItemBoxes[usize::from(req.wItemBoxIndex)].m_bLive = false;
                destroy_broadcast = Some((bx.m_wMapIndex, bx.m_fCurPos));
                let stored = &player.m_dbInven.m_pStorageList[usize::from(idx)];
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 0,
                        byItemTableCode: stored.m_byTableCode,
                        wItemIndex: stored.m_wItemIndex,
                        dwCurDurPoint: stored.m_dwDur,
                        dwUptInfo: stored.m_dwLv,
                        wItemSerial: stored.m_wSerial,
                        byCsMethod: stored.m_byCsMethod,
                        dwT: stored.m_dwT,
                    }
                    .encode(),
                ));
            }
        }

        if let Some((map_idx, pos)) = destroy_broadcast {
            let pkt = _itembox_destroy_zocl {
                wIndex: req.wItemBoxIndex,
            }
            .encode();
            if let Some(cmd) = self.circle_report_for_map_pos(map_idx, pos, None, pkt) {
                out.push(cmd);
            }
        }
    }

    /// Native: `CPlayer::pc_MakeItem` (`[7, 15]` -> `[7, 16]`, Milestone S3 `F-COMB`).
    /// Validates tool + all materials BEFORE consuming a single item (anti-dupe invariant).
    pub fn pc_MakeItem(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_make_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_bMapIn || !player.m_bLive || player.m_DTrade.m_bTrading || req.ipMaterials.is_empty() {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 1 }.encode(),
            ));
            return;
        }
        // Verify tool exists and is unlocked
        let Some(tool) = player.m_dbInven.GetPtrFromSerial(req.ipMakeTool.wItemSerial) else {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 2 }.encode(),
            ));
            return;
        };
        if tool.m_bLock {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 2 }.encode(),
            ));
            return;
        }
        // Verify all materials exist, are unlocked, and have sufficient quantity
        let mut mat_indices = Vec::with_capacity(req.ipMaterials.len());
        for m in &req.ipMaterials {
            let Some(inv_i) = player.m_dbInven.find_by_serial(m.wItemSerial) else {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 3 }.encode(),
                ));
                return;
            };
            let item = &player.m_dbInven.m_pStorageList[inv_i];
            let need = u64::from(m.byNum.max(1));
            if !item.m_bLoad || item.m_bLock || item.m_dwDur < need || mat_indices.contains(&inv_i) {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 3 }.encode(),
                ));
                return;
            }
            mat_indices.push(inv_i);
        }
        // Ensure bag has an empty slot for crafted output
        let bag_cap = player.active_inven_capacity();
        if player.m_dbInven.find_empty_slot(bag_cap).is_none() {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 4 }.encode(),
            ));
            return;
        }
        // Atomic consumption of materials + creation of crafted item
        for (idx_pos, m) in mat_indices.iter().zip(req.ipMaterials.iter()) {
            let need = u64::from(m.byNum.max(1));
            let cell = &mut player.m_dbInven.m_pStorageList[*idx_pos];
            let left = cell.m_dwDur.saturating_sub(need);
            if left == 0 {
                cell.clear_preserving_index();
            } else {
                cell.m_dwDur = left;
            }
        }
        let new_serial = player.GetNewItemSerial();
        let crafted = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 6, // Weapon/Crafted output item
            m_wItemIndex: req.wManualIndex,
            m_dwDur: 1,
            m_wSerial: new_serial,
            m_dwLv: GetBitAfterSetLimSocket(4),
            ..Default::default()
        };
        let _ = player.Emb_AddInven(crafted);
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_make_item_result_zocl { byErrCode: 0 }.encode(),
        ));
    }

    /// Native: `CPlayer::pc_CombineItem` (`[7, 28]` -> `[7, 29]`, Milestone S3 `F-COMB`).
    pub fn pc_CombineItem(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_combine_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        const COMBINE_DALANT_FEE: u32 = 10_000;
        if !player.m_bMapIn
            || !player.m_bLive
            || player.m_DTrade.m_bTrading
            || req.ipMaterials.is_empty()
            || player.m_dwDalant < COMBINE_DALANT_FEE
        {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_combine_item_result_zocl {
                    byErrCode: 1,
                    byDlgType: 0,
                    dwDalant: player.m_dwDalant,
                }
                .encode(),
            ));
            return;
        }
        let mut mat_indices = Vec::with_capacity(req.ipMaterials.len());
        for m in &req.ipMaterials {
            let Some(inv_i) = player.m_dbInven.find_by_serial(m.wItemSerial) else {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_combine_item_result_zocl {
                        byErrCode: 2,
                        byDlgType: 0,
                        dwDalant: player.m_dwDalant,
                    }
                    .encode(),
                ));
                return;
            };
            let item = &player.m_dbInven.m_pStorageList[inv_i];
            let need = u64::from(m.byNum.max(1));
            if !item.m_bLoad || item.m_bLock || item.m_dwDur < need || mat_indices.contains(&inv_i) {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_combine_item_result_zocl {
                        byErrCode: 2,
                        byDlgType: 0,
                        dwDalant: player.m_dwDalant,
                    }
                    .encode(),
                ));
                return;
            }
            mat_indices.push(inv_i);
        }
        let bag_cap = player.active_inven_capacity();
        if player.m_dbInven.find_empty_slot(bag_cap).is_none() {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_combine_item_result_zocl {
                    byErrCode: 3,
                    byDlgType: 0,
                    dwDalant: player.m_dwDalant,
                }
                .encode(),
            ));
            return;
        }
        let primary_item = player.m_dbInven.m_pStorageList[mat_indices[0]].clone();
        for (idx_pos, m) in mat_indices.iter().zip(req.ipMaterials.iter()) {
            let need = u64::from(m.byNum.max(1));
            let cell = &mut player.m_dbInven.m_pStorageList[*idx_pos];
            let left = cell.m_dwDur.saturating_sub(need);
            if left == 0 {
                cell.clear_preserving_index();
            } else {
                cell.m_dwDur = left;
            }
        }
        player.m_dwDalant = player.m_dwDalant.saturating_sub(COMBINE_DALANT_FEE);
        let new_serial = player.GetNewItemSerial();
        let combined = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: primary_item.m_byTableCode,
            m_wItemIndex: primary_item.m_wItemIndex,
            m_dwDur: 1,
            m_wSerial: new_serial,
            m_dwLv: primary_item.m_dwLv,
            ..Default::default()
        };
        let _ = player.Emb_AddInven(combined);
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_combine_item_result_zocl {
                byErrCode: 0,
                byDlgType: 0,
                dwDalant: player.m_dwDalant,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_CombineItemEx` (`[7, 32]` -> `[7, 33]`, Hero NPC combination).
    pub fn pc_CombineItemEx(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_combine_ex_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mut inner = Vec::new();
        self.pc_CombineItem(
            slot,
            &zs_protocol::item_wire::_combine_item_request_clzo {
                byMaterialNum: req.byMaterialNum,
                ipMaterials: req.ipMaterials.clone(),
            },
            &mut inner,
        );
        let err = inner
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 7 && frame.type1 == 29 => {
                    frame.payload.first().copied()
                }
                _ => None,
            })
            .unwrap_or(1);
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_combine_ex_item_result_zocl { byErrCode: err }.encode(),
        ));
    }

    /// Native: `CPlayer::pc_CombineItemExAccept` (`[7, 35]` -> `[7, 36]`).
    pub fn pc_CombineItemExAccept(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_combine_ex_item_accept_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let err = if req.byAccept == 1 { 0 } else { 1 };
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_combine_ex_item_accept_result_zocl { byErrCode: err }.encode(),
        ));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn talic_bitpacking_0_to_7_and_downgrade_parity() {
        let mut upt = GetBitAfterSetLimSocket(7);
        assert_eq!(upt, 0x7FFF_FFFF);
        assert_eq!(GetItemUpgLimSocket(upt), 7);
        assert_eq!(GetItemUpgedLv(upt), 0);

        for lv in 0..7u8 {
            upt = GetBitAfterUpgrade(upt, lv * 2 % 13, lv);
            assert_eq!(GetItemUpgedLv(upt), lv + 1);
            assert_eq!(GetTalikFromSocket(upt, lv), lv * 2 % 13);
        }
        assert_eq!(GetItemUpgLimSocket(upt), 7);

        upt = GetBitAfterDowngrade(upt, 7);
        assert_eq!(GetItemUpgedLv(upt), 6);
        assert_eq!(GetTalikFromSocket(upt, 6), 0x0F);
    }

    #[test]
    fn live_bug6_cora_partial_stack_drop_uses_race_index_and_can_be_picked_up() {
        let mut sim = CMainThread::new(crate::SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 3001;
        sim.players[0].m_byRaceCode = 2; // Cora Male -> race_index() == 1
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [100.0, 0.0, 100.0];

        // Add stack of 50 potions (table 13 = overlap item)
        let pot = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 13,
            m_wItemIndex: 1,
            m_dwDur: 50,
            ..Default::default()
        };
        let idx = sim.players[0].Emb_AddInven(pot).expect("add potion stack");
        let serial = sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_wSerial;

        // Drop 10 of 50
        let mut out = Vec::new();
        sim.pc_ThrowStorageItem(
            0,
            _STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_INVEN,
                wItemSerial: serial,
                byNum: 10,
            },
            &mut out,
        );
        // 40 must remain in inventory; 10 on ground with thrower race == 1 (Cora), NOT 2 (Accretia)!
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_dwDur, 40);
        let bx = sim.m_ItemBoxes.iter().find(|b| b.m_bLive).expect("live itembox");
        let box_idx = bx.m_wBoxIndex;
        assert_eq!(bx.m_byThrowerRaceCode, 1);
        assert_eq!(bx.m_Item.m_dwDur, 10);

        // Pick back up into existing stack (after cooldown tick advance)
        sim.tick_count += 20;
        out.clear();
        sim.pc_TakeGroundingItem(
            0,
            _itembox_take_request_clzo {
                wItemBoxIndex: box_idx,
                wAddSerial: serial,
            },
            &mut out,
        );
        assert!(!sim.m_ItemBoxes[usize::from(box_idx)].m_bLive);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_dwDur, 50);
    }
}
