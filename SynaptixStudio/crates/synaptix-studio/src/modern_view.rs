use crate::theme;
use eframe::egui::{
    self, Color32, ColorImage, CornerRadius, CursorIcon, FontId, Margin, Pos2, Rect, RichText,
    Sense, Stroke, TextureHandle, TextureOptions, Vec2,
};
use serde_json::Value;
use std::cmp::Ordering;
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::mpsc::{self, Receiver};
use synaptix_core::{AppSettings, WorkspacePaths};
use synaptix_data_schema::{
    CanonicalRow, DomainFolder, FieldMeta, GapReport, IdLedgerEntry, LegacyIndex, RecordId,
    SpriteAtlasMeta, TableMeta, TombstoneEntry, Visibility,
};
use synaptix_data_tool::{
    compile_workspace, default_known_gaps, discover_tables_recursive, import_legacy_directory,
    load_string_table, load_table_meta_from_path, load_table_rows, next_available_id, read_jsonl,
    save_table_meta, save_table_rows_sharded_in_domain, validate_workspace, write_jsonl_atomic,
    CompileOptions, CompileSummary, DiscoveredTable, ImportOptions, ImportSummary,
    ValidationReport, DEFAULT_MAX_SHARD_BYTES,
};

const ROW_H: f32 = 24.0;
const HEADER_H: f32 = 28.0;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ModernSurface {
    Tables,
    Atlas,
    Pipeline,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum PipelineTab {
    ValidationAndGaps,
    Compile,
    LegacyImport,
}

impl PipelineTab {
    const ALL: [PipelineTab; 3] = [
        PipelineTab::ValidationAndGaps,
        PipelineTab::Compile,
        PipelineTab::LegacyImport,
    ];

    fn label(self) -> &'static str {
        match self {
            Self::ValidationAndGaps => "Validation & Gaps",
            Self::Compile => "Compile (dist/)",
            Self::LegacyImport => "Legacy Import",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
enum TableCategory {
    Items,
    Strings,
    CombatSkills,
    CharactersMonsters,
    EconomyCombine,
    Other,
}

impl TableCategory {
    const ALL: [TableCategory; 6] = [
        TableCategory::Items,
        TableCategory::Strings,
        TableCategory::CombatSkills,
        TableCategory::CharactersMonsters,
        TableCategory::EconomyCombine,
        TableCategory::Other,
    ];

    fn label(self) -> &'static str {
        match self {
            Self::Items => "Items",
            Self::Strings => "Strings (*_str / ND*)",
            Self::CombatSkills => "Combat & Skills",
            Self::CharactersMonsters => "Characters & Monsters",
            Self::EconomyCombine => "Economy & Combine",
            Self::Other => "Other",
        }
    }

    fn classify(table_name: &str) -> Self {
        let lower = table_name.to_ascii_lowercase();
        if lower.ends_with("_str")
            || lower.contains("_str_")
            || lower.starts_with("nd")
            || lower.contains("message")
            || lower.contains("string")
            || lower.contains("hint")
            || lower.contains("uihelp")
        {
            return Self::Strings;
        }
        if lower.contains("combine")
            || lower.contains("store")
            || lower.contains("shop")
            || lower.contains("loot")
            || lower.contains("drop")
            || lower.contains("recipe")
            || lower.contains("craft")
            || lower.contains("orecutting")
            || lower.contains("upgrade")
            || lower.contains("exchange")
            || lower.contains("cash")
            || lower.contains("auction")
        {
            return Self::EconomyCombine;
        }
        if lower.contains("skill")
            || lower.contains("force")
            || lower.contains("class")
            || lower.contains("effect")
            || lower.contains("buff")
            || lower.contains("guardtower")
            || lower.contains("trap")
            || lower.contains("siege")
            || lower.contains("holy")
        {
            return Self::CombatSkills;
        }
        if lower.contains("character")
            || lower.contains("monster")
            || lower.contains("npc")
            || lower.contains("player")
            || lower.contains("animus")
            || lower.contains("unit")
            || lower.contains("exp")
            || lower.contains("race")
            || lower.contains("boss")
        {
            return Self::CharactersMonsters;
        }
        if lower.contains("item")
            || lower.contains("weapon")
            || lower.contains("armor")
            || lower.contains("shield")
            || lower.contains("amulet")
            || lower.contains("ring")
            || lower.contains("bullet")
            || lower.contains("potion")
            || lower.contains("bag")
            || lower.contains("boot")
            || lower.contains("gauntlet")
            || lower.contains("helmet")
            || lower.contains("cloak")
            || lower.contains("upper")
            || lower.contains("lower")
            || lower.contains("battery")
            || lower.contains("ore")
            || lower.contains("resource")
            || lower.contains("box")
            || lower.contains("coupon")
            || lower.contains("radar")
            || lower.contains("pager")
            || lower.contains("firecracker")
            || lower.contains("recovery")
            || lower.contains("mount")
            || lower.contains("booty")
        {
            return Self::Items;
        }
        Self::Other
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
enum ColumnKind {
    Id,
    Legacy,
    Code,
    Name,
    Field(String),
}

#[derive(Debug, Clone)]
struct GridColumn {
    label: String,
    kind: ColumnKind,
    width: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct SortSpec {
    col_idx: usize,
    ascending: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum AtlasFormatFilter {
    Png,
    Webp,
    All,
}

impl AtlasFormatFilter {
    const ALL: [AtlasFormatFilter; 3] = [
        AtlasFormatFilter::Png,
        AtlasFormatFilter::Webp,
        AtlasFormatFilter::All,
    ];

    fn label(self) -> &'static str {
        match self {
            Self::Png => "PNG",
            Self::Webp => "WebP",
            Self::All => "All",
        }
    }

    fn matches(self, path: &Path) -> bool {
        let ext = path
            .extension()
            .and_then(|e| e.to_str())
            .map(str::to_ascii_lowercase);
        match self {
            Self::Png => ext.as_deref() == Some("png"),
            Self::Webp => ext.as_deref() == Some("webp"),
            Self::All => matches!(ext.as_deref(), Some("png" | "webp")),
        }
    }
}

struct LoadedAtlas {
    name: String,
    image_path: PathBuf,
    meta: Option<SpriteAtlasMeta>,
    texture: TextureHandle,
    size: [usize; 2],
}

pub struct ModernStudioView {
    pipeline_tab: PipelineTab,
    data_dir: PathBuf,
    tables: BTreeMap<String, DiscoveredTable>,
    table_search: String,
    selected_table: Option<String>,
    table_meta: Option<TableMeta>,
    rows: Vec<CanonicalRow>,
    selected_row_idx: Option<usize>,
    row_search: String,
    inspector_search: String,
    inspector_open: bool,

    // Multi-column grid state (cached for 60 FPS on 76,000+ rows)
    grid_columns: Vec<GridColumn>,
    code_field_name: Option<String>,
    name_field_name: Option<String>,
    joined_names_by_id: BTreeMap<RecordId, String>,
    joined_descs_by_id: BTreeMap<RecordId, String>,
    joined_names_by_legacy: BTreeMap<u32, String>,
    joined_names_by_code: BTreeMap<String, String>,
    sort_spec: Option<SortSpec>,
    filtered_indices: Vec<usize>,
    filter_cache_dirty: bool,

    field_edit_buffers: BTreeMap<String, String>,
    new_field_name: String,
    new_field_value: String,
    dirty: bool,

    // Validation & Gaps
    validation_report: Option<ValidationReport>,
    gaps_report: GapReport,

    // Compile background job
    compile_rx: Option<Receiver<Result<CompileSummary, String>>>,
    compile_running: bool,
    last_compile: Option<CompileSummary>,
    last_compile_err: Option<String>,

    // Legacy Import (read-only) background job
    import_source_dir: String,
    import_version: String,
    import_rx: Option<Receiver<Result<ImportSummary, String>>>,
    import_running: bool,
    last_import_preview: Option<ImportSummary>,
    last_import_err: Option<String>,

    // PNG / WebP Atlas Preview
    atlas_dir: PathBuf,
    atlas_files: Vec<PathBuf>,
    atlas_search: String,
    atlas_format_filter: AtlasFormatFilter,
    selected_atlas_idx: Option<usize>,
    loaded_atlas: Option<LoadedAtlas>,
    show_atlas_overlay: bool,
    atlas_zoom: f32,
    atlas_selected_frame: Option<usize>,
}

impl ModernStudioView {
    pub fn new(settings: &AppSettings, paths: &WorkspacePaths) -> Self {
        let data_dir = settings
            .last_modern_data_dir
            .as_deref()
            .filter(|s| !s.trim().is_empty())
            .map(PathBuf::from)
            .unwrap_or_else(|| paths.modern_data_dir.clone());

        let atlas_dir = settings
            .last_modern_sprite_dir
            .as_deref()
            .filter(|s| !s.trim().is_empty())
            .map(PathBuf::from)
            .unwrap_or_else(|| data_dir.join("masters").join("sprites"));

        let mut view = Self {
            pipeline_tab: PipelineTab::ValidationAndGaps,
            data_dir,
            tables: BTreeMap::new(),
            table_search: String::new(),
            selected_table: None,
            table_meta: None,
            rows: Vec::new(),
            selected_row_idx: None,
            row_search: String::new(),
            inspector_search: String::new(),
            inspector_open: true,
            grid_columns: Vec::new(),
            code_field_name: None,
            name_field_name: None,
            joined_names_by_id: BTreeMap::new(),
            joined_descs_by_id: BTreeMap::new(),
            joined_names_by_legacy: BTreeMap::new(),
            joined_names_by_code: BTreeMap::new(),
            sort_spec: None,
            filtered_indices: Vec::new(),
            filter_cache_dirty: true,
            field_edit_buffers: BTreeMap::new(),
            new_field_name: String::new(),
            new_field_value: String::new(),
            dirty: false,
            validation_report: None,
            gaps_report: default_known_gaps(),
            compile_rx: None,
            compile_running: false,
            last_compile: None,
            last_compile_err: None,
            import_source_dir: String::new(),
            import_version: "4.15".to_string(),
            import_rx: None,
            import_running: false,
            last_import_preview: None,
            last_import_err: None,
            atlas_dir,
            atlas_files: Vec::new(),
            atlas_search: String::new(),
            atlas_format_filter: AtlasFormatFilter::Png,
            selected_atlas_idx: None,
            loaded_atlas: None,
            show_atlas_overlay: true,
            atlas_zoom: 1.0,
            atlas_selected_frame: None,
        };
        view.refresh_workspace();
        view
    }

    pub fn sync_paths(&mut self, settings: &AppSettings, paths: &WorkspacePaths) {
        let next_dir = settings
            .last_modern_data_dir
            .as_deref()
            .filter(|s| !s.trim().is_empty())
            .map(PathBuf::from)
            .unwrap_or_else(|| paths.modern_data_dir.clone());
        if next_dir != self.data_dir {
            self.data_dir = next_dir;
            self.atlas_dir = self.data_dir.join("masters").join("sprites");
            self.refresh_workspace();
        }
    }

    pub fn set_autotest_tab(&mut self, tab: &str) {
        self.pipeline_tab = match tab.trim().to_ascii_lowercase().as_str() {
            "compile" | "dist" => PipelineTab::Compile,
            "import" | "legacy" | "legacy_import" => PipelineTab::LegacyImport,
            _ => PipelineTab::ValidationAndGaps,
        };
    }

    pub fn refresh_workspace(&mut self) {
        let tables_dir = self.data_dir.join("tables");
        self.tables = discover_tables_recursive(&tables_dir).unwrap_or_default();
        self.load_gaps_report();
        self.refresh_atlas_files();

        if let Some(ref sel) = self.selected_table.clone() {
            if !self.tables.contains_key(sel) {
                self.selected_table = None;
                self.table_meta = None;
                self.rows.clear();
                self.grid_columns.clear();
                self.filtered_indices.clear();
                self.joined_names_by_id.clear();
                self.joined_descs_by_id.clear();
                self.joined_names_by_legacy.clear();
                self.joined_names_by_code.clear();
                self.selected_row_idx = None;
                self.field_edit_buffers.clear();
                self.dirty = false;
            }
        }
        if self.selected_table.is_none() {
            // Prefer selecting an item/weapon table first if present for immediate readability.
            let preferred = self
                .tables
                .keys()
                .find(|k| {
                    let l = k.to_ascii_lowercase();
                    l.contains("weapon") || l == "item" || l.starts_with("item_")
                })
                .or_else(|| self.tables.keys().next())
                .cloned();
            if let Some(first) = preferred {
                self.select_table(&first);
            }
        }
    }

    fn load_gaps_report(&mut self) {
        let path = self.data_dir.join("registry").join("gaps_report.json");
        if let Ok(raw) = fs::read_to_string(&path) {
            if let Ok(parsed) = serde_json::from_str::<GapReport>(&raw) {
                self.gaps_report = parsed;
                return;
            }
        }
        self.gaps_report = default_known_gaps();
    }

    fn select_table(&mut self, table_name: &str) {
        let Some(tbl) = self.tables.get(table_name).cloned() else {
            return;
        };
        if let Ok(rows) = load_table_rows(&tbl.shards) {
            self.rows = rows;
            self.table_meta =
                load_table_meta_from_path(&tbl.meta_path, table_name, tbl.domain.as_deref()).ok();
            self.selected_table = Some(table_name.to_string());
            self.selected_row_idx = if self.rows.is_empty() { None } else { Some(0) };
            self.sort_spec = None;
            self.dirty = false;
            self.rebuild_grid_columns(table_name);
            self.load_sibling_string_names(table_name);
            self.filter_cache_dirty = true;
            self.rebuild_filtered_indices();
            self.sync_row_edit_buffers();
        }
    }

    fn rebuild_grid_columns(&mut self, _table_name: &str) {
        let mut all_fields: BTreeSet<String> = BTreeSet::new();
        if let Some(ref meta) = self.table_meta {
            for k in meta.fields.keys() {
                all_fields.insert(k.clone());
            }
        }
        // Sample first 64 rows to pick up any fields not yet declared in TableMeta.
        for row in self.rows.iter().take(64) {
            for k in row.fields.keys() {
                all_fields.insert(k.clone());
            }
        }

        self.code_field_name = find_preferred_field(
            &all_fields,
            &["code", "m_strcode", "strcode", "itemcode", "item_code"],
        );
        self.name_field_name = find_preferred_field(
            &all_fields,
            &[
                "name",
                "m_strname",
                "strname",
                "display_name",
                "itemname",
                "eng_name",
                "m_strkorname",
            ],
        );

        let mut cols = vec![
            GridColumn {
                label: "ID".to_string(),
                kind: ColumnKind::Id,
                width: 72.0,
            },
            GridColumn {
                label: "Legacy".to_string(),
                kind: ColumnKind::Legacy,
                width: 64.0,
            },
            GridColumn {
                label: "Code".to_string(),
                kind: ColumnKind::Code,
                width: 112.0,
            },
            GridColumn {
                label: "Name".to_string(),
                kind: ColumnKind::Name,
                width: 196.0,
            },
        ];

        let mut remaining: Vec<String> = all_fields
            .into_iter()
            .filter(|f| {
                Some(f.as_str()) != self.code_field_name.as_deref()
                    && Some(f.as_str()) != self.name_field_name.as_deref()
            })
            .collect();

        remaining.sort_by(|a, b| {
            column_priority(a)
                .cmp(&column_priority(b))
                .then_with(|| a.to_ascii_lowercase().cmp(&b.to_ascii_lowercase()))
        });

        for fname in remaining {
            let w = estimate_column_width(&fname);
            cols.push(GridColumn {
                label: fname.clone(),
                kind: ColumnKind::Field(fname),
                width: w,
            });
        }

        self.grid_columns = cols;
    }

    /// Loads localized `strings/en-ph/<TableName>.jsonl` (`RecordId`-keyed) and falls back to
    /// sibling `*_str` tables for flat Phase 1 workspaces so rows always show readable names.
    fn load_sibling_string_names(&mut self, table_name: &str) {
        self.joined_names_by_id.clear();
        self.joined_descs_by_id.clear();
        self.joined_names_by_legacy.clear();
        self.joined_names_by_code.clear();

        // 1. ADR-0001 Phase 2: Load RecordId-keyed `strings/en-ph/<TableName>.jsonl`.
        let str_path = self
            .data_dir
            .join("strings")
            .join("en-ph")
            .join(format!("{table_name}.jsonl"));
        if str_path.is_file() {
            if let Ok(entries) = load_string_table(&str_path) {
                for entry in entries {
                    match entry.field_path.as_str() {
                        "name" => {
                            self.joined_names_by_id.insert(entry.id, entry.text);
                        }
                        "description" => {
                            self.joined_descs_by_id.insert(entry.id, entry.text);
                        }
                        _ => {}
                    }
                }
            }
        }

        // 2. Phase 1 fallback: sibling `<table_name>_str` in flat tables/.
        let lower = table_name.to_ascii_lowercase();
        if lower.ends_with("_str") || lower.starts_with("nd") {
            return;
        }
        let target_str_lower = format!("{lower}_str");
        let sibling_key = self
            .tables
            .keys()
            .find(|k| k.to_ascii_lowercase() == target_str_lower)
            .cloned();
        let Some(sib_name) = sibling_key else {
            return;
        };
        let Some(sib_tbl) = self.tables.get(&sib_name) else {
            return;
        };
        let Ok(sib_rows) = load_table_rows(&sib_tbl.shards) else {
            return;
        };
        for srow in &sib_rows {
            let label = extract_name_from_row(srow, None);
            if label.is_empty() {
                continue;
            }
            if let Some(li) = srow.legacy_index {
                self.joined_names_by_legacy.insert(li, label.clone());
            }
            if let Some(code) = extract_code_from_row(srow, None) {
                if !code.is_empty() {
                    self.joined_names_by_code.insert(code.to_string(), label);
                }
            }
        }
    }

    fn resolve_row_code<'a>(&self, row: &'a CanonicalRow) -> &'a str {
        extract_code_from_row(row, self.code_field_name.as_deref()).unwrap_or("")
    }

    fn resolve_row_name(&self, row: &CanonicalRow) -> String {
        if let Some(localized) = self.joined_names_by_id.get(&row.id) {
            if !localized.is_empty() {
                return localized.clone();
            }
        }
        let direct = extract_name_from_row(row, self.name_field_name.as_deref());
        if !direct.is_empty() {
            return direct;
        }
        if let Some(li) = row.legacy_index {
            if let Some(joined) = self.joined_names_by_legacy.get(&li) {
                return joined.clone();
            }
        }
        let code = self.resolve_row_code(row);
        if !code.is_empty() {
            if let Some(joined) = self.joined_names_by_code.get(code) {
                return joined.clone();
            }
        }
        String::new()
    }

    fn rebuild_filtered_indices(&mut self) {
        let q = self.row_search.trim().to_ascii_lowercase();
        let mut indices: Vec<usize> = if q.is_empty() {
            (0..self.rows.len()).collect()
        } else {
            self.rows
                .iter()
                .enumerate()
                .filter_map(|(idx, row)| {
                    if row.id.get().to_string().contains(&q) {
                        return Some(idx);
                    }
                    if let Some(li) = row.legacy_index {
                        if li.to_string().contains(&q) {
                            return Some(idx);
                        }
                    }
                    let code = self.resolve_row_code(row);
                    if !code.is_empty() && code.to_ascii_lowercase().contains(&q) {
                        return Some(idx);
                    }
                    let name = self.resolve_row_name(row);
                    if !name.is_empty() && name.to_ascii_lowercase().contains(&q) {
                        return Some(idx);
                    }
                    for v in row.fields.values() {
                        if value_matches_query(v, &q) {
                            return Some(idx);
                        }
                    }
                    None
                })
                .collect()
        };

        if let Some(sort) = self.sort_spec {
            if let Some(col) = self.grid_columns.get(sort.col_idx).cloned() {
                indices.sort_by(|&ia, &ib| {
                    let ord = match (self.rows.get(ia), self.rows.get(ib)) {
                        (Some(ra), Some(rb)) => self.compare_rows(ra, rb, &col.kind),
                        _ => Ordering::Equal,
                    };
                    if sort.ascending {
                        ord
                    } else {
                        ord.reverse()
                    }
                });
            }
        }

        self.filtered_indices = indices;
        self.filter_cache_dirty = false;
    }

    fn compare_rows(&self, a: &CanonicalRow, b: &CanonicalRow, kind: &ColumnKind) -> Ordering {
        match kind {
            ColumnKind::Id => a.id.cmp(&b.id),
            ColumnKind::Legacy => a.legacy_index.cmp(&b.legacy_index),
            ColumnKind::Code => self
                .resolve_row_code(a)
                .to_ascii_lowercase()
                .cmp(&self.resolve_row_code(b).to_ascii_lowercase()),
            ColumnKind::Name => self
                .resolve_row_name(a)
                .to_ascii_lowercase()
                .cmp(&self.resolve_row_name(b).to_ascii_lowercase()),
            ColumnKind::Field(fname) => {
                let va = a.fields.get(fname);
                let vb = b.fields.get(fname);
                compare_json_values(va, vb)
            }
        }
    }

    fn sync_row_edit_buffers(&mut self) {
        self.field_edit_buffers.clear();
        let Some(idx) = self.selected_row_idx else {
            return;
        };
        let Some(row) = self.rows.get(idx) else {
            return;
        };
        // Include all fields present on the row plus schema-declared columns (showing default/empty).
        let mut keys: BTreeSet<String> = row.fields.keys().cloned().collect();
        if let Some(ref meta) = self.table_meta {
            for k in meta.fields.keys() {
                keys.insert(k.clone());
            }
        }
        for k in keys {
            let text = match row.fields.get(&k) {
                Some(Value::String(s)) => s.clone(),
                Some(other) => other.to_string(),
                None => String::new(),
            };
            self.field_edit_buffers.insert(k, text);
        }
    }

    fn refresh_atlas_files(&mut self) {
        self.atlas_files.clear();
        collect_atlas_images_recursive(&self.atlas_dir, &mut self.atlas_files);
        self.atlas_files.sort();
    }

    fn poll_background_jobs(&mut self, ctx: &egui::Context, toast: &mut Option<String>) {
        if let Some(ref rx) = self.compile_rx {
            match rx.try_recv() {
                Ok(Ok(summary)) => {
                    let msg = format!(
                        "Compiled {} client / {} server / {} web SYXD artifacts ({} bytes).",
                        summary.client_files,
                        summary.server_files,
                        summary.web_files,
                        theme::format_count(summary.total_bytes),
                    );
                    self.last_compile = Some(summary);
                    self.last_compile_err = None;
                    self.compile_running = false;
                    self.compile_rx = None;
                    *toast = Some(msg);
                }
                Ok(Err(err)) => {
                    self.last_compile_err = Some(err.clone());
                    self.compile_running = false;
                    self.compile_rx = None;
                    *toast = Some(format!("Compile failed: {err}"));
                }
                Err(mpsc::TryRecvError::Empty) => {
                    ctx.request_repaint();
                }
                Err(mpsc::TryRecvError::Disconnected) => {
                    self.compile_running = false;
                    self.compile_rx = None;
                }
            }
        }

        if let Some(ref rx) = self.import_rx {
            match rx.try_recv() {
                Ok(Ok(summary)) => {
                    let mode_lbl = if summary.dry_run {
                        "Dry-run preview"
                    } else {
                        "Legacy import"
                    };
                    let msg = format!(
                        "{mode_lbl}: {} tables, {} rows ({} duplicate codes preserved).",
                        summary.tables_imported,
                        theme::format_count(summary.rows_imported),
                        summary.duplicate_codes_preserved,
                    );
                    let was_real = !summary.dry_run;
                    self.last_import_preview = Some(summary);
                    self.last_import_err = None;
                    self.import_running = false;
                    self.import_rx = None;
                    if was_real {
                        self.refresh_workspace();
                    }
                    *toast = Some(msg);
                }
                Ok(Err(err)) => {
                    self.last_import_err = Some(err.clone());
                    self.import_running = false;
                    self.import_rx = None;
                    *toast = Some(format!("Import failed: {err}"));
                }
                Err(mpsc::TryRecvError::Empty) => {
                    ctx.request_repaint();
                }
                Err(mpsc::TryRecvError::Disconnected) => {
                    self.import_running = false;
                    self.import_rx = None;
                }
            }
        }
    }

    pub fn ui_for_module(
        &mut self,
        ui: &mut egui::Ui,
        surface: ModernSurface,
        is_licensed: bool,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
    ) {
        let ctx = ui.ctx().clone();
        self.poll_background_jobs(&ctx, toast);

        egui::CentralPanel::default()
            .frame(egui::Frame::new().fill(theme::BG_MAIN).inner_margin(Margin::same(12)))
            .show(ui, |ui| {
                self.draw_header_bar(ui, surface, settings, toast);
                ui.add_space(8.0);

                if !is_licensed {
                    theme::card_frame().show(ui, |ui| {
                        ui.label(
                            RichText::new(
                                "License verification required to edit or compile SynaptixData.",
                            )
                            .color(theme::AMBER),
                        );
                    });
                    return;
                }

                match surface {
                    ModernSurface::Tables => self.draw_tables_tab(ui, toast),
                    ModernSurface::Atlas => self.draw_atlas_tab(ui, &ctx, settings, toast),
                    ModernSurface::Pipeline => match self.pipeline_tab {
                        PipelineTab::ValidationAndGaps => self.draw_validation_tab(ui, toast),
                        PipelineTab::Compile => self.draw_compile_tab(ui, &ctx, toast),
                        PipelineTab::LegacyImport => self.draw_import_tab(ui, &ctx, toast),
                    },
                }
            });
    }

    fn draw_header_bar(
        &mut self,
        ui: &mut egui::Ui,
        surface: ModernSurface,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
    ) {
        let header_title = match surface {
            ModernSurface::Tables => "REFORGED FAITH ONLINE  |  TABLES (JSONL)",
            ModernSurface::Atlas => "REFORGED FAITH ONLINE  |  SPRITE ATLAS",
            ModernSurface::Pipeline => "REFORGED FAITH ONLINE  |  BUILD PIPELINE",
        };
        theme::card_frame().show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(header_title)
                        .font(theme::font_bold(13.0))
                        .color(theme::SUCCESS),
                );
                ui.add_space(10.0);
                let path_str = self.data_dir.display().to_string();
                ui.label(
                    RichText::new(theme::short_path(&path_str))
                        .font(theme::font_mono_bold(11.0))
                        .color(theme::TEXT_SECONDARY),
                )
                .on_hover_text(path_str);

                if ui.button("Select SynaptixData...").clicked() {
                    if let Some(folder) = rfd::FileDialog::new()
                        .set_title("Select SynaptixData Folder")
                        .pick_folder()
                    {
                        self.data_dir = folder.clone();
                        self.atlas_dir = folder.join("masters").join("sprites");
                        settings.last_modern_data_dir = Some(folder.display().to_string());
                        let _ = settings.save();
                        self.refresh_workspace();
                        *toast = Some(format!("Loaded SynaptixData: {}", folder.display()));
                    }
                }

                if ui.button("Refresh").clicked() {
                    self.refresh_workspace();
                    *toast = Some("Refreshed SynaptixData workspace.".to_string());
                }
            });

            if surface == ModernSurface::Pipeline {
                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    for tab in PipelineTab::ALL {
                        let active = self.pipeline_tab == tab;
                        let fill = if active {
                            theme::SUCCESS_DARK
                        } else {
                            theme::BG_BTN_ALT
                        };
                        let stroke = if active {
                            Stroke::new(1.0, theme::SUCCESS)
                        } else {
                            Stroke::new(1.0, theme::BORDER)
                        };
                        let fg = if active {
                            theme::SUCCESS
                        } else {
                            theme::TEXT_SECONDARY
                        };
                        let btn = egui::Button::new(RichText::new(tab.label()).color(fg))
                            .fill(fill)
                            .stroke(stroke)
                            .corner_radius(CornerRadius::same(4));
                        if ui.add(btn).clicked() {
                            self.pipeline_tab = tab;
                        }
                    }
                });
            }
        });
    }

    fn draw_tables_tab(&mut self, ui: &mut egui::Ui, toast: &mut Option<String>) {
        if self.filter_cache_dirty {
            self.rebuild_filtered_indices();
        }

        let total_w = ui.available_width();
        let avail_h = ui.available_height().max(260.0);
        let left_w: f32 = 224.0;
        let right_w: f32 = if self.inspector_open { 320.0 } else { 0.0 };
        let gap: f32 = 8.0;
        let gaps_total = if self.inspector_open { gap * 2.0 } else { gap };
        // Account for panel frames/margins so the center spreadsheet uses all remaining width cleanly.
        let center_w = (total_w - left_w - right_w - gaps_total - 24.0).max(320.0);

        let mut pending_select_table: Option<String> = None;

        ui.horizontal_top(|ui| {
            // 1. LEFT PANEL: Categorized Table Browser (~224px)
            egui::Frame::new()
                .fill(theme::BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, theme::BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(Margin::same(8))
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(left_w - 16.0);
                        ui.set_min_height(avail_h - 16.0);

                        ui.label(
                            RichText::new(format!("TABLES ({})", self.tables.len()))
                                .font(theme::font_mono_bold(11.0))
                                .color(theme::TEXT_MUTED),
                        );
                        ui.add_space(4.0);
                        ui.add(
                            egui::TextEdit::singleline(&mut self.table_search)
                                .hint_text("Filter tables...")
                                .desired_width(left_w - 20.0),
                        );
                        ui.add_space(6.0);

                        let tq = self.table_search.trim().to_ascii_lowercase();
                        let has_domain_folders =
                            self.tables.values().any(|t| t.domain.is_some());
                        let mut grouped: BTreeMap<String, Vec<(String, usize)>> =
                            BTreeMap::new();
                        for (name, tbl) in &self.tables {
                            if !tq.is_empty() && !name.to_ascii_lowercase().contains(&tq) {
                                continue;
                            }
                            let group_key = if let Some(ref dom) = tbl.domain {
                                DomainFolder::from_str_opt(dom)
                                    .map(|d| format!("{}/ — {}", d.as_str(), d.display_name()))
                                    .unwrap_or_else(|| format!("{dom}/"))
                            } else {
                                TableCategory::classify(name).label().to_string()
                            };
                            grouped
                                .entry(group_key)
                                .or_default()
                                .push((name.clone(), tbl.shards.len()));
                        }

                        egui::ScrollArea::vertical()
                            .id_salt("modern_table_list")
                            .max_height((avail_h - 86.0).max(120.0))
                            .show(ui, |ui| {
                                if self.tables.is_empty() {
                                    ui.label(
                                        RichText::new(
                                            "No .jsonl tables yet.\nUse Legacy Import to populate.",
                                        )
                                        .color(theme::TEXT_MUTED),
                                    );
                                    return;
                                }
                                if grouped.is_empty() {
                                    ui.label(
                                        RichText::new("No tables match filter.")
                                            .color(theme::TEXT_MUTED),
                                    );
                                    return;
                                }

                                let active_group = self.selected_table.as_deref().and_then(|sel| {
                                    self.tables.get(sel).map(|tbl| {
                                        if let Some(ref dom) = tbl.domain {
                                            DomainFolder::from_str_opt(dom)
                                                .map(|d| {
                                                    format!("{}/ — {}", d.as_str(), d.display_name())
                                                })
                                                .unwrap_or_else(|| format!("{dom}/"))
                                        } else {
                                            TableCategory::classify(sel).label().to_string()
                                        }
                                    })
                                });

                                let ordered_keys: Vec<String> = if has_domain_folders {
                                    let mut keys: Vec<String> = DomainFolder::ALL
                                        .iter()
                                        .map(|d| format!("{}/ — {}", d.as_str(), d.display_name()))
                                        .filter(|k| grouped.contains_key(k))
                                        .collect();
                                    for k in grouped.keys() {
                                        if !keys.contains(k) {
                                            keys.push(k.clone());
                                        }
                                    }
                                    keys
                                } else {
                                    TableCategory::ALL
                                        .iter()
                                        .map(|c| c.label().to_string())
                                        .filter(|k| grouped.contains_key(k))
                                        .collect()
                                };

                                for group_key in ordered_keys {
                                    let Some(items) = grouped.get(&group_key) else {
                                        continue;
                                    };
                                    let header_text = RichText::new(format!(
                                        "{group_key} ({})",
                                        items.len()
                                    ))
                                    .font(theme::font_bold(11.0))
                                    .color(theme::TEXT_SECONDARY);

                                    let is_default_open = active_group.as_deref()
                                        == Some(group_key.as_str())
                                        || group_key.starts_with("items/")
                                        || group_key == "Items";
                                    let mut header = egui::CollapsingHeader::new(header_text)
                                        .id_salt(format!("modern_grp_{group_key}"))
                                        .default_open(is_default_open);
                                    if !tq.is_empty() {
                                        header = header.open(Some(true));
                                    }

                                    header.show(ui, |ui| {
                                        for (name, shard_count) in items {
                                            let is_sel = self.selected_table.as_deref()
                                                == Some(name.as_str());
                                            let label = if *shard_count > 1 {
                                                format!("{name} ({shard_count})")
                                            } else {
                                                name.clone()
                                            };
                                            let text = if is_sel {
                                                RichText::new(label)
                                                    .font(theme::font_bold(11.5))
                                                    .color(theme::ACCENT_TEXT)
                                            } else {
                                                RichText::new(label).color(theme::TEXT_PRIMARY)
                                            };
                                            if ui.selectable_label(is_sel, text).clicked() {
                                                pending_select_table = Some(name.clone());
                                            }
                                        }
                                    });
                                }
                            });
                    });
                });

            ui.add_space(gap);

            // 2. CENTER PANEL: Multi-Column Virtualized Spreadsheet Grid
            egui::Frame::new()
                .fill(theme::BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, theme::BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(Margin::same(8))
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(center_w);
                        ui.set_min_height(avail_h - 16.0);

                        // Top Grid Toolbar
                        ui.horizontal(|ui| {
                            let tbl_title = self
                                .selected_table
                                .as_deref()
                                .unwrap_or("No Table Selected");
                            ui.label(
                                RichText::new(tbl_title)
                                    .font(theme::font_bold(12.5))
                                    .color(theme::TEXT_PRIMARY),
                            );
                            ui.label(
                                RichText::new(format!(
                                    "{} / {} rows",
                                    theme::format_count(self.filtered_indices.len()),
                                    theme::format_count(self.rows.len()),
                                ))
                                .font(theme::font_mono_bold(10.5))
                                .color(theme::TEXT_MUTED),
                            );
                            if self.dirty {
                                ui.label(
                                    RichText::new("MODIFIED")
                                        .font(theme::font_mono_bold(10.0))
                                        .color(theme::AMBER),
                                );
                            }

                            ui.add_space(6.0);
                            let search_resp = ui.add(
                                egui::TextEdit::singleline(&mut self.row_search)
                                    .hint_text("Search ID, code, name, or value...")
                                    .desired_width(190.0),
                            );
                            if search_resp.changed() {
                                self.filter_cache_dirty = true;
                            }

                            if ui.button("+ Add Row").clicked() {
                                self.add_new_row(toast);
                            }
                            if ui.button("Soft-Delete").clicked() {
                                self.soft_delete_selected_row(toast);
                            }
                            let save_btn = egui::Button::new(
                                RichText::new("Save").color(theme::ON_ACCENT),
                            )
                            .fill(theme::ACCENT);
                            if ui.add_enabled(self.dirty, save_btn).clicked() {
                                self.save_current_table(toast);
                            }

                            let insp_lbl = if self.inspector_open {
                                "Inspector »"
                            } else {
                                "« Inspector"
                            };
                            if ui.button(insp_lbl).clicked() {
                                self.inspector_open = !self.inspector_open;
                            }
                        });

                        ui.add_space(4.0);

                        // Compact Visibility Legend Bar
                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new("Visibility:")
                                    .font(theme::font_mono_bold(9.5))
                                    .color(theme::TEXT_DIM),
                            );
                            for v in Visibility::ALL {
                                let (short, col) = vis_short_tag(v);
                                ui.label(
                                    RichText::new(format!("[{short}] {}", v.label()))
                                        .font(theme::font_mono_bold(9.5))
                                        .color(col),
                                );
                            }
                        });
                        ui.add_space(4.0);

                        let grid_h = (avail_h - 82.0).max(160.0);
                        self.draw_spreadsheet_grid(ui, center_w, grid_h);
                    });
                });

            // 3. RIGHT PANEL: Collapsible Row & Column-Visibility Inspector (~320px)
            if self.inspector_open {
                ui.add_space(gap);
                self.draw_inspector_panel(ui, right_w - 16.0, avail_h - 16.0);
            }
        });

        if let Some(tbl) = pending_select_table {
            self.select_table(&tbl);
        }
    }

    fn draw_spreadsheet_grid(&mut self, ui: &mut egui::Ui, grid_w: f32, grid_h: f32) {
        if self.grid_columns.is_empty() {
            ui.label(
                RichText::new("Select a table from the left panel to browse rows.")
                    .color(theme::TEXT_MUTED),
            );
            return;
        }

        let total_cols_w: f32 = self.grid_columns.iter().map(|c| c.width).sum();
        let canvas_w = total_cols_w.max(grid_w);
        let row_count = self.filtered_indices.len();
        let canvas_h = (HEADER_H + row_count as f32 * ROW_H).max(grid_h);

        let mut clicked_sort_col: Option<usize> = None;
        let mut clicked_row_idx: Option<usize> = None;

        egui::Frame::new()
            .fill(theme::BG_CANVAS)
            .stroke(Stroke::new(1.0, theme::BORDER))
            .corner_radius(CornerRadius::same(4))
            .show(ui, |ui| {
                egui::ScrollArea::both()
                    .id_salt("modern_grid_scroll")
                    .auto_shrink([false, false])
                    .max_width(grid_w)
                    .max_height(grid_h)
                    .show_viewport(ui, |ui, viewport| {
                        let (canvas_rect, _) = ui.allocate_exact_size(
                            Vec2::new(canvas_w, canvas_h),
                            Sense::hover(),
                        );
                        let origin = canvas_rect.min;
                        let clip = ui.clip_rect();

                        // Compute visible row slice (virtualized for 76,000+ rows at 60 FPS).
                        let first_row = ((viewport.min.y - HEADER_H).max(0.0) / ROW_H).floor()
                            as usize;
                        let last_row = (((viewport.max.y - HEADER_H).max(0.0) / ROW_H).ceil()
                            as usize)
                            .saturating_add(1)
                            .min(row_count);

                        // Precompute column X offsets once per frame.
                        let mut col_x = Vec::with_capacity(self.grid_columns.len());
                        let mut cur_x = origin.x;
                        for col in &self.grid_columns {
                            col_x.push(cur_x);
                            cur_x += col.width;
                        }

                        let mono_font = FontId::monospace(11.0);
                        let text_font = FontId::proportional(11.5);

                        // Paint ONLY visible rows.
                        for vis_i in first_row..last_row {
                            let Some(&real_idx) = self.filtered_indices.get(vis_i) else {
                                continue;
                            };
                            let Some(row) = self.rows.get(real_idx) else {
                                continue;
                            };

                            let y = origin.y + HEADER_H + vis_i as f32 * ROW_H;
                            let row_rect = Rect::from_min_size(
                                Pos2::new(origin.x, y),
                                Vec2::new(canvas_w, ROW_H),
                            );
                            let row_id = ui.scope_id().with(("modern_row", vis_i));
                            let row_resp = ui.interact(row_rect, row_id, Sense::click());
                            if row_resp.clicked() {
                                clicked_row_idx = Some(real_idx);
                            }

                            let is_sel = self.selected_row_idx == Some(real_idx);
                            let row_bg = if is_sel {
                                theme::ACCENT_TINT
                            } else if row_resp.hovered() {
                                theme::BG_HOVER
                            } else if vis_i.is_multiple_of(2) {
                                theme::BG_MAIN
                            } else {
                                theme::BG_ROW_ALT
                            };

                            ui.painter().rect_filled(row_rect, CornerRadius::ZERO, row_bg);

                            if is_sel {
                                let bar = Rect::from_min_size(
                                    row_rect.min,
                                    Vec2::new(3.0, ROW_H),
                                );
                                ui.painter()
                                    .rect_filled(bar, CornerRadius::ZERO, theme::ACCENT);
                            }

                            // Subtle row bottom hairline.
                            ui.painter().line_segment(
                                [
                                    Pos2::new(row_rect.left(), row_rect.bottom()),
                                    Pos2::new(row_rect.right(), row_rect.bottom()),
                                ],
                                Stroke::new(1.0, theme::BORDER.gamma_multiply(0.45)),
                            );

                            // Paint only columns horizontally intersecting the viewport.
                            for (c_idx, col) in self.grid_columns.iter().enumerate() {
                                let cx = col_x[c_idx];
                                let cell_rect = Rect::from_min_size(
                                    Pos2::new(cx, y),
                                    Vec2::new(col.width, ROW_H),
                                );
                                if cell_rect.max.x < clip.min.x || cell_rect.min.x > clip.max.x {
                                    continue;
                                }

                                let (cell_str, cell_col, use_mono) =
                                    self.format_cell(row, &col.kind);

                                if !cell_str.is_empty() {
                                    let font = if use_mono {
                                        mono_font.clone()
                                    } else {
                                        text_font.clone()
                                    };
                                    let inner = cell_rect.shrink2(Vec2::new(6.0, 2.0));
                                    let cp = ui.painter().with_clip_rect(inner.intersect(clip));
                                    let galley = cp.layout_no_wrap(cell_str, font, cell_col);
                                    let ty = cell_rect.center().y - galley.size().y * 0.5;
                                    cp.galley(Pos2::new(inner.left(), ty), galley, cell_col);
                                }

                                // Subtle vertical column divider.
                                ui.painter().line_segment(
                                    [
                                        Pos2::new(cell_rect.right(), cell_rect.top()),
                                        Pos2::new(cell_rect.right(), cell_rect.bottom()),
                                    ],
                                    Stroke::new(1.0, theme::BORDER.gamma_multiply(0.35)),
                                );
                            }
                        }

                        // Paint sticky column header pinned to top of vertical viewport.
                        let header_y = origin.y + viewport.min.y;
                        let header_bar = Rect::from_min_size(
                            Pos2::new(origin.x, header_y),
                            Vec2::new(canvas_w, HEADER_H),
                        );
                        ui.painter()
                            .rect_filled(header_bar, CornerRadius::ZERO, theme::BG_PANEL_SUB);
                        ui.painter().line_segment(
                            [
                                Pos2::new(header_bar.left(), header_bar.bottom()),
                                Pos2::new(header_bar.right(), header_bar.bottom()),
                            ],
                            Stroke::new(1.0, theme::BORDER_LIGHT),
                        );

                        for (c_idx, col) in self.grid_columns.iter().enumerate() {
                            let cx = col_x[c_idx];
                            let h_rect = Rect::from_min_size(
                                Pos2::new(cx, header_y),
                                Vec2::new(col.width, HEADER_H),
                            );
                            if h_rect.max.x < clip.min.x || h_rect.min.x > clip.max.x {
                                continue;
                            }

                            let hid = ui.scope_id().with(("modern_hdr", c_idx));
                            let hresp = ui.interact(h_rect, hid, Sense::click());
                            if hresp.hovered() {
                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                ui.painter().rect_filled(
                                    h_rect,
                                    CornerRadius::ZERO,
                                    theme::BG_HOVER.gamma_multiply(0.6),
                                );
                            }
                            if hresp.clicked() {
                                clicked_sort_col = Some(c_idx);
                            }

                            // Hover tooltip: full column name, type, default value, visibility.
                            let tooltip = self.column_tooltip(col);
                            let _ = hresp.on_hover_text(tooltip);

                            let inner = h_rect.shrink2(Vec2::new(5.0, 2.0));
                            let hp = ui.painter().with_clip_rect(inner.intersect(clip));
                            let mut text_x = inner.left();

                            // Compact visibility badge on schema-backed columns.
                            if let Some(vis) = self.column_visibility(&col.kind) {
                                let (short, vcol) = vis_short_tag(vis);
                                let badge_galley = hp.layout_no_wrap(
                                    short.to_string(),
                                    theme::font_mono_bold(9.0),
                                    vcol,
                                );
                                let bw = badge_galley.size().x + 6.0;
                                let bh = 15.0;
                                let brect = Rect::from_min_size(
                                    Pos2::new(text_x, h_rect.center().y - bh * 0.5),
                                    Vec2::new(bw, bh),
                                );
                                hp.rect_filled(
                                    brect,
                                    CornerRadius::same(3),
                                    vcol.gamma_multiply(0.18),
                                );
                                hp.rect_stroke(
                                    brect,
                                    CornerRadius::same(3),
                                    Stroke::new(0.8, vcol.gamma_multiply(0.55)),
                                    egui::StrokeKind::Inside,
                                );
                                hp.galley(
                                    Pos2::new(
                                        brect.left() + 3.0,
                                        brect.center().y - badge_galley.size().y * 0.5,
                                    ),
                                    badge_galley,
                                    vcol,
                                );
                                text_x += bw + 4.0;
                            }

                            let sort_arrow = match self.sort_spec {
                                Some(s) if s.col_idx == c_idx && s.ascending => " ▲",
                                Some(s) if s.col_idx == c_idx => " ▼",
                                _ => "",
                            };
                            let lbl_color = if matches!(self.sort_spec, Some(s) if s.col_idx == c_idx)
                            {
                                theme::ACCENT_TEXT
                            } else {
                                theme::TEXT_PRIMARY
                            };
                            let galley = hp.layout_no_wrap(
                                format!("{}{}", col.label, sort_arrow),
                                theme::font_bold(11.0),
                                lbl_color,
                            );
                            hp.galley(
                                Pos2::new(text_x, h_rect.center().y - galley.size().y * 0.5),
                                galley,
                                lbl_color,
                            );

                            ui.painter().line_segment(
                                [
                                    Pos2::new(h_rect.right(), h_rect.top()),
                                    Pos2::new(h_rect.right(), h_rect.bottom()),
                                ],
                                Stroke::new(1.0, theme::BORDER),
                            );
                        }
                    });
            });

        if let Some(c_idx) = clicked_sort_col {
            self.sort_spec = match self.sort_spec {
                Some(s) if s.col_idx == c_idx && s.ascending => Some(SortSpec {
                    col_idx: c_idx,
                    ascending: false,
                }),
                Some(s) if s.col_idx == c_idx => None,
                _ => Some(SortSpec {
                    col_idx: c_idx,
                    ascending: true,
                }),
            };
            self.filter_cache_dirty = true;
        }

        if let Some(real_idx) = clicked_row_idx {
            self.selected_row_idx = Some(real_idx);
            self.sync_row_edit_buffers();
        }
    }

    fn draw_inspector_panel(&mut self, ui: &mut egui::Ui, panel_w: f32, panel_h: f32) {
        egui::Frame::new()
            .fill(theme::BG_CARD)
            .stroke(Stroke::new(1.0, theme::BORDER))
            .corner_radius(CornerRadius::same(5))
            .inner_margin(Margin::same(10))
            .show(ui, |ui| {
                ui.vertical(|ui| {
                    ui.set_width(panel_w);
                    ui.set_min_height(panel_h);

                    let Some(row_idx) = self.selected_row_idx else {
                        ui.label(
                            RichText::new(
                                "Select a row in the grid to inspect fields and toggle column visibility.",
                            )
                            .color(theme::TEXT_MUTED),
                        );
                        return;
                    };
                    let Some(row_snapshot) = self.rows.get(row_idx).cloned() else {
                        return;
                    };

                    ui.horizontal(|ui| {
                        ui.label(
                            RichText::new(format!("RecordId #{}", row_snapshot.id))
                                .font(theme::font_mono_bold(12.0))
                                .color(theme::ACCENT_TEXT),
                        );
                        if let Some(li) = row_snapshot.legacy_index {
                            ui.label(
                                RichText::new(format!("legacy:{li}"))
                                    .font(theme::font_mono_bold(10.5))
                                    .color(theme::TEXT_MUTED),
                            );
                        }
                    });

                    let resolved_code = self.resolve_row_code(&row_snapshot).to_string();
                    let resolved_name = self.resolve_row_name(&row_snapshot);
                    if !resolved_code.is_empty() || !resolved_name.is_empty() {
                        ui.label(
                            RichText::new(format!(
                                "{}{}{}",
                                resolved_code,
                                if !resolved_code.is_empty() && !resolved_name.is_empty() {
                                    " — "
                                } else {
                                    ""
                                },
                                resolved_name,
                            ))
                            .font(theme::font_bold(11.5))
                            .color(theme::TYPE_STRING),
                        );
                    }
                    if let Some(desc) = self.joined_descs_by_id.get(&row_snapshot.id) {
                        ui.label(
                            RichText::new(desc)
                                .font(FontId::proportional(10.5))
                                .color(theme::TEXT_SECONDARY),
                        );
                    }

                    ui.add_space(4.0);
                    ui.add(
                        egui::TextEdit::singleline(&mut self.inspector_search)
                            .hint_text("Filter inspector fields...")
                            .desired_width(panel_w - 8.0),
                    );
                    ui.add_space(6.0);

                    let fq = self.inspector_search.trim().to_ascii_lowercase();
                    let mut field_names: Vec<String> = self
                        .field_edit_buffers
                        .keys()
                        .filter(|k| fq.is_empty() || k.to_ascii_lowercase().contains(&fq))
                        .cloned()
                        .collect();
                    field_names.sort_by(|a, b| {
                        column_priority(a)
                            .cmp(&column_priority(b))
                            .then_with(|| a.to_ascii_lowercase().cmp(&b.to_ascii_lowercase()))
                    });

                    egui::ScrollArea::vertical()
                        .id_salt("modern_field_editor")
                        .max_height((panel_h - 155.0).max(120.0))
                        .show(ui, |ui| {
                            for fname in field_names {
                                let cur_vis = self
                                    .table_meta
                                    .as_ref()
                                    .map(|m| m.field_visibility(&fname))
                                    .unwrap_or(Visibility::Server);
                                let mut next_vis = cur_vis;

                                ui.horizontal(|ui| {
                                    let lbl = ui.add(
                                        egui::Label::new(
                                            RichText::new(&fname)
                                                .font(theme::font_mono_bold(10.5))
                                                .color(theme::TEXT_PRIMARY),
                                        )
                                        .truncate(),
                                    );
                                    if let Some(meta) = self
                                        .table_meta
                                        .as_ref()
                                        .and_then(|m| m.fields.get(&fname))
                                    {
                                        let _ = lbl.on_hover_text(format!(
                                            "{} ({}) — Visibility: {}",
                                            meta.name,
                                            meta.field_type,
                                            meta.visibility.label()
                                        ));
                                    }
                                });

                                ui.horizontal(|ui| {
                                    egui::ComboBox::from_id_salt(format!("vis_{fname}"))
                                        .width(82.0)
                                        .selected_text(vis_badge_text(cur_vis))
                                        .show_ui(ui, |ui| {
                                            for v in Visibility::ALL {
                                                ui.selectable_value(&mut next_vis, v, v.label());
                                            }
                                        });

                                    if let Some(buf) = self.field_edit_buffers.get_mut(&fname) {
                                        let resp = ui.add(
                                            egui::TextEdit::singleline(buf)
                                                .desired_width((panel_w - 102.0).max(120.0)),
                                        );
                                        if resp.changed() {
                                            if let Some(row) = self.rows.get_mut(row_idx) {
                                                if buf.is_empty() {
                                                    row.fields.remove(&fname);
                                                } else {
                                                    row.fields.insert(
                                                        fname.clone(),
                                                        parse_inline_json_value(buf),
                                                    );
                                                }
                                                self.dirty = true;
                                                self.filter_cache_dirty = true;
                                            }
                                        }
                                    }
                                });
                                ui.add_space(3.0);

                                if next_vis != cur_vis {
                                    if let Some(ref mut meta) = self.table_meta {
                                        let entry = meta.fields.entry(fname.clone()).or_insert_with(
                                            || FieldMeta::new(fname.clone(), "string"),
                                        );
                                        entry.visibility = next_vis;
                                        self.dirty = true;
                                    }
                                }
                            }
                        });

                    ui.add_space(6.0);
                    ui.label(
                        RichText::new("ADD FIELD")
                            .font(theme::font_mono_bold(9.5))
                            .color(theme::TEXT_MUTED),
                    );
                    ui.horizontal(|ui| {
                        ui.add(
                            egui::TextEdit::singleline(&mut self.new_field_name)
                                .hint_text("Field name")
                                .desired_width(105.0),
                        );
                        ui.add(
                            egui::TextEdit::singleline(&mut self.new_field_value)
                                .hint_text("Value")
                                .desired_width(110.0),
                        );
                        if ui.button("+ Add").clicked() {
                            let k = self.new_field_name.trim().to_string();
                            if !k.is_empty() {
                                let v = parse_inline_json_value(&self.new_field_value);
                                if let Some(row) = self.rows.get_mut(row_idx) {
                                    row.fields.insert(k.clone(), v);
                                }
                                if let Some(ref mut meta) = self.table_meta {
                                    meta.fields
                                        .entry(k.clone())
                                        .or_insert_with(|| FieldMeta::new(k.clone(), "string"));
                                }
                                self.field_edit_buffers
                                    .insert(k, self.new_field_value.clone());
                                self.new_field_name.clear();
                                self.new_field_value.clear();
                                self.dirty = true;
                                self.filter_cache_dirty = true;
                                if let Some(tbl) = self.selected_table.clone() {
                                    self.rebuild_grid_columns(&tbl);
                                }
                            }
                        }
                    });
                });
            });
    }

    fn column_visibility(&self, kind: &ColumnKind) -> Option<Visibility> {
        let field_name = match kind {
            ColumnKind::Id | ColumnKind::Legacy => return None,
            ColumnKind::Code => self.code_field_name.as_deref()?,
            ColumnKind::Name => self.name_field_name.as_deref()?,
            ColumnKind::Field(f) => f.as_str(),
        };
        Some(
            self.table_meta
                .as_ref()
                .map(|m| m.field_visibility(field_name))
                .unwrap_or(Visibility::Server),
        )
    }

    fn column_tooltip(&self, col: &GridColumn) -> String {
        match &col.kind {
            ColumnKind::Id => {
                "ID (RecordId u64)\nPermanent canonical primary key.\nClick to sort.".to_string()
            }
            ColumnKind::Legacy => {
                "Legacy Index (u32)\nFrozen wire row index from 4.15/4.55.\nClick to sort."
                    .to_string()
            }
            ColumnKind::Code => {
                let vis = self
                    .column_visibility(&col.kind)
                    .unwrap_or(Visibility::Server);
                format!(
                    "Code (field: {})\nVisibility: {} (deny-by-default)\nNon-unique legacy code; click to sort.",
                    self.code_field_name.as_deref().unwrap_or("none"),
                    vis.label()
                )
            }
            ColumnKind::Name => {
                let vis = self
                    .column_visibility(&col.kind)
                    .unwrap_or(Visibility::Server);
                format!(
                    "Name (field: {} / sibling *_str join)\nVisibility: {}\nClick to sort.",
                    self.name_field_name.as_deref().unwrap_or("auto"),
                    vis.label()
                )
            }
            ColumnKind::Field(fname) => {
                if let Some(meta) = self
                    .table_meta
                    .as_ref()
                    .and_then(|m| m.fields.get(fname))
                {
                    let def_str = meta
                        .default_value
                        .as_ref()
                        .map(|v| v.to_string())
                        .unwrap_or_else(|| "none".to_string());
                    format!(
                        "{}\nType: {}\nDefault: {}\nVisibility: {}\nClick header to sort; edit visibility in Inspector.",
                        meta.name,
                        meta.field_type,
                        def_str,
                        meta.visibility.label()
                    )
                } else {
                    format!(
                        "{fname}\nType: dynamic\nVisibility: Server (deny-by-default)\nClick header to sort."
                    )
                }
            }
        }
    }

    fn format_cell(&self, row: &CanonicalRow, kind: &ColumnKind) -> (String, Color32, bool) {
        match kind {
            ColumnKind::Id => (format!("#{}", row.id.get()), theme::TEXT_MUTED, true),
            ColumnKind::Legacy => match row.legacy_index {
                Some(li) => (li.to_string(), theme::TEXT_DIM, true),
                None => ("—".to_string(), theme::TEXT_DIM, true),
            },
            ColumnKind::Code => {
                let c = self.resolve_row_code(row);
                if c.is_empty() {
                    ("—".to_string(), theme::TYPE_ZERO, true)
                } else {
                    (c.to_string(), theme::TYPE_CODE, true)
                }
            }
            ColumnKind::Name => {
                let n = self.resolve_row_name(row);
                if n.is_empty() {
                    ("—".to_string(), theme::TYPE_ZERO, false)
                } else {
                    (n, theme::TYPE_STRING, false)
                }
            }
            ColumnKind::Field(fname) => match row.fields.get(fname) {
                None | Some(Value::Null) => ("·".to_string(), theme::TYPE_ZERO, true),
                Some(Value::Bool(b)) => (
                    if *b { "true" } else { "false" }.to_string(),
                    if *b { theme::SUCCESS } else { theme::TYPE_ZERO },
                    true,
                ),
                Some(Value::Number(n)) => {
                    if let Some(i) = n.as_i64() {
                        let col = if i == 0 {
                            theme::TYPE_ZERO
                        } else {
                            theme::TYPE_INT
                        };
                        (i.to_string(), col, true)
                    } else if let Some(u) = n.as_u64() {
                        let col = if u == 0 {
                            theme::TYPE_ZERO
                        } else {
                            theme::TYPE_INT
                        };
                        (u.to_string(), col, true)
                    } else if let Some(f) = n.as_f64() {
                        let col = if f == 0.0 {
                            theme::TYPE_ZERO
                        } else {
                            theme::TYPE_FLOAT
                        };
                        (format!("{f:.4}"), col, true)
                    } else {
                        (n.to_string(), theme::TYPE_INT, true)
                    }
                }
                Some(Value::String(s)) => {
                    if s.is_empty() {
                        ("·".to_string(), theme::TYPE_ZERO, false)
                    } else {
                        (s.clone(), theme::TYPE_STRING, false)
                    }
                }
                Some(Value::Array(arr)) => {
                    let non_null = arr.iter().filter(|v| !v.is_null()).count();
                    let preview: Vec<String> = arr
                        .iter()
                        .filter(|v| !v.is_null())
                        .take(3)
                        .map(compact_json_preview)
                        .collect();
                    let suffix = if non_null > 3 { ", …" } else { "" };
                    (
                        format!("[{}{suffix}]", preview.join(", ")),
                        theme::TYPE_NIBBLES,
                        true,
                    )
                }
                Some(Value::Object(map)) => {
                    (format!("{{{} keys}}", map.len()), theme::TYPE_RAW, true)
                }
            },
        }
    }

    fn add_new_row(&mut self, toast: &mut Option<String>) {
        let Some(table_name) = self.selected_table.clone() else {
            return;
        };
        let registry_dir = self.data_dir.join("registry");
        let ledger: Vec<IdLedgerEntry> =
            read_jsonl(&registry_dir.join("id_ledger.jsonl")).unwrap_or_default();
        let tombstones: Vec<TombstoneEntry> =
            read_jsonl(&registry_dir.join("tombstones.jsonl")).unwrap_or_default();
        let live_ids: Vec<RecordId> = self.rows.iter().map(|r| r.id).collect();
        let new_id = next_available_id(&ledger, &tombstones, &live_ids);

        let row = CanonicalRow::new(new_id, LegacyIndex::none());
        self.rows.push(row);
        self.selected_row_idx = Some(self.rows.len().saturating_sub(1));
        self.dirty = true;
        self.filter_cache_dirty = true;
        self.sync_row_edit_buffers();
        *toast = Some(format!("Added new row {new_id} to {table_name} (unsaved)."));
    }

    fn soft_delete_selected_row(&mut self, toast: &mut Option<String>) {
        let Some(table_name) = self.selected_table.clone() else {
            return;
        };
        let Some(idx) = self.selected_row_idx else {
            return;
        };
        if idx >= self.rows.len() {
            return;
        }
        let removed = self.rows.remove(idx);
        let tomb_path = self.data_dir.join("registry").join("tombstones.jsonl");
        let mut tombstones: Vec<TombstoneEntry> = read_jsonl(&tomb_path).unwrap_or_default();
        if !tombstones.iter().any(|t| t.id == removed.id) {
            tombstones.push(TombstoneEntry {
                id: removed.id,
                table: table_name,
                reason: "soft-deleted via SynaptixStudio RFO Modern".to_string(),
            });
            tombstones.sort_by_key(|t| t.id);
            let _ = write_jsonl_atomic(&tomb_path, &tombstones);
        }
        self.selected_row_idx = if self.rows.is_empty() {
            None
        } else {
            Some(idx.min(self.rows.len().saturating_sub(1)))
        };
        self.dirty = true;
        self.filter_cache_dirty = true;
        self.sync_row_edit_buffers();
        *toast = Some(format!(
            "Soft-deleted RecordId {} and retired it in tombstones.jsonl.",
            removed.id
        ));
    }

    fn save_current_table(&mut self, toast: &mut Option<String>) {
        let Some(table_name) = self.selected_table.clone() else {
            return;
        };
        let tables_dir = self.data_dir.join("tables");

        // Strip default values cleanly before atomic LF save.
        let mut rows_to_save = self.rows.clone();
        if let Some(ref meta) = self.table_meta {
            for row in &mut rows_to_save {
                row.fields.retain(|k, v| {
                    meta.fields
                        .get(k)
                        .and_then(|fm| fm.default_value.as_ref())
                        != Some(v)
                });
            }
            if let Err(err) = save_table_meta(&tables_dir, meta) {
                *toast = Some(format!("Failed to save metadata: {err}"));
                return;
            }
        }

        let domain_owned = self
            .table_meta
            .as_ref()
            .and_then(|m| m.domain.clone())
            .or_else(|| {
                self.tables
                    .get(&table_name)
                    .and_then(|t| t.domain.clone())
            });
        match save_table_rows_sharded_in_domain(
            &tables_dir,
            domain_owned.as_deref(),
            &table_name,
            &rows_to_save,
            DEFAULT_MAX_SHARD_BYTES,
        ) {
            Ok((paths, bytes)) => {
                let ledger_path = self.data_dir.join("registry").join("id_ledger.jsonl");
                let mut ledger: Vec<IdLedgerEntry> = read_jsonl(&ledger_path).unwrap_or_default();
                let mut known: BTreeSet<RecordId> = ledger.iter().map(|e| e.id).collect();
                for row in &rows_to_save {
                    if known.insert(row.id) {
                        ledger.push(IdLedgerEntry {
                            id: row.id,
                            table: table_name.clone(),
                            legacy_index: row.legacy_index,
                            source_version: "modern".to_string(),
                            legacy_code: row
                                .fields
                                .get("code")
                                .and_then(Value::as_str)
                                .map(ToOwned::to_owned),
                        });
                    }
                }
                ledger.sort_by_key(|e| e.id);
                let _ = write_jsonl_atomic(&ledger_path, &ledger);

                let target_dir = match domain_owned.as_deref() {
                    Some(d) if !d.trim().is_empty() => tables_dir.join(d),
                    _ => tables_dir.clone(),
                };
                self.dirty = false;
                self.tables.insert(
                    table_name.clone(),
                    DiscoveredTable {
                        table_name: table_name.clone(),
                        domain: domain_owned,
                        meta_path: target_dir.join(format!("{table_name}.meta.json")),
                        dir: target_dir,
                        shards: paths,
                    },
                );
                *toast = Some(format!(
                    "Saved {table_name} atomically ({} bytes, LF).",
                    theme::format_count(bytes)
                ));
            }
            Err(err) => {
                *toast = Some(format!("Save failed: {err}"));
            }
        }
    }

    fn draw_validation_tab(&mut self, ui: &mut egui::Ui, toast: &mut Option<String>) {
        ui.horizontal(|ui| {
            let run_btn = egui::Button::new(
                RichText::new("Run Live Validation").color(theme::ON_ACCENT),
            )
            .fill(theme::ACCENT);
            if ui.add(run_btn).clicked() {
                match validate_workspace(&self.data_dir) {
                    Ok(rep) => {
                        let msg = if rep.is_ok() {
                            format!(
                                "Validation passed: {} tables, {} rows, {} warnings.",
                                rep.tables_checked,
                                theme::format_count(rep.rows_checked),
                                rep.warnings.len()
                            )
                        } else {
                            format!("Validation found {} error(s).", rep.errors.len())
                        };
                        self.validation_report = Some(rep);
                        *toast = Some(msg);
                    }
                    Err(err) => {
                        *toast = Some(format!("Validation error: {err}"));
                    }
                }
                self.load_gaps_report();
            }
        });
        ui.add_space(8.0);

        egui::ScrollArea::vertical()
            .id_salt("modern_validation_scroll")
            .show(ui, |ui| {
                if let Some(ref rep) = self.validation_report {
                    theme::card_frame().show(ui, |ui| {
                        let status_col = if rep.is_ok() {
                            theme::SUCCESS
                        } else {
                            theme::DANGER
                        };
                        ui.label(
                            RichText::new(format!(
                                "Validation: {}  |  Tables: {}  |  Rows: {}  |  Errors: {}  |  Warnings: {}",
                                if rep.is_ok() { "PASS" } else { "FAIL" },
                                rep.tables_checked,
                                theme::format_count(rep.rows_checked),
                                rep.errors.len(),
                                rep.warnings.len(),
                            ))
                            .font(theme::font_bold(12.0))
                            .color(status_col),
                        );
                        for err in rep.errors.iter().take(50) {
                            ui.label(
                                RichText::new(format!("[ERROR] [{}] {}", err.table, err.message))
                                    .color(theme::DANGER),
                            );
                        }
                        for warn in rep.warnings.iter().take(30) {
                            ui.label(
                                RichText::new(format!("[WARN] [{}] {}", warn.table, warn.message))
                                    .color(theme::AMBER),
                            );
                        }
                    });
                    ui.add_space(8.0);
                }

                theme::card_frame().show(ui, |ui| {
                    ui.label(
                        RichText::new(format!(
                            "HONEST CORPUS GAPS REPORT ({} documented)",
                            self.gaps_report.gaps.len()
                        ))
                        .font(theme::font_bold(12.0))
                        .color(theme::TEXT_PRIMARY),
                    );
                    ui.add_space(6.0);
                    for gap in &self.gaps_report.gaps {
                        ui.label(
                            RichText::new(format!(
                                "{}  —  {} ({} affected)",
                                gap.id, gap.file, gap.affected_count
                            ))
                            .font(theme::font_mono_bold(11.5))
                            .color(theme::AMBER),
                        );
                        ui.label(RichText::new(&gap.summary).color(theme::TEXT_SECONDARY));
                        ui.label(
                            RichText::new(format!("Policy: {}", gap.policy))
                                .color(theme::TEXT_MUTED),
                        );
                        ui.add_space(6.0);
                    }
                });
            });
    }

    fn draw_compile_tab(
        &mut self,
        ui: &mut egui::Ui,
        ctx: &egui::Context,
        toast: &mut Option<String>,
    ) {
        theme::card_frame().show(ui, |ui| {
            ui.label(
                RichText::new("1-Click Deterministic SYXD Compiler (MessagePack + zstd)")
                    .font(theme::font_bold(13.0))
                    .color(theme::TEXT_PRIMARY),
            );
            ui.label(
                RichText::new(
                    "Builds separate client/, server/, and web/ artifacts with strict deny-by-default projection and zero timestamps.",
                )
                .color(theme::TEXT_SECONDARY),
            );
            ui.add_space(8.0);

            let btn = egui::Button::new(
                RichText::new(if self.compile_running {
                    "Compiling..."
                } else {
                    "Compile SynaptixData -> dist/"
                })
                .color(theme::ON_ACCENT),
            )
            .fill(theme::SUCCESS);

            if ui.add_enabled(!self.compile_running, btn).clicked() {
                let data_dir = self.data_dir.clone();
                let out_dir = self.data_dir.join("dist");
                let (tx, rx) = mpsc::channel();
                let ctx_clone = ctx.clone();
                self.compile_rx = Some(rx);
                self.compile_running = true;
                self.last_compile_err = None;
                *toast = Some("Compiling SynaptixData in background...".to_string());
                std::thread::spawn(move || {
                    let res = compile_workspace(&CompileOptions { data_dir, out_dir })
                        .map_err(|e| e.to_string());
                    let _ = tx.send(res);
                    ctx_clone.request_repaint();
                });
            }
        });

        ui.add_space(8.0);

        if let Some(ref err) = self.last_compile_err {
            theme::card_frame().show(ui, |ui| {
                ui.label(RichText::new(format!("Compile Error: {err}")).color(theme::DANGER));
            });
        }

        if let Some(ref summary) = self.last_compile {
            theme::card_frame().show(ui, |ui| {
                ui.label(
                    RichText::new(format!(
                        "DETERMINISTIC BUILD COMPLETE  |  client: {}  |  server: {}  |  web: {}  |  total: {} bytes",
                        summary.client_files,
                        summary.server_files,
                        summary.web_files,
                        theme::format_count(summary.total_bytes),
                    ))
                    .font(theme::font_mono_bold(11.5))
                    .color(theme::SUCCESS),
                );
                ui.add_space(6.0);
                egui::ScrollArea::vertical()
                    .id_salt("modern_compile_artifacts")
                    .max_height(360.0)
                    .show(ui, |ui| {
                        for art in &summary.manifest.artifacts {
                            let short_sha = if art.sha256.len() >= 16 {
                                &art.sha256[..16]
                            } else {
                                &art.sha256
                            };
                            ui.label(
                                RichText::new(format!(
                                    "{:<38}  {:>8} B  ({} rows)  sha256:{}...",
                                    art.relative_path,
                                    theme::format_count(art.compressed_bytes),
                                    art.record_count,
                                    short_sha,
                                ))
                                .font(theme::font_mono_bold(10.5))
                                .color(theme::TEXT_SECONDARY),
                            );
                        }
                    });
            });
        }
    }

    fn draw_import_tab(
        &mut self,
        ui: &mut egui::Ui,
        ctx: &egui::Context,
        toast: &mut Option<String>,
    ) {
        theme::card_frame().show(ui, |ui| {
            ui.label(
                RichText::new("Read-Only Legacy Archive Importer (4.15 / 4.55)")
                    .font(theme::font_bold(13.0))
                    .color(theme::TEXT_PRIMARY),
            );
            ui.label(
                RichText::new(
                    "Legacy folders are opened strictly read-only. Preview counts, duplicate codes, and shards before confirming import.",
                )
                .color(theme::TEXT_SECONDARY),
            );
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.add(
                    egui::TextEdit::singleline(&mut self.import_source_dir)
                        .hint_text("Path to legacy Parser/input folder (4.15 or 4.55)")
                        .desired_width(420.0),
                );
                if ui.button("Browse...").clicked() {
                    if let Some(dir) = rfd::FileDialog::new()
                        .set_title("Select Legacy Archive Folder (Read-Only)")
                        .pick_folder()
                    {
                        self.import_source_dir = dir.display().to_string();
                    }
                }
                egui::ComboBox::from_id_salt("modern_import_ver")
                    .selected_text(&self.import_version)
                    .width(72.0)
                    .show_ui(ui, |ui| {
                        ui.selectable_value(&mut self.import_version, "4.15".to_string(), "4.15");
                        ui.selectable_value(&mut self.import_version, "4.55".to_string(), "4.55");
                    });
            });

            ui.add_space(8.0);
            ui.horizontal(|ui| {
                let can_run = !self.import_running && !self.import_source_dir.trim().is_empty();
                if ui
                    .add_enabled(can_run, egui::Button::new("Preview Dry-Run"))
                    .clicked()
                {
                    self.spawn_import(true, ctx, toast);
                }

                let confirm_btn = egui::Button::new(
                    RichText::new("Confirm Import into SynaptixData").color(theme::ON_ACCENT),
                )
                .fill(theme::ACCENT);
                if ui.add_enabled(can_run, confirm_btn).clicked() {
                    self.spawn_import(false, ctx, toast);
                }
            });
        });

        ui.add_space(8.0);
        if let Some(ref err) = self.last_import_err {
            theme::card_frame().show(ui, |ui| {
                ui.label(RichText::new(format!("Import Error: {err}")).color(theme::DANGER));
            });
        }

        if let Some(ref sum) = self.last_import_preview {
            theme::card_frame().show(ui, |ui| {
                let title = if sum.dry_run {
                    "DRY-RUN PREVIEW (No files written)"
                } else {
                    "IMPORT COMPLETED"
                };
                ui.label(
                    RichText::new(title)
                        .font(theme::font_bold(12.0))
                        .color(if sum.dry_run {
                            theme::SKY
                        } else {
                            theme::SUCCESS
                        }),
                );
                ui.label(format!(
                    "Tables: {}  |  Rows: {}  |  Duplicate codes preserved: {}  |  Shards: {}  |  Size: {} bytes",
                    sum.tables_imported,
                    theme::format_count(sum.rows_imported),
                    sum.duplicate_codes_preserved,
                    sum.shards_written,
                    theme::format_count(sum.estimated_bytes),
                ));
                if !sum.skipped_files.is_empty() {
                    ui.add_space(4.0);
                    ui.label(
                        RichText::new(format!("Skipped / Gap files ({}):", sum.skipped_files.len()))
                            .color(theme::AMBER),
                    );
                    egui::ScrollArea::vertical()
                        .id_salt("modern_import_skipped")
                        .max_height(200.0)
                        .show(ui, |ui| {
                            for sk in sum.skipped_files.iter().take(40) {
                                ui.label(RichText::new(sk).color(theme::TEXT_MUTED));
                            }
                        });
                }
            });
        }
    }

    fn spawn_import(&mut self, dry_run: bool, ctx: &egui::Context, toast: &mut Option<String>) {
        let mut opts = ImportOptions::new(
            PathBuf::from(self.import_source_dir.trim()),
            self.data_dir.clone(),
            self.import_version.clone(),
        );
        opts.dry_run = dry_run;
        let (tx, rx) = mpsc::channel();
        let ctx_clone = ctx.clone();
        self.import_rx = Some(rx);
        self.import_running = true;
        self.last_import_err = None;
        *toast = Some(if dry_run {
            "Running dry-run legacy import preview...".to_string()
        } else {
            "Importing legacy archives into SynaptixData...".to_string()
        });
        std::thread::spawn(move || {
            let res = import_legacy_directory(&opts).map_err(|e| e.to_string());
            let _ = tx.send(res);
            ctx_clone.request_repaint();
        });
    }

    fn draw_atlas_tab(
        &mut self,
        ui: &mut egui::Ui,
        ctx: &egui::Context,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
    ) {
        const ATLAS_ZOOM_MIN: f32 = 0.25;
        const ATLAS_ZOOM_MAX: f32 = 8.0;
        const ATLAS_ZOOM_STEP: f32 = 1.25;

        ui.horizontal_wrapped(|ui| {
            ui.label(
                RichText::new(format!(
                    "Atlas Folder: {}",
                    theme::short_path(&self.atlas_dir.display().to_string())
                ))
                .font(theme::font_mono_bold(11.0))
                .color(theme::TEXT_SECONDARY),
            );
            if ui.button("Select Sprites Folder...").clicked() {
                if let Some(dir) = rfd::FileDialog::new()
                    .set_title("Select Exported PNG/WebP Sprites Folder")
                    .pick_folder()
                {
                    self.atlas_dir = dir.clone();
                    settings.last_modern_sprite_dir = Some(dir.display().to_string());
                    let _ = settings.save();
                    self.refresh_atlas_files();
                }
            }
            ui.separator();
            if ui.small_button("-").on_hover_text("Zoom out").clicked() {
                self.atlas_zoom =
                    (self.atlas_zoom / ATLAS_ZOOM_STEP).clamp(ATLAS_ZOOM_MIN, ATLAS_ZOOM_MAX);
            }
            ui.label(
                RichText::new(format!("{:.0}%", self.atlas_zoom * 100.0))
                    .font(theme::font_mono_bold(11.0))
                    .color(theme::TEXT_PRIMARY),
            );
            if ui.small_button("+").on_hover_text("Zoom in").clicked() {
                self.atlas_zoom =
                    (self.atlas_zoom * ATLAS_ZOOM_STEP).clamp(ATLAS_ZOOM_MIN, ATLAS_ZOOM_MAX);
            }
            if ui.small_button("100%").clicked() {
                self.atlas_zoom = 1.0;
            }
            if ui.small_button("Fit").on_hover_text("Fit sheet to viewport").clicked() {
                if let Some(ref atlas) = self.loaded_atlas {
                    if atlas.size[0] > 0 && atlas.size[1] > 0 {
                        let avail = ui.available_size();
                        let cw = (avail.x - 530.0).max(160.0);
                        let ch = (avail.y - 80.0).max(160.0);
                        let fit = (cw / atlas.size[0] as f32).min(ch / atlas.size[1] as f32);
                        self.atlas_zoom = fit.clamp(ATLAS_ZOOM_MIN, ATLAS_ZOOM_MAX);
                    }
                }
            }
            ui.separator();
            ui.checkbox(&mut self.show_atlas_overlay, "Show frame rects");
        });
        ui.add_space(6.0);

        let avail_h = ui.available_height().max(260.0);
        let total_w = ui.available_width().max(640.0);
        let left_w = 224.0;
        let insp_w = 248.0;
        let center_w = (total_w - left_w - insp_w - 24.0).max(240.0);
        let scope_id = ui.scope_id();

        ui.horizontal_top(|ui| {
            // 1. Left grouped sheet tree (category -> sheet)
            egui::Frame::new()
                .fill(theme::BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, theme::BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(Margin::same(8))
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(left_w - 16.0);
                        ui.set_min_height(avail_h - 16.0);

                        let q_lower = self.atlas_search.trim().to_ascii_lowercase();
                        let fmt_filter = self.atlas_format_filter;
                        let mut grouped: BTreeMap<String, Vec<(usize, PathBuf, String)>> =
                            BTreeMap::new();
                        let mut visible_count = 0usize;

                        for (idx, p) in self.atlas_files.iter().enumerate() {
                            if !fmt_filter.matches(p) {
                                continue;
                            }
                            let rel_str = p
                                .strip_prefix(&self.atlas_dir)
                                .unwrap_or(p)
                                .components()
                                .map(|c| c.as_os_str().to_string_lossy().to_string())
                                .collect::<Vec<_>>();
                            let file_name = p
                                .file_name()
                                .and_then(|n| n.to_str())
                                .unwrap_or("sheet")
                                .to_string();
                            let group_key = if rel_str.len() >= 3
                                && rel_str[0].eq_ignore_ascii_case("locales")
                            {
                                format!("{}/{}", rel_str[0], rel_str[1])
                            } else if rel_str.len() >= 2 {
                                rel_str[0].clone()
                            } else {
                                "(root)".to_string()
                            };
                            let rel_joined = rel_str.join("/");
                            if !q_lower.is_empty()
                                && !rel_joined.to_ascii_lowercase().contains(&q_lower)
                            {
                                continue;
                            }
                            visible_count += 1;
                            grouped
                                .entry(group_key)
                                .or_default()
                                .push((idx, p.clone(), file_name));
                        }

                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new(format!("SHEETS ({visible_count})"))
                                    .font(theme::font_mono_bold(11.0))
                                    .color(theme::TEXT_MUTED),
                            );
                        });
                        ui.add_space(2.0);
                        ui.horizontal(|ui| {
                            for fmt in AtlasFormatFilter::ALL {
                                let active = self.atlas_format_filter == fmt;
                                let lbl = RichText::new(fmt.label())
                                    .font(theme::font_bold(10.0))
                                    .color(if active {
                                        theme::ACCENT_TEXT
                                    } else {
                                        theme::TEXT_MUTED
                                    });
                                if ui.selectable_label(active, lbl).clicked() {
                                    self.atlas_format_filter = fmt;
                                }
                            }
                        });
                        ui.add_space(4.0);
                        ui.add(
                            egui::TextEdit::singleline(&mut self.atlas_search)
                                .hint_text("Filter sheets...")
                                .desired_width(left_w - 20.0),
                        );
                        ui.add_space(6.0);

                        let mut pending_load: Option<(usize, PathBuf)> = None;
                        egui::ScrollArea::vertical()
                            .id_salt(scope_id.with("modern_atlas_list"))
                            .max_height((avail_h - 92.0).max(120.0))
                            .show(ui, |ui| {
                                if self.atlas_files.is_empty() {
                                    ui.label(
                                        RichText::new(
                                            "No PNG/WebP sheets found.\nRun `synaptix-data export-sprites`.",
                                        )
                                        .color(theme::TEXT_MUTED),
                                    );
                                    return;
                                }
                                if grouped.is_empty() {
                                    ui.label(
                                        RichText::new("No sheets match filter.")
                                            .color(theme::TEXT_MUTED),
                                    );
                                    return;
                                }

                                let preferred_order = [
                                    "items",
                                    "ui",
                                    "maps",
                                    "worldmap",
                                    "npc",
                                    "locales/en-ph",
                                    "locales/ru-ru",
                                ];
                                let mut ordered_keys: Vec<String> = preferred_order
                                    .iter()
                                    .map(|s| (*s).to_string())
                                    .filter(|k| grouped.contains_key(k))
                                    .collect();
                                for k in grouped.keys() {
                                    if !ordered_keys.contains(k) {
                                        ordered_keys.push(k.clone());
                                    }
                                }

                                for group_key in ordered_keys {
                                    let Some(items) = grouped.get(&group_key) else {
                                        continue;
                                    };
                                    let is_default_open = group_key == "items"
                                        || group_key == "ui"
                                        || items
                                            .iter()
                                            .any(|(i, _, _)| self.selected_atlas_idx == Some(*i));
                                    let mut header = egui::CollapsingHeader::new(
                                        RichText::new(format!("{group_key}/ ({})", items.len()))
                                            .font(theme::font_bold(11.0))
                                            .color(theme::TEXT_SECONDARY),
                                    )
                                    .id_salt(scope_id.with(format!("atlas_grp_{group_key}")))
                                    .default_open(is_default_open);
                                    if !q_lower.is_empty() {
                                        header = header.open(Some(true));
                                    }
                                    header.show(ui, |ui| {
                                        for (idx, p, name) in items {
                                            let is_sel = self.selected_atlas_idx == Some(*idx);
                                            if ui.selectable_label(is_sel, name).clicked() {
                                                pending_load = Some((*idx, p.clone()));
                                            }
                                        }
                                    });
                                }
                            });
                        if let Some((idx, p)) = pending_load {
                            self.selected_atlas_idx = Some(idx);
                            self.load_atlas_preview(ctx, &p, toast);
                        }
                    });
                });

            ui.add_space(6.0);

            // 2. Center atlas canvas (click-to-inspect frames)
            egui::Frame::new()
                .fill(theme::BG_CANVAS)
                .stroke(Stroke::new(1.0, theme::BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(Margin::same(10))
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(center_w - 20.0);
                        ui.set_min_height(avail_h - 16.0);

                        let Some(ref atlas) = self.loaded_atlas else {
                            ui.label(
                                RichText::new("Select a lossless PNG or WebP sprite sheet to preview.")
                                    .color(theme::TEXT_MUTED),
                            );
                            return;
                        };

                        let fmt_label = match atlas
                            .image_path
                            .extension()
                            .and_then(|e| e.to_str())
                            .map(str::to_ascii_lowercase)
                            .as_deref()
                        {
                            Some("webp") => "WebP Lossless",
                            Some("png") => "PNG",
                            _ => "IMAGE",
                        };
                        let frame_count = atlas.meta.as_ref().map_or(0, |m| m.frames.len());
                        let src_spr = atlas
                            .meta
                            .as_ref()
                            .map(|m| m.source_name.as_str())
                            .unwrap_or("—");

                        ui.horizontal_wrapped(|ui| {
                            ui.label(
                                RichText::new(&atlas.name)
                                    .font(theme::font_mono_bold(11.5))
                                    .color(theme::ACCENT_TEXT),
                            )
                            .on_hover_text(atlas.image_path.display().to_string());
                            ui.label(
                                RichText::new(format!("{}×{} px", atlas.size[0], atlas.size[1]))
                                    .font(theme::font_mono_bold(11.0))
                                    .color(theme::TEXT_PRIMARY),
                            );
                            ui.label(
                                RichText::new(fmt_label)
                                    .font(theme::font_bold(10.5))
                                    .color(theme::SKY),
                            );
                            ui.label(
                                RichText::new(format!("{frame_count} frames | {src_spr}"))
                                    .font(FontId::proportional(11.0))
                                    .color(theme::TEXT_SECONDARY),
                            );
                        });
                        ui.add_space(6.0);

                        let mut clicked_frame: Option<usize> = None;
                        egui::ScrollArea::both()
                            .id_salt(scope_id.with("modern_atlas_canvas"))
                            .max_height((avail_h - 60.0).max(160.0))
                            .show(ui, |ui| {
                                let zoom = self.atlas_zoom.clamp(ATLAS_ZOOM_MIN, ATLAS_ZOOM_MAX);
                                let disp_size = Vec2::new(
                                    atlas.size[0] as f32 * zoom,
                                    atlas.size[1] as f32 * zoom,
                                );
                                let (rect, resp) =
                                    ui.allocate_exact_size(disp_size, Sense::click());
                                ui.painter().image(
                                    atlas.texture.id(),
                                    rect,
                                    Rect::from_min_max(Pos2::ZERO, Pos2::new(1.0, 1.0)),
                                    Color32::WHITE,
                                );

                                if let Some(ref meta) = atlas.meta {
                                    if self.show_atlas_overlay {
                                        for (fi, frame) in meta.frames.iter().enumerate() {
                                            if self.atlas_selected_frame == Some(fi) {
                                                continue;
                                            }
                                            let fr = Rect::from_min_size(
                                                Pos2::new(
                                                    rect.left() + frame.rect.x as f32 * zoom,
                                                    rect.top() + frame.rect.y as f32 * zoom,
                                                ),
                                                Vec2::new(
                                                    frame.rect.w as f32 * zoom,
                                                    frame.rect.h as f32 * zoom,
                                                ),
                                            );
                                            ui.painter().rect_stroke(
                                                fr,
                                                CornerRadius::ZERO,
                                                Stroke::new(1.0, theme::TEXT_MUTED.gamma_multiply(0.65)),
                                                egui::StrokeKind::Inside,
                                            );
                                        }
                                    }

                                    if let Some(sel_idx) = self.atlas_selected_frame {
                                        if let Some(frame) = meta.frames.get(sel_idx) {
                                            let sel_rect = Rect::from_min_size(
                                                Pos2::new(
                                                    rect.left() + frame.rect.x as f32 * zoom,
                                                    rect.top() + frame.rect.y as f32 * zoom,
                                                ),
                                                Vec2::new(
                                                    frame.rect.w as f32 * zoom,
                                                    frame.rect.h as f32 * zoom,
                                                ),
                                            );
                                            ui.painter().rect_filled(
                                                sel_rect,
                                                CornerRadius::ZERO,
                                                theme::ACCENT.gamma_multiply(0.18),
                                            );
                                            ui.painter().rect_stroke(
                                                sel_rect,
                                                CornerRadius::ZERO,
                                                Stroke::new(2.0, theme::ACCENT),
                                                egui::StrokeKind::Inside,
                                            );
                                        }
                                    }

                                    if resp.clicked() {
                                        if let Some(pos) = resp.interact_pointer_pos() {
                                            let px = (pos.x - rect.left()) / zoom;
                                            let py = (pos.y - rect.top()) / zoom;
                                            clicked_frame = meta.frames.iter().position(|f| {
                                                px >= f.rect.x as f32
                                                    && px < f.rect.x.saturating_add(f.rect.w) as f32
                                                    && py >= f.rect.y as f32
                                                    && py < f.rect.y.saturating_add(f.rect.h) as f32
                                            });
                                        }
                                    }
                                }
                            });
                        if clicked_frame.is_some() {
                            self.atlas_selected_frame = clicked_frame;
                        }
                    });
                });

            ui.add_space(6.0);

            // 3. Right Frame Inspector panel
            egui::Frame::new()
                .fill(theme::BG_CARD)
                .stroke(Stroke::new(1.0, theme::BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(Margin::same(10))
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(insp_w - 20.0);
                        ui.set_min_height(avail_h - 16.0);

                        let frames_len = self
                            .loaded_atlas
                            .as_ref()
                            .and_then(|a| a.meta.as_ref())
                            .map_or(0, |m| m.frames.len());

                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new("FRAME INSPECTOR")
                                    .font(theme::font_mono_bold(11.0))
                                    .color(theme::TEXT_MUTED),
                            );
                            if frames_len > 0 {
                                if ui.small_button("<").clicked() {
                                    self.atlas_selected_frame = Some(match self.atlas_selected_frame {
                                        Some(0) | None => frames_len.saturating_sub(1),
                                        Some(i) => i.saturating_sub(1),
                                    });
                                }
                                if ui.small_button(">").clicked() {
                                    self.atlas_selected_frame = Some(match self.atlas_selected_frame {
                                        Some(i) => (i + 1) % frames_len,
                                        None => 0,
                                    });
                                }
                            }
                        });
                        ui.separator();

                        let selected_frame = self
                            .loaded_atlas
                            .as_ref()
                            .and_then(|a| a.meta.as_ref())
                            .and_then(|m| self.atlas_selected_frame.and_then(|i| m.frames.get(i)))
                            .cloned();

                        if let Some(f) = selected_frame {
                            egui::Grid::new(scope_id.with("atlas_frame_meta_grid"))
                                .num_columns(2)
                                .spacing([8.0, 4.0])
                                .show(ui, |ui| {
                                    ui.label(RichText::new("frame_id").color(theme::TEXT_MUTED));
                                    ui.label(
                                        RichText::new(f.frame_id.to_string())
                                            .font(theme::font_mono_bold(11.0))
                                            .color(theme::ACCENT_TEXT),
                                    );
                                    ui.end_row();

                                    ui.label(RichText::new("rect").color(theme::TEXT_MUTED));
                                    ui.label(
                                        RichText::new(format!(
                                            "{},{},{}×{}",
                                            f.rect.x, f.rect.y, f.rect.w, f.rect.h
                                        ))
                                        .font(theme::font_mono_bold(11.0))
                                        .color(theme::TEXT_PRIMARY),
                                    );
                                    ui.end_row();

                                    ui.label(RichText::new("section").color(theme::TEXT_MUTED));
                                    ui.label(
                                        RichText::new(f.section.to_string())
                                            .font(theme::font_mono_bold(11.0))
                                            .color(theme::TEXT_PRIMARY),
                                    );
                                    ui.end_row();

                                    ui.label(RichText::new("legacy_index").color(theme::TEXT_MUTED));
                                    ui.label(
                                        RichText::new(f.legacy_index.to_string())
                                            .font(theme::font_mono_bold(11.0))
                                            .color(theme::TEXT_PRIMARY),
                                    );
                                    ui.end_row();
                                });
                        } else {
                            ui.label(
                                RichText::new("Click any frame on the atlas or use < / > to inspect metadata.")
                                    .font(FontId::proportional(11.0))
                                    .color(theme::TEXT_MUTED),
                            );
                        }
                    });
                });
        });
    }

    fn load_atlas_preview(&mut self, ctx: &egui::Context, path: &Path, toast: &mut Option<String>) {
        let img = match image::open(path) {
            Ok(i) => i.into_rgba8(),
            Err(err) => {
                *toast = Some(format!("Failed to open image {}: {err}", path.display()));
                return;
            }
        };
        let size = [img.width() as usize, img.height() as usize];
        let color_img = ColorImage::from_rgba_unmultiplied(size, img.as_raw());
        let name = path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("atlas")
            .to_string();
        let texture = ctx.load_texture(
            format!("modern_atlas_{name}"),
            color_img,
            TextureOptions::NEAREST,
        );

        let meta_path = path.with_extension("atlas.json");
        let meta = fs::read_to_string(&meta_path)
            .ok()
            .and_then(|raw| serde_json::from_str::<SpriteAtlasMeta>(&raw).ok());

        self.atlas_selected_frame = meta.as_ref().and_then(|m| (!m.frames.is_empty()).then_some(0));
        self.loaded_atlas = Some(LoadedAtlas {
            name,
            image_path: path.to_path_buf(),
            meta,
            texture,
            size,
        });
    }
}

fn collect_atlas_images_recursive(dir: &Path, out: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let p = entry.path();
        if p.is_dir() {
            collect_atlas_images_recursive(&p, out);
        } else if p.is_file() {
            let ext = p
                .extension()
                .and_then(|e| e.to_str())
                .map(str::to_ascii_lowercase);
            if matches!(ext.as_deref(), Some("png" | "webp")) {
                out.push(p);
            }
        }
    }
}

fn vis_badge_text(v: Visibility) -> RichText {
    let col = match v {
        Visibility::Client => theme::ACCENT_TEXT,
        Visibility::Web => theme::SKY,
        Visibility::Server => theme::AMBER,
        Visibility::Staff => theme::DANGER,
        Visibility::Embargo => theme::TEXT_MUTED,
    };
    RichText::new(v.label()).color(col)
}

fn vis_short_tag(v: Visibility) -> (&'static str, Color32) {
    match v {
        Visibility::Client => ("C", theme::ACCENT_TEXT),
        Visibility::Web => ("W", theme::SKY),
        Visibility::Server => ("S", theme::AMBER),
        Visibility::Staff => ("St", theme::DANGER),
        Visibility::Embargo => ("E", theme::TEXT_MUTED),
    }
}

fn parse_inline_json_value(raw: &str) -> Value {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Value::String(String::new());
    }
    if let Ok(parsed) = serde_json::from_str::<Value>(trimmed) {
        return parsed;
    }
    Value::String(raw.to_string())
}

fn find_preferred_field(fields: &BTreeSet<String>, candidates: &[&str]) -> Option<String> {
    for &cand in candidates {
        if let Some(found) = fields.iter().find(|f| f.eq_ignore_ascii_case(cand)) {
            return Some(found.clone());
        }
    }
    None
}

fn column_priority(name: &str) -> (u8, u8) {
    let lower = name.to_ascii_lowercase();
    let is_placeholder = name.starts_with('_')
        || lower.starts_with("unk")
        || lower.starts_with("field")
        || lower.starts_with("col")
        || lower.starts_with("pad")
        || lower.starts_with("reserved");
    if is_placeholder {
        return (2, 255);
    }
    let rank = match lower.as_str() {
        "level" | "lvlim" | "m_nlevel" | "nlevel" | "m_nlvlim" => 0,
        "model" | "m_strmodel" | "strmodel" => 1,
        "iconid" | "m_niconidx" | "niconidx" | "icon" => 2,
        "grade" | "m_ngrade" | "kind" | "type" | "race" | "m_strcivil" => 3,
        "price" | "stdprice" | "m_nstdprice" | "money" | "fee_currency" => 4,
        _ => 10,
    };
    if rank < 10 {
        (0, rank)
    } else {
        (1, 0)
    }
}

fn estimate_column_width(name: &str) -> f32 {
    let lower = name.to_ascii_lowercase();
    if lower.contains("desc") || lower.contains("text") || lower.contains("msg") {
        200.0
    } else if lower.contains("model") || lower.contains("name") || lower.contains("code") {
        130.0
    } else if lower.contains("material") || lower.contains("eff") || lower.contains("param") {
        140.0
    } else {
        let by_chars = (name.len() as f32) * 7.5 + 42.0;
        by_chars.clamp(92.0, 156.0)
    }
}

fn extract_code_from_row<'a>(row: &'a CanonicalRow, preferred: Option<&str>) -> Option<&'a str> {
    if let Some(p) = preferred {
        if let Some(s) = row.fields.get(p).and_then(Value::as_str) {
            return Some(s);
        }
    }
    for key in ["code", "Code", "m_strCode", "strCode"] {
        if let Some(s) = row.fields.get(key).and_then(Value::as_str) {
            return Some(s);
        }
    }
    None
}

fn extract_name_from_row(row: &CanonicalRow, preferred: Option<&str>) -> String {
    if let Some(p) = preferred {
        if let Some(s) = row.fields.get(p).and_then(Value::as_str) {
            if !s.is_empty() {
                return s.to_string();
            }
        }
    }
    for key in [
        "name",
        "Name",
        "m_strName",
        "strName",
        "display_name",
        "eng_name",
        "m_strKorName",
        "text",
    ] {
        if let Some(s) = row.fields.get(key).and_then(Value::as_str) {
            if !s.is_empty() {
                return s.to_string();
            }
        }
    }
    for s in row.extra_strings.values() {
        if !s.is_empty() {
            return s.clone();
        }
    }
    String::new()
}

fn value_matches_query(v: &Value, q_lower: &str) -> bool {
    match v {
        Value::Null => false,
        Value::Bool(b) => (if *b { "true" } else { "false" }).contains(q_lower),
        Value::Number(n) => n.to_string().contains(q_lower),
        Value::String(s) => s.to_ascii_lowercase().contains(q_lower),
        Value::Array(arr) => arr.iter().any(|item| value_matches_query(item, q_lower)),
        Value::Object(map) => map.values().any(|item| value_matches_query(item, q_lower)),
    }
}

fn compact_json_preview(v: &Value) -> String {
    match v {
        Value::String(s) => s.clone(),
        other => other.to_string(),
    }
}

fn compare_json_values(a: Option<&Value>, b: Option<&Value>) -> Ordering {
    match (a, b) {
        (None, None) | (Some(Value::Null), Some(Value::Null)) => Ordering::Equal,
        (None | Some(Value::Null), Some(_)) => Ordering::Greater,
        (Some(_), None | Some(Value::Null)) => Ordering::Less,
        (Some(Value::Number(na)), Some(Value::Number(nb))) => {
            let fa = na.as_f64().unwrap_or(0.0);
            let fb = nb.as_f64().unwrap_or(0.0);
            fa.partial_cmp(&fb).unwrap_or(Ordering::Equal)
        }
        (Some(Value::String(sa)), Some(Value::String(sb))) => {
            sa.to_ascii_lowercase().cmp(&sb.to_ascii_lowercase())
        }
        (Some(Value::Bool(ba)), Some(Value::Bool(bb))) => ba.cmp(bb),
        (Some(va), Some(vb)) => va.to_string().cmp(&vb.to_string()),
    }
}
