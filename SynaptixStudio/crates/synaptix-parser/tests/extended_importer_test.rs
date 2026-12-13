use std::path::{Path, PathBuf};

use synaptix_parser::extended_importer::{
    apply_extended_import, scan_extended_donor, ExtendedDomain, ExtendedImportOptions,
    ExtendedSelection,
};
use synaptix_parser::workspace::ParserWorkspace;

const VANILLA_BACKUP_415: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Studio_415_input";
const INPUT_415: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input";
const TW_455: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";

fn resolve_vanilla_415_root() -> Option<&'static Path> {
    let bk = Path::new(VANILLA_BACKUP_415);
    if bk.is_dir() {
        return Some(bk);
    }
    let inp = Path::new(INPUT_415);
    inp.is_dir().then_some(inp)
}

fn copy_dir_files(src: &Path, dst: &Path, names: &[&str]) {
    std::fs::create_dir_all(dst).unwrap();
    for n in names {
        let s = src.join(n);
        if s.is_file() {
            std::fs::copy(&s, dst.join(n)).unwrap();
        }
    }
}

fn setup_temp_415_workspace(dir_name: &str) -> Option<(PathBuf, PathBuf, PathBuf)> {
    let input_root = resolve_vanilla_415_root()?;
    let tw_dir = Path::new(TW_455);
    if !tw_dir.is_dir() {
        return None;
    }

    let tmp = std::env::temp_dir().join(dir_name);
    let _ = std::fs::remove_dir_all(&tmp);
    let cli_dst = tmp.join("Client").join("DataTable");
    let srv_dst = tmp.join("Server").join("Script");

    copy_dir_files(
        &input_root.join("Client").join("DataTable"),
        &cli_dst,
        &[
            "Item.edf",
            "SkillForce.edf",
            "ItemTimer.edf",
            "Character.edf",
            "Resource.edf",
        ],
    );
    copy_dir_files(
        &input_root.join("Client").join("DataTable").join("en-ph"),
        &cli_dst.join("en-ph"),
        &[
            "NDItem.edf",
            "NDSkillForce.edf",
            "NDCharacter.edf",
            "NDMsgMonster.edf",
        ],
    );
    copy_dir_files(
        &input_root.join("Server").join("Script"),
        &srv_dst,
        &[
            "PotionItemEffect.dat",
            "PotionItemEffect_str.dat",
            "BulletItemEffect.dat",
            "BulletItemEffect_str.dat",
            "Skill.dat",
            "Skill_str.dat",
            "TimerItem.dat",
            "ItemMakeData.dat",
            "MonsterCharacter.dat",
            "MonsterCharacter_str.dat",
        ],
    );

    Some((tmp, cli_dst, srv_dst))
}

#[test]
fn scan_extended_donor_reports_all_six_domains() {
    let Some((tmp, _cli_dst, _srv_dst)) = setup_temp_415_workspace("synaptix_ext_scan_test_ws")
    else {
        return;
    };
    let tw_dir = Path::new(TW_455);

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&tmp).unwrap();

    let scan = scan_extended_donor(&mut ws, tw_dir).unwrap();
    assert_eq!(scan.summaries.len(), ExtendedDomain::all().len());

    for domain in ExtendedDomain::all() {
        let sum = scan
            .summaries
            .iter()
            .find(|s| s.domain == *domain)
            .unwrap_or_else(|| panic!("Missing summary for {:?}", domain));
        assert!(
            sum.has_server_dat,
            "Expected server dat for {:?} in 4.15 input workspace",
            domain
        );
        assert!(
            sum.donor_rows > 0,
            "Expected donor rows > 0 for {:?}",
            domain
        );
    }

    let potion_cands: Vec<_> = scan
        .candidates
        .iter()
        .filter(|c| c.domain == ExtendedDomain::PotionEffects)
        .collect();
    assert!(
        potion_cands.len() >= 100,
        "Expected >= 100 PotionEffects candidates, got {}",
        potion_cands.len()
    );
    for c in potion_cands.iter().take(15) {
        assert!(!c.code.is_empty(), "PotionEffect code should not be empty");
        assert!(
            !c.source_name.is_empty(),
            "PotionEffect source_name should not be empty for row {}",
            c.donor_row
        );
        assert!(
            !c.detail.is_empty() && c.detail != "Class  | Mast  | Lv ",
            "PotionEffect detail should be populated, got {:?}",
            c.detail
        );
        assert!(
            !c.auto_donor_label.ends_with(" (0)"),
            "Auto-donor label should not have (0) noise: {:?}",
            c.auto_donor_label
        );
    }

    for domain in [
        ExtendedDomain::BulletEffects,
        ExtendedDomain::Skills,
        ExtendedDomain::Monsters,
    ] {
        let first = scan
            .candidates
            .iter()
            .find(|c| c.domain == domain)
            .unwrap_or_else(|| panic!("Expected at least one candidate for {:?}", domain));
        assert!(!first.code.is_empty(), "{:?} code empty", domain);
        assert!(!first.source_name.is_empty(), "{:?} source_name empty", domain);
        assert!(!first.detail.is_empty(), "{:?} detail empty", domain);
    }

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn apply_extended_import_replicates_selected_domains_and_reloads_cleanly() {
    let Some((tmp, cli_dst, srv_dst)) = setup_temp_415_workspace("synaptix_ext_apply_test_ws")
    else {
        return;
    };
    let tw_dir = Path::new(TW_455);

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&tmp).unwrap();

    // Record baseline row counts before import
    let sf_np = ws.open_file(&cli_dst.join("SkillForce.edf")).unwrap();
    let base_potion_eff_cli = ws.doc(&sf_np).unwrap().tables[4].count();
    let pe_srv_np = ws.open_file(&srv_dst.join("PotionItemEffect.dat")).unwrap();
    let base_potion_eff_srv = ws.doc(&pe_srv_np).unwrap().tables[0].count();

    let timer_np = ws.open_file(&cli_dst.join("ItemTimer.edf")).unwrap();
    let base_timer_cli = ws.doc(&timer_np).unwrap().tables[0].count();
    let timer_srv_np = ws.open_file(&srv_dst.join("TimerItem.dat")).unwrap();
    let base_timer_srv = ws.doc(&timer_srv_np).unwrap().tables[0].count();

    let item_np = ws.open_file(&cli_dst.join("Item.edf")).unwrap();
    let base_make_cli = ws.doc(&item_np).unwrap().tables[44].count();
    let make_srv_np = ws.open_file(&srv_dst.join("ItemMakeData.dat")).unwrap();
    let base_make_srv = ws.doc(&make_srv_np).unwrap().tables[0].count();

    let char_np = ws.open_file(&cli_dst.join("Character.edf")).unwrap();
    let base_mon_cli = ws.doc(&char_np).unwrap().tables[2].count();
    let mon_srv_np = ws.open_file(&srv_dst.join("MonsterCharacter.dat")).unwrap();
    let base_mon_srv = ws.doc(&mon_srv_np).unwrap().tables[0].count();

    let scan = scan_extended_donor(&mut ws, tw_dir).unwrap();

    let target_domains = [
        ExtendedDomain::PotionEffects,
        ExtendedDomain::TimerItems,
        ExtendedDomain::MakeData,
        ExtendedDomain::Monsters,
    ];

    let mut picks = Vec::new();
    let mut picked_counts = [0usize; 4];
    for (idx, domain) in target_domains.iter().enumerate() {
        for cand in scan
            .candidates
            .iter()
            .filter(|c| c.domain == *domain)
            .take(2)
        {
            picks.push(ExtendedSelection {
                domain: cand.domain,
                donor_row: cand.donor_row,
                override_code: Some(cand.suggested_code.clone()),
                override_name: Some(cand.target_name.clone()),
                donor_server_row: cand.auto_donor_row,
            });
            picked_counts[idx] += 1;
        }
    }

    assert!(
        !picks.is_empty(),
        "Expected at least one candidate across target extended domains"
    );

    let opts = ExtendedImportOptions::default();
    let rep = apply_extended_import(&mut ws, tw_dir, &picks, &opts).unwrap();

    assert_eq!(rep.potion_effects_imported, picked_counts[0]);
    assert_eq!(rep.timers_imported, picked_counts[1]);
    assert_eq!(rep.make_data_imported, picked_counts[2]);
    assert_eq!(rep.monsters_imported, picked_counts[3]);
    assert_eq!(
        rep.imported_count,
        picked_counts.iter().sum::<usize>()
    );
    assert!(!rep.client_files_updated.is_empty());
    assert!(!rep.server_files_updated.is_empty());

    // Verify in-memory row counts
    assert_eq!(
        ws.doc(&sf_np).unwrap().tables[4].count(),
        base_potion_eff_cli + picked_counts[0]
    );
    assert_eq!(
        ws.doc(&pe_srv_np).unwrap().tables[0].count(),
        base_potion_eff_srv + picked_counts[0]
    );
    assert_eq!(
        ws.doc(&timer_np).unwrap().tables[0].count(),
        base_timer_cli + picked_counts[1]
    );
    assert_eq!(
        ws.doc(&timer_srv_np).unwrap().tables[0].count(),
        base_timer_srv + picked_counts[1]
    );
    assert_eq!(
        ws.doc(&item_np).unwrap().tables[44].count(),
        base_make_cli + picked_counts[2]
    );
    assert_eq!(
        ws.doc(&make_srv_np).unwrap().tables[0].count(),
        base_make_srv + picked_counts[2]
    );
    assert_eq!(
        ws.doc(&char_np).unwrap().tables[2].count(),
        base_mon_cli + picked_counts[3]
    );
    assert_eq!(
        ws.doc(&mon_srv_np).unwrap().tables[0].count(),
        base_mon_srv + picked_counts[3]
    );

    // Save all dirty files and verify clean reload
    let saved = ws.save_all().unwrap();
    assert!(!saved.is_empty());

    let mut ws2 = ParserWorkspace::new();
    ws2.open_folder(&tmp).unwrap();

    let sf2 = ws2.open_file(&cli_dst.join("SkillForce.edf")).unwrap();
    assert_eq!(
        ws2.doc(&sf2).unwrap().tables[4].count(),
        base_potion_eff_cli + picked_counts[0]
    );
    let pe_srv2 = ws2.open_file(&srv_dst.join("PotionItemEffect.dat")).unwrap();
    assert_eq!(
        ws2.doc(&pe_srv2).unwrap().tables[0].count(),
        base_potion_eff_srv + picked_counts[0]
    );

    let timer2 = ws2.open_file(&cli_dst.join("ItemTimer.edf")).unwrap();
    assert_eq!(
        ws2.doc(&timer2).unwrap().tables[0].count(),
        base_timer_cli + picked_counts[1]
    );
    let timer_srv2 = ws2.open_file(&srv_dst.join("TimerItem.dat")).unwrap();
    assert_eq!(
        ws2.doc(&timer_srv2).unwrap().tables[0].count(),
        base_timer_srv + picked_counts[1]
    );

    let item2 = ws2.open_file(&cli_dst.join("Item.edf")).unwrap();
    assert_eq!(
        ws2.doc(&item2).unwrap().tables[44].count(),
        base_make_cli + picked_counts[2]
    );
    let make_srv2 = ws2.open_file(&srv_dst.join("ItemMakeData.dat")).unwrap();
    assert_eq!(
        ws2.doc(&make_srv2).unwrap().tables[0].count(),
        base_make_srv + picked_counts[2]
    );

    let char2 = ws2.open_file(&cli_dst.join("Character.edf")).unwrap();
    assert_eq!(
        ws2.doc(&char2).unwrap().tables[2].count(),
        base_mon_cli + picked_counts[3]
    );
    let mon_srv2 = ws2.open_file(&srv_dst.join("MonsterCharacter.dat")).unwrap();
    assert_eq!(
        ws2.doc(&mon_srv2).unwrap().tables[0].count(),
        base_mon_srv + picked_counts[3]
    );

    let _ = std::fs::remove_dir_all(&tmp);
}
