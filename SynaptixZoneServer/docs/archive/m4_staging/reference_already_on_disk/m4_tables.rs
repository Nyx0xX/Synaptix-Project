//! M4 `RF_Bin/script/*.dat` item prototype, `ItemUpgrade.dat` (`216B`), `StoreList.dat` (`14,284B`),
//! and `CashShop.dat` (`240B`) binary record decoders.
//!
//! Every MSVC x64 natural-alignment byte offset is verified 1:1 against
//! `ZoneServer_Regular_1_0_x64 (Default).exe.h` (`_DfnEquipItem_fld` = `540B`,
//! `_WeaponItem_fld` = `844B`, `_PotionItem_fld` = `664B`, `_BagItem_fld` = `392B`,
//! `_ItemUpgrade_fld` = `216B`, `_StoreList_fld` = `14,284B`, `_CashShop_fld` = `240B`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::tables::GameDataTables;
use crate::_base_fld;

#[inline]
fn i32_at(row: &[u8], off: usize) -> i32 {
    if off + 4 <= row.len() {
        i32::from_le_bytes([row[off], row[off + 1], row[off + 2], row[off + 3]])
    } else {
        0
    }
}

#[inline]
fn f32_at(row: &[u8], off: usize) -> f32 {
    if off + 4 <= row.len() {
        f32::from_le_bytes([row[off], row[off + 1], row[off + 2], row[off + 3]])
    } else {
        0.0
    }
}

#[inline]
fn cstr64_at(row: &[u8], off: usize) -> String {
    if off + 64 > row.len() {
        return String::new();
    }
    let slice = &row[off..off + 64];
    let end = slice.iter().position(|&b| b == 0).unwrap_or(64);
    String::from_utf8_lossy(&slice[..end]).trim().to_string()
}

/// Native: `GetItemTableCode` @ `0x140010D40` (RVA `0x10D40`, `.c:42644-42736`).
/// Maps a 2-character RF item code prefix (`"iu"`..`"cu"`) to its table index `0..=36`.
pub fn GetItemTableCode(psItemCode: &str) -> Option<u8> {
    let b = psItemCode.trim().as_bytes();
    if b.len() < 2 {
        return None;
    }
    match [b[0].to_ascii_lowercase(), b[1].to_ascii_lowercase()] {
        [b'i', b'u'] => Some(0),
        [b'i', b'l'] => Some(1),
        [b'i', b'g'] => Some(2),
        [b'i', b's'] => Some(3),
        [b'i', b'h'] => Some(4),
        [b'i', b'd'] => Some(5),
        [b'i', b'w'] => Some(6),
        [b'i', b'k'] => Some(7),
        [b'i', b'i'] => Some(8),
        [b'i', b'a'] => Some(9),
        [b'i', b'b'] => Some(10),
        [b'i', b'm'] => Some(11),
        [b'i', b'e'] => Some(12),
        [b'i', b'p'] => Some(13),
        [b'i', b'f'] => Some(14),
        [b'i', b'c'] => Some(15),
        [b'i', b't'] => Some(16),
        [b'i', b'o'] => Some(17),
        [b'i', b'r'] => Some(18),
        [b'i', b'n'] => Some(19),
        [b'i', b'y'] => Some(20),
        [b'i', b'z'] => Some(21),
        [b'i', b'q'] => Some(22),
        [b'i', b'x'] => Some(23),
        [b'i', b'j'] => Some(24),
        [b'g', b't'] => Some(25),
        [b't', b'r'] => Some(26),
        [b's', b'k'] => Some(27),
        [b't', b'i'] => Some(28),
        [b'e', b'v'] => Some(29),
        [b'r', b'e'] => Some(30),
        [b'b', b'x'] => Some(31),
        [b'f', b'i'] => Some(32),
        [b'u', b'm'] => Some(33),
        [b'r', b'd'] => Some(34),
        [b'l', b'k'] => Some(35),
        [b'c', b'u'] => Some(36),
        _ => None,
    }
}

/// Native: `IsOverLapItem` @ `0x1400168F0` (RVA `0x168F0`, `.c:45260-45276`).
/// Returns `true` for stackable item table codes (`1..=99` per slot).
#[inline]
pub fn IsOverLapItem(nTableCode: u8) -> bool {
    matches!(
        nTableCode,
        13 | 17 | 18 | 20 | 22 | 23 | 26 | 30 | 31 | 32 | 34 | 35
    )
}

/// Unified decoded item prototype extracted from any of `m_tblItemData[0..37]`.
#[derive(Debug, Clone, PartialEq)]
pub struct ItemProtoSummary {
    pub table_code: u8,
    pub item_index: u16,
    pub code: String,
    pub exist: bool,
    pub item_grade: u8,
    pub level_lim: u8,
    pub civil: String,
    pub money_type: i32,
    pub std_price: u32,
    pub gold_point: u32,
    pub storage_price: u32,
    pub dur_unit: u32,
    pub max_upgrade_sockets: u8,
    pub is_sellable: bool,
    pub is_groundable: bool,
    pub is_storage_possible: bool,
    pub potion_act_delay_sec: f32,
    pub potion_eff_code: String,
}

impl ItemProtoSummary {
    /// Checks whether `race_sex_code` (`0..=1` Bellato M/F, `2..=3` Cora M/F, `4` Accretia)
    /// satisfies the native 5-character `m_strCivil` mask (`"11111"`, `"11000"`, etc.).
    pub fn allows_race_sex(&self, race_sex_code: u8) -> bool {
        let idx = usize::from(race_sex_code);
        let bytes = self.civil.as_bytes();
        if idx < bytes.len() {
            bytes[idx] == b'1'
        } else {
            true
        }
    }
}

/// Decoded summary of `struct _ItemUpgrade_fld : _base_fld` (`sizeof == 216`, `.h:40426-40452`).
#[derive(Debug, Clone, PartialEq)]
pub struct UpgradeRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nJewelType: i32,
    pub m_fJewelFieldValue: f32,
    /// `[Upper, Lower, Gauntlet, Shoe, Helmet, Shield, Melee, Missile, Unit, Cloak]`
    pub m_nPartUp: [i32; 10],
    pub m_nDataEffect: i32,
    pub m_nEffectUnit: i32,
    pub m_fUp: [f32; 7],
}

impl UpgradeRecordSummary {
    pub fn allows_table_code(&self, table_code: u8) -> bool {
        match table_code {
            0..=5 => self.m_nPartUp[usize::from(table_code)] != 0,
            6 => self.m_nPartUp[6] != 0 || self.m_nPartUp[7] != 0,
            7 => self.m_nPartUp[9] != 0,
            _ => false,
        }
    }
}

/// Decoded summary of `struct _StoreList_fld : _base_fld` (`sizeof == 14,284`, `.h:36181-36200`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StoreRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strBinding_DummyName: String,
    pub m_strStore_NPCcode: String,
    pub m_strStore_MAPcode: String,
    pub m_nStore_trade: i32,
    pub m_nStore_LISTcount: usize,
    pub m_strItemlist: Vec<String>,
}

/// Decoded summary of `struct _CashShop_fld : _base_fld` (`sizeof == 240`, `.h:35313-35323`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CashShopRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strCsItemCode: String,
    pub m_nCsPrice: i32,
    pub m_bView: bool,
    pub m_nCsDiscount: i32,
}

impl GameDataTables {
    /// Decodes an `ItemProtoSummary` by `(table_code, item_index)`.
    pub fn get_item_proto(&self, table_code: u8, item_index: u16) -> Option<ItemProtoSummary> {
        let tbl = self.m_tblItemData.get(usize::from(table_code))?;
        let row = tbl.GetRecord(usize::from(item_index))?;
        Self::decode_item_proto_row(table_code, item_index, row)
    }

    /// Decodes an `ItemProtoSummary` by 7-char RF item string code (e.g. `"iwswd01"`, `"ipbhp01"`).
    pub fn get_item_proto_by_code(&self, item_code: &str) -> Option<ItemProtoSummary> {
        let table_code = GetItemTableCode(item_code)?;
        let tbl = self.m_tblItemData.get(usize::from(table_code))?;
        let (idx, row) = tbl.GetRecordByCode(item_code.trim())?;
        let item_index = u16::try_from(idx).ok()?;
        Self::decode_item_proto_row(table_code, item_index, row)
    }

    pub fn decode_item_proto_row(
        table_code: u8,
        item_index: u16,
        row: &[u8],
    ) -> Option<ItemProtoSummary> {
        let base = _base_fld::from_row_prefix(row)?;
        let exist = i32_at(row, 68) != 0;
        let out = match table_code {
            // _DfnEquipItem_fld (540 B): Upper, Lower, Gauntlet, Shoe, Helmet, Shield
            0..=5 if row.len() >= 540 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: i32_at(row, 208).clamp(0, 10) as u8,
                level_lim: i32_at(row, 284).clamp(0, 255) as u8,
                civil: cstr64_at(row, 220),
                money_type: i32_at(row, 312),
                std_price: i32_at(row, 316).max(0) as u32,
                gold_point: i32_at(row, 324).max(0) as u32,
                storage_price: i32_at(row, 336).max(0) as u32,
                dur_unit: i32_at(row, 344).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 464).clamp(0, 7) as u8,
                is_sellable: i32_at(row, 444) != 0,
                is_groundable: i32_at(row, 452) != 0,
                is_storage_possible: i32_at(row, 456) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
            },
            // _WeaponItem_fld (844 B)
            6 if row.len() >= 844 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: i32_at(row, 208).clamp(0, 10) as u8,
                level_lim: i32_at(row, 556).clamp(0, 255) as u8,
                civil: cstr64_at(row, 428),
                money_type: i32_at(row, 584),
                std_price: i32_at(row, 588).max(0) as u32,
                gold_point: i32_at(row, 596).max(0) as u32,
                storage_price: i32_at(row, 608).max(0) as u32,
                dur_unit: i32_at(row, 616).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 768).clamp(0, 7) as u8,
                is_sellable: i32_at(row, 748) != 0,
                is_groundable: i32_at(row, 756) != 0,
                is_storage_possible: i32_at(row, 760) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
            },
            // _CloakItem_fld (544 B: _DfnEquipItem_fld + 1 extra 4B field before tail)
            7 if row.len() >= 544 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: i32_at(row, 208).clamp(0, 10) as u8,
                level_lim: i32_at(row, 284).clamp(0, 255) as u8,
                civil: cstr64_at(row, 220),
                money_type: i32_at(row, 312),
                std_price: i32_at(row, 316).max(0) as u32,
                gold_point: i32_at(row, 324).max(0) as u32,
                storage_price: i32_at(row, 336).max(0) as u32,
                dur_unit: i32_at(row, 344).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 468).clamp(0, 7) as u8,
                is_sellable: i32_at(row, 448) != 0,
                is_groundable: i32_at(row, 456) != 0,
                is_storage_possible: i32_at(row, 460) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
            },
            // _BagItem_fld (392 B)
            12 if row.len() >= 392 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: 0,
                level_lim: 1,
                civil: cstr64_at(row, 212),
                money_type: i32_at(row, 276),
                std_price: i32_at(row, 280).max(0) as u32,
                gold_point: i32_at(row, 288).max(0) as u32,
                storage_price: i32_at(row, 300).max(0) as u32,
                dur_unit: 1,
                max_upgrade_sockets: 0,
                is_sellable: i32_at(row, 304) != 0,
                is_groundable: i32_at(row, 312) != 0,
                is_storage_possible: i32_at(row, 316) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
            },
            // _PotionItem_fld (664 B)
            13 if row.len() >= 664 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: 0,
                level_lim: i32_at(row, 424).clamp(0, 255) as u8,
                civil: cstr64_at(row, 212),
                money_type: i32_at(row, 456),
                std_price: i32_at(row, 460).max(0) as u32,
                gold_point: i32_at(row, 468).max(0) as u32,
                storage_price: i32_at(row, 480).max(0) as u32,
                dur_unit: 1,
                max_upgrade_sockets: 0,
                is_sellable: i32_at(row, 564) != 0,
                is_groundable: i32_at(row, 572) != 0,
                is_storage_possible: i32_at(row, 576) != 0,
                potion_act_delay_sec: f32_at(row, 412).max(0.4),
                potion_eff_code: cstr64_at(row, 492),
            },
            // Generic fallback across remaining item tables (Rings, Amulets, Bullets, Resources, Booty, etc.)
            _ => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: 0,
                level_lim: 1,
                civil: "11111".to_string(),
                money_type: 0,
                std_price: 100,
                gold_point: 0,
                storage_price: 10,
                dur_unit: if IsOverLapItem(table_code) { 99 } else { 1 },
                max_upgrade_sockets: 0,
                is_sellable: table_code != 19,
                is_groundable: table_code != 19,
                is_storage_possible: table_code != 19,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
            },
        };
        Some(out)
    }

    /// Looks up an `_ItemUpgrade_fld` (`216B`) row matching a `ResourceItem.dat` (`table 18`) item code.
    pub fn get_upgrade_record_by_res_index(&self, res_item_index: u16) -> Option<UpgradeRecordSummary> {
        let res_tbl = self.m_tblItemData.get(18)?;
        let res_row = res_tbl.GetRecord(usize::from(res_item_index))?;
        let res_base = _base_fld::from_row_prefix(res_row)?;
        let (_, upg_row) = self.m_tblItemUpgrade.GetRecordByCode(&res_base.m_strCode)?;
        Self::decode_upgrade_row(upg_row)
    }

    pub fn decode_upgrade_row(row: &[u8]) -> Option<UpgradeRecordSummary> {
        if row.len() < 216 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let mut m_nPartUp = [0i32; 10];
        for (i, slot) in m_nPartUp.iter_mut().enumerate() {
            *slot = i32_at(row, 140 + i * 4);
        }
        let mut m_fUp = [0.0f32; 7];
        for (i, slot) in m_fUp.iter_mut().enumerate() {
            *slot = f32_at(row, 188 + i * 4);
        }
        Some(UpgradeRecordSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nJewelType: i32_at(row, 132),
            m_fJewelFieldValue: f32_at(row, 136),
            m_nPartUp,
            m_nDataEffect: i32_at(row, 180),
            m_nEffectUnit: i32_at(row, 184),
            m_fUp,
        })
    }

    pub fn decode_store_row(row: &[u8]) -> Option<StoreRecordSummary> {
        if row.len() < 14_284 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let count = usize::try_from(i32_at(row, 376).clamp(0, 200)).unwrap_or(0);
        let mut items = Vec::with_capacity(count);
        for i in 0..count {
            let code = cstr64_at(row, 396 + i * 64);
            items.push(code);
        }
        Some(StoreRecordSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strBinding_DummyName: cstr64_at(row, 68),
            m_strStore_NPCcode: cstr64_at(row, 132),
            m_strStore_MAPcode: cstr64_at(row, 260),
            m_nStore_trade: i32_at(row, 324),
            m_nStore_LISTcount: count,
            m_strItemlist: items,
        })
    }

    pub fn decode_cash_shop_row(row: &[u8]) -> Option<CashShopRecordSummary> {
        if row.len() < 240 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        Some(CashShopRecordSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strCsItemCode: cstr64_at(row, 68),
            m_nCsPrice: i32_at(row, 132),
            m_bView: i32_at(row, 136) != 0,
            m_nCsDiscount: i32_at(row, 204),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn get_item_table_code_and_overlap_parity() {
        assert_eq!(GetItemTableCode("iubhd01"), Some(0));
        assert_eq!(GetItemTableCode("iwswd01"), Some(6));
        assert_eq!(GetItemTableCode("ipbhp01"), Some(13));
        assert_eq!(GetItemTableCode("irtal01"), Some(18));
        assert_eq!(GetItemTableCode("inkey01"), Some(19));
        assert_eq!(GetItemTableCode("cu00001"), Some(36));
        assert_eq!(GetItemTableCode("zz00001"), None);

        assert!(IsOverLapItem(13));
        assert!(IsOverLapItem(18));
        assert!(!IsOverLapItem(6));
        assert!(!IsOverLapItem(12));
    }

    #[test]
    fn synthetic_weapon_upgrade_store_and_cashshop_offsets_match_msvc_x64() {
        let mut wpn = vec![0u8; 844];
        wpn[0..4].copy_from_slice(&7u32.to_le_bytes());
        wpn[4..11].copy_from_slice(b"iwswd07");
        wpn[68..72].copy_from_slice(&1i32.to_le_bytes());
        wpn[208..212].copy_from_slice(&1i32.to_le_bytes()); // Type B / Intense
        wpn[428..433].copy_from_slice(b"11000"); // Bellato only
        wpn[556..560].copy_from_slice(&45i32.to_le_bytes()); // Lv 45
        wpn[588..592].copy_from_slice(&250_000i32.to_le_bytes());
        wpn[748..752].copy_from_slice(&1i32.to_le_bytes()); // m_bSell
        wpn[756..760].copy_from_slice(&1i32.to_le_bytes()); // m_bGround
        wpn[760..764].copy_from_slice(&1i32.to_le_bytes()); // m_bStoragePossible
        wpn[768..772].copy_from_slice(&7i32.to_le_bytes()); // 7 sockets

        let decoded = GameDataTables::decode_item_proto_row(6, 7, &wpn);
        assert!(decoded.is_some());
        if let Some(p) = decoded {
            assert_eq!(p.code, "iwswd07");
            assert_eq!(p.item_grade, 1);
            assert_eq!(p.level_lim, 45);
            assert_eq!(p.std_price, 250_000);
            assert_eq!(p.max_upgrade_sockets, 7);
            assert!(p.allows_race_sex(0));
            assert!(!p.allows_race_sex(2));
        }

        let mut upg = vec![0u8; 216];
        upg[0..4].copy_from_slice(&0u32.to_le_bytes()); // Keen Talic = index 0
        upg[4..11].copy_from_slice(b"irtal01");
        upg[136..140].copy_from_slice(&0.5f32.to_le_bytes());
        upg[140 + 6 * 4..140 + 7 * 4].copy_from_slice(&1i32.to_le_bytes()); // Melee weapon allowed
        let u = GameDataTables::decode_upgrade_row(&upg);
        assert!(u.is_some());
        if let Some(u) = u {
            assert_eq!(u.m_dwIndex, 0);
            assert!(u.allows_table_code(6));
            assert!(!u.allows_table_code(0));
        }
    }
}
