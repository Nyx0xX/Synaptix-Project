//! M4 `RF_Bin/script/*.dat` item prototype, `ItemUpgrade.dat` (`216B`), `StoreList.dat` (`14,284B`),
//! and `CashShop.dat` (`240B`) binary record decoders.
//!
//! All MSVC x64 field offsets verified against `ZoneServer_Regular_1_0_x64 (Default).exe.h`.

#![allow(non_snake_case, non_camel_case_types)]

use crate::tables::GameDataTables;
use crate::_base_fld;

#[inline]
/// The four prices in points after the money price at `price`.
fn points_at(row: &[u8], price: usize) -> [u32; 4] {
    [4, 16, 12, 8].map(|at| i32_at(row, price + at).max(0) as u32)
}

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
        [b'i', b'k'] | [b'i', b'v'] => Some(7),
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
#[inline]
pub fn IsOverLapItem(nTableCode: u8) -> bool {
    matches!(
        nTableCode,
        13 | 17 | 18 | 20 | 22 | 23 | 26 | 30 | 31 | 32 | 34 | 35
    )
}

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
    /// Prices in points: PvP cash, processing, hunting and golden points.
    pub points: [u32; 4],
    pub storage_price: u32,
    pub dur_unit: u32,
    pub max_upgrade_sockets: u8,
    pub is_sellable: bool,
    pub is_groundable: bool,
    pub is_storage_possible: bool,
    pub potion_act_delay_sec: f32,
    pub potion_eff_code: String,
    pub equip_speed: f32,
    pub booster_speed: f32,
    pub def_fc: f32,
    pub elem_tol: [f32; 4],
    pub eff_codes: [i32; 4],
    pub eff_units: [f32; 4],
}

/// Decoded native `struct _SetItemEff_fld` (`1028B`, `.exe.h:33317-33349`).
#[derive(Debug, Clone, PartialEq)]
pub struct SetItemEffSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strCivil: String,
    /// `[head, upper, lower, shoes, gauntlet, weapon, shield, amulet1, amulet2, ring1, ring2, cloak]`
    pub slot_codes: [String; 12],
    pub eff_rule: String,
    pub eff_codes: [i32; 8],
    pub eff_units: [f32; 8],
}

impl ItemProtoSummary {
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

#[derive(Debug, Clone, PartialEq)]
pub struct UpgradeRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nJewelType: i32,
    pub m_fJewelFieldValue: f32,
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

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StoreRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strBinding_DummyName: String,
    pub m_strStore_NPCcode: String,
    pub m_strStore_MAPcode: String,
    pub m_nStore_trade: i32,
    pub m_nStore_LISTcount: usize,
    pub m_nLimit_Listcount: usize,
    pub m_nPriceSet: i32,
    pub m_nItemUpCode: i32,
    pub m_nLimitMinutes: i32,
    /// How many of each limited good there are.
    pub m_limits: Vec<i32>,
    pub m_strLimitItemlist: Vec<String>,
    pub m_strItemlist: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CashShopRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strCsItemCode: String,
    pub m_nCsPrice: i32,
    pub m_bView: bool,
    pub m_nCsDiscount: i32,
    pub m_nCsEvent: [i32; 8],
}

impl GameDataTables {
    /// A row of `MountItem.dat`. It shares table 7 and is found by its own item index.
    pub(crate) fn mount_row(&self, index: u16) -> Option<&[u8]> {
        let table = self.m_tblMountItem.as_ref()?;
        (0..table.record_count()).filter_map(|i| table.GetRecord(i)).find(|row| {
            _base_fld::from_row_prefix(row).is_some_and(|b| b.m_dwIndex == u32::from(index))
        })
    }

    /// Whether an item goes into the mount slot (SynaptixGuard `IsServerMountItem`): a cloak table
    /// row with `m_nFixPart` 200, index 2040 to 2069, or a code that starts with `ikev` or `iv`.
    pub fn is_mount_item(&self, table_code: u8, index: u16) -> bool {
        if table_code != 7 {
            return false;
        }
        let cloak = self.m_tblItemData.get(7).and_then(|t| t.GetRecord(usize::from(index)));
        let Some(row) = cloak.or_else(|| self.mount_row(index)) else {
            return false;
        };
        let starts = |prefix: &[u8]| {
            row.get(4..4 + prefix.len()).is_some_and(|c| c.eq_ignore_ascii_case(prefix))
        };
        let fix_part = row.get(212..216).and_then(|b| b.try_into().ok()).map(i32::from_le_bytes);
        fix_part == Some(200) || (2040..=2069).contains(&index) || starts(b"ikev") || starts(b"iv")
    }

    pub fn get_item_proto(&self, table_code: u8, item_index: u16) -> Option<ItemProtoSummary> {
        if let Some(row) = self
            .m_tblItemData
            .get(usize::from(table_code))
            .and_then(|tbl| tbl.GetRecord(usize::from(item_index)))
        {
            return Self::decode_item_proto_row(table_code, item_index, row);
        }
        // Bug #6: MountItem.dat (`ivev*`, 544B `_CloakItem_fld` layout) shares table_code 7
        // using m_dwIndex values starting right after CloakItem.dat (e.g. 2509..2615).
        if table_code == 7 {
            if let Some(mt) = self.m_tblMountItem.as_ref() {
                for i in 0..mt.record_count() {
                    if let Some(row) = mt.GetRecord(i) {
                        if let Some(base) = _base_fld::from_row_prefix(row) {
                            if base.m_dwIndex == u32::from(item_index) {
                                return Self::decode_item_proto_row(7, item_index, row);
                            }
                        }
                    }
                }
                if let Some(row) = mt.GetRecord(usize::from(item_index)) {
                    return Self::decode_item_proto_row(7, item_index, row);
                }
            }
        }
        None
    }

    pub fn get_item_proto_by_code(&self, item_code: &str) -> Option<ItemProtoSummary> {
        let trimmed = item_code.trim();
        let table_code = GetItemTableCode(trimmed)?;
        let b = trimmed.as_bytes();
        let is_mount_prefix = b.len() >= 2
            && b[0].eq_ignore_ascii_case(&b'i')
            && b[1].eq_ignore_ascii_case(&b'v');
        if is_mount_prefix {
            if let Some(mt) = self.m_tblMountItem.as_ref() {
                if let Some((_, row)) = mt.GetRecordByCode(trimmed) {
                    let base = _base_fld::from_row_prefix(row)?;
                    let item_index = u16::try_from(base.m_dwIndex).ok()?;
                    return Self::decode_item_proto_row(7, item_index, row);
                }
            }
        }
        let tbl = self.m_tblItemData.get(usize::from(table_code))?;
        let (idx, row) = tbl.GetRecordByCode(trimmed)?;
        let item_index = u16::try_from(idx).ok()?;
        Self::decode_item_proto_row(table_code, item_index, row)
    }

    pub fn set_item_eff_count(&self) -> usize {
        self.m_tblSetItemEff.as_ref().map_or(0, |t| t.record_count())
    }

    pub fn decode_set_item_eff(&self, index: usize) -> Option<SetItemEffSummary> {
        let row = self.m_tblSetItemEff.as_ref()?.GetRecord(index)?;
        if row.len() < 1028 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let slot_codes: [String; 12] = core::array::from_fn(|i| cstr64_at(row, 132 + i * 64));
        let mut eff_codes = [0i32; 8];
        let mut eff_units = [0.0f32; 8];
        for i in 0..8 {
            eff_codes[i] = i32_at(row, 964 + i * 8);
            eff_units[i] = f32_at(row, 968 + i * 8);
        }
        Some(SetItemEffSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strCivil: cstr64_at(row, 68),
            slot_codes,
            eff_rule: cstr64_at(row, 900),
            eff_codes,
            eff_units,
        })
    }

    /// Offset of `m_bExchange` in each item table. `m_bGround` and `m_bStoragePossible` are the
    /// next two fields.
    const fn exchange_flag_offset(table_code: u8) -> Option<usize> {
        Some(match table_code {
            0..=5 | 7 => 448,
            6 => 752,
            8 | 9 => 380,
            10 => 544,
            11 => 336,
            12 | 20 => 308,
            13 => 568,
            15 | 21 => 372,
            16 | 24 => 312,
            17 => 256,
            18 => 476,
            19 => 276,
            22 | 28 => 444,
            23 => 540,
            25 => 692,
            26 => 564,
            27 => 412,
            30 => 324,
            31 => 320,
            32 => 328,
            33 => 424,
            34 => 436,
            35 => 408,
            36 => 332,
            _ => return None,
        })
    }

    fn item_flag(&self, table_code: u8, item_index: u16, offset: Option<usize>) -> bool {
        let row = self
            .m_tblItemData
            .get(usize::from(table_code))
            .and_then(|tbl| tbl.GetRecord(usize::from(item_index)));
        match (row, offset) {
            (Some(row), Some(offset)) => row.len() >= offset + 4 && i32_at(row, offset) != 0,
            _ => false,
        }
    }

    /// Native: `IsExchangeItem` (`.c:47612`): the item may change owner by trade or mail.
    pub fn IsExchangeItem(&self, table_code: u8, item_index: u16) -> bool {
        self.item_flag(
            table_code,
            item_index,
            Self::exchange_flag_offset(table_code),
        )
    }

    /// Native: `IsTrunkIOAble` (`.c:45933`): the item may go into the account bank. Tables 12
    /// and 19 never can.
    pub fn IsTrunkIOAble(&self, table_code: u8, item_index: u16) -> bool {
        let offset = match table_code {
            12 | 19 => None,
            _ => Self::exchange_flag_offset(table_code).map(|offset| offset + 8),
        };
        self.item_flag(table_code, item_index, offset)
    }

    /// `m_strCode` of an item row.
    pub fn item_code(&self, table_code: u8, item_index: u16) -> Option<String> {
        let row = self
            .m_tblItemData
            .get(usize::from(table_code))?
            .GetRecord(usize::from(item_index))?;
        Some(_base_fld::from_row_prefix(row)?.m_strCode)
    }

    /// Native: `GetItemEquipLevel`: the level an item needs, 1 for tables without one.
    pub fn GetItemEquipLevel(&self, table_code: u8, item_index: u16) -> i32 {
        let offset = match table_code {
            0..=5 | 7 => 284,
            6 => 556,
            8 | 9 => 280,
            25 => 324,
            26 => 336,
            27 => 284,
            33 => 328,
            _ => return 1,
        };
        self.m_tblItemData
            .get(usize::from(table_code))
            .and_then(|tbl| tbl.GetRecord(usize::from(item_index)))
            .filter(|row| row.len() >= offset + 4)
            .map_or(1, |row| i32_at(row, offset))
    }

    /// Level of the force a force item (table 15) teaches.
    pub fn force_item_level(&self, item_index: u16) -> Option<i32> {
        let force = self.resolve_force_effect_index_from_item(item_index)?;
        Some(self.decode_force_effect(usize::from(force))?.m_nLv)
    }

    /// Native: `GetItemDurPoint` (`.c:42843`), the duration or stack amount of a new item.
    /// Unlike `ItemProtoSummary::dur_unit` this keeps a real zero and covers every table.
    pub fn GetItemDurPoint(&self, table_code: u8, item_index: u16) -> u32 {
        let offset = match table_code {
            0..=5 => 344,
            6 => 616,
            10 => 440,
            11 => 316,
            15 | 24 => return 0,
            16 => 304,
            25 => 452,
            26 => 404,
            27 => 340,
            33 => 388,
            _ => return 1,
        };
        let row = self
            .m_tblItemData
            .get(usize::from(table_code))
            .and_then(|tbl| tbl.GetRecord(usize::from(item_index)));
        match row {
            Some(row) if row.len() >= offset + 4 => {
                if table_code == 26 {
                    f32_at(row, offset) as u32
                } else {
                    i32_at(row, offset).max(0) as u32
                }
            }
            _ => 1,
        }
    }

    pub fn decode_item_proto_row(
        table_code: u8,
        item_index: u16,
        row: &[u8],
    ) -> Option<ItemProtoSummary> {
        let base = _base_fld::from_row_prefix(row)?;
        let exist = i32_at(row, 68) != 0;
        let out = match table_code {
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
                points: points_at(row, 316),
                storage_price: i32_at(row, 336).max(0) as u32,
                dur_unit: i32_at(row, 344).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 464).clamp(0, 7) as u8,
                is_sellable: i32_at(row, 444) != 0,
                is_groundable: i32_at(row, 452) != 0,
                is_storage_possible: i32_at(row, 456) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: f32_at(row, 348),
                booster_speed: 0.0,
                def_fc: f32_at(row, 388),
                elem_tol: [f32_at(row, 372), f32_at(row, 376), f32_at(row, 380), f32_at(row, 384)],
                eff_codes: [i32_at(row, 408), i32_at(row, 416), i32_at(row, 424), i32_at(row, 432)],
                eff_units: [f32_at(row, 412), f32_at(row, 420), f32_at(row, 428), f32_at(row, 436)],
            },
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
                points: points_at(row, 588),
                storage_price: i32_at(row, 608).max(0) as u32,
                dur_unit: i32_at(row, 616).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 768).clamp(0, 7) as u8,
                is_sellable: i32_at(row, 748) != 0,
                is_groundable: i32_at(row, 756) != 0,
                is_storage_possible: i32_at(row, 760) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: f32_at(row, 620),
                booster_speed: 0.0,
                def_fc: 0.0,
                elem_tol: [f32_at(row, 640), f32_at(row, 644), f32_at(row, 648), f32_at(row, 652)],
                eff_codes: [i32_at(row, 712), i32_at(row, 720), i32_at(row, 728), i32_at(row, 736)],
                eff_units: [f32_at(row, 716), f32_at(row, 724), f32_at(row, 732), f32_at(row, 740)],
            },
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
                points: points_at(row, 316),
                storage_price: i32_at(row, 336).max(0) as u32,
                dur_unit: i32_at(row, 344).max(1) as u32,
                max_upgrade_sockets: i32_at(row, 464).clamp(0, 7) as u8,
                // Bug #1 fix: _CloakItem_fld inherits _DfnEquipItem_fld (m_bSell @ 444, m_bGround @ 452, m_bStorage @ 456)
                is_sellable: i32_at(row, 444) != 0,
                is_groundable: i32_at(row, 452) != 0,
                is_storage_possible: i32_at(row, 456) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: f32_at(row, 348),
                booster_speed: f32_at(row, 540),
                def_fc: f32_at(row, 388),
                elem_tol: [f32_at(row, 372), f32_at(row, 376), f32_at(row, 380), f32_at(row, 384)],
                eff_codes: [i32_at(row, 408), i32_at(row, 416), i32_at(row, 424), i32_at(row, 432)],
                eff_units: [f32_at(row, 412), f32_at(row, 420), f32_at(row, 428), f32_at(row, 436)],
            },
            8 | 9 if row.len() >= 468 => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: i32_at(row, 208).clamp(0, 10) as u8,
                level_lim: i32_at(row, 280).clamp(0, 255) as u8,
                civil: cstr64_at(row, 216),
                money_type: i32_at(row, 292),
                std_price: i32_at(row, 296).max(0) as u32,
                points: points_at(row, 296),
                storage_price: i32_at(row, 316).max(0) as u32,
                dur_unit: 1,
                max_upgrade_sockets: 0,
                is_sellable: i32_at(row, 376) != 0,
                is_groundable: i32_at(row, 384) != 0,
                is_storage_possible: i32_at(row, 388) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: 0.0,
                booster_speed: 0.0,
                def_fc: 0.0,
                elem_tol: [f32_at(row, 328), f32_at(row, 332), f32_at(row, 336), f32_at(row, 340)],
                eff_codes: [i32_at(row, 344), i32_at(row, 352), i32_at(row, 360), i32_at(row, 368)],
                eff_units: [f32_at(row, 348), f32_at(row, 356), f32_at(row, 364), f32_at(row, 372)],
            },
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
                points: points_at(row, 280),
                storage_price: i32_at(row, 300).max(0) as u32,
                dur_unit: 1,
                max_upgrade_sockets: 0,
                is_sellable: i32_at(row, 304) != 0,
                is_groundable: i32_at(row, 312) != 0,
                is_storage_possible: i32_at(row, 316) != 0,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: 0.0,
                booster_speed: 0.0,
                def_fc: 0.0,
                elem_tol: [0.0; 4],
                eff_codes: [0; 4],
                eff_units: [0.0; 4],
            },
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
                points: points_at(row, 460),
                storage_price: i32_at(row, 480).max(0) as u32,
                dur_unit: 1,
                max_upgrade_sockets: 0,
                is_sellable: i32_at(row, 564) != 0,
                is_groundable: i32_at(row, 572) != 0,
                is_storage_possible: i32_at(row, 576) != 0,
                potion_act_delay_sec: f32_at(row, 412).max(0.4),
                potion_eff_code: cstr64_at(row, 492),
                equip_speed: 0.0,
                booster_speed: 0.0,
                def_fc: 0.0,
                elem_tol: [0.0; 4],
                eff_codes: [0; 4],
                eff_units: [0.0; 4],
            },
            // Native `GetItemStdPrice` @ `0x1400143D0` (`.exe.c:43954-44212`): exact MSVC x64
            // `m_nMoney` / `m_nStdPrice` / `m_nGoldPoint` / `m_nStoragePrice` byte offsets for
            // all remaining item tables (`10..=11`, `14..=36`), eliminating the stale `100`-Dalant fallback.
            8 | 9 | 10 | 11 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 | 24 | 25 | 26
            | 27 | 28 | 30 | 31 | 32 | 33 | 34 | 35 | 36 => {
                let price_offsets: Option<(usize, usize)> = match table_code {
                    8 | 9 => Some((292, 296)),
                    10 => Some((412, 416)),
                    11 => Some((284, 288)),
                    14 | 15 | 16 | 20 => Some((276, 280)),
                    17 => Some((220, 224)),
                    18 => Some((352, 356)),
                    19 => None,
                    21 => Some((340, 344)),
                    22 => Some((404, 408)),
                    23 => Some((408, 412)),
                    24 => Some((280, 284)),
                    25 => Some((456, 460)),
                    26 => Some((528, 532)),
                    27 => Some((308, 312)),
                    28 => Some((412, 416)),
                    30 | 32 => Some((284, 288)),
                    31 | 36 => Some((288, 292)),
                    33 => Some((392, 396)),
                    34 => Some((324, 328)),
                    35 => Some((380, 384)),
                    _ => None,
                };
                // The columns after the price: PvP cash, golden, hunting and processing points,
                // then the bank fee. Resources have a price for each race, ore has its own
                // processing points in between.
                let more = match table_code {
                    17 => (0, 4),
                    18 => (8, 0),
                    _ => (0, 0),
                };
                let (money_type, std_price, points, storage_price) = match price_offsets {
                    Some((m, p)) if row.len() >= p + 24 + more.0 + more.1 => (
                        i32_at(row, m),
                        i32_at(row, p).max(0) as u32,
                        points_at(row, p + more.0),
                        i32_at(row, p + 20 + more.0 + more.1).max(0) as u32,
                    ),
                    _ => (0, 0, [0; 4], 0),
                };
                ItemProtoSummary {
                    table_code,
                    item_index,
                    code: base.m_strCode,
                    exist,
                    item_grade: 0,
                    level_lim: 1,
                    civil: "11111".to_string(),
                    money_type,
                    std_price,
                    points,
                    storage_price,
                    dur_unit: if IsOverLapItem(table_code) { 200 } else { 1 },
                    max_upgrade_sockets: 0,
                    is_sellable: table_code != 19,
                    is_groundable: table_code != 19,
                    is_storage_possible: table_code != 19,
                    potion_act_delay_sec: 0.0,
                    potion_eff_code: String::new(),
                    equip_speed: 0.0,
                    booster_speed: 0.0,
                    def_fc: 0.0,
                    elem_tol: [0.0; 4],
                    eff_codes: [0; 4],
                    eff_units: [0.0; 4],
                }
            }
            _ => ItemProtoSummary {
                table_code,
                item_index,
                code: base.m_strCode,
                exist,
                item_grade: 0,
                level_lim: 1,
                civil: "11111".to_string(),
                money_type: 0,
                std_price: 0,
                points: [0; 4],
                storage_price: 0,
                dur_unit: if IsOverLapItem(table_code) { 200 } else { 1 },
                max_upgrade_sockets: 0,
                is_sellable: table_code != 19,
                is_groundable: table_code != 19,
                is_storage_possible: table_code != 19,
                potion_act_delay_sec: 0.0,
                potion_eff_code: String::new(),
                equip_speed: 0.0,
                booster_speed: 0.0,
                def_fc: 0.0,
                elem_tol: [0.0; 4],
                eff_codes: [0; 4],
                eff_units: [0.0; 4],
            },
        };
        Some(out)
    }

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

    /// Native: `CItemStore::GetNpcRaceCode` (`.exe.c:256435-256453`) reading `_npc_fld::m_nRace`
    /// (`NPCharacter.dat`, offset `132`, `i32`: `0`=Bellato, `1`=Cora, `2`=Accretia, else `0xFF`).
    pub fn get_npc_race_by_code(&self, npc_code: &str) -> Option<u8> {
        let (_, row) = self.m_tblNPC.GetRecordByCode(npc_code.trim())?;
        if row.len() < 136 {
            return None;
        }
        let race = i32_at(row, 132);
        Some(match race {
            0..=2 => race as u8,
            _ => 0xFF,
        })
    }

    pub fn decode_store_row(row: &[u8]) -> Option<StoreRecordSummary> {
        if row.len() < 14_284 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let count = usize::try_from(i32_at(row, 376).clamp(0, 200)).unwrap_or(0);
        let limit_count = usize::try_from(i32_at(row, 380).clamp(0, 16)).unwrap_or(0);
        let price_set = i32_at(row, 388);
        let mut limit_items = Vec::with_capacity(limit_count);
        let mut limits = Vec::with_capacity(limit_count);
        for i in 0..limit_count {
            let code = cstr64_at(row, 13_196 + i * 68);
            if !code.is_empty() && code != "0" {
                limit_items.push(code);
                limits.push(i32_at(row, 13_196 + i * 68 + 64));
            }
        }
        let mut items = Vec::with_capacity(count);
        for i in 0..count {
            items.push(cstr64_at(row, 396 + i * 64));
        }
        Some(StoreRecordSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strBinding_DummyName: cstr64_at(row, 68),
            m_strStore_NPCcode: cstr64_at(row, 132),
            m_strStore_MAPcode: cstr64_at(row, 260),
            m_nStore_trade: i32_at(row, 324),
            m_nStore_LISTcount: count,
            m_nLimit_Listcount: limit_count,
            m_nPriceSet: price_set,
            m_nItemUpCode: i32_at(row, 392),
            m_nLimitMinutes: i32_at(row, 384),
            m_limits: limits,
            m_strLimitItemlist: limit_items,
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
            m_nCsEvent: std::array::from_fn(|i| i32_at(row, 208 + i * 4)),
        })
    }

    /// `m_dwOreProbability` (@212): more than 0 only for golden ore.
    pub fn ore_probability(&self, ore: u16) -> Option<u32> {
        let row = self.m_tblItemData.get(17)?.GetRecord(usize::from(ore))?;
        (row.len() >= 216).then(|| i32_at(row, 212).max(0) as u32)
    }

    /// Kind, whether the value is per cent, and the value of a coupon (`_CouponItem_fld`,
    /// `.h:86140`).
    pub fn coupon_row(&self, item_index: u16) -> Option<(i32, bool, i32)> {
        let row = self.m_tblItemData.get(36)?.GetRecord(usize::from(item_index))?;
        (row.len() >= 288).then(|| (i32_at(row, 276), i32_at(row, 280) != 0, i32_at(row, 284)))
    }

    /// A shop row with the price of our service (`CNationSettingDataRU::GetCashItemPrice`,
    /// `.c:237888`), which replaces the price column at load (`.c:322225-322235`).
    pub fn cash_shop_item(&self, store_index: u16) -> Option<CashShopRecordSummary> {
        let row = self.m_tblCashShop.as_ref()?.GetRecord(usize::from(store_index))?;
        let mut item = Self::decode_cash_shop_row(row)?;
        if let Some((_, price)) =
            self.m_tblCashPrice.as_ref().and_then(|t| t.GetRecordByCode(&item.m_strCode))
        {
            item.m_nCsPrice = i32_at(price, 96);
        }
        Some(item)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::CRecordData;

    fn make_single_row_table(record_size: usize, price_offset: usize, price: i32, money_offset: usize, money: i32) -> CRecordData {
        let mut raw = Vec::new();
        raw.extend_from_slice(&1u32.to_le_bytes()); // record_num
        raw.extend_from_slice(&1u32.to_le_bytes()); // field_num
        raw.extend_from_slice(&(record_size as u32).to_le_bytes()); // record_size
        let mut row = vec![0u8; record_size];
        row[0..4].copy_from_slice(&0u32.to_le_bytes());
        row[4..11].copy_from_slice(b"testitm");
        row[money_offset..money_offset + 4].copy_from_slice(&money.to_le_bytes());
        row[price_offset..price_offset + 4].copy_from_slice(&price.to_le_bytes());
        raw.extend_from_slice(&row);
        CRecordData::LoadRecordData_FromBytes("test.dat", &raw, Some(record_size))
            .expect("valid single-row dat")
    }

    #[test]
    fn get_item_std_price_decodes_exact_native_offsets_for_non_equipment_tables() {
        let mut tables = GameDataTables::default();
        // ForceItem (table 15): m_nMoney @ 276, m_nStdPrice @ 280
        tables.m_tblItemData[15] = make_single_row_table(372, 280, 100_000, 276, 0);
        // BulletItem (table 17): m_nMoney @ 220, m_nStdPrice @ 224
        tables.m_tblItemData[17] = make_single_row_table(500, 224, 400, 220, 0);
        // MakeToolItem (table 24): m_nMoney @ 280, m_nStdPrice @ 284
        tables.m_tblItemData[24] = make_single_row_table(360, 284, 20_000, 280, 0);
        // FireCracker (table 32): m_nMoney @ 284, m_nStdPrice @ 288
        tables.m_tblItemData[32] = make_single_row_table(360, 288, 5_000, 284, 0);

        let fi = tables.get_item_proto(15, 0).expect("ForceItem");
        assert_eq!(fi.std_price, 100_000, "ForceItem priced 100k must not fall back to 100");
        assert_eq!(fi.money_type, 0);

        let bt = tables.get_item_proto(17, 0).expect("BulletItem");
        assert_eq!(bt.std_price, 400);

        let mt = tables.get_item_proto(24, 0).expect("MakeToolItem");
        assert_eq!(mt.std_price, 20_000);

        let fc = tables.get_item_proto(32, 0).expect("FireCracker");
        assert_eq!(fc.std_price, 5_000);
    }

    #[test]
    fn batch2_cloak_ring_sell_offsets_and_mount_prefix_resolution() {
        assert_eq!(GetItemTableCode("ivevb01"), Some(7));
        assert_eq!(GetItemTableCode("ikbb001"), Some(7));

        // Build synthetic CloakItem.dat (544B) with m_bSell=1 @ 444, eff1=(27, 10.0), booster_speed=8.0 @ 540
        let mut cloak_raw = Vec::new();
        cloak_raw.extend_from_slice(&1u32.to_le_bytes());
        cloak_raw.extend_from_slice(&1u32.to_le_bytes());
        cloak_raw.extend_from_slice(&544u32.to_le_bytes());
        let mut crow = vec![0u8; 544];
        crow[0..4].copy_from_slice(&0u32.to_le_bytes());
        crow[4..11].copy_from_slice(b"ikbb001");
        crow[348..352].copy_from_slice(&1.5f32.to_le_bytes()); // equip_speed
        crow[408..412].copy_from_slice(&27i32.to_le_bytes()); // eff1 code
        crow[412..416].copy_from_slice(&10.0f32.to_le_bytes()); // eff1 unit
        crow[444..448].copy_from_slice(&1i32.to_le_bytes()); // m_bSell @ 444
        crow[540..544].copy_from_slice(&8.0f32.to_le_bytes()); // m_fBoosterSpeed @ 540
        cloak_raw.extend_from_slice(&crow);

        // Build synthetic RingItem.dat (468B) with m_bSell=1 @ 376, eff1=(1, 0.3) @ 344
        let mut ring_raw = Vec::new();
        ring_raw.extend_from_slice(&1u32.to_le_bytes());
        ring_raw.extend_from_slice(&1u32.to_le_bytes());
        ring_raw.extend_from_slice(&468u32.to_le_bytes());
        let mut rrow = vec![0u8; 468];
        rrow[0..4].copy_from_slice(&0u32.to_le_bytes());
        rrow[4..11].copy_from_slice(b"iibba36");
        rrow[344..348].copy_from_slice(&1i32.to_le_bytes()); // eff1 code (MAX_HP rate)
        rrow[348..352].copy_from_slice(&0.3f32.to_le_bytes()); // eff1 unit (+30% HP)
        rrow[376..380].copy_from_slice(&1i32.to_le_bytes()); // m_bSell @ 376
        ring_raw.extend_from_slice(&rrow);

        // Build synthetic MountItem.dat (544B) with m_dwIndex=2509, code="ivevb01"
        let mut mount_raw = Vec::new();
        mount_raw.extend_from_slice(&1u32.to_le_bytes());
        mount_raw.extend_from_slice(&1u32.to_le_bytes());
        mount_raw.extend_from_slice(&544u32.to_le_bytes());
        let mut mrow = vec![0u8; 544];
        mrow[0..4].copy_from_slice(&2509u32.to_le_bytes());
        mrow[4..11].copy_from_slice(b"ivevb01");
        mrow[444..448].copy_from_slice(&1i32.to_le_bytes());
        mrow[540..544].copy_from_slice(&12.0f32.to_le_bytes());
        mount_raw.extend_from_slice(&mrow);

        let mut tables = GameDataTables::default();
        tables.m_tblItemData[7] = CRecordData::LoadRecordData_FromBytes("CloakItem.dat", &cloak_raw, Some(544))
            .expect("valid CloakItem.dat");
        tables.m_tblItemData[8] = CRecordData::LoadRecordData_FromBytes("RingItem.dat", &ring_raw, Some(468))
            .expect("valid RingItem.dat");
        tables.m_tblMountItem = Some(
            CRecordData::LoadRecordData_FromBytes("MountItem.dat", &mount_raw, Some(544))
                .expect("valid MountItem.dat"),
        );

        let cloak = tables.get_item_proto(7, 0).expect("cloak");
        assert!(cloak.is_sellable);
        assert!((cloak.equip_speed - 1.5).abs() < 1e-5);
        assert!((cloak.booster_speed - 8.0).abs() < 1e-5);
        assert_eq!(cloak.eff_codes[0], 27);

        let ring = tables.get_item_proto(8, 0).expect("ring");
        assert!(ring.is_sellable);
        assert_eq!(ring.eff_codes[0], 1);
        assert!((ring.eff_units[0] - 0.3).abs() < 1e-5);

        let mount = tables.get_item_proto_by_code("ivevb01").expect("mount");
        assert_eq!(mount.table_code, 7);
        assert_eq!(mount.item_index, 2509);
        assert!((mount.booster_speed - 12.0).abs() < 1e-5);
    }
}
