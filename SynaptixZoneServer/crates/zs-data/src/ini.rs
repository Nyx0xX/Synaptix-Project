//! Cross-platform zero-Win32 `.ini` parser and native `RF_Bin/Initialize/*.ini` loaders:
//! - `CMainThread::LoadWorldSystemINI` @ `0x140179200` (`.c:205987-206014`)
//! - `CMainThread::LoadServerRateINIFile` @ `0x14018ECD0` (`.c:215641-215780`, `_server_rate_ini_data` `.h:17565`)
//! - `MonsterSetInfoData::Load` @ `.c:154886-155027`

use std::collections::HashMap;

use crate::{CaseSafeFs, DataError};

/// Lightweight case-insensitive INI document replacing Win32 `GetPrivateProfileStringA` /
/// `GetPrivateProfileIntA` on Linux and Windows.
#[derive(Debug, Clone, Default)]
pub struct IniDocument {
    sections: HashMap<String, HashMap<String, String>>,
}

impl IniDocument {
    pub fn parse(text: &str) -> Self {
        let mut sections: HashMap<String, HashMap<String, String>> = HashMap::new();
        let mut current_section = String::new();

        for raw_line in text.lines() {
            let without_comment = strip_ini_comment(raw_line).trim();
            if without_comment.is_empty() {
                continue;
            }
            if let Some(inner) = without_comment
                .strip_prefix('[')
                .and_then(|s| s.strip_suffix(']'))
            {
                current_section = inner.trim().to_ascii_lowercase();
                sections.entry(current_section.clone()).or_default();
                continue;
            }
            if let Some((k, v)) = without_comment.split_once('=') {
                let key = k.trim().to_ascii_lowercase();
                let val = v.trim().trim_matches('"').to_string();
                if !key.is_empty() {
                    sections
                        .entry(current_section.clone())
                        .or_default()
                        .insert(key, val);
                }
            }
        }

        Self { sections }
    }

    pub fn from_vfs(vfs: &CaseSafeFs, rel_path: &str) -> Result<Self, DataError> {
        let bytes = vfs.read_bytes(rel_path)?;
        let text = String::from_utf8_lossy(&bytes);
        Ok(Self::parse(&text))
    }

    pub fn get_str(&self, section: &str, key: &str) -> Option<&str> {
        self.sections
            .get(&section.trim().to_ascii_lowercase())?
            .get(&key.trim().to_ascii_lowercase())
            .map(String::as_str)
    }

    pub fn get_i32(&self, section: &str, key: &str, default: i32) -> i32 {
        self.get_str(section, key)
            .and_then(|v| v.parse::<i32>().ok())
            .unwrap_or(default)
    }

    pub fn get_u32(&self, section: &str, key: &str, default: u32) -> u32 {
        self.get_str(section, key)
            .and_then(|v| v.parse::<u32>().ok())
            .unwrap_or(default)
    }

    pub fn get_u8(&self, section: &str, key: &str, default: u8) -> u8 {
        self.get_str(section, key)
            .and_then(|v| v.parse::<u8>().ok())
            .unwrap_or(default)
    }

    pub fn get_f32(&self, section: &str, key: &str, default: f32) -> f32 {
        self.get_str(section, key)
            .and_then(|v| v.parse::<f32>().ok())
            .unwrap_or(default)
    }

    pub fn get_bool(&self, section: &str, key: &str, default: bool) -> bool {
        match self.get_str(section, key) {
            Some(v)
                if v.eq_ignore_ascii_case("true")
                    || v == "1"
                    || v.eq_ignore_ascii_case("yes") =>
            {
                true
            }
            Some(v)
                if v.eq_ignore_ascii_case("false")
                    || v == "0"
                    || v.eq_ignore_ascii_case("no") =>
            {
                false
            }
            _ => default,
        }
    }
}

fn strip_ini_comment(line: &str) -> &str {
    let mut end = line.len();
    if let Some(idx) = line.find(';') {
        end = end.min(idx);
    }
    if let Some(idx) = line.find("//") {
        end = end.min(idx);
    }
    &line[..end]
}

/// Parsed fields from `RF_Bin/Initialize/WorldSystem.ini`.
/// Native: `CMainThread::LoadWorldSystemINI` @ `0x140179200` (`.c:205987-206014`) &
/// `CMainThread::LoadINI` @ `0x1401790A0` (`.c:205934-205986`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WorldSystemIni {
    pub AccountAddress: String,
    pub LimUserNum: u32,
    pub Ver_CheckKey: Option<String>,
    pub UseMessenger: bool,
    pub RankJobHour: u32,
    pub RankJobMin: u32,
    pub AttackSpareDelay: u32,
    /// In the shipped file, but native never reads it (`_ReadEconomyIniFile`, `.c:288166`).
    pub Default_MgrVal: i32,
    /// In the shipped file, but native never reads it. The tax base is `e_nTaxDft` in `zs-sim`.
    pub Default_TaxVal: i32,
    pub Default_OreVal: i32,
    pub KeeperCreateMap: String,
    pub KeeperCreateDummy: String,
    pub KeeperMonsterCode: String,
    pub StoneNum: usize,
}

impl Default for WorldSystemIni {
    fn default() -> Self {
        Self {
            AccountAddress: "127.0.0.1".to_string(),
            LimUserNum: 2532,
            Ver_CheckKey: None,
            UseMessenger: false,
            RankJobHour: 23,
            RankJobMin: 40,
            AttackSpareDelay: 200,
            Default_MgrVal: 1000,
            Default_TaxVal: 33,
            Default_OreVal: 3500,
            KeeperCreateMap: "resources".to_string(),
            KeeperCreateDummy: "dk0001".to_string(),
            KeeperMonsterCode: "04903".to_string(),
            StoneNum: 3,
        }
    }
}

impl WorldSystemIni {
    pub fn from_ini(doc: &IniDocument) -> Self {
        let def = Self::default();
        let ver_key = doc
            .get_str("VersionCheck", "Ver_CheckKey")
            .filter(|s| !s.is_empty())
            .map(ToOwned::to_owned);
        Self {
            AccountAddress: doc
                .get_str("System", "AccountAddress")
                .unwrap_or(&def.AccountAddress)
                .to_string(),
            LimUserNum: doc.get_u32("System", "LimUserNum", def.LimUserNum),
            Ver_CheckKey: ver_key,
            UseMessenger: doc.get_bool("Messenger", "Use", def.UseMessenger),
            RankJobHour: doc.get_u32("RankJob", "JobHour", def.RankJobHour),
            RankJobMin: doc.get_u32("RankJob", "JobMin", def.RankJobMin),
            AttackSpareDelay: doc.get_u32("Rule", "AttackSpareDelay", def.AttackSpareDelay),
            Default_MgrVal: doc.get_i32("Economy", "Default_MgrVal", def.Default_MgrVal),
            Default_TaxVal: doc.get_i32("Economy", "Default_TaxVal", def.Default_TaxVal),
            Default_OreVal: doc.get_i32("Economy", "Default_OreVal", def.Default_OreVal),
            KeeperCreateMap: doc
                .get_str("HolySystem", "KeeperCreateMap")
                .unwrap_or(&def.KeeperCreateMap)
                .to_string(),
            KeeperCreateDummy: doc
                .get_str("HolySystem", "KeeperCreateDummy")
                .unwrap_or(&def.KeeperCreateDummy)
                .to_string(),
            KeeperMonsterCode: doc
                .get_str("HolySystem", "KeeperMonsterCode")
                .unwrap_or(&def.KeeperMonsterCode)
                .to_string(),
            StoneNum: doc.get_u32("HolySystem", "StoneNum", def.StoneNum as u32) as usize,
        }
    }

    pub fn load_from_vfs(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        let doc = IniDocument::from_vfs(vfs, "Initialize/WorldSystem.ini")?;
        Ok(Self::from_ini(&doc))
    }
}

/// Native: `struct _server_rate_ini_data` @ `.h:17565-17589`
/// Loaded by `CMainThread::LoadServerRateINIFile` @ `0x14018ECD0` (`.c:215641-215780`).
#[derive(Debug, Clone, PartialEq)]
pub struct _server_rate_ini_data {
    pub ItemRootRate: f32,
    pub MineSpeedRate: f32,
    pub ForceLiverAccumRate: f32,
    pub MasteryGetRate: f32,
    pub AnimusExpRate: f32,
    pub PlayerExpRate: f32,
    pub DarkHoleRewardRate: f32,
    pub PlayerLostExp: f32,
    pub UnitHitExp: f32,
    pub PremiumMiningSpeed: f32,
    pub PremiumPlayerExp: f32,
    pub PremiumAnimusExp: f32,
    pub PremiumBasseMastery: f32,
    pub PremiumSkillForceMastery: f32,
    pub PremiumItemDrop: f32,
    pub PremiumPvpPointRate: f32,
    pub PremiumPlayerLostExp: f32,
    pub byBindHQ: u8,
    pub bySetteMineElanMap: u8,
    pub byScrollItem: u8,
    pub byCashItem: u8,
    pub byAddCharacter: u8,
}

impl Default for _server_rate_ini_data {
    fn default() -> Self {
        Self {
            ItemRootRate: 1.0,
            MineSpeedRate: 1.0,
            ForceLiverAccumRate: 1.0,
            MasteryGetRate: 1.0,
            AnimusExpRate: 1.0,
            PlayerExpRate: 1.0,
            DarkHoleRewardRate: 1.0,
            PlayerLostExp: 1.0,
            UnitHitExp: 1.0,
            PremiumMiningSpeed: 2.0,
            PremiumPlayerExp: 2.0,
            PremiumAnimusExp: 2.0,
            PremiumBasseMastery: 2.0,
            PremiumSkillForceMastery: 2.0,
            PremiumItemDrop: 2.0,
            PremiumPvpPointRate: 1.0,
            PremiumPlayerLostExp: 2.0,
            byBindHQ: 0,
            bySetteMineElanMap: 0,
            byScrollItem: 0,
            byCashItem: 0,
            byAddCharacter: 0,
        }
    }
}

impl _server_rate_ini_data {
    pub fn from_ini(doc: &IniDocument) -> Self {
        let d = Self::default();
        let sette_elan = doc
            .get_str("Infinite Guild Major War", "Major_Sette_Mine_Elan_Map")
            .or_else(|| doc.get_str("Infinite Guild Major War", "Major_Sette_Mine_Map"))
            .and_then(|v| v.parse::<u8>().ok())
            .unwrap_or(d.bySetteMineElanMap);
        Self {
            ItemRootRate: doc.get_f32("Server Rate", "ItemRootRate", d.ItemRootRate),
            MineSpeedRate: doc.get_f32("Server Rate", "MineSpeedRate", d.MineSpeedRate),
            ForceLiverAccumRate: doc.get_f32(
                "Server Rate",
                "ForceLiverAccumRate",
                d.ForceLiverAccumRate,
            ),
            MasteryGetRate: doc.get_f32("Server Rate", "MasteryGetRate", d.MasteryGetRate),
            AnimusExpRate: doc.get_f32("Server Rate", "AnimusExpRate", d.AnimusExpRate),
            PlayerExpRate: doc.get_f32("Server Rate", "PlayerExpRate", d.PlayerExpRate),
            DarkHoleRewardRate: doc.get_f32(
                "Server Rate",
                "DarkHoleRewardRate",
                d.DarkHoleRewardRate,
            ),
            PlayerLostExp: doc.get_f32("Server Rate", "PlayerDieExpRate", d.PlayerLostExp),
            UnitHitExp: doc.get_f32("Server Rate", "UnitHitExp", d.UnitHitExp),
            PremiumMiningSpeed: doc.get_f32(
                "Premium PCRoom Rate",
                "MineSpeedRate",
                d.PremiumMiningSpeed,
            ),
            PremiumPlayerExp: doc.get_f32(
                "Premium PCRoom Rate",
                "PlayerExpRate",
                d.PremiumPlayerExp,
            ),
            PremiumAnimusExp: doc.get_f32(
                "Premium PCRoom Rate",
                "AnimusExpRate",
                d.PremiumAnimusExp,
            ),
            PremiumBasseMastery: doc.get_f32(
                "Premium PCRoom Rate",
                "MasteryGetRate",
                d.PremiumBasseMastery,
            ),
            PremiumSkillForceMastery: doc.get_f32(
                "Premium PCRoom Rate",
                "ForceLiverAccumRate",
                d.PremiumSkillForceMastery,
            ),
            PremiumItemDrop: doc.get_f32(
                "Premium PCRoom Rate",
                "ItemRootRate",
                d.PremiumItemDrop,
            ),
            // Native `.c:215740` queries `"PvpPointRate "` with trailing space; `IniDocument` trims keys cleanly.
            PremiumPvpPointRate: doc.get_f32(
                "Premium PCRoom Rate",
                "PvpPointRate",
                d.PremiumPvpPointRate,
            ),
            PremiumPlayerLostExp: doc.get_f32(
                "Premium PCRoom Rate",
                "PlayerDieExpRate",
                d.PremiumPlayerLostExp,
            ),
            byBindHQ: doc.get_u8("Infinite Guild Major War", "Major_Bind_HQ", d.byBindHQ),
            bySetteMineElanMap: sette_elan,
            byScrollItem: doc.get_u8(
                "Infinite Guild Major War",
                "Major_Scroll_Item",
                d.byScrollItem,
            ),
            byCashItem: doc.get_u8("Infinite Guild Major War", "Major_Cash_Item", d.byCashItem),
            byAddCharacter: doc.get_u8(
                "Infinite Guild Major War",
                "Major_Add_Character",
                d.byAddCharacter,
            ),
        }
    }

    pub fn load_from_vfs(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        let doc = IniDocument::from_vfs(vfs, "Initialize/ServerRate.ini")?;
        Ok(Self::from_ini(&doc))
    }
}

/// `RF_Bin/Initialize/PvpCashPoint.ini` (`CPvpCashMng::LoadData`, `.c:447328`). Without the file
/// all values are 0 and no kill gives PvP cash.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct PvpCashIni {
    /// Item code and the cash it pays back.
    pub talics: Vec<(String, i32)>,
    class_values: Vec<(String, u8)>,
    /// Level and the most temporary cash; the least is the same below zero.
    limits: Vec<(u8, i32)>,
}

impl PvpCashIni {
    pub fn load(vfs: &CaseSafeFs) -> Self {
        let Ok(doc) = IniDocument::from_vfs(vfs, "Initialize/PvpCashPoint.ini") else {
            return Self::default();
        };
        let pairs = |section: &str, count: &str, key: &str| -> Vec<(String, i32)> {
            (0..doc.get_i32(section, count, 0))
                .filter_map(|i| {
                    let line = doc.get_str(section, &format!("{key}{i}"))?;
                    let mut words = line.split_whitespace();
                    Some((words.next()?.to_string(), words.next()?.parse().ok()?))
                })
                .collect()
        };
        let first = doc.get_i32("LimitPvpPoint", "StartLv", 0);
        let levels = first..first + doc.get_i32("LimitPvpPoint", "LevelCnt", 0);
        Self {
            talics: pairs("TalikRecorver", "TalikNum", "talik"),
            class_values: pairs("ClassValue", "ClassNum", "class")
                .into_iter()
                .map(|(code, value)| (code, value as u8))
                .collect(),
            limits: levels
                .map(|lv| (lv as u8, doc.get_i32("LimitPvpPoint", &format!("lv{lv}"), 0)))
                .collect(),
        }
    }

    pub fn class_value(&self, class_code: &str) -> u8 {
        self.class_values.iter().find(|c| c.0 == class_code).map_or(0, |c| c.1)
    }

    /// 0 for a level that is not in the file.
    pub fn most(&self, level: u8) -> f64 {
        self.limits.iter().find(|l| l.0 == level).map_or(0.0, |l| f64::from(l.1))
    }
}

/// Parsed fields from `RF_Bin/Initialize/MonsterSet.ini`.
/// Native: `MonsterSetInfoData::Load` @ `.c:154886-155027`.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSetIni {
    pub eLevel_ContSF_Time: [[u32; 7]; 4],
    pub MonsterLostTargetDistance: f32,
    pub MonsterForcePowerRate: u32,
    pub MonsDebuffTol: [u32; 7],
    pub rotate_blocks: Vec<(String, String)>,
    /// `[DROPRATE] SAME_WITH_MONSTER`: loot rate in percent when the level gap is zero.
    pub m_iMonsterLootRateSame: u32,
    /// `[DROPRATE] BIG_1..10_MONSTER`: monster above the player (index = gap - 1).
    pub m_iMonsterLootingRateUp: [u32; 10],
    /// `[DROPRATE] SMALL_1..10_MONSTER`: monster below the player (index = gap - 1).
    pub m_iMonsterLootingRateDown: [u32; 10],
}

impl Default for MonsterSetIni {
    fn default() -> Self {
        Self {
            eLevel_ContSF_Time: [
                [6, 7, 8, 9, 11, 13, 15],
                [6, 7, 8, 9, 11, 13, 15],
                [12, 4, 4, 4, 4, 4, 4],
                [15, 3, 3, 3, 3, 3, 3],
            ],
            MonsterLostTargetDistance: 430.0,
            MonsterForcePowerRate: 30,
            MonsDebuffTol: [60; 7],
            rotate_blocks: Vec::new(),
            m_iMonsterLootRateSame: 100,
            m_iMonsterLootingRateUp: [100; 10],
            m_iMonsterLootingRateDown: [100; 10],
        }
    }
}

impl MonsterSetIni {
    pub fn from_ini(doc: &IniDocument) -> Self {
        let mut out = Self {
            MonsterLostTargetDistance: doc.get_f32("Common", "MonsterLostTargetDistance", 430.0),
            MonsterForcePowerRate: doc.get_u32("Common", "MonsterForcePowerRate", 30),
            ..Self::default()
        };

        for (i, row) in out.eLevel_ContSF_Time.iter_mut().enumerate() {
            let key = format!("eLevel_ContSF_Time_{i}");
            if let Some(raw) = doc.get_str("Common", &key) {
                for (slot, tok) in row.iter_mut().zip(raw.split_whitespace()) {
                    if let Ok(v) = tok.parse::<u32>() {
                        *slot = v;
                    }
                }
            }
        }

        for (lv, slot) in out.MonsDebuffTol.iter_mut().enumerate() {
            let key = format!("lv_{lv}");
            *slot = doc.get_u32("MonsDebuffTol", &key, 60);
        }

        // Native `.c:154979-155007`: a missing or zero entry repeats the previous one.
        out.m_iMonsterLootRateSame = doc.get_u32("DROPRATE", "SAME_WITH_MONSTER", 100);
        for (prefix, rates) in [
            ("BIG", &mut out.m_iMonsterLootingRateUp),
            ("SMALL", &mut out.m_iMonsterLootingRateDown),
        ] {
            let mut previous = 100;
            for (i, slot) in rates.iter_mut().enumerate() {
                let key = format!("{prefix}_{}_MONSTER", i + 1);
                let rate = doc.get_u32("DROPRATE", &key, 0);
                if rate != 0 {
                    previous = rate;
                }
                *slot = previous;
            }
        }

        let blk_count = doc.get_u32("MonsRotBlk", "m_nMonBlkCount", 0) as usize;
        for idx in 0..blk_count.min(2048) {
            let key = format!("Blk_{idx}");
            if let Some(raw) = doc.get_str("MonsRotBlk", &key) {
                let mut parts = raw.split_whitespace();
                if let (Some(map_code), Some(blk_code)) = (parts.next(), parts.next()) {
                    out.rotate_blocks.push((
                        map_code.to_ascii_lowercase(),
                        blk_code.to_ascii_lowercase(),
                    ));
                }
            }
        }

        out
    }

    pub fn load_from_vfs(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        let doc = IniDocument::from_vfs(vfs, "Initialize/MonsterSet.ini")?;
        Ok(Self::from_ini(&doc))
    }

    /// Native: `MonsterSetInfoData::GetMonsterDropRate` (`.c:155175`).
    /// `diff_level` is monster level minus player level (already reduced by `m_nUpLooting`).
    pub fn GetMonsterDropRate(&self, diff_level: i32) -> u32 {
        let step = (diff_level.unsigned_abs().min(10) as usize).saturating_sub(1);
        match diff_level.signum() {
            0 => self.m_iMonsterLootRateSame,
            1 => self.m_iMonsterLootingRateUp[step],
            _ => self.m_iMonsterLootingRateDown[step],
        }
    }

    /// Native: `MonsterSetInfoData::IsRotateBlock` (`.c:168249`)
    pub fn IsRotateBlock(&self, map_code: &str, block_code: &str) -> bool {
        let m = map_code.to_ascii_lowercase();
        let b = block_code.to_ascii_lowercase();
        self.rotate_blocks
            .iter()
            .any(|(mc, bc)| mc == &m && bc == &b)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn monster_drop_rate_table_repeats_the_previous_entry_when_missing() {
        let ini = MonsterSetIni::from_ini(&IniDocument::parse(
            "[DROPRATE]\nSAME_WITH_MONSTER = 95\nBIG_1_MONSTER = 90\nBIG_3_MONSTER = 80\n\
             BIG_10_MONSTER = 20\nSMALL_1_MONSTER = 100\nSMALL_4_MONSTER = 60\n",
        ));
        assert_eq!(ini.GetMonsterDropRate(0), 95);
        assert_eq!(ini.GetMonsterDropRate(1), 90);
        assert_eq!(ini.GetMonsterDropRate(2), 90);
        assert_eq!(ini.GetMonsterDropRate(9), 80);
        assert_eq!(ini.GetMonsterDropRate(10), 20);
        assert_eq!(ini.GetMonsterDropRate(200), 20);
        assert_eq!(ini.GetMonsterDropRate(-3), 100);
        assert_eq!(ini.GetMonsterDropRate(-4), 60);
        assert_eq!(ini.GetMonsterDropRate(-200), 60);
    }
}
