//! 100% offline smart localization engine:
//! - Locale folder cloning (`clone_locale`)
//! - Bilingual Translation Memory harvesting (`harvest_from_dirs`, `TranslationMemory`)
//! - 3-layer deterministic offline translator (`OfflineTranslator`: TM -> Stat Patterns -> RF Glossary)
//! - Preview & atomic apply with CodePage, byte-limit, tag/placeholder, and rich markup validation
//! - Deduplicated `.xlsx` / `.tsv` offline translation packs

use std::collections::{BTreeMap, HashMap};
use std::fs;
use std::path::{Path, PathBuf};

use calamine::{open_workbook_auto, Data, Reader};
use rust_xlsxwriter::{Format, FormatAlign, FormatBorder, Workbook};

use crate::codec::Kind;
use crate::doc::Document;
use crate::encoding::{encode_str, encoding_for_locale, locale_profile, TextEncoding};
use crate::rich;
use crate::schema::Registry;
use crate::workspace::{norm_path, ParserWorkspace};

const MAX_TEXT_BYTES: usize = 2048;
const COMPANION_CONFIGS: &[&str] = &[
    "font.ini",
    "FG_CB.ini",
    "ChatCommand.ini",
    "LauncherMessage.ini",
];

pub const DEFAULT_PROTECTED_TERMS: &[&str] = &[
    "Bellato",
    "Cora",
    "Accretia",
    "Novus",
    "MAU",
    "Animus",
    "Talic",
    "Ignorant",
    "Favor",
    "Keen",
    "Mercy",
    "Grace",
    "Darkness",
    "Destruction",
    "Wisdom",
    "Sacred Fire",
    "Belief",
    "Guard",
    "Glory",
    "Chaos",
    "Hatred",
    "Elan",
    "Sette",
    "Ether",
    "Crag Mine",
    "Chip War",
    "PT",
    "CP",
    "Dalant",
    "Disena",
    "HP",
    "FP",
    "SP",
    "DP",
    "PvP",
    "NPC",
    "GM",
    "Exp",
    "Lv",
    "LV",
];

// ── Locale Cloning ──────────────────────────────────────────────────────────

#[derive(Debug, Clone, Default)]
pub struct CloneLocaleReport {
    pub src_locale: String,
    pub dst_locale: String,
    pub files_copied: usize,
    pub font_updated: bool,
    pub copied_files: Vec<String>,
}

/// Enforces the single-door deploy law: `localize.rs` MUST NEVER write directly
/// into `RFO_AoP_415/Client/DataTable/*` (stage edits in `SynaptixGuard/content/`
/// or a Studio workspace instead).
pub fn guard_protected_datatable_write(path: &Path) -> Result<(), String> {
    let raw = path.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
    let norm = raw.trim_start_matches("//?/");
    if norm.contains("rfo_aop_415/client/datatable") {
        return Err(format!(
            "refused to write directly into protected live RFO_AoP_415/Client/DataTable path: {} (stage in SynaptixGuard/content/ or Studio workspace instead)",
            path.display()
        ));
    }
    Ok(())
}

/// Clones a locale folder (`src_locale` -> `dst_locale`) under `client_dir`,
/// copying all `.edf` files and companion `.ini` configs, and updating
/// `font.ini`'s `NAME` entry to the target `LocaleProfile::default_font`.
pub fn clone_locale(
    client_dir: &Path,
    src_locale: &str,
    dst_locale: &str,
    overwrite: bool,
) -> Result<CloneLocaleReport, String> {
    guard_protected_datatable_write(client_dir)?;
    let src_dir = client_dir.join(src_locale);
    if !src_dir.is_dir() {
        return Err(format!("source locale folder not found: {}", src_dir.display()));
    }
    if src_locale.eq_ignore_ascii_case(dst_locale) {
        return Err("source and destination locales must be different".into());
    }
    let dst_dir = client_dir.join(dst_locale);
    if dst_dir.exists() && !overwrite {
        return Err(format!(
            "destination locale folder already exists: {} (enable overwrite to replace)",
            dst_dir.display()
        ));
    }
    fs::create_dir_all(&dst_dir)
        .map_err(|e| format!("can't create {}: {e}", dst_dir.display()))?;

    let mut copied_files = Vec::new();
    let rd = fs::read_dir(&src_dir)
        .map_err(|e| format!("can't read {}: {e}", src_dir.display()))?;

    for entry in rd.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let Some(name) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let is_edf = path
            .extension()
            .is_some_and(|e| e.eq_ignore_ascii_case("edf"));
        let is_companion = COMPANION_CONFIGS
            .iter()
            .any(|c| c.eq_ignore_ascii_case(name));
        if !is_edf && !is_companion {
            continue;
        }
        let dest = dst_dir.join(name);
        fs::copy(&path, &dest)
            .map_err(|e| format!("can't copy {} -> {}: {e}", path.display(), dest.display()))?;
        copied_files.push(name.to_string());
    }
    copied_files.sort();

    let mut font_updated = false;
    if let Some(profile) = locale_profile(dst_locale) {
        let font_path = dst_dir.join("font.ini");
        if font_path.is_file() {
            font_updated = update_font_ini(&font_path, profile.default_font)?;
        }
    }

    Ok(CloneLocaleReport {
        src_locale: src_locale.to_string(),
        dst_locale: dst_locale.to_string(),
        files_copied: copied_files.len(),
        font_updated,
        copied_files,
    })
}

fn update_font_ini(path: &Path, font_name: &str) -> Result<bool, String> {
    let bytes = fs::read(path).map_err(|e| format!("can't read {}: {e}", path.display()))?;
    let text = String::from_utf8_lossy(&bytes);
    let line_ending = if text.contains("\r\n") { "\r\n" } else { "\n" };
    let mut updated = false;
    let mut lines: Vec<String> = Vec::new();

    for line in text.lines() {
        if let Some((k, _)) = line.split_once('=') {
            if k.trim().eq_ignore_ascii_case("NAME") {
                lines.push(format!("NAME = \"{font_name}\""));
                updated = true;
                continue;
            }
        }
        lines.push(line.to_string());
    }

    if updated {
        let mut out = lines.join(line_ending);
        if text.ends_with('\n') {
            out.push_str(line_ending);
        }
        fs::write(path, out.as_bytes())
            .map_err(|e| format!("can't write {}: {e}", path.display()))?;
    }
    Ok(updated)
}

// ── Translation Memory & Harvesting ─────────────────────────────────────────

#[derive(Debug, Clone, Default)]
pub struct TranslationMemory {
    pub entries: HashMap<String, String>,
}

impl TranslationMemory {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn len(&self) -> usize {
        self.entries.len()
    }

    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    pub fn insert(&mut self, source: String, target: String) {
        self.entries.insert(source, target);
    }

    pub fn get(&self, source: &str) -> Option<&str> {
        self.entries.get(source).map(String::as_str)
    }

    pub fn load_tsv(path: &Path) -> Result<Self, String> {
        let text = fs::read_to_string(path)
            .map_err(|e| format!("can't read TM {}: {e}", path.display()))?;
        let mut tm = Self::new();
        for (idx, line) in text.lines().enumerate() {
            if line.trim().is_empty() || line.starts_with('#') {
                continue;
            }
            if idx == 0 && line.starts_with("Source\tTarget") {
                continue;
            }
            let Some((s, t)) = line.split_once('\t') else {
                continue;
            };
            let src = unescape_tsv(s);
            let dst = unescape_tsv(t);
            if !src.trim().is_empty() && !dst.trim().is_empty() {
                tm.entries.insert(src, dst);
            }
        }
        Ok(tm)
    }

    pub fn save_tsv(&self, path: &Path) -> Result<(), String> {
        guard_protected_datatable_write(path)?;
        let mut pairs: Vec<(&String, &String)> = self.entries.iter().collect();
        pairs.sort_by(|a, b| a.0.cmp(b.0));
        let mut out = String::from("Source\tTarget\n");
        for (s, t) in pairs {
            out.push_str(&escape_tsv(s));
            out.push('\t');
            out.push_str(&escape_tsv(t));
            out.push('\n');
        }
        fs::write(path, out.as_bytes())
            .map_err(|e| format!("can't write TM {}: {e}", path.display()))
    }
}

#[derive(Debug, Clone, Default)]
pub struct HarvestReport {
    pub files_paired: usize,
    pub pairs_harvested: usize,
    pub skipped_files: Vec<String>,
}

/// Harvests bilingual `(source -> target)` pairs by aligning `ND*.edf`,
/// `Hint.edf`, and `UIHelp.edf` between two locale folders, decoding each
/// folder with its corresponding `TextEncoding`.
pub fn harvest_from_dirs(
    reg: &Registry,
    src_locale_dir: &Path,
    dst_locale_dir: &Path,
) -> Result<(TranslationMemory, HarvestReport), String> {
    if !src_locale_dir.is_dir() {
        return Err(format!("source directory not found: {}", src_locale_dir.display()));
    }
    if !dst_locale_dir.is_dir() {
        return Err(format!("target directory not found: {}", dst_locale_dir.display()));
    }

    let src_files = collect_localizable_edfs(src_locale_dir)?;
    let dst_files = collect_localizable_edfs(dst_locale_dir)?;

    let mut tm = TranslationMemory::new();
    let mut report = HarvestReport::default();

    for (lower_name, src_path) in src_files {
        let Some(dst_path) = dst_files.get(&lower_name) else {
            continue;
        };
        let src_doc = match Document::open(&src_path, reg) {
            Ok(d) => d,
            Err(e) => {
                report.skipped_files.push(format!("{lower_name}: {e}"));
                continue;
            }
        };
        let dst_doc = match Document::open(dst_path, reg) {
            Ok(d) => d,
            Err(e) => {
                report.skipped_files.push(format!("{lower_name}: {e}"));
                continue;
            }
        };

        report.files_paired += 1;
        let mut s_buf = String::new();
        let mut d_buf = String::new();

        for (ti, st) in src_doc.tables.iter().enumerate() {
            let Some(dt) = dst_doc
                .tables
                .iter()
                .find(|t| t.key == st.key && t.name.eq_ignore_ascii_case(&st.name))
                .or_else(|| dst_doc.tables.get(ti))
            else {
                continue;
            };

            let rows = st.count().min(dt.count());
            for (ci, scol) in st.cols.iter().enumerate() {
                if !is_translatable_col(scol) {
                    continue;
                }
                let Some(dci) = dt
                    .cols
                    .iter()
                    .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
                    .or_else(|| (st.cols.len() == dt.cols.len()).then_some(ci))
                else {
                    continue;
                };
                if !is_translatable_col(&dt.cols[dci]) {
                    continue;
                }

                for r in 0..rows {
                    s_buf.clear();
                    d_buf.clear();
                    st.cell_text(r, ci, &mut s_buf);
                    dt.cell_text(r, dci, &mut d_buf);
                    if s_buf.trim().is_empty() || d_buf.trim().is_empty() || s_buf == d_buf {
                        continue;
                    }
                    if !tm.entries.contains_key(&s_buf) {
                        tm.entries.insert(s_buf.clone(), d_buf.clone());
                        report.pairs_harvested += 1;
                    }
                }
            }
        }
    }

    Ok((tm, report))
}

pub fn default_official_donor_datatable_dirs() -> Vec<PathBuf> {
    [
        r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable",
        r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable",
    ]
    .iter()
    .map(PathBuf::from)
    .filter(|p| p.is_dir())
    .collect()
}

pub fn harvest_official_tm_from_donors(
    reg: &Registry,
    workspace_client_dir: Option<&Path>,
    src_locale: &str,
    dst_locale: &str,
) -> Result<(TranslationMemory, HarvestReport), String> {
    let mut roots: Vec<PathBuf> = Vec::new();
    if let Some(wc) = workspace_client_dir {
        if wc.is_dir() {
            roots.push(wc.to_path_buf());
        }
    }
    for d in default_official_donor_datatable_dirs() {
        if !roots.iter().any(|r| r == &d) {
            roots.push(d);
        }
    }

    let mut combined_tm = TranslationMemory::new();
    let mut combined_rep = HarvestReport::default();

    for root in roots {
        let dst_dir = root.join(dst_locale);
        if !dst_dir.is_dir() {
            continue;
        }
        let src_dir = [src_locale, "en-ph", "en-gb"]
            .into_iter()
            .map(|loc| root.join(loc))
            .find(|p| p.is_dir() && p != &dst_dir);
        let Some(sdir) = src_dir else {
            continue;
        };
        if let Ok((tm, rep)) = harvest_from_dirs(reg, &sdir, &dst_dir) {
            combined_rep.files_paired += rep.files_paired;
            combined_rep.skipped_files.extend(rep.skipped_files);
            for (k, v) in tm.entries {
                if let std::collections::hash_map::Entry::Vacant(e) = combined_tm.entries.entry(k) {
                    e.insert(v);
                    combined_rep.pairs_harvested += 1;
                }
            }
        }
    }

    if combined_rep.files_paired == 0 {
        return Err(format!(
            "No official donor DataTable folder found containing both '{src_locale}' (or en-ph/en-gb) and '{dst_locale}'."
        ));
    }
    Ok((combined_tm, combined_rep))
}

#[derive(Debug, Clone, Default)]
pub struct BatchLocaleSyncReport {
    pub locales_processed: Vec<String>,
    pub files_cloned: usize,
    pub rows_synced: usize,
    pub cells_translated: usize,
    pub errors: Vec<String>,
}

pub fn batch_sync_locales_from_master(
    reg: &Registry,
    client_dir: &Path,
    src_locale: &str,
    target_locales: &[String],
    force_utf8_nd: bool,
) -> Result<BatchLocaleSyncReport, String> {
    guard_protected_datatable_write(client_dir)?;
    let src_dir = client_dir.join(src_locale);
    if !src_dir.is_dir() {
        return Err(format!(
            "source master locale folder not found: {}",
            src_dir.display()
        ));
    }

    let src_files = collect_localizable_edfs(&src_dir)?;
    let src_encoding = encoding_for_locale(src_locale);
    let mut report = BatchLocaleSyncReport::default();

    for raw_loc in target_locales {
        let dst_locale = raw_loc.trim();
        if dst_locale.is_empty() || dst_locale.eq_ignore_ascii_case(src_locale) {
            continue;
        }
        let dst_dir = client_dir.join(dst_locale);
        let dst_encoding = if force_utf8_nd {
            TextEncoding::Utf8
        } else {
            encoding_for_locale(dst_locale)
        };

        if !dst_dir.is_dir() {
            match clone_locale(client_dir, src_locale, dst_locale, false) {
                Ok(rep) => {
                    report.files_cloned += rep.files_copied;
                }
                Err(e) => {
                    report.errors.push(format!("{dst_locale}: clone failed: {e}"));
                    continue;
                }
            }
        } else {
            // Row-count sync: append missing rows from master into existing locale EDFs
            for (lower_name, src_path) in &src_files {
                let Some(file_name) = src_path.file_name() else {
                    continue;
                };
                let dst_path = dst_dir.join(file_name);
                if !dst_path.is_file() {
                    if fs::copy(src_path, &dst_path).is_ok() {
                        report.files_cloned += 1;
                    }
                    continue;
                }
                let (Ok(mut sdoc), Ok(mut ddoc)) =
                    (Document::open(src_path, reg), Document::open(&dst_path, reg))
                else {
                    continue;
                };
                sdoc.set_encoding(src_encoding);
                ddoc.set_encoding(dst_encoding);
                let mut added_here = 0usize;
                for (ti, st) in sdoc.tables.iter().enumerate() {
                    let Some(dti) = ddoc
                        .tables
                        .iter()
                        .position(|t| t.key == st.key && t.name.eq_ignore_ascii_case(&st.name))
                        .or_else(|| (ti < ddoc.tables.len()).then_some(ti))
                    else {
                        continue;
                    };
                    let sc = st.count();
                    let dc = ddoc.tables[dti].count();
                    if sc > dc {
                        let missing = sc - dc;
                        if ddoc.insert_rows(dti, dc, missing, None).is_ok() {
                            let mut s_buf = String::new();
                            for offset in 0..missing {
                                let r = dc + offset;
                                for (ci, scol) in st.cols.iter().enumerate() {
                                    let Some(dci) = ddoc.tables[dti]
                                        .cols
                                        .iter()
                                        .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
                                        .or_else(|| {
                                            (st.cols.len() == ddoc.tables[dti].cols.len())
                                                .then_some(ci)
                                        })
                                    else {
                                        continue;
                                    };
                                    s_buf.clear();
                                    st.cell_text(r, ci, &mut s_buf);
                                    if !s_buf.is_empty() {
                                        let _ = ddoc.set_cell(dti, r, dci, &s_buf);
                                    }
                                }
                            }
                            added_here += missing;
                        }
                    }
                }
                if added_here > 0 {
                    if ddoc.save(None, true).is_ok() {
                        report.rows_synced += added_here;
                    }
                } else {
                    let _ = lower_name;
                }
            }
        }

        // Build translator = built-in preset + official RF TM
        let mut translator = OfflineTranslator::starter_for_locale(dst_locale);
        if let Ok((tm, _)) =
            harvest_official_tm_from_donors(reg, Some(client_dir), src_locale, dst_locale)
        {
            for (k, v) in tm.entries {
                translator.tm.entries.entry(k).or_insert(v);
            }
        }

        // Translate untranslated / English-matching cells safely
        let dst_files = match collect_localizable_edfs(&dst_dir) {
            Ok(f) => f,
            Err(e) => {
                report.errors.push(format!("{dst_locale}: {e}"));
                continue;
            }
        };
        for (lower_name, src_path) in &src_files {
            let Some(dst_path) = dst_files.get(lower_name) else {
                continue;
            };
            let (Ok(mut sdoc), Ok(mut ddoc)) =
                (Document::open(src_path, reg), Document::open(dst_path, reg))
            else {
                continue;
            };
            sdoc.set_encoding(src_encoding);
            ddoc.set_encoding(dst_encoding);

            let mut updates: Vec<(usize, usize, usize, String)> = Vec::new();
            let mut s_buf = String::new();
            let mut d_buf = String::new();

            for (ti, st) in sdoc.tables.iter().enumerate() {
                let Some((dti, dt)) = ddoc
                    .tables
                    .iter()
                    .enumerate()
                    .find(|(_, t)| t.key == st.key && t.name.eq_ignore_ascii_case(&st.name))
                    .or_else(|| ddoc.tables.get(ti).map(|t| (ti, t)))
                else {
                    continue;
                };
                let rows = st.count().min(dt.count());
                for (ci, scol) in st.cols.iter().enumerate() {
                    if !is_translatable_col(scol) {
                        continue;
                    }
                    let Some(dci) = dt
                        .cols
                        .iter()
                        .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
                        .or_else(|| (st.cols.len() == dt.cols.len()).then_some(ci))
                    else {
                        continue;
                    };
                    let dcol = &dt.cols[dci];
                    if !is_translatable_col(dcol) {
                        continue;
                    }
                    let max_bytes = max_bytes_for_col(dcol);
                    let is_rich = dcol.ty.label == "rich";

                    for r in 0..rows {
                        s_buf.clear();
                        d_buf.clear();
                        st.cell_text(r, ci, &mut s_buf);
                        dt.cell_text(r, dci, &mut d_buf);
                        if s_buf.trim().is_empty() {
                            continue;
                        }
                        if !d_buf.trim().is_empty() && d_buf != s_buf {
                            continue;
                        }
                        let Some(hit) = translator.translate(&s_buf) else {
                            continue;
                        };
                        if hit.translated == d_buf {
                            continue;
                        }
                        if validate_candidate(&s_buf, &hit.translated, dst_encoding, max_bytes, is_rich)
                            .is_none()
                        {
                            updates.push((dti, r, dci, hit.translated));
                        }
                    }
                }
            }

            if !updates.is_empty() {
                let cnt = updates.len();
                ddoc.begin_batch("Batch Sync Locale");
                for (dti, r, dci, val) in updates {
                    let _ = ddoc.set_cell(dti, r, dci, &val);
                }
                ddoc.end_batch();
                if ddoc.save(None, true).is_ok() {
                    report.cells_translated += cnt;
                }
            }
        }

        report.locales_processed.push(dst_locale.to_string());
    }

    Ok(report)
}

fn collect_localizable_edfs(dir: &Path) -> Result<BTreeMap<String, PathBuf>, String> {
    let mut map = BTreeMap::new();
    let rd = fs::read_dir(dir).map_err(|e| format!("can't read {}: {e}", dir.display()))?;
    for entry in rd.flatten() {
        let p = entry.path();
        if !p.is_file() {
            continue;
        }
        let Some(name) = p.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let lower = name.to_ascii_lowercase();
        if lower.ends_with(".edf")
            && (lower.starts_with("nd") || lower == "hint.edf" || lower == "uihelp.edf")
        {
            map.insert(lower, p);
        }
    }
    Ok(map)
}

fn is_translatable_col(col: &crate::doc::Column) -> bool {
    matches!(col.ty.kind, Kind::Str | Kind::Text)
        && !matches!(col.ty.label.as_str(), "blob16" | "blob32")
        && !col.name.eq_ignore_ascii_case("Index")
        && !col.name.to_ascii_lowercase().starts_with("reserved")
}

// ── Offline 3-Layer Translator ──────────────────────────────────────────────

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TranslationLayer {
    ExactTm,
    StatPattern,
    Glossary,
    PackImport,
}

impl TranslationLayer {
    pub fn label(self) -> &'static str {
        match self {
            TranslationLayer::ExactTm => "TM",
            TranslationLayer::StatPattern => "Pattern",
            TranslationLayer::Glossary => "Glossary",
            TranslationLayer::PackImport => "Pack",
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TranslationHit {
    pub translated: String,
    pub layer: TranslationLayer,
}

#[derive(Clone, Debug, Default)]
pub struct OfflineTranslator {
    pub tm: TranslationMemory,
    pub patterns: Vec<(String, String)>,
    pub glossary: Vec<(String, String)>,
    pub protected_terms: Vec<String>,
}

impl OfflineTranslator {
    pub fn new() -> Self {
        Self {
            tm: TranslationMemory::new(),
            patterns: Vec::new(),
            glossary: Vec::new(),
            protected_terms: DEFAULT_PROTECTED_TERMS.iter().map(|s| (*s).to_string()).collect(),
        }
    }

    pub fn supported_preset_locales() -> &'static [&'static str] {
        &["en-id", "ru-ru", "pt-br", "zh-tw", "ko-kr"]
    }

    pub fn starter_for_locale(locale: &str) -> Self {
        let mut t = Self::new();
        let loc = locale.trim().to_ascii_lowercase();
        type StrPairs = &'static [(&'static str, &'static str)];
        let (pats, gloss): (StrPairs, StrPairs) = match loc.as_str() {
            "en-id" => (
                &[
                    ("Increases Attack by {0}%", "Meningkatkan Serangan sebesar {0}%"),
                    ("Increases Defense by {0}%", "Meningkatkan Pertahanan sebesar {0}%"),
                    ("Increases Max HP by {0}%", "Meningkatkan Maks HP sebesar {0}%"),
                    ("Increases Max FP by {0}%", "Meningkatkan Maks FP sebesar {0}%"),
                    ("Increases Max SP by {0}%", "Meningkatkan Maks SP sebesar {0}%"),
                    ("Increases HP by {0}", "Meningkatkan HP sebesar {0}"),
                    ("Increases FP by {0}", "Meningkatkan FP sebesar {0}"),
                    ("Increases SP by {0}", "Meningkatkan SP sebesar {0}"),
                    ("Increases Accuracy by {0}", "Meningkatkan Akurasi sebesar {0}"),
                    ("Increases Dodge by {0}", "Meningkatkan Hindaran sebesar {0}"),
                    ("Increases Movement Speed by {0}", "Meningkatkan Kecepatan Gerak sebesar {0}"),
                    ("Attack +{0}%", "Serangan +{0}%"),
                    ("Defense +{0}%", "Pertahanan +{0}%"),
                    ("Required Level: {0}", "Level Dibutuhkan: {0}"),
                    ("Duration: {0} sec", "Durasi: {0} dtk"),
                    ("Duration: {0} min", "Durasi: {0} mnt"),
                    ("{0} seconds", "{0} detik"),
                    ("{0} minutes", "{0} menit"),
                ],
                &[
                    ("Cannot be traded", "Tidak dapat diperdagangkan"),
                    ("Cannot be dropped", "Tidak dapat dijatuhkan"),
                    ("Cannot be stored", "Tidak dapat disimpan"),
                    ("Movement Speed", "Kecepatan Gerak"),
                    ("Attack Speed", "Kecepatan Serangan"),
                    ("Attack Power", "Kekuatan Serangan"),
                    ("Defense Power", "Kekuatan Pertahanan"),
                    ("Critical Rate", "Peluang Kritis"),
                    ("Quest Item", "Item Misi"),
                    ("Increases", "Meningkatkan"),
                    ("Decreases", "Mengurangi"),
                    ("Restores", "Memulihkan"),
                    ("Permanent", "Permanen"),
                    ("Temporary", "Sementara"),
                    ("Teleport", "Teleportasi"),
                    ("Cooldown", "Waktu Tunggu"),
                    ("Required", "Dibutuhkan"),
                    ("Duration", "Durasi"),
                    ("Accuracy", "Akurasi"),
                    ("Critical", "Kritis"),
                    ("Defense", "Pertahanan"),
                    ("Launcher", "Peluncur"),
                    ("Firearm", "Senjata Api"),
                    ("Recover", "Memulihkan"),
                    ("Upgrade", "Tempa"),
                    ("Success", "Berhasil"),
                    ("Monster", "Monster"),
                    ("Gloves", "Sarung Tangan"),
                    ("Helmet", "Helm"),
                    ("Shield", "Perisai"),
                    ("Weapon", "Senjata"),
                    ("Potion", "Ramuan"),
                    ("Attack", "Serangan"),
                    ("Damage", "Kerusakan"),
                    ("Health", "Kesehatan"),
                    ("Amulet", "Jimat"),
                    ("Reward", "Hadiah"),
                    ("Failed", "Gagal"),
                    ("Effect", "Efek"),
                    ("Target", "Target"),
                    ("Dodge", "Hindaran"),
                    ("Armor", "Zirah"),
                    ("Boots", "Sepatu"),
                    ("Sword", "Pedang"),
                    ("Staff", "Tongkat"),
                    ("Spear", "Tombak"),
                    ("Skill", "Keahlian"),
                    ("Range", "Jarak"),
                    ("Ring", "Cincin"),
                    ("Axe", "Kapak"),
                    ("Bow", "Busur"),
                ],
            ),
            "ru-ru" => (
                &[
                    ("Increases Attack by {0}%", "Увеличивает атаку на {0}%"),
                    ("Increases Defense by {0}%", "Увеличивает защиту на {0}%"),
                    ("Increases Max HP by {0}%", "Увеличивает макс. HP на {0}%"),
                    ("Increases Max FP by {0}%", "Увеличивает макс. FP на {0}%"),
                    ("Increases Max SP by {0}%", "Увеличивает макс. SP на {0}%"),
                    ("Increases Accuracy by {0}", "Увеличивает точность на {0}"),
                    ("Increases Dodge by {0}", "Увеличивает уклонение на {0}"),
                    ("Increases Movement Speed by {0}", "Увеличивает скорость бега на {0}"),
                    ("Attack +{0}%", "Атака +{0}%"),
                    ("Defense +{0}%", "Защита +{0}%"),
                    ("Required Level: {0}", "Требуемый уровень: {0}"),
                    ("Duration: {0} sec", "Длительность: {0} сек"),
                    ("Duration: {0} min", "Длительность: {0} мин"),
                    ("{0} seconds", "{0} сек."),
                    ("{0} minutes", "{0} мин."),
                ],
                &[
                    ("Cannot be traded", "Нельзя передать"),
                    ("Cannot be dropped", "Нельзя выбросить"),
                    ("Cannot be stored", "Нельзя положить в банк"),
                    ("Movement Speed", "Скорость бега"),
                    ("Attack Power", "Сила атаки"),
                    ("Defense Power", "Сила защиты"),
                    ("Critical Rate", "Шанс крита"),
                    ("Quest Item", "Квестовый предмет"),
                    ("Increases", "Увеличивает"),
                    ("Decreases", "Уменьшает"),
                    ("Restores", "Восстанавливает"),
                    ("Permanent", "Постоянный"),
                    ("Temporary", "Временный"),
                    ("Teleport", "Телепорт"),
                    ("Accuracy", "Точность"),
                    ("Critical", "Крит"),
                    ("Defense", "Защита"),
                    ("Launcher", "Пусковая установка"),
                    ("Upgrade", "Улучшение"),
                    ("Gloves", "Перчатки"),
                    ("Helmet", "Шлем"),
                    ("Shield", "Щит"),
                    ("Weapon", "Оружие"),
                    ("Potion", "Зелье"),
                    ("Attack", "Атака"),
                    ("Damage", "Урон"),
                    ("Amulet", "Амулет"),
                    ("Reward", "Награда"),
                    ("Dodge", "Уклонение"),
                    ("Armor", "Броня"),
                    ("Boots", "Сапоги"),
                    ("Sword", "Меч"),
                    ("Staff", "Посох"),
                    ("Spear", "Копье"),
                    ("Ring", "Кольцо"),
                    ("Axe", "Топор"),
                    ("Bow", "Лук"),
                ],
            ),
            "pt-br" => (
                &[
                    ("Increases Attack by {0}%", "Aumenta o Ataque em {0}%"),
                    ("Increases Defense by {0}%", "Aumenta a Defesa em {0}%"),
                    ("Increases Max HP by {0}%", "Aumenta o HP Máx. em {0}%"),
                    ("Increases Max FP by {0}%", "Aumenta o FP Máx. em {0}%"),
                    ("Increases Max SP by {0}%", "Aumenta o SP Máx. em {0}%"),
                    ("Increases Accuracy by {0}", "Aumenta a Precisão em {0}"),
                    ("Increases Dodge by {0}", "Aumenta a Esquiva em {0}"),
                    ("Increases Movement Speed by {0}", "Aumenta a Velocidade em {0}"),
                    ("Attack +{0}%", "Ataque +{0}%"),
                    ("Defense +{0}%", "Defesa +{0}%"),
                    ("Required Level: {0}", "Nível Necessário: {0}"),
                    ("Duration: {0} sec", "Duração: {0} seg"),
                    ("Duration: {0} min", "Duração: {0} min"),
                    ("{0} seconds", "{0} segundos"),
                    ("{0} minutes", "{0} minutos"),
                ],
                &[
                    ("Cannot be traded", "Não pode ser negociado"),
                    ("Cannot be dropped", "Não pode ser descartado"),
                    ("Cannot be stored", "Não pode ser armazenado"),
                    ("Movement Speed", "Velocidade de Movimento"),
                    ("Attack Power", "Poder de Ataque"),
                    ("Defense Power", "Poder de Defesa"),
                    ("Critical Rate", "Taxa Crítica"),
                    ("Quest Item", "Item de Missão"),
                    ("Increases", "Aumenta"),
                    ("Decreases", "Reduz"),
                    ("Restores", "Restaura"),
                    ("Permanent", "Permanente"),
                    ("Temporary", "Temporário"),
                    ("Teleport", "Teleporte"),
                    ("Accuracy", "Precisão"),
                    ("Critical", "Crítico"),
                    ("Defense", "Defesa"),
                    ("Launcher", "Lançador"),
                    ("Upgrade", "Aprimoramento"),
                    ("Gloves", "Luvas"),
                    ("Helmet", "Elmo"),
                    ("Shield", "Escudo"),
                    ("Weapon", "Arma"),
                    ("Potion", "Poção"),
                    ("Attack", "Ataque"),
                    ("Damage", "Dano"),
                    ("Amulet", "Amuleto"),
                    ("Reward", "Recompensa"),
                    ("Dodge", "Esquiva"),
                    ("Armor", "Armadura"),
                    ("Boots", "Botas"),
                    ("Sword", "Espada"),
                    ("Staff", "Cajado"),
                    ("Spear", "Lança"),
                    ("Ring", "Anel"),
                    ("Axe", "Machado"),
                    ("Bow", "Arco"),
                ],
            ),
            "zh-tw" => (
                &[
                    ("Increases Attack by {0}%", "攻擊力增加 {0}%"),
                    ("Increases Defense by {0}%", "防禦力增加 {0}%"),
                    ("Increases Max HP by {0}%", "最大HP增加 {0}%"),
                    ("Increases Max FP by {0}%", "最大FP增加 {0}%"),
                    ("Increases Max SP by {0}%", "最大SP增加 {0}%"),
                    ("Increases Accuracy by {0}", "命中率增加 {0}"),
                    ("Increases Dodge by {0}", "迴避率增加 {0}"),
                    ("Attack +{0}%", "攻擊力 +{0}%"),
                    ("Defense +{0}%", "防禦力 +{0}%"),
                    ("Required Level: {0}", "需求等級: {0}"),
                    ("Duration: {0} sec", "持續時間: {0}秒"),
                    ("Duration: {0} min", "持續時間: {0}分"),
                ],
                &[
                    ("Cannot be traded", "不可交易"),
                    ("Cannot be dropped", "不可丟棄"),
                    ("Cannot be stored", "不可存倉"),
                    ("Movement Speed", "移動速度"),
                    ("Attack Power", "攻擊力"),
                    ("Defense Power", "防禦力"),
                    ("Quest Item", "任務道具"),
                    ("Increases", "增加"),
                    ("Decreases", "減少"),
                    ("Restores", "恢復"),
                    ("Permanent", "永久"),
                    ("Teleport", "傳送"),
                    ("Accuracy", "命中"),
                    ("Critical", "爆擊"),
                    ("Defense", "防禦"),
                    ("Launcher", "火箭筒"),
                    ("Upgrade", "強化"),
                    ("Gloves", "手套"),
                    ("Helmet", "頭盔"),
                    ("Shield", "盾牌"),
                    ("Weapon", "武器"),
                    ("Potion", "藥水"),
                    ("Attack", "攻擊"),
                    ("Damage", "傷害"),
                    ("Amulet", "護身符"),
                    ("Dodge", "迴避"),
                    ("Armor", "防具"),
                    ("Boots", "鞋子"),
                    ("Sword", "劍"),
                    ("Staff", "法杖"),
                    ("Spear", "長矛"),
                    ("Ring", "戒指"),
                    ("Axe", "斧"),
                    ("Bow", "弓"),
                ],
            ),
            "ko-kr" => (
                &[
                    ("Increases Attack by {0}%", "공격력 {0}% 증가"),
                    ("Increases Defense by {0}%", "방어력 {0}% 증가"),
                    ("Increases Max HP by {0}%", "최대 HP {0}% 증가"),
                    ("Increases Max FP by {0}%", "최대 FP {0}% 증가"),
                    ("Increases Max SP by {0}%", "최대 SP {0}% 증가"),
                    ("Increases Accuracy by {0}", "명중률 {0} 증가"),
                    ("Increases Dodge by {0}", "회피율 {0} 증가"),
                    ("Attack +{0}%", "공격력 +{0}%"),
                    ("Defense +{0}%", "방어력 +{0}%"),
                    ("Required Level: {0}", "필요 레벨: {0}"),
                    ("Duration: {0} sec", "지속 시간: {0}초"),
                    ("Duration: {0} min", "지속 시간: {0}분"),
                ],
                &[
                    ("Cannot be traded", "거래 불가"),
                    ("Cannot be dropped", "버리기 불가"),
                    ("Cannot be stored", "창고 보관 불가"),
                    ("Movement Speed", "이동 속도"),
                    ("Attack Power", "공격력"),
                    ("Defense Power", "방어력"),
                    ("Quest Item", "퀘스트 아이템"),
                    ("Increases", "증가"),
                    ("Decreases", "감소"),
                    ("Restores", "회복"),
                    ("Permanent", "영구"),
                    ("Teleport", "텔레포트"),
                    ("Accuracy", "명중"),
                    ("Critical", "치명타"),
                    ("Defense", "방어"),
                    ("Launcher", "런처"),
                    ("Upgrade", "업그레이드"),
                    ("Gloves", "장갑"),
                    ("Helmet", "투구"),
                    ("Shield", "방패"),
                    ("Weapon", "무기"),
                    ("Potion", "포션"),
                    ("Attack", "공격"),
                    ("Damage", "데미지"),
                    ("Amulet", "아뮬렛"),
                    ("Dodge", "회피"),
                    ("Armor", "방어구"),
                    ("Boots", "신발"),
                    ("Sword", "검"),
                    ("Staff", "스태프"),
                    ("Spear", "스피어"),
                    ("Ring", "반지"),
                    ("Axe", "도끼"),
                    ("Bow", "보우"),
                ],
            ),
            _ => (&[], &[]),
        };
        t.patterns = pats
            .iter()
            .map(|(a, b)| ((*a).to_string(), (*b).to_string()))
            .collect();
        t.glossary = gloss
            .iter()
            .map(|(a, b)| ((*a).to_string(), (*b).to_string()))
            .collect();
        t
    }

    pub fn load_rules_tsv(&mut self, path: &Path) -> Result<(), String> {
        let text = fs::read_to_string(path)
            .map_err(|e| format!("can't read rules {}: {e}", path.display()))?;
        for line in text.lines() {
            if line.trim().is_empty() || line.starts_with('#') {
                continue;
            }
            let parts: Vec<&str> = line.split('\t').collect();
            if parts.len() < 2 {
                continue;
            }
            let kind = parts[0].trim();
            let src = unescape_tsv(parts[1]);
            let dst = parts.get(2).map(|s| unescape_tsv(s)).unwrap_or_default();
            match kind.to_ascii_uppercase().as_str() {
                "PATTERN" if !src.is_empty() && !dst.is_empty() => {
                    self.patterns.push((src, dst));
                }
                "GLOSSARY" if !src.is_empty() && !dst.is_empty() => {
                    self.glossary.push((src, dst));
                }
                "PROTECTED" if !src.is_empty() && !self.protected_terms.iter().any(|p| p == &src) => {
                    self.protected_terms.push(src);
                }
                _ => {}
            }
        }
        Ok(())
    }

    pub fn save_rules_tsv(&self, path: &Path) -> Result<(), String> {
        guard_protected_datatable_write(path)?;
        let mut out = String::from("# KIND\tSOURCE\tTARGET\n");
        for p in &self.protected_terms {
            out.push_str(&format!("PROTECTED\t{}\t\n", escape_tsv(p)));
        }
        for (s, d) in &self.patterns {
            out.push_str(&format!("PATTERN\t{}\t{}\n", escape_tsv(s), escape_tsv(d)));
        }
        for (s, d) in &self.glossary {
            out.push_str(&format!("GLOSSARY\t{}\t{}\n", escape_tsv(s), escape_tsv(d)));
        }
        fs::write(path, out.as_bytes())
            .map_err(|e| format!("can't write rules {}: {e}", path.display()))
    }

    /// Runs the 3-layer deterministic offline translation pipeline with tag &
    /// placeholder shielding. Returns `None` if no rule/TM matched or text is unchanged.
    pub fn translate(&self, source: &str) -> Option<TranslationHit> {
        if source.trim().is_empty() {
            return None;
        }

        // Layer 1 (raw): exact TM match
        if let Some(hit) = self.tm.get(source) {
            if hit != source {
                return Some(TranslationHit {
                    translated: hit.to_string(),
                    layer: TranslationLayer::ExactTm,
                });
            }
        }

        let (shielded, tokens) = shield_tokens(source);

        // Layer 1 (shielded): exact TM match on shielded form
        if shielded != source {
            if let Some(hit) = self.tm.get(&shielded) {
                let restored = unshield_tokens(hit, &tokens);
                if restored != source {
                    return Some(TranslationHit {
                        translated: restored,
                        layer: TranslationLayer::ExactTm,
                    });
                }
            }
        }

        // Layer 2: numeric stat pattern matcher
        if let Some(matched) = self.match_stat_pattern(&shielded) {
            let restored = unshield_tokens(&matched, &tokens);
            if restored != source {
                return Some(TranslationHit {
                    translated: restored,
                    layer: TranslationLayer::StatPattern,
                });
            }
        }

        // Layer 3: compositional RF glossary with protected-term masking
        if !self.glossary.is_empty() {
            let translated_body = self.apply_glossary(&shielded);
            let restored = unshield_tokens(&translated_body, &tokens);
            if restored != source {
                return Some(TranslationHit {
                    translated: restored,
                    layer: TranslationLayer::Glossary,
                });
            }
        }

        None
    }

    fn match_stat_pattern(&self, shielded: &str) -> Option<String> {
        if self.patterns.is_empty() {
            return None;
        }
        let (normalized, nums) = extract_numbers(shielded);
        if nums.is_empty() {
            return None;
        }
        for (pat, tmpl) in &self.patterns {
            if pat.eq_ignore_ascii_case(&normalized) {
                let mut out = tmpl.clone();
                for (i, num) in nums.iter().enumerate() {
                    out = out.replace(&format!("{{{i}}}"), num);
                }
                return Some(out);
            }
        }
        None
    }

    fn apply_glossary(&self, shielded: &str) -> String {
        // Mask protected terms longest-first on word boundaries
        let mut protected_sorted = self.protected_terms.clone();
        protected_sorted.sort_by_key(|b| std::cmp::Reverse(b.len()));

        let mut masked_text = shielded.to_string();
        let mut prot_values: Vec<String> = Vec::new();
        for term in &protected_sorted {
            if term.is_empty() {
                continue;
            }
            masked_text = replace_word_boundary_ci(&masked_text, term, |matched| {
                let id = prot_values.len();
                prot_values.push(matched.to_string());
                format!("\u{E100}{id}\u{E101}")
            });
        }

        // Apply glossary longest-first on word boundaries
        let mut gloss_sorted = self.glossary.clone();
        gloss_sorted.sort_by_key(|b| std::cmp::Reverse(b.0.len()));

        let mut work = masked_text;
        for (src, dst) in &gloss_sorted {
            if src.is_empty() {
                continue;
            }
            work = replace_word_boundary_ci(&work, src, |_| dst.clone());
        }

        // Unmask protected terms
        for (id, val) in prot_values.iter().enumerate() {
            work = work.replace(&format!("\u{E100}{id}\u{E101}"), val);
        }
        work
    }
}

// ── Shielding, Numbers, Word Boundaries, Parity ─────────────────────────────

fn shield_tokens(s: &str) -> (String, Vec<String>) {
    let mut out = String::with_capacity(s.len());
    let mut tokens = Vec::new();
    let bytes = s.as_bytes();
    let mut i = 0;

    while i < bytes.len() {
        // Escaped literal brace `{{`
        if bytes[i] == b'{' && bytes.get(i + 1) == Some(&b'{') {
            let id = tokens.len();
            tokens.push("{{".to_string());
            out.push_str(&format!("\u{E000}{id}\u{E001}"));
            i += 2;
            continue;
        }
        // Rich color tag `{rrggbb...}`
        if bytes[i] == b'{' {
            if let Some(rel_end) = s[i..].find('}') {
                let end = i + rel_end + 1;
                let id = tokens.len();
                tokens.push(s[i..end].to_string());
                out.push_str(&format!("\u{E000}{id}\u{E001}"));
                i = end;
                continue;
            }
        }
        // C printf placeholder (`%d`, `%s`, `%.2f`, `%+d`, `%%`, etc.)
        if bytes[i] == b'%' {
            if let Some(end) = parse_printf_end(bytes, i) {
                let id = tokens.len();
                tokens.push(s[i..end].to_string());
                out.push_str(&format!("\u{E000}{id}\u{E001}"));
                i = end;
                continue;
            }
        }
        // Newlines (`\r\n` or `\n`)
        if bytes[i] == b'\r' && bytes.get(i + 1) == Some(&b'\n') {
            let id = tokens.len();
            tokens.push("\r\n".to_string());
            out.push_str(&format!("\u{E000}{id}\u{E001}"));
            i += 2;
            continue;
        }
        if bytes[i] == b'\n' {
            let id = tokens.len();
            tokens.push("\n".to_string());
            out.push_str(&format!("\u{E000}{id}\u{E001}"));
            i += 1;
            continue;
        }
        let ch = s[i..].chars().next().unwrap();
        out.push(ch);
        i += ch.len_utf8();
    }

    (out, tokens)
}

fn unshield_tokens(s: &str, tokens: &[String]) -> String {
    let mut out = s.to_string();
    for (id, tok) in tokens.iter().enumerate() {
        out = out.replace(&format!("\u{E000}{id}\u{E001}"), tok);
    }
    out
}

fn parse_printf_end(bytes: &[u8], start: usize) -> Option<usize> {
    let mut j = start + 1;
    if j >= bytes.len() {
        return None;
    }
    if bytes[j] == b'%' {
        return Some(j + 1);
    }
    while j < bytes.len() && matches!(bytes[j], b'+' | b'-' | b'#' | b'0' | b' ') {
        j += 1;
    }
    while j < bytes.len() && bytes[j].is_ascii_digit() {
        j += 1;
    }
    if j < bytes.len() && bytes[j] == b'.' {
        j += 1;
        while j < bytes.len() && bytes[j].is_ascii_digit() {
            j += 1;
        }
    }
    if j < bytes.len()
        && matches!(
            bytes[j],
            b'd' | b'i' | b'u' | b'o' | b'x' | b'X' | b'f' | b'F' | b'e' | b'E' | b'g' | b'G' | b'c' | b's' | b'p'
        )
    {
        Some(j + 1)
    } else {
        None
    }
}

fn extract_numbers(s: &str) -> (String, Vec<String>) {
    let mut out = String::with_capacity(s.len());
    let mut nums = Vec::new();
    let bytes = s.as_bytes();
    let mut i = 0;

    while i < bytes.len() {
        // Skip sentinel blocks `\u{E000}...\u{E001}` so sentinel IDs are not treated as numbers
        if s[i..].starts_with('\u{E000}') {
            if let Some(rel) = s[i..].find('\u{E001}') {
                let end = i + rel + '\u{E001}'.len_utf8();
                out.push_str(&s[i..end]);
                i = end;
                continue;
            }
        }
        let is_sign_num = matches!(bytes[i], b'+' | b'-')
            && bytes.get(i + 1).is_some_and(u8::is_ascii_digit);
        if bytes[i].is_ascii_digit() || is_sign_num {
            let start = i;
            if is_sign_num {
                i += 1;
            }
            while i < bytes.len() && bytes[i].is_ascii_digit() {
                i += 1;
            }
            if i < bytes.len() && bytes[i] == b'.' && bytes.get(i + 1).is_some_and(u8::is_ascii_digit) {
                i += 1;
                while i < bytes.len() && bytes[i].is_ascii_digit() {
                    i += 1;
                }
            }
            let id = nums.len();
            nums.push(s[start..i].to_string());
            out.push_str(&format!("{{{id}}}"));
            continue;
        }
        let ch = s[i..].chars().next().unwrap();
        out.push(ch);
        i += ch.len_utf8();
    }

    (out, nums)
}

fn replace_word_boundary_ci<F>(haystack: &str, needle: &str, mut replacer: F) -> String
where
    F: FnMut(&str) -> String,
{
    if needle.is_empty() || haystack.len() < needle.len() {
        return haystack.to_string();
    }
    let lower_hay = haystack.to_lowercase();
    let lower_ndl = needle.to_lowercase();
    if lower_hay.len() != haystack.len() || lower_ndl.len() != needle.len() {
        // Fall back to exact ASCII-safe boundary scan when byte lengths differ under lowercasing
        return replace_word_boundary_ascii_ci(haystack, needle, replacer);
    }

    let mut out = String::with_capacity(haystack.len());
    let mut pos = 0;
    while let Some(rel) = lower_hay[pos..].find(&lower_ndl) {
        let start = pos + rel;
        let end = start + needle.len();
        let left_ok = start == 0 || !is_word_char(haystack[..start].chars().next_back().unwrap());
        let right_ok = end == haystack.len() || !is_word_char(haystack[end..].chars().next().unwrap());
        if left_ok && right_ok {
            out.push_str(&haystack[pos..start]);
            out.push_str(&replacer(&haystack[start..end]));
            pos = end;
        } else {
            let step = haystack[start..].chars().next().map_or(1, char::len_utf8);
            out.push_str(&haystack[pos..start + step]);
            pos = start + step;
        }
    }
    out.push_str(&haystack[pos..]);
    out
}

fn replace_word_boundary_ascii_ci<F>(haystack: &str, needle: &str, mut replacer: F) -> String
where
    F: FnMut(&str) -> String,
{
    let mut out = String::with_capacity(haystack.len());
    let mut pos = 0;
    let nlen = needle.len();
    while pos + nlen <= haystack.len() {
        if haystack.is_char_boundary(pos)
            && haystack.is_char_boundary(pos + nlen)
            && haystack[pos..pos + nlen].eq_ignore_ascii_case(needle)
        {
            let left_ok = pos == 0 || !is_word_char(haystack[..pos].chars().next_back().unwrap());
            let right_ok = pos + nlen == haystack.len()
                || !is_word_char(haystack[pos + nlen..].chars().next().unwrap());
            if left_ok && right_ok {
                out.push_str(&replacer(&haystack[pos..pos + nlen]));
                pos += nlen;
                continue;
            }
        }
        let ch = haystack[pos..].chars().next().unwrap();
        out.push(ch);
        pos += ch.len_utf8();
    }
    out.push_str(&haystack[pos..]);
    out
}

fn is_word_char(ch: char) -> bool {
    ch.is_alphanumeric() || ch == '_' || (('\u{E000}'..='\u{E1FF}').contains(&ch))
}

fn extract_tag_and_placeholder_list(s: &str) -> Vec<String> {
    let (_, tokens) = shield_tokens(s);
    tokens
        .into_iter()
        .filter(|t| t != "\r\n" && t != "\n")
        .collect()
}

// ── Preview & Apply ─────────────────────────────────────────────────────────

#[derive(Debug, Clone)]
pub struct PreviewEntry {
    pub file_name: String,
    pub table_idx: usize,
    pub table_name: String,
    pub row: usize,
    pub col: usize,
    pub col_name: String,
    pub max_bytes: usize,
    pub source: String,
    pub current_target: String,
    pub proposed_target: String,
    pub layer: TranslationLayer,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Default)]
pub struct LocalizationPreview {
    pub src_locale: String,
    pub dst_locale: String,
    pub entries: Vec<PreviewEntry>,
    pub valid_count: usize,
    pub error_count: usize,
}

#[derive(Debug, Clone, Default)]
pub struct LocalizationApplyResult {
    pub files_saved: usize,
    pub cells_applied: usize,
    pub cells_skipped: usize,
    pub saved_paths: Vec<PathBuf>,
}

pub fn validate_candidate(
    source: &str,
    proposed: &str,
    dst_encoding: TextEncoding,
    max_bytes: usize,
    is_rich: bool,
) -> Option<String> {
    let encoded = match encode_str(dst_encoding, proposed) {
        Ok(b) => b,
        Err(e) => return Some(e),
    };
    if encoded.len() > max_bytes {
        return Some(format!(
            "too long: {} bytes in {}, {} max",
            encoded.len(),
            dst_encoding.codepage_label(),
            max_bytes
        ));
    }
    let src_tags = extract_tag_and_placeholder_list(source);
    let dst_tags = extract_tag_and_placeholder_list(proposed);
    if src_tags != dst_tags {
        return Some(format!(
            "tag/placeholder mismatch: expected {:?}, got {:?}",
            src_tags, dst_tags
        ));
    }
    if is_rich {
        if let Err(e) = rich::from_markup_with_encoding(&encoded, rich::Style { flag: 0 }, dst_encoding) {
            return Some(format!("invalid rich markup: {e}"));
        }
    }
    None
}

pub fn preview_auto_translate(
    ws: &mut ParserWorkspace,
    src_locale: &str,
    dst_locale: &str,
    dst_encoding: TextEncoding,
    translator: &OfflineTranslator,
) -> Result<LocalizationPreview, String> {
    let client_dir = ws
        .client_dir()
        .ok_or_else(|| "no Client/DataTable directory in workspace".to_string())?;
    let src_dir = client_dir.join(src_locale);
    let dst_dir = client_dir.join(dst_locale);
    if !src_dir.is_dir() {
        return Err(format!("source locale folder not found: {}", src_dir.display()));
    }
    if !dst_dir.is_dir() {
        return Err(format!("destination locale folder not found: {}", dst_dir.display()));
    }

    let src_encoding = encoding_for_locale(src_locale);
    let src_files = collect_localizable_edfs(&src_dir)?;
    let dst_files = collect_localizable_edfs(&dst_dir)?;

    let mut preview = LocalizationPreview {
        src_locale: src_locale.to_string(),
        dst_locale: dst_locale.to_string(),
        ..Default::default()
    };

    for (lower_name, src_path) in src_files {
        let Some(dst_path) = dst_files.get(&lower_name) else {
            continue;
        };
        let file_name = dst_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or(&lower_name)
            .to_string();

        let mut src_doc = Document::open(&src_path, &ws.reg)?;
        src_doc.set_encoding(src_encoding);
        let mut dst_doc = Document::open(dst_path, &ws.reg)?;
        dst_doc.set_encoding(dst_encoding);

        let mut s_buf = String::new();
        let mut d_buf = String::new();

        for (ti, st) in src_doc.tables.iter().enumerate() {
            let Some((dti, dt)) = dst_doc
                .tables
                .iter()
                .enumerate()
                .find(|(_, t)| t.key == st.key && t.name.eq_ignore_ascii_case(&st.name))
                .or_else(|| dst_doc.tables.get(ti).map(|t| (ti, t)))
            else {
                continue;
            };
            let rows = st.count().min(dt.count());
            for (ci, scol) in st.cols.iter().enumerate() {
                if !is_translatable_col(scol) {
                    continue;
                }
                let Some(dci) = dt
                    .cols
                    .iter()
                    .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
                    .or_else(|| (st.cols.len() == dt.cols.len()).then_some(ci))
                else {
                    continue;
                };
                let dcol = &dt.cols[dci];
                if !is_translatable_col(dcol) {
                    continue;
                }
                let max_bytes = max_bytes_for_col(dcol);
                let is_rich = dcol.ty.label == "rich";

                for r in 0..rows {
                    s_buf.clear();
                    d_buf.clear();
                    st.cell_text(r, ci, &mut s_buf);
                    dt.cell_text(r, dci, &mut d_buf);
                    if s_buf.trim().is_empty() {
                        continue;
                    }
                    let Some(hit) = translator.translate(&s_buf) else {
                        continue;
                    };
                    if hit.translated == d_buf {
                        continue;
                    }
                    let err = validate_candidate(
                        &s_buf,
                        &hit.translated,
                        dst_encoding,
                        max_bytes,
                        is_rich,
                    );
                    if err.is_some() {
                        preview.error_count += 1;
                    } else {
                        preview.valid_count += 1;
                    }
                    preview.entries.push(PreviewEntry {
                        file_name: file_name.clone(),
                        table_idx: dti,
                        table_name: dt.name.clone(),
                        row: r,
                        col: dci,
                        col_name: dcol.name.clone(),
                        max_bytes,
                        source: s_buf.clone(),
                        current_target: d_buf.clone(),
                        proposed_target: hit.translated,
                        layer: hit.layer,
                        error: err,
                    });
                }
            }
        }
    }

    Ok(preview)
}

pub fn apply_localization_preview(
    ws: &mut ParserWorkspace,
    dst_locale: &str,
    dst_encoding: TextEncoding,
    preview: &LocalizationPreview,
    skip_errors: bool,
) -> Result<LocalizationApplyResult, String> {
    if !skip_errors {
        if let Some(first_err) = preview.entries.iter().find(|e| e.error.is_some()) {
            return Err(format!(
                "{} [{} row {} {}]: {}",
                first_err.file_name,
                first_err.table_name,
                first_err.row,
                first_err.col_name,
                first_err.error.as_deref().unwrap_or("validation error")
            ));
        }
    }

    let client_dir = ws
        .client_dir()
        .ok_or_else(|| "no Client/DataTable directory in workspace".to_string())?;
    guard_protected_datatable_write(&client_dir)?;
    let dst_dir = client_dir.join(dst_locale);

    let mut by_file: BTreeMap<String, Vec<&PreviewEntry>> = BTreeMap::new();
    let mut skipped = 0usize;
    for entry in &preview.entries {
        if entry.error.is_some() {
            skipped += 1;
            continue;
        }
        by_file.entry(entry.file_name.clone()).or_default().push(entry);
    }

    let mut result = LocalizationApplyResult {
        cells_skipped: skipped,
        ..Default::default()
    };

    for (file_name, entries) in by_file {
        let path = dst_dir.join(&file_name);
        let mut doc = Document::open(&path, &ws.reg)?;
        doc.set_encoding(dst_encoding);
        doc.begin_batch("Apply Localization");
        let mut applied_in_file = 0usize;
        for e in entries {
            if doc.set_cell(e.table_idx, e.row, e.col, &e.proposed_target)? {
                applied_in_file += 1;
            }
        }
        doc.end_batch();

        if applied_in_file > 0 {
            let saved = doc.save(None, true)?;
            let np = norm_path(&saved);
            if ws.docs.contains_key(&np) {
                let mut reloaded = Document::open(&saved, &ws.reg)?;
                reloaded.set_encoding(dst_encoding);
                ws.docs.insert(np, reloaded);
            }
            result.files_saved += 1;
            result.cells_applied += applied_in_file;
            result.saved_paths.push(saved);
        }
    }

    Ok(result)
}

fn max_bytes_for_col(col: &crate::doc::Column) -> usize {
    match col.ty.kind {
        Kind::Str => col.ty.size.saturating_sub(1),
        Kind::Text => MAX_TEXT_BYTES,
        _ => col.ty.size,
    }
}

// ── Deduplicated Offline Translation Pack (.xlsx & .tsv) ────────────────────

#[derive(Debug, Clone, Default)]
pub struct PackExportReport {
    pub unique_rows: usize,
    pub total_occurrences: usize,
    pub out_path: PathBuf,
}

#[derive(Debug, Clone)]
struct PackRow {
    hash: String,
    sample_file: String,
    sample_table: String,
    occurrences: usize,
    max_bytes: usize,
    source: String,
    target: String,
    status: String,
}

pub fn export_translation_pack(
    ws: &mut ParserWorkspace,
    src_locale: &str,
    dst_locale: &str,
    out_path: &Path,
    missing_only: bool,
) -> Result<PackExportReport, String> {
    guard_protected_datatable_write(out_path)?;
    let client_dir = ws
        .client_dir()
        .ok_or_else(|| "no Client/DataTable directory in workspace".to_string())?;
    let src_dir = client_dir.join(src_locale);
    let dst_dir = client_dir.join(dst_locale);
    if !src_dir.is_dir() {
        return Err(format!("source locale folder not found: {}", src_dir.display()));
    }
    if !dst_dir.is_dir() {
        return Err(format!("destination locale folder not found: {}", dst_dir.display()));
    }

    let src_encoding = encoding_for_locale(src_locale);
    let dst_encoding = encoding_for_locale(dst_locale);
    let src_files = collect_localizable_edfs(&src_dir)?;
    let dst_files = collect_localizable_edfs(&dst_dir)?;

    let mut by_source: HashMap<String, usize> = HashMap::new();
    let mut rows: Vec<PackRow> = Vec::new();
    let mut total_occurrences = 0usize;

    for (lower_name, src_path) in src_files {
        let Some(dst_path) = dst_files.get(&lower_name) else {
            continue;
        };
        let file_name = dst_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or(&lower_name)
            .to_string();

        let mut src_doc = Document::open(&src_path, &ws.reg)?;
        src_doc.set_encoding(src_encoding);
        let mut dst_doc = Document::open(dst_path, &ws.reg)?;
        dst_doc.set_encoding(dst_encoding);

        let mut s_buf = String::new();
        let mut d_buf = String::new();

        for (ti, st) in src_doc.tables.iter().enumerate() {
            let Some(dt) = dst_doc
                .tables
                .iter()
                .find(|t| t.key == st.key && t.name.eq_ignore_ascii_case(&st.name))
                .or_else(|| dst_doc.tables.get(ti))
            else {
                continue;
            };
            let n_rows = st.count().min(dt.count());
            for (ci, scol) in st.cols.iter().enumerate() {
                if !is_translatable_col(scol) {
                    continue;
                }
                let Some(dci) = dt
                    .cols
                    .iter()
                    .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
                    .or_else(|| (st.cols.len() == dt.cols.len()).then_some(ci))
                else {
                    continue;
                };
                let dcol = &dt.cols[dci];
                if !is_translatable_col(dcol) {
                    continue;
                }
                let max_bytes = max_bytes_for_col(dcol);

                for r in 0..n_rows {
                    s_buf.clear();
                    d_buf.clear();
                    st.cell_text(r, ci, &mut s_buf);
                    dt.cell_text(r, dci, &mut d_buf);
                    if s_buf.trim().is_empty() {
                        continue;
                    }
                    let is_missing = d_buf.trim().is_empty() || d_buf == s_buf;
                    if missing_only && !is_missing {
                        continue;
                    }
                    total_occurrences += 1;
                    if let Some(&idx) = by_source.get(&s_buf) {
                        rows[idx].occurrences += 1;
                        rows[idx].max_bytes = rows[idx].max_bytes.min(max_bytes);
                    } else {
                        let idx = rows.len();
                        let target = if is_missing { String::new() } else { d_buf.clone() };
                        let status = if is_missing { "Missing" } else { "Translated" }.to_string();
                        by_source.insert(s_buf.clone(), idx);
                        rows.push(PackRow {
                            hash: fnv1a_hex(&s_buf),
                            sample_file: file_name.clone(),
                            sample_table: dt.name.clone(),
                            occurrences: 1,
                            max_bytes,
                            source: s_buf.clone(),
                            target,
                            status,
                        });
                    }
                }
            }
        }
    }

    if out_path
        .extension()
        .is_some_and(|e| e.eq_ignore_ascii_case("xlsx"))
    {
        write_pack_xlsx(out_path, &rows)?;
    } else {
        write_pack_tsv(out_path, &rows)?;
    }

    Ok(PackExportReport {
        unique_rows: rows.len(),
        total_occurrences,
        out_path: out_path.to_path_buf(),
    })
}

fn write_pack_xlsx(path: &Path, rows: &[PackRow]) -> Result<(), String> {
    let mut wb = Workbook::new();
    let text_fmt = Format::new().set_num_format("@");
    let head_fmt = Format::new()
        .set_num_format("@")
        .set_bold()
        .set_background_color("#EDEAFF")
        .set_border_bottom(FormatBorder::Thin)
        .set_align(FormatAlign::Left);

    let ws = wb.add_worksheet();
    ws.set_name("TranslationPack").map_err(|e| e.to_string())?;
    let headers = [
        "Hash",
        "SampleFile",
        "SampleTable",
        "Occurrences",
        "MaxBytes",
        "Source",
        "Target",
        "Status",
    ];
    for (c, h) in headers.iter().enumerate() {
        let c = c as u16;
        ws.set_column_format(c, &text_fmt).map_err(|e| e.to_string())?;
        ws.write_string_with_format(0, c, *h, &head_fmt)
            .map_err(|e| e.to_string())?;
    }
    for (i, r) in rows.iter().enumerate() {
        let row_idx = (i + 1) as u32;
        ws.write_string(row_idx, 0, &r.hash).map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 1, &r.sample_file).map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 2, &r.sample_table).map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 3, r.occurrences.to_string())
            .map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 4, r.max_bytes.to_string())
            .map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 5, &r.source).map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 6, &r.target).map_err(|e| e.to_string())?;
        ws.write_string(row_idx, 7, &r.status).map_err(|e| e.to_string())?;
    }
    ws.set_freeze_panes(1, 0).map_err(|e| e.to_string())?;
    wb.save(path)
        .map_err(|e| format!("can't write {}: {e}", path.display()))
}

fn write_pack_tsv(path: &Path, rows: &[PackRow]) -> Result<(), String> {
    let mut out = String::from("Hash\tSampleFile\tSampleTable\tOccurrences\tMaxBytes\tSource\tTarget\tStatus\n");
    for r in rows {
        out.push_str(&format!(
            "{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
            r.hash,
            escape_tsv(&r.sample_file),
            escape_tsv(&r.sample_table),
            r.occurrences,
            r.max_bytes,
            escape_tsv(&r.source),
            escape_tsv(&r.target),
            escape_tsv(&r.status),
        ));
    }
    fs::write(path, out.as_bytes()).map_err(|e| format!("can't write {}: {e}", path.display()))
}

pub fn preview_import_translation_pack(
    ws: &mut ParserWorkspace,
    src_locale: &str,
    dst_locale: &str,
    dst_encoding: TextEncoding,
    in_path: &Path,
) -> Result<LocalizationPreview, String> {
    let mut translator = OfflineTranslator::new();
    let pairs = if in_path
        .extension()
        .is_some_and(|e| e.eq_ignore_ascii_case("xlsx"))
    {
        read_pack_xlsx(in_path)?
    } else {
        read_pack_tsv(in_path)?
    };
    for (src, dst) in pairs {
        if !src.trim().is_empty() && !dst.trim().is_empty() && src != dst {
            translator.tm.insert(src, dst);
        }
    }

    let mut preview = preview_auto_translate(ws, src_locale, dst_locale, dst_encoding, &translator)?;
    for e in &mut preview.entries {
        e.layer = TranslationLayer::PackImport;
    }
    Ok(preview)
}

fn read_pack_xlsx(path: &Path) -> Result<Vec<(String, String)>, String> {
    let mut wb = open_workbook_auto(path)
        .map_err(|e| format!("can't open {}: {e}", path.display()))?;
    let sheet = wb
        .sheet_names()
        .first()
        .cloned()
        .ok_or_else(|| "workbook has no sheets".to_string())?;
    let range = wb
        .worksheet_range(&sheet)
        .map_err(|e| format!("sheet '{sheet}': {e}"))?;
    let rows: Vec<&[Data]> = range.rows().collect();
    if rows.is_empty() {
        return Ok(Vec::new());
    }
    let header = rows[0];
    let src_col = find_header_col(header, "Source").unwrap_or(5);
    let dst_col = find_header_col(header, "Target").unwrap_or(6);

    let mut out = Vec::new();
    for row in rows.iter().skip(1) {
        let src = cell_to_string(row.get(src_col));
        let dst = cell_to_string(row.get(dst_col));
        if !src.is_empty() && !dst.is_empty() {
            out.push((src, dst));
        }
    }
    Ok(out)
}

fn read_pack_tsv(path: &Path) -> Result<Vec<(String, String)>, String> {
    let text = fs::read_to_string(path)
        .map_err(|e| format!("can't read {}: {e}", path.display()))?;
    let mut lines = text.lines();
    let Some(header_line) = lines.next() else {
        return Ok(Vec::new());
    };
    let headers: Vec<&str> = header_line.split('\t').collect();
    let src_col = headers
        .iter()
        .position(|h| h.trim().eq_ignore_ascii_case("Source"))
        .unwrap_or(5);
    let dst_col = headers
        .iter()
        .position(|h| h.trim().eq_ignore_ascii_case("Target"))
        .unwrap_or(6);

    let mut out = Vec::new();
    for line in lines {
        if line.trim().is_empty() {
            continue;
        }
        let cols: Vec<&str> = line.split('\t').collect();
        let src = cols.get(src_col).map(|s| unescape_tsv(s)).unwrap_or_default();
        let dst = cols.get(dst_col).map(|s| unescape_tsv(s)).unwrap_or_default();
        if !src.is_empty() && !dst.is_empty() {
            out.push((src, dst));
        }
    }
    Ok(out)
}

fn find_header_col(row: &[Data], name: &str) -> Option<usize> {
    row.iter()
        .position(|d| cell_to_string(Some(d)).trim().eq_ignore_ascii_case(name))
}

fn cell_to_string(cell: Option<&Data>) -> String {
    match cell {
        Some(Data::String(s)) => s.clone(),
        Some(Data::Int(v)) => v.to_string(),
        Some(Data::Float(v)) => {
            if v.fract() == 0.0 {
                format!("{:.0}", v)
            } else {
                v.to_string()
            }
        }
        Some(Data::Bool(b)) => b.to_string(),
        _ => String::new(),
    }
}

fn fnv1a_hex(s: &str) -> String {
    let mut h: u64 = 0xcbf29ce484222325;
    for &b in s.as_bytes() {
        h ^= b as u64;
        h = h.wrapping_mul(0x100000001b3);
    }
    format!("{h:016x}")
}

fn escape_tsv(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '\t' => out.push_str("\\t"),
            '\r' => out.push_str("\\r"),
            '\n' => out.push_str("\\n"),
            c => out.push(c),
        }
    }
    out
}

fn unescape_tsv(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    let mut it = s.chars();
    while let Some(c) = it.next() {
        if c == '\\' {
            match it.next() {
                Some('\\') => out.push('\\'),
                Some('t') => out.push('\t'),
                Some('r') => out.push('\r'),
                Some('n') => out.push('\n'),
                Some(other) => {
                    out.push('\\');
                    out.push(other);
                }
                None => out.push('\\'),
            }
        } else {
            out.push(c);
        }
    }
    out
}

#[derive(Debug, Clone, Default)]
pub struct SanitizeReport {
    pub cells_fixed: usize,
    pub quotes_fixed: usize,
    pub commas_fixed: usize,
    pub remaining_non_ascii_rows: Vec<usize>,
}

/// Replaces CP949-decoded-as-CP1252 punctuation artifacts (`¡®`, `¡¯`, `¡°`, `¡±`, `£¬`, `¡¤`)
/// with clean ASCII equivalents.
pub fn sanitize_cp949_text(input: &str) -> (String, usize, usize) {
    let mut quotes_fixed = 0usize;
    let mut commas_fixed = 0usize;
    let mut s = input.to_string();

    for pat in ["¡®", "¡¯"] {
        let count = s.matches(pat).count();
        if count > 0 {
            quotes_fixed += count;
            s = s.replace(pat, "'");
        }
    }
    for pat in ["¡°", "¡±"] {
        let count = s.matches(pat).count();
        if count > 0 {
            quotes_fixed += count;
            s = s.replace(pat, "\"");
        }
    }
    if s.contains("£¬") {
        let mut out = String::with_capacity(s.len());
        let mut rest = s.as_str();
        while let Some(idx) = rest.find("£¬") {
            out.push_str(&rest[..idx]);
            out.push(',');
            let after = &rest[idx + "£¬".len()..];
            if !after.is_empty() && !after.starts_with(' ') && !after.starts_with('\n') && !after.starts_with('\r') {
                out.push(' ');
            }
            commas_fixed += 1;
            rest = after;
        }
        out.push_str(rest);
        s = out;
    }
    if s.contains("¡¤") {
        commas_fixed += s.matches("¡¤").count();
        s = s.replace("¡¤", " - ");
    }

    (s, quotes_fixed, commas_fixed)
}

pub fn sanitize_cp949_table(
    ws: &mut ParserWorkspace,
    doc_path: &Path,
    table_idx: usize,
) -> Result<SanitizeReport, String> {
    let doc = ws
        .docs
        .get_mut(doc_path)
        .ok_or_else(|| "document not open".to_string())?;
    if table_idx >= doc.tables.len() {
        return Err("no such table".into());
    }
    let row_count = doc.tables[table_idx].count();
    let col_count = doc.tables[table_idx].cols.len();
    let mut updates: Vec<(usize, usize, String)> = Vec::new();
    let mut report = SanitizeReport::default();
    let mut buf = String::new();

    for r in 0..row_count {
        let mut row_has_non_ascii = false;
        for c in 0..col_count {
            let ty = &doc.tables[table_idx].cols[c].ty;
            if !matches!(ty.kind, Kind::Str | Kind::Text)
                || matches!(ty.label.as_str(), "blob16" | "blob32")
            {
                continue;
            }
            buf.clear();
            doc.tables[table_idx].cell_text(r, c, &mut buf);
            let (cleaned, qf, cf) = sanitize_cp949_text(&buf);
            if cleaned != buf {
                report.cells_fixed += 1;
                report.quotes_fixed += qf;
                report.commas_fixed += cf;
                updates.push((r, c, cleaned.clone()));
                if cleaned.bytes().any(|b| b >= 0x80) {
                    row_has_non_ascii = true;
                }
            } else if buf.bytes().any(|b| b >= 0x80) {
                row_has_non_ascii = true;
            }
        }
        if row_has_non_ascii {
            report.remaining_non_ascii_rows.push(r);
        }
    }

    if !updates.is_empty() {
        doc.begin_batch("Fix CP949 Strings");
        for (r, c, val) in updates {
            let _ = doc.set_cell(table_idx, r, c, &val);
        }
        doc.end_batch();
    }

    Ok(report)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn guard_protected_datatable_write_blocks_live_rfo_datatable() {
        let live_win = Path::new(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable\en-ph");
        let live_unc = Path::new(r"\\?\D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable");
        let live_fwd = Path::new("RFO_AoP_415/Client/DataTable/ru-ru/NDMap.edf");
        let staging = Path::new(r"D:\Coding Zone\Synaptix_Project\SynaptixGuard\content\client\DataTable\en-ph");
        let studio = Path::new(r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output\Client\DataTable");

        assert!(guard_protected_datatable_write(live_win).is_err());
        assert!(guard_protected_datatable_write(live_unc).is_err());
        assert!(guard_protected_datatable_write(live_fwd).is_err());
        assert!(guard_protected_datatable_write(staging).is_ok());
        assert!(guard_protected_datatable_write(studio).is_ok());

        // clone_locale must refuse before touching the filesystem
        let err = clone_locale(live_win, "en-ph", "ru-ru", true).unwrap_err();
        assert!(err.contains("refused to write directly into protected live"));
    }
}
