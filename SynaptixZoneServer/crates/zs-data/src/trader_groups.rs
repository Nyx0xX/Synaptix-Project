//! Categories of the unmanned trader (auction house), read from
//! `RF_Bin/Initialize/UnmendTrader.xml`.
//!
//! Native: `CUnmannedTraderGroupIDInfo::LoadXML` (`.c:391918`), `CUnmannedTraderDivisionInfo::LoadXML`
//! (`.c:379517`), `CUnmannedTraderClassInfoTableType::LoadXML` (`.c:387507`) and the sub-class
//! loaders at `.c:390627`, `.c:390967` and `.c:391124`.

#![allow(non_snake_case)]

use crate::tables::GameDataTables;
use crate::{CaseSafeFs, DataError};

const XML_PATH: &str = "Initialize/UnmendTrader.xml";
/// Force scrolls and force items: the only table a `forcelivergrade` sub-class accepts.
const TABLE_FORCE_ITEM: u8 = 15;

/// Native: `CUnmannedTraderItemCodeInfo`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ItemCodeRange {
    pub code: String,
    pub start: u32,
    pub end: u32,
}

impl ItemCodeRange {
    /// Native: `CUnmannedTraderItemCodeInfo::operator==` (`.c:395956`): the code starts with
    /// ours and its first number is inside the range.
    pub fn matches(&self, item_code: &str) -> bool {
        if !item_code.starts_with(&self.code) {
            return false;
        }
        if self.start == 0 && self.end == 0 {
            return true;
        }
        let Some(first) = item_code.find(|c: char| c.is_ascii_digit()) else {
            return false;
        };
        let digits: String = item_code[first..]
            .chars()
            .take_while(char::is_ascii_digit)
            .collect();
        digits
            .parse::<u32>()
            .is_ok_and(|n| self.start <= n && n <= self.end)
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum SubClassRule {
    /// A class without `<subclass>` entries takes everything into sub-class 0.
    Default,
    Code(Vec<ItemCodeRange>),
    ForceGrade(u8),
    Level { min: u8, max: u8 },
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TraderSubClass {
    pub id: u8,
    pub rule: SubClassRule,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TraderClass {
    pub id: u8,
    pub table_code: u8,
    /// `type="table and code"` classes also filter on the item code.
    pub codes: Option<Vec<ItemCodeRange>>,
    pub sub_classes: Vec<TraderSubClass>,
}

/// The `query` of a `<sorttype>`, which is an SQL `order by` text in the native server.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TraderSort {
    Serial,
    PriceAsc,
    PriceDesc,
    LevelAsc,
    LevelDesc,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TraderDivision {
    pub id: u8,
    pub sorts: Vec<(u8, TraderSort)>,
    pub classes: Vec<TraderClass>,
}

/// Where an item is listed.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct TraderGroup {
    pub division: u8,
    pub class: u8,
    pub sub_class: u8,
    /// Position of the class among the classes of all divisions.
    pub list_index: u32,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct TraderGroups {
    pub divisions: Vec<TraderDivision>,
}

struct Tag<'a> {
    name: &'a str,
    attrs: Vec<(&'a str, &'a str)>,
    closing: bool,
    empty: bool,
}

impl Tag<'_> {
    fn text(&self, name: &str) -> Option<&str> {
        self.attrs.iter().find(|a| a.0 == name).map(|a| a.1)
    }

    fn number(&self, name: &str) -> Option<u32> {
        self.text(name)?.trim().parse().ok()
    }

    fn byte(&self, name: &str) -> Result<u8, DataError> {
        self.number(name)
            .and_then(|n| u8::try_from(n).ok())
            .ok_or_else(|| bad(&format!("<{}> has no valid `{name}`", self.name)))
    }
}

fn bad(what: &str) -> DataError {
    DataError::IntegrityValidationFailed(format!("{XML_PATH}: {what}"))
}

fn parse_attrs(mut text: &str) -> Vec<(&str, &str)> {
    let mut out = Vec::new();
    while let Some((name, rest)) = text.split_once('=') {
        let rest = rest.trim_start();
        let Some(quote) = rest.chars().next().filter(|c| matches!(c, '"' | '\'')) else {
            break;
        };
        let Some((value, tail)) = rest[1..].split_once(quote) else {
            break;
        };
        out.push((name.trim(), value));
        text = tail;
    }
    out
}

/// Splits the file into tags. Comments, the declaration and text are skipped.
fn tags(xml: &str) -> Vec<Tag<'_>> {
    let mut out = Vec::new();
    let mut rest = xml;
    while let Some(open) = rest.find('<') {
        rest = &rest[open..];
        if rest.starts_with("<!--") {
            match rest.find("-->") {
                Some(end) => rest = &rest[end + 3..],
                None => break,
            }
            continue;
        }
        let Some(end) = rest.find('>') else { break };
        let body = &rest[1..end];
        rest = &rest[end + 1..];
        if body.starts_with(['?', '!']) {
            continue;
        }
        let closing = body.starts_with('/');
        let empty = body.ends_with('/');
        let body = body.trim_matches('/').trim();
        let (name, attrs) = body
            .split_once(char::is_whitespace)
            .unwrap_or((body, ""));
        out.push(Tag {
            name,
            attrs: parse_attrs(attrs),
            closing,
            empty,
        });
    }
    out
}

fn code_range(tag: &Tag<'_>) -> Option<ItemCodeRange> {
    Some(ItemCodeRange {
        code: tag.text("code")?.to_string(),
        start: tag.number("startindex").unwrap_or(0),
        end: tag.number("endindex").unwrap_or(0),
    })
}

impl TraderGroups {
    pub fn load(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        // The comments are Korean (EUC-KR); every tag and attribute is ASCII.
        let bytes = vfs.read_bytes(XML_PATH)?;
        Self::parse(&String::from_utf8_lossy(&bytes))
    }

    pub fn parse(xml: &str) -> Result<Self, DataError> {
        let mut groups = Self::default();
        let mut in_sub_class = false;
        for tag in tags(xml) {
            if tag.closing {
                in_sub_class &= tag.name != "subclass";
                continue;
            }
            match tag.name {
                "UnmannedTrader" => {}
                "division" => groups.divisions.push(TraderDivision {
                    id: tag.byte("id")?,
                    sorts: Vec::new(),
                    classes: Vec::new(),
                }),
                "sorttype" => {
                    let sort = match tag.text("query").map(str::trim) {
                        Some("s.price asc") => TraderSort::PriceAsc,
                        Some("s.price desc") => TraderSort::PriceDesc,
                        Some("si.lv asc") => TraderSort::LevelAsc,
                        Some("si.lv desc") => TraderSort::LevelDesc,
                        Some("si.serial asc") => TraderSort::Serial,
                        other => return Err(bad(&format!("unknown sort {other:?}"))),
                    };
                    let id = tag.byte("id")?;
                    groups.last_division()?.sorts.push((id, sort));
                }
                "class" => {
                    let class = TraderClass {
                        id: tag.byte("id")?,
                        table_code: tag.byte("tableIndex")?,
                        codes: (tag.text("type") == Some("table and code")).then(Vec::new),
                        sub_classes: Vec::new(),
                    };
                    groups.last_division()?.classes.push(class);
                }
                "subclass" => {
                    let rule = match tag.text("type") {
                        Some("level") => SubClassRule::Level {
                            min: tag.byte("min")?,
                            max: tag.byte("max")?,
                        },
                        Some("forcelivergrade") => SubClassRule::ForceGrade(tag.byte("grade")?),
                        Some("code") => SubClassRule::Code(code_range(&tag).into_iter().collect()),
                        Some("default") => SubClassRule::Default,
                        other => return Err(bad(&format!("unknown sub-class {other:?}"))),
                    };
                    let id = tag.byte("id")?;
                    groups.last_class()?.sub_classes.push(TraderSubClass { id, rule });
                    in_sub_class = !tag.empty;
                }
                "code" => {
                    let range = code_range(&tag).ok_or_else(|| bad("<code> without a code"))?;
                    let class = groups.last_class()?;
                    let list = if in_sub_class {
                        match class.sub_classes.last_mut().map(|s| &mut s.rule) {
                            Some(SubClassRule::Code(list)) => Some(list),
                            _ => None,
                        }
                    } else {
                        class.codes.as_mut()
                    };
                    if let Some(list) = list {
                        list.push(range);
                    }
                }
                other => return Err(bad(&format!("unknown tag <{other}>"))),
            }
        }
        for class in groups.divisions.iter_mut().flat_map(|d| &mut d.classes) {
            if class.sub_classes.is_empty() {
                class.sub_classes.push(TraderSubClass {
                    id: 0,
                    rule: SubClassRule::Default,
                });
            }
        }
        for division in &mut groups.divisions {
            if division.sorts.is_empty() {
                division.sorts.push((0, TraderSort::Serial));
            }
        }
        Ok(groups)
    }

    fn last_division(&mut self) -> Result<&mut TraderDivision, DataError> {
        self.divisions
            .last_mut()
            .ok_or_else(|| bad("entry outside a <division>"))
    }

    fn last_class(&mut self) -> Result<&mut TraderClass, DataError> {
        self.last_division()?
            .classes
            .last_mut()
            .ok_or_else(|| bad("entry outside a <class>"))
    }

    /// Native: `CUnmannedTraderGroupIDInfo::GetGroupID` (`.c:392267`): where an item is listed,
    /// or `None` when the trader does not take it.
    pub fn group_of(
        &self,
        tables: &GameDataTables,
        table_code: u8,
        item_index: u16,
    ) -> Option<TraderGroup> {
        let code = tables.item_code(table_code, item_index)?;
        let mut before = 0u32;
        for division in &self.divisions {
            for (i, class) in division.classes.iter().enumerate() {
                let fits = class.table_code == table_code
                    && class
                        .codes
                        .as_ref()
                        .is_none_or(|list| list.iter().any(|c| c.matches(&code)));
                if !fits {
                    continue;
                }
                let sub = class.sub_classes.iter().find(|s| match &s.rule {
                    SubClassRule::Default => true,
                    SubClassRule::Code(list) => list.iter().any(|c| c.matches(&code)),
                    SubClassRule::Level { min, max } => {
                        let level = tables.GetItemEquipLevel(table_code, item_index);
                        i32::from(*min) <= level && level <= i32::from(*max)
                    }
                    SubClassRule::ForceGrade(grade) => {
                        table_code == TABLE_FORCE_ITEM
                            && tables.force_item_level(item_index) == Some(i32::from(*grade))
                    }
                });
                if let Some(sub) = sub {
                    return Some(TraderGroup {
                        division: division.id,
                        class: class.id,
                        sub_class: sub.id,
                        list_index: before + i as u32,
                    });
                }
            }
            before += division.classes.len() as u32;
        }
        None
    }

    /// Native: `CUnmannedTraderGroupIDInfo::IsExistGroupID` (`.c:392345`): the list index and
    /// sort order of a search, or `None` when the category does not exist.
    pub fn find(
        &self,
        division: u8,
        class: u8,
        sub_class: u8,
        sort: u8,
    ) -> Option<(u32, TraderSort)> {
        let mut before = 0u32;
        for d in &self.divisions {
            if d.id == division {
                let order = d.sorts.iter().find(|s| s.0 == sort)?.1;
                let at = d.classes.iter().position(|c| {
                    c.id == class && c.sub_classes.iter().any(|s| s.id == sub_class)
                })?;
                return Some((before + at as u32, order));
            }
            before += d.classes.len() as u32;
        }
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn code_ranges_follow_the_native_comparison() {
        let range = |code: &str, start, end| ItemCodeRange {
            code: code.into(),
            start,
            end,
        };
        assert!(range("iwk", 1, 65).matches("iwkna55"));
        assert!(!range("iwk", 1, 40).matches("iwkna55"));
        assert!(!range("iwk", 1, 65).matches("iwsna55"));
        assert!(!range("iwk", 1, 65).matches("iwkna"));
        assert!(range("iwk", 0, 0).matches("iwkna"));
    }

    #[test]
    fn live_rf_bin_trader_categories_load_if_present() {
        let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
        if !root.is_dir() {
            eprintln!("RF_Bin not found, live data test skipped");
            return;
        }
        let vfs = CaseSafeFs::build(&root).unwrap();
        let tables = GameDataTables::DataFileInit(&vfs).unwrap();
        let groups = &tables.trader_groups;
        assert_eq!(groups.divisions.len(), 10);
        let subs: usize = groups
            .divisions
            .iter()
            .flat_map(|d| &d.classes)
            .flat_map(|c| &c.sub_classes)
            .filter(|s| s.rule != SubClassRule::Default)
            .count();
        assert_eq!(subs, 220);
        // Every category an item is put into can also be searched.
        let mut listed = 0;
        for (table, data) in tables.m_tblItemData.iter().enumerate() {
            for index in 0..data.record_count() {
                let Some(g) = groups.group_of(&tables, table as u8, index as u16) else {
                    continue;
                };
                listed += 1;
                let (list_index, _) = groups.find(g.division, g.class, g.sub_class, 0).unwrap();
                assert_eq!(list_index, g.list_index);
            }
        }
        assert!(listed > 1_000, "{listed} items can be listed");
        assert_eq!(groups.find(0, 0, 99, 0), None);
        assert_eq!(groups.find(0, 0, 0, 99), None);
        assert_eq!(groups.find(0xFF, 0, 0, 0), None);
    }
}
