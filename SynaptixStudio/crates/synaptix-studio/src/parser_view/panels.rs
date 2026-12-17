use crate::emblems::{hairline, paint_vertical_gradient};
use crate::theme::{
    self, ACCENT, AMBER, BEVEL_TOP, BG_CANVAS, BG_CARD, BG_HOVER, BG_PANEL_SUB, BORDER,
    BORDER_LIGHT, DANGER, SUCCESS, TEXT_BLUE, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY,
};
use crate::widgets::{
    modal_close_btn, paint_animated_chevron, paint_icon, studio_btn, studio_compact_btn,
    studio_icon_btn, ButtonVariant, StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Id, Key, Layout,
    Modal, Rect, RichText, ScrollArea, Sense, Stroke, StrokeKind, Ui,
};
use std::path::PathBuf;
use synaptix_parser::health::{FindHit, HealthReport};
use synaptix_parser::item_version::ItemFormatVersion;
use synaptix_parser::workbook_api::{WorkbookImportPreview, WorkbookTarget};
use synaptix_parser::workspace::SyncPlan;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BottomTab {
    FindEverywhere,
    HealthCheck,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AuditFilter {
    All,
    IssuesOnly,
    StringBugs,
    MissingDb,
    RowCode,
    Drift,
    Assets,
    ItemAssets,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum WorkbookScopeFilter {
    All,
    CS,
    S,
    C,
    N,
    New,
    Del,
    Errors,
}

pub enum WorkbookReviewSource {
    Single {
        target: WorkbookTarget,
        xlsx_path: PathBuf,
    },
    All {
        workbook_dir: PathBuf,
    },
}

pub struct WorkbookReviewModal {
    pub title: String,
    pub source: WorkbookReviewSource,
    pub preview: WorkbookImportPreview,
    pub scope_filter: WorkbookScopeFilter,
    pub delete_missing: bool,
}

pub struct SyncPreviewModal {
    pub doc_path: PathBuf,
    pub table_idx: usize,
    pub plan: SyncPlan,
}

pub struct ItemVersionModal {
    pub doc_path: PathBuf,
    pub current: ItemFormatVersion,
    pub target: ItemFormatVersion,
    pub is_nditem: bool,
    pub table_count: usize,
}

pub struct PanelsState {
    pub bottom_open: bool,
    pub bottom_tab: BottomTab,
    pub bottom_height: f32,

    // Find Everywhere
    pub find_query: String,
    pub find_exact: bool,
    pub find_numbers: bool,
    pub find_hits: Vec<FindHit>,

    // Health Check / Client <-> Server Audit
    pub health_report: Option<HealthReport>,
    pub audit_filter: AuditFilter,
    pub audit_collapsed_drift: bool,
    pub audit_collapsed_items: bool,
    pub audit_collapsed_strings: bool,
    pub audit_collapsed_missing: bool,
    pub audit_collapsed_assets: bool,
    pub audit_collapsed_item_assets: bool,

    // Modals
    pub command_palette_open: bool,
    pub command_filter: String,
    pub find_replace_open: bool,
    pub fr_find: String,
    pub fr_replace: String,
    pub fr_case_sensitive: bool,
    pub fr_all_cols: bool,
    pub fr_status: String,

    pub goto_row_open: bool,
    pub goto_input: String,

    pub workbook_review: Option<WorkbookReviewModal>,
    pub sync_preview: Option<SyncPreviewModal>,
    pub item_version_modal: Option<ItemVersionModal>,
}

impl Default for PanelsState {
    fn default() -> Self {
        Self {
            bottom_open: false,
            bottom_tab: BottomTab::FindEverywhere,
            bottom_height: 220.0,
            find_query: String::new(),
            find_exact: false,
            find_numbers: false,
            find_hits: Vec::new(),
            health_report: None,
            audit_filter: AuditFilter::All,
            audit_collapsed_drift: false,
            audit_collapsed_items: false,
            audit_collapsed_strings: false,
            audit_collapsed_missing: false,
            audit_collapsed_assets: false,
            audit_collapsed_item_assets: false,
            command_palette_open: false,
            command_filter: String::new(),
            find_replace_open: false,
            fr_find: String::new(),
            fr_replace: String::new(),
            fr_case_sensitive: false,
            fr_all_cols: false,
            fr_status: String::new(),
            goto_row_open: false,
            goto_input: String::new(),
            workbook_review: None,
            sync_preview: None,
            item_version_modal: None,
        }
    }
}

pub enum PanelAction {
    None,
    RunFindEverywhere,
    OpenAllFiles,
    JumpToHit {
        doc_path: PathBuf,
        table_idx: usize,
        file_row: usize,
    },
    JumpToCell {
        doc_path: PathBuf,
        table_idx: usize,
        file_row: usize,
        col: usize,
    },
    RunHealthCheck,
    AutoFixStringBugs,
    JumpByTableName(String),
    SyncTableByKey {
        file_key: String,
        table_name: String,
    },
    ExecuteCommand(&'static str),
    ReplaceNext,
    ReplaceAll,
    GoToRow(usize),
    ApplyWorkbookReview,
    ApplySyncPreview {
        doc_path: PathBuf,
        table_idx: usize,
    },
    ConvertItemInMemory {
        doc_path: PathBuf,
        target: ItemFormatVersion,
    },
    ExportItemConverted {
        doc_path: PathBuf,
        target: ItemFormatVersion,
    },
    OpenItemTargetFile {
        target: ItemFormatVersion,
    },
}

pub fn draw_bottom_panel(ui: &mut Ui, state: &mut PanelsState) -> PanelAction {
    let mut action = PanelAction::None;
    let hl = hairline(ui.ctx());

    ui.add_space(4.0);
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        for (tab, icon, label) in [
            (
                BottomTab::FindEverywhere,
                StudioIcon::Search,
                "Find Everywhere",
            ),
            (
                BottomTab::HealthCheck,
                StudioIcon::ShieldCheck,
                "Client <-> Server Audit",
            ),
        ] {
            let active = state.bottom_tab == tab;
            let variant = if active {
                ButtonVariant::Active
            } else {
                ButtonVariant::Secondary
            };
            let resp = studio_compact_btn(ui, Some(icon), label, variant, true);
            if active {
                let r = resp.rect;
                ui.painter().line_segment(
                    [
                        pos2(r.left() + 6.0, r.bottom() - 1.0),
                        pos2(r.right() - 6.0, r.bottom() - 1.0),
                    ],
                    Stroke::new(2.0, ACCENT),
                );
            }
            if resp.clicked() {
                state.bottom_tab = tab;
            }
        }
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            ui.add_space(8.0);
            if modal_close_btn(ui, "bottom_panel_close").clicked() {
                state.bottom_open = false;
            }
        });
    });

    ui.add_space(4.0);
    let div = ui.available_rect_before_wrap();
    ui.painter().line_segment(
        [pos2(div.left(), div.top()), pos2(div.right(), div.top())],
        Stroke::new(hl, BORDER),
    );
    ui.add_space(4.0);

    match state.bottom_tab {
        BottomTab::FindEverywhere => {
            ui.horizontal(|ui| {
                ui.add_space(10.0);
                let te = egui::TextEdit::singleline(&mut state.find_query)
                    .hint_text("Search across all open files (Ctrl+Shift+F)...")
                    .desired_width(260.0)
                    .font(FontId::proportional(11.5));
                let resp = ui.add(te);
                if resp.changed() || (resp.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter)))
                {
                    action = PanelAction::RunFindEverywhere;
                }
                if ui.checkbox(&mut state.find_exact, "Exact").changed() {
                    action = PanelAction::RunFindEverywhere;
                }
                if ui.checkbox(&mut state.find_numbers, "Numbers").changed() {
                    action = PanelAction::RunFindEverywhere;
                }
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::FolderOpen),
                    "Open All Files",
                    ButtonVariant::Secondary,
                    true,
                )
                .clicked()
                {
                    action = PanelAction::OpenAllFiles;
                }
                ui.label(
                    RichText::new(format!("{} hit(s)", state.find_hits.len()))
                        .color(TEXT_MUTED)
                        .monospace()
                        .size(10.5),
                );
            });

            ui.add_space(4.0);
            let row_h = 22.0;
            ScrollArea::vertical()
                .id_salt("find_everywhere_scroll")
                .auto_shrink([false, false])
                .show_rows(ui, row_h, state.find_hits.len(), |ui, range| {
                    for idx in range {
                        let hit = &state.find_hits[idx];
                        let (rect, resp) = ui.allocate_exact_size(
                            vec2(ui.available_width(), row_h),
                            Sense::click(),
                        );
                        if resp.hovered() {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                            ui.painter().rect_filled(rect, CornerRadius::ZERO, BG_HOVER);
                        }
                        let loc = format!(
                            "{}  |  {}  |  row {}  |  {}",
                            hit.file_label, hit.table_name, hit.file_row, hit.col_name
                        );
                        ui.painter().text(
                            pos2(rect.left() + 12.0, rect.center().y),
                            Align2::LEFT_CENTER,
                            loc,
                            FontId::proportional(11.0),
                            if hit.is_extra { ACCENT } else { TEXT_MUTED },
                        );
                        ui.painter().text(
                            pos2(rect.left() + 360.0, rect.center().y),
                            Align2::LEFT_CENTER,
                            &hit.value,
                            FontId::monospace(11.0),
                            TEXT_PRIMARY,
                        );
                        if resp.clicked() {
                            action = PanelAction::JumpToHit {
                                doc_path: hit.doc_path.clone(),
                                table_idx: hit.table_idx,
                                file_row: hit.file_row,
                            };
                        }
                    }
                });
        }
        BottomTab::HealthCheck => {
            ui.horizontal(|ui| {
                ui.add_space(10.0);
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::ShieldCheck),
                    "Run Full Audit",
                    ButtonVariant::Primary,
                    true,
                )
                .clicked()
                {
                    action = PanelAction::RunHealthCheck;
                }
                ui.add_space(4.0);
                for (filt, label) in [
                    (AuditFilter::All, "All"),
                    (AuditFilter::IssuesOnly, "Issues Only"),
                    (AuditFilter::StringBugs, "String Bugs"),
                    (AuditFilter::MissingDb, "Missing DB"),
                    (AuditFilter::RowCode, "Row/Code"),
                    (AuditFilter::Drift, "Drift"),
                    (AuditFilter::Assets, "Assets"),
                    (AuditFilter::ItemAssets, "Item Assets"),
                ] {
                    let active = state.audit_filter == filt;
                    let variant = if active {
                        ButtonVariant::Active
                    } else {
                        ButtonVariant::Secondary
                    };
                    let resp = studio_compact_btn(ui, None, label, variant, true);
                    if active {
                        let r = resp.rect;
                        ui.painter().line_segment(
                            [
                                pos2(r.left() + 5.0, r.bottom() - 1.0),
                                pos2(r.right() - 5.0, r.bottom() - 1.0),
                            ],
                            Stroke::new(2.0, ACCENT),
                        );
                    }
                    if resp.clicked() {
                        state.audit_filter = filt;
                    }
                }
                if state.health_report.is_none() {
                    ui.label(
                        RichText::new("Click Run Full Audit to verify Client/ND/Server alignment, string bugs, missing DBs, and assets.")
                            .color(TEXT_DIM)
                            .size(11.0),
                    );
                } else {
                    let has_fixable = state.health_report.as_ref().is_some_and(|r| {
                        r.string_bug_entries.iter().any(|b| {
                            matches!(
                                b.kind,
                                synaptix_parser::health::StringBugKind::Formatting
                                    | synaptix_parser::health::StringBugKind::SuspiciousSymbols
                                    | synaptix_parser::health::StringBugKind::Mojibake
                            )
                        })
                    });
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Spark),
                        "Auto-Fix Safe Bugs",
                        ButtonVariant::AccentSubtle,
                        has_fixable,
                    )
                    .clicked()
                    {
                        action = PanelAction::AutoFixStringBugs;
                    }
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        ui.add_space(10.0);
                        if studio_icon_btn(
                            ui,
                            StudioIcon::CollapseAll,
                            "Collapse All Audit Sections",
                            false,
                            true,
                            true,
                            22.0,
                        )
                        .clicked()
                        {
                            state.audit_collapsed_drift = true;
                            state.audit_collapsed_items = true;
                            state.audit_collapsed_strings = true;
                            state.audit_collapsed_missing = true;
                            state.audit_collapsed_assets = true;
                            state.audit_collapsed_item_assets = true;
                        }
                        if studio_icon_btn(
                            ui,
                            StudioIcon::ExpandAll,
                            "Expand All Audit Sections",
                            false,
                            true,
                            true,
                            22.0,
                        )
                        .clicked()
                        {
                            state.audit_collapsed_drift = false;
                            state.audit_collapsed_items = false;
                            state.audit_collapsed_strings = false;
                            state.audit_collapsed_missing = false;
                            state.audit_collapsed_assets = false;
                            state.audit_collapsed_item_assets = false;
                        }
                    });
                }
            });

            ui.add_space(6.0);
            if let Some(ref rep) = state.health_report {
                // 5 Summary KPI Cards
                let total_items = rep.item_entries.len();
                let synced_items = rep.item_entries.iter().filter(|e| e.in_sync).count();
                let issue_items = total_items.saturating_sub(synced_items);

                let total_rules: usize = rep
                    .relation_entries
                    .iter()
                    .map(|r| r.verified_rules + r.unverified_rules)
                    .sum();
                let total_drift: u32 = rep.relation_entries.iter().map(|r| r.drift_cells).sum();

                let string_bug_count = rep.string_bug_entries.len();
                let missing_db_count = rep.missing_db_entries.len();

                let total_assets_checked: usize =
                    rep.asset_entries.iter().map(|a| a.checked).sum();
                let total_assets_missing: usize =
                    rep.asset_entries.iter().map(|a| a.missing.len()).sum();

                egui::Frame::new()
                    .inner_margin(egui::Margin::symmetric(10, 0))
                    .show(ui, |ui| {
                        let kpis = [
                            (
                                "Row/Code Alignment",
                                format!("{synced_items} / {total_items}"),
                                if issue_items == 0 {
                                    ("All aligned".to_string(), SUCCESS)
                                } else {
                                    (format!("{issue_items} issue(s)"), AMBER)
                                },
                            ),
                            (
                                "Relation Drift",
                                format!("{total_drift} cell(s)"),
                                if total_drift == 0 {
                                    (format!("{total_rules} rules OK"), SUCCESS)
                                } else {
                                    (format!("{total_rules} rules"), AMBER)
                                },
                            ),
                            (
                                "String Bugs",
                                format!("{string_bug_count} bug(s)"),
                                if string_bug_count == 0 {
                                    ("Clean".to_string(), SUCCESS)
                                } else {
                                    ("Inspect".to_string(), DANGER)
                                },
                            ),
                            (
                                "Missing DB",
                                format!("{missing_db_count} missing"),
                                if missing_db_count == 0 {
                                    ("Complete".to_string(), SUCCESS)
                                } else {
                                    ("Check files".to_string(), AMBER)
                                },
                            ),
                            (
                                "Client Assets",
                                format!("{total_assets_checked} checked"),
                                if total_assets_missing == 0 {
                                    ("0 missing".to_string(), SUCCESS)
                                } else {
                                    (format!("{total_assets_missing} missing"), DANGER)
                                },
                            ),
                        ];
                        ui.columns(5, |cols| {
                            for (idx, (title, metric, (sub, col))) in kpis.into_iter().enumerate() {
                                cols[idx].scope(|ui| {
                                    let card_resp = theme::card_frame()
                                        .stroke(Stroke::new(hl, BORDER))
                                        .corner_radius(CornerRadius::same(5))
                                        .inner_margin(egui::Margin::symmetric(10, 6))
                                        .show(ui, |ui| {
                                            ui.set_min_width(ui.available_width());
                                            ui.horizontal(|ui| {
                                                ui.label(
                                                    RichText::new(title)
                                                        .color(TEXT_MUTED)
                                                        .size(9.5)
                                                        .strong(),
                                                );
                                                ui.with_layout(
                                                    Layout::right_to_left(Align::Center),
                                                    |ui| {
                                                        ui.label(
                                                            RichText::new(&sub)
                                                                .color(col)
                                                                .monospace()
                                                                .size(9.5),
                                                        );
                                                    },
                                                );
                                            });
                                            ui.label(
                                                RichText::new(metric)
                                                    .color(TEXT_PRIMARY)
                                                    .monospace()
                                                    .size(12.0)
                                                    .strong(),
                                            );
                                        });
                                    let cr = card_resp.response.rect;
                                    // Top 1px Carbon bevel highlight
                                    ui.painter().line_segment(
                                        [
                                            pos2(cr.left() + 4.0, cr.top() + 1.0),
                                            pos2(cr.right() - 4.0, cr.top() + 1.0),
                                        ],
                                        Stroke::new(hl, BEVEL_TOP),
                                    );
                                    // Subtle 2px left status accent bar
                                    ui.painter().rect_filled(
                                        Rect::from_min_max(
                                            pos2(cr.left() + 1.0, cr.top() + 4.0),
                                            pos2(cr.left() + 3.0, cr.bottom() - 4.0),
                                        ),
                                        CornerRadius::same(1),
                                        col,
                                    );
                                });
                            }
                        });
                    });

                ui.add_space(6.0);
                let show_drift = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::Drift
                );
                let show_items = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::RowCode
                );
                let show_strings = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::StringBugs
                );
                let show_missing = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::MissingDb
                );
                let show_assets = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::Assets
                );
                let show_item_assets = matches!(
                    state.audit_filter,
                    AuditFilter::All | AuditFilter::IssuesOnly | AuditFilter::ItemAssets
                );
                let issues_only = matches!(state.audit_filter, AuditFilter::IssuesOnly);

                ScrollArea::vertical()
                    .id_salt("health_check_scroll")
                    .auto_shrink([false, false])
                    .show(ui, |ui| {
                        let mut rendered_any = false;

                        if show_strings && !rep.string_bug_entries.is_empty() {
                            rendered_any = true;
                            let hdr_title = rep
                                .string_bug_summary
                                .clone()
                                .unwrap_or_else(|| {
                                    format!("String Bugs ({})", rep.string_bug_entries.len())
                                });
                            if draw_audit_section_hdr(
                                ui,
                                "audit_sec_strings",
                                &hdr_title,
                                DANGER,
                                &mut state.audit_collapsed_strings,
                            ) {
                                for entry in &rep.string_bug_entries {
                                    ui.horizontal(|ui| {
                                        ui.add_space(20.0);
                                        ui.label(
                                            RichText::new(format!("[BUG:{}]", entry.kind.label()))
                                                .color(DANGER)
                                                .size(10.0)
                                                .strong(),
                                        );
                                        let loc = format!(
                                            "{} | {} | row {} | {} — \"{}\"",
                                            entry.file_label,
                                            entry.table_name,
                                            entry.file_row,
                                            entry.col_name,
                                            entry.value
                                        );
                                        let lbl = ui.add(
                                            egui::Label::new(
                                                RichText::new(loc)
                                                    .color(TEXT_PRIMARY)
                                                    .size(11.0),
                                            )
                                            .sense(Sense::click()),
                                        );
                                        if lbl.hovered() {
                                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                        }
                                        if lbl.clicked() {
                                            action = PanelAction::JumpToCell {
                                                doc_path: entry.doc_path.clone(),
                                                table_idx: entry.table_idx,
                                                file_row: entry.file_row,
                                                col: entry.col,
                                            };
                                        }
                                        ui.label(
                                            RichText::new(&entry.reason)
                                                .color(TEXT_MUTED)
                                                .size(10.0),
                                        );
                                    });
                                }
                            }
                        }

                        if show_missing && !rep.missing_db_entries.is_empty() {
                            rendered_any = true;
                            let hdr_title = rep
                                .missing_db_summary
                                .clone()
                                .unwrap_or_else(|| {
                                    format!("Missing DB Files ({})", rep.missing_db_entries.len())
                                });
                            if draw_audit_section_hdr(
                                ui,
                                "audit_sec_missing",
                                &hdr_title,
                                AMBER,
                                &mut state.audit_collapsed_missing,
                            ) {
                                for entry in &rep.missing_db_entries {
                                    ui.horizontal(|ui| {
                                        ui.add_space(20.0);
                                        let tag_col = if entry.is_critical { DANGER } else { AMBER };
                                        ui.label(
                                            RichText::new("[MISSING]")
                                                .color(tag_col)
                                                .size(10.0)
                                                .strong(),
                                        );
                                        ui.label(
                                            RichText::new(format!(
                                                "[{}] {} — {}",
                                                entry.category, entry.expected_file, entry.detail
                                            ))
                                            .color(TEXT_PRIMARY)
                                            .size(11.0),
                                        );
                                    });
                                }
                            }
                        }

                        if show_drift {
                            let drift_entries: Vec<_> = rep
                                .relation_entries
                                .iter()
                                .filter(|r| r.drift_cells > 0 || r.unverified_rules > 0)
                                .collect();
                            if !drift_entries.is_empty() {
                                rendered_any = true;
                                if draw_audit_section_hdr(
                                    ui,
                                    "audit_sec_drift",
                                    &format!("Relation Drift ({})", drift_entries.len()),
                                    AMBER,
                                    &mut state.audit_collapsed_drift,
                                ) {
                                    for rel in drift_entries {
                                        ui.horizontal(|ui| {
                                            ui.add_space(20.0);
                                            ui.label(
                                                RichText::new("[DRIFT]")
                                                    .color(AMBER)
                                                    .size(10.5)
                                                    .strong(),
                                            );
                                            let lbl = ui.add(
                                                egui::Label::new(
                                                    RichText::new(format!(
                                                        "{} ({}) - {} drifting cell(s)",
                                                        rel.table_name,
                                                        rel.file_key,
                                                        rel.drift_cells
                                                    ))
                                                    .color(TEXT_PRIMARY)
                                                    .size(11.0),
                                                )
                                                .sense(Sense::click()),
                                            );
                                            if lbl.hovered() {
                                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                            }
                                            if lbl.clicked() {
                                                action = PanelAction::JumpByTableName(
                                                    rel.table_name.clone(),
                                                );
                                            }
                                            if rel.sync_target_client && rel.drift_cells > 0 {
                                                if studio_compact_btn(
                                                    ui,
                                                    Some(StudioIcon::Sync),
                                                    "Sync Table",
                                                    ButtonVariant::AccentSubtle,
                                                    true,
                                                )
                                                .clicked()
                                                {
                                                    action = PanelAction::SyncTableByKey {
                                                        file_key: rel.file_key.clone(),
                                                        table_name: rel.table_name.clone(),
                                                    };
                                                }
                                            }
                                        });
                                    }
                                }
                            }
                        }

                        if show_items {
                            let filtered_items: Vec<_> = rep
                                .item_entries
                                .iter()
                                .filter(|item| {
                                    !(item.in_sync && issues_only)
                                        && !(item.in_sync && state.audit_filter == AuditFilter::All)
                                })
                                .collect();
                            if !filtered_items.is_empty() {
                                rendered_any = true;
                                if draw_audit_section_hdr(
                                    ui,
                                    "audit_sec_items",
                                    &format!("Row / Code Alignment ({})", filtered_items.len()),
                                    TEXT_BLUE,
                                    &mut state.audit_collapsed_items,
                                ) {
                                    for item in filtered_items {
                                        ui.horizontal(|ui| {
                                            ui.add_space(20.0);
                                            let (tag, col) = if item.in_sync {
                                                ("[OK]", SUCCESS)
                                            } else {
                                                ("[ALIGN]", DANGER)
                                            };
                                            ui.label(
                                                RichText::new(tag).color(col).size(10.5).strong(),
                                            );
                                            let msg = if item.issues.is_empty() {
                                                format!("{}: {}", item.table_name, item.detail)
                                            } else {
                                                format!(
                                                    "{}: {} ({})",
                                                    item.table_name,
                                                    item.detail,
                                                    item.issues.join("; ")
                                                )
                                            };
                                            let lbl = ui.add(
                                                egui::Label::new(
                                                    RichText::new(msg)
                                                        .color(TEXT_PRIMARY)
                                                        .size(11.0),
                                                )
                                                .sense(Sense::click()),
                                            );
                                            if lbl.hovered() {
                                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                            }
                                            if lbl.clicked() {
                                                action = PanelAction::JumpByTableName(
                                                    item.table_name.clone(),
                                                );
                                            }
                                        });
                                    }
                                }
                            }
                        }

                        if show_assets {
                            let missing_assets: Vec<_> = rep
                                .asset_entries
                                .iter()
                                .filter(|a| !a.missing.is_empty())
                                .collect();
                            if !missing_assets.is_empty() {
                                rendered_any = true;
                                if draw_audit_section_hdr(
                                    ui,
                                    "audit_sec_assets",
                                    &format!("Client Assets ({} table(s))", missing_assets.len()),
                                    DANGER,
                                    &mut state.audit_collapsed_assets,
                                ) {
                                    for asset in missing_assets {
                                        ui.horizontal(|ui| {
                                            ui.add_space(20.0);
                                            ui.label(
                                                RichText::new("[ASSET]")
                                                    .color(DANGER)
                                                    .size(10.5)
                                                    .strong(),
                                            );
                                            let first_missing = asset
                                                .missing
                                                .first()
                                                .map(|(r, p)| format!("row {r}: {p}"))
                                                .unwrap_or_default();
                                            let lbl = ui.add(
                                                egui::Label::new(
                                                    RichText::new(format!(
                                                        "{}: {} missing of {} ({})",
                                                        asset.table_name,
                                                        asset.missing.len(),
                                                        asset.checked,
                                                        first_missing
                                                    ))
                                                    .color(TEXT_PRIMARY)
                                                    .size(11.0),
                                                )
                                                .sense(Sense::click()),
                                            );
                                            if lbl.hovered() {
                                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                            }
                                            if lbl.clicked() {
                                                action = PanelAction::JumpByTableName(
                                                    asset.table_name.clone(),
                                                );
                                            }
                                        });
                                    }
                                }
                            }
                        }

                        if show_item_assets && !rep.item_asset_issues.is_empty() {
                            rendered_any = true;
                            let hdr_title = rep
                                .item_asset_summary
                                .clone()
                                .unwrap_or_else(|| {
                                    format!("Item Assets (Model & Icon) ({})", rep.item_asset_issues.len())
                                });
                            if draw_audit_section_hdr(
                                ui,
                                "audit_sec_item_assets",
                                &hdr_title,
                                AMBER,
                                &mut state.audit_collapsed_item_assets,
                            ) {
                                for issue in &rep.item_asset_issues {
                                    ui.horizontal(|ui| {
                                        ui.add_space(20.0);
                                        ui.label(
                                            RichText::new(format!("[{}]", issue.kind.label()))
                                                .color(AMBER)
                                                .size(10.0)
                                                .strong(),
                                        );
                                        let lbl = ui.add(
                                            egui::Label::new(
                                                RichText::new(format!(
                                                    "{} | row {} | {} — {}",
                                                    issue.table_name,
                                                    issue.file_row,
                                                    issue.code,
                                                    issue.detail
                                                ))
                                                .color(TEXT_PRIMARY)
                                                .size(11.0),
                                            )
                                            .sense(Sense::click()),
                                        );
                                        if lbl.hovered() {
                                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                        }
                                        if lbl.clicked() {
                                            action = PanelAction::JumpToHit {
                                                doc_path: issue.doc_path.clone(),
                                                table_idx: issue.table_idx,
                                                file_row: issue.file_row,
                                            };
                                        }
                                    });
                                }
                            }
                        }

                        if !rendered_any {
                            ui.horizontal(|ui| {
                                ui.add_space(12.0);
                                ui.label(
                                    RichText::new("All Client <-> Server consistency checks passed with 0 issues.")
                                        .color(SUCCESS)
                                        .size(11.5),
                                );
                            });
                        }
                    });
            }
        }
    }

    action
}

fn draw_audit_section_hdr(
    ui: &mut Ui,
    id_salt: &str,
    title: &str,
    title_col: Color32,
    collapsed: &mut bool,
) -> bool {
    let hl = hairline(ui.ctx());
    let (rect, resp) = ui.allocate_exact_size(vec2(ui.available_width(), 22.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        paint_vertical_gradient(ui.painter(), rect, BG_HOVER, BG_PANEL_SUB);
    }
    let open = !*collapsed;
    let open_t = ui
        .ctx()
        .animate_bool_with_time(Id::unique(id_salt), open, 0.14);
    paint_animated_chevron(
        ui.painter(),
        pos2(rect.left() + 14.0, rect.center().y),
        open_t,
        TEXT_MUTED,
    );
    let galley = ui
        .painter()
        .layout_no_wrap(title.to_string(), FontId::proportional(10.5), title_col);
    let text_x = rect.left() + 26.0;
    let text_right = text_x + galley.size().x;
    ui.painter().galley(
        pos2(text_x, rect.center().y - galley.size().y * 0.5),
        galley,
        title_col,
    );
    let line_x0 = text_right + 10.0;
    let line_x1 = rect.right() - 12.0;
    if line_x1 > line_x0 + 8.0 {
        ui.painter().line_segment(
            [pos2(line_x0, rect.center().y), pos2(line_x1, rect.center().y)],
            Stroke::new(hl, BORDER),
        );
    }
    if resp.clicked() {
        *collapsed = !*collapsed;
    }
    !*collapsed
}

pub fn draw_parser_modals(ctx: &egui::Context, state: &mut PanelsState) -> PanelAction {
    let mut action = PanelAction::None;
    let hl = hairline(ctx);

    // 1. Command Palette (Ctrl+K)
    if state.command_palette_open {
        Modal::new(Id::unique("parser_cmd_palette"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(470.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(ui.painter(), ic_rect.center(), 14.0, StudioIcon::Command, ACCENT);
                    ui.label(
                        RichText::new("Command Palette")
                            .color(Color32::WHITE)
                            .size(14.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "cmd_palette_close").clicked() {
                            state.command_palette_open = false;
                        }
                    });
                });
                ui.add_space(6.0);
                let te = egui::TextEdit::singleline(&mut state.command_filter)
                    .hint_text("Type a command...")
                    .desired_width(450.0);
                let resp = ui.add(te);
                resp.request_focus();
                ui.add_space(6.0);

                let cmds: &[(&str, StudioIcon, &str, &str)] = &[
                    ("open_folder", StudioIcon::FolderOpen, "Open GameData Folder", ""),
                    ("open_file", StudioIcon::FileOpen, "Open File (.edf / .dat)", ""),
                    ("open_all", StudioIcon::FolderOpen, "Open All Workspace Files", ""),
                    ("save", StudioIcon::Save, "Save Active Transaction", "Ctrl+S"),
                    ("save_all", StudioIcon::Save, "Save All Dirty Files", "Ctrl+Shift+S"),
                    ("save_unencrypted", StudioIcon::FileCode, "Save Unencrypted (.dat)", ""),
                    ("save_encrypted", StudioIcon::Save, "Save Encrypted (.edf)", ""),
                    (
                        "convert_item_415",
                        StudioIcon::Replace,
                        "Switch / Convert Item.edf or NDItem.edf to AoP 4.15",
                        "",
                    ),
                    (
                        "convert_item_455",
                        StudioIcon::Replace,
                        "Switch / Convert Item.edf or NDItem.edf to RF 4.55",
                        "",
                    ),
                    (
                        "import_455_items",
                        StudioIcon::Download,
                        "Cross-Version Item Importer (RF 4.55 -> AoP 4.15)",
                        "",
                    ),
                    (
                        "fix_cp949",
                        StudioIcon::Spark,
                        "Fix Broken CP949 Strings (Active Table)",
                        "",
                    ),
                    ("undo", StudioIcon::Undo, "Undo", "Ctrl+Z"),
                    ("redo", StudioIcon::Redo, "Redo", "Ctrl+Y"),
                    ("find_everywhere", StudioIcon::Search, "Find Everywhere", "Ctrl+Shift+F"),
                    ("find_replace", StudioIcon::Replace, "Find & Replace in Table", "Ctrl+H"),
                    ("goto_row", StudioIcon::ArrowRight, "Go to Row", "Ctrl+G"),
                    ("health_check", StudioIcon::ShieldCheck, "Run Health Check", ""),
                    ("sync_server", StudioIcon::Sync, "Sync Active Table from Server", ""),
                    ("localize_studio", StudioIcon::Globe, "Localization Studio", ""),
                    ("localize_clone", StudioIcon::Duplicate, "Create / Clone Locale", ""),
                    ("localize_harvest", StudioIcon::Database, "Harvest Offline TM", ""),
                    ("localize_auto_translate", StudioIcon::Spark, "Auto-Translate Offline", ""),
                    ("localize_export_missing", StudioIcon::Download, "Export Missing Pack", ""),
                    ("localize_import_pack", StudioIcon::Upload, "Import Translation Pack", ""),
                    ("toggle_utf8_nd", StudioIcon::Globe, "Toggle UTF-8 ND", ""),
                    ("export_xlsx", StudioIcon::Spreadsheet, "Export Active Table (.xlsx)", ""),
                    ("import_xlsx", StudioIcon::Upload, "Import Active Table (.xlsx)", ""),
                    ("export_workbook", StudioIcon::Spreadsheet, "Export Workbook (.xlsx)", ""),
                    ("import_workbook", StudioIcon::Upload, "Import Workbook (.xlsx)", ""),
                    ("export_all_workbooks", StudioIcon::Spreadsheet, "Export All Workbooks", ""),
                    ("import_all_workbooks", StudioIcon::Upload, "Import All Workbooks", ""),
                    ("toggle_inspector", StudioIcon::Inspector, "Toggle Row Inspector", ""),
                ];

                let needle = state.command_filter.trim().to_ascii_lowercase();
                ScrollArea::vertical().max_height(280.0).show(ui, |ui| {
                    let mut shown = 0usize;
                    for &(id, icon, title, shortcut) in cmds {
                        if !needle.is_empty() && !title.to_ascii_lowercase().contains(&needle) {
                            continue;
                        }
                        shown += 1;
                        let (r, resp) = ui.allocate_exact_size(vec2(450.0, 28.0), Sense::click());
                        if resp.hovered() {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                            ui.painter()
                                .rect_filled(r, CornerRadius::same(4), BG_HOVER);
                        }
                        paint_icon(
                            ui.painter(),
                            pos2(r.left() + 14.0, r.center().y),
                            13.0,
                            icon,
                            if resp.hovered() { ACCENT } else { TEXT_MUTED },
                        );
                        ui.painter().text(
                            pos2(r.left() + 28.0, r.center().y),
                            Align2::LEFT_CENTER,
                            title,
                            FontId::proportional(11.5),
                            TEXT_PRIMARY,
                        );
                        if !shortcut.is_empty() {
                            let kbd_g = ui.painter().layout_no_wrap(
                                shortcut.to_string(),
                                FontId::monospace(10.0),
                                TEXT_SECONDARY,
                            );
                            let kbd_w = kbd_g.size().x + 10.0;
                            let kbd_h = 18.0;
                            let kbd_rect = Rect::from_min_size(
                                pos2(r.right() - kbd_w - 8.0, r.center().y - kbd_h * 0.5),
                                vec2(kbd_w, kbd_h),
                            );
                            ui.painter().rect(
                                kbd_rect,
                                CornerRadius::same(4),
                                BG_CANVAS,
                                Stroke::new(1.0, BORDER_LIGHT),
                                StrokeKind::Inside,
                            );
                            ui.painter().line_segment(
                                [
                                    pos2(kbd_rect.left() + 3.0, kbd_rect.top() + 1.0),
                                    pos2(kbd_rect.right() - 3.0, kbd_rect.top() + 1.0),
                                ],
                                Stroke::new(1.0, BEVEL_TOP),
                            );
                            ui.painter().galley(
                                pos2(
                                    kbd_rect.center().x - kbd_g.size().x * 0.5,
                                    kbd_rect.center().y - kbd_g.size().y * 0.5,
                                ),
                                kbd_g,
                                TEXT_SECONDARY,
                            );
                        }
                        if resp.clicked() {
                            action = PanelAction::ExecuteCommand(id);
                            state.command_palette_open = false;
                        }
                    }
                    if shown == 0 {
                        ui.add_space(8.0);
                        ui.label(
                            RichText::new("No matching commands.")
                                .color(TEXT_DIM)
                                .size(11.0),
                        );
                    }
                });

                if ctx.input(|i| i.key_pressed(Key::Escape)) {
                    state.command_palette_open = false;
                }
            });
    }

    // 2. Find & Replace Modal (Ctrl+H)
    if state.find_replace_open {
        Modal::new(Id::unique("parser_find_replace"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(380.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(ui.painter(), ic_rect.center(), 14.0, StudioIcon::Replace, ACCENT);
                    ui.label(
                        RichText::new("Find & Replace")
                            .color(Color32::WHITE)
                            .size(14.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "fr_close").clicked() {
                            state.find_replace_open = false;
                        }
                    });
                });
                ui.add_space(8.0);
                ui.label(RichText::new("Find:").color(TEXT_MUTED).size(11.0));
                ui.add(egui::TextEdit::singleline(&mut state.fr_find).desired_width(360.0));
                ui.add_space(4.0);
                ui.label(RichText::new("Replace with:").color(TEXT_MUTED).size(11.0));
                ui.add(egui::TextEdit::singleline(&mut state.fr_replace).desired_width(360.0));
                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.checkbox(&mut state.fr_case_sensitive, "Case sensitive");
                    ui.checkbox(&mut state.fr_all_cols, "All columns");
                });
                if !state.fr_status.is_empty() {
                    ui.add_space(4.0);
                    ui.label(RichText::new(&state.fr_status).color(ACCENT).size(11.0));
                }
                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Replace),
                        "Replace Next",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        action = PanelAction::ReplaceNext;
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Check),
                        "Replace All",
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                    {
                        action = PanelAction::ReplaceAll;
                    }
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if studio_btn(
                            ui,
                            Some(StudioIcon::Close),
                            "Close",
                            ButtonVariant::Ghost,
                            true,
                        )
                        .clicked()
                        {
                            state.find_replace_open = false;
                        }
                    });
                });
                if ctx.input(|i| i.key_pressed(Key::Escape)) {
                    state.find_replace_open = false;
                }
            });
    }

    // 3. Go to Row Modal (Ctrl+G)
    if state.goto_row_open {
        Modal::new(Id::unique("parser_goto_row"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(280.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(
                        ui.painter(),
                        ic_rect.center(),
                        14.0,
                        StudioIcon::ArrowRight,
                        ACCENT,
                    );
                    ui.label(
                        RichText::new("Go to Row")
                            .color(Color32::WHITE)
                            .size(14.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "goto_close").clicked() {
                            state.goto_row_open = false;
                        }
                    });
                });
                ui.add_space(8.0);
                let resp = ui.add(
                    egui::TextEdit::singleline(&mut state.goto_input)
                        .hint_text("Row index (0-based)...")
                        .desired_width(260.0),
                );
                resp.request_focus();
                ui.add_space(10.0);
                let mut jump_clicked = false;
                ui.horizontal(|ui| {
                    if studio_btn(
                        ui,
                        Some(StudioIcon::ArrowRight),
                        "Jump",
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                    {
                        jump_clicked = true;
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Close),
                        "Cancel",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        state.goto_row_open = false;
                    }
                });
                let submit = jump_clicked || ctx.input(|i| i.key_pressed(Key::Enter));
                if submit {
                    if let Ok(r) = state.goto_input.trim().parse::<usize>() {
                        action = PanelAction::GoToRow(r);
                        state.goto_row_open = false;
                    }
                }
                if ctx.input(|i| i.key_pressed(Key::Escape)) {
                    state.goto_row_open = false;
                }
            });
    }

    // 4. Sync from Server Preview Modal
    if let Some(ref modal) = state.sync_preview {
        let mut close = false;
        let mut apply = false;
        Modal::new(Id::unique("parser_sync_preview"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(420.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(ui.painter(), ic_rect.center(), 14.0, StudioIcon::Sync, ACCENT);
                    ui.label(
                        RichText::new("Sync from Server Preview")
                            .color(Color32::WHITE)
                            .size(14.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "sync_prev_close").clicked() {
                            close = true;
                        }
                    });
                });
                ui.add_space(6.0);
                if modal.plan.total_cells == 0 {
                    ui.label(
                        RichText::new("Client table is already in sync with Server.")
                            .color(SUCCESS)
                            .size(12.0),
                    );
                } else {
                    ui.label(
                        RichText::new(format!(
                            "{} cell(s) will be updated from Server formulas:",
                            modal.plan.total_cells
                        ))
                        .color(AMBER)
                        .size(12.0),
                    );
                    ui.add_space(6.0);
                    egui::Frame::new()
                        .fill(BG_CANVAS)
                        .stroke(Stroke::new(hl, BORDER))
                        .corner_radius(CornerRadius::same(4))
                        .inner_margin(egui::Margin::symmetric(10, 8))
                        .show(ui, |ui| {
                            ui.set_min_width(ui.available_width());
                            for t in &modal.plan.tables {
                                ui.label(
                                    RichText::new(format!(
                                        "{}  ->  {} cell(s)",
                                        t.table_name, t.changed_cells
                                    ))
                                    .color(TEXT_PRIMARY)
                                    .monospace()
                                    .size(11.0),
                                );
                            }
                        });
                }
                ui.add_space(12.0);
                ui.horizontal(|ui| {
                    if modal.plan.total_cells > 0 {
                        if studio_btn(
                            ui,
                            Some(StudioIcon::Sync),
                            "Apply Sync",
                            ButtonVariant::Primary,
                            true,
                        )
                        .clicked()
                        {
                            apply = true;
                        }
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Close),
                        "Close",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        close = true;
                    }
                });
            });
        if apply {
            if let Some(m) = state.sync_preview.take() {
                action = PanelAction::ApplySyncPreview {
                    doc_path: m.doc_path,
                    table_idx: m.table_idx,
                };
            }
        } else if close {
            state.sync_preview = None;
        }
    }

    // 5. Workbook Review Modal
    if let Some(ref mut wb) = state.workbook_review {
        let mut close = false;
        let mut apply = false;
        Modal::new(Id::unique("parser_workbook_review"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(760.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(
                        ui.painter(),
                        ic_rect.center(),
                        14.0,
                        StudioIcon::Spreadsheet,
                        ACCENT,
                    );
                    ui.label(
                        RichText::new(&wb.title)
                            .color(Color32::WHITE)
                            .size(15.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "wb_review_close").clicked() {
                            close = true;
                        }
                    });
                });
                ui.add_space(6.0);

                // Summary counts in recessed value well
                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(hl, BORDER))
                    .corner_radius(CornerRadius::same(4))
                    .inner_margin(egui::Margin::symmetric(10, 5))
                    .show(ui, |ui| {
                        ui.set_min_width(ui.available_width());
                        ui.label(
                            RichText::new(format!(
                                "S: {}  |  C+S: {}  |  C: {}  |  N: {}  |  New: {}  |  Del: {}  |  Errors: {}",
                                wb.preview.server_cells,
                                wb.preview.synced_cells,
                                wb.preview.client_cells,
                                wb.preview.text_cells,
                                wb.preview.added.len(),
                                wb.preview.removed.len(),
                                wb.preview.errors.len(),
                            ))
                            .color(TEXT_MUTED)
                            .monospace()
                            .size(10.5),
                        );
                    });
                ui.add_space(6.0);

                // Scope filter pills
                ui.horizontal(|ui| {
                    let pills = [
                        (WorkbookScopeFilter::All, "All"),
                        (WorkbookScopeFilter::CS, "C+S"),
                        (WorkbookScopeFilter::S, "S"),
                        (WorkbookScopeFilter::C, "C"),
                        (WorkbookScopeFilter::N, "N"),
                        (WorkbookScopeFilter::New, "NEW"),
                        (WorkbookScopeFilter::Del, "DEL"),
                        (WorkbookScopeFilter::Errors, "Errors"),
                    ];
                    for (flt, lbl) in pills {
                        let active = wb.scope_filter == flt;
                        let variant = if active {
                            ButtonVariant::Active
                        } else {
                            ButtonVariant::Secondary
                        };
                        if studio_compact_btn(ui, None, lbl, variant, true).clicked() {
                            wb.scope_filter = flt;
                        }
                    }
                });
                ui.add_space(6.0);

                // Content area (virtualized diff table or Errors / Added / Removed)
                let row_h = 22.0;
                match wb.scope_filter {
                    WorkbookScopeFilter::Errors => {
                        ScrollArea::vertical().max_height(300.0).show(ui, |ui| {
                            if wb.preview.errors.is_empty() {
                                ui.label(RichText::new("No validation errors.").color(SUCCESS));
                            } else {
                                for e in &wb.preview.errors {
                                    ui.label(RichText::new(e).color(DANGER).size(11.0));
                                }
                            }
                        });
                    }
                    WorkbookScopeFilter::New => {
                        ScrollArea::vertical().max_height(300.0).show_rows(
                            ui,
                            row_h,
                            wb.preview.added.len(),
                            |ui, range| {
                                for idx in range {
                                    let op = &wb.preview.added[idx];
                                    ui.label(
                                        RichText::new(format!(
                                            "[NEW] row {}  |  {}  |  {}",
                                            op.row, op.id, op.name
                                        ))
                                        .color(SUCCESS)
                                        .monospace()
                                        .size(11.0),
                                    );
                                }
                            },
                        );
                    }
                    WorkbookScopeFilter::Del => {
                        ScrollArea::vertical().max_height(300.0).show_rows(
                            ui,
                            row_h,
                            wb.preview.removed.len(),
                            |ui, range| {
                                for idx in range {
                                    let op = &wb.preview.removed[idx];
                                    ui.label(
                                        RichText::new(format!(
                                            "[DEL] row {}  |  {}  |  {}",
                                            op.row, op.id, op.name
                                        ))
                                        .color(DANGER)
                                        .monospace()
                                        .size(11.0),
                                    );
                                }
                            },
                        );
                    }
                    _ => {
                        let filtered: Vec<_> = wb
                            .preview
                            .changes
                            .iter()
                            .filter(|c| match wb.scope_filter {
                                WorkbookScopeFilter::All => true,
                                WorkbookScopeFilter::CS => c.scope == "C+S",
                                WorkbookScopeFilter::S => c.scope == "S",
                                WorkbookScopeFilter::C => c.scope == "C",
                                WorkbookScopeFilter::N => c.scope == "N",
                                _ => true,
                            })
                            .collect();

                        // Header strip
                        let (hdr_r, _) =
                            ui.allocate_exact_size(vec2(730.0, 22.0), Sense::hover());
                        paint_vertical_gradient(ui.painter(), hdr_r, BG_CARD, BG_PANEL_SUB);
                        ui.painter().line_segment(
                            [hdr_r.left_top(), hdr_r.right_top()],
                            Stroke::new(hl, BEVEL_TOP),
                        );
                        ui.painter().line_segment(
                            [hdr_r.left_bottom(), hdr_r.right_bottom()],
                            Stroke::new(hl, BORDER_LIGHT),
                        );
                        for (x_off, lbl) in [
                            (4.0, "ROW"),
                            (54.0, "CODE"),
                            (150.0, "SCOPE"),
                            (196.0, "TABLE / COLUMN"),
                            (390.0, "OLD -> NEW"),
                        ] {
                            ui.painter().text(
                                pos2(hdr_r.left() + x_off, hdr_r.center().y),
                                Align2::LEFT_CENTER,
                                lbl,
                                FontId::proportional(9.5),
                                TEXT_MUTED,
                            );
                        }
                        ScrollArea::vertical()
                            .id_salt("wb_diff_scroll")
                            .max_height(280.0)
                            .show_rows(ui, row_h, filtered.len(), |ui, range| {
                                for idx in range {
                                    let ch = filtered[idx];
                                    let (r, _) =
                                        ui.allocate_exact_size(vec2(730.0, row_h), Sense::hover());
                                    if idx % 2 == 1 {
                                        ui.painter().rect_filled(r, CornerRadius::ZERO, BG_CANVAS);
                                    }
                                    ui.painter().text(
                                        pos2(r.left() + 4.0, r.center().y),
                                        Align2::LEFT_CENTER,
                                        format!("{}", ch.row),
                                        FontId::monospace(10.5),
                                        TEXT_DIM,
                                    );
                                    ui.painter().text(
                                        pos2(r.left() + 54.0, r.center().y),
                                        Align2::LEFT_CENTER,
                                        &ch.id,
                                        FontId::monospace(10.5),
                                        ACCENT,
                                    );
                                    ui.painter().text(
                                        pos2(r.left() + 150.0, r.center().y),
                                        Align2::LEFT_CENTER,
                                        &ch.scope,
                                        FontId::proportional(10.0),
                                        TEXT_BLUE,
                                    );
                                    ui.painter().text(
                                        pos2(r.left() + 196.0, r.center().y),
                                        Align2::LEFT_CENTER,
                                        &ch.column,
                                        FontId::proportional(10.5),
                                        TEXT_PRIMARY,
                                    );
                                    ui.painter().text(
                                        pos2(r.left() + 390.0, r.center().y),
                                        Align2::LEFT_CENTER,
                                        format!("{} -> {}", ch.old, ch.new),
                                        FontId::monospace(10.5),
                                        AMBER,
                                    );
                                }
                            });
                    }
                }

                ui.add_space(8.0);
                ui.horizontal(|ui| {
                    ui.checkbox(&mut wb.delete_missing, "Delete missing rows");
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        let can_apply = wb.preview.valid && wb.preview.errors.is_empty();
                        if studio_btn(
                            ui,
                            Some(StudioIcon::Check),
                            "Apply & Save",
                            ButtonVariant::Primary,
                            can_apply,
                        )
                        .clicked()
                        {
                            apply = true;
                        }
                        if studio_btn(
                            ui,
                            Some(StudioIcon::Close),
                            "Cancel",
                            ButtonVariant::Secondary,
                            true,
                        )
                        .clicked()
                        {
                            close = true;
                        }
                    });
                });
            });
        if apply {
            action = PanelAction::ApplyWorkbookReview;
        } else if close {
            state.workbook_review = None;
        }
    }

    // 6. Item.edf / NDItem.edf Format Switch & Converter Modal
    if let Some(ref iv) = state.item_version_modal {
        let mut close = false;
        let doc_path = iv.doc_path.clone();
        let current = iv.current;
        let target = iv.target;
        let is_nditem = iv.is_nditem;
        let table_count = iv.table_count;
        let file_name = doc_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or(if is_nditem { "NDItem.edf" } else { "Item.edf" })
            .to_string();

        Modal::new(Id::unique("parser_item_version_modal"))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(470.0);
                ui.horizontal(|ui| {
                    let (ic_rect, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(ui.painter(), ic_rect.center(), 14.0, StudioIcon::Replace, ACCENT);
                    ui.label(
                        RichText::new("Item Format: AoP 4.15 <-> RF 4.55")
                            .color(Color32::WHITE)
                            .size(14.0)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if modal_close_btn(ui, "item_ver_close").clicked() {
                            close = true;
                        }
                    });
                });
                ui.add_space(6.0);
                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(hl, BORDER))
                    .corner_radius(CornerRadius::same(4))
                    .inner_margin(egui::Margin::symmetric(10, 6))
                    .show(ui, |ui| {
                        ui.set_min_width(ui.available_width());
                        ui.label(
                            RichText::new(format!(
                                "{file_name}  |  Active: {} ({table_count} {})  ->  Target: {}",
                                current.label(),
                                if is_nditem { "sections" } else { "F1 blocks" },
                                target.label(),
                            ))
                            .color(TEXT_BLUE)
                            .monospace()
                            .size(10.5),
                        );
                    });
                ui.add_space(6.0);
                let note = match (is_nditem, target) {
                    (false, ItemFormatVersion::Aop415) => {
                        "Down-converts Upper/Lower/Gauntlet/Shoe/Helmet/Shield (244B->240B), CloakItem (248B->244B), BulletItem (240B->232B), NPCLinkItem (212B->180B), UnitBullet (252B->240B), clears MountItem (0xF12F), and drops RF 4.55 block 0xF130."
                    }
                    (false, ItemFormatVersion::Rf455) => {
                        "Up-converts AoP 4.15 tables to RF 4.55 widths (+4B/+8B/+32B/+12B), sets MountItem (0xF12F) to 204B, and appends empty RF 4.55 block 0xF130."
                    }
                    (true, ItemFormatVersion::Aop415) => {
                        "Removes MountItem Names & MountItem Desc sections (93 -> 91 sections) so NDItem.edf matches AoP 4.15."
                    }
                    (true, ItemFormatVersion::Rf455) => {
                        "Inserts empty MountItem Names & MountItem Desc sections (91 -> 93 sections) so NDItem.edf matches RF 4.55."
                    }
                };
                ui.label(RichText::new(note).color(TEXT_MUTED).size(11.0));
                ui.add_space(12.0);

                ui.vertical(|ui| {
                    ui.spacing_mut().item_spacing.y = 6.0;
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Replace),
                        &format!("Convert Active File in Memory -> {}", target.label()),
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                    {
                        action = PanelAction::ConvertItemInMemory {
                            doc_path: doc_path.clone(),
                            target,
                        };
                        close = true;
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Save),
                        &format!("Export Converted Copy As {} (.edf)...", target.label()),
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        action = PanelAction::ExportItemConverted {
                            doc_path: doc_path.clone(),
                            target,
                        };
                        close = true;
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::FolderOpen),
                        &format!("Open Existing {} File...", target.label()),
                        ButtonVariant::AccentSubtle,
                        true,
                    )
                    .clicked()
                    {
                        action = PanelAction::OpenItemTargetFile { target };
                        close = true;
                    }
                });

                if ctx.input(|i| i.key_pressed(Key::Escape)) {
                    close = true;
                }
            });
        if close {
            state.item_version_modal = None;
        }
    }

    action
}
