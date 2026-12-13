//! Pure-Rust workbook export/import API covering all 65 RF workbooks
//! (Item tables, PlayerStat 4-class, ClassPart 8-block, Store, PlayerCharacter,
//! Quest, Monster, Class, Exp, Skill, Force, ClassSkill, PotionEffect,
//! BulletEffect, and 7 Quest*Event tables), plus single-table xlsx helpers
//! and legacy EDF conversion.

use std::collections::HashMap;
use std::path::{Path, PathBuf};

use crate::doc::Document;
use crate::links::{self, Docs};
use crate::workbook::{self, Change, Report, RowOp, Spec, TextCol};
use crate::workspace::{norm_path, ParserWorkspace};
use crate::xlsx;

const CLASS_PART_FILES: &[&str] = &[
    "PaimonCharacter.dat",
    "HecateCharacter.dat",
    "InannaCharacter.dat",
    "IsisCharacter.dat",
    "PaimonCharacter_S.dat",
    "HecateCharacter_S.dat",
    "InannaCharacter_S.dat",
    "IsisCharacter_S.dat",
];
const CLASS_PART_NAMES: &[&str] = &[
    "Paimon", "Hecate", "Inanna", "Isis", "Paimon S", "Hecate S", "Inanna S", "Isis S",
];

const PLAYER_STAT_FILES: &[&str] = &[
    "WarriorMasteryLimit.dat",
    "RangerMasteryLimit.dat",
    "SpiritualistMasteryLimit.dat",
    "SpecialistMasteryLimit.dat",
];
const PLAYER_STAT_NAMES: &[&str] = &["Warrior", "Ranger", "Spiritualist", "Specialist"];

const OTHER_FAMILIES: &[(&str, &str, &str, Option<&str>)] = &[
    ("store.edf", "Store", "StoreList.dat", Some("NDStore")),
    ("playercharacter.edf", "PlayerCharacter", "PlayerCharacter.dat", None),
    ("quest.edf", "Quest", "Quest.dat", Some("NDQuest")),
    ("character.edf", "Monster", "MonsterCharacter.dat", Some("NDCharacter")),
    ("character.edf", "Class", "Class.dat", None),
    ("character.edf", "Exp", "Exp.dat", None),
    ("skillforce.edf", "Skill", "Skill.dat", Some("NDSkillForce")),
    ("skillforce.edf", "Force", "Force.dat", Some("NDSkillForce")),
    ("skillforce.edf", "ClassSkill", "ClassSkill.dat", Some("NDSkillForce")),
    ("skillforce.edf", "PotionEffect", "PotionItemEffect.dat", Some("NDSkillForce")),
    ("skillforce.edf", "BulletEffect", "BulletItemEffect.dat", Some("NDSkillForce")),
    ("quest.edf", "QuestDummyEvent", "QuestDummyEvent.dat", None),
    ("quest.edf", "QuestNPCEvent", "QuestNPCEvent.dat", None),
    ("quest.edf", "QuestKillOtherRaceEvent", "QuestKillOtherRaceEvent.dat", None),
    ("quest.edf", "QuestLvUpEvent", "QuestLvUpEvent.dat", None),
    ("quest.edf", "QuestPromoteEvent", "QuestPromoteEvent.dat", None),
    ("quest.edf", "QuestGradeEvent", "QuestGradeEvent.dat", None),
    ("quest.edf", "QuestGainItemEvent", "QuestGainItemEvent.dat", None),
];

#[derive(Debug, Clone)]
pub struct WorkbookTarget {
    pub table: String,
    pub client_path: PathBuf,
    pub server_paths: Vec<PathBuf>,
    pub nd_path: Option<PathBuf>,
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookExportReport {
    pub rows: usize,
    pub both: usize,
    pub server_only: usize,
    pub client_only: usize,
    pub text: usize,
    pub drift: usize,
    pub unpaired: usize,
    pub misaligned: usize,
    pub formula_cols: usize,
    pub formula_cells: usize,
}

impl From<Report> for WorkbookExportReport {
    fn from(r: Report) -> Self {
        Self {
            rows: r.rows,
            both: r.both,
            server_only: r.server_only,
            client_only: r.client_only,
            text: r.text,
            drift: r.drift,
            unpaired: r.unpaired,
            misaligned: r.misaligned,
            formula_cols: r.formula_cols,
            formula_cells: r.formula_cells,
        }
    }
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookImportPreview {
    pub server_cells: usize,
    pub client_cells: usize,
    pub text_cells: usize,
    pub synced_cells: usize,
    pub unchanged: usize,
    pub valid: bool,
    pub errors: Vec<String>,
    pub changes: Vec<Change>,
    pub added: Vec<RowOp>,
    pub removed: Vec<RowOp>,
}

impl WorkbookImportPreview {
    pub fn total_changes(&self) -> usize {
        self.server_cells + self.client_cells + self.text_cells + self.synced_cells
    }
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookImportResult {
    pub server_cells: usize,
    pub client_cells: usize,
    pub text_cells: usize,
    pub synced_cells: usize,
    pub unchanged: usize,
    pub applied: bool,
    pub deleting: bool,
    pub errors: Vec<String>,
    pub changes: Vec<Change>,
    pub saved: Vec<PathBuf>,
    pub added: Vec<RowOp>,
    pub removed: Vec<RowOp>,
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookBatchExportReport {
    pub total_targets: usize,
    pub exported: usize,
    pub rows: usize,
    pub drift: usize,
    pub failed: Vec<(String, String)>,
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookBatchPreview {
    pub merged: WorkbookImportPreview,
    pub tables_with_changes: Vec<String>,
}

#[derive(Debug, Clone, Default)]
pub struct WorkbookBatchApplyResult {
    pub cells: usize,
    pub added: usize,
    pub deleted: usize,
    pub saved: Vec<PathBuf>,
    pub failed: Vec<(String, String)>,
}

fn find_client_file(ws: &ParserWorkspace, name: &str) -> Option<PathBuf> {
    ws.files
        .iter()
        .find(|f| {
            !ws.in_any_locale(&f.path)
                && f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.eq_ignore_ascii_case(name))
        })
        .map(|f| f.path.clone())
}

fn find_server_file(ws: &ParserWorkspace, name: &str) -> Option<PathBuf> {
    ws.files
        .iter()
        .find(|f| {
            f.path
                .file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.eq_ignore_ascii_case(name))
        })
        .map(|f| f.path.clone())
}

pub fn all_workbook_targets(ws: &ParserWorkspace) -> Vec<WorkbookTarget> {
    if ws.links.is_none() {
        return Vec::new();
    }
    let mut list = Vec::new();

    // Item tables
    if let Some(item_path) = find_client_file(ws, "item.edf") {
        let nd = ws.locale_file("NDItem");
        if let Some(doc) = ws.doc(&item_path) {
            for t in &doc.tables {
                if let Some(srv) = find_server_file(ws, &format!("{}.dat", t.name)) {
                    list.push(WorkbookTarget {
                        table: t.name.clone(),
                        client_path: item_path.clone(),
                        server_paths: vec![srv],
                        nd_path: nd.clone(),
                    });
                }
            }
        }
    }

    // PlayerStat & ClassPart
    if let Some(cc) = find_client_file(ws, "character.edf") {
        let four: Vec<PathBuf> = PLAYER_STAT_FILES
            .iter()
            .filter_map(|n| find_server_file(ws, n))
            .collect();
        if four.len() == PLAYER_STAT_FILES.len() {
            list.push(WorkbookTarget {
                table: "PlayerStat".to_string(),
                client_path: cc.clone(),
                server_paths: four,
                nd_path: None,
            });
        }
        let eight: Vec<PathBuf> = CLASS_PART_FILES
            .iter()
            .filter_map(|n| find_server_file(ws, n))
            .collect();
        if eight.len() == CLASS_PART_FILES.len() {
            list.push(WorkbookTarget {
                table: "ClassPart".to_string(),
                client_path: cc,
                server_paths: eight,
                nd_path: None,
            });
        }
    }

    // Other families
    for &(cf, table, sf, nd_name) in OTHER_FAMILIES {
        let Some(client_path) = find_client_file(ws, cf) else {
            continue;
        };
        let Some(server_path) = find_server_file(ws, sf) else {
            continue;
        };
        let nd_path = nd_name.and_then(|n| ws.locale_file(n));
        list.push(WorkbookTarget {
            table: table.to_string(),
            client_path,
            server_paths: vec![server_path],
            nd_path,
        });
    }

    list
}

pub fn workbook_target_for(
    ws: &ParserWorkspace,
    doc_path: &Path,
    table_idx: usize,
) -> Option<WorkbookTarget> {
    let np = norm_path(doc_path);
    let doc = ws.doc(&np)?;
    let t = doc.tables.get(table_idx)?;
    all_workbook_targets(ws).into_iter().find(|w| {
        (w.client_path == np && w.table.eq_ignore_ascii_case(&t.name))
            || w.server_paths.contains(&np)
    })
}

fn run_multi_block_workbook(
    ws: &ParserWorkspace,
    target: &WorkbookTarget,
    xlsx: &Path,
    mode: u32,
    classes: &[&str],
) -> Result<(Option<WorkbookExportReport>, WorkbookImportResult), String> {
    let set = ws.links.as_ref().ok_or("no relation rules loaded")?;
    let n = classes.len();
    if target.server_paths.len() != n {
        return Err(format!("{} needs {n} server files", target.table));
    }
    let mut c = Document::open(&target.client_path, &ws.reg)?;
    let mut ss: Vec<Document> = target
        .server_paths
        .iter()
        .map(|p| Document::open(p, &ws.reg))
        .collect::<Result<_, _>>()?;
    let stems: Vec<String> = target
        .server_paths
        .iter()
        .map(|p| {
            p.file_stem()
                .unwrap_or_default()
                .to_string_lossy()
                .to_ascii_lowercase()
        })
        .collect();
    let tnames: Vec<String> = ss
        .iter()
        .map(|d| d.tables.first().map(|t| t.name.clone()).unwrap_or_default())
        .collect();
    let client_table: &'static str = if target.table.eq_ignore_ascii_case("PlayerStat") {
        "PlayerStat"
    } else {
        "ClassPart"
    };
    let mk = |i: usize| Spec {
        client_file: "character",
        client_table,
        server_file: &stems[i],
        server_table: &tnames[i],
        desc: None,
        desc_ref: "Descripton",
        client_offset: 81 * i,
        client_rows: Some(81),
        texts: &[],
        nd: None,
    };

    if mode == 0 {
        let docs: Vec<Docs> = (0..n)
            .map(|i| {
                let mut d: Docs = HashMap::new();
                d.insert(links::doc_key("client", "character"), &c);
                d.insert(links::doc_key("server", &stems[i]), &ss[i]);
                d
            })
            .collect();
        let specs: Vec<Spec> = (0..n).map(mk).collect();
        let items: Vec<(&Docs, &Spec)> = docs.iter().zip(&specs).collect();
        let reps = workbook::write_book(set, &items, xlsx)?;
        let sum = |f: fn(&Report) -> usize| reps.iter().map(f).sum::<usize>();
        let exp = WorkbookExportReport {
            rows: sum(|r| r.rows),
            both: sum(|r| r.both),
            server_only: sum(|r| r.server_only),
            client_only: sum(|r| r.client_only),
            text: 0,
            drift: sum(|r| r.drift),
            unpaired: sum(|r| r.unpaired),
            misaligned: sum(|r| r.misaligned),
            formula_cols: sum(|r| r.formula_cols),
            formula_cells: sum(|r| r.formula_cells),
        };
        return Ok((Some(exp), WorkbookImportResult::default()));
    }

    let mut res = WorkbookImportResult::default();
    let mut all_applied = true;
    for i in 0..n {
        let spec = mk(i);
        let r = workbook::import(set, &mut c, &mut ss[i], None, &spec, xlsx, true, false)?;
        res.server_cells += r.server_cells;
        res.client_cells += r.client_cells;
        res.synced_cells += r.synced_cells;
        res.unchanged += r.unchanged;
        all_applied &= r.applied;
        res.changes.extend(r.changes.into_iter().map(|mut ch| {
            ch.column = format!("{} · {}", classes[i], ch.column);
            ch
        }));
        res.errors
            .extend(r.errors.into_iter().map(|e| format!("{}: {e}", classes[i])));
    }
    if all_applied && res.errors.is_empty() && mode == 2 {
        for d in std::iter::once(&mut c).chain(ss.iter_mut()) {
            if d.dirty() {
                let saved_p = d.save(None, true)?;
                res.saved.push(saved_p);
            }
        }
        res.applied = true;
    }
    Ok((None, res))
}

fn run_single_workbook(
    ws: &ParserWorkspace,
    target: &WorkbookTarget,
    xlsx: &Path,
    mode: u32,
    delete_missing: bool,
) -> Result<(Option<WorkbookExportReport>, WorkbookImportResult), String> {
    if target.server_paths.len() > 1 {
        if target.table.eq_ignore_ascii_case("PlayerStat") {
            return run_multi_block_workbook(ws, target, xlsx, mode, PLAYER_STAT_NAMES);
        }
        if target.table.eq_ignore_ascii_case("ClassPart") {
            return run_multi_block_workbook(ws, target, xlsx, mode, CLASS_PART_NAMES);
        }
    }

    let set = ws.links.as_ref().ok_or("no relation rules loaded")?;
    let server_path = target
        .server_paths
        .first()
        .ok_or("workbook target has no server file")?;
    let mut c = Document::open(&target.client_path, &ws.reg)?;
    let mut s = Document::open(server_path, &ws.reg)?;
    let mut n = match &target.nd_path {
        Some(p) => Some(Document::open(p, &ws.reg)?),
        None => None,
    };
    let nref = match &target.nd_path {
        Some(p) => Some(Document::open(p, &ws.reg)?),
        None => None,
    };

    let desc_table = format!("{} Desc", target.table);
    let server_file = server_path
        .file_stem()
        .unwrap_or_default()
        .to_string_lossy()
        .to_ascii_lowercase();
    let client_file = target
        .client_path
        .file_stem()
        .unwrap_or_default()
        .to_string_lossy()
        .to_ascii_lowercase();
    let server_table = s
        .tables
        .iter()
        .find(|t| t.name.eq_ignore_ascii_case(&target.table))
        .or_else(|| s.tables.first())
        .map(|t| t.name.clone())
        .ok_or("server file has no table")?;

    let quest_cols: Vec<String> = ["TaskInGUI", "TaskInBrief"]
        .iter()
        .flat_map(|n| ["", "#2", "#3"].map(|x| format!("{n}{x}")))
        .chain((1..=5).map(|i| format!("QSDesc{i}")))
        .chain((1..=5).map(|i| format!("QFDesc{i}")))
        .chain(["QTitle".to_string()])
        .chain((1..=5).map(|i| format!("QDesc{i}")))
        .chain(["BriefDesc".to_string()])
        .collect();
    let fam = match client_file.as_str() {
        "quest" if !target.table.eq_ignore_ascii_case("Quest") => "",
        "character" if !target.table.eq_ignore_ascii_case("Monster") => "",
        f => f,
    };
    let loc = &ws.locale;
    let heads: Vec<String> = match fam {
        "quest" => quest_cols.iter().map(|c| format!("{c}_{loc}")).collect(),
        "store" => ["NPCMapName", "NPCName", "Description"]
            .iter()
            .map(|c| format!("{c}_{loc}"))
            .collect(),
        "character" => vec![format!("Name_{loc}")],
        "skillforce" => vec![format!("Name_{loc}"), format!("Description_{loc}")],
        _ => Vec::new(),
    };
    let texts: Vec<TextCol> = match fam {
        "quest" => quest_cols
            .iter()
            .zip(&heads)
            .map(|(c, h)| TextCol {
                header: h,
                client_col: Some(c),
                table: "Quest Text",
                col: "Text",
            })
            .collect(),
        "store" => ["NPCMapName", "NPCName", "Description"]
            .iter()
            .zip(&heads)
            .map(|(c, h)| TextCol {
                header: h,
                client_col: None,
                table: "Store Text",
                col: c,
            })
            .collect(),
        "character" => vec![TextCol {
            header: &heads[0],
            client_col: None,
            table: "Monster",
            col: "Name",
        }],
        "skillforce" => vec![
            TextCol {
                header: &heads[0],
                client_col: None,
                table: &target.table,
                col: "Name",
            },
            TextCol {
                header: &heads[1],
                client_col: None,
                table: &target.table,
                col: "Description",
            },
        ],
        _ => Vec::new(),
    };

    let client_table = if client_file == "character" && target.table.eq_ignore_ascii_case("Class") {
        "Character"
    } else {
        target.table.as_str()
    };

    let spec = Spec {
        client_file: &client_file,
        client_table,
        server_file: &server_file,
        server_table: &server_table,
        desc: nref
            .as_ref()
            .filter(|d| {
                d.tables
                    .iter()
                    .any(|t| t.name.eq_ignore_ascii_case(&desc_table))
                    && c.tables.iter().any(|t| {
                        t.name.eq_ignore_ascii_case(&target.table)
                            && t.cols.iter().any(|x| x.name.eq_ignore_ascii_case("Descripton"))
                    })
            })
            .map(|d| (Some(d), desc_table.as_str(), "Description")),
        desc_ref: "Descripton",
        client_offset: 0,
        client_rows: None,
        texts: &texts,
        nd: nref.as_ref(),
    };

    if mode == 0 {
        let mut docs: Docs = HashMap::new();
        docs.insert(links::doc_key("client", &client_file), &c);
        docs.insert(links::doc_key("server", &server_file), &s);
        let r = workbook::write(set, &docs, &spec, xlsx)?;
        return Ok((Some(r.into()), WorkbookImportResult::default()));
    }

    let r = workbook::import(
        set,
        &mut c,
        &mut s,
        n.as_mut(),
        &spec,
        xlsx,
        true,
        delete_missing,
    )?;
    let mut saved = Vec::new();
    if r.applied && mode == 2 {
        for d in [Some(&mut c), Some(&mut s), n.as_mut()]
            .into_iter()
            .flatten()
        {
            if d.dirty() {
                saved.push(d.save(None, true)?);
            }
        }
    }
    Ok((
        None,
        WorkbookImportResult {
            server_cells: r.server_cells,
            client_cells: r.client_cells,
            text_cells: r.text_cells,
            synced_cells: r.synced_cells,
            unchanged: r.unchanged,
            applied: r.applied && mode == 2,
            deleting: r.deleting,
            errors: r.errors,
            changes: r.changes,
            saved,
            added: r.added,
            removed: r.removed,
        },
    ))
}

pub fn export_workbook(
    ws: &ParserWorkspace,
    target: &WorkbookTarget,
    out_xlsx: &Path,
) -> Result<WorkbookExportReport, String> {
    let (rep, _) = run_single_workbook(ws, target, out_xlsx, 0, false)?;
    Ok(rep.unwrap_or_default())
}

pub fn export_all_workbooks(
    ws: &ParserWorkspace,
    out_dir: &Path,
) -> WorkbookBatchExportReport {
    let targets = all_workbook_targets(ws);
    let mut rep = WorkbookBatchExportReport {
        total_targets: targets.len(),
        ..Default::default()
    };
    if std::fs::create_dir_all(out_dir).is_err() {
        return rep;
    }
    for t in targets {
        let path = out_dir.join(format!("{}.xlsx", t.table));
        match export_workbook(ws, &t, &path) {
            Ok(r) => {
                rep.exported += 1;
                rep.rows += r.rows;
                rep.drift += r.drift;
            }
            Err(e) => rep.failed.push((t.table, e)),
        }
    }
    rep
}

pub fn preview_import_workbook(
    ws: &ParserWorkspace,
    target: &WorkbookTarget,
    xlsx_path: &Path,
) -> Result<WorkbookImportPreview, String> {
    let (_, res) = run_single_workbook(ws, target, xlsx_path, 1, false)?;
    Ok(WorkbookImportPreview {
        server_cells: res.server_cells,
        client_cells: res.client_cells,
        text_cells: res.text_cells,
        synced_cells: res.synced_cells,
        unchanged: res.unchanged,
        valid: res.errors.is_empty(),
        errors: res.errors,
        changes: res.changes,
        added: res.added,
        removed: res.removed,
    })
}

pub fn apply_import_workbook(
    ws: &mut ParserWorkspace,
    target: &WorkbookTarget,
    xlsx_path: &Path,
    delete_missing: bool,
) -> Result<WorkbookImportResult, String> {
    let (_, res) = run_single_workbook(ws, target, xlsx_path, 2, delete_missing)?;
    if res.applied {
        for p in &res.saved {
            if ws.docs.contains_key(p) {
                if let Ok(new_doc) = Document::open(p, &ws.reg) {
                    ws.docs.insert(p.clone(), new_doc);
                }
            }
        }
        ws.attach_links();
    }
    Ok(res)
}

pub fn preview_import_all(ws: &ParserWorkspace, workbook_dir: &Path) -> WorkbookBatchPreview {
    let mut out = WorkbookBatchPreview::default();
    out.merged.valid = true;
    for t in all_workbook_targets(ws) {
        let xlsx = workbook_dir.join(format!("{}.xlsx", t.table));
        if !xlsx.is_file() {
            continue;
        }
        match preview_import_workbook(ws, &t, &xlsx) {
            Ok(p) => {
                out.merged.server_cells += p.server_cells;
                out.merged.client_cells += p.client_cells;
                out.merged.text_cells += p.text_cells;
                out.merged.synced_cells += p.synced_cells;
                out.merged.unchanged += p.unchanged;
                let has_work =
                    p.total_changes() > 0 || !p.added.is_empty() || !p.removed.is_empty();
                if has_work {
                    out.tables_with_changes.push(t.table.clone());
                }
                for mut c in p.changes {
                    c.column = format!("{} · {}", t.table, c.column);
                    out.merged.changes.push(c);
                }
                for mut a in p.added {
                    a.name = format!("{}  [{}]", a.name, t.table);
                    out.merged.added.push(a);
                }
                for mut r in p.removed {
                    r.name = format!("{}  [{}]", r.name, t.table);
                    out.merged.removed.push(r);
                }
                for e in p.errors {
                    out.merged.valid = false;
                    out.merged.errors.push(format!("{}: {e}", t.table));
                }
            }
            Err(e) => {
                out.merged.valid = false;
                out.merged.errors.push(format!("{}: {e}", t.table));
            }
        }
    }
    out
}

pub fn apply_import_all(
    ws: &mut ParserWorkspace,
    workbook_dir: &Path,
    delete_missing: bool,
) -> WorkbookBatchApplyResult {
    let mut out = WorkbookBatchApplyResult::default();
    let targets = all_workbook_targets(ws);
    for t in targets {
        let xlsx = workbook_dir.join(format!("{}.xlsx", t.table));
        if !xlsx.is_file() {
            continue;
        }
        match run_single_workbook(ws, &t, &xlsx, 2, delete_missing) {
            Ok((_, res)) if res.applied => {
                out.cells += res.server_cells
                    + res.client_cells
                    + res.text_cells
                    + res.synced_cells;
                out.added += res.added.len();
                if res.deleting {
                    out.deleted += res.removed.len();
                }
                for p in res.saved {
                    if !out.saved.contains(&p) {
                        out.saved.push(p);
                    }
                }
            }
            Ok((_, res)) => {
                let msg = res
                    .errors
                    .into_iter()
                    .next()
                    .unwrap_or_else(|| "files changed since review".to_string());
                out.failed.push((t.table, msg));
            }
            Err(e) => out.failed.push((t.table, e)),
        }
    }
    for p in &out.saved {
        if ws.docs.contains_key(p) {
            if let Ok(new_doc) = Document::open(p, &ws.reg) {
                ws.docs.insert(p.clone(), new_doc);
            }
        }
    }
    ws.attach_links();
    out
}

pub fn export_table_xlsx(
    doc: &Document,
    table_idx: Option<usize>,
    out_xlsx: &Path,
) -> Result<(), String> {
    let tables: Vec<usize> = match table_idx {
        Some(ti) => vec![ti],
        None => (0..doc.tables.len()).collect(),
    };
    xlsx::export(doc, &tables, out_xlsx)
}

pub fn import_table_xlsx(
    doc: &mut Document,
    table_idx: Option<usize>,
    xlsx_path: &Path,
) -> Result<xlsx::ImportReport, String> {
    xlsx::import(doc, table_idx, xlsx_path)
}

pub fn convert_legacy_edf(doc: &mut Document) -> bool {
    doc.convert_to_client_envelope()
}
