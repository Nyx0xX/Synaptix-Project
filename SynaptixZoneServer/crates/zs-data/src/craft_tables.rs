//! Recipes: `ItemMakeData.dat`, `ItemCombine.dat`, `BoxItemOut.dat`, the Hero NPC tables
//! (`CombineTable.dat`, `CombineTable2.dat`, `LinkedStuff.dat`, `LinkedResult.dat`) and the
//! time-limited items of `TimerItem.dat`.

#![allow(non_snake_case)]

use std::collections::HashMap;

use crate::tables::GameDataTables;
use crate::{CRecordData, CaseSafeFs, DataError};

/// Outputs of a Hero NPC recipe (`_ItemCombine_exp_fld`).
pub const COMBINE_EX_OUTPUTS: usize = 24;
const COMBINE_EX_ROW: usize = 968;
const LINK_ROW: usize = 6468;
const LINK_ITEMS: usize = 100;
const TIMER_ROW: usize = 140;

/// An 8-byte item code cell.
pub type Code = [u8; 8];

fn u32_at(row: &[u8], at: usize) -> u32 {
    row.get(at..at + 4).map_or(0, |b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn i32_at(row: &[u8], at: usize) -> i32 {
    u32_at(row, at) as i32
}

fn code_at(row: &[u8], at: usize) -> Code {
    let mut out = [0; 8];
    if let Some(cell) = row.get(at..at + 8) {
        let end = cell.iter().position(|b| *b == 0).unwrap_or(8);
        out[..end].copy_from_slice(&cell[..end]);
    }
    out
}

pub fn code_str(code: &Code) -> &str {
    let end = code.iter().position(|b| *b == 0).unwrap_or(8);
    std::str::from_utf8(&code[..end]).unwrap_or("")
}

/// The original compares item codes on 7 characters (`strncmp(.., 7)`).
pub fn same_code(cell: &Code, code: &str) -> bool {
    let cut = |b: &[u8]| -> Code {
        let mut out = [0; 8];
        let n = b.len().min(7);
        out[..n].copy_from_slice(&b[..n]);
        out
    };
    cut(code_str(cell).as_bytes()) == cut(code.as_bytes())
}

/// Splits a `.dat` file into its rows after checking the header.
fn rows<'a>(
    file: &str,
    bytes: &'a [u8],
    stride: usize,
) -> Result<impl Iterator<Item = &'a [u8]>, DataError> {
    let count = u32_at(bytes, 0) as usize;
    let actual = u32_at(bytes, 8) as usize;
    if actual != stride {
        return Err(DataError::RecordStrideMismatch { file: file.into(), expected: stride, actual });
    }
    let end = 12 + count * stride;
    let body = bytes.get(12..end).ok_or_else(|| {
        DataError::IntegrityValidationFailed(format!("{file} is shorter than its header says"))
    })?;
    Ok(body.chunks_exact(stride))
}

/// `civil[race_sex] == '1'`.
fn race_mask(row: &[u8], at: usize) -> u8 {
    (0..5).filter(|i| row.get(at + i) == Some(&b'1')).fold(0, |m, i| m | 1 << i)
}

fn mask_has(mask: u8, race_sex: u8) -> bool {
    race_sex < 5 && mask >> race_sex & 1 == 1
}

/// `_ItemMakeData_fld` (`.h:90641`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MakeRecipe {
    pub code: String,
    pub m_nMakeMastery: i32,
    races: u8,
    pub m_listMaterial: [(Code, i32); 5],
    /// What a specialist can get instead, with chances out of 10,000.
    pub m_listOutput: Vec<(Code, u32)>,
}

impl MakeRecipe {
    pub fn allows(&self, race_sex: u8) -> bool {
        mask_has(self.races, race_sex)
    }
}

/// `_ItemCombine_fld` (`.h:90836`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CombineRecipe {
    pub code: String,
    pub m_dwFee: u32,
    races: u8,
    pub m_TradeValue: i32,
    pub m_dwTradeMoney: u32,
    pub m_Material: [(Code, i32); 5],
}

impl CombineRecipe {
    pub fn allows(&self, race_sex: u8) -> bool {
        mask_has(self.races, race_sex)
    }
}

/// `_ItemCombine_exp_fld::_material`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CombineExMaterial {
    pub code: Code,
    /// Exact upgrade state the material must have, `u32::MAX` = any.
    pub m_dwUpt: u32,
    pub m_nDur: i32,
}

/// `_ItemCombine_exp_fld::_output_list`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CombineExOutput {
    /// Place in the row, which the packets carry as `byRewardIndex`.
    pub index: u8,
    pub code: Code,
    pub m_dwUpt: u32,
    pub m_dwEffectType: i32,
    pub m_dwResultEffectMsgCode: u32,
    /// Chance out of 10,000.
    pub m_dwPdProp: u32,
    pub m_nOutNum: i32,
}

/// `_ItemCombine_exp_fld` (`.h:37918`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CombineExRecipe {
    pub m_dwCommit: u32,
    races: u8,
    pub m_bCombineExist: bool,
    /// Zero or more: that many random materials survive a failure. Negative: the first ones do.
    pub m_nFailOutItem: i32,
    pub m_Material: [CombineExMaterial; 5],
    pub m_bSelectItem: bool,
    pub m_nOperationCount: i32,
    /// Filled output cells only.
    pub m_listOutput: Box<[CombineExOutput]>,
}

impl CombineExRecipe {
    fn read(row: &[u8]) -> Self {
        Self {
            m_dwCommit: u32_at(row, 68),
            races: race_mask(row, 72),
            m_bCombineExist: u32_at(row, 136) != 0,
            m_nFailOutItem: i32_at(row, 204),
            m_Material: std::array::from_fn(|i| {
                let at = 208 + i * 16;
                CombineExMaterial {
                    code: code_at(row, at),
                    m_dwUpt: u32_at(row, at + 8),
                    m_nDur: i32_at(row, at + 12),
                }
            }),
            m_bSelectItem: u32_at(row, 288) != 0,
            m_nOperationCount: i32_at(row, 292),
            m_listOutput: (0..COMBINE_EX_OUTPUTS)
                .map(|i| (i, 296 + i * 28))
                .filter(|(_, at)| !matches!(row[*at], b'-' | 0))
                .map(|(i, at)| CombineExOutput {
                    index: i as u8,
                    code: code_at(row, at),
                    m_dwUpt: u32_at(row, at + 8),
                    m_dwEffectType: i32_at(row, at + 12),
                    m_dwResultEffectMsgCode: u32_at(row, at + 16),
                    m_dwPdProp: u32_at(row, at + 20),
                    m_nOutNum: i32_at(row, at + 24),
                })
                .collect(),
        }
    }

    pub fn allows(&self, race_sex: u8) -> bool {
        mask_has(self.races, race_sex)
    }
}

/// `_ItemExchange_fld` (`BoxItemOut.dat`): what a box can hold.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BoxRecipe {
    pub code: String,
    /// Code, amount and chance out of 10,000.
    pub m_Output: Vec<(Code, u8, u32)>,
}

/// The Hero NPC and timer tables, decoded once because the files are over 100 MB.
#[derive(Debug, Default)]
pub struct CraftTables {
    ore_resources: Vec<Vec<(u16, u32)>>,
    /// Both combination files in one list (`CRecordData::ReadRecord_Ex`, `.c:291704`).
    pub combine_ex: Vec<CombineExRecipe>,
    link_stuff: HashMap<String, Vec<Code>>,
    link_result: HashMap<String, Vec<Code>>,
    /// Item code to `(m_nCheckType, m_nUseTime in seconds)`.
    timer: HashMap<String, (u8, u32)>,
}

impl CraftTables {
    /// Native: `ItemCombineMgr::LoadData` (`.c:290440`) and `TimeItem`'s tables.
    pub(crate) fn load(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        let mut out = Self::default();
        for file in ["script/CombineTable.dat", "script/CombineTable2.dat"] {
            let bytes = vfs.read_bytes(file)?;
            out.combine_ex.extend(rows(file, &bytes, COMBINE_EX_ROW)?.map(CombineExRecipe::read));
        }
        out.link_stuff = Self::load_links(vfs, "script/LinkedStuff.dat")?;
        out.link_result = Self::load_links(vfs, "script/LinkedResult.dat")?;
        let file = "script/TimerItem.dat";
        let bytes = vfs.read_bytes(file)?;
        for row in rows(file, &bytes, TIMER_ROW)? {
            let check = i32_at(row, 132).clamp(0, 255) as u8;
            out.timer.insert(
                code_str(&code_at(row, 68)).to_string(),
                (check, i32_at(row, 136).max(0) as u32),
            );
        }
        Ok(out)
    }

    fn load_links(vfs: &CaseSafeFs, file: &str) -> Result<HashMap<String, Vec<Code>>, DataError> {
        let bytes = vfs.read_bytes(file)?;
        let mut out = HashMap::new();
        for row in rows(file, &bytes, LINK_ROW)? {
            let items = (0..LINK_ITEMS)
                .map(|i| code_at(row, 68 + i * 64))
                .take_while(|c| !matches!(c[0], b'-' | 0))
                .collect();
            out.entry(code_str(&code_at(row, 4)).to_string()).or_insert(items);
        }
        Ok(out)
    }

    /// Native: `COreCuttingTable::Indexing` (`.c:217547`): the resources of each ore with their
    /// running chances out of 2^31.
    pub(crate) fn link_ores(&mut self, ore: &CRecordData, res: &CRecordData, cut: &CRecordData) {
        self.ore_resources = vec![Vec::new(); ore.record_count()];
        for row in (0..cut.record_count()).filter_map(|i| cut.GetRecord(i)) {
            let (code, resource) = (code_at(row, 4), code_at(row, 68));
            let Some((ore, _)) = ore.GetRecordByCode(code_str(&code)) else { continue };
            let Some((resource, _)) = res.GetRecordByCode(code_str(&resource)) else { continue };
            if let Some(list) = self.ore_resources.get_mut(ore) {
                let before = list.last().map_or(0, |(_, sum)| *sum);
                list.push((resource as u16, before.saturating_add(i32_at(row, 132).max(0) as u32)));
            }
        }
    }

    /// Native: `GetOreIndexFromRate` (`.c:101324`); a roll above all chances gives the last one.
    pub fn ore_resource(&self, ore: u16, roll: u32) -> Option<u16> {
        let list = self.ore_resources.get(usize::from(ore))?;
        list.iter().find(|(_, sum)| roll < *sum).or(list.last()).map(|(index, _)| *index)
    }

    /// Native: `_CheckSameItem` (`.c:291618`). `Some(Some(i))` is a match at place `i` of a link
    /// list, `Some(None)` a direct match.
    pub fn material_matches(&self, cell: &Code, code: &str) -> Option<Option<u8>> {
        let list = match &cell[..2] {
            b"LL" => &self.link_stuff,
            b"LR" => &self.link_result,
            _ => return same_code(cell, code).then_some(None),
        };
        let at = list.get(code_str(cell))?.iter().position(|c| same_code(c, code))?;
        Some(Some(at as u8))
    }

    /// The item code an output stands for; `LR` cells depend on the material that was used.
    pub fn output_code(&self, cell: &Code, link_index: u8) -> Option<Code> {
        if &cell[..2] == b"LR" {
            return self.link_result.get(code_str(cell))?.get(usize::from(link_index)).copied();
        }
        Some(*cell)
    }

    /// Native: `TimeItem::FindTimeRec` (`.c:332669`), only for items that really run out.
    pub fn time_limit(&self, item_code: &str) -> Option<(u8, u32)> {
        self.timer.get(item_code).copied().filter(|(check, _)| *check != 0)
    }
}

impl GameDataTables {
    pub fn make_recipe(&self, index: u16) -> Option<MakeRecipe> {
        let row = self.m_tblItemMakeData.GetRecord(usize::from(index)).filter(|r| r.len() >= 556)?;
        Some(MakeRecipe {
            code: code_str(&code_at(row, 4)).to_string(),
            m_nMakeMastery: i32_at(row, 68),
            races: race_mask(row, 72),
            m_listMaterial: std::array::from_fn(|i| {
                (code_at(row, 136 + i * 12), i32_at(row, 144 + i * 12))
            }),
            m_listOutput: (0..30)
                .map(|i| (code_at(row, 196 + i * 12), u32_at(row, 204 + i * 12)))
                .take_while(|(c, _)| !c.starts_with(b"-1"))
                .collect(),
        })
    }

    pub fn combine_recipe(&self, index: u16) -> Option<CombineRecipe> {
        let row = self.m_tblItemCombineData.GetRecord(usize::from(index)).filter(|r| r.len() >= 208)?;
        Some(CombineRecipe {
            code: code_str(&code_at(row, 4)).to_string(),
            m_dwFee: u32_at(row, 72),
            races: race_mask(row, 76),
            m_TradeValue: i32_at(row, 140),
            m_dwTradeMoney: u32_at(row, 144),
            m_Material: std::array::from_fn(|i| {
                (code_at(row, 148 + i * 12), i32_at(row, 156 + i * 12))
            }),
        })
    }

    pub fn box_recipe(&self, index: u16) -> Option<BoxRecipe> {
        let row = self.m_tblItemExchangeData.GetRecord(usize::from(index)).filter(|r| r.len() >= 1044)?;
        Some(BoxRecipe {
            code: code_str(&code_at(row, 4)).to_string(),
            m_Output: (0..61)
                .map(|i| 68 + i * 16)
                .map(|at| (code_at(row, at), row[at + 8], u32_at(row, at + 12)))
                .take_while(|(c, _, _)| code_str(c).len() >= 2 && c[0] != b'-')
                .collect(),
        })
    }

    /// Native: `GetRecordByHash` on one item table.
    pub fn item_index_by_code(&self, table: u8, code: &str) -> Option<u16> {
        let (index, _) = self.m_tblItemData.get(usize::from(table))?.GetRecordByCode(code)?;
        u16::try_from(index).ok()
    }

    /// `(m_nLevelLim, m_nUpLevelLim)` of a box item (`.h`, `_BoxItem_fld`).
    pub fn box_level_limits(&self, item_index: u16) -> Option<(i32, i32)> {
        let row = self.m_tblItemData.get(31)?.GetRecord(usize::from(item_index))?;
        Some((i32_at(row, 276), i32_at(row, 284)))
    }

    /// `(m_nCheckType, m_nUseTime)` of a time-limited item.
    pub fn item_time_limit(&self, table: u8, index: u16) -> Option<(u8, u32)> {
        let row = self.m_tblItemData.get(usize::from(table))?.GetRecord(usize::from(index))?;
        self.craft.time_limit(code_str(&code_at(row, 4)))
    }
}
