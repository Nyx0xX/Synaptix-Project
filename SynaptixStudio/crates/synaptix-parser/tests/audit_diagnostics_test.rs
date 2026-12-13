use std::fs;
use std::path::PathBuf;

use synaptix_parser::doc::Document;
use synaptix_parser::health::{inspect_string_bug, run_health_check, StringBugKind};
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::ParserWorkspace;

struct TempDirGuard(PathBuf);

impl Drop for TempDirGuard {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn make_temp_dir(name: &str) -> TempDirGuard {
    let dir = std::env::temp_dir().join(format!("synaptix-{name}-{}", std::process::id()));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).unwrap();
    TempDirGuard(dir)
}

fn build_empty_server_dat(
    reg: &Registry,
    file_name: &str,
    row_count: usize,
) -> (Vec<u8>, usize, usize) {
    let lower = file_name.to_ascii_lowercase();
    let schema = reg
        .schemas
        .iter()
        .find(|s| s.layout == "server" && s.files.iter().any(|f| f == &lower))
        .unwrap_or_else(|| panic!("missing server schema for {file_name}"));
    let st = &schema.tables[0];
    let fields = st.resolve().unwrap();
    let ncols = fields.len() + usize::from(st.indexed);
    let row_size = st.width().unwrap();

    let mut raw = Vec::with_capacity(12 + row_count * row_size);
    raw.extend_from_slice(&(row_count as u32).to_le_bytes());
    raw.extend_from_slice(&(ncols as u32).to_le_bytes());
    raw.extend_from_slice(&(row_size as u32).to_le_bytes());
    raw.resize(12 + row_count * row_size, 0);

    if st.indexed {
        for r in 0..row_count {
            let off = 12 + r * row_size;
            raw[off..off + 4].copy_from_slice(&(r as u32).to_le_bytes());
        }
    }
    (raw, ncols, row_size)
}

fn write_server_cell(doc: &mut Document, row: usize, col_name: &str, value: &str) {
    let tb = &mut doc.tables[0];
    let col = tb
        .cols
        .iter()
        .position(|c| c.name.eq_ignore_ascii_case(col_name))
        .unwrap_or_else(|| panic!("column {col_name} not found in {}", tb.name));
    let mut encoded = vec![0u8; tb.cols[col].ty.size];
    tb.encode_cell(col, value, &mut encoded).unwrap();
    let start = row * tb.row_size + tb.cols[col].offset;
    tb.rows[start..start + tb.cols[col].ty.size].copy_from_slice(&encoded);
}

#[test]
fn inspect_string_bug_detects_all_categories_and_allows_valid_rf_text() {
    // Valid RF punctuation & rich markup should pass cleanly
    assert_eq!(
        inspect_string_bug("Intense Beam Sword [Lv.65] +5 (30d)", "Name", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Attack: +10, Defense -5 / Speed!", "Description", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Warrior's Blade", "Name", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Press {00ff00}Space{ffffff} to jump. {{literal}}", "Text", true, true),
        None
    );
    assert_eq!(
        inspect_string_bug("{color:gold}Bonus +10{color:white}", "Text", true, true),
        None
    );
    assert_eq!(
        inspect_string_bug("São Paulo", "Name", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Alt + number 1~5", "Text", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Manufacture's Jewel 10%", "Name", false, true),
        None
    );
    assert_eq!(
        inspect_string_bug("Earth & Poison", "Name", false, true),
        None
    );
    // Korean in non-Latin locale is valid
    assert_eq!(
        inspect_string_bug("인텐스 빔 소드", "Name", false, false),
        None
    );

    // Garbled symbol runs & control chars & replacement char -> SuspiciousSymbols
    assert_eq!(
        inspect_string_bug("Broken Sword?!", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    assert_eq!(
        inspect_string_bug("Item #$% Test", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    assert_eq!(
        inspect_string_bug("Unknown ???", "Description", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    assert_eq!(
        inspect_string_bug("Bad\u{FFFD}Char", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    assert_eq!(
        inspect_string_bug("Ctrl\x07Bell", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    assert_eq!(
        inspect_string_bug("Stray @Symbol", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );
    // Rich text still flags stray symbols outside {tags}
    assert_eq!(
        inspect_string_bug("Press {00ff00}Space{ffffff} @now", "Text", true, true).map(|(k, _)| k),
        Some(StringBugKind::SuspiciousSymbols)
    );

    // Mojibake
    assert_eq!(
        inspect_string_bug("SÃ©rie LimitÃ©e", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Mojibake)
    );
    assert_eq!(
        inspect_string_bug("Swordâ€™s Edge", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Mojibake)
    );
    assert_eq!(
        inspect_string_bug("인텐스 소드", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Mojibake)
    );

    // Formatting: unclosed brackets and leading/trailing whitespace on Name/Code
    assert_eq!(
        inspect_string_bug("Beam Sword [Lv.65", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Formatting)
    );
    assert_eq!(
        inspect_string_bug("Potion (30d", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Formatting)
    );
    assert_eq!(
        inspect_string_bug("Beam Sword]", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Formatting)
    );
    assert_eq!(
        inspect_string_bug(" Beam Sword", "Name", false, true).map(|(k, _)| k),
        Some(StringBugKind::Formatting)
    );
    assert_eq!(
        inspect_string_bug("iwswd01 ", "Code", false, true).map(|(k, _)| k),
        Some(StringBugKind::Formatting)
    );

    // Labels
    assert_eq!(StringBugKind::SuspiciousSymbols.label(), "Symbols");
    assert_eq!(StringBugKind::Mojibake.label(), "Mojibake");
    assert_eq!(StringBugKind::EmptyName.label(), "Empty Name");
    assert_eq!(StringBugKind::DuplicateCode.label(), "Dup Code");
    assert_eq!(StringBugKind::Formatting.label(), "Format");
}

#[test]
fn run_health_check_detects_missing_dbs_and_injected_string_bugs() {
    let tmp = make_temp_dir("health-audit");
    let client_dir = tmp.0.join("Client");
    let locale_dir = client_dir.join("en-ph");
    let server_dir = tmp.0.join("Server").join("Script");
    fs::create_dir_all(&locale_dir).unwrap();
    fs::create_dir_all(&server_dir).unwrap();

    // Create 3 dummy .edf files in Client/ so is_client_dir() matches without walking up to temp_dir
    for name in ["Character.edf", "SkillForce.edf", "Store.edf"] {
        fs::write(client_dir.join(name), b"").unwrap();
    }

    // Create a minimal WeaponItem.dat with injected string bugs:
    // row 0: valid
    // row 1: SuspiciousSymbols in Name ("Bad Sword @#")
    // row 2: Formatting in Name ("Unclosed [Lv.50")
    // row 3: EmptyName (Code = "iwswd04", Name = "")
    // row 4: DuplicateCode (Code = "iwswd01" matching row 0, Name = "Dup Sword")
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let (raw, _, _) = build_empty_server_dat(&reg, "WeaponItem.dat", 5);
    let weapon_path = server_dir.join("WeaponItem.dat");
    let mut doc = Document::open_bytes(&weapon_path, raw, &reg).unwrap();

    write_server_cell(&mut doc, 0, "Code", "iwswd01");
    write_server_cell(&mut doc, 0, "Name", "Beam Sword");

    write_server_cell(&mut doc, 1, "Code", "iwswd02");
    write_server_cell(&mut doc, 1, "Name", "Bad Sword @#");

    write_server_cell(&mut doc, 2, "Code", "iwswd03");
    write_server_cell(&mut doc, 2, "Name", "Unclosed [Lv.50");

    write_server_cell(&mut doc, 3, "Code", "iwswd04");
    write_server_cell(&mut doc, 3, "Name", "");

    write_server_cell(&mut doc, 4, "Code", "IWSWD01");
    write_server_cell(&mut doc, 4, "Name", "Dup Sword");

    fs::write(&weapon_path, doc.to_bytes()).unwrap();

    // Also write NPCharacter.dat and 8 additional .dat files so is_server_dir() matches (>=10 .dat files)
    let (npc_raw, _, _) = build_empty_server_dat(&reg, "NPCharacter.dat", 1);
    fs::write(server_dir.join("NPCharacter.dat"), npc_raw).unwrap();
    for i in 1..=8 {
        fs::write(server_dir.join(format!("Dummy{i}.dat")), b"").unwrap();
    }

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&tmp.0).expect("open temp workspace");
    let report = run_health_check(&mut ws, None);

    // Phase 4 assertions
    assert!(report.string_bug_summary.is_some());
    assert!(
        report
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::SuspiciousSymbols && e.file_row == 1),
        "expected SuspiciousSymbols on row 1, got: {:?}",
        report.string_bug_entries
    );
    assert!(
        report
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::Formatting && e.file_row == 2),
        "expected Formatting on row 2, got: {:?}",
        report.string_bug_entries
    );
    assert!(
        report
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::EmptyName && e.file_row == 3),
        "expected EmptyName on row 3, got: {:?}",
        report.string_bug_entries
    );
    assert!(
        report
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::DuplicateCode && e.file_row == 4),
        "expected DuplicateCode on row 4, got: {:?}",
        report.string_bug_entries
    );

    // Phase 5 assertions: missing core server files (NPCharacter.dat is present, MonsterCharacter.dat etc. are missing)
    assert!(report.missing_db_summary.is_some());
    assert!(
        !report
            .missing_db_entries
            .iter()
            .any(|e| e.expected_file.eq_ignore_ascii_case("NPCharacter.dat")),
        "NPCharacter.dat exists and should not be reported missing"
    );
    assert!(
        report
            .missing_db_entries
            .iter()
            .any(|e| e.expected_file.eq_ignore_ascii_case("MonsterCharacter.dat") && e.is_critical),
        "MonsterCharacter.dat should be reported missing and critical"
    );
    assert!(report.problem_count > 0);

    // Auto-fix deterministic string bugs (SuspiciousSymbols & Formatting) while keeping Code/Dup untouched
    let fix_rep = synaptix_parser::health::auto_fix_string_bugs(&mut ws, &report);
    assert!(
        fix_rep.cells_fixed >= 2,
        "expected >= 2 fixed cells, got {:?}",
        fix_rep
    );
    let report_after = run_health_check(&mut ws, None);
    assert!(
        !report_after
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::SuspiciousSymbols && e.file_row == 1),
        "SuspiciousSymbols on row 1 should be auto-fixed"
    );
    assert!(
        report_after
            .string_bug_entries
            .iter()
            .any(|e| e.kind == StringBugKind::DuplicateCode && e.file_row == 4),
        "DuplicateCode on row 4 must remain untouched"
    );
}
