pub mod explorer;
pub mod grid;
pub mod importer_ui;
pub mod inspector;
pub mod localize_ui;
pub mod panels;

use crate::emblems;
use crate::theme::{
    format_count, pretty_path, ACCENT, ACCENT_TEXT, AMBER, BEVEL_TOP, BG_CANVAS, BG_CARD, BG_MAIN,
    BG_PANEL_SUB, BG_SIDEBAR, BORDER, BORDER_LIGHT, SUCCESS, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY,
    TEXT_SECONDARY,
};
use crate::widgets::{
    studio_btn, studio_icon_btn, studio_menu_btn, studio_status_chip, toolbar_divider,
    ButtonVariant, StudioIcon,
};
use eframe::egui::{self, Align, Key, Layout, RichText, Stroke, Ui};
use explorer::{draw_explorer, ExplorerAction, ExplorerState};
use grid::{
    clipboard_get_text, clipboard_set_text, copy_selection_to_clipboard, draw_grid,
    read_cell_string, GridAction, GridState, OpenTab,
};
use importer_ui::{draw_importer_modal, ImporterAction, ImporterModalState, ImporterTab};
use inspector::{draw_inspector, InspectorAction, InspectorState};
use localize_ui::{
    active_dst_encoding, draw_localize_modal, LocalizeAction, LocalizeModalState, LocalizeTab,
};
use panels::{
    draw_bottom_panel, draw_parser_modals, BottomTab, ItemVersionModal, PanelAction, PanelsState,
    SyncPreviewModal, WorkbookReviewModal, WorkbookReviewSource, WorkbookScopeFilter,
};
use std::path::{Path, PathBuf};
use std::sync::mpsc::{self, Receiver};
use synaptix_core::{AppSettings, WorkspacePaths};
use synaptix_parser::extended_importer::{
    self, ExtendedApplyReport, ExtendedScanResult,
};
use synaptix_parser::health::{self, HealthReport};
use synaptix_parser::inspector::{self as parser_inspector, RowInspection};
use synaptix_parser::item_importer::{self, DonorScanResult, ImportApplyReport};
use synaptix_parser::item_version::{self, ItemFormatVersion};
use synaptix_parser::joins::{self, JoinedColumnMeta};
use synaptix_parser::layout::Layout as DocLayout;
use synaptix_parser::localize::{
    self, BatchLocaleSyncReport, CloneLocaleReport, HarvestReport, LocalizationApplyResult,
    LocalizationPreview, OfflineTranslator, PackExportReport, TranslationMemory,
};
use synaptix_parser::workbook_api::{
    self, WorkbookBatchApplyResult, WorkbookBatchExportReport, WorkbookBatchPreview,
    WorkbookExportReport, WorkbookImportPreview, WorkbookImportResult, WorkbookTarget,
};
use synaptix_parser::workspace::{
    discover_default_workspace_for, is_nd_item_doc, norm_path, PairChip, ParserWorkspace,
    SubjectGroup, SyncPlan, WsFile,
};

#[allow(clippy::large_enum_variant)]
enum BgPayload {
    FolderLoaded {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        locales: Vec<String>,
        err: Option<String>,
        folder: PathBuf,
    },
    AllFilesOpened {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        opened: usize,
    },
    HealthChecked {
        ws: ParserWorkspace,
        report: HealthReport,
    },
    ExportedAllWorkbooks {
        ws: ParserWorkspace,
        report: WorkbookBatchExportReport,
    },
    PreviewedImportAll {
        ws: ParserWorkspace,
        dir: PathBuf,
        preview: WorkbookBatchPreview,
    },
    AppliedImportAll {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        result: WorkbookBatchApplyResult,
    },
    PreviewedImportSingle {
        ws: ParserWorkspace,
        target: WorkbookTarget,
        xlsx_path: PathBuf,
        preview: Result<WorkbookImportPreview, String>,
    },
    AppliedImportSingle {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        result: Result<WorkbookImportResult, String>,
    },
    SyncedPreview {
        ws: ParserWorkspace,
        doc_path: PathBuf,
        table_idx: usize,
        plan: Result<SyncPlan, String>,
    },
    ClonedLocale {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        locales: Vec<String>,
        result: Result<CloneLocaleReport, String>,
    },
    HarvestedTm {
        ws: ParserWorkspace,
        result: Result<(TranslationMemory, HarvestReport), String>,
    },
    BatchSyncedLocales {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        locales: Vec<String>,
        result: Result<BatchLocaleSyncReport, String>,
    },
    AutoTranslatedPreview {
        ws: ParserWorkspace,
        result: Result<LocalizationPreview, String>,
    },
    ExportedLocPack {
        ws: ParserWorkspace,
        result: Result<PackExportReport, String>,
    },
    ImportedLocPackPreview {
        ws: ParserWorkspace,
        result: Result<LocalizationPreview, String>,
    },
    AppliedLocPreview {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        result: Result<LocalizationApplyResult, String>,
    },
    DonorScanned {
        ws: ParserWorkspace,
        result: Result<DonorScanResult, String>,
        ext_result: Result<ExtendedScanResult, String>,
    },
    DonorImported {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        result: Result<ImportApplyReport, String>,
    },
    ExtendedImported {
        ws: ParserWorkspace,
        catalog: Vec<SubjectGroup>,
        result: Result<ExtendedApplyReport, String>,
    },
}

pub struct ParserStudioView {
    ws: Option<ParserWorkspace>,
    bg_rx: Option<Receiver<BgPayload>>,
    busy_label: Option<String>,

    cached_catalog: Vec<SubjectGroup>,
    cached_files: Vec<WsFile>,
    cached_locales: Vec<String>,
    cached_root_label: String,
    cached_folder_side: String,
    initial_locale: String,

    active_doc: Option<PathBuf>,
    active_table: usize,
    open_tabs: Vec<(PathBuf, usize)>,
    live_sync_enabled: bool,
    joined_metas: Vec<JoinedColumnMeta>,
    cached_pairs: Vec<PairChip>,
    cached_inspection: Option<RowInspection>,
    inspection_key: Option<(PathBuf, usize, usize, usize, u64)>,
    edit_revision: u64,
    inspector_spr_path: Option<PathBuf>,
    inspector_spr_doc: Option<synaptix_sprite::SpriteDocument>,
    inspector_icon_cache: Option<((String, u32), Option<egui::TextureHandle>)>,
    pending_sprite_jump: Option<(PathBuf, usize, usize)>,

    explorer_state: ExplorerState,
    grid_state: GridState,
    inspector_state: InspectorState,
    panels_state: PanelsState,
    localize_state: LocalizeModalState,
    importer_state: ImporterModalState,

    pending_open_folder: Option<PathBuf>,
    pending_autotest_table: Option<String>,
    pending_autotest_locale: Option<String>,
    pending_autotest_localize_modal: bool,
    pending_autotest_importer: bool,
    last_opened_folder: Option<PathBuf>,
}

impl ParserStudioView {
    pub fn new(settings: &AppSettings, paths: &WorkspacePaths) -> Self {
        let mut view = Self {
            ws: Some(ParserWorkspace::new()),
            bg_rx: None,
            busy_label: None,
            cached_catalog: Vec::new(),
            cached_files: Vec::new(),
            cached_locales: Vec::new(),
            cached_root_label: String::new(),
            cached_folder_side: String::new(),
            initial_locale: settings.parser_locale.clone(),
            active_doc: None,
            active_table: 0,
            open_tabs: Vec::new(),
            live_sync_enabled: true,
            joined_metas: Vec::new(),
            cached_pairs: Vec::new(),
            cached_inspection: None,
            inspection_key: None,
            edit_revision: 0,
            inspector_spr_path: None,
            inspector_spr_doc: None,
            inspector_icon_cache: None,
            pending_sprite_jump: None,
            explorer_state: ExplorerState::default(),
            grid_state: GridState::default(),
            inspector_state: InspectorState::default(),
            panels_state: PanelsState::default(),
            localize_state: LocalizeModalState::default(),
            importer_state: ImporterModalState::default(),
            pending_open_folder: None,
            pending_autotest_table: None,
            pending_autotest_locale: None,
            pending_autotest_localize_modal: false,
            pending_autotest_importer: std::env::var("SYNAPTIX_AUTOTEST_IMPORTER").as_deref()
                == Ok("1"),
            last_opened_folder: None,
        };

        if std::env::var_os("SYNAPTIX_AUTOTEST_PARSER_DIR").is_none() {
            if let Some(dir) = discover_default_workspace_for(
                settings.last_parser_dir_for(paths.version),
                &paths.parser_output_dir,
            ) {
                view.open_folder(&dir);
            }
        }
        view
    }

    pub fn switch_version(&mut self, settings: &AppSettings, paths: &WorkspacePaths) {
        if let Some(dir) = discover_default_workspace_for(
            settings.last_parser_dir_for(paths.version),
            &paths.parser_output_dir,
        ) {
            self.open_folder(&dir);
        }
    }

    pub fn open_folder(&mut self, folder: &Path) {
        if self.bg_rx.is_some() {
            self.pending_open_folder = Some(folder.to_path_buf());
            return;
        }
        let Some(mut ws) = self.ws.take() else {
            self.pending_open_folder = Some(folder.to_path_buf());
            return;
        };
        let folder_buf = folder.to_path_buf();
        let loc = self.initial_locale.clone();
        let (tx, rx) = mpsc::channel();
        self.bg_rx = Some(rx);
        self.busy_label = Some(format!(
            "Loading workspace {}...",
            folder_buf
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or("")
        ));
        std::thread::spawn(move || {
            ws.locale = loc;
            let err = ws.open_folder(&folder_buf).err();
            ws.attach_links();
            let catalog = ws.catalog();
            let locales = ws.locales();
            let _ = tx.send(BgPayload::FolderLoaded {
                ws,
                catalog,
                locales,
                err,
                folder: folder_buf,
            });
        });
    }

    pub fn open_table_by_name(&mut self, name: &str) {
        self.pending_autotest_table = Some(name.to_string());
        self.try_open_pending_autotest_table();
    }

    pub fn set_inspector_open(&mut self, open: bool) {
        self.inspector_state.open = open;
        self.inspection_key = None;
    }

    pub fn open_command_palette(&mut self) {
        self.panels_state.command_palette_open = true;
        self.panels_state.command_filter.clear();
    }

    pub fn take_sprite_jump(&mut self) -> Option<(PathBuf, usize, usize)> {
        self.pending_sprite_jump.take()
    }

    pub fn set_pending_autotest_locale(&mut self, locale: String) {
        self.pending_autotest_locale = Some(locale);
    }

    pub fn set_pending_autotest_localize_modal(&mut self, open: bool) {
        self.pending_autotest_localize_modal = open;
    }

    pub fn is_workspace_loaded(&self) -> bool {
        self.bg_rx.is_none() && self.ws.as_ref().is_some_and(|w| w.root.is_some())
    }

    pub fn trigger_autotest_audit(&mut self) {
        self.panels_state.bottom_open = true;
        self.panels_state.bottom_tab = BottomTab::HealthCheck;
        self.spawn_health_check();
    }

    pub fn is_audit_ready(&self) -> bool {
        self.bg_rx.is_none() && self.panels_state.health_report.is_some()
    }

    pub fn is_importer_ready(&self) -> bool {
        self.importer_state.open
            && self.importer_state.scan.is_some()
            && self.bg_rx.is_none()
    }

    pub fn is_table_loaded(&self, target_name: Option<&str>) -> bool {
        if self.bg_rx.is_some() {
            return false;
        }
        let Some(ref ws) = self.ws else {
            return false;
        };
        let Some(ref dp) = self.active_doc else {
            return false;
        };
        let Some(doc) = ws.doc(dp) else {
            return false;
        };
        let Some(tbl) = doc.tables.get(self.active_table) else {
            return false;
        };
        if let Some(target) = target_name {
            let t_low = tbl.name.to_ascii_lowercase();
            let q_low = target.trim().to_ascii_lowercase();
            (t_low == q_low || t_low.starts_with(&q_low) || t_low.contains(&q_low))
                && self.pending_autotest_table.is_none()
        } else {
            true
        }
    }

    fn try_open_pending_autotest_table(&mut self) {
        let Some(target) = self.pending_autotest_table.clone() else {
            return;
        };
        if self.ws.is_none() {
            return;
        }
        let q_low = target.trim().to_ascii_lowercase();
        let mut exact: Option<(PathBuf, usize)> = None;
        let mut prefix: Option<(PathBuf, usize)> = None;
        let mut substr: Option<(PathBuf, usize)> = None;
        for g in &self.cached_catalog {
            for t in &g.tables {
                let name_low = t.name.to_ascii_lowercase();
                if name_low == q_low {
                    exact = Some((t.doc_path.clone(), t.table_idx));
                    break;
                } else if prefix.is_none() && name_low.starts_with(&q_low) {
                    prefix = Some((t.doc_path.clone(), t.table_idx));
                } else if substr.is_none() && name_low.contains(&q_low) {
                    substr = Some((t.doc_path.clone(), t.table_idx));
                }
            }
            if exact.is_some() {
                break;
            }
        }
        if let Some((dp, ti)) = exact.or(prefix).or(substr) {
            self.pending_autotest_table = None;
            self.select_table(dp, ti);
            self.grid_state.sel_anchor = Some((0, 0));
            self.grid_state.sel_cursor = Some((0, 0));
        }
    }

    fn select_table(&mut self, doc_path: PathBuf, table_idx: usize) {
        let np = norm_path(&doc_path);
        let Some(ref mut ws) = self.ws else {
            return;
        };
        if ws.doc(&np).is_none() && ws.open_file(&np).is_err() {
            return;
        }
        self.active_doc = Some(np.clone());
        self.active_table = table_idx;
        if !self.open_tabs.iter().any(|(p, ti)| *p == np && *ti == table_idx) {
            self.open_tabs.push((np.clone(), table_idx));
        }
        self.grid_state = GridState::default();
        self.joined_metas = joins::apply_joins(ws, &np, table_idx).unwrap_or_default();
        self.cached_pairs = ws.pairs_of(&np, table_idx);
        self.inspection_key = None;
        self.cached_inspection = None;
        self.refresh_catalog_cache();
    }

    fn refresh_catalog_cache(&mut self) {
        if let Some(ref mut ws) = self.ws {
            self.cached_catalog = ws.catalog();
            self.cached_files = ws.files.clone();
            self.cached_locales = ws.locales();
            self.cached_root_label = ws
                .root
                .as_ref()
                .map(|p| pretty_path(&p.display().to_string()))
                .unwrap_or_default();
            self.cached_folder_side = ws.folder_side.clone();
        }
    }

    fn poll_bg(&mut self, ctx: &egui::Context, settings: &mut AppSettings, toast: &mut Option<String>) {
        let Some(rx) = &self.bg_rx else {
            return;
        };
        match rx.try_recv() {
            Ok(payload) => {
                self.bg_rx = None;
                self.busy_label = None;
                match payload {
                    BgPayload::FolderLoaded {
                        mut ws,
                        mut catalog,
                        mut locales,
                        err,
                        folder,
                    } => {
                        if let Some(auto_loc) = self.pending_autotest_locale.take() {
                            self.initial_locale = auto_loc.clone();
                            ws.set_locale(&auto_loc);
                            catalog = ws.catalog();
                            locales = ws.locales();
                        }
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.cached_locales = locales;
                        self.cached_root_label = ws
                            .root
                            .as_ref()
                            .map(|p| pretty_path(&p.display().to_string()))
                            .unwrap_or_default();
                        self.cached_folder_side = ws.folder_side.clone();
                        self.last_opened_folder = Some(folder.clone());
                        settings.set_last_parser_dir_for(
                            settings.studio_version(),
                            pretty_path(&folder.display().to_string()),
                        );
                        let _ = settings.save();
                        if !ws.locale.is_empty() {
                            self.localize_state.dst_locale = ws.locale.clone();
                        }
                        self.ws = Some(ws);
                        self.active_doc = None;
                        self.active_table = 0;
                        self.open_tabs.clear();
                        self.joined_metas.clear();
                        self.cached_pairs.clear();
                        self.cached_inspection = None;
                        self.inspection_key = None;

                        if let Some(e) = err {
                            *toast = Some(format!("Workspace warning: {e}"));
                        } else {
                            *toast = Some(format!("Loaded workspace: {}", self.cached_root_label));
                        }

                        if self.pending_autotest_table.is_some() {
                            self.try_open_pending_autotest_table();
                        } else if let Some(first) = self
                            .cached_catalog
                            .iter()
                            .flat_map(|g| g.tables.iter())
                            .next()
                            .cloned()
                        {
                            self.select_table(first.doc_path, first.table_idx);
                        }

                        if self.pending_autotest_localize_modal {
                            self.pending_autotest_localize_modal = false;
                            self.localize_state.open = true;
                        }
                        if self.pending_autotest_importer {
                            self.pending_autotest_importer = false;
                            self.open_importer_modal();
                        }
                    }
                    BgPayload::AllFilesOpened {
                        ws,
                        catalog,
                        opened,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        *toast = Some(format!("Opened {opened} workspace file(s)."));
                        if !self.panels_state.find_query.trim().is_empty() {
                            self.run_find_everywhere();
                        }
                    }
                    BgPayload::HealthChecked { ws, report } => {
                        self.ws = Some(ws);
                        self.panels_state.bottom_open = true;
                        self.panels_state.bottom_tab = BottomTab::HealthCheck;
                        *toast = Some(format!(
                            "Health Check complete: {} good, {} issue(s).",
                            report.good_count, report.problem_count
                        ));
                        self.panels_state.health_report = Some(report);
                    }
                    BgPayload::ExportedAllWorkbooks { ws, report } => {
                        self.ws = Some(ws);
                        *toast = Some(format!(
                            "Exported {}/{} workbooks ({} rows, {} drift).",
                            report.exported, report.total_targets, report.rows, report.drift
                        ));
                    }
                    BgPayload::PreviewedImportAll { ws, dir, preview } => {
                        self.ws = Some(ws);
                        self.panels_state.workbook_review = Some(WorkbookReviewModal {
                            title: format!(
                                "Import All Workbooks ({} table(s))",
                                preview.tables_with_changes.len()
                            ),
                            source: WorkbookReviewSource::All {
                                workbook_dir: dir,
                            },
                            preview: preview.merged,
                            scope_filter: WorkbookScopeFilter::All,
                            delete_missing: false,
                        });
                    }
                    BgPayload::AppliedImportAll {
                        ws,
                        catalog,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        self.panels_state.workbook_review = None;
                        self.rejoin_active();
                        *toast = Some(format!(
                            "Imported all: {} cells, +{} rows, -{} rows, {} file(s) saved.",
                            result.cells,
                            result.added,
                            result.deleted,
                            result.saved.len()
                        ));
                    }
                    BgPayload::PreviewedImportSingle {
                        ws,
                        target,
                        xlsx_path,
                        preview,
                    } => {
                        self.ws = Some(ws);
                        match preview {
                            Ok(p) => {
                                self.panels_state.workbook_review = Some(WorkbookReviewModal {
                                    title: format!("Workbook Review: {}", target.table),
                                    source: WorkbookReviewSource::Single { target, xlsx_path },
                                    preview: p,
                                    scope_filter: WorkbookScopeFilter::All,
                                    delete_missing: false,
                                });
                            }
                            Err(e) => {
                                *toast = Some(format!("Workbook preview failed: {e}"));
                            }
                        }
                    }
                    BgPayload::AppliedImportSingle {
                        ws,
                        catalog,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        self.panels_state.workbook_review = None;
                        self.rejoin_active();
                        match result {
                            Ok(r) => {
                                *toast = Some(format!(
                                    "Applied workbook: {} saved file(s).",
                                    r.saved.len()
                                ));
                            }
                            Err(e) => {
                                *toast = Some(format!("Workbook import failed: {e}"));
                            }
                        }
                    }
                    BgPayload::SyncedPreview {
                        ws,
                        doc_path,
                        table_idx,
                        plan,
                    } => {
                        self.ws = Some(ws);
                        match plan {
                            Ok(p) => {
                                self.panels_state.sync_preview = Some(SyncPreviewModal {
                                    doc_path,
                                    table_idx,
                                    plan: p,
                                });
                            }
                            Err(e) => {
                                *toast = Some(format!("Sync preview failed: {e}"));
                            }
                        }
                    }
                    BgPayload::ClonedLocale {
                        mut ws,
                        catalog,
                        locales,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.cached_locales = locales;
                        match result {
                            Ok(rep) => {
                                ws.set_locale(&rep.dst_locale);
                                self.initial_locale = rep.dst_locale.clone();
                                self.localize_state.dst_locale = rep.dst_locale.clone();
                                self.localize_state.new_locale_open = false;
                                let msg = format!(
                                    "Cloned {} -> {} ({} file(s){}).",
                                    rep.src_locale,
                                    rep.dst_locale,
                                    rep.files_copied,
                                    if rep.font_updated { ", font.ini updated" } else { "" }
                                );
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                                self.ws = Some(ws);
                                self.refresh_catalog_cache();
                                self.rejoin_active();
                            }
                            Err(e) => {
                                self.ws = Some(ws);
                                self.localize_state.status_note = format!("Clone failed: {e}");
                                *toast = Some(format!("Clone locale failed: {e}"));
                            }
                        }
                    }
                    BgPayload::HarvestedTm { ws, result } => {
                        self.ws = Some(ws);
                        match result {
                            Ok((tm, rep)) => {
                                for (k, v) in tm.entries {
                                    self.localize_state.translator.tm.entries.entry(k).or_insert(v);
                                }
                                let msg = format!(
                                    "Harvested {} pair(s) from {} file(s). Total TM: {}.",
                                    rep.pairs_harvested,
                                    rep.files_paired,
                                    self.localize_state.translator.tm.len()
                                );
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Harvest failed: {e}");
                                *toast = Some(format!("Harvest TM failed: {e}"));
                            }
                        }
                    }
                    BgPayload::BatchSyncedLocales {
                        ws,
                        catalog,
                        locales,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.cached_locales = locales;
                        self.ws = Some(ws);
                        match result {
                            Ok(rep) => {
                                let msg = format!(
                                    "Batch synced {} locale(s): {} cloned, {} row(s) synced, {} cell(s) translated.",
                                    rep.locales_processed.len(),
                                    rep.files_cloned,
                                    rep.rows_synced,
                                    rep.cells_translated
                                );
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                                self.refresh_catalog_cache();
                                self.rejoin_active();
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Batch sync failed: {e}");
                                *toast = Some(format!("Batch sync failed: {e}"));
                            }
                        }
                    }
                    BgPayload::AutoTranslatedPreview { ws, result } => {
                        self.ws = Some(ws);
                        match result {
                            Ok(prev) => {
                                let msg = format!(
                                    "Preview ready: {} valid, {} error(s).",
                                    prev.valid_count, prev.error_count
                                );
                                self.localize_state.preview = Some(prev);
                                self.localize_state.sub_tab = LocalizeTab::ReviewAndApply;
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Auto-translate failed: {e}");
                                *toast = Some(format!("Auto-translate failed: {e}"));
                            }
                        }
                    }
                    BgPayload::ExportedLocPack { ws, result } => {
                        self.ws = Some(ws);
                        match result {
                            Ok(rep) => {
                                let msg = format!(
                                    "Exported {} unique string(s) ({} occurrences) to {}.",
                                    rep.unique_rows,
                                    rep.total_occurrences,
                                    rep.out_path.display()
                                );
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Export failed: {e}");
                                *toast = Some(format!("Pack export failed: {e}"));
                            }
                        }
                    }
                    BgPayload::ImportedLocPackPreview { ws, result } => {
                        self.ws = Some(ws);
                        match result {
                            Ok(prev) => {
                                let msg = format!(
                                    "Pack preview: {} valid, {} error(s).",
                                    prev.valid_count, prev.error_count
                                );
                                self.localize_state.preview = Some(prev);
                                self.localize_state.sub_tab = LocalizeTab::ReviewAndApply;
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Pack import failed: {e}");
                                *toast = Some(format!("Pack import failed: {e}"));
                            }
                        }
                    }
                    BgPayload::AppliedLocPreview {
                        ws,
                        catalog,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        self.rejoin_active();
                        match result {
                            Ok(res) => {
                                let msg = format!(
                                    "Applied {} cell(s) across {} file(s) with backup ({} skipped).",
                                    res.cells_applied, res.files_saved, res.cells_skipped
                                );
                                self.localize_state.status_note = msg.clone();
                                *toast = Some(msg);
                            }
                            Err(e) => {
                                self.localize_state.status_note = format!("Apply failed: {e}");
                                *toast = Some(format!("Apply localization failed: {e}"));
                            }
                        }
                    }
                    BgPayload::DonorScanned {
                        ws,
                        result,
                        ext_result,
                    } => {
                        self.ws = Some(ws);
                        let mut item_msg: Option<String> = None;
                        let mut ext_msg: Option<String> = None;
                        let mut had_err: Option<String> = None;

                        match result {
                            Ok(sc) => {
                                let cnt = sc.candidates.len();
                                if let Some(first_cat) = sc
                                    .categories
                                    .iter()
                                    .find(|c| {
                                        c.table_idx == self.importer_state.selected_category
                                            && c.new_count > 0
                                    })
                                    .or_else(|| sc.categories.iter().find(|c| c.new_count > 0))
                                {
                                    self.importer_state.selected_category = first_cat.table_idx;
                                }
                                self.importer_state.icon_textures.clear();
                                self.importer_state.donor_spr = sc
                                    .donor_item_spr
                                    .as_deref()
                                    .and_then(|p| synaptix_sprite::open_item_spr_lazy(p).ok());
                                if self.importer_state.base_item_spr.as_os_str().is_empty() {
                                    if let Some(ref tgt_spr) = sc.target_item_spr {
                                        self.importer_state.base_item_spr = tgt_spr.clone();
                                    }
                                }
                                self.importer_state.scan = Some(sc);
                                item_msg = Some(format!("{cnt} new item(s)"));
                            }
                            Err(e) => had_err = Some(format!("Donor scan failed: {e}")),
                        }

                        match ext_result {
                            Ok(ext_sc) => {
                                let ext_cnt = ext_sc.candidates.len();
                                if let Some(first_dom) = ext_sc
                                    .summaries
                                    .iter()
                                    .find(|s| {
                                        s.domain == self.importer_state.ext_domain && s.new_count > 0
                                    })
                                    .or_else(|| ext_sc.summaries.iter().find(|s| s.new_count > 0))
                                {
                                    self.importer_state.ext_domain = first_dom.domain;
                                }
                                self.importer_state.ext_scan = Some(ext_sc);
                                ext_msg = Some(format!("{ext_cnt} extended"));
                            }
                            Err(e) => {
                                if had_err.is_none() {
                                    had_err = Some(format!("Extended scan warning: {e}"));
                                }
                            }
                        }

                        if let Some(e) = had_err {
                            *toast = Some(e);
                        } else if let (Some(im), Some(em)) = (item_msg, ext_msg) {
                            *toast = Some(format!("Scanned donor: {im}, {em} found."));
                        }
                    }
                    BgPayload::DonorImported {
                        ws,
                        catalog,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        self.rejoin_active();
                        match result {
                            Ok(rep) => {
                                *toast = Some(format!(
                                    "Imported {} item(s) -> {} Client table(s), {} Server file(s). Click Save All to write.",
                                    rep.imported_items,
                                    rep.client_tables_updated,
                                    rep.server_files_updated.len()
                                ));
                                self.importer_state.last_report = Some(rep);
                                self.importer_state.selected_keys.clear();
                            }
                            Err(e) => *toast = Some(format!("Item import failed: {e}")),
                        }
                    }
                    BgPayload::ExtendedImported {
                        ws,
                        catalog,
                        result,
                    } => {
                        self.cached_catalog = catalog;
                        self.cached_files = ws.files.clone();
                        self.ws = Some(ws);
                        self.rejoin_active();
                        match result {
                            Ok(rep) => {
                                *toast = Some(format!(
                                    "Imported {} extended entry(s) -> {} Client, {} Server file(s). Click Save All to write.",
                                    rep.imported_count,
                                    rep.client_files_updated.len(),
                                    rep.server_files_updated.len()
                                ));
                                self.importer_state.ext_last_report = Some(rep);
                                self.importer_state.ext_selected.clear();
                            }
                            Err(e) => *toast = Some(format!("Extended import failed: {e}")),
                        }
                    }
                }

                if let Some(pending) = self.pending_open_folder.take() {
                    self.open_folder(&pending);
                }
                ctx.request_repaint();
            }
            Err(mpsc::TryRecvError::Empty) => {
                ctx.request_repaint();
            }
            Err(mpsc::TryRecvError::Disconnected) => {
                self.bg_rx = None;
                self.busy_label = None;
            }
        }
    }

    fn rejoin_active(&mut self) {
        if let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) {
            self.joined_metas = joins::apply_joins(ws, dp, self.active_table).unwrap_or_default();
            self.cached_pairs = ws.pairs_of(dp, self.active_table);
            self.inspection_key = None;
            self.edit_revision = self.edit_revision.wrapping_add(1);
        }
    }

    fn run_find_everywhere(&mut self) {
        if let Some(ref ws) = self.ws {
            self.panels_state.find_hits = health::find_everywhere(
                ws,
                &self.panels_state.find_query,
                self.panels_state.find_exact,
                self.panels_state.find_numbers,
                500,
            );
        }
    }

    fn spawn_open_all(&mut self) {
        if self.bg_rx.is_some() {
            return;
        }
        let Some(mut ws) = self.ws.take() else {
            return;
        };
        let (tx, rx) = mpsc::channel();
        self.bg_rx = Some(rx);
        self.busy_label = Some("Opening all workspace files...".into());
        std::thread::spawn(move || {
            let paths: Vec<PathBuf> = ws
                .files
                .iter()
                .filter(|f| !f.linked || ws.folder_side == "server")
                .map(|f| f.path.clone())
                .collect();
            let mut opened = 0usize;
            for p in paths {
                if ws.doc(&p).is_none() && ws.open_file(&p).is_ok() {
                    opened += 1;
                }
            }
            ws.attach_links();
            let catalog = ws.catalog();
            let _ = tx.send(BgPayload::AllFilesOpened {
                ws,
                catalog,
                opened,
            });
        });
    }

    fn spawn_health_check(&mut self) {
        if self.bg_rx.is_some() {
            return;
        }
        let Some(mut ws) = self.ws.take() else {
            return;
        };
        let (tx, rx) = mpsc::channel();
        self.bg_rx = Some(rx);
        self.busy_label = Some("Running Health Check...".into());
        std::thread::spawn(move || {
            let client_root = ws.client_dir();
            let report = health::run_health_check(&mut ws, client_root.as_deref());
            let _ = tx.send(BgPayload::HealthChecked { ws, report });
        });
    }

    fn handle_shortcuts(&mut self, ctx: &egui::Context, toast: &mut Option<String>) {
        let ctrl = ctx.input(|i| i.modifiers.ctrl || i.modifiers.command);
        let shift = ctx.input(|i| i.modifiers.shift);
        if !ctrl {
            return;
        }
        if ctx.input(|i| i.key_pressed(Key::K)) {
            self.panels_state.command_palette_open = !self.panels_state.command_palette_open;
            self.panels_state.command_filter.clear();
        } else if shift && ctx.input(|i| i.key_pressed(Key::F)) {
            self.panels_state.bottom_open = true;
            self.panels_state.bottom_tab = BottomTab::FindEverywhere;
        } else if ctx.input(|i| i.key_pressed(Key::H)) {
            self.panels_state.find_replace_open = !self.panels_state.find_replace_open;
        } else if ctx.input(|i| i.key_pressed(Key::G)) {
            self.panels_state.goto_row_open = !self.panels_state.goto_row_open;
        } else if shift && ctx.input(|i| i.key_pressed(Key::S)) {
            self.save_all(toast);
        } else if ctx.input(|i| i.key_pressed(Key::S)) {
            self.save_active(toast);
        } else if ctx.input(|i| i.key_pressed(Key::Z)) && !ctx.egui_wants_keyboard_input() {
            if shift {
                self.redo_active(toast);
            } else {
                self.undo_active(toast);
            }
        } else if ctx.input(|i| i.key_pressed(Key::Y)) && !ctx.egui_wants_keyboard_input() {
            self.redo_active(toast);
        }
    }

    fn save_active(&mut self, toast: &mut Option<String>) {
        let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
            return;
        };
        match ws.save_transaction(dp) {
            Ok(saved) => {
                *toast = Some(if saved.is_empty() {
                    "No unsaved changes.".into()
                } else {
                    format!("Saved {} file(s) with backup.", saved.len())
                });
                self.edit_revision = self.edit_revision.wrapping_add(1);
            }
            Err(e) => *toast = Some(format!("Save failed: {e}")),
        }
    }

    fn save_all(&mut self, toast: &mut Option<String>) {
        let Some(ref mut ws) = self.ws else { return };
        match ws.save_all() {
            Ok(saved) => {
                *toast = Some(format!("Saved {} dirty file(s).", saved.len()));
                self.edit_revision = self.edit_revision.wrapping_add(1);
            }
            Err(e) => *toast = Some(format!("Save All failed: {e}")),
        }
    }

    fn undo_active(&mut self, toast: &mut Option<String>) {
        let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
            return;
        };
        match ws.undo_transaction(dp) {
            Ok((paths, focus)) => {
                if let Some(f) = focus {
                    self.active_table = f.table as usize;
                }
                self.rejoin_active();
                *toast = Some(format!("Undid edit ({} file(s)).", paths.len()));
            }
            Err(e) => *toast = Some(e),
        }
    }

    fn redo_active(&mut self, toast: &mut Option<String>) {
        let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
            return;
        };
        match ws.redo_transaction(dp) {
            Ok((paths, focus)) => {
                if let Some(f) = focus {
                    self.active_table = f.table as usize;
                }
                self.rejoin_active();
                *toast = Some(format!("Redid edit ({} file(s)).", paths.len()));
            }
            Err(e) => *toast = Some(e),
        }
    }

    fn execute_command(&mut self, cmd: &str, toast: &mut Option<String>) {
        match cmd {
            "open_folder" => {
                if let Some(dir) = rfd::FileDialog::new().pick_folder() {
                    self.open_folder(&dir);
                }
            }
            "open_file" => {
                if let Some(file) = rfd::FileDialog::new()
                    .add_filter("RF Data", &["edf", "dat"])
                    .pick_file()
                {
                    if let Some(ref mut ws) = self.ws {
                        match ws.open_file(&file) {
                            Ok(np) => {
                                self.refresh_catalog_cache();
                                self.select_table(np, 0);
                            }
                            Err(e) => *toast = Some(format!("Open file failed: {e}")),
                        }
                    }
                }
            }
            "open_all" => self.spawn_open_all(),
            "save" => self.save_active(toast),
            "save_all" => self.save_all(toast),
            "save_unencrypted" => {
                let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) else {
                    return;
                };
                let Some(doc) = ws.doc(dp) else { return };
                let stem = dp
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("table");
                if let Some(out) = rfd::FileDialog::new()
                    .set_file_name(format!("{stem}.dat"))
                    .add_filter("RF Unencrypted Data", &["dat"])
                    .save_file()
                {
                    match doc.save_as_unencrypted(&out) {
                        Ok(()) => *toast = Some(format!("Saved unencrypted: {}", out.display())),
                        Err(e) => *toast = Some(format!("Save .dat failed: {e}")),
                    }
                }
            }
            "save_encrypted" => {
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let stem = dp
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("table");
                if let Some(out) = rfd::FileDialog::new()
                    .set_file_name(format!("{stem}.edf"))
                    .add_filter("RF Encrypted EDF", &["edf"])
                    .save_file()
                {
                    if let Some(doc) = ws.doc_mut(dp) {
                        match doc.save_as_encrypted(&out) {
                            Ok(()) => *toast = Some(format!("Saved encrypted: {}", out.display())),
                            Err(e) => *toast = Some(format!("Save .edf failed: {e}")),
                        }
                    }
                }
            }
            "convert_item_415" | "convert_item_455" => {
                let target = if cmd == "convert_item_415" {
                    ItemFormatVersion::Aop415
                } else {
                    ItemFormatVersion::Rf455
                };
                if let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) {
                    if let Some(doc) = ws.doc(dp) {
                        if let Some(current) = item_version::detect_item_version(doc) {
                            if current == target {
                                *toast = Some(format!(
                                    "Active file is already in {} format.",
                                    target.label()
                                ));
                            } else {
                                self.panels_state.item_version_modal = Some(ItemVersionModal {
                                    doc_path: dp.clone(),
                                    current,
                                    target,
                                    is_nditem: is_nd_item_doc(doc),
                                    table_count: doc.tables.len(),
                                });
                            }
                        } else {
                            *toast = Some(
                                "Open Item.edf or NDItem.edf first to switch AoP 4.15 / RF 4.55 format."
                                    .into(),
                            );
                        }
                    }
                }
            }
            "import_455_items" => {
                self.open_importer_modal();
            }
            "fix_cp949" => {
                if let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) {
                    match synaptix_parser::localize::sanitize_cp949_table(ws, dp, self.active_table) {
                        Ok(rep) => {
                            self.rejoin_active();
                            if rep.remaining_non_ascii_rows.is_empty() {
                                *toast = Some(format!(
                                    "Fixed {} cell(s) ({} quotes, {} commas).",
                                    rep.cells_fixed, rep.quotes_fixed, rep.commas_fixed
                                ));
                            } else {
                                *toast = Some(format!(
                                    "Fixed {} cell(s) ({} quotes, {} commas); {} row(s) still have non-ASCII text.",
                                    rep.cells_fixed,
                                    rep.quotes_fixed,
                                    rep.commas_fixed,
                                    rep.remaining_non_ascii_rows.len()
                                ));
                            }
                        }
                        Err(e) => *toast = Some(format!("Sanitize failed: {e}")),
                    }
                }
            }
            "toggle_utf8_nd" => {
                self.handle_localize_action(LocalizeAction::ToggleUtf8Nd, toast);
            }
            "localize_studio" => {
                self.open_localize_modal(LocalizeTab::OfflineEngine, false);
            }
            "localize_clone" => {
                self.open_localize_modal(LocalizeTab::OfflineEngine, true);
            }
            "localize_harvest" => {
                self.open_localize_modal(LocalizeTab::OfflineEngine, false);
            }
            "localize_auto_translate" => {
                self.open_localize_modal(LocalizeTab::OfflineEngine, false);
                self.handle_localize_action(LocalizeAction::RunAutoTranslate, toast);
            }
            "localize_export_missing" => {
                self.open_localize_modal(LocalizeTab::TranslationPack, false);
                self.handle_localize_action(
                    LocalizeAction::ExportPack {
                        missing_only: true,
                        is_xlsx: true,
                    },
                    toast,
                );
            }
            "localize_import_pack" => {
                self.open_localize_modal(LocalizeTab::TranslationPack, false);
                self.handle_localize_action(LocalizeAction::ImportPackPreview, toast);
            }
            "undo" => self.undo_active(toast),
            "redo" => self.redo_active(toast),
            "find_everywhere" => {
                self.panels_state.bottom_open = true;
                self.panels_state.bottom_tab = BottomTab::FindEverywhere;
            }
            "find_replace" => self.panels_state.find_replace_open = true,
            "goto_row" => self.panels_state.goto_row_open = true,
            "health_check" => self.spawn_health_check(),
            "toggle_inspector" => {
                let next = !self.inspector_state.open;
                self.set_inspector_open(next);
            }
            "sync_server" => {
                if self.bg_rx.is_some() {
                    return;
                }
                let (Some(mut ws), Some(dp)) = (self.ws.take(), self.active_doc.clone()) else {
                    return;
                };
                let ti = self.active_table;
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Calculating Server Sync...".into());
                std::thread::spawn(move || {
                    let plan = ws.sync_table_from_server(&dp, ti, true);
                    let _ = tx.send(BgPayload::SyncedPreview {
                        ws,
                        doc_path: dp,
                        table_idx: ti,
                        plan,
                    });
                });
            }
            "export_xlsx" => {
                let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) else {
                    return;
                };
                let Some(doc) = ws.doc(dp) else { return };
                let tname = doc
                    .tables
                    .get(self.active_table)
                    .map(|t| t.name.as_str())
                    .unwrap_or("table");
                if let Some(out) = rfd::FileDialog::new()
                    .set_file_name(format!("{tname}.xlsx"))
                    .add_filter("Excel Workbook", &["xlsx"])
                    .save_file()
                {
                    match workbook_api::export_table_xlsx(doc, Some(self.active_table), &out) {
                        Ok(()) => *toast = Some(format!("Exported {tname}.xlsx")),
                        Err(e) => *toast = Some(format!("Export failed: {e}")),
                    }
                }
            }
            "import_xlsx" => {
                if let Some(inp) = rfd::FileDialog::new()
                    .add_filter("Excel Workbook", &["xlsx"])
                    .pick_file()
                {
                    let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                        return;
                    };
                    let ti = self.active_table;
                    if let Some(doc) = ws.docs.get_mut(dp) {
                        match workbook_api::import_table_xlsx(doc, Some(ti), &inp) {
                            Ok(rep) => {
                                *toast = Some(format!(
                                    "Imported xlsx: {} table(s), {} row(s), {} changed cell(s).",
                                    rep.tables, rep.rows, rep.changed_cells
                                ));
                                self.rejoin_active();
                            }
                            Err(e) => *toast = Some(format!("Import xlsx failed: {e}")),
                        }
                    }
                }
            }
            "export_workbook" => {
                let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) else {
                    return;
                };
                let Some(target) = workbook_api::workbook_target_for(ws, dp, self.active_table) else {
                    *toast = Some("No workbook target for active table.".into());
                    return;
                };
                if let Some(out) = rfd::FileDialog::new()
                    .set_file_name(format!("{}.xlsx", target.table))
                    .add_filter("Excel Workbook", &["xlsx"])
                    .save_file()
                {
                    match workbook_api::export_workbook(ws, &target, &out) {
                        Ok(rep) => {
                            let r: WorkbookExportReport = rep;
                            *toast = Some(format!(
                                "Exported workbook {}: {} rows, {} drift.",
                                target.table, r.rows, r.drift
                            ));
                        }
                        Err(e) => *toast = Some(format!("Workbook export failed: {e}")),
                    }
                }
            }
            "import_workbook" => {
                let Some(xlsx_path) = rfd::FileDialog::new()
                    .add_filter("Excel Workbook", &["xlsx"])
                    .pick_file()
                else {
                    return;
                };
                let (Some(ws), Some(dp)) = (self.ws.take(), self.active_doc.clone()) else {
                    return;
                };
                let Some(target) = workbook_api::workbook_target_for(&ws, &dp, self.active_table) else {
                    self.ws = Some(ws);
                    *toast = Some("No workbook target for active table.".into());
                    return;
                };
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Previewing workbook {}...", target.table));
                std::thread::spawn(move || {
                    let preview = workbook_api::preview_import_workbook(&ws, &target, &xlsx_path);
                    let _ = tx.send(BgPayload::PreviewedImportSingle {
                        ws,
                        target,
                        xlsx_path,
                        preview,
                    });
                });
            }
            "export_all_workbooks" => {
                let Some(dir) = rfd::FileDialog::new().pick_folder() else {
                    return;
                };
                let Some(ws) = self.ws.take() else { return };
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Exporting all workbooks...".into());
                std::thread::spawn(move || {
                    let report = workbook_api::export_all_workbooks(&ws, &dir);
                    let _ = tx.send(BgPayload::ExportedAllWorkbooks { ws, report });
                });
            }
            "import_all_workbooks" => {
                let Some(dir) = rfd::FileDialog::new().pick_folder() else {
                    return;
                };
                let Some(ws) = self.ws.take() else { return };
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Previewing all workbooks...".into());
                std::thread::spawn(move || {
                    let preview = workbook_api::preview_import_all(&ws, &dir);
                    let _ = tx.send(BgPayload::PreviewedImportAll { ws, dir, preview });
                });
            }
            _ => {}
        }
    }

    pub fn ui(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        _paths: &WorkspacePaths,
        settings: &mut AppSettings,
        _on_locales_saved: &mut bool,
        status_toast: &mut Option<String>,
    ) {
        let ctx = ui.ctx().clone();
        self.poll_bg(&ctx, settings, status_toast);

        if !licensed {
            egui::CentralPanel::default()
                .frame(egui::Frame::new().fill(BG_MAIN))
                .show(ui, |ui| {
                    ui.centered_and_justified(|ui| {
                        ui.label(
                            RichText::new("License verification required to use ParserStudio.")
                                .color(AMBER)
                                .size(13.0),
                        );
                    });
                });
            return;
        }

        // Handle Drag & Drop
        let dropped = ctx.input(|i| i.raw.dropped_files.clone());
        for df in dropped {
            let path = df.path().to_path_buf();
            {
                if path.is_dir() {
                    self.open_folder(&path);
                    break;
                } else if path
                    .extension()
                    .and_then(|e| e.to_str())
                    .is_some_and(|e| e.eq_ignore_ascii_case("edf") || e.eq_ignore_ascii_case("dat"))
                {
                    if let Some(ref mut ws) = self.ws {
                        if let Ok(np) = ws.open_file(&path) {
                            self.refresh_catalog_cache();
                            self.select_table(np, 0);
                        }
                    }
                    break;
                }
            }
        }

        self.handle_shortcuts(&ctx, status_toast);

        let hl = emblems::hairline(&ctx);

        // Top Toolbar (40px — Clean Grouped Borderless Ghost Workbench)
        egui::Panel::top("parser_studio_toolbar")
            .exact_size(40.0)
            .show_separator_line(false)
            .frame(
                egui::Frame::new()
                    .fill(BG_MAIN)
                    .stroke(Stroke::new(hl, BORDER))
                    .inner_margin(egui::Margin::symmetric(10, 6)),
            )
            .show(ui, |ui| {
                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = 4.0;
                    let dirty_count = self
                        .ws
                        .as_ref()
                        .map(|w| w.docs.values().filter(|d| d.dirty()).count())
                        .unwrap_or(0);

                    if studio_btn(
                        ui,
                        Some(StudioIcon::FolderOpen),
                        "Open Folder",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .clicked()
                    {
                        self.execute_command("open_folder", status_toast);
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::FileOpen),
                        "Open File",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .clicked()
                    {
                        self.execute_command("open_file", status_toast);
                    }

                    toolbar_divider(ui, 18.0);

                    let save_lbl = if dirty_count > 0 {
                        format!("Save ({dirty_count})")
                    } else {
                        "Save".into()
                    };
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Save),
                        &save_lbl,
                        if dirty_count > 0 {
                            ButtonVariant::Primary
                        } else {
                            ButtonVariant::Ghost
                        },
                        dirty_count > 0,
                    )
                    .clicked()
                    {
                        self.save_active(status_toast);
                    }

                    studio_menu_btn(ui, StudioIcon::Save, "Save As", true, |ui| {
                        if ui.button("Save Unencrypted (.dat)").clicked() {
                            ui.close();
                            self.execute_command("save_unencrypted", status_toast);
                        }
                        if ui.button("Save Encrypted (.edf)").clicked() {
                            ui.close();
                            self.execute_command("save_encrypted", status_toast);
                        }
                    });

                    toolbar_divider(ui, 18.0);

                    if studio_icon_btn(ui, StudioIcon::Undo, "Undo (Ctrl+Z)", false, false, true, 27.0)
                        .clicked()
                    {
                        self.undo_active(status_toast);
                    }
                    if studio_icon_btn(ui, StudioIcon::Redo, "Redo (Ctrl+Y)", false, false, true, 27.0)
                        .clicked()
                    {
                        self.redo_active(status_toast);
                    }
                    if studio_icon_btn(
                        ui,
                        StudioIcon::Copy,
                        "Copy selected cell(s) (Ctrl+C)",
                        false,
                        false,
                        true,
                        27.0,
                    )
                    .clicked()
                    {
                        if let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) {
                            if let Some(t) = ws.doc(dp).and_then(|d| d.tables.get(self.active_table)) {
                                let cols = grid::build_grid_columns(t, &self.joined_metas);
                                let count = copy_selection_to_clipboard(
                                    &ctx,
                                    ws,
                                    t,
                                    &self.joined_metas,
                                    &cols,
                                    &mut self.grid_state,
                                );
                                if count > 0 {
                                    *status_toast = Some(format!("Copied {count} cell(s)"));
                                }
                            }
                        }
                    }
                    if studio_icon_btn(
                        ui,
                        StudioIcon::Paste,
                        "Paste clipboard into grid (Ctrl+V)",
                        false,
                        false,
                        true,
                        27.0,
                    )
                    .clicked()
                    {
                        if let Some(tsv) = clipboard_get_text(&ctx) {
                            if !tsv.is_empty() {
                                self.handle_grid_action(&ctx, GridAction::PasteTsv(tsv), status_toast);
                            }
                        }
                    }

                    toolbar_divider(ui, 18.0);

                    studio_menu_btn(ui, StudioIcon::Spreadsheet, "Workbook", true, |ui| {
                        if ui.button("Export Active Table (.xlsx)").clicked() {
                            ui.close();
                            self.execute_command("export_xlsx", status_toast);
                        }
                        if ui.button("Import Active Table (.xlsx)").clicked() {
                            ui.close();
                            self.execute_command("import_xlsx", status_toast);
                        }
                        ui.separator();
                        if ui.button("Export Workbook (.xlsx)").clicked() {
                            ui.close();
                            self.execute_command("export_workbook", status_toast);
                        }
                        if ui.button("Import Workbook (.xlsx)").clicked() {
                            ui.close();
                            self.execute_command("import_workbook", status_toast);
                        }
                        ui.separator();
                        if ui.button("Export All Workbooks...").clicked() {
                            ui.close();
                            self.execute_command("export_all_workbooks", status_toast);
                        }
                        if ui.button("Import All Workbooks...").clicked() {
                            ui.close();
                            self.execute_command("import_all_workbooks", status_toast);
                        }
                    });

                    if studio_btn(
                        ui,
                        Some(StudioIcon::Refresh),
                        "Sync Server",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .clicked()
                    {
                        self.execute_command("sync_server", status_toast);
                    }

                    if studio_btn(
                        ui,
                        Some(StudioIcon::Search),
                        "Find",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .clicked()
                    {
                        self.panels_state.bottom_open = true;
                        self.panels_state.bottom_tab = BottomTab::FindEverywhere;
                    }

                    if studio_btn(
                        ui,
                        Some(StudioIcon::Globe),
                        "Localize",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .on_hover_text("Open Offline Localization Studio")
                    .clicked()
                    {
                        self.open_localize_modal(LocalizeTab::OfflineEngine, false);
                    }

                    if studio_btn(
                        ui,
                        Some(StudioIcon::Download),
                        "Import 4.55",
                        ButtonVariant::Ghost,
                        true,
                    )
                    .on_hover_text("Cross-Version Item Importer (RF 4.55 -> AoP 4.15 Client + Server)")
                    .clicked()
                    {
                        self.open_importer_modal();
                    }

                    // Right-aligned quiet operational status chips (DB Audit · Auto-Sync · Linked)
                    let linked_path = self.ws.as_ref().and_then(|w| w.linked_dir.clone());
                    let rule_count = self
                        .ws
                        .as_ref()
                        .and_then(|w| w.links.as_ref())
                        .map(|l| l.rules.len())
                        .unwrap_or(0);
                    let audit_lbl = if let Some(ref rep) = self.panels_state.health_report {
                        if rep.problem_count == 0 {
                            "Audit · OK".to_string()
                        } else {
                            format!("Audit · {}", rep.problem_count)
                        }
                    } else {
                        "DB Audit".to_string()
                    };
                    let audit_dot = match self.panels_state.health_report.as_ref() {
                        Some(rep) if rep.problem_count == 0 => SUCCESS,
                        Some(_) => AMBER,
                        None => TEXT_DIM,
                    };
                    let sync_lbl = if self.live_sync_enabled {
                        "Auto-Sync"
                    } else {
                        "Sync Off"
                    };

                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        ui.spacing_mut().item_spacing.x = 5.0;
                        if studio_status_chip(
                            ui,
                            StudioIcon::ShieldCheck,
                            &audit_lbl,
                            Some(audit_dot),
                            true,
                        )
                        .on_hover_text("Run Client <-> Server consistency & asset audit")
                        .clicked()
                        {
                            self.panels_state.bottom_open = true;
                            self.panels_state.bottom_tab = BottomTab::HealthCheck;
                            self.spawn_health_check();
                        }

                        if studio_status_chip(
                            ui,
                            StudioIcon::Sync,
                            sync_lbl,
                            Some(if self.live_sync_enabled { SUCCESS } else { TEXT_DIM }),
                            true,
                        )
                        .on_hover_text("Toggle automatic Server -> Client propagation when editing cells")
                        .clicked()
                        {
                            self.live_sync_enabled = !self.live_sync_enabled;
                        }

                        if let Some(lp) = linked_path {
                            let clean_lp = pretty_path(&lp.display().to_string());
                            let resp = studio_status_chip(
                                ui,
                                StudioIcon::Link,
                                "Linked",
                                Some(SUCCESS),
                                true,
                            )
                            .on_hover_text(format!(
                                "Client <-> Server · {} rules\nLinked counterpart:\n{clean_lp}\nClick to open DB Audit",
                                format_count(rule_count)
                            ));
                            if resp.clicked() {
                                self.panels_state.bottom_open = true;
                                self.panels_state.bottom_tab = BottomTab::HealthCheck;
                                if self.panels_state.health_report.is_none() {
                                    self.spawn_health_check();
                                }
                            }
                        } else if studio_status_chip(
                            ui,
                            StudioIcon::Link,
                            "Unlinked",
                            Some(AMBER),
                            true,
                        )
                        .on_hover_text("No counterpart folder linked. Click to pick Client/Server folder.")
                        .clicked()
                        {
                            if let Some(dir) = rfd::FileDialog::new().pick_folder() {
                                self.open_folder(&dir);
                            }
                        }
                    });
                });
            });

        if let Some(ref busy) = self.busy_label {
            egui::Panel::top("parser_busy_strip")
                .exact_size(22.0)
                .show_separator_line(false)
                .frame(
                    egui::Frame::new()
                        .fill(BG_SIDEBAR)
                        .stroke(Stroke::new(hl, BORDER))
                        .inner_margin(egui::Margin::symmetric(10, 3)),
                )
                .show(ui, |ui| {
                    ui.horizontal(|ui| {
                        ui.spacing_mut().item_spacing.x = 6.0;
                        let (spin_rect, _) =
                            ui.allocate_exact_size(egui::vec2(14.0, 14.0), egui::Sense::hover());
                        emblems::paint_ether_crest(ui, spin_rect.center(), 6.5, ACCENT, true, true);
                        ui.label(RichText::new(busy).color(ACCENT_TEXT).size(10.5));
                    });
                });
        }

        // Left Explorer Panel (resizable ~250px)
        let mut explorer_act = ExplorerAction::None;
        egui::Panel::left("parser_explorer_panel")
            .default_size(250.0)
            .min_size(190.0)
            .max_size(380.0)
            .resizable(true)
            .show_separator_line(true)
            .frame(
                egui::Frame::new()
                    .fill(BG_PANEL_SUB)
                    .stroke(Stroke::new(hl, BORDER))
                    .inner_margin(egui::Margin {
                        left: 0,
                        right: 4,
                        top: 0,
                        bottom: 0,
                    }),
            )
            .show(ui, |ui| {
                let loc = self
                    .ws
                    .as_ref()
                    .map(|w| w.locale.clone())
                    .unwrap_or_else(|| self.initial_locale.clone());
                let force_utf8 = self.ws.as_ref().is_some_and(|w| w.force_utf8_nd);
                explorer_act = draw_explorer(
                    ui,
                    &mut self.explorer_state,
                    &self.cached_catalog,
                    &self.cached_files,
                    &self.cached_locales,
                    &loc,
                    force_utf8,
                    self.active_doc.as_ref(),
                    self.active_table,
                    &self.cached_root_label,
                    &self.cached_folder_side,
                );
            });

        match explorer_act {
            ExplorerAction::SelectTable {
                doc_path,
                table_idx,
            } => self.select_table(doc_path, table_idx),
            ExplorerAction::OpenFile { path } => self.select_table(path, 0),
            ExplorerAction::SetLocale(loc) => {
                self.initial_locale = loc.clone();
                settings.parser_locale = loc.clone();
                let _ = settings.save();
                if let Some(ref mut ws) = self.ws {
                    ws.set_locale(&loc);
                    self.rejoin_active();
                    self.refresh_catalog_cache();
                }
            }
            ExplorerAction::ToggleUtf8Nd => {
                self.handle_localize_action(LocalizeAction::ToggleUtf8Nd, status_toast);
            }
            ExplorerAction::None => {}
        }

        // Right Inspector Panel (collapsible ~340px)
        if self.inspector_state.open {
            // Update cached RowInspection if cursor/revision changed
            if let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) {
                let file_row = ws
                    .doc(dp)
                    .and_then(|d| d.tables.get(self.active_table))
                    .and_then(|t| {
                        let vr = self.grid_state.sel_cursor.map(|x| x.0).unwrap_or(0);
                        t.view.get(vr).copied().map(|r| r as usize)
                    });
                let active_col = self
                    .grid_state
                    .sel_cursor
                    .and_then(|(_, vc)| {
                        let t = &ws.doc(dp)?.tables[self.active_table];
                        let cols = grid::build_grid_columns(t, &self.joined_metas);
                        cols.get(vc).map(|c| c.col_idx)
                    })
                    .unwrap_or(0);

                if let Some(fr) = file_row {
                    let key = (
                        dp.clone(),
                        self.active_table,
                        fr,
                        active_col,
                        self.edit_revision,
                    );
                    if self.inspection_key.as_ref() != Some(&key) {
                        self.cached_inspection = parser_inspector::inspect_row(
                            ws,
                            dp,
                            self.active_table,
                            fr,
                            active_col,
                        )
                        .ok();
                        self.inspection_key = Some(key);
                    }
                }
            }

            let mut insp_act = InspectorAction::None;
            let active_col = self
                .inspection_key
                .as_ref()
                .map(|k| k.3)
                .unwrap_or(0);
            let mut insp_icon_tex: Option<egui::TextureHandle> = None;
            if let Some(ref insp) = self.cached_inspection {
                if let Some(ref vis) = insp.item_visual {
                    if let Some(iid) = vis.icon_id {
                        let target_spr = self
                            .ws
                            .as_ref()
                            .and_then(|w| w.client_dir())
                            .and_then(|cd| item_importer::resolve_client_root(&cd))
                            .and_then(|cr| item_importer::find_item_spr(&cr))
                            .or_else(|| {
                                let root = self.ws.as_ref().and_then(|w| w.client_dir()).and_then(|cd| cd.parent().map(Path::to_path_buf));
                                item_importer::detect_default_base_item_spr(root.as_deref())
                            });
                        if self.inspector_spr_path != target_spr {
                            self.inspector_spr_path = target_spr.clone();
                            self.inspector_spr_doc = target_spr
                                .as_deref()
                                .and_then(|p| synaptix_sprite::open_item_spr_lazy(p).ok());
                            self.inspector_icon_cache = None;
                        }
                        let cache_key = (vis.model_hex.clone(), iid);
                        if self
                            .inspector_icon_cache
                            .as_ref()
                            .is_none_or(|(k, _)| k != &cache_key)
                        {
                            let tex = if let (Some(ref mut sdoc), Some(mid)) = (
                                &mut self.inspector_spr_doc,
                                synaptix_sprite::parse_model_hex(&vis.model_hex),
                            ) {
                                synaptix_sprite::extract_icon_rgba(sdoc, mid, iid, 64)
                                    .ok()
                                    .flatten()
                                    .map(|(w, h, rgba)| {
                                        let img = egui::ColorImage::from_rgba_unmultiplied(
                                            [w as usize, h as usize],
                                            &rgba,
                                        );
                                        ui.ctx().load_texture(
                                            format!("insp_icon_{}_{}", vis.model_hex, iid),
                                            img,
                                            egui::TextureOptions::LINEAR,
                                        )
                                    })
                            } else {
                                None
                            };
                            self.inspector_icon_cache = Some((cache_key, tex));
                        }
                        insp_icon_tex = self
                            .inspector_icon_cache
                            .as_ref()
                            .and_then(|(_, t)| t.clone());
                    }
                }
            }
            let can_jump_sprite = self.inspector_spr_path.is_some();
            egui::Panel::right("parser_inspector_panel")
                .default_size(340.0)
                .min_size(260.0)
                .max_size(640.0)
                .resizable(true)
                .show_separator_line(true)
                .frame(
                    egui::Frame::new()
                        .fill(BG_PANEL_SUB)
                        .stroke(Stroke::new(hl, BORDER))
                        .inner_margin(egui::Margin {
                            left: 4,
                            right: 6,
                            top: 0,
                            bottom: 0,
                        }),
                )
                .show(ui, |ui| {
                    let enc = self
                        .ws
                        .as_ref()
                        .map(|w| synaptix_parser::encoding::encoding_for_locale(&w.locale))
                        .unwrap_or(synaptix_parser::encoding::TextEncoding::Windows1252);
                    insp_act = draw_inspector(
                        ui,
                        &mut self.inspector_state,
                        self.cached_inspection.as_ref(),
                        active_col,
                        enc,
                        insp_icon_tex.as_ref(),
                        can_jump_sprite,
                    );
                });

            match insp_act {
                InspectorAction::Close => self.inspector_state.open = false,
                InspectorAction::SelectCol(col) => {
                    if let Some(ref mut k) = self.inspection_key {
                        k.3 = col;
                        self.edit_revision = self.edit_revision.wrapping_add(1);
                    }
                }
                InspectorAction::CommitField { col, value } => {
                    let live_sync = self.live_sync_enabled;
                    if let (Some(ref mut ws), Some(ref dp), Some(fr)) = (
                        &mut self.ws,
                        &self.active_doc,
                        self.inspection_key.as_ref().map(|k| k.2),
                    ) {
                        let res = if live_sync {
                            ws.set_cell_with_links(dp, self.active_table, fr, col, &value)
                                .map(|r| r.changed)
                        } else {
                            ws.docs
                                .get_mut(dp)
                                .ok_or_else(|| "document not open".to_string())
                                .and_then(|d| d.set_cell(self.active_table, fr, col, &value))
                        };
                        match res {
                            Ok(_) => {
                                self.rejoin_active();
                            }
                            Err(e) => {
                                self.inspector_state.edit_err = Some(e);
                            }
                        }
                    }
                }
                InspectorAction::ApplyServerValue { col, value } => {
                    if let (Some(ref mut ws), Some(ref dp), Some(fr)) = (
                        &mut self.ws,
                        &self.active_doc,
                        self.inspection_key.as_ref().map(|k| k.2),
                    ) {
                        if let Ok(true) = ws.apply_server_value(dp, self.active_table, fr, col, &value) {
                            self.rejoin_active();
                            *status_toast = Some("Applied server formula value.".into());
                        }
                    }
                }
                InspectorAction::JumpToRecord {
                    doc_path,
                    table_idx,
                    file_row,
                } => {
                    self.select_table(doc_path, table_idx);
                    self.grid_state.sel_anchor = Some((file_row, 0));
                    self.grid_state.sel_cursor = Some((file_row, 0));
                    self.grid_state.scroll_to_row = Some(file_row);
                }
                InspectorAction::JumpToSpriteStudio {
                    sheet_idx,
                    cell_idx,
                } => {
                    if let Some(ref spr_path) = self.inspector_spr_path {
                        self.pending_sprite_jump = Some((spr_path.clone(), sheet_idx, cell_idx));
                    }
                }
                InspectorAction::None => {}
            }
        }

        // Bottom Collapsible Panel (Find Everywhere / Health Check)
        if self.panels_state.bottom_open {
            let mut panel_act = PanelAction::None;
            egui::Panel::bottom("parser_bottom_panel")
                .default_size(self.panels_state.bottom_height)
                .min_size(140.0)
                .max_size(400.0)
                .resizable(true)
                .show_separator_line(true)
                .frame(
                    egui::Frame::new()
                        .fill(BG_MAIN)
                        .stroke(Stroke::new(hl, BORDER))
                        .inner_margin(egui::Margin {
                            left: 0,
                            right: 0,
                            top: 4,
                            bottom: 2,
                        }),
                )
                .show(ui, |ui| {
                    panel_act = draw_bottom_panel(ui, &mut self.panels_state);
                });
            self.handle_panel_action(panel_act, status_toast);
        }

        // Central DataGrid Panel
        let mut grid_act = GridAction::None;
        let tab_items: Vec<OpenTab> = self
            .open_tabs
            .iter()
            .filter_map(|(p, ti)| {
                let doc = self.ws.as_ref()?.doc(p)?;
                let tbl = doc.tables.get(*ti)?;
                Some(OpenTab {
                    doc_path: p.clone(),
                    table_idx: *ti,
                    title: tbl.name.clone(),
                    dirty: tbl.changed_rows() > 0,
                })
            })
            .collect();
        let mut empty_state_cmd: Option<&'static str> = None;
        egui::CentralPanel::default()
            .frame(
                egui::Frame::new()
                    .fill(BG_MAIN)
                    .inner_margin(egui::Margin {
                        left: 0,
                        right: 4,
                        top: 0,
                        bottom: 2,
                    }),
            )
            .show(ui, |ui| {
                if let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) {
                    let is_legacy = ws
                        .doc(dp)
                        .is_some_and(|d| d.layout() != DocLayout::Server && d.envelope_kind() == 2);
                    grid_act = draw_grid(
                        ui,
                        ws,
                        dp,
                        self.active_table,
                        &self.joined_metas,
                        &self.cached_pairs,
                        is_legacy,
                        &tab_items,
                        self.inspector_state.open,
                        &mut self.grid_state,
                    );
                } else {
                    let canvas = ui.available_rect_before_wrap();
                    ui.painter()
                        .rect_filled(canvas, egui::CornerRadius::ZERO, BG_CANVAS);

                    let card_w = 468.0_f32.min((canvas.width() - 48.0).max(280.0));
                    let card_h = 294.0_f32;
                    let card_rect = egui::Rect::from_center_size(
                        canvas.center(),
                        egui::vec2(card_w, card_h),
                    );
                    emblems::paint_metallic_panel(
                        ui.painter(),
                        card_rect,
                        BG_CARD,
                        BG_PANEL_SUB,
                        BORDER_LIGHT,
                        BEVEL_TOP,
                        6.0,
                    );

                    let mut hero_ui = ui.new_child(
                        egui::UiBuilder::new()
                            .max_rect(card_rect.shrink2(egui::vec2(28.0, 22.0))),
                    );
                    hero_ui.vertical_centered(|ui| {
                        let (crest_rect, _) =
                            ui.allocate_exact_size(egui::vec2(78.0, 78.0), egui::Sense::hover());
                        emblems::paint_ether_crest(
                            ui,
                            crest_rect.center(),
                            34.0,
                            ACCENT,
                            true,
                            false,
                        );
                        ui.add_space(10.0);
                        ui.label(
                            RichText::new("PARSER STUDIO  ·  EDF / DAT WORKBENCH")
                                .color(TEXT_MUTED)
                                .monospace()
                                .size(9.5),
                        );
                        ui.add_space(4.0);
                        ui.label(
                            RichText::new("No Table Open")
                                .color(TEXT_PRIMARY)
                                .font(crate::theme::font_bold(17.5)),
                        );
                        ui.add_space(4.0);
                        ui.label(
                            RichText::new(
                                "Select a table from the Explorer, or drop a Client DataTable / Server Script folder onto this canvas.",
                            )
                            .color(TEXT_SECONDARY)
                            .size(11.5),
                        );
                        ui.add_space(14.0);
                        let (div_rect, _) = ui.allocate_exact_size(
                            egui::vec2(ui.available_width(), 1.0),
                            egui::Sense::hover(),
                        );
                        ui.painter().line_segment(
                            [
                                egui::pos2(div_rect.left(), div_rect.center().y),
                                egui::pos2(div_rect.right(), div_rect.center().y),
                            ],
                            Stroke::new(hl, BORDER),
                        );
                        ui.add_space(14.0);
                        ui.horizontal(|ui| {
                            let row_w = ui.available_width();
                            let approx_btns_w = 276.0_f32;
                            let pad_x = ((row_w - approx_btns_w) * 0.5).max(0.0);
                            if pad_x > 0.0 {
                                ui.add_space(pad_x);
                            }
                            if studio_btn(
                                ui,
                                Some(StudioIcon::FolderOpen),
                                "Open Folder",
                                ButtonVariant::Primary,
                                true,
                            )
                            .clicked()
                            {
                                empty_state_cmd = Some("open_folder");
                            }
                            if studio_btn(
                                ui,
                                Some(StudioIcon::FileOpen),
                                "Open File",
                                ButtonVariant::Secondary,
                                true,
                            )
                            .clicked()
                            {
                                empty_state_cmd = Some("open_file");
                            }
                            if studio_btn(
                                ui,
                                Some(StudioIcon::Command),
                                "Ctrl+K",
                                ButtonVariant::Ghost,
                                true,
                            )
                            .on_hover_text("Open Command Palette")
                            .clicked()
                            {
                                empty_state_cmd = Some("command_palette");
                            }
                        });
                    });
                }
            });

        if let Some(cmd) = empty_state_cmd {
            if cmd == "command_palette" {
                self.panels_state.command_palette_open = true;
                self.panels_state.command_filter.clear();
            } else {
                self.execute_command(cmd, status_toast);
            }
        }

        self.handle_grid_action(&ctx, grid_act, status_toast);

        // Modals
        let modal_act = draw_parser_modals(&ctx, &mut self.panels_state);
        self.handle_panel_action(modal_act, status_toast);

        let force_utf8 = self.ws.as_ref().is_some_and(|w| w.force_utf8_nd);
        let loc_act = draw_localize_modal(
            &ctx,
            &mut self.localize_state,
            &self.cached_locales,
            force_utf8,
            self.bg_rx.is_some(),
        );
        self.handle_localize_action(loc_act, status_toast);

        let imp_act = draw_importer_modal(&ctx, &mut self.importer_state, self.bg_rx.is_some());
        self.handle_importer_action(imp_act, status_toast);
    }

    fn handle_grid_action(&mut self, ctx: &egui::Context, act: GridAction, toast: &mut Option<String>) {
        match act {
            GridAction::None => {}
            GridAction::SwitchTab {
                doc_path,
                table_idx,
            } => {
                self.select_table(doc_path, table_idx);
            }
            GridAction::CloseTab {
                doc_path,
                table_idx,
            } => {
                if let Some(pos) = self
                    .open_tabs
                    .iter()
                    .position(|(p, ti)| *p == doc_path && *ti == table_idx)
                {
                    self.open_tabs.remove(pos);
                    if self.active_doc.as_ref() == Some(&doc_path) && self.active_table == table_idx
                    {
                        if let Some((next_p, next_ti)) = self
                            .open_tabs
                            .get(pos.min(self.open_tabs.len().saturating_sub(1)))
                            .cloned()
                        {
                            self.select_table(next_p, next_ti);
                        } else {
                            self.active_doc = None;
                            self.active_table = 0;
                            self.joined_metas.clear();
                            self.cached_pairs.clear();
                            self.cached_inspection = None;
                            self.inspection_key = None;
                        }
                    }
                }
            }
            GridAction::ToggleInspector => {
                let next = !self.inspector_state.open;
                self.set_inspector_open(next);
            }
            GridAction::InspectRow => {
                self.set_inspector_open(true);
            }
            GridAction::SwitchItemFormat(target) => {
                if let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) {
                    if let Some(doc) = ws.doc(dp) {
                        if let Some(current) = item_version::detect_item_version(doc) {
                            if current != target {
                                self.panels_state.item_version_modal = Some(ItemVersionModal {
                                    doc_path: dp.clone(),
                                    current,
                                    target,
                                    is_nditem: is_nd_item_doc(doc),
                                    table_count: doc.tables.len(),
                                });
                            }
                        }
                    }
                }
            }
            GridAction::ApplyFilter(expr) => {
                if let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) {
                    if let Some(doc) = ws.docs.get_mut(dp) {
                        if let Some(t) = doc.tables.get_mut(self.active_table) {
                            match t.set_view(&expr, self.grid_state.sort) {
                                Ok(_) => self.grid_state.filter_err = None,
                                Err(e) => self.grid_state.filter_err = Some(e),
                            }
                        }
                    }
                }
            }
            GridAction::SetSort(sort) => {
                self.grid_state.sort = sort;
                if let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) {
                    if let Some(doc) = ws.docs.get_mut(dp) {
                        if let Some(t) = doc.tables.get_mut(self.active_table) {
                            let expr = self.grid_state.filter_expr.clone();
                            let _ = t.set_view(&expr, sort);
                        }
                    }
                }
            }
            GridAction::CommitCell {
                file_row,
                col_idx,
                value,
            } => {
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let real_cols = ws
                    .doc(dp)
                    .and_then(|d| d.tables.get(self.active_table))
                    .map(|t| t.cols.len())
                    .unwrap_or(0);
                if col_idx < real_cols {
                    if self.live_sync_enabled {
                        match ws.set_cell_with_links(dp, self.active_table, file_row, col_idx, &value) {
                            Ok(res) => {
                                if res.changed {
                                    self.rejoin_active();
                                    if !res.propagated.applied.is_empty() {
                                        *toast = Some(format!(
                                            "Updated cell + propagated {} linked cell(s).",
                                            res.propagated.applied.len()
                                        ));
                                    }
                                }
                            }
                            Err(e) => *toast = Some(format!("Edit error: {e}")),
                        }
                    } else if let Some(doc) = ws.docs.get_mut(dp) {
                        match doc.set_cell(self.active_table, file_row, col_idx, &value) {
                            Ok(true) => self.rejoin_active(),
                            Ok(false) => {}
                            Err(e) => *toast = Some(format!("Edit error: {e}")),
                        }
                    }
                } else {
                    let extra_idx = col_idx - real_cols;
                    if let Some(meta) = self.joined_metas.iter().find(|m| m.extra_idx == extra_idx).cloned() {
                        match joins::edit_joined_cell(ws, &meta, dp, self.active_table, file_row, &value) {
                            Ok(()) => self.rejoin_active(),
                            Err(e) => *toast = Some(format!("Joined edit error: {e}")),
                        }
                    }
                }
            }
            GridAction::JumpPair { path, table_name } => {
                let np = norm_path(&path);
                if let Some(ref mut ws) = self.ws {
                    if ws.doc(&np).is_none() {
                        let _ = ws.open_file(&np);
                    }
                    let ti = ws
                        .doc(&np)
                        .and_then(|d| {
                            d.tables
                                .iter()
                                .position(|t| t.name.eq_ignore_ascii_case(&table_name))
                        })
                        .unwrap_or(0);
                    self.select_table(np, ti);
                }
            }
            GridAction::InsertRow | GridAction::DuplicateRow => {
                let is_dup = matches!(act, GridAction::DuplicateRow);
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let (at, tmpl) = if let Some(doc) = ws.doc(dp) {
                    let t = &doc.tables[self.active_table];
                    let vr = self.grid_state.sel_cursor.map(|x| x.0).unwrap_or(0);
                    let fr = t.view.get(vr).copied().unwrap_or(0) as usize;
                    (fr + 1, if is_dup { Some(fr) } else { None })
                } else {
                    (0, None)
                };
                match ws.insert_family_rows(dp, self.active_table, at.min(ws.doc(dp).map(|d| d.tables[self.active_table].count()).unwrap_or(0)), 1, tmpl) {
                    Ok(paths) => {
                        self.rejoin_active();
                        self.refresh_catalog_cache();
                        *toast = Some(format!("Inserted row ({} file(s) aligned).", paths.len()));
                    }
                    Err(e) => *toast = Some(format!("Insert failed: {e}")),
                }
            }
            GridAction::DeleteRows => {
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let Some((r0, r1, _, _)) = self.grid_state.selection_bounds() else {
                    return;
                };
                let (at, count) = if let Some(doc) = ws.doc(dp) {
                    let t = &doc.tables[self.active_table];
                    let fr0 = t.view.get(r0).copied().unwrap_or(0) as usize;
                    let cnt = (r1 - r0 + 1).min(t.count().saturating_sub(fr0));
                    (fr0, cnt)
                } else {
                    (0, 0)
                };
                if count > 0 {
                    match ws.delete_family_rows(dp, self.active_table, at, count) {
                        Ok(paths) => {
                            self.rejoin_active();
                            self.refresh_catalog_cache();
                            *toast = Some(format!("Deleted {count} row(s) ({} file(s) aligned).", paths.len()));
                        }
                        Err(e) => *toast = Some(format!("Delete failed: {e}")),
                    }
                }
            }
            GridAction::ConvertLegacyEdf => {
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                if let Some(doc) = ws.docs.get_mut(dp) {
                    if workbook_api::convert_legacy_edf(doc) {
                        *toast = Some("Converted legacy EDF to AoP 4.15 envelope.".into());
                        self.edit_revision = self.edit_revision.wrapping_add(1);
                    }
                }
            }
            GridAction::FillDown => {
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let Some((r0, r1, c0, c1)) = self.grid_state.selection_bounds() else {
                    return;
                };
                if r1 <= r0 {
                    return;
                }
                let ti = self.active_table;
                let (cols, view, real_cols) = {
                    let Some(doc) = ws.doc(dp) else { return };
                    let t = &doc.tables[ti];
                    (
                        grid::build_grid_columns(t, &self.joined_metas),
                        t.view.clone(),
                        t.cols.len(),
                    )
                };
                let top_fr = view[r0] as usize;
                let mut filled = 0usize;
                for col in &cols[c0..=c1.min(cols.len() - 1)] {
                    let col_idx = col.col_idx;
                    if col_idx >= real_cols {
                        continue;
                    }
                    let val = {
                        let t = &ws.doc(dp).unwrap().tables[ti];
                        read_cell_string(ws, t, &self.joined_metas, top_fr, col_idx)
                    };
                    for &raw_fr in &view[(r0 + 1)..=r1.min(view.len() - 1)] {
                        let fr = raw_fr as usize;
                        let changed = if self.live_sync_enabled {
                            matches!(
                                ws.set_cell_with_links(dp, ti, fr, col_idx, &val),
                                Ok(EditResult { changed: true, .. })
                            )
                        } else {
                            ws.docs
                                .get_mut(dp)
                                .is_some_and(|d| matches!(d.set_cell(ti, fr, col_idx, &val), Ok(true)))
                        };
                        if changed {
                            filled += 1;
                        }
                    }
                }
                if filled > 0 {
                    self.rejoin_active();
                    *toast = Some(format!("Filled down {filled} cell(s)."));
                }
            }
            GridAction::ClipboardNotice(msg) => {
                *toast = Some(msg);
            }
            GridAction::CopyRows => {
                let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) else {
                    return;
                };
                let Some(t) = ws.doc(dp).and_then(|d| d.tables.get(self.active_table)) else {
                    return;
                };
                if t.view.is_empty() {
                    return;
                }
                let cols = grid::build_grid_columns(t, &self.joined_metas);
                if cols.is_empty() {
                    return;
                }
                let (r0, r1) = self
                    .grid_state
                    .selection_bounds()
                    .map(|(a, b, _, _)| (a, b))
                    .unwrap_or_else(|| {
                        let r = self.grid_state.sel_cursor.map(|x| x.0).unwrap_or(0);
                        (r, r)
                    });
                let r1 = r1.min(t.view.len() - 1);
                if r0 > r1 {
                    return;
                }
                let mut tsv = String::new();
                for r in r0..=r1 {
                    let fr = t.view[r] as usize;
                    for (ci, col) in cols.iter().enumerate() {
                        if ci > 0 {
                            tsv.push('\t');
                        }
                        let v = read_cell_string(ws, t, &self.joined_metas, fr, col.col_idx);
                        tsv.push_str(&v.replace(['\t', '\r', '\n'], " "));
                    }
                    if r < r1 {
                        tsv.push('\n');
                    }
                }
                clipboard_set_text(ctx, &tsv);
                let row_count = r1 - r0 + 1;
                *toast = Some(format!("Copied {row_count} full row(s)"));
            }
            GridAction::PasteTsv(tsv) => {
                let trimmed_tsv = tsv.trim_end_matches(['\r', '\n']);
                if trimmed_tsv.is_empty() {
                    return;
                }
                let rows: Vec<Vec<&str>> = trimmed_tsv
                    .split('\n')
                    .map(|l| l.trim_end_matches('\r').split('\t').collect())
                    .collect();
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let ti = self.active_table;
                let (cols, view, real_cols) = {
                    let Some(doc) = ws.doc(dp) else { return };
                    let t = &doc.tables[ti];
                    (
                        grid::build_grid_columns(t, &self.joined_metas),
                        t.view.clone(),
                        t.cols.len(),
                    )
                };
                if view.is_empty() || cols.is_empty() {
                    return;
                }
                let is_single_val = rows.len() == 1 && rows[0].len() == 1;
                let broadcast_bounds = if is_single_val {
                    self.grid_state
                        .selection_bounds()
                        .filter(|(r0, r1, c0, c1)| r1 > r0 || c1 > c0)
                } else {
                    None
                };
                let use_batch = broadcast_bounds.is_some()
                    || rows.len() > 1
                    || rows.first().is_some_and(|r| r.len() > 1);
                if use_batch {
                    if let Some(doc) = ws.docs.get_mut(dp) {
                        doc.begin_batch("Paste cells");
                    }
                }
                let mut pasted = 0usize;
                if let Some((r0, r1, c0, c1)) = broadcast_bounds {
                    let val = rows[0][0];
                    for &raw_fr in &view[r0..=r1.min(view.len() - 1)] {
                        let fr = raw_fr as usize;
                        for col in &cols[c0..=c1.min(cols.len() - 1)] {
                            if apply_paste_cell(
                                ws,
                                dp,
                                ti,
                                fr,
                                col.col_idx,
                                real_cols,
                                &self.joined_metas,
                                self.live_sync_enabled,
                                val,
                            ) {
                                pasted += 1;
                            }
                        }
                    }
                } else {
                    let (start_vr, start_vc) = self.grid_state.sel_cursor.unwrap_or((0, 0));
                    for (ri, row_vals) in rows.iter().enumerate() {
                        let vr = start_vr + ri;
                        if vr >= view.len() {
                            break;
                        }
                        let fr = view[vr] as usize;
                        for (ci, val) in row_vals.iter().enumerate() {
                            let vc = start_vc + ci;
                            if vc >= cols.len() {
                                break;
                            }
                            if apply_paste_cell(
                                ws,
                                dp,
                                ti,
                                fr,
                                cols[vc].col_idx,
                                real_cols,
                                &self.joined_metas,
                                self.live_sync_enabled,
                                val,
                            ) {
                                pasted += 1;
                            }
                        }
                    }
                }
                if use_batch {
                    if let Some(doc) = ws.docs.get_mut(dp) {
                        doc.end_batch();
                    }
                }
                if pasted > 0 {
                    self.rejoin_active();
                    *toast = Some(format!("Pasted {pasted} cell(s)."));
                }
            }
            GridAction::PasteNewRows(tsv) => {
                let trimmed_tsv = tsv.trim_end_matches(['\r', '\n']);
                if trimmed_tsv.is_empty() {
                    return;
                }
                let rows: Vec<Vec<&str>> = trimmed_tsv
                    .split('\n')
                    .map(|l| l.trim_end_matches('\r').split('\t').collect())
                    .collect();
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let ti = self.active_table;
                let (cols, at, tmpl, real_cols) = {
                    let Some(doc) = ws.doc(dp) else { return };
                    let t = &doc.tables[ti];
                    let vr = self.grid_state.sel_cursor.map(|x| x.0).unwrap_or(0);
                    let tmpl = t.view.get(vr).copied().map(|r| r as usize);
                    (
                        grid::build_grid_columns(t, &self.joined_metas),
                        t.count(),
                        tmpl,
                        t.cols.len(),
                    )
                };
                match ws.insert_family_rows(dp, ti, at, rows.len(), tmpl) {
                    Ok(paths) => {
                        let start_vc = self.grid_state.sel_cursor.map(|x| x.1).unwrap_or(0);
                        for (ri, row_vals) in rows.iter().enumerate() {
                            let fr = at + ri;
                            let base_vc = if row_vals.len() >= cols.len()
                                || start_vc + row_vals.len() > cols.len()
                            {
                                0
                            } else {
                                start_vc
                            };
                            for (ci, val) in row_vals.iter().enumerate() {
                                let vc = base_vc + ci;
                                if vc >= cols.len() {
                                    break;
                                }
                                let _ = apply_paste_cell(
                                    ws,
                                    dp,
                                    ti,
                                    fr,
                                    cols[vc].col_idx,
                                    real_cols,
                                    &self.joined_metas,
                                    self.live_sync_enabled,
                                    val,
                                );
                            }
                        }
                        self.rejoin_active();
                        self.refresh_catalog_cache();
                        *toast = Some(format!(
                            "Appended {} new row(s) from clipboard ({} file(s) aligned).",
                            rows.len(),
                            paths.len()
                        ));
                    }
                    Err(e) => *toast = Some(format!("Paste new row(s) failed: {e}")),
                }
            }
        }
    }

    fn handle_panel_action(&mut self, act: PanelAction, toast: &mut Option<String>) {
        match act {
            PanelAction::None => {}
            PanelAction::RunFindEverywhere => self.run_find_everywhere(),
            PanelAction::OpenAllFiles => self.spawn_open_all(),
            PanelAction::JumpToHit {
                doc_path,
                table_idx,
                file_row,
            } => {
                self.select_table(doc_path, table_idx);
                self.grid_state.sel_anchor = Some((file_row, 0));
                self.grid_state.sel_cursor = Some((file_row, 0));
                self.grid_state.scroll_to_row = Some(file_row);
            }
            PanelAction::JumpToCell {
                doc_path,
                table_idx,
                file_row,
                col,
            } => {
                self.select_table(doc_path, table_idx);
                let (vis_row, vis_col) =
                    if let (Some(ref ws), Some(ref dp)) = (&self.ws, &self.active_doc) {
                        if let Some(t) = ws.doc(dp).and_then(|d| d.tables.get(self.active_table)) {
                            let vr = t
                                .view
                                .iter()
                                .position(|&r| r as usize == file_row)
                                .unwrap_or(file_row);
                            let cols = grid::build_grid_columns(t, &self.joined_metas);
                            let vc = cols.iter().position(|c| c.col_idx == col).unwrap_or(0);
                            (vr, vc)
                        } else {
                            (file_row, 0)
                        }
                    } else {
                        (file_row, 0)
                    };
                self.grid_state.sel_anchor = Some((vis_row, vis_col));
                self.grid_state.sel_cursor = Some((vis_row, vis_col));
                self.grid_state.scroll_to_row = Some(vis_row);
                self.set_inspector_open(true);
            }
            PanelAction::RunHealthCheck => self.spawn_health_check(),
            PanelAction::AutoFixStringBugs => {
                if let (Some(ref mut ws), Some(ref rep)) =
                    (&mut self.ws, &self.panels_state.health_report)
                {
                    let fix_rep = health::auto_fix_string_bugs(ws, rep);
                    *toast = Some(format!(
                        "Auto-fixed {} cell(s) across {} file(s) ({} skipped).",
                        fix_rep.cells_fixed, fix_rep.files_touched, fix_rep.skipped
                    ));
                    if fix_rep.cells_fixed > 0 {
                        self.rejoin_active();
                        self.spawn_health_check();
                    }
                }
            }
            PanelAction::JumpByTableName(tname) => {
                self.open_table_by_name(&tname);
            }
            PanelAction::SyncTableByKey {
                file_key,
                table_name,
            } => {
                if let Some(ref mut ws) = self.ws {
                    if let Some(dp) = ws.file_for_key(&file_key) {
                        let _ = ws.open_file(&dp);
                        if let Some(ti) = ws
                            .doc(&dp)
                            .and_then(|d| d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(&table_name)))
                        {
                            match ws.sync_table_from_server(&dp, ti, false) {
                                Ok(plan) => {
                                    *toast = Some(format!(
                                        "Synced {} cell(s) in {}.",
                                        plan.total_cells, table_name
                                    ));
                                    self.rejoin_active();
                                }
                                Err(e) => *toast = Some(format!("Sync failed: {e}")),
                            }
                        }
                    }
                }
            }
            PanelAction::ExecuteCommand(cmd) => self.execute_command(cmd, toast),
            PanelAction::GoToRow(r) => {
                self.grid_state.sel_anchor = Some((r, 0));
                self.grid_state.sel_cursor = Some((r, 0));
                self.grid_state.scroll_to_row = Some(r);
            }
            PanelAction::ReplaceNext | PanelAction::ReplaceAll => {
                let all = matches!(act, PanelAction::ReplaceAll);
                let find = self.panels_state.fr_find.clone();
                let repl = self.panels_state.fr_replace.clone();
                if find.is_empty() {
                    return;
                }
                let (Some(ref mut ws), Some(ref dp)) = (&mut self.ws, &self.active_doc) else {
                    return;
                };
                let ti = self.active_table;
                let (view, real_cols) = {
                    let Some(doc) = ws.doc(dp) else { return };
                    let t = &doc.tables[ti];
                    (t.view.clone(), t.cols.len())
                };
                let case = self.panels_state.fr_case_sensitive;
                let all_cols = self.panels_state.fr_all_cols;
                let cur_col = self
                    .grid_state
                    .sel_cursor
                    .and_then(|(_, vc)| {
                        let t = &ws.doc(dp)?.tables[ti];
                        grid::build_grid_columns(t, &self.joined_metas)
                            .get(vc)
                            .map(|c| c.col_idx)
                    })
                    .unwrap_or(0);

                let mut replaced = 0usize;
                'outer: for &fr_u32 in &view {
                    let fr = fr_u32 as usize;
                    let col_range = if all_cols { 0..real_cols } else { cur_col..(cur_col + 1).min(real_cols) };
                    for c in col_range {
                        let mut cur = String::new();
                        ws.doc(dp).unwrap().tables[ti].cell_text(fr, c, &mut cur);
                        let matched = if case {
                            cur.contains(&find)
                        } else {
                            cur.to_ascii_lowercase().contains(&find.to_ascii_lowercase())
                        };
                        if matched {
                            let new_val = if case {
                                cur.replace(&find, &repl)
                            } else {
                                // simple case-insensitive replace
                                let lower_cur = cur.to_ascii_lowercase();
                                let lower_find = find.to_ascii_lowercase();
                                if let Some(pos) = lower_cur.find(&lower_find) {
                                    format!("{}{}{}", &cur[..pos], repl, &cur[pos + find.len()..])
                                } else {
                                    cur.clone()
                                }
                            };
                            if let Ok(EditResult { changed: true, .. }) =
                                ws.set_cell_with_links(dp, ti, fr, c, &new_val)
                            {
                                replaced += 1;
                                if !all {
                                    break 'outer;
                                }
                            }
                        }
                    }
                }
                self.panels_state.fr_status = format!("Replaced {replaced} occurrence(s).");
                if replaced > 0 {
                    self.rejoin_active();
                }
            }
            PanelAction::ApplySyncPreview {
                doc_path,
                table_idx,
            } => {
                if let Some(ref mut ws) = self.ws {
                    match ws.sync_table_from_server(&doc_path, table_idx, false) {
                        Ok(plan) => {
                            *toast = Some(format!(
                                "Synced {} cell(s) from server.",
                                plan.total_cells
                            ));
                            self.rejoin_active();
                        }
                        Err(e) => *toast = Some(format!("Sync failed: {e}")),
                    }
                }
            }
            PanelAction::ApplyWorkbookReview => {
                let Some(modal) = self.panels_state.workbook_review.take() else {
                    return;
                };
                let Some(mut ws) = self.ws.take() else {
                    return;
                };
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Applying & saving workbook...".into());
                let del = modal.delete_missing;
                match modal.source {
                    WorkbookReviewSource::Single { target, xlsx_path } => {
                        std::thread::spawn(move || {
                            let result =
                                workbook_api::apply_import_workbook(&mut ws, &target, &xlsx_path, del);
                            let catalog = ws.catalog();
                            let _ = tx.send(BgPayload::AppliedImportSingle {
                                ws,
                                catalog,
                                result,
                            });
                        });
                    }
                    WorkbookReviewSource::All { workbook_dir, .. } => {
                        std::thread::spawn(move || {
                            let result =
                                workbook_api::apply_import_all(&mut ws, &workbook_dir, del);
                            let catalog = ws.catalog();
                            let _ = tx.send(BgPayload::AppliedImportAll {
                                ws,
                                catalog,
                                result,
                            });
                        });
                    }
                }
            }
            PanelAction::ConvertItemInMemory { doc_path, target } => {
                let res = self.ws.as_mut().and_then(|ws| {
                    let doc = ws.doc(&doc_path)?;
                    Some(item_version::convert_document(doc, target, &ws.reg))
                });
                match res {
                    Some(Ok((converted, rep))) => {
                        let new_tcount = converted.tables.len();
                        if let Some(ref mut ws) = self.ws {
                            ws.docs.insert(doc_path.clone(), converted);
                        }
                        if self.active_doc.as_ref() == Some(&doc_path)
                            && self.active_table >= new_tcount
                        {
                            self.active_table = new_tcount.saturating_sub(1);
                        }
                        self.refresh_catalog_cache();
                        self.rejoin_active();
                        let dropped_total: usize = rep.dropped_rows.iter().map(|(_, c)| *c).sum();
                        *toast = Some(format!(
                            "Converted {} -> {} in memory ({} resized table(s), {} dropped row(s)). Use Save / Save As to write.",
                            rep.from.label(),
                            rep.to.label(),
                            rep.resized_tables.len(),
                            dropped_total
                        ));
                    }
                    Some(Err(e)) => *toast = Some(format!("Format conversion failed: {e}")),
                    None => *toast = Some("Active document is no longer open.".into()),
                }
            }
            PanelAction::ExportItemConverted { doc_path, target } => {
                let converted = self.ws.as_ref().and_then(|ws| {
                    let doc = ws.doc(&doc_path)?;
                    Some(item_version::convert_document(doc, target, &ws.reg))
                });
                match converted {
                    Some(Ok((conv, rep))) => {
                        let stem = doc_path
                            .file_stem()
                            .and_then(|s| s.to_str())
                            .unwrap_or("Item");
                        let suffix = match target {
                            ItemFormatVersion::Aop415 => "415",
                            ItemFormatVersion::Rf455 => "455",
                        };
                        if let Some(out) = rfd::FileDialog::new()
                            .set_file_name(format!("{stem}_{suffix}.edf"))
                            .add_filter("RF Encrypted EDF", &["edf"])
                            .save_file()
                        {
                            match std::fs::write(&out, conv.to_bytes()) {
                                Ok(()) => {
                                    *toast = Some(format!(
                                        "Exported {} -> {} to {}",
                                        rep.from.label(),
                                        rep.to.label(),
                                        out.display()
                                    ));
                                }
                                Err(e) => *toast = Some(format!("Export write failed: {e}")),
                            }
                        }
                    }
                    Some(Err(e)) => *toast = Some(format!("Format conversion failed: {e}")),
                    None => *toast = Some("Active document is no longer open.".into()),
                }
            }
            PanelAction::OpenItemTargetFile { target } => {
                let mut dlg = rfd::FileDialog::new().add_filter("RF Item EDF", &["edf"]);
                if target == ItemFormatVersion::Rf455 {
                    let tw = Path::new(r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable");
                    if tw.is_dir() {
                        dlg = dlg.set_directory(tw);
                    }
                } else if let Some(cd) = self.ws.as_ref().and_then(|w| w.client_dir()) {
                    if cd.is_dir() {
                        dlg = dlg.set_directory(cd);
                    }
                }
                if let Some(file) = dlg.pick_file() {
                    if let Some(ref mut ws) = self.ws {
                        match ws.open_file(&file) {
                            Ok(np) => {
                                self.refresh_catalog_cache();
                                self.select_table(np, 0);
                            }
                            Err(e) => *toast = Some(format!("Open file failed: {e}")),
                        }
                    }
                }
            }
        }
    }

    fn populate_importer_target_paths(&mut self) {
        if self.importer_state.target_client_root.as_os_str().is_empty() {
            if let Some(parent) = self
                .ws
                .as_ref()
                .and_then(|w| w.client_dir())
                .and_then(|c| c.parent().map(item_importer::strip_win_verbatim))
            {
                self.importer_state.target_client_root = parent;
            }
        }
        if self.importer_state.base_item_spr.as_os_str().is_empty() {
            let root_opt = (!self.importer_state.target_client_root.as_os_str().is_empty())
                .then_some(self.importer_state.target_client_root.as_path());
            if let Some(spr) = item_importer::detect_default_base_item_spr(root_opt) {
                self.importer_state.base_item_spr = item_importer::strip_win_verbatim(&spr);
            }
        }
    }

    fn open_importer_modal(&mut self) {
        self.importer_state.open = true;
        if std::env::var("SYNAPTIX_AUTOTEST_IMPORTER").as_deref() == Ok("1")
            && std::env::var("SYNAPTIX_AUTOTEST_IMPORTER_TAB").as_deref() == Ok("extended")
        {
            self.importer_state.active_tab = ImporterTab::Extended;
        }
        self.populate_importer_target_paths();
        if self.importer_state.scan.is_none() && self.importer_state.donor_dir.is_dir() {
            self.spawn_donor_scan();
        }
    }

    fn spawn_donor_scan(&mut self) {
        if self.bg_rx.is_some() {
            return;
        }
        self.populate_importer_target_paths();
        let Some(mut ws) = self.ws.take() else {
            return;
        };
        let donor_dir = self.importer_state.donor_dir.clone();
        let (tx, rx) = mpsc::channel();
        self.bg_rx = Some(rx);
        self.busy_label = Some("Scanning 4.55 donor DataTable...".into());
        std::thread::spawn(move || {
            let result = item_importer::scan_donor_diff(&mut ws, &donor_dir);
            let ext_result = extended_importer::scan_extended_donor(&mut ws, &donor_dir);
            let _ = tx.send(BgPayload::DonorScanned {
                ws,
                result,
                ext_result,
            });
        });
    }

    fn handle_importer_action(&mut self, act: ImporterAction, toast: &mut Option<String>) {
        match act {
            ImporterAction::None => {}
            ImporterAction::BrowseDonor => {
                let mut dlg = rfd::FileDialog::new();
                if self.importer_state.donor_dir.is_dir() {
                    dlg = dlg.set_directory(&self.importer_state.donor_dir);
                }
                if let Some(dir) = dlg.pick_folder() {
                    self.importer_state.donor_dir = dir;
                    self.spawn_donor_scan();
                }
            }
            ImporterAction::BrowseTargetClient => {
                let mut dlg = rfd::FileDialog::new();
                if self.importer_state.target_client_root.is_dir() {
                    dlg = dlg.set_directory(&self.importer_state.target_client_root);
                }
                if let Some(dir) = dlg.pick_folder() {
                    self.importer_state.target_client_root = dir.clone();
                    self.importer_state.base_item_spr =
                        item_importer::detect_default_base_item_spr(Some(&dir))
                            .unwrap_or_default();
                }
            }
            ImporterAction::ScanDonor => {
                self.spawn_donor_scan();
            }
            ImporterAction::ApplySelected(sels, opts) => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(mut ws) = self.ws.take() else {
                    return;
                };
                let donor_dir = self.importer_state.donor_dir.clone();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Importing {} item(s) to 4.15...", sels.len()));
                std::thread::spawn(move || {
                    let result =
                        item_importer::apply_import_with_options(&mut ws, &donor_dir, &sels, &opts);
                    let catalog = ws.catalog();
                    let _ = tx.send(BgPayload::DonorImported {
                        ws,
                        catalog,
                        result,
                    });
                });
                *toast = Some("Cross-version import started...".into());
            }
            ImporterAction::ApplyExtended(sels, opts) => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(mut ws) = self.ws.take() else {
                    return;
                };
                let donor_dir = self.importer_state.donor_dir.clone();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label =
                    Some(format!("Importing {} extended entry(s) to 4.15...", sels.len()));
                std::thread::spawn(move || {
                    let result = extended_importer::apply_extended_import(
                        &mut ws,
                        &donor_dir,
                        &sels,
                        &opts,
                    );
                    let catalog = ws.catalog();
                    let _ = tx.send(BgPayload::ExtendedImported {
                        ws,
                        catalog,
                        result,
                    });
                });
                *toast = Some("Extended cross-version import started...".into());
            }
        }
    }

    fn open_localize_modal(&mut self, tab: LocalizeTab, new_locale: bool) {
        if let Some(ref ws) = self.ws {
            if !ws.locale.is_empty() {
                self.localize_state.dst_locale = ws.locale.clone();
            }
        }
        self.localize_state.sub_tab = tab;
        self.localize_state.new_locale_open = new_locale;
        self.localize_state.open = true;
    }

    fn handle_localize_action(&mut self, act: LocalizeAction, toast: &mut Option<String>) {
        match act {
            LocalizeAction::None => {}
            LocalizeAction::ToggleUtf8Nd => {
                if let Some(ref mut ws) = self.ws {
                    let next = !ws.force_utf8_nd;
                    ws.set_force_utf8_nd(next);
                    self.rejoin_active();
                    *toast = Some(if next {
                        "UTF-8 ND mode enabled.".into()
                    } else {
                        "UTF-8 ND mode disabled (using locale CodePage).".into()
                    });
                }
            }
            LocalizeAction::CloneLocale {
                src,
                dst,
                overwrite,
            } => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(mut ws) = self.ws.take() else { return };
                let Some(client_dir) = ws.client_dir() else {
                    self.ws = Some(ws);
                    *toast = Some("No Client/DataTable directory in workspace.".into());
                    return;
                };
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Cloning locale {src} -> {dst}..."));
                std::thread::spawn(move || {
                    let result = localize::clone_locale(&client_dir, &src, &dst, overwrite);
                    let catalog = ws.catalog();
                    let locales = ws.locales();
                    let _ = tx.send(BgPayload::ClonedLocale {
                        ws,
                        catalog,
                        locales,
                        result,
                    });
                });
            }
            LocalizeAction::HarvestSibling(loc) => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(ws) = self.ws.take() else { return };
                let Some(client_dir) = ws.client_dir() else {
                    self.ws = Some(ws);
                    *toast = Some("No Client/DataTable directory in workspace.".into());
                    return;
                };
                let src_dir = client_dir.join(&self.localize_state.src_locale);
                let dst_dir = client_dir.join(&loc);
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Harvesting TM from {loc}..."));
                std::thread::spawn(move || {
                    let result = localize::harvest_from_dirs(&ws.reg, &src_dir, &dst_dir);
                    let _ = tx.send(BgPayload::HarvestedTm { ws, result });
                });
            }
            LocalizeAction::HarvestPickFolder => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(dst_dir) = rfd::FileDialog::new().pick_folder() else {
                    return;
                };
                let Some(ws) = self.ws.take() else { return };
                let Some(client_dir) = ws.client_dir() else {
                    self.ws = Some(ws);
                    *toast = Some("No Client/DataTable directory in workspace.".into());
                    return;
                };
                let src_dir = client_dir.join(&self.localize_state.src_locale);
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Harvesting TM from folder...".into());
                std::thread::spawn(move || {
                    let result = localize::harvest_from_dirs(&ws.reg, &src_dir, &dst_dir);
                    let _ = tx.send(BgPayload::HarvestedTm { ws, result });
                });
            }
            LocalizeAction::AutoHarvestOfficialTm => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(ws) = self.ws.take() else { return };
                let client_dir = ws.client_dir();
                let src_loc = self.localize_state.src_locale.clone();
                let dst_loc = self.localize_state.dst_locale.clone();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Harvesting official RF TM ({src_loc} -> {dst_loc})..."));
                std::thread::spawn(move || {
                    let result = localize::harvest_official_tm_from_donors(
                        &ws.reg,
                        client_dir.as_deref(),
                        &src_loc,
                        &dst_loc,
                    );
                    let _ = tx.send(BgPayload::HarvestedTm { ws, result });
                });
            }
            LocalizeAction::LoadPresetForTarget => {
                let dst = self.localize_state.dst_locale.clone();
                let mut starter = OfflineTranslator::starter_for_locale(&dst);
                let has_rules = !starter.patterns.is_empty() || !starter.glossary.is_empty();
                starter.tm = std::mem::take(&mut self.localize_state.translator.tm);
                self.localize_state.translator = starter;
                let msg = if has_rules {
                    format!("Loaded RF starter preset for {dst}.")
                } else {
                    format!(
                        "No built-in preset for {dst} (supported: {}).",
                        OfflineTranslator::supported_preset_locales().join(", ")
                    )
                };
                self.localize_state.status_note = msg.clone();
                *toast = Some(msg);
            }
            LocalizeAction::BatchSyncLocales(targets) => {
                if self.bg_rx.is_some() || targets.is_empty() {
                    return;
                }
                let Some(mut ws) = self.ws.take() else { return };
                let Some(client_dir) = ws.client_dir() else {
                    self.ws = Some(ws);
                    *toast = Some("No Client/DataTable directory in workspace.".into());
                    return;
                };
                let src_loc = self.localize_state.src_locale.clone();
                let force_utf8 = ws.force_utf8_nd;
                let root_folder = client_dir.parent().unwrap_or(&client_dir).to_path_buf();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!(
                    "Batch syncing {} locale(s) from {src_loc}...",
                    targets.len()
                ));
                std::thread::spawn(move || {
                    let result = localize::batch_sync_locales_from_master(
                        &ws.reg,
                        &client_dir,
                        &src_loc,
                        &targets,
                        force_utf8,
                    );
                    if result.is_ok() {
                        let _ = ws.open_folder(&root_folder);
                    }
                    let catalog = ws.catalog();
                    let locales = ws.locales();
                    let _ = tx.send(BgPayload::BatchSyncedLocales {
                        ws,
                        catalog,
                        locales,
                        result,
                    });
                });
            }
            LocalizeAction::LoadTmTsv => {
                if let Some(p) = rfd::FileDialog::new()
                    .add_filter("TSV Translation Memory", &["tsv", "txt"])
                    .pick_file()
                {
                    match TranslationMemory::load_tsv(&p) {
                        Ok(tm) => {
                            let added = tm.len();
                            for (k, v) in tm.entries {
                                self.localize_state.translator.tm.entries.insert(k, v);
                            }
                            let msg = format!(
                                "Loaded {added} TM pair(s). Total: {}.",
                                self.localize_state.translator.tm.len()
                            );
                            self.localize_state.status_note = msg.clone();
                            *toast = Some(msg);
                        }
                        Err(e) => *toast = Some(format!("Load TM failed: {e}")),
                    }
                }
            }
            LocalizeAction::SaveTmTsv => {
                if let Some(p) = rfd::FileDialog::new()
                    .set_file_name("rf_tm.tsv")
                    .add_filter("TSV Translation Memory", &["tsv"])
                    .save_file()
                {
                    match self.localize_state.translator.tm.save_tsv(&p) {
                        Ok(()) => {
                            let msg = format!(
                                "Saved {} TM pair(s) to {}.",
                                self.localize_state.translator.tm.len(),
                                p.display()
                            );
                            self.localize_state.status_note = msg.clone();
                            *toast = Some(msg);
                        }
                        Err(e) => *toast = Some(format!("Save TM failed: {e}")),
                    }
                }
            }
            LocalizeAction::LoadRulesTsv => {
                if let Some(p) = rfd::FileDialog::new()
                    .add_filter("TSV Localization Rules", &["tsv", "txt"])
                    .pick_file()
                {
                    match self.localize_state.translator.load_rules_tsv(&p) {
                        Ok(()) => {
                            let msg = format!("Loaded rules from {}.", p.display());
                            self.localize_state.status_note = msg.clone();
                            *toast = Some(msg);
                        }
                        Err(e) => *toast = Some(format!("Load rules failed: {e}")),
                    }
                }
            }
            LocalizeAction::SaveRulesTsv => {
                if let Some(p) = rfd::FileDialog::new()
                    .set_file_name("rf_rules.tsv")
                    .add_filter("TSV Localization Rules", &["tsv"])
                    .save_file()
                {
                    match self.localize_state.translator.save_rules_tsv(&p) {
                        Ok(()) => {
                            let msg = format!("Saved rules to {}.", p.display());
                            self.localize_state.status_note = msg.clone();
                            *toast = Some(msg);
                        }
                        Err(e) => *toast = Some(format!("Save rules failed: {e}")),
                    }
                }
            }
            LocalizeAction::RunAutoTranslate => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(mut ws) = self.ws.take() else { return };
                let src = self.localize_state.src_locale.clone();
                let dst = self.localize_state.dst_locale.clone();
                let enc = active_dst_encoding(&dst, ws.force_utf8_nd);
                let translator = self.localize_state.translator.clone();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Auto-translating {src} -> {dst}..."));
                std::thread::spawn(move || {
                    let result =
                        localize::preview_auto_translate(&mut ws, &src, &dst, enc, &translator);
                    let _ = tx.send(BgPayload::AutoTranslatedPreview { ws, result });
                });
            }
            LocalizeAction::ExportPack {
                missing_only,
                is_xlsx,
            } => {
                if self.bg_rx.is_some() {
                    return;
                }
                let ext = if is_xlsx { "xlsx" } else { "tsv" };
                let tag = if missing_only { "missing" } else { "all" };
                let default_name = format!(
                    "pack_{}_{}_{tag}.{ext}",
                    self.localize_state.src_locale, self.localize_state.dst_locale
                );
                let mut dlg = rfd::FileDialog::new().set_file_name(&default_name);
                dlg = if is_xlsx {
                    dlg.add_filter("Excel Workbook", &["xlsx"])
                } else {
                    dlg.add_filter("TSV Pack", &["tsv"])
                };
                let Some(out_path) = dlg.save_file() else {
                    return;
                };
                let Some(mut ws) = self.ws.take() else { return };
                let src = self.localize_state.src_locale.clone();
                let dst = self.localize_state.dst_locale.clone();
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Exporting Translation Pack...".into());
                std::thread::spawn(move || {
                    let result = localize::export_translation_pack(
                        &mut ws,
                        &src,
                        &dst,
                        &out_path,
                        missing_only,
                    );
                    let _ = tx.send(BgPayload::ExportedLocPack { ws, result });
                });
            }
            LocalizeAction::ImportPackPreview => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(in_path) = rfd::FileDialog::new()
                    .add_filter("Translation Pack", &["xlsx", "tsv"])
                    .pick_file()
                else {
                    return;
                };
                let Some(mut ws) = self.ws.take() else { return };
                let src = self.localize_state.src_locale.clone();
                let dst = self.localize_state.dst_locale.clone();
                let enc = active_dst_encoding(&dst, ws.force_utf8_nd);
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some("Importing Translation Pack...".into());
                std::thread::spawn(move || {
                    let result = localize::preview_import_translation_pack(
                        &mut ws, &src, &dst, enc, &in_path,
                    );
                    let _ = tx.send(BgPayload::ImportedLocPackPreview { ws, result });
                });
            }
            LocalizeAction::ApplyAndSave => {
                if self.bg_rx.is_some() {
                    return;
                }
                let Some(preview) = self.localize_state.preview.clone() else {
                    return;
                };
                let Some(mut ws) = self.ws.take() else { return };
                let dst = self.localize_state.dst_locale.clone();
                let enc = active_dst_encoding(&dst, ws.force_utf8_nd);
                let skip_errors = self.localize_state.skip_errors;
                let (tx, rx) = mpsc::channel();
                self.bg_rx = Some(rx);
                self.busy_label = Some(format!("Applying & saving {dst} localization..."));
                std::thread::spawn(move || {
                    let result = localize::apply_localization_preview(
                        &mut ws,
                        &dst,
                        enc,
                        &preview,
                        skip_errors,
                    );
                    let catalog = ws.catalog();
                    let _ = tx.send(BgPayload::AppliedLocPreview {
                        ws,
                        catalog,
                        result,
                    });
                });
            }
        }
    }
}

use synaptix_parser::workspace::EditResult;

/// Applies a single pasted cell value to either a real table column or a joined ND column.
#[allow(clippy::too_many_arguments)]
fn apply_paste_cell(
    ws: &mut ParserWorkspace,
    dp: &Path,
    ti: usize,
    fr: usize,
    col_idx: usize,
    real_cols: usize,
    joined_metas: &[JoinedColumnMeta],
    live_sync: bool,
    val: &str,
) -> bool {
    if col_idx < real_cols {
        if live_sync {
            matches!(
                ws.set_cell_with_links(dp, ti, fr, col_idx, val),
                Ok(EditResult { changed: true, .. })
            )
        } else {
            ws.docs
                .get_mut(dp)
                .is_some_and(|d| matches!(d.set_cell(ti, fr, col_idx, val), Ok(true)))
        }
    } else {
        let extra_idx = col_idx - real_cols;
        if let Some(meta) = joined_metas.iter().find(|m| m.extra_idx == extra_idx) {
            joins::edit_joined_cell(ws, meta, dp, ti, fr, val).is_ok()
        } else {
            false
        }
    }
}
