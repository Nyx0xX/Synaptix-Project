//! Deliverable B (`synaptix-zoned --export-client-data <dir>`):
//! Exports the exact server-loaded `RF_Bin` state (`GameDataTables` + `CMapOperation`) into
//! deterministic, client-consumable JSON files — one file per domain table — including all
//! `77` maps with exact 0-based `[8, 1]` portal indices and all `278` NPC merchant stores.

use std::fs;
use std::path::Path;

use serde::Serialize;
use zs_data::{
    tables::{EFFECT_DATA_FILES, ITEM_DATA_FILES, UNIT_PART_FILES},
    CRecordData, GameDataTables, _base_fld,
};
use zs_world::CMapOperation;

#[derive(Debug, Serialize)]
pub struct ExportManifest {
    pub schema_version: u32,
    pub table_count: usize,
    pub map_count: usize,
    pub store_count: usize,
    pub monster_count: usize,
    pub npc_count: usize,
    pub item_table_count: usize,
    pub total_item_records: usize,
    pub total_portals: usize,
    pub files: Vec<&'static str>,
}

#[derive(Debug, Serialize)]
struct MonsterExportRow {
    index: usize,
    code: String,
    name: String,
    mob_grade: i32,
    race_code: i32,
    level: f32,
    max_hp: f32,
    att_fc_std: f32,
    std_def_fc: f32,
    property: i32,
    view_ext: f32,
    att_ext: f32,
    mov_spd: f32,
    war_mov_spd: f32,
    exp_reward: f32,
}

#[derive(Debug, Serialize)]
struct BaseRowSummary {
    index: usize,
    record_id: u32,
    code: String,
}

#[derive(Debug, Serialize)]
struct StoreExportRow {
    store_index: usize,
    record_id: u32,
    code: String,
    binding_dummy: String,
    npc_code: String,
    map_code: String,
    store_trade: i32,
    items: Vec<String>,
}

#[derive(Debug, Serialize)]
struct NpcsAndStoresExport {
    npcs: Vec<BaseRowSummary>,
    stores: Vec<StoreExportRow>,
}

#[derive(Debug, Serialize)]
struct ItemTableExport {
    table_code: usize,
    source_file: String,
    record_count: usize,
    records: Vec<BaseRowSummary>,
}

#[derive(Debug, Serialize)]
struct EffectTableExport {
    effect_code: usize,
    source_file: String,
    record_count: usize,
    records: Vec<BaseRowSummary>,
}

#[derive(Debug, Serialize)]
struct SkillsForcesEffectsExport {
    effect_tables: Vec<EffectTableExport>,
    potion_effects: Vec<BaseRowSummary>,
}

#[derive(Debug, Serialize)]
struct ClassExportRow {
    index: usize,
    code: String,
    race_code: i32,
    class_id: i32,
    grade: i32,
    upgrade_lv: i32,
    bns_hp: i32,
    bns_fp: i32,
    bns_sp: i32,
}

#[derive(Debug, Serialize)]
struct ClassesRacesFormulasExport {
    classes: Vec<ClassExportRow>,
    grades: Vec<BaseRowSummary>,
    players: Vec<BaseRowSummary>,
    exp_table_records: usize,
    server_rates: ServerRateExport,
    native_formulas: NativeFormulaConstants,
}

#[derive(Debug, Serialize)]
struct ServerRateExport {
    exp_rate: f32,
    item_drop_rate: f32,
    mine_speed_rate: f32,
    force_mastery_rate: f32,
    skill_mastery_rate: f32,
    animus_exp_rate: f32,
}

#[derive(Debug, Serialize)]
struct NativeFormulaConstants {
    tick_rate_hz: u32,
    sector_cell_size_rf: f32,
    server_y_snap_able_rf: f32,
    ebp_eye_height_offset_rf: f32,
    gold_to_dalant_tax_percent: u8,
    max_party_size: u8,
    protocol_ver_native_415: u32,
}

#[derive(Debug, Serialize)]
struct PortalExportRow {
    /// Exact 0-based index sent in C->S `[8, 1]` `_move_potal_request_clzo::byPotalIndex`.
    portal_index: usize,
    record_id: u32,
    code: String,
    link_map_code: String,
    link_portal_code: String,
    menu: String,
    need_con_check: i32,
    min_level: i32,
    max_level: i32,
    kind: i32,
    use_race: String,
    pos: Option<[f32; 3]>,
}

#[derive(Debug, Serialize)]
struct MapExportRow {
    map_index: usize,
    code: String,
    file_name: String,
    map_type: i32,
    race_village_code: i32,
    aoi_radius_sectors: i32,
    sector_w: usize,
    sector_h: usize,
    bsp_bb_min: [i16; 3],
    bsp_bb_max: [i16; 3],
    mon_block_count: usize,
    store_dummy_count: usize,
    portals: Vec<PortalExportRow>,
}

#[derive(Debug, Serialize)]
struct NamedTableExport {
    name: String,
    record_count: usize,
    records: Vec<BaseRowSummary>,
}

#[derive(Debug, Serialize)]
struct QuestsDropsCraftingEventsExport {
    item_looting_count: usize,
    ore_cutting: NamedTableExport,
    item_make: NamedTableExport,
    item_combine: NamedTableExport,
    item_exchange: NamedTableExport,
    item_upgrade: NamedTableExport,
    unit_parts: Vec<NamedTableExport>,
    unit_bullet: NamedTableExport,
    unit_frame: NamedTableExport,
    cash_shop_count: usize,
    mob_message_count: usize,
}

fn summarize_base_rows(tbl: &CRecordData) -> Vec<BaseRowSummary> {
    let mut out = Vec::with_capacity(tbl.record_count());
    for i in 0..tbl.record_count() {
        if let Some(row) = tbl.GetRecord(i) {
            if let Some(base) = _base_fld::from_row_prefix(row) {
                out.push(BaseRowSummary {
                    index: i,
                    record_id: base.m_dwIndex,
                    code: base.m_strCode,
                });
            }
        }
    }
    out
}

fn write_json_pretty<T: Serialize>(
    dir: &Path,
    file_name: &str,
    value: &T,
) -> Result<(), Box<dyn std::error::Error>> {
    let body = serde_json::to_string_pretty(value)?;
    fs::write(dir.join(file_name), body)?;
    Ok(())
}

/// Exports the exact loaded `GameDataTables` and `CMapOperation` state into `out_dir`.
pub fn export_client_data(
    out_dir: &Path,
    tables: &GameDataTables,
    map_oper: &CMapOperation,
) -> Result<ExportManifest, Box<dyn std::error::Error>> {
    fs::create_dir_all(out_dir)?;

    // 1. monsters.json
    let mut monsters = Vec::with_capacity(tables.m_tblMonster.record_count());
    for i in 0..tables.m_tblMonster.record_count() {
        if let Some(m) = tables.decode_monster_record(i) {
            monsters.push(MonsterExportRow {
                index: i,
                code: m.m_strCode,
                name: m.m_strName,
                mob_grade: m.m_nMobGrade,
                race_code: m.m_nRaceCode,
                level: m.m_fLevel,
                max_hp: m.m_fMaxHP,
                att_fc_std: m.m_fAttFcStd,
                std_def_fc: m.m_fStdDefFc,
                property: m.m_nProperty,
                view_ext: m.m_fViewExt,
                att_ext: m.m_fAttExt,
                mov_spd: m.m_fMovSpd,
                war_mov_spd: m.m_fWarMovSpd,
                exp_reward: m.m_fExt,
            });
        }
    }
    write_json_pretty(out_dir, "monsters.json", &monsters)?;

    // 2. npcs_and_stores.json
    let npcs = summarize_base_rows(&tables.m_tblNPC);
    let mut stores = Vec::with_capacity(tables.m_tblStore.record_count());
    for i in 0..tables.m_tblStore.record_count() {
        if let Some(row) = tables.m_tblStore.GetRecord(i) {
            if let Some(st) = GameDataTables::decode_store_row(row) {
                stores.push(StoreExportRow {
                    store_index: i,
                    record_id: st.m_dwIndex,
                    code: st.m_strCode,
                    binding_dummy: st.m_strBinding_DummyName,
                    npc_code: st.m_strStore_NPCcode,
                    map_code: st.m_strStore_MAPcode,
                    store_trade: st.m_nStore_trade,
                    items: st.m_strItemlist,
                });
            }
        }
    }
    let npc_count = npcs.len();
    let store_count = stores.len();
    write_json_pretty(
        out_dir,
        "npcs_and_stores.json",
        &NpcsAndStoresExport { npcs, stores },
    )?;

    // 3. items.json
    let mut item_tables = Vec::with_capacity(tables.m_tblItemData.len());
    let mut total_item_records = 0usize;
    for (tc, tbl) in tables.m_tblItemData.iter().enumerate() {
        let records = summarize_base_rows(tbl);
        total_item_records += records.len();
        let source_file = ITEM_DATA_FILES
            .get(tc)
            .map(|(f, _)| (*f).to_string())
            .unwrap_or_else(|| format!("item_table_{tc}"));
        item_tables.push(ItemTableExport {
            table_code: tc,
            source_file,
            record_count: records.len(),
            records,
        });
    }
    write_json_pretty(out_dir, "items.json", &item_tables)?;

    // 4. skills_forces_effects.json
    let mut effect_tables = Vec::with_capacity(tables.m_tblEffectData.len());
    for (ec, tbl) in tables.m_tblEffectData.iter().enumerate() {
        let records = summarize_base_rows(tbl);
        let source_file = EFFECT_DATA_FILES
            .get(ec)
            .map(|(f, _)| (*f).to_string())
            .unwrap_or_else(|| format!("effect_table_{ec}"));
        effect_tables.push(EffectTableExport {
            effect_code: ec,
            source_file,
            record_count: records.len(),
            records,
        });
    }
    let potion_effects = summarize_base_rows(&tables.m_tblPotionEffectData);
    write_json_pretty(
        out_dir,
        "skills_forces_effects.json",
        &SkillsForcesEffectsExport {
            effect_tables,
            potion_effects,
        },
    )?;

    // 5. classes_races_exp_formulas.json
    let mut classes = Vec::with_capacity(tables.m_tblClass.record_count());
    for i in 0..tables.m_tblClass.record_count() {
        if let Some(row) = tables.m_tblClass.GetRecord(i) {
            if let Some(base) = _base_fld::from_row_prefix(row) {
                if let Some(cls) = tables.get_class_summary(&base.m_strCode) {
                    classes.push(ClassExportRow {
                        index: i,
                        code: cls.m_strCode,
                        race_code: cls.m_nRaceCode,
                        class_id: cls.m_nClass,
                        grade: cls.m_nGrade,
                        upgrade_lv: cls.m_nUpGradeLv,
                        bns_hp: cls.m_nBnsForHP,
                        bns_fp: cls.m_nBnsForFP,
                        bns_sp: cls.m_nBnsForSP,
                    });
                }
            }
        }
    }
    let rates = &tables.server_rate_ini;
    write_json_pretty(
        out_dir,
        "classes_races_exp_formulas.json",
        &ClassesRacesFormulasExport {
            classes,
            grades: summarize_base_rows(&tables.m_tblGrade),
            players: summarize_base_rows(&tables.m_tblPlayer),
            exp_table_records: tables.m_tblExp.record_count(),
            server_rates: ServerRateExport {
                exp_rate: rates.PlayerExpRate,
                item_drop_rate: rates.ItemRootRate,
                mine_speed_rate: rates.MineSpeedRate,
                force_mastery_rate: rates.ForceLiverAccumRate,
                skill_mastery_rate: rates.MasteryGetRate,
                animus_exp_rate: rates.AnimusExpRate,
            },
            native_formulas: NativeFormulaConstants {
                tick_rate_hz: 20,
                sector_cell_size_rf: zs_world::SECTOR_CELL_SIZE_RF,
                server_y_snap_able_rf: zs_world::SERVER_Y_SNAP_ABLE,
                ebp_eye_height_offset_rf: zs_world::EBP_EYE_HEIGHT_OFFSET,
                gold_to_dalant_tax_percent: 10,
                max_party_size: 8,
                protocol_ver_native_415: zs_protocol::PROTOCOL_VER_NATIVE_CLIENT_415,
            },
        },
    )?;

    // 6. maps_and_portals.json
    let mut maps_out = Vec::with_capacity(map_oper.m_Maps.len());
    let mut total_portals = 0usize;
    for (m_idx, map) in map_oper.m_Maps.iter().enumerate() {
        let mut portals = Vec::with_capacity(map.m_pPortal.len());
        for (p_idx, p) in map.m_pPortal.iter().enumerate() {
            portals.push(PortalExportRow {
                portal_index: p_idx,
                record_id: p.record.m_dwIndex,
                code: p.record.m_strCode.clone(),
                link_map_code: p.record.m_strLinkMapCode.clone(),
                link_portal_code: p.record.m_strLinkPortalCode.clone(),
                menu: p.record.m_szMenu.clone(),
                need_con_check: p.record.m_bNeedConCheck,
                min_level: p.record.m_nNeedChrLevel,
                max_level: p.record.m_nUpLevelLim,
                kind: p.record.m_nKind,
                use_race: p.record.m_strUseRace.clone(),
                pos: p.dummy.as_ref().map(|d| d.m_fCenterPos),
            });
        }
        total_portals += portals.len();
        maps_out.push(MapExportRow {
            map_index: m_idx,
            code: map.m_pMapSet.m_strCode.clone(),
            file_name: map.m_pMapSet.m_strFileName.clone(),
            map_type: map.m_pMapSet.m_nMapType,
            race_village_code: map.m_pMapSet.m_nRaceVillageCode,
            aoi_radius_sectors: map.m_pMapSet.m_nRadius,
            sector_w: map.m_nSecNumW,
            sector_h: map.m_nSecNumH,
            bsp_bb_min: map.m_Bsp.bb_min,
            bsp_bb_max: map.m_Bsp.bb_max,
            mon_block_count: map.m_pMonBlock.len(),
            store_dummy_count: map.m_pStoreDummy.len(),
            portals,
        });
    }
    write_json_pretty(out_dir, "maps_and_portals.json", &maps_out)?;

    // 7. quests_drops_crafting_events.json
    let mut unit_parts = Vec::with_capacity(tables.m_tblUnitPart.len());
    for (ui, tbl) in tables.m_tblUnitPart.iter().enumerate() {
        let name = UNIT_PART_FILES
            .get(ui)
            .map(|(f, _)| (*f).to_string())
            .unwrap_or_else(|| format!("unit_part_{ui}"));
        let records = summarize_base_rows(tbl);
        unit_parts.push(NamedTableExport {
            name,
            record_count: records.len(),
            records,
        });
    }
    let named = |name: &str, tbl: &CRecordData| {
        let records = summarize_base_rows(tbl);
        NamedTableExport {
            name: name.to_string(),
            record_count: records.len(),
            records,
        }
    };
    write_json_pretty(
        out_dir,
        "quests_drops_crafting_events.json",
        &QuestsDropsCraftingEventsExport {
            item_looting_count: tables.m_tblItemLoot.record_count(),
            ore_cutting: named("OreCutting.dat", &tables.m_tblOreCutting),
            item_make: named("ItemMakeData.dat", &tables.m_tblItemMakeData),
            item_combine: named("ItemCombine.dat", &tables.m_tblItemCombineData),
            item_exchange: named("ItemExchange.dat", &tables.m_tblItemExchangeData),
            item_upgrade: named("ItemUpgrade.dat", &tables.m_tblItemUpgrade),
            unit_parts,
            unit_bullet: named("UnitBullet.dat", &tables.m_tblUnitBullet),
            unit_frame: named("UnitFrame.dat", &tables.m_tblUnitFrame),
            cash_shop_count: tables
                .m_tblCashShop
                .as_ref()
                .map_or(0, CRecordData::record_count),
            mob_message_count: tables.mob_messages.len(),
        },
    )?;

    // 8. manifest.json
    let manifest = ExportManifest {
        schema_version: 1,
        table_count: tables.summary().table_count,
        map_count: maps_out.len(),
        store_count,
        monster_count: monsters.len(),
        npc_count,
        item_table_count: item_tables.len(),
        total_item_records,
        total_portals,
        files: vec![
            "manifest.json",
            "monsters.json",
            "npcs_and_stores.json",
            "items.json",
            "skills_forces_effects.json",
            "classes_races_exp_formulas.json",
            "maps_and_portals.json",
            "quests_drops_crafting_events.json",
        ],
    };
    write_json_pretty(out_dir, "manifest.json", &manifest)?;
    Ok(manifest)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;
    use zs_data::CaseSafeFs;

    #[test]
    fn export_client_data_verifies_77_maps_and_278_stores_when_rf_bin_present() {
        let candidates = [
            PathBuf::from("RF_Bin"),
            PathBuf::from("../../RFO_AoP_415/Server/RF_Bin"),
            PathBuf::from(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\RF_Bin"),
        ];
        let Some(rf_bin) = candidates.into_iter().find(|p| p.exists()) else {
            // CI environments without proprietary RF_Bin assets skip the live 77-map check cleanly.
            return;
        };

        let vfs = CaseSafeFs::build(&rf_bin).expect("CaseSafeFs::build");
        let tables = GameDataTables::DataFileInit(&vfs).expect("DataFileInit");
        let (map_oper, _) =
            CMapOperation::LoadMaps(&vfs, Some(&tables.monster_set_ini)).expect("LoadMaps");

        let out_dir = std::env::temp_dir().join("synaptix_zoned_s1_export_test");
        let _ = fs::remove_dir_all(&out_dir);
        let manifest = export_client_data(&out_dir, &tables, &map_oper).expect("export_client_data");

        assert_eq!(manifest.map_count, 77, "expected all 77 maps exported");
        assert_eq!(manifest.store_count, 278, "expected all 278 stores exported");
        for f in &manifest.files {
            let path = out_dir.join(f);
            let txt = fs::read_to_string(&path).expect("exported JSON must be readable");
            assert!(!txt.trim().is_empty(), "{f} must be non-empty");
            let _: serde_json::Value =
                serde_json::from_str(&txt).expect("exported file must be valid JSON");
        }
        let _ = fs::remove_dir_all(&out_dir);
    }
}
