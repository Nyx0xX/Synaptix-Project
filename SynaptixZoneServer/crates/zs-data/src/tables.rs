//! Master `RF_Bin/script/*.dat` table loader (`CMainThread::DataFileInit` @ `0x140178260`,
//! RVA `0x178260`, `.c:205469-205933`) and integrity checker (`CMainThread::check_loaded_data`
//! @ `0x14018D2B0`, `.c:214956-215307`).

use std::sync::Arc;

use crate::craft_tables::CraftTables;
use crate::ini::PvpCashIni;
use crate::holy_tables::HolyTables;
use crate::dungeon_tables::{load_dungeon_quests, DungeonQuest};
use crate::quest_tables::QuestTables;
use crate::ini::{AggroIni, MonsterSetIni, WorldSystemIni, _server_rate_ini_data};
use crate::native_rows::{AnimusRow, MasteryLimit};
use crate::trader_groups::TraderGroups;
use crate::{CRecordData, CaseSafeFs, DataError, _base_fld, _record_bin_header};

/// Exact 37 item `.dat` files & struct strides matching native `ItemDataFile[37]` (`.c:31241-31280`).
/// Mixed-case disk variants (`baTteryItem.dat`, `cloaKItem.dat`, `bagItem.dat`, `MakeToolItem.dat`,
/// `FireCracker.dat`) resolve deterministically on Linux through [`CaseSafeFs`].
pub const ITEM_DATA_FILES: [(&str, usize); 37] = [
    ("script/UpperItem.dat", 540),
    ("script/LowerItem.dat", 540),
    ("script/GauntletItem.dat", 540),
    ("script/ShoeItem.dat", 540),
    ("script/HelmetItem.dat", 540),
    ("script/ShieldItem.dat", 540),
    ("script/WeaponItem.dat", 844),
    ("script/CloakItem.dat", 544),
    ("script/RingItem.dat", 468),
    ("script/AmuletItem.dat", 468),
    ("script/BulletItem.dat", 640),
    ("script/MaketoolItem.dat", 424),
    ("script/BagItem.dat", 392),
    ("script/PotionItem.dat", 664),
    ("script/FaceItem.dat", 276),
    ("script/ForceItem.dat", 452),
    ("script/BatteryItem.dat", 400),
    ("script/OreItem.dat", 352),
    ("script/ResourceItem.dat", 568),
    ("script/UnitKeyItem.dat", 356),
    ("script/BootyItem.dat", 396),
    ("script/MapItem.dat", 456),
    ("script/TOWNItem.dat", 536),
    ("script/BattleDungeonItem.dat", 688),
    ("script/AnimusItem.dat", 392),
    ("script/GuardTowerItem.dat", 788),
    ("script/TrapItem.dat", 660),
    ("script/SiegeKitItem.dat", 504),
    ("script/TicketItem.dat", 528),
    ("script/EventItem.dat", 200),
    ("script/RecoveryItem.dat", 412),
    ("script/BoxItem.dat", 412),
    ("script/FIRECRACKER.dat", 412),
    ("script/UNmannedminer.dat", 520),
    ("script/RadarItem.dat", 524),
    ("script/NPCLinkItem.dat", 492),
    ("script/CouponItem.dat", 420),
];

/// Native `m_tblEffectData[0..4]` (`effect_code_skill = 0`, `effect_code_force = 1`,
/// `effect_code_class = 2`, `effect_code_throw = 3`) @ `.c:205530-205546`.
pub const EFFECT_DATA_FILES: [(&str, usize); 4] = [
    ("script/skill.dat", 1168),
    ("script/force.dat", 1088),
    ("script/ClassSkill.dat", 1168),
    ("script/BulletItemEffect.dat", 1168),
];

/// Native `m_tblUnitPart[0..6]` (MAU parts, `sizeof == 0x204 == 516`) @ `.c:205591-205609`.
pub const UNIT_PART_FILES: [(&str, usize); 6] = [
    ("script/UnitHead.dat", 516),
    ("script/UnitUpper.dat", 516),
    ("script/UnitLower.dat", 516),
    ("script/UnitArms.dat", 516),
    ("script/UnitShoulder.dat", 516),
    ("script/UnitBack.dat", 516),
];

/// Native `LoadMasteryLimFile` (`.c:61730`), in class type order.
pub const MASTERY_LIMIT_FILES: [&str; 4] = [
    "script/WarriorMasteryLimit.dat",
    "script/RangerMasteryLimit.dat",
    "script/SpiritualistMasteryLimit.dat",
    "script/SpecialistMasteryLimit.dat",
];

/// Native `CAnimus::SetStaticMember` (`.c:135373-135380`), one file per row of `AnimusItem.dat`.
pub const ANIMUS_FILES: [&str; 8] = [
    "script/PaimonCharacter.dat",
    "script/HecateCharacter.dat",
    "script/InannaCharacter.dat",
    "script/IsisCharacter.dat",
    "script/PaimonCharacter_S.dat",
    "script/HecateCharacter_S.dat",
    "script/InannaCharacter_S.dat",
    "script/IsisCharacter_S.dat",
];

/// Compact 4-byte summary extracted from `script/MobMessage_str.dat` (`230,472 B` / row).
/// Native `DataFileInit` (`.c:205562-205705`) extracts `{wIndex = atoi(m_strCode), byUsingNum = m_nUsingNum}`
/// and immediately frees the `85.9 MB` `m_tblMobMessage` string buffer.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct MobMessageEntry {
    pub wIndex: u16,
    pub byUsingNum: u8,
}

/// Compact decoded summary of native `struct _class_fld : _base_fld` (`sizeof == 2256`, `.h:19956-19985`)
/// used by `CUserDB::Insert_Char_Request` (`0x1400C9F60`), `CUserDB::FirstSettingData` (`0x1400D26F0`),
/// and `CPlayer::CalcAddPointByClass` (`_CalcMaxHP`/`_CalcMaxFP`/`_CalcMaxSP` @ `0x140035A40..0x140035ED0`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ClassRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nRaceCode: i32,
    pub m_nClass: i32,
    pub m_nGrade: i32,
    pub m_nUpGradeLv: i32,
    pub m_nBnsForHP: i32,
    pub m_nBnsForFP: i32,
    pub m_nBnsForSP: i32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DataLoadSummary {
    pub table_count: usize,
    pub total_records: usize,
    pub item_records: usize,
    pub monster_records: usize,
    pub npc_records: usize,
}

/// Complete validated M1 game data tables loaded from `RF_Bin/` via [`CaseSafeFs`].
/// Native authority: `CMainThread::DataFileInit` @ `0x140178260` (`.c:205469-205933`).
#[derive(Debug, Clone)]
pub struct GameDataTables {
    pub world_system_ini: WorldSystemIni,
    pub server_rate_ini: _server_rate_ini_data,
    pub monster_set_ini: MonsterSetIni,
    pub aggro_ini: AggroIni,
    pub cash_events: crate::ini::CashEventsIni,
    pub point_events: crate::ini::PointEventsIni,
    /// `Default_OreVal` of `WorldSystem.ini`.
    pub ore_base_rate: i32,
    pub time_limit_ini: crate::ini::TimeLimitIni,
    pub ship_times: Vec<crate::holy_tables::ShipTime>,
    pub regions: Arc<Vec<crate::regions::RegionMap>>,
    pub pc_room: Arc<crate::pc_room::PcRoomGifts>,
    pub m_tblItemData: Vec<CRecordData>,
    pub m_tblEffectData: Vec<CRecordData>,
    pub m_tblPotionEffectData: CRecordData,
    pub m_tblPotionCheckData: CRecordData,
    pub m_tblClass: CRecordData,
    pub m_tblGrade: CRecordData,
    pub m_tblPlayer: CRecordData,
    pub m_tblMonster: CRecordData,
    pub m_tblNPC: CRecordData,
    pub m_tblExp: CRecordData,
    /// `s_tblLimMastery`: mastery limits by class type (`MASTERY_LIMIT_FILES`).
    pub m_tblMasteryLimit: Vec<CRecordData>,
    /// `CAnimus::s_tblParameter`: growth of each animus kind (`ANIMUS_FILES`).
    pub m_tblAnimusGrowth: Vec<CRecordData>,
    pub m_tblItemLoot: CRecordData,
    pub m_tblOreCutting: CRecordData,
    pub m_tblItemMakeData: CRecordData,
    pub m_tblItemCombineData: CRecordData,
    pub m_tblItemExchangeData: CRecordData,
    pub m_tblItemUpgrade: CRecordData,
    pub m_tblUnitPart: Vec<CRecordData>,
    pub m_tblUnitBullet: CRecordData,
    pub m_tblUnitFrame: CRecordData,
    pub m_tblMonsterAI: CRecordData,
    pub m_tblStore: CRecordData,
    pub m_tblCashShop: Option<CRecordData>,
    /// Prices of the shop per country, by the same record code.
    pub m_tblCashPrice: Option<CRecordData>,
    pub m_tblSetItemEff: Option<CRecordData>,
    pub m_tblMountItem: Option<CRecordData>,
    pub mob_messages: Vec<MobMessageEntry>,
    /// Auction house categories (`Initialize/UnmendTrader.xml`).
    pub trader_groups: TraderGroups,
    pub craft: Arc<CraftTables>,
    pub quests: Arc<QuestTables>,
    pub pvp_cash_ini: PvpCashIni,
    pub holy: Arc<HolyTables>,
    /// By the record of `BattleDungeonItem.dat`.
    pub dungeons: Arc<Vec<Option<DungeonQuest>>>,
}

impl Default for GameDataTables {
    fn default() -> Self {
        Self {
            world_system_ini: WorldSystemIni::default(),
            server_rate_ini: _server_rate_ini_data::default(),
            monster_set_ini: MonsterSetIni::default(),
            aggro_ini: AggroIni::default(),
            cash_events: Default::default(),
            point_events: Default::default(),
            ore_base_rate: 10_000,
            time_limit_ini: Default::default(),
            ship_times: Vec::new(),
            regions: Default::default(),
            pc_room: Default::default(),
            m_tblItemData: vec![CRecordData::default(); 36],
            m_tblEffectData: vec![CRecordData::default(); 4],
            m_tblPotionEffectData: CRecordData::default(),
            m_tblPotionCheckData: CRecordData::default(),
            m_tblClass: CRecordData::default(),
            m_tblGrade: CRecordData::default(),
            m_tblPlayer: CRecordData::default(),
            m_tblMonster: CRecordData::default(),
            m_tblNPC: CRecordData::default(),
            m_tblExp: CRecordData::default(),
            m_tblMasteryLimit: Vec::new(),
            m_tblAnimusGrowth: Vec::new(),
            m_tblItemLoot: CRecordData::default(),
            m_tblOreCutting: CRecordData::default(),
            m_tblItemMakeData: CRecordData::default(),
            m_tblItemCombineData: CRecordData::default(),
            m_tblItemExchangeData: CRecordData::default(),
            m_tblItemUpgrade: CRecordData::default(),
            m_tblUnitPart: vec![CRecordData::default(); 6],
            m_tblUnitBullet: CRecordData::default(),
            m_tblUnitFrame: CRecordData::default(),
            m_tblMonsterAI: CRecordData::default(),
            m_tblStore: CRecordData::default(),
            m_tblCashShop: None,
            m_tblCashPrice: None,
            m_tblSetItemEff: None,
            m_tblMountItem: None,
            mob_messages: Vec::new(),
            trader_groups: TraderGroups::default(),
            craft: Arc::default(),
            quests: Arc::default(),
            pvp_cash_ini: PvpCashIni::default(),
            holy: Arc::default(),
            dungeons: Arc::default(),
        }
    }
}

impl GameDataTables {
    fn load_table(
        vfs: &CaseSafeFs,
        rel_path: &str,
        expected_stride: usize,
    ) -> Result<CRecordData, DataError> {
        let bytes = vfs.read_bytes(rel_path)?;
        CRecordData::LoadRecordData_FromBytes(rel_path, &bytes, Some(expected_stride))
    }

    fn extract_mob_messages(vfs: &CaseSafeFs) -> Result<Vec<MobMessageEntry>, DataError> {
        const MOB_MSG_PATH: &str = "script/MobMessage_str.dat";
        const MOB_MSG_STRIDE: usize = 230_472;

        let bytes = vfs.read_bytes(MOB_MSG_PATH)?;
        if bytes.len() < _record_bin_header::SIZE {
            return Err(DataError::TruncatedDatHeader {
                file: MOB_MSG_PATH.to_string(),
                len: bytes.len(),
            });
        }
        let hdr = _record_bin_header::from_bytes(&bytes[0..12])?;
        let count = usize::try_from(hdr.m_nRecordNum.max(0)).unwrap_or(0);
        let stride = usize::try_from(hdr.m_nRecordSize.max(0)).unwrap_or(0);
        if count > 0 && stride != MOB_MSG_STRIDE {
            return Err(DataError::RecordStrideMismatch {
                file: MOB_MSG_PATH.to_string(),
                expected: MOB_MSG_STRIDE,
                actual: stride,
            });
        }
        let expected_total = _record_bin_header::SIZE.saturating_add(count.saturating_mul(stride));
        if bytes.len() < expected_total {
            return Err(DataError::TruncatedDatRecords {
                file: MOB_MSG_PATH.to_string(),
                count,
                stride,
                expected: expected_total,
                actual: bytes.len(),
            });
        }

        let mut out = Vec::with_capacity(count);
        let payload = &bytes[12..expected_total];
        for i in 0..count {
            let row = &payload[i * stride..(i + 1) * stride];
            if let Some(base) = _base_fld::from_row_prefix(row) {
                let wIndex = base.m_strCode.trim().parse::<u16>().unwrap_or(i as u16);
                let using_raw = i32::from_le_bytes([row[68], row[69], row[70], row[71]]);
                let byUsingNum = u8::try_from(using_raw.clamp(0, 255)).unwrap_or(0);
                out.push(MobMessageEntry { wIndex, byUsingNum });
            }
        }
        Ok(out)
    }

    /// Native: `CMainThread::DataFileInit` @ `0x140178260` (RVA `0x178260`, `.c:205469-205933`).
    pub fn DataFileInit(vfs: &CaseSafeFs) -> Result<Self, DataError> {
        let world_system_ini = WorldSystemIni::load_from_vfs(vfs).unwrap_or_default();
        let server_rate_ini = _server_rate_ini_data::load_from_vfs(vfs).unwrap_or_default();
        let monster_set_ini = MonsterSetIni::load_from_vfs(vfs).unwrap_or_default();

        let mut m_tblItemData = Vec::with_capacity(ITEM_DATA_FILES.len());
        for (rel, stride) in ITEM_DATA_FILES {
            m_tblItemData.push(Self::load_table(vfs, rel, stride)?);
        }

        let mut m_tblEffectData = Vec::with_capacity(EFFECT_DATA_FILES.len());
        for (rel, stride) in EFFECT_DATA_FILES {
            m_tblEffectData.push(Self::load_table(vfs, rel, stride)?);
        }

        let m_tblPotionEffectData = Self::load_table(vfs, "script/PotionItemEffect.dat", 1168)?;
        let m_tblPotionCheckData = Self::load_table(vfs, "script/CheckPotionEffect.dat", 220)?;
        let m_tblClass = Self::load_table(vfs, "script/Class.dat", 2256)?;
        let m_tblGrade = Self::load_table(vfs, "script/Grade.dat", 76)?;
        let m_tblPlayer = Self::load_table(vfs, "script/PlayerCharacter.dat", 168)?;
        let m_tblMonster = Self::load_table(vfs, "script/MonsterCharacter.dat", 2484)?;
        let m_tblNPC = Self::load_table(vfs, "script/NPCharacter.dat", 488)?;
        let m_tblExp = Self::load_table(vfs, "script/Exp.dat", 260)?;
        let mut m_tblMasteryLimit = Vec::with_capacity(MASTERY_LIMIT_FILES.len());
        for rel in MASTERY_LIMIT_FILES {
            m_tblMasteryLimit.push(Self::load_table(vfs, rel, MasteryLimit::ROW_SIZE)?);
        }
        let mut m_tblAnimusGrowth = Vec::with_capacity(ANIMUS_FILES.len());
        for rel in ANIMUS_FILES {
            m_tblAnimusGrowth.push(Self::load_table(vfs, rel, AnimusRow::SIZE)?);
        }
        let m_tblItemLoot = Self::load_table(vfs, "script/ItemLooting.dat", 1684)?;
        let m_tblOreCutting = Self::load_table(vfs, "script/OreCutting.dat", 136)?;
        let m_tblItemMakeData = Self::load_table(vfs, "script/ItemMakeData.dat", 556)?;
        let m_tblItemCombineData = Self::load_table(vfs, "script/ItemCombine.dat", 208)?;
        let m_tblItemExchangeData = Self::load_table(vfs, "script/BoxItemOut.dat", 1044)?;
        let m_tblItemUpgrade = Self::load_table(vfs, "script/ItemUpgrade.dat", 216)?;

        let mut m_tblUnitPart = Vec::with_capacity(UNIT_PART_FILES.len());
        for (rel, stride) in UNIT_PART_FILES {
            m_tblUnitPart.push(Self::load_table(vfs, rel, stride)?);
        }
        let m_tblUnitBullet = Self::load_table(vfs, "script/UnitBullet.dat", 356)?;
        let m_tblUnitFrame = Self::load_table(vfs, "script/UnitFrame.dat", 648)?;
        let m_tblMonsterAI = Self::load_table(vfs, "script/MonsterCharacterAI.dat", 176)?;
        let m_tblStore = Self::load_table(vfs, "script/StoreList.dat", 14_284)?;
        let m_tblCashShop = Self::load_table(vfs, "script/CashShop.dat", 240).ok();
        let m_tblCashPrice = Self::load_table(vfs, "script/CashShop_str.dat", 104).ok();
        let m_tblSetItemEff = Self::load_table(vfs, "script/SetItemEff.dat", 1028).ok();
        let m_tblMountItem = Self::load_table(vfs, "script/MountItem.dat", 544).ok();
        let mob_messages = Self::extract_mob_messages(vfs)?;
        let trader_groups = TraderGroups::load(vfs)?;
        let mut craft = CraftTables::load(vfs)?;
        if let (Some(ore), Some(resource)) = (m_tblItemData.get(17), m_tblItemData.get(18)) {
            craft.link_ores(ore, resource, &m_tblOreCutting);
        }
        let craft = Arc::new(craft);
        let quests = Arc::new(QuestTables::load(vfs));
        if quests.quests.is_empty() || quests.events[crate::quest_tables::EVENT_NPC].is_empty() {
            tracing::warn!("Quest.dat or QuestNPCEvent.dat could not be read: no NPC offers a quest");
        }
        if quests.level_rows_damaged() {
            tracing::warn!("QuestLvUpEvent.dat is damaged (\"00001\" instead of \"1\"): no quests at a new level");
        }

        let mut tables = Self {
            world_system_ini,
            server_rate_ini,
            monster_set_ini,
            aggro_ini: AggroIni::load(vfs),
            cash_events: crate::ini::CashEventsIni::load(vfs),
            point_events: crate::ini::PointEventsIni::load(vfs),
            time_limit_ini: crate::ini::TimeLimitIni::load(vfs),
            ship_times: crate::holy_tables::ship_times(vfs),
            regions: Arc::new(crate::regions::load(vfs)),
            pc_room: Arc::new(crate::pc_room::PcRoomGifts::load(vfs)),
            ore_base_rate: crate::ini::IniDocument::from_vfs(vfs, "Initialize/WorldSystem.ini")
                .map_or(10_000, |doc| doc.get_i32("Economy", "Default_OreVal", 10_000)),
            m_tblItemData,
            m_tblEffectData,
            m_tblPotionEffectData,
            m_tblPotionCheckData,
            m_tblClass,
            m_tblGrade,
            m_tblPlayer,
            m_tblMonster,
            m_tblNPC,
            m_tblExp,
            m_tblMasteryLimit,
            m_tblAnimusGrowth,
            m_tblItemLoot,
            m_tblOreCutting,
            m_tblItemMakeData,
            m_tblItemCombineData,
            m_tblItemExchangeData,
            m_tblItemUpgrade,
            m_tblUnitPart,
            m_tblUnitBullet,
            m_tblUnitFrame,
            m_tblMonsterAI,
            m_tblStore,
            m_tblCashShop,
            m_tblCashPrice,
            m_tblSetItemEff,
            m_tblMountItem,
            mob_messages,
            trader_groups,
            craft,
            quests,
            pvp_cash_ini: PvpCashIni::load(vfs),
            holy: Arc::new(HolyTables::load(vfs)),
            dungeons: Arc::default(),
        };
        tables.dungeons = Arc::new(load_dungeon_quests(vfs, &tables));
        tables.check_loaded_data()?;
        Ok(tables)
    }

    /// Native: `CMainThread::check_loaded_data` @ `0x14018D2B0` (`.c:214956-215307`) +
    /// `BulletItemEffect` `"15"` / `"16"` sanity check (`.c:205542-205552`).
    pub fn check_loaded_data(&self) -> Result<(), DataError> {
        let throw_fx = self.m_tblEffectData.get(3).ok_or_else(|| {
            DataError::IntegrityValidationFailed("missing m_tblEffectData[3] BulletItemEffect".into())
        })?;
        for req_code in ["15", "16"] {
            if throw_fx.GetRecordByCode(req_code).is_none() {
                return Err(DataError::IntegrityValidationFailed(format!(
                    "BulletItemEffect.dat missing mandatory throw effect code `{req_code}`"
                )));
            }
        }
        if self.m_tblPlayer.record_count() < 5 {
            return Err(DataError::IntegrityValidationFailed(format!(
                "PlayerCharacter.dat expected >= 5 race/sex archetypes, got {}",
                self.m_tblPlayer.record_count()
            )));
        }
        if self.m_tblExp.record_count() == 0 {
            return Err(DataError::IntegrityValidationFailed(
                "Exp.dat contains 0 level rows".into(),
            ));
        }
        if self.m_tblClass.record_count() == 0 {
            return Err(DataError::IntegrityValidationFailed(
                "Class.dat contains 0 class rows".into(),
            ));
        }
        if self.m_tblMonster.record_count() == 0 {
            return Err(DataError::IntegrityValidationFailed(
                "MonsterCharacter.dat contains 0 monster rows".into(),
            ));
        }
        Ok(())
    }

    pub fn summary(&self) -> DataLoadSummary {
        let item_records: usize = self.m_tblItemData.iter().map(CRecordData::record_count).sum();
        let effect_records: usize = self
            .m_tblEffectData
            .iter()
            .map(CRecordData::record_count)
            .sum();
        let unit_part_records: usize = self
            .m_tblUnitPart
            .iter()
            .map(CRecordData::record_count)
            .sum();
        let cash_records = self
            .m_tblCashShop
            .as_ref()
            .map_or(0, CRecordData::record_count);

        let core_records = self.m_tblPotionEffectData.record_count()
            + self.m_tblClass.record_count()
            + self.m_tblGrade.record_count()
            + self.m_tblPlayer.record_count()
            + self.m_tblMonster.record_count()
            + self.m_tblNPC.record_count()
            + self.m_tblExp.record_count()
            + self.m_tblMasteryLimit.iter().map(CRecordData::record_count).sum::<usize>()
            + self.m_tblAnimusGrowth.iter().map(CRecordData::record_count).sum::<usize>()
            + self.m_tblItemLoot.record_count()
            + self.m_tblOreCutting.record_count()
            + self.m_tblItemMakeData.record_count()
            + self.m_tblItemCombineData.record_count()
            + self.m_tblItemExchangeData.record_count()
            + self.m_tblItemUpgrade.record_count()
            + self.m_tblUnitBullet.record_count()
            + self.m_tblUnitFrame.record_count()
            + self.m_tblMonsterAI.record_count()
            + self.m_tblStore.record_count()
            + cash_records
            + self.m_tblSetItemEff.as_ref().map_or(0, CRecordData::record_count)
            + self.m_tblMountItem.as_ref().map_or(0, CRecordData::record_count)
            + self.mob_messages.len();

        let table_count = self.m_tblItemData.len()
            + self.m_tblEffectData.len()
            + self.m_tblUnitPart.len()
            + 18
            + self.m_tblMasteryLimit.len()
            + self.m_tblAnimusGrowth.len()
            + usize::from(self.m_tblCashShop.is_some())
            + usize::from(self.m_tblSetItemEff.is_some())
            + usize::from(self.m_tblMountItem.is_some());

        DataLoadSummary {
            table_count,
            total_records: item_records + effect_records + unit_part_records + core_records,
            item_records,
            monster_records: self.m_tblMonster.record_count(),
            npc_records: self.m_tblNPC.record_count(),
        }
    }

    /// Looks up a class record in `m_tblClass` (`script/Class.dat`, `2256 B` stride) by `m_strCode`
    /// (case-insensitive, e.g., `"BWB0"`, `"CWB0"`, `"AWB0"`).
    pub fn get_class_summary(&self, class_code: &str) -> Option<ClassRecordSummary> {
        let (_, row) = self.m_tblClass.GetRecordByCode(class_code.trim())?;
        if row.len() < 1480 {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        Some(ClassRecordSummary {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nRaceCode: i32::from_le_bytes([row[68], row[69], row[70], row[71]]),
            m_nClass: i32::from_le_bytes([row[72], row[73], row[74], row[75]]),
            m_nGrade: i32::from_le_bytes([row[80], row[81], row[82], row[83]]),
            m_nUpGradeLv: i32::from_le_bytes([row[84], row[85], row[86], row[87]]),
            m_nBnsForHP: i32::from_le_bytes([row[1464], row[1465], row[1466], row[1467]]),
            m_nBnsForFP: i32::from_le_bytes([row[1468], row[1469], row[1470], row[1471]]),
            m_nBnsForSP: i32::from_le_bytes([row[1472], row[1473], row[1474], row[1475]]),
        })
    }
}
