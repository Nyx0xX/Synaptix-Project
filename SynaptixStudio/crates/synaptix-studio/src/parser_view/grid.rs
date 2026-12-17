use crate::emblems::{hairline, paint_vertical_gradient};
use crate::theme::{
    format_count, pretty_path, ACCENT, ACCENT_TEXT, ACCENT_TINT, AMBER, BEVEL_TOP, BG_ACTIVE,
    BG_BTN_ALT, BG_CANVAS, BG_CARD, BG_HOVER, BG_MAIN, BG_PANEL_SUB, BG_ROW_ALT, BG_SIDEBAR,
    BORDER, BORDER_HOVER, BORDER_LIGHT, DANGER, DANGER_DARK, SKY, SUCCESS, TEXT_BLUE, TEXT_DIM,
    TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY, TYPE_CODE, TYPE_FLOAT, TYPE_HEX, TYPE_INT,
    TYPE_NIBBLES, TYPE_RAW, TYPE_STRING, TYPE_ZERO,
};
use crate::widgets::{
    paint_disclosure_triangle, paint_icon, studio_compact_btn, studio_icon_btn, ButtonVariant,
    StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Key, Layout, Rect,
    RichText, ScrollArea, Sense, Stroke, StrokeKind, Ui,
};
use std::collections::{HashMap, HashSet};
use std::path::PathBuf;
use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Table;
use synaptix_parser::item_version::{self, ItemFormatVersion};
use synaptix_parser::joins::{self, JoinedColumnMeta};
use synaptix_parser::workspace::{
    code_column, is_nd_item_doc, name_column, PairChip, ParserWorkspace,
};

#[derive(Clone)]
pub struct GridColumn {
    /// Index into `table.cols` (0..cols.len()) or joined (`cols.len() + extra_idx`).
    pub col_idx: usize,
    pub name: String,
    pub width: f32,
    pub kind: Kind,
    pub byte_size: usize,
    pub type_label: String,
    pub is_joined: bool,
    pub frozen: bool,
}

#[derive(Clone)]
pub struct OpenTab {
    pub doc_path: PathBuf,
    pub table_idx: usize,
    pub title: String,
    pub dirty: bool,
}

pub struct GridState {
    pub filter_expr: String,
    pub filter_err: Option<String>,
    pub sort: Option<(usize, bool)>,
    pub sel_anchor: Option<(usize, usize)>,
    pub sel_cursor: Option<(usize, usize)>,
    pub editing: Option<(usize, usize)>,
    pub edit_buf: String,
    pub edit_err: Option<String>,
    pub edit_focus_requested: bool,
    pub edit_anchor_pos: Option<egui::Pos2>,
    pub scroll_to_row: Option<usize>,
    pub compact_density: bool,
    pub copy_flash_time: Option<f64>,
    pub col_widths: HashMap<usize, f32>,
}

impl Default for GridState {
    fn default() -> Self {
        Self {
            filter_expr: String::new(),
            filter_err: None,
            sort: None,
            sel_anchor: Some((0, 0)),
            sel_cursor: Some((0, 0)),
            editing: None,
            edit_buf: String::new(),
            edit_err: None,
            edit_focus_requested: false,
            edit_anchor_pos: None,
            scroll_to_row: None,
            compact_density: false,
            copy_flash_time: None,
            col_widths: HashMap::new(),
        }
    }
}

impl GridState {
    pub fn selection_bounds(&self) -> Option<(usize, usize, usize, usize)> {
        let (r0, c0) = self.sel_anchor?;
        let (r1, c1) = self.sel_cursor.unwrap_or((r0, c0));
        Some((r0.min(r1), r0.max(r1), c0.min(c1), c0.max(c1)))
    }
}

pub enum GridAction {
    None,
    ApplyFilter(String),
    SetSort(Option<(usize, bool)>),
    CommitCell {
        file_row: usize,
        col_idx: usize,
        value: String,
    },
    JumpPair {
        path: PathBuf,
        table_name: String,
    },
    InsertRow,
    DuplicateRow,
    DeleteRows,
    ConvertLegacyEdf,
    PasteTsv(String),
    PasteNewRows(String),
    CopyRows,
    ClipboardNotice(String),
    FillDown,
    ToggleInspector,
    InspectRow,
    SwitchItemFormat(ItemFormatVersion),
    SwitchTab {
        doc_path: PathBuf,
        table_idx: usize,
    },
    CloseTab {
        doc_path: PathBuf,
        table_idx: usize,
    },
}

pub fn clipboard_set_text(ctx: &egui::Context, text: &str) {
    if let Ok(mut cb) = arboard::Clipboard::new() {
        if cb.set_text(text.to_owned()).is_ok() {
            return;
        }
    }
    ctx.copy_text(text.to_owned());
}

pub fn clipboard_get_text(ctx: &egui::Context) -> Option<String> {
    if let Ok(mut cb) = arboard::Clipboard::new() {
        if let Ok(text) = cb.get_text() {
            if !text.is_empty() {
                return Some(text);
            }
        }
    }
    ctx.input(|i| {
        i.events.iter().find_map(|ev| {
            if let egui::Event::Paste(s) = ev {
                Some(s.clone())
            } else {
                None
            }
        })
    })
}

pub fn copy_selection_to_clipboard(
    ctx: &egui::Context,
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    cols: &[GridColumn],
    state: &mut GridState,
) -> usize {
    let view_rows = table.view.len();
    if view_rows == 0 || cols.is_empty() {
        return 0;
    }
    let Some((r0, r1, c0, c1)) = state.selection_bounds() else {
        return 0;
    };
    let r1 = r1.min(view_rows - 1);
    let c1 = c1.min(cols.len() - 1);
    if r0 > r1 || c0 > c1 {
        return 0;
    }
    let mut tsv = String::new();
    let mut count = 0usize;
    for r in r0..=r1 {
        let fr = table.view[r] as usize;
        for c in c0..=c1 {
            if c > c0 {
                tsv.push('\t');
            }
            let v = read_cell_string(ws, table, joined, fr, cols[c].col_idx);
            tsv.push_str(&v.replace(['\t', '\r', '\n'], " "));
            count += 1;
        }
        if r < r1 {
            tsv.push('\n');
        }
    }
    clipboard_set_text(ctx, &tsv);
    state.copy_flash_time = Some(ctx.input(|i| i.time));
    ctx.request_repaint();
    count
}

fn is_latin_locale_str(locale: &str) -> bool {
    let l = locale.trim().to_ascii_lowercase();
    matches!(l.as_str(), "en-ph" | "en-id" | "en-gb" | "en-us" | "pt-br")
}

fn edf_kind_color(kind: Kind) -> Color32 {
    match kind {
        Kind::Code => TYPE_CODE,
        Kind::Str | Kind::Text => TYPE_STRING,
        Kind::F32 | Kind::F64 => TYPE_FLOAT,
        Kind::Hex | Kind::Xeh => TYPE_HEX,
        Kind::Nibbles => TYPE_NIBBLES,
        Kind::Raw => TYPE_RAW,
        Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::U64 => TYPE_INT,
    }
}

fn lerp_color(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    Color32::from_rgba_unmultiplied(
        (a.r() as f32 + (b.r() as f32 - a.r() as f32) * t).round() as u8,
        (a.g() as f32 + (b.g() as f32 - a.g() as f32) * t).round() as u8,
        (a.b() as f32 + (b.b() as f32 - a.b() as f32) * t).round() as u8,
        (a.a() as f32 + (b.a() as f32 - a.a() as f32) * t).round() as u8,
    )
}

pub fn build_grid_columns(table: &Table, joined: &[JoinedColumnMeta]) -> Vec<GridColumn> {
    let hidden: HashSet<usize> = joined.iter().filter_map(|m| m.hides).collect();
    let code_c = code_column(table);
    let name_c = name_column(table).filter(|c| !hidden.contains(c));

    let mut cols = Vec::new();
    let mut added = HashSet::new();

    if let Some(cc) = code_c {
        let c = &table.cols[cc];
        cols.push(GridColumn {
            col_idx: cc,
            name: c.name.clone(),
            width: 110.0,
            kind: c.ty.kind,
            byte_size: c.ty.size,
            type_label: c.ty.label.clone(),
            is_joined: false,
            frozen: true,
        });
        added.insert(cc);
    }

    if let Some(nc) = name_c {
        let c = &table.cols[nc];
        cols.push(GridColumn {
            col_idx: nc,
            name: c.name.clone(),
            width: 170.0,
            kind: c.ty.kind,
            byte_size: c.ty.size,
            type_label: c.ty.label.clone(),
            is_joined: false,
            frozen: true,
        });
        added.insert(nc);
    } else if let Some(jm) = joined.iter().find(|m| m.name.eq_ignore_ascii_case("Name")) {
        let col_idx = table.cols.len() + jm.extra_idx;
        cols.push(GridColumn {
            col_idx,
            name: jm.name.clone(),
            width: 170.0,
            kind: jm.kind,
            byte_size: jm.size,
            type_label: jm.type_label.clone(),
            is_joined: true,
            frozen: true,
        });
        added.insert(col_idx);
    }

    for (ci, c) in table.cols.iter().enumerate() {
        if added.contains(&ci) || hidden.contains(&ci) {
            continue;
        }
        let w = match c.ty.kind {
            Kind::Str | Kind::Text => {
                if c.ty.size >= 64 || c.ty.kind == Kind::Text {
                    180.0
                } else {
                    130.0
                }
            }
            Kind::Code => 105.0,
            Kind::Hex | Kind::Xeh | Kind::Nibbles | Kind::Raw => 100.0,
            _ => 82.0,
        };
        cols.push(GridColumn {
            col_idx: ci,
            name: c.name.clone(),
            width: w,
            kind: c.ty.kind,
            byte_size: c.ty.size,
            type_label: c.ty.label.clone(),
            is_joined: false,
            frozen: false,
        });
        added.insert(ci);
    }

    for jm in joined {
        let col_idx = table.cols.len() + jm.extra_idx;
        if added.contains(&col_idx) {
            continue;
        }
        cols.push(GridColumn {
            col_idx,
            name: jm.name.clone(),
            width: 185.0,
            kind: jm.kind,
            byte_size: jm.size,
            type_label: jm.type_label.clone(),
            is_joined: true,
            frozen: false,
        });
    }

    cols
}

#[allow(clippy::too_many_arguments)]
pub fn draw_grid(
    ui: &mut Ui,
    ws: &ParserWorkspace,
    doc_path: &PathBuf,
    table_idx: usize,
    joined: &[JoinedColumnMeta],
    pairs: &[PairChip],
    is_legacy_edf: bool,
    open_tabs: &[OpenTab],
    inspector_open: bool,
    state: &mut GridState,
) -> GridAction {
    let mut action = GridAction::None;

    let Some(doc) = ws.doc(doc_path) else {
        return action;
    };
    let Some(table) = doc.tables.get(table_idx) else {
        return action;
    };
    let item_ver_info = item_version::detect_item_version(doc)
        .map(|v| (v, is_nd_item_doc(doc), doc.tables.len()));

    let mut cols = build_grid_columns(table, joined);
    for c in &mut cols {
        if let Some(&w) = state.col_widths.get(&c.col_idx) {
            c.width = w.clamp(48.0, 640.0);
        }
    }
    let total_rows = table.count();
    let view_rows = table.view.len();
    let hl = hairline(ui.ctx());

    // 0. Open Table Tab Bar (when 1+ tables are open)
    if !open_tabs.is_empty() {
        egui::Frame::new()
            .fill(BG_SIDEBAR)
            .stroke(Stroke::new(hl, BORDER))
            .inner_margin(egui::Margin::symmetric(6, 3))
            .show(ui, |ui| {
                ui.set_min_width(ui.available_width());
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing = vec2(4.0, 2.0);
                    for tab in open_tabs {
                        let is_active = tab.doc_path == *doc_path && tab.table_idx == table_idx;
                        let tab_id =
                            egui::Id::unique(("grid_tab_hov", &tab.doc_path, tab.table_idx));
                        let body_id =
                            egui::Id::unique(("grid_tab_body", &tab.doc_path, tab.table_idx));
                        let close_id =
                            egui::Id::unique(("grid_tab_close", &tab.doc_path, tab.table_idx));

                        let title_galley = ui.painter().layout_no_wrap(
                            tab.title.clone(),
                            FontId::proportional(11.0),
                            TEXT_PRIMARY,
                        );
                        let dirty_w = if tab.dirty { 9.0 } else { 0.0 };
                        let close_sz = 15.0;
                        let tab_w = 9.0 + dirty_w + title_galley.size().x + 6.0 + close_sz + 5.0;
                        let tab_h = 23.0;

                        let (tab_rect, _) =
                            ui.allocate_exact_size(vec2(tab_w, tab_h), Sense::hover());
                        let close_rect = Rect::from_center_size(
                            pos2(tab_rect.right() - 5.0 - close_sz * 0.5, tab_rect.center().y),
                            vec2(close_sz, close_sz),
                        );
                        let body_rect = Rect::from_min_max(
                            tab_rect.min,
                            pos2(close_rect.left() - 1.0, tab_rect.bottom()),
                        );

                        let body_resp = ui.interact(body_rect, body_id, Sense::click());
                        let close_resp = ui.interact(close_rect, close_id, Sense::click());
                        let any_hov = body_resp.hovered() || close_resp.hovered();
                        if any_hov {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                        }

                        let hover_t =
                            ui.ctx()
                                .animate_bool_with_time(tab_id, any_hov && !is_active, 0.12);
                        let bg = if is_active {
                            BG_CARD
                        } else {
                            lerp_color(BG_CANVAS, BG_HOVER, hover_t)
                        };
                        let fg = if is_active {
                            TEXT_PRIMARY
                        } else {
                            lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t * 0.8)
                        };

                        ui.painter().rect(
                            tab_rect,
                            CornerRadius::same(4),
                            bg,
                            Stroke::new(1.0, if is_active { BORDER_LIGHT } else { BORDER }),
                            StrokeKind::Inside,
                        );

                        if is_active {
                            ui.painter().line_segment(
                                [
                                    pos2(tab_rect.left() + 3.0, tab_rect.top() + 1.0),
                                    pos2(tab_rect.right() - 3.0, tab_rect.top() + 1.0),
                                ],
                                Stroke::new(2.0, ACCENT),
                            );
                        } else if hover_t > 0.01 {
                            ui.painter().line_segment(
                                [
                                    pos2(tab_rect.left() + 3.0, tab_rect.top() + 0.5),
                                    pos2(tab_rect.right() - 3.0, tab_rect.top() + 0.5),
                                ],
                                Stroke::new(1.0, BEVEL_TOP),
                            );
                        }

                        let mut tx = tab_rect.left() + 9.0;
                        let cy = tab_rect.center().y;
                        if tab.dirty {
                            ui.painter().circle_filled(pos2(tx + 2.5, cy), 2.8, AMBER);
                            tx += dirty_w;
                        }
                        ui.painter().text(
                            pos2(tx, cy),
                            Align2::LEFT_CENTER,
                            &tab.title,
                            FontId::proportional(11.0),
                            fg,
                        );

                        if close_resp.hovered() {
                            ui.painter().rect_filled(
                                close_rect,
                                CornerRadius::same(3),
                                BG_HOVER,
                            );
                        }
                        let close_fg = if close_resp.hovered() {
                            TEXT_PRIMARY
                        } else if is_active {
                            TEXT_MUTED
                        } else {
                            TEXT_DIM
                        };
                        paint_icon(
                            ui.painter(),
                            close_rect.center(),
                            8.5,
                            StudioIcon::Close,
                            close_fg,
                        );

                        if close_resp.on_hover_text("Close tab").clicked() {
                            action = GridAction::CloseTab {
                                doc_path: tab.doc_path.clone(),
                                table_idx: tab.table_idx,
                            };
                        } else if body_resp.clicked() && !is_active {
                            action = GridAction::SwitchTab {
                                doc_path: tab.doc_path.clone(),
                                table_idx: tab.table_idx,
                            };
                        }
                    }
                });
            });
    }

    // 1. Clean Structured Table Header + Action Bar + Filter Bar
    egui::Frame::new()
        .fill(BG_CARD)
        .stroke(Stroke::new(hl, BORDER))
        .inner_margin(egui::Margin::symmetric(10, 6))
        .show(ui, |ui| {
            // Row 1: Table Identity + Stats | Right: Format Switcher
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(&table.name)
                        .color(TEXT_PRIMARY)
                        .size(13.5)
                        .strong(),
                );
                ui.label(
                    RichText::new(format!(
                        "{} rows · {} cols",
                        format_count(total_rows),
                        cols.len()
                    ))
                    .color(TEXT_MUTED)
                    .monospace()
                    .size(10.5),
                );
                if table.changed_rows() > 0 {
                    ui.label(
                        RichText::new(format!("({} modified)", format_count(table.changed_rows())))
                            .color(AMBER)
                            .monospace()
                            .size(10.5),
                    );
                }

                if let Some((ver, is_nd, tcount)) = item_ver_info {
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        ui.spacing_mut().item_spacing.x = 5.0;
                        let unit = if is_nd { "sections" } else { "F1 blocks" };
                        let seg_w = 50.0;
                        let track_h = 21.0;
                        let pad = 2.0;
                        let track_w = seg_w * 2.0 + pad * 2.0 + 2.0;
                        let (track_rect, _) =
                            ui.allocate_exact_size(vec2(track_w, track_h), Sense::hover());
                        ui.painter().rect(
                            track_rect,
                            CornerRadius::same(4),
                            BG_SIDEBAR,
                            Stroke::new(1.0, BORDER),
                            StrokeKind::Inside,
                        );
                        for (idx, (opt, lbl, active_fg)) in [
                            (ItemFormatVersion::Aop415, "AoP 4.15", ACCENT_TEXT),
                            (ItemFormatVersion::Rf455, "RF 4.55", AMBER),
                        ]
                        .into_iter()
                        .enumerate()
                        {
                            let active = ver == opt;
                            let seg_rect = Rect::from_min_size(
                                pos2(
                                    track_rect.left() + pad + idx as f32 * (seg_w + 2.0),
                                    track_rect.top() + pad,
                                ),
                                vec2(seg_w, track_h - pad * 2.0),
                            );
                            let seg_id = egui::Id::unique(("grid_item_fmt_seg", idx));
                            let resp = ui.interact(seg_rect, seg_id, Sense::click());
                            if resp.hovered() {
                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                            }
                            let hover_t = ui
                                .ctx()
                                .animate_bool_with_time(seg_id, resp.hovered(), 0.12);
                            if active {
                                ui.painter().rect(
                                    seg_rect,
                                    CornerRadius::same(3),
                                    BG_CARD,
                                    Stroke::new(1.0, BORDER_LIGHT),
                                    StrokeKind::Inside,
                                );
                                ui.painter().line_segment(
                                    [
                                        pos2(seg_rect.left() + 3.0, seg_rect.top() + 0.5),
                                        pos2(seg_rect.right() - 3.0, seg_rect.top() + 0.5),
                                    ],
                                    Stroke::new(1.0, BEVEL_TOP),
                                );
                            } else if hover_t > 0.01 {
                                ui.painter().rect_filled(
                                    seg_rect,
                                    CornerRadius::same(3),
                                    lerp_color(Color32::TRANSPARENT, BG_HOVER, hover_t * 0.65),
                                );
                            }
                            let fg = if active {
                                active_fg
                            } else {
                                lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t)
                            };
                            ui.painter().text(
                                seg_rect.center(),
                                Align2::CENTER_CENTER,
                                lbl,
                                FontId::proportional(9.5),
                                fg,
                            );
                            let tip = if active {
                                format!("Active format: {} ({tcount} {unit})", opt.label())
                            } else {
                                format!(
                                    "Switch / Convert {} from {} -> {}",
                                    doc_path
                                        .file_name()
                                        .and_then(|n| n.to_str())
                                        .unwrap_or("file"),
                                    ver.label(),
                                    opt.label()
                                )
                            };
                            if resp.on_hover_text(tip).clicked() && !active {
                                action = GridAction::SwitchItemFormat(opt);
                            }
                        }
                        ui.label(RichText::new("Format:").color(TEXT_DIM).size(10.0));
                    });
                }
            });

            ui.add_space(4.0);

            // Row 2: Dedicated Grid Action Row (Row Mutations Left | View & Inspector Right)
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = 4.0;

                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Plus),
                    "Add Row",
                    ButtonVariant::AccentSubtle,
                    true,
                )
                .on_hover_text("Insert row across row family")
                .clicked()
                {
                    action = GridAction::InsertRow;
                }

                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Duplicate),
                    "Duplicate",
                    ButtonVariant::Secondary,
                    true,
                )
                .on_hover_text("Duplicate selected row")
                .clicked()
                {
                    action = GridAction::DuplicateRow;
                }

                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Trash),
                    "Delete",
                    ButtonVariant::Danger,
                    true,
                )
                .on_hover_text("Delete selected row(s) across row family")
                .clicked()
                {
                    action = GridAction::DeleteRows;
                }

                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 4.0;

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Inspector),
                        "Inspector",
                        if inspector_open {
                            ButtonVariant::Active
                        } else {
                            ButtonVariant::Secondary
                        },
                        true,
                    )
                    .on_hover_text("Toggle Row Inspector panel")
                    .clicked()
                    {
                        action = GridAction::ToggleInspector;
                    }

                    let density_lbl = if state.compact_density {
                        "Compact"
                    } else {
                        "Comfy"
                    };
                    let density_icon = if state.compact_density {
                        StudioIcon::DensityCompact
                    } else {
                        StudioIcon::DensityComfy
                    };
                    if studio_compact_btn(
                        ui,
                        Some(density_icon),
                        density_lbl,
                        ButtonVariant::Secondary,
                        true,
                    )
                    .on_hover_text("Toggle row density (Comfy 26px / Compact 22px)")
                    .clicked()
                    {
                        state.compact_density = !state.compact_density;
                    }

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::AutoFit),
                        "Auto-Fit",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .on_hover_text("Auto-fit all column widths to their visible content")
                    .clicked()
                    {
                        for c in &mut cols {
                            let fit_w = auto_fit_column_width(ui, ws, table, joined, c);
                            state.col_widths.insert(c.col_idx, fit_w);
                            c.width = fit_w;
                        }
                    }

                    let has_custom_w = !state.col_widths.is_empty();
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Reset),
                        "Reset",
                        ButtonVariant::Secondary,
                        has_custom_w,
                    )
                    .on_hover_text("Reset all column widths to default")
                    .clicked()
                    {
                        state.col_widths.clear();
                    }
                });
            });

            // Row 3: Counterpart Jump Chips
            if !pairs.is_empty() {
                ui.add_space(4.0);
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing = vec2(5.0, 3.0);
                    ui.label(RichText::new("Jump:").color(TEXT_DIM).size(10.5));
                    for chip in pairs {
                        let enabled = !chip.missing && chip.path.is_some();
                        let tag_col = if chip.missing {
                            DANGER
                        } else if chip.tag == "ND" {
                            ACCENT_TEXT
                        } else if chip.tag == "SERVER" {
                            SKY
                        } else {
                            TEXT_SECONDARY
                        };
                        let chip_id = egui::Id::unique(("pair_chip_hover", &chip.tag, &chip.text));
                        let tag_galley = ui.painter().layout_no_wrap(
                            chip.tag.clone(),
                            FontId::proportional(9.5),
                            tag_col,
                        );
                        let txt_galley = ui.painter().layout_no_wrap(
                            chip.text.clone(),
                            FontId::proportional(10.5),
                            TEXT_SECONDARY,
                        );
                        let icon_sz = 10.0;
                        let pill_w = 8.0
                            + tag_galley.size().x
                            + 5.0
                            + txt_galley.size().x
                            + 6.0
                            + icon_sz
                            + 7.0;
                        let pill_h = 20.0;
                        let (pill_rect, resp) = ui.allocate_exact_size(
                            vec2(pill_w, pill_h),
                            if enabled { Sense::click() } else { Sense::hover() },
                        );
                        if enabled && resp.hovered() {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                        }
                        let hover_t = ui
                            .ctx()
                            .animate_bool_with_time(chip_id, resp.hovered() && enabled, 0.12);

                        let fill = if chip.missing {
                            DANGER_DARK
                        } else {
                            lerp_color(BG_BTN_ALT, BG_HOVER, hover_t)
                        };
                        let stroke_col = if chip.missing {
                            DANGER.gamma_multiply(0.75)
                        } else {
                            lerp_color(BORDER, BORDER_HOVER, hover_t)
                        };
                        ui.painter().rect(
                            pill_rect,
                            CornerRadius::same(4),
                            fill,
                            Stroke::new(1.0, stroke_col),
                            StrokeKind::Inside,
                        );
                        if !chip.missing {
                            ui.painter().line_segment(
                                [
                                    pos2(pill_rect.left() + 3.0, pill_rect.top() + 0.5),
                                    pos2(pill_rect.right() - 3.0, pill_rect.top() + 0.5),
                                ],
                                Stroke::new(1.0, BEVEL_TOP),
                            );
                        }

                        let cy = pill_rect.center().y;
                        let mut px = pill_rect.left() + 8.0;
                        ui.painter().text(
                            pos2(px, cy),
                            Align2::LEFT_CENTER,
                            &chip.tag,
                            FontId::proportional(9.5),
                            tag_col,
                        );
                        px += tag_galley.size().x + 5.0;
                        let txt_col = if chip.missing {
                            DANGER
                        } else {
                            lerp_color(TEXT_SECONDARY, TEXT_PRIMARY, hover_t)
                        };
                        ui.painter().text(
                            pos2(px, cy),
                            Align2::LEFT_CENTER,
                            &chip.text,
                            FontId::proportional(10.5),
                            txt_col,
                        );
                        let ico = if chip.missing {
                            StudioIcon::Warning
                        } else {
                            StudioIcon::ExternalLink
                        };
                        let ico_col = if chip.missing {
                            DANGER
                        } else {
                            lerp_color(TEXT_DIM, ACCENT_TEXT, hover_t)
                        };
                        paint_icon(
                            ui.painter(),
                            pos2(pill_rect.right() - 7.0 - icon_sz * 0.5, cy),
                            icon_sz,
                            ico,
                            ico_col,
                        );

                        let tip = if chip.missing {
                            format!("Missing counterpart: {}", chip.text)
                        } else if let Some(ref p) = chip.path {
                            format!("Jump to {}", pretty_path(&p.display().to_string()))
                        } else {
                            chip.text.clone()
                        };
                        if resp.on_hover_text(tip).clicked() && enabled {
                            if let Some(ref p) = chip.path {
                                action = GridAction::JumpPair {
                                    path: p.clone(),
                                    table_name: table.name.clone(),
                                };
                            }
                        }
                    }
                });
            }

            ui.add_space(5.0);

            // Row 2: Dedicated Filter & Query Bar
            ui.horizontal(|ui| {
                let clear_w = if state.filter_expr.is_empty() { 0.0 } else { 26.0 };
                let sort_w = if state.sort.is_some() { 150.0 } else { 0.0 };
                let count_w = 110.0;
                let search_w = (ui.available_width() - clear_w - sort_w - count_w - 18.0).max(180.0);

                let te = egui::TextEdit::singleline(&mut state.filter_expr)
                    .hint_text("Filter: blade  level>=50  -test  name:sword")
                    .desired_width(search_w)
                    .font(FontId::proportional(11.5));
                let f_resp = ui.add(te);
                if f_resp.changed() {
                    action = GridAction::ApplyFilter(state.filter_expr.clone());
                }
                if !state.filter_expr.is_empty()
                    && studio_icon_btn(
                        ui,
                        StudioIcon::Close,
                        "Clear filter",
                        false,
                        true,
                        true,
                        22.0,
                    )
                    .clicked()
                {
                    state.filter_expr.clear();
                    action = GridAction::ApplyFilter(String::new());
                }
                if let Some(ref err) = state.filter_err {
                    ui.label(RichText::new(err).color(DANGER).size(10.5));
                }

                let match_lbl = if view_rows == total_rows {
                    format!("{} rows", format_count(total_rows))
                } else {
                    format!("{} / {} matched", format_count(view_rows), format_count(total_rows))
                };
                ui.label(
                    RichText::new(match_lbl)
                        .color(TEXT_MUTED)
                        .monospace()
                        .size(10.5),
                );

                if let Some((sc, desc)) = state.sort {
                    let col_name = cols
                        .iter()
                        .find(|c| c.col_idx == sc)
                        .map(|c| c.name.as_str())
                        .unwrap_or("col");
                    let dir = if desc { "desc" } else { "asc" };
                    let sort_lbl = format!("Sort: {col_name} ({dir})");
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Close),
                        &sort_lbl,
                        ButtonVariant::AccentSubtle,
                        true,
                    )
                    .on_hover_text("Click to clear sort")
                    .clicked()
                    {
                        action = GridAction::SetSort(None);
                    }
                }
            });
        });

    // 2. Raw View / Legacy EDF Banners
    if table.generic {
        egui::Frame::new()
            .fill(Color32::from_rgb(0x28, 0x1e, 0x0c))
            .stroke(Stroke::new(1.0, AMBER))
            .inner_margin(egui::Margin::symmetric(10, 4))
            .show(ui, |ui| {
                ui.set_min_width(ui.available_width());
                ui.label(
                    RichText::new("RAW VIEW: No schema matched this table. Showing raw 4-byte slices.")
                        .color(AMBER)
                        .size(11.0),
                );
            });
    }
    if is_legacy_edf {
        egui::Frame::new()
            .fill(Color32::from_rgb(0x18, 0x22, 0x2a))
            .stroke(Stroke::new(1.0, TEXT_BLUE))
            .inner_margin(egui::Margin::symmetric(10, 4))
            .show(ui, |ui| {
                ui.set_min_width(ui.available_width());
                ui.horizontal(|ui| {
                    ui.label(
                        RichText::new("Legacy EDF envelope detected. Convert to AoP 4.15 format before saving for modern clients.")
                            .color(TEXT_BLUE)
                            .size(11.0),
                    );
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Refresh),
                        "Convert to 4.15",
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                    {
                        action = GridAction::ConvertLegacyEdf;
                    }
                });
            });
    }

    // 3. Handle Grid Keyboard Navigation & Shortcuts (when not typing in a text box)
    let wants_kb = ui.ctx().egui_wants_keyboard_input();
    if state.editing.is_none() && !wants_kb && view_rows > 0 && !cols.is_empty() {
        let (cur_r, cur_c) = state.sel_cursor.unwrap_or((0, 0));
        let cur_r = cur_r.min(view_rows - 1);
        let cur_c = cur_c.min(cols.len() - 1);
        let shift = ui.input(|i| i.modifiers.shift);
        let ctrl = ui.input(|i| i.modifiers.ctrl || i.modifiers.command);

        let mut moved: Option<(usize, usize)> = None;
        if ui.input(|i| i.key_pressed(Key::ArrowDown)) {
            moved = Some(((cur_r + 1).min(view_rows - 1), cur_c));
        } else if ui.input(|i| i.key_pressed(Key::ArrowUp)) {
            moved = Some((cur_r.saturating_sub(1), cur_c));
        } else if ui.input(|i| i.key_pressed(Key::ArrowRight)) {
            moved = Some((cur_r, (cur_c + 1).min(cols.len() - 1)));
        } else if ui.input(|i| i.key_pressed(Key::ArrowLeft)) {
            moved = Some((cur_r, cur_c.saturating_sub(1)));
        } else if ui.input(|i| i.key_pressed(Key::PageDown)) {
            let step = ((ui.available_height() / if state.compact_density { 22.0 } else { 26.0 }) as usize).saturating_sub(2).max(10);
            moved = Some(((cur_r + step).min(view_rows - 1), cur_c));
        } else if ui.input(|i| i.key_pressed(Key::PageUp)) {
            let step = ((ui.available_height() / if state.compact_density { 22.0 } else { 26.0 }) as usize).saturating_sub(2).max(10);
            moved = Some((cur_r.saturating_sub(step), cur_c));
        } else if ctrl && ui.input(|i| i.key_pressed(Key::Home)) {
            moved = Some((0, cur_c));
        } else if ctrl && ui.input(|i| i.key_pressed(Key::End)) {
            moved = Some((view_rows - 1, cur_c));
        }

        if let Some((nr, nc)) = moved {
            state.sel_cursor = Some((nr, nc));
            if !shift {
                state.sel_anchor = Some((nr, nc));
            }
            state.scroll_to_row = Some(nr);
        }

        if ui.input(|i| i.key_pressed(Key::F2) || i.key_pressed(Key::Enter)) {
            let file_row = table.view[cur_r] as usize;
            let col = &cols[cur_c];
            let val = read_cell_string(ws, table, joined, file_row, col.col_idx);
            state.editing = Some((cur_r, cur_c));
            state.edit_buf = val;
            state.edit_err = None;
            state.edit_focus_requested = true;
            state.edit_anchor_pos = None;
        }

        if ctrl && shift && ui.input(|i| i.key_pressed(Key::C)) {
            state.copy_flash_time = Some(ui.input(|i| i.time));
            ui.ctx().request_repaint();
            action = GridAction::CopyRows;
        } else if ctrl && !shift && ui.input(|i| i.key_pressed(Key::C)) {
            let count = copy_selection_to_clipboard(ui.ctx(), ws, table, joined, &cols, state);
            if count > 0 {
                action = GridAction::ClipboardNotice(format!("Copied {count} cell(s)"));
            }
        }
        if ctrl && ui.input(|i| i.key_pressed(Key::D)) {
            action = GridAction::FillDown;
        }
        if ctrl && shift && ui.input(|i| i.key_pressed(Key::V)) {
            if let Some(text) = clipboard_get_text(ui.ctx()) {
                if !text.is_empty() {
                    action = GridAction::PasteNewRows(text);
                }
            }
        } else if ctrl && !shift && ui.input(|i| i.key_pressed(Key::V)) {
            let pasted = ui.input(|i| {
                i.events.iter().find_map(|ev| {
                    if let egui::Event::Paste(s) = ev {
                        Some(s.clone())
                    } else {
                        None
                    }
                })
            }).or_else(|| clipboard_get_text(ui.ctx()));
            if let Some(text) = pasted {
                if !text.is_empty() {
                    action = GridAction::PasteTsv(text);
                }
            }
        }
    }

    // Reserve bottom 24px for Selection Stats bar + 4px breathing gap above stats bar
    let stats_h = 24.0;
    let avail_rect = ui.available_rect_before_wrap();
    let grid_h = (avail_rect.height() - stats_h - 4.0).max(100.0);
    let grid_rect = Rect::from_min_size(avail_rect.min, vec2(avail_rect.width(), grid_h));

    // 4. Virtualized 2D DataGrid
    let row_h = if state.compact_density { 22.0 } else { 26.0 };
    let header_h = 28.0;
    let idx_col_w = 56.0;

    let frozen_cols: Vec<(usize, &GridColumn)> = cols
        .iter()
        .enumerate()
        .filter(|(_, c)| c.frozen)
        .collect();
    let scroll_cols: Vec<(usize, &GridColumn)> = cols
        .iter()
        .enumerate()
        .filter(|(_, c)| !c.frozen)
        .collect();

    let frozen_w: f32 = idx_col_w + frozen_cols.iter().map(|(_, c)| c.width).sum::<f32>();
    let scroll_w: f32 = scroll_cols.iter().map(|(_, c)| c.width).sum::<f32>();
    let total_w = (frozen_w + scroll_w).max(grid_rect.width());
    let total_h = header_h + (view_rows as f32 * row_h);

    let mut scroll_area = ScrollArea::both()
        .id_salt(("parser_grid_scroll", doc_path, table_idx))
        .scroll_bar_visibility(egui::scroll_area::ScrollBarVisibility::VisibleWhenNeeded)
        .auto_shrink([false, false])
        .max_height(grid_h);

    if let Some(target_r) = state.scroll_to_row.take() {
        let target_y = header_h + target_r as f32 * row_h;
        scroll_area = scroll_area.vertical_scroll_offset((target_y - grid_h * 0.4).max(0.0));
    }

    let sel_bounds = state.selection_bounds();
    let is_latin_locale = is_latin_locale_str(&ws.locale);
    let now = ui.input(|i| i.time);
    let flash_alpha = if let Some(t0) = state.copy_flash_time {
        let dt = now - t0;
        if dt < 0.22 {
            ui.ctx().request_repaint();
            (1.0 - (dt as f32 / 0.22)).clamp(0.0, 1.0) * 0.35
        } else {
            state.copy_flash_time = None;
            0.0
        }
    } else {
        0.0
    };
    let mut cell_buf = String::with_capacity(64);

    ui.scope_builder(egui::UiBuilder::new().max_rect(grid_rect), |ui| {
        scroll_area.show_viewport(ui, |ui, viewport| {
            // Middle-mouse 2D panning over the grid
            if ui.rect_contains_pointer(ui.max_rect()) && ui.input(|i| i.pointer.middle_down()) {
                let delta = ui.input(|i| i.pointer.delta());
                if delta != egui::Vec2::ZERO {
                    ui.scroll_with_delta(delta);
                }
                ui.ctx().set_cursor_icon(CursorIcon::Grabbing);
            }
            let (content_rect, _) =
                ui.allocate_exact_size(vec2(total_w, total_h), Sense::hover());
            let p = ui.painter();
            p.rect_filled(content_rect, CornerRadius::ZERO, BG_MAIN);

            let first_row = ((viewport.min.y - header_h) / row_h).floor().max(0.0) as usize;
            let last_row = (((viewport.max.y - header_h) / row_h).ceil().max(0.0) as usize)
                .min(view_rows);

            // Compute horizontal offsets for scrollable columns
            let mut scroll_x_offsets = Vec::with_capacity(scroll_cols.len() + 1);
            let mut acc_x = frozen_w;
            for (_, c) in &scroll_cols {
                scroll_x_offsets.push(acc_x);
                acc_x += c.width;
            }
            scroll_x_offsets.push(acc_x);

            // Draw scrollable cells (virtualized rows & columns)
            for vr in first_row..last_row {
                let file_row = table.view[vr] as usize;
                let y = content_rect.top() + header_h + vr as f32 * row_h;
                let row_bg = if vr % 2 == 1 {
                    BG_ROW_ALT
                } else {
                    BG_CANVAS
                };

                for (si, (col_vis_idx, col)) in scroll_cols.iter().enumerate() {
                    let x0 = content_rect.left() + scroll_x_offsets[si];
                    let x1 = x0 + col.width;
                    let rel_x0 = scroll_x_offsets[si];
                    let rel_x1 = rel_x0 + col.width;
                    if rel_x1 < viewport.min.x + frozen_w || rel_x0 > viewport.max.x {
                        continue;
                    }
                    let cell_rect =
                        Rect::from_min_max(pos2(x0, y), pos2(x1, y + row_h));
                    draw_grid_cell(
                        ui,
                        ws,
                        table,
                        joined,
                        &cols,
                        state,
                        &mut action,
                        &mut cell_buf,
                        cell_rect,
                        vr,
                        file_row,
                        *col_vis_idx,
                        col,
                        row_bg,
                        sel_bounds,
                        flash_alpha,
                        is_latin_locale,
                    );
                }
            }

            // Draw frozen leading columns pinned to viewport.min.x
            let frozen_left = content_rect.left() + viewport.min.x;
            for vr in first_row..last_row {
                let file_row = table.view[vr] as usize;
                let y = content_rect.top() + header_h + vr as f32 * row_h;
                let row_bg = if vr % 2 == 1 {
                    BG_ROW_ALT
                } else {
                    BG_CARD
                };

                // '#' index column
                let idx_rect =
                    Rect::from_min_size(pos2(frozen_left, y), vec2(idx_col_w, row_h));
                let row_selected = sel_bounds
                    .is_some_and(|(r0, r1, _, _)| vr >= r0 && vr <= r1);
                ui.painter().rect_filled(
                    idx_rect,
                    CornerRadius::ZERO,
                    if row_selected { ACCENT_TINT } else { row_bg },
                );
                if row_selected {
                    ui.painter().rect_filled(
                        Rect::from_min_size(idx_rect.left_top(), vec2(2.0, idx_rect.height())),
                        CornerRadius::ZERO,
                        ACCENT,
                    );
                }
                ui.painter().rect_stroke(
                    idx_rect,
                    CornerRadius::ZERO,
                    Stroke::new(hl, BORDER.gamma_multiply(0.8)),
                    StrokeKind::Inside,
                );
                ui.painter().text(
                    pos2(idx_rect.right() - 8.0, idx_rect.center().y),
                    Align2::RIGHT_CENTER,
                    format!("{file_row}"),
                    FontId::monospace(10.5),
                    if row_selected { ACCENT_TEXT } else { TEXT_DIM },
                );
                let idx_resp = ui.interact(
                    idx_rect,
                    egui::Id::unique(("grid_row_hdr", vr)),
                    Sense::click(),
                );
                if idx_resp.clicked() {
                    let shift = ui.input(|i| i.modifiers.shift);
                    let last_c = cols.len().saturating_sub(1);
                    if shift {
                        if let Some((ar, _)) = state.sel_anchor {
                            state.sel_anchor = Some((ar, 0));
                        } else {
                            state.sel_anchor = Some((vr, 0));
                        }
                        state.sel_cursor = Some((vr, last_c));
                    } else {
                        state.sel_anchor = Some((vr, 0));
                        state.sel_cursor = Some((vr, last_c));
                    }
                    state.editing = None;
                }
                if idx_resp.secondary_clicked() {
                    let in_row_sel = sel_bounds.is_some_and(|(r0, r1, _, _)| vr >= r0 && vr <= r1);
                    if !in_row_sel {
                        let last_c = cols.len().saturating_sub(1);
                        state.sel_anchor = Some((vr, 0));
                        state.sel_cursor = Some((vr, last_c));
                    }
                }
                idx_resp.context_menu(|ui| {
                    draw_grid_context_menu(ui, ws, table, joined, &cols, state, &mut action);
                });

                let mut fx = frozen_left + idx_col_w;
                for (col_vis_idx, col) in &frozen_cols {
                    let cell_rect =
                        Rect::from_min_size(pos2(fx, y), vec2(col.width, row_h));
                    draw_grid_cell(
                        ui,
                        ws,
                        table,
                        joined,
                        &cols,
                        state,
                        &mut action,
                        &mut cell_buf,
                        cell_rect,
                        vr,
                        file_row,
                        *col_vis_idx,
                        col,
                        row_bg,
                        sel_bounds,
                        flash_alpha,
                        is_latin_locale,
                    );
                    fx += col.width;
                }
            }

            // Draw scrollable column headers pinned to viewport.min.y
            let header_top = content_rect.top() + viewport.min.y;
            for (si, (_, col)) in scroll_cols.iter().enumerate() {
                let rel_x0 = scroll_x_offsets[si];
                let rel_x1 = rel_x0 + col.width;
                if rel_x1 < viewport.min.x + frozen_w || rel_x0 > viewport.max.x {
                    continue;
                }
                let hrect = Rect::from_min_size(
                    pos2(content_rect.left() + rel_x0, header_top),
                    vec2(col.width, header_h),
                );
                draw_grid_header(ui, hrect, col, &cols, ws, table, joined, state, &mut action);
            }

            // Draw frozen column headers pinned to top-left of viewport
            let idx_hrect = Rect::from_min_size(
                pos2(frozen_left, header_top),
                vec2(idx_col_w, header_h),
            );
            paint_vertical_gradient(ui.painter(), idx_hrect, BG_CARD, BG_PANEL_SUB);
            ui.painter().line_segment(
                [
                    pos2(idx_hrect.left(), idx_hrect.top() + 0.5),
                    pos2(idx_hrect.right(), idx_hrect.top() + 0.5),
                ],
                Stroke::new(hl, BEVEL_TOP),
            );
            ui.painter().rect_stroke(
                idx_hrect,
                CornerRadius::ZERO,
                Stroke::new(hl, BORDER),
                StrokeKind::Inside,
            );
            ui.painter().text(
                idx_hrect.center(),
                Align2::CENTER_CENTER,
                "#",
                FontId::monospace(10.5),
                TEXT_MUTED,
            );

            let mut fx = frozen_left + idx_col_w;
            for (_, col) in &frozen_cols {
                let hrect =
                    Rect::from_min_size(pos2(fx, header_top), vec2(col.width, header_h));
                draw_grid_header(ui, hrect, col, &cols, ws, table, joined, state, &mut action);
                fx += col.width;
            }

            // Frozen separator line (crisp 2px divider)
            ui.painter().line_segment(
                [
                    pos2(frozen_left + frozen_w, header_top),
                    pos2(frozen_left + frozen_w, content_rect.bottom()),
                ],
                Stroke::new(2.0, BORDER_LIGHT),
            );
        });
    });

    // 5. Bottom Selection Stats Bar
    let stats_rect = Rect::from_min_size(
        pos2(grid_rect.left(), grid_rect.bottom() + 4.0),
        vec2(grid_rect.width(), stats_h),
    );
    ui.painter()
        .rect_filled(stats_rect, CornerRadius::ZERO, BG_CANVAS);
    ui.painter().line_segment(
        [stats_rect.left_top(), stats_rect.right_top()],
        Stroke::new(hl, BORDER),
    );

    let stats_text = compute_selection_stats(ws, table, joined, &cols, state);
    ui.painter().text(
        pos2(stats_rect.left() + 12.0, stats_rect.center().y),
        Align2::LEFT_CENTER,
        stats_text,
        FontId::monospace(10.5),
        TEXT_MUTED,
    );

    if state.editing.is_some() {
        draw_cell_popout_editor(ui, ws, table, joined, &cols, grid_rect, state, &mut action);
    }

    action
}

#[allow(clippy::too_many_arguments)]
fn draw_grid_header(
    ui: &mut Ui,
    rect: Rect,
    col: &GridColumn,
    all_cols: &[GridColumn],
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    state: &mut GridState,
    action: &mut GridAction,
) {
    let resize_rect = Rect::from_min_max(
        pos2(rect.right() - 4.0, rect.top()),
        pos2(rect.right() + 3.0, rect.bottom()),
    );
    let resize_resp = ui.interact(
        resize_rect,
        egui::Id::unique(("grid_hdr_resize", col.col_idx, &col.name)),
        Sense::click_and_drag(),
    );

    let body_rect = Rect::from_min_max(rect.min, pos2((rect.right() - 4.0).max(rect.left() + 8.0), rect.bottom()));
    let resp = ui.interact(
        body_rect,
        egui::Id::unique(("grid_hdr", col.col_idx, &col.name)),
        Sense::click(),
    );
    if resize_resp.hovered() || resize_resp.dragged() {
        ui.ctx().set_cursor_icon(CursorIcon::ResizeHorizontal);
    } else if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hl = hairline(ui.ctx());
    let (bg_top, bg_bot) = if resp.hovered() {
        (BG_HOVER, BG_CARD)
    } else if col.is_joined {
        (
            Color32::from_rgb(0x23, 0x2A, 0x3C),
            Color32::from_rgb(0x1B, 0x20, 0x2F),
        )
    } else {
        (BG_CARD, BG_PANEL_SUB)
    };
    paint_vertical_gradient(ui.painter(), rect, bg_top, bg_bot);
    ui.painter().line_segment(
        [
            pos2(rect.left(), rect.top() + 0.5),
            pos2(rect.right(), rect.top() + 0.5),
        ],
        Stroke::new(hl, BEVEL_TOP),
    );
    ui.painter().rect_stroke(
        rect,
        CornerRadius::ZERO,
        Stroke::new(hl, BORDER),
        StrokeKind::Inside,
    );

    let mut x = rect.left() + 7.0;
    if col.is_joined {
        let badge_r = Rect::from_min_size(pos2(x, rect.center().y - 7.0), vec2(20.0, 14.0));
        ui.painter().rect(
            badge_r,
            CornerRadius::same(3),
            ACCENT_TINT,
            Stroke::new(hl, ACCENT),
            StrokeKind::Inside,
        );
        ui.painter().text(
            badge_r.center(),
            Align2::CENTER_CENTER,
            "ND",
            FontId::monospace(8.5),
            ACCENT_TEXT,
        );
        x += 24.0;
    }

    let is_sorted = state.sort.is_some_and(|(sc, _)| sc == col.col_idx);
    let mut right_reserve = if is_sorted { 18.0 } else { 8.0 };

    if !col.type_label.is_empty() && rect.width() >= 118.0 {
        let kind_col = if col.is_joined {
            TYPE_STRING
        } else {
            edf_kind_color(col.kind)
        };
        let pill_g = ui.painter().layout_no_wrap(
            col.type_label.clone(),
            FontId::monospace(8.5),
            kind_col,
        );
        let pill_w = pill_g.size().x + 8.0;
        let pill_h = 14.0;
        if rect.width() - (x - rect.left()) - right_reserve - pill_w >= 46.0 {
            let pill_rect = Rect::from_min_size(
                pos2(rect.right() - right_reserve - pill_w, rect.center().y - pill_h * 0.5),
                vec2(pill_w, pill_h),
            );
            ui.painter().rect(
                pill_rect,
                CornerRadius::same(3),
                BG_CANVAS,
                Stroke::new(hl, kind_col.gamma_multiply(0.4)),
                StrokeKind::Inside,
            );
            ui.painter().galley(
                pos2(
                    pill_rect.center().x - pill_g.size().x * 0.5,
                    pill_rect.center().y - pill_g.size().y * 0.5,
                ),
                pill_g,
                kind_col,
            );
            right_reserve += pill_w + 5.0;
        }
    }

    let text_col = if col.is_joined { ACCENT_TEXT } else { TEXT_PRIMARY };
    let hdr_clip = ui.painter().with_clip_rect(Rect::from_min_max(
        pos2(x, rect.top()),
        pos2((rect.right() - right_reserve).max(x + 4.0), rect.bottom()),
    ));
    hdr_clip.text(
        pos2(x, rect.center().y),
        Align2::LEFT_CENTER,
        &col.name,
        FontId::proportional(11.0),
        text_col,
    );

    if let Some((sc, desc)) = state.sort {
        if sc == col.col_idx {
            paint_disclosure_triangle(
                ui.painter(),
                pos2(rect.right() - 10.0, rect.center().y),
                !desc,
                ACCENT,
            );
        }
    }

    if resize_resp.hovered() || resize_resp.dragged() {
        ui.painter().line_segment(
            [pos2(rect.right() - 0.5, rect.top() + 2.0), pos2(rect.right() - 0.5, rect.bottom() - 2.0)],
            Stroke::new(2.0, ACCENT),
        );
    }
    if resize_resp.dragged() {
        let new_w = (col.width + resize_resp.drag_delta().x).clamp(48.0, 640.0);
        state.col_widths.insert(col.col_idx, new_w);
    }
    if resize_resp.double_clicked() {
        let fit_w = auto_fit_column_width(ui, ws, table, joined, col);
        state.col_widths.insert(col.col_idx, fit_w);
    }

    if resp.clicked() {
        let next = match state.sort {
            Some((sc, false)) if sc == col.col_idx => Some((col.col_idx, true)),
            Some((sc, true)) if sc == col.col_idx => None,
            _ => Some((col.col_idx, false)),
        };
        *action = GridAction::SetSort(next);
    }

    resp.context_menu(|ui| {
        if ui.button("Auto-Fit This Column").clicked() {
            let fit_w = auto_fit_column_width(ui, ws, table, joined, col);
            state.col_widths.insert(col.col_idx, fit_w);
            ui.close();
        }
        if ui.button("Auto-Fit All Columns").clicked() {
            for c in all_cols {
                let fit_w = auto_fit_column_width(ui, ws, table, joined, c);
                state.col_widths.insert(c.col_idx, fit_w);
            }
            ui.close();
        }
        if ui.button("Reset Default Widths").clicked() {
            state.col_widths.clear();
            ui.close();
        }
    });

    resp.on_hover_text(format!(
        "{} ({})\nDrag right edge to resize · Double-click edge to auto-fit",
        col.name, col.type_label
    ));
}

pub struct FieldLimitInfo {
    pub max_bytes: Option<usize>,
    pub label: String,
    pub ratio: f32,
    pub is_over: bool,
    pub is_warn: bool,
    pub hint: String,
}

pub fn evaluate_field_limit(
    kind: Kind,
    byte_size: usize,
    type_label: &str,
    text: &str,
    encoding: synaptix_parser::encoding::TextEncoding,
) -> FieldLimitInfo {
    let char_count = text.chars().count();
    let cp = encoding.codepage_label();
    match kind {
        Kind::Str => {
            let max_payload = byte_size.saturating_sub(1);
            match synaptix_parser::encoding::encode_str(encoding, text) {
                Ok(bytes) => {
                    let used = bytes.len();
                    let is_over = used > max_payload;
                    let ratio = if max_payload > 0 {
                        (used as f32 / max_payload as f32).min(1.5)
                    } else if used > 0 {
                        1.5
                    } else {
                        0.0
                    };
                    let is_warn = !is_over && ratio >= 0.80;
                    let hint = if is_over {
                        format!(
                            "Exceeds fixed string[{byte_size}] limit by {} B",
                            used - max_payload
                        )
                    } else {
                        format!(
                            "Fixed string[{byte_size}] · {} B remaining",
                            max_payload.saturating_sub(used)
                        )
                    };
                    FieldLimitInfo {
                        max_bytes: Some(max_payload),
                        label: format!("{used}/{max_payload} B · {char_count} chars · {cp}"),
                        ratio,
                        is_over,
                        is_warn,
                        hint,
                    }
                }
                Err(err) => FieldLimitInfo {
                    max_bytes: Some(max_payload),
                    label: format!("Encoding error · {char_count} chars · {cp}"),
                    ratio: 1.5,
                    is_over: true,
                    is_warn: false,
                    hint: err,
                },
            }
        }
        Kind::Text => {
            let warn_cap = 255usize;
            let hard_cap = 2048usize;
            match synaptix_parser::encoding::encode_str(encoding, text) {
                Ok(bytes) => {
                    let used = bytes.len();
                    let is_over = used > hard_cap;
                    let is_warn = !is_over && used > warn_cap;
                    let ratio = (used as f32 / warn_cap as f32).min(1.5);
                    let hint = if is_over {
                        format!("Exceeds 2048 B hard limit ({used} B)")
                    } else if is_warn {
                        format!("Over 255 B client display hint ({used} B)")
                    } else {
                        "Variable text · client hint <=255 B, hard max 2048 B".to_string()
                    };
                    FieldLimitInfo {
                        max_bytes: Some(hard_cap),
                        label: format!("{used} B (hint <=255 B) · {char_count} chars · {cp}"),
                        ratio,
                        is_over,
                        is_warn,
                        hint,
                    }
                }
                Err(err) => FieldLimitInfo {
                    max_bytes: Some(hard_cap),
                    label: format!("Encoding error · {char_count} chars · {cp}"),
                    ratio: 1.5,
                    is_over: true,
                    is_warn: false,
                    hint: err,
                },
            }
        }
        Kind::Code => {
            let used = text.len();
            let is_over = byte_size > 0 && used > byte_size;
            let ratio = if byte_size > 0 {
                (used as f32 / byte_size as f32).min(1.5)
            } else {
                0.0
            };
            let is_warn = !is_over && ratio >= 0.85;
            let hint = if is_over {
                format!("Exceeds {byte_size}-byte code slot by {} B", used - byte_size)
            } else {
                format!("ASCII code slot ({byte_size} B max)")
            };
            FieldLimitInfo {
                max_bytes: Some(byte_size),
                label: format!("{used}/{byte_size} B · ASCII code"),
                ratio,
                is_over,
                is_warn,
                hint,
            }
        }
        Kind::Hex | Kind::Xeh | Kind::Nibbles | Kind::Raw => FieldLimitInfo {
            max_bytes: None,
            label: format!("{type_label} · {byte_size} B"),
            ratio: 0.0,
            is_over: false,
            is_warn: false,
            hint: format!("Hex/raw {type_label} ({byte_size} B)"),
        },
        _ => {
            let range = match kind {
                Kind::I8 => "-128 .. 127",
                Kind::U8 => "0 .. 255",
                Kind::I16 => "-32768 .. 32767",
                Kind::U16 => "0 .. 65535",
                Kind::I32 => "-2147483648 .. 2147483647",
                Kind::U32 => "0 .. 4294967295",
                Kind::U64 => "0 .. 18446744073709551615",
                Kind::F32 | Kind::F64 => "floating point",
                _ => "value",
            };
            FieldLimitInfo {
                max_bytes: None,
                label: format!("{type_label} ({range})"),
                ratio: 0.0,
                is_over: false,
                is_warn: false,
                hint: format!("Numeric {type_label}"),
            }
        }
    }
}

fn auto_fit_column_width(
    ui: &Ui,
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    col: &GridColumn,
) -> f32 {
    let mut max_w = ui
        .painter()
        .layout_no_wrap(col.name.clone(), FontId::proportional(11.0), TEXT_PRIMARY)
        .size()
        .x
        + if col.is_joined { 46.0 } else { 26.0 };
    let sample = table.view.len().min(200);
    for vr in 0..sample {
        let fr = table.view[vr] as usize;
        let val = read_cell_string(ws, table, joined, fr, col.col_idx);
        let first_line = val.lines().next().unwrap_or("");
        let w = ui
            .painter()
            .layout_no_wrap(
                first_line.to_string(),
                FontId::monospace(11.0),
                TEXT_PRIMARY,
            )
            .size()
            .x
            + 20.0;
        if w > max_w {
            max_w = w;
        }
    }
    max_w.clamp(60.0, 520.0)
}

#[allow(clippy::too_many_arguments)]
fn draw_cell_popout_editor(
    ui: &mut Ui,
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    cols: &[GridColumn],
    grid_rect: Rect,
    state: &mut GridState,
    action: &mut GridAction,
) {
    let Some((vr, col_vis_idx)) = state.editing else {
        return;
    };
    if vr >= table.view.len() || col_vis_idx >= cols.len() {
        state.editing = None;
        state.edit_err = None;
        return;
    }
    let file_row = table.view[vr] as usize;
    let col = &cols[col_vis_idx];
    let is_multiline =
        matches!(col.kind, Kind::Text) || col.type_label == "rich" || state.edit_buf.contains('\n');
    let is_latin = is_latin_locale_str(&ws.locale);

    let screen = ui.ctx().content_rect();
    let max_line_chars = state
        .edit_buf
        .lines()
        .map(|l| l.chars().count())
        .max()
        .unwrap_or(0);
    let card_w = if is_multiline {
        480.0_f32.min((screen.width() - 32.0).max(320.0))
    } else {
        ((max_line_chars as f32 * 7.2) + 56.0)
            .clamp(320.0, 540.0)
            .min((screen.width() - 32.0).max(280.0))
    };
    let est_h = if is_multiline { 225.0 } else { 142.0 };
    let default_pos = pos2(
        grid_rect.center().x - card_w * 0.5,
        (grid_rect.top() + 48.0).min(grid_rect.center().y - est_h * 0.5),
    );
    let raw_pos = state.edit_anchor_pos.unwrap_or(default_pos);
    let pos = pos2(
        raw_pos
            .x
            .clamp(screen.left() + 12.0, (screen.right() - card_w - 12.0).max(12.0)),
        raw_pos
            .y
            .clamp(screen.top() + 12.0, (screen.bottom() - est_h - 12.0).max(12.0)),
    );

    let mut close_cancel = false;
    let mut try_commit = false;

    egui::Area::new(egui::Id::unique(("cell_popout_editor", vr, col_vis_idx)))
        .order(egui::Order::Foreground)
        .fixed_pos(pos)
        .show(ui.ctx(), |ui| {
            egui::Frame::new()
                .fill(BG_CARD)
                .stroke(Stroke::new(1.5, ACCENT))
                .corner_radius(CornerRadius::same(6))
                .shadow(egui::Shadow {
                    offset: [0, 6],
                    blur: 18,
                    spread: 0,
                    color: Color32::from_black_alpha(150),
                })
                .inner_margin(egui::Margin::same(10))
                .show(ui, |ui| {
                    ui.set_width(card_w - 20.0);
                    ui.horizontal(|ui| {
                        ui.label(
                            RichText::new(&col.name)
                                .color(TEXT_PRIMARY)
                                .size(12.0)
                                .strong(),
                        );
                        ui.label(
                            RichText::new(format!("row #{file_row}"))
                                .color(TEXT_MUTED)
                                .monospace()
                                .size(10.0),
                        );
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            let kind_col = if col.is_joined {
                                TYPE_STRING
                            } else {
                                edf_kind_color(col.kind)
                            };
                            let hl = hairline(ui.ctx());
                            egui::Frame::new()
                                .fill(BG_CANVAS)
                                .stroke(Stroke::new(hl, kind_col.gamma_multiply(0.5)))
                                .corner_radius(CornerRadius::same(3))
                                .inner_margin(egui::Margin::symmetric(6, 1))
                                .show(ui, |ui| {
                                    ui.label(
                                        RichText::new(&col.type_label)
                                            .color(kind_col)
                                            .monospace()
                                            .size(9.5),
                                    );
                                });
                            if col.is_joined {
                                egui::Frame::new()
                                    .fill(ACCENT_TINT)
                                    .stroke(Stroke::new(hl, ACCENT))
                                    .corner_radius(CornerRadius::same(3))
                                    .inner_margin(egui::Margin::symmetric(5, 1))
                                    .show(ui, |ui| {
                                        ui.label(
                                            RichText::new("ND")
                                                .color(ACCENT_TEXT)
                                                .monospace()
                                                .size(9.0)
                                                .strong(),
                                        );
                                    });
                            }
                        });
                    });

                    ui.add_space(4.0);
                    let te_w = ui.available_width();
                    let te = if is_multiline {
                        egui::TextEdit::multiline(&mut state.edit_buf)
                            .desired_width(te_w)
                            .desired_rows(5)
                            .font(FontId::monospace(11.5))
                    } else {
                        egui::TextEdit::singleline(&mut state.edit_buf)
                            .desired_width(te_w)
                            .font(FontId::monospace(11.5))
                    };
                    let te_resp = ui.add(te);
                    if state.edit_focus_requested {
                        te_resp.request_focus();
                        state.edit_focus_requested = false;
                    }
                    if te_resp.changed() {
                        state.edit_err =
                            validate_cell_str(ws, table, joined, col.col_idx, &state.edit_buf).err();
                    }

                    let limit = evaluate_field_limit(
                        col.kind,
                        col.byte_size,
                        &col.type_label,
                        &state.edit_buf,
                        synaptix_parser::encoding::encoding_for_locale(&ws.locale),
                    );

                    if limit.max_bytes.is_some() {
                        ui.add_space(4.0);
                        let (bar_rect, _) =
                            ui.allocate_exact_size(vec2(ui.available_width(), 3.0), Sense::hover());
                        ui.painter()
                            .rect_filled(bar_rect, CornerRadius::same(2), BG_ACTIVE);
                        let fill_color = if limit.is_over {
                            DANGER
                        } else if limit.is_warn {
                            AMBER
                        } else {
                            SUCCESS
                        };
                        let fill_w = (bar_rect.width() * limit.ratio.clamp(0.0, 1.0)).max(2.0);
                        ui.painter().rect_filled(
                            Rect::from_min_size(bar_rect.min, vec2(fill_w, bar_rect.height())),
                            CornerRadius::same(2),
                            fill_color,
                        );
                    }

                    ui.add_space(3.0);
                    ui.horizontal(|ui| {
                        let lbl_col = if limit.is_over {
                            DANGER
                        } else if limit.is_warn {
                            AMBER
                        } else {
                            TEXT_MUTED
                        };
                        ui.label(RichText::new(&limit.label).color(lbl_col).monospace().size(10.0));
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            ui.label(RichText::new(&limit.hint).color(TEXT_DIM).size(9.5));
                        });
                    });

                    if (col.is_joined || matches!(col.kind, Kind::Str | Kind::Text))
                        && !state.edit_buf.trim().is_empty()
                    {
                        if let Some((bug_kind, reason)) = synaptix_parser::health::inspect_string_bug(
                            state.edit_buf.trim(),
                            &col.name,
                            col.type_label == "rich",
                            is_latin,
                        ) {
                            ui.label(
                                RichText::new(format!("[{}] {}", bug_kind.label(), reason))
                                    .color(AMBER)
                                    .size(10.0),
                            );
                        }
                    }

                    if let Some(ref err) = state.edit_err {
                        ui.label(RichText::new(err).color(DANGER).size(10.0));
                    }

                    ui.add_space(6.0);
                    ui.horizontal(|ui| {
                        let shortcut_hint = if is_multiline {
                            "Ctrl+Enter to save · Esc to cancel"
                        } else {
                            "Enter to save · Esc to cancel"
                        };
                        ui.label(RichText::new(shortcut_hint).color(TEXT_DIM).size(9.5));
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            if studio_compact_btn(
                                ui,
                                Some(StudioIcon::Close),
                                "Cancel",
                                ButtonVariant::Secondary,
                                true,
                            )
                            .clicked()
                            {
                                close_cancel = true;
                            }
                            let can_save = state.edit_err.is_none() && !limit.is_over;
                            if studio_compact_btn(
                                ui,
                                Some(StudioIcon::Check),
                                "Save",
                                ButtonVariant::Primary,
                                can_save,
                            )
                            .clicked()
                            {
                                try_commit = true;
                            }
                        });
                    });

                    let ctrl = ui.input(|i| i.modifiers.ctrl || i.modifiers.command);
                    if ui.input(|i| i.key_pressed(Key::Escape)) {
                        close_cancel = true;
                    } else if (!is_multiline && ui.input(|i| i.key_pressed(Key::Enter)))
                        || (is_multiline && ctrl && ui.input(|i| i.key_pressed(Key::Enter)))
                    {
                        try_commit = true;
                    }
                });
        });

    if close_cancel {
        state.editing = None;
        state.edit_err = None;
        state.edit_anchor_pos = None;
    } else if try_commit {
        match validate_cell_str(ws, table, joined, col.col_idx, &state.edit_buf) {
            Ok(()) => {
                *action = GridAction::CommitCell {
                    file_row,
                    col_idx: col.col_idx,
                    value: state.edit_buf.clone(),
                };
                state.editing = None;
                state.edit_err = None;
                state.edit_anchor_pos = None;
            }
            Err(e) => {
                state.edit_err = Some(e);
            }
        }
    }
}

#[allow(clippy::too_many_arguments)]
fn draw_grid_cell(
    ui: &mut Ui,
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    cols: &[GridColumn],
    state: &mut GridState,
    action: &mut GridAction,
    buf: &mut String,
    rect: Rect,
    vr: usize,
    file_row: usize,
    col_vis_idx: usize,
    col: &GridColumn,
    row_bg: Color32,
    sel_bounds: Option<(usize, usize, usize, usize)>,
    flash_alpha: f32,
    is_latin_locale: bool,
) {
    let hl = hairline(ui.ctx());
    let row_selected = sel_bounds.is_some_and(|(r0, r1, _, _)| vr >= r0 && vr <= r1);
    let is_selected = sel_bounds.is_some_and(|(r0, r1, c0, c1)| {
        vr >= r0 && vr <= r1 && col_vis_idx >= c0 && col_vis_idx <= c1
    });
    let is_cursor = state.sel_cursor == Some((vr, col_vis_idx));
    let is_editing = state.editing == Some((vr, col_vis_idx));

    let bg = if is_cursor {
        ACCENT_TINT
    } else if is_selected {
        Color32::from_rgb(0x1f, 0x2f, 0x3a)
    } else if row_selected {
        Color32::from_rgb(0x19, 0x24, 0x2E)
    } else {
        row_bg
    };

    ui.painter().rect_filled(rect, CornerRadius::ZERO, bg);
    if is_selected && flash_alpha > 0.0 {
        ui.painter()
            .rect_filled(rect, CornerRadius::ZERO, ACCENT.gamma_multiply(flash_alpha));
    }
    // Crisp hairline vertical column divider + horizontal row divider
    ui.painter().line_segment(
        [rect.right_top(), rect.right_bottom()],
        Stroke::new(hl, Color32::from_rgb(0x23, 0x29, 0x38)),
    );
    ui.painter().line_segment(
        [rect.left_bottom(), rect.right_bottom()],
        Stroke::new(hl, BORDER.gamma_multiply(0.75)),
    );
    if is_cursor {
        ui.painter().rect_stroke(
            rect,
            CornerRadius::ZERO,
            Stroke::new(1.5, ACCENT),
            StrokeKind::Inside,
        );
    }

    if is_editing {
        ui.painter().rect_stroke(
            rect,
            CornerRadius::ZERO,
            Stroke::new(1.5, ACCENT),
            StrokeKind::Inside,
        );
    }

    buf.clear();
    if col.col_idx < table.cols.len() {
        table.cell_text(file_row, col.col_idx, buf);
        if table.cell_dirty(file_row, col.col_idx) {
            ui.painter()
                .circle_filled(pos2(rect.right() - 5.0, rect.top() + 5.0), 2.5, AMBER);
        }
    } else {
        buf.push_str(table.extra_text(col.col_idx - table.cols.len(), file_row));
    }

    let trimmed = buf.trim();
    let is_zero_or_empty = trimmed.is_empty()
        || trimmed == "0"
        || trimmed == "0.0"
        || trimmed == "0.00"
        || trimmed == "-1";

    let text_col = if is_zero_or_empty {
        TYPE_ZERO
    } else if col.is_joined {
        TYPE_STRING
    } else if col.type_label == "rich" {
        AMBER
    } else {
        match col.kind {
            Kind::Code => TYPE_CODE,
            Kind::Str | Kind::Text => TYPE_STRING,
            Kind::F32 | Kind::F64 => TYPE_FLOAT,
            Kind::Hex | Kind::Xeh => TYPE_HEX,
            Kind::Nibbles => TYPE_NIBBLES,
            Kind::Raw => TYPE_RAW,
            Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::U64 => TYPE_INT,
        }
    };

    let max_chars = ((rect.width() - 12.0) / 6.6).floor().max(4.0) as usize;
    let truncated = buf.chars().count() > max_chars;
    let display: String = if truncated {
        let mut s: String = buf.chars().take(max_chars.saturating_sub(3).max(1)).collect();
        s.push_str("...");
        s
    } else {
        buf.clone()
    };

    let cell_clip = ui.painter().with_clip_rect(rect.shrink2(vec2(3.0, 0.0)));
    let align_right = col.kind.is_numeric() && !matches!(col.kind, Kind::Xeh);
    if align_right {
        cell_clip.text(
            pos2(rect.right() - 6.0, rect.center().y),
            Align2::RIGHT_CENTER,
            &display,
            FontId::monospace(11.0),
            text_col,
        );
    } else {
        cell_clip.text(
            pos2(rect.left() + 6.0, rect.center().y),
            Align2::LEFT_CENTER,
            &display,
            FontId::monospace(11.0),
            text_col,
        );
    }

    let string_bug = if (col.is_joined || matches!(col.kind, Kind::Str | Kind::Text))
        && !trimmed.is_empty()
    {
        synaptix_parser::health::inspect_string_bug(
            trimmed,
            &col.name,
            col.type_label == "rich",
            is_latin_locale,
        )
    } else {
        None
    };

    if string_bug.is_some() {
        ui.painter().line_segment(
            [
                pos2(rect.left() + 2.0, rect.bottom() - 1.5),
                pos2(rect.right() - 2.0, rect.bottom() - 1.5),
            ],
            Stroke::new(1.5, DANGER),
        );
        ui.painter()
            .circle_filled(pos2(rect.right() - 5.0, rect.top() + 5.0), 2.5, DANGER);
    }

    let resp = ui.interact(
        rect,
        egui::Id::unique(("grid_cell", vr, col_vis_idx)),
        Sense::click_and_drag(),
    );
    if resp.hovered() {
        match (truncated, &string_bug) {
            (true, Some((_, reason))) => {
                resp.clone()
                    .on_hover_text(format!("{}\n\n[String Bug] {}", buf.as_str(), reason));
            }
            (true, None) => {
                resp.clone().on_hover_text(buf.as_str());
            }
            (false, Some((_, reason))) => {
                resp.clone().on_hover_text(format!("[String Bug] {reason}"));
            }
            (false, None) => {}
        }
    }
    if resp.clicked() {
        let shift = ui.input(|i| i.modifiers.shift);
        state.sel_cursor = Some((vr, col_vis_idx));
        if !shift || state.sel_anchor.is_none() {
            state.sel_anchor = Some((vr, col_vis_idx));
        }
        state.editing = None;
    }
    if resp.secondary_clicked() && !is_selected {
        state.sel_anchor = Some((vr, col_vis_idx));
        state.sel_cursor = Some((vr, col_vis_idx));
        state.editing = None;
    }
    if resp.double_clicked() {
        state.sel_anchor = Some((vr, col_vis_idx));
        state.sel_cursor = Some((vr, col_vis_idx));
        state.editing = Some((vr, col_vis_idx));
        state.edit_buf = buf.clone();
        state.edit_err = None;
        state.edit_focus_requested = true;
        state.edit_anchor_pos = Some(rect.left_top());
    }
    resp.context_menu(|ui| {
        draw_grid_context_menu(ui, ws, table, joined, cols, state, action);
    });
}

fn draw_grid_context_menu(
    ui: &mut Ui,
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    cols: &[GridColumn],
    state: &mut GridState,
    action: &mut GridAction,
) {
    if ui.button("Copy Cell(s) (Ctrl+C)").clicked() {
        let count = copy_selection_to_clipboard(ui.ctx(), ws, table, joined, cols, state);
        if count > 0 {
            *action = GridAction::ClipboardNotice(format!("Copied {count} cell(s)"));
        }
        ui.close();
    }
    if ui.button("Copy Full Row(s) (Ctrl+Shift+C)").clicked() {
        state.copy_flash_time = Some(ui.input(|i| i.time));
        ui.ctx().request_repaint();
        *action = GridAction::CopyRows;
        ui.close();
    }
    if ui.button("Paste (Ctrl+V)").clicked() {
        if let Some(text) = clipboard_get_text(ui.ctx()) {
            if !text.is_empty() {
                *action = GridAction::PasteTsv(text);
            }
        }
        ui.close();
    }
    if ui.button("Paste as New Row(s) (Ctrl+Shift+V)").clicked() {
        if let Some(text) = clipboard_get_text(ui.ctx()) {
            if !text.is_empty() {
                *action = GridAction::PasteNewRows(text);
            }
        }
        ui.close();
    }
    if ui.button("Fill Down (Ctrl+D)").clicked() {
        *action = GridAction::FillDown;
        ui.close();
    }
    ui.separator();
    if ui.button("Duplicate Row").clicked() {
        *action = GridAction::DuplicateRow;
        ui.close();
    }
    if ui.button("Insert Row").clicked() {
        *action = GridAction::InsertRow;
        ui.close();
    }
    if ui.button("Delete Row(s)").clicked() {
        *action = GridAction::DeleteRows;
        ui.close();
    }
    ui.separator();
    if ui.button("Inspect Row").clicked() {
        *action = GridAction::InspectRow;
        ui.close();
    }
}

pub fn read_cell_string(
    _ws: &ParserWorkspace,
    table: &Table,
    _joined: &[JoinedColumnMeta],
    file_row: usize,
    col_idx: usize,
) -> String {
    if col_idx < table.cols.len() {
        let mut s = String::new();
        table.cell_text(file_row, col_idx, &mut s);
        s
    } else {
        table
            .extra_text(col_idx - table.cols.len(), file_row)
            .to_string()
    }
}

pub fn validate_cell_str(
    ws: &ParserWorkspace,
    table: &Table,
    joined: &[JoinedColumnMeta],
    col_idx: usize,
    text: &str,
) -> Result<(), String> {
    if col_idx < table.cols.len() {
        table.validate_cell(col_idx, text)
    } else {
        let extra_idx = col_idx - table.cols.len();
        if let Some(meta) = joined.iter().find(|m| m.extra_idx == extra_idx) {
            joins::validate_joined_cell(ws, meta, text)
        } else {
            Err("unknown joined column".into())
        }
    }
}

fn compute_selection_stats(
    _ws: &ParserWorkspace,
    table: &Table,
    _joined: &[JoinedColumnMeta],
    cols: &[GridColumn],
    state: &GridState,
) -> String {
    let Some((r0, r1, c0, c1)) = state.selection_bounds() else {
        return "Ready".into();
    };
    if table.view.is_empty() || cols.is_empty() {
        return "0 rows".into();
    }
    let r1 = r1.min(table.view.len() - 1);
    let c1 = c1.min(cols.len() - 1);
    let mut count = 0usize;
    let mut num_count = 0usize;
    let mut sum = 0.0f64;
    let mut min_v = f64::INFINITY;
    let mut max_v = f64::NEG_INFINITY;
    let mut buf = String::new();

    // Cap stats scan to 5,000 cells to keep UI 60fps on huge selections
    'outer: for vr in r0..=r1 {
        let fr = table.view[vr] as usize;
        for c in c0..=c1 {
            count += 1;
            let col = &cols[c];
            if col.col_idx < table.cols.len() && col.kind.is_numeric() {
                buf.clear();
                table.cell_text(fr, col.col_idx, &mut buf);
                if let Ok(v) = buf.trim().parse::<f64>() {
                    if v.is_finite() {
                        num_count += 1;
                        sum += v;
                        if v < min_v {
                            min_v = v;
                        }
                        if v > max_v {
                            max_v = v;
                        }
                    }
                }
            }
            if count >= 5000 {
                break 'outer;
            }
        }
    }

    if num_count > 1 {
        let avg = sum / num_count as f64;
        format!(
            "Count: {count}  |  Sum: {sum:.2}  |  Avg: {avg:.2}  |  Min: {min_v:.2}  |  Max: {max_v:.2}"
        )
    } else if let Some((cr, cc)) = state.sel_cursor {
        let fr = table.view.get(cr).copied().unwrap_or(0);
        let cname = cols.get(cc).map(|c| c.name.as_str()).unwrap_or("");
        format!("Row {fr} · {cname}  |  Count: {count}")
    } else {
        format!("Count: {count}")
    }
}
