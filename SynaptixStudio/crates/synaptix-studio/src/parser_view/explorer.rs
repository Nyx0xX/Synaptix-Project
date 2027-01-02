use crate::emblems::{hairline, paint_vertical_gradient};
use crate::theme::{
    format_count, pretty_path, short_path, ACCENT, ACCENT_TEXT, ACCENT_TINT, AMBER, BEVEL_TOP,
    BG_CANVAS, BG_CARD, BG_HOVER, BG_PANEL_SUB, BG_SIDEBAR, BORDER, BORDER_LIGHT, DANGER,
    DANGER_DARK, SKY, SKY_TINT, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY,
};
use crate::widgets::{
    paint_animated_chevron, paint_icon, studio_compact_btn, studio_icon_btn, ButtonVariant,
    StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Color32, CornerRadius, CursorIcon, FontId, Id, Layout, Rect,
    RichText, ScrollArea, Sense, Stroke, StrokeKind, Ui,
};
use std::collections::HashSet;
use std::path::PathBuf;
use synaptix_parser::workspace::{SubjectGroup, WsFile};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ExplorerTab {
    Tables,
    Files,
}

pub struct ExplorerState {
    pub tab: ExplorerTab,
    pub search: String,
    pub collapsed_groups: HashSet<String>,
    pub collapsed_file_groups: HashSet<String>,
}

impl Default for ExplorerState {
    fn default() -> Self {
        let mut collapsed_file_groups = HashSet::new();
        collapsed_file_groups.insert("Linked Server".to_string());
        Self {
            tab: ExplorerTab::Tables,
            search: String::new(),
            collapsed_groups: HashSet::new(),
            collapsed_file_groups,
        }
    }
}

pub enum ExplorerAction {
    None,
    SelectTable { doc_path: PathBuf, table_idx: usize },
    OpenFile { path: PathBuf },
    SetLocale(String),
    ToggleUtf8Nd,
}

fn subject_icon(title: &str) -> StudioIcon {
    let low = title.to_ascii_lowercase();
    if low.contains("set") || low.contains("model") || low.contains("resource") {
        StudioIcon::Layers
    } else if low.contains("item") || low.contains("craft") || low.contains("premium") || low.contains("timed") || low.contains("cash") {
        StudioIcon::Cube
    } else if low.contains("character") || low.contains("monster") || low.contains("player") {
        StudioIcon::Users
    } else if low.contains("skill") || low.contains("force") {
        StudioIcon::Spark
    } else if low.contains("quest") || low.contains("event") {
        StudioIcon::Scroll
    } else if low.contains("store") {
        StudioIcon::Store
    } else if low.contains("map") || low.contains("transport") {
        StudioIcon::MapPin
    } else if low.contains("hint") || low.contains("help") {
        StudioIcon::HelpCircle
    } else {
        StudioIcon::Database
    }
}

fn is_locale_file(label: &str) -> bool {
    let low = label.to_ascii_lowercase();
    low.contains('\\')
        || low.contains('/')
        || low.starts_with("nd")
        || low == "hint.edf"
        || low == "uihelp.edf"
}

fn lerp_bg(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    let inv = 1.0 - t;
    Color32::from_rgba_unmultiplied(
        (a.r() as f32 * inv + b.r() as f32 * t).round() as u8,
        (a.g() as f32 * inv + b.g() as f32 * t).round() as u8,
        (a.b() as f32 * inv + b.b() as f32 * t).round() as u8,
        (a.a() as f32 * inv + b.a() as f32 * t).round() as u8,
    )
}

fn subject_color(title: &str) -> Color32 {
    let low = title.to_ascii_lowercase();
    if low.contains("item")
        || low.contains("craft")
        || low.contains("character")
        || low.contains("monster")
        || low.contains("player")
        || low.contains("skill")
        || low.contains("force")
    {
        ACCENT_TEXT
    } else if low.contains("quest")
        || low.contains("event")
        || low.contains("store")
        || low.contains("cash")
        || low.contains("premium")
        || low.contains("timed")
        || low.contains("map")
        || low.contains("transport")
    {
        SKY
    } else {
        TEXT_SECONDARY
    }
}

#[allow(clippy::too_many_arguments)]
pub fn draw_explorer(
    ui: &mut Ui,
    state: &mut ExplorerState,
    catalog: &[SubjectGroup],
    files: &[WsFile],
    locales: &[String],
    current_locale: &str,
    force_utf8_nd: bool,
    active_doc: Option<&PathBuf>,
    active_table: usize,
    root_label: &str,
    folder_side: &str,
) -> ExplorerAction {
    let mut action = ExplorerAction::None;
    let hl = hairline(ui.ctx());

    ui.add_space(8.0);
    // Header + Locale selector
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        ui.label(
            RichText::new("EXPLORER")
                .color(TEXT_MUTED)
                .font(crate::theme::font_bold(10.0)),
        );
        if !folder_side.is_empty() {
            let (side_col, side_bg) = if folder_side == "client" {
                (ACCENT_TEXT, ACCENT_TINT)
            } else {
                (SKY, SKY_TINT)
            };
            egui::Frame::new()
                .fill(side_bg)
                .stroke(Stroke::new(hl, side_col.gamma_multiply(0.45)))
                .corner_radius(CornerRadius::same(3))
                .inner_margin(egui::Margin::symmetric(5, 1))
                .show(ui, |ui| {
                    ui.label(
                        RichText::new(folder_side.to_ascii_uppercase())
                            .color(side_col)
                            .font(crate::theme::font_mono_bold(8.5)),
                    );
                });
        }
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            ui.add_space(6.0);
            if !locales.is_empty() {
                egui::ComboBox::from_id_salt("parser_locale_combo")
                    .width(74.0)
                    .selected_text(RichText::new(current_locale).size(10.5).color(TEXT_PRIMARY))
                    .show_ui(ui, |ui| {
                        for loc in locales {
                            let selected = loc.eq_ignore_ascii_case(current_locale);
                            if ui.selectable_label(selected, loc).clicked() && !selected {
                                action = ExplorerAction::SetLocale(loc.clone());
                            }
                        }
                    });
            }
        });
    });

    if !current_locale.is_empty() {
        let cp_label = if force_utf8_nd {
            "UTF-8"
        } else {
            synaptix_parser::encoding::encoding_for_locale(current_locale).codepage_label()
        };
        ui.horizontal(|ui| {
            ui.add_space(10.0);
            ui.spacing_mut().item_spacing.x = 5.0;
            egui::Frame::new()
                .fill(BG_CANVAS)
                .stroke(Stroke::new(hl, BORDER))
                .corner_radius(CornerRadius::same(4))
                .inner_margin(egui::Margin::symmetric(6, 3))
                .show(ui, |ui| {
                    ui.label(
                        RichText::new(format!("{current_locale} · {cp_label}"))
                            .color(if force_utf8_nd { ACCENT_TEXT } else { TEXT_MUTED })
                            .monospace()
                            .size(9.5),
                    );
                });
            if studio_compact_btn(
                ui,
                Some(StudioIcon::Globe),
                "UTF-8 ND",
                if force_utf8_nd {
                    ButtonVariant::Active
                } else {
                    ButtonVariant::Secondary
                },
                true,
            )
            .on_hover_text("Force UTF-8 encoding for ND*.edf, Hint.edf, UIHelp.edf")
            .clicked()
            {
                action = ExplorerAction::ToggleUtf8Nd;
            }
        });
    }

    if !root_label.is_empty() {
        let clean_full = pretty_path(root_label);
        let clean_short = short_path(root_label);
        ui.horizontal(|ui| {
            ui.add_space(10.0);
            ui.label(
                RichText::new(clean_short)
                    .color(TEXT_MUTED)
                    .size(10.0),
            )
            .on_hover_text(clean_full);
        });
    }

    ui.add_space(6.0);

    // Recessed Carbon segmented control: Tables | Files
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        let track_w = (ui.available_width() - 6.0).max(96.0);
        let track_h = 26.0;
        let pad = 2.0;
        let (track_rect, _) = ui.allocate_exact_size(vec2(track_w, track_h), Sense::hover());
        ui.painter().rect(
            track_rect,
            CornerRadius::same(5),
            BG_SIDEBAR,
            Stroke::new(hl, BORDER),
            StrokeKind::Inside,
        );
        let seg_w = (track_w - pad * 2.0 - 2.0) * 0.5;
        let seg_h = track_h - pad * 2.0;
        for (idx, (tab, icon, label)) in [
            (ExplorerTab::Tables, StudioIcon::Spreadsheet, "Tables"),
            (ExplorerTab::Files, StudioIcon::FolderOpen, "Files"),
        ]
        .into_iter()
        .enumerate()
        {
            let active = state.tab == tab;
            let seg_rect = Rect::from_min_size(
                pos2(
                    track_rect.left() + pad + idx as f32 * (seg_w + 2.0),
                    track_rect.top() + pad,
                ),
                vec2(seg_w, seg_h),
            );
            let seg_id = Id::unique(("explorer_seg_tab", idx));
            let resp = ui.interact(seg_rect, seg_id, Sense::click());
            if resp.hovered() {
                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
            }
            let hover_t = ui.ctx().animate_bool_with_time(seg_id, resp.hovered(), 0.12);
            if active {
                paint_vertical_gradient(ui.painter(), seg_rect, BG_CARD, BG_PANEL_SUB);
                ui.painter().rect_stroke(
                    seg_rect,
                    CornerRadius::same(4),
                    Stroke::new(hl, BORDER_LIGHT),
                    StrokeKind::Inside,
                );
                ui.painter().line_segment(
                    [
                        pos2(seg_rect.left() + 3.0, seg_rect.top() + 0.5),
                        pos2(seg_rect.right() - 3.0, seg_rect.top() + 0.5),
                    ],
                    Stroke::new(hl, BEVEL_TOP),
                );
            } else if hover_t > 0.01 {
                ui.painter().rect_filled(
                    seg_rect,
                    CornerRadius::same(4),
                    lerp_bg(Color32::TRANSPARENT, BG_HOVER, hover_t * 0.65),
                );
            }

            let icon_col = if active {
                ACCENT_TEXT
            } else {
                lerp_bg(TEXT_DIM, TEXT_SECONDARY, hover_t)
            };
            let text_col = if active {
                TEXT_PRIMARY
            } else {
                lerp_bg(TEXT_MUTED, TEXT_PRIMARY, hover_t)
            };
            let galley = ui.painter().layout_no_wrap(
                label.to_string(),
                FontId::proportional(11.0),
                text_col,
            );
            let icon_sz = 12.0;
            let gap = 5.0;
            let content_w = icon_sz + gap + galley.size().x;
            let start_x = seg_rect.center().x - content_w * 0.5;
            paint_icon(
                ui.painter(),
                pos2(start_x + icon_sz * 0.5, seg_rect.center().y),
                icon_sz,
                icon,
                icon_col,
            );
            ui.painter().galley(
                pos2(
                    start_x + icon_sz + gap,
                    seg_rect.center().y - galley.size().y * 0.5,
                ),
                galley,
                text_col,
            );

            if resp.clicked() {
                state.tab = tab;
            }
        }
    });

    ui.add_space(6.0);

    // Search filter box + Clear + Expand All / Collapse All
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        ui.spacing_mut().item_spacing.x = 3.0;
        let has_query = !state.search.is_empty();
        let btns_w = if has_query { 75.0 } else { 50.0 };
        let w = (ui.available_width() - 6.0 - btns_w).max(60.0);
        let te = egui::TextEdit::singleline(&mut state.search)
            .hint_text("Filter tables or files...")
            .desired_width(w)
            .font(FontId::proportional(11.5));
        ui.add(te);
        if has_query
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
            state.search.clear();
        }
        if studio_icon_btn(
            ui,
            StudioIcon::ExpandAll,
            "Expand All",
            false,
            true,
            true,
            22.0,
        )
        .clicked()
        {
            match state.tab {
                ExplorerTab::Tables => state.collapsed_groups.clear(),
                ExplorerTab::Files => state.collapsed_file_groups.clear(),
            }
        }
        if studio_icon_btn(
            ui,
            StudioIcon::CollapseAll,
            "Collapse All",
            false,
            true,
            true,
            22.0,
        )
        .clicked()
        {
            match state.tab {
                ExplorerTab::Tables => {
                    for g in catalog {
                        state.collapsed_groups.insert(g.title.clone());
                    }
                }
                ExplorerTab::Files => {
                    for sec in ["Client", "Locale", "Linked Server"] {
                        state.collapsed_file_groups.insert(sec.to_string());
                    }
                }
            }
        }
    });

    ui.add_space(6.0);
    let div = ui.available_rect_before_wrap();
    ui.painter().line_segment(
        [pos2(div.left(), div.top()), pos2(div.right(), div.top())],
        Stroke::new(hl, BORDER),
    );
    ui.add_space(4.0);

    let needle = state.search.trim().to_ascii_lowercase();

    ScrollArea::vertical()
        .id_salt("parser_explorer_scroll")
        .auto_shrink([false, false])
        .show(ui, |ui| {
            ui.set_min_width(ui.available_width());
            match state.tab {
                ExplorerTab::Tables => {
                    if catalog.is_empty() {
                        ui.add_space(16.0);
                        ui.horizontal(|ui| {
                            ui.add_space(12.0);
                            ui.label(
                                RichText::new("No workspace loaded.\nDrop a GameData folder or click Open Folder.")
                                    .color(TEXT_DIM)
                                    .size(11.0),
                            );
                        });
                    } else {
                        for (group_idx, group) in catalog.iter().enumerate() {
                            let matching_tables: Vec<_> = group
                                .tables
                                .iter()
                                .filter(|t| {
                                    needle.is_empty()
                                        || t.name.to_ascii_lowercase().contains(&needle)
                                        || group.title.to_ascii_lowercase().contains(&needle)
                                })
                                .collect();
                            let matching_server: Vec<_> = group
                                .server_only_files
                                .iter()
                                .filter(|f| {
                                    needle.is_empty()
                                        || f.label.to_ascii_lowercase().contains(&needle)
                                })
                                .collect();

                            if matching_tables.is_empty() && matching_server.is_empty() {
                                continue;
                            }

                            if group_idx > 0 {
                                let sep = ui.available_rect_before_wrap();
                                ui.painter().line_segment(
                                    [
                                        pos2(sep.left() + 8.0, sep.top()),
                                        pos2(sep.right() - 8.0, sep.top()),
                                    ],
                                    Stroke::new(hl, BORDER.gamma_multiply(0.6)),
                                );
                            }

                            let collapsed =
                                needle.is_empty() && state.collapsed_groups.contains(&group.title);
                            let expanded = !collapsed;

                            let (hdr_rect, hdr_resp) = ui.allocate_exact_size(
                                vec2(ui.available_width(), 24.0),
                                Sense::click(),
                            );
                            if hdr_resp.hovered() {
                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                            }
                            let hdr_hover_t = ui.ctx().animate_bool_with_time(
                                Id::unique(("exp_grp_hov", &group.title)),
                                hdr_resp.hovered(),
                                0.14,
                            );
                            if hdr_hover_t > 0.001 {
                                ui.painter().rect_filled(
                                    hdr_rect,
                                    CornerRadius::ZERO,
                                    lerp_bg(Color32::TRANSPARENT, BG_HOVER, hdr_hover_t),
                                );
                            }
                            let open_t = ui.ctx().animate_bool_with_time(
                                Id::unique(("exp_grp_open", &group.title)),
                                expanded,
                                0.14,
                            );
                            paint_animated_chevron(
                                ui.painter(),
                                pos2(hdr_rect.left() + 11.0, hdr_rect.center().y),
                                open_t,
                                TEXT_MUTED,
                            );
                            let cat_col = subject_color(&group.title);
                            paint_icon(
                                ui.painter(),
                                pos2(hdr_rect.left() + 24.0, hdr_rect.center().y),
                                11.5,
                                subject_icon(&group.title),
                                cat_col,
                            );
                            ui.painter().text(
                                pos2(hdr_rect.left() + 35.0, hdr_rect.center().y),
                                egui::Align2::LEFT_CENTER,
                                group.title.to_ascii_uppercase(),
                                FontId::proportional(9.5),
                                TEXT_SECONDARY,
                            );
                            let total_in_group = matching_tables.len() + matching_server.len();
                            ui.painter().text(
                                pos2(hdr_rect.right() - 10.0, hdr_rect.center().y),
                                egui::Align2::RIGHT_CENTER,
                                format!("{}", total_in_group),
                                FontId::monospace(9.5),
                                TEXT_DIM,
                            );
                            if hdr_resp.clicked() {
                                if collapsed {
                                    state.collapsed_groups.remove(&group.title);
                                } else {
                                    state.collapsed_groups.insert(group.title.clone());
                                }
                            }

                            if expanded {
                                for tbl in matching_tables {
                                    let is_active = active_doc
                                        .is_some_and(|p| p == &tbl.doc_path)
                                        && active_table == tbl.table_idx;
                                    let (row_rect, row_resp) = ui.allocate_exact_size(
                                        vec2(ui.available_width(), 22.0),
                                        Sense::click(),
                                    );
                                    if row_resp.hovered() {
                                        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                    }
                                    let row_hover_t = ui.ctx().animate_bool_with_time(
                                        Id::unique(("exp_tbl_hov", &tbl.doc_path, tbl.table_idx)),
                                        row_resp.hovered(),
                                        0.14,
                                    );
                                    if is_active {
                                        ui.painter().rect_filled(
                                            row_rect,
                                            CornerRadius::ZERO,
                                            ACCENT_TINT,
                                        );
                                        ui.painter().rect_filled(
                                            Rect::from_min_size(
                                                row_rect.left_top(),
                                                vec2(2.0, row_rect.height()),
                                            ),
                                            CornerRadius::ZERO,
                                            ACCENT,
                                        );
                                    } else if row_hover_t > 0.001 {
                                        ui.painter().rect_filled(
                                            row_rect,
                                            CornerRadius::ZERO,
                                            lerp_bg(Color32::TRANSPARENT, BG_HOVER, row_hover_t),
                                        );
                                    }

                                    let name_col = if is_active {
                                        Color32::WHITE
                                    } else if tbl.is_raw {
                                        AMBER
                                    } else {
                                        TEXT_PRIMARY
                                    };
                                    ui.painter().text(
                                        pos2(row_rect.left() + 26.0, row_rect.center().y),
                                        egui::Align2::LEFT_CENTER,
                                        &tbl.name,
                                        FontId::proportional(11.0),
                                        name_col,
                                    );

                                    let mut right_x = row_rect.right() - 8.0;
                                    if tbl.missing_server_count > 0 {
                                        let pill_text = format!("!{}", tbl.missing_server_count);
                                        let g = ui.painter().layout_no_wrap(
                                            pill_text,
                                            FontId::monospace(9.0),
                                            DANGER,
                                        );
                                        let pw = g.size().x + 8.0;
                                        let prect = Rect::from_min_size(
                                            pos2(right_x - pw, row_rect.center().y - 7.0),
                                            vec2(pw, 14.0),
                                        );
                                        ui.painter().rect(
                                            prect,
                                            CornerRadius::same(3),
                                            DANGER_DARK,
                                            Stroke::new(hl, DANGER),
                                            StrokeKind::Inside,
                                        );
                                        ui.painter().galley(
                                            pos2(prect.left() + 4.0, prect.center().y - g.size().y * 0.5),
                                            g,
                                            DANGER,
                                        );
                                        right_x -= pw + 4.0;
                                    }

                                    let cnt_text = format_count(tbl.row_count);
                                    let cnt_col = if is_active { ACCENT_TEXT } else { TEXT_DIM };
                                    let cnt_g = ui.painter().layout_no_wrap(
                                        cnt_text,
                                        FontId::monospace(9.5),
                                        cnt_col,
                                    );
                                    let badge_w = cnt_g.size().x + 8.0;
                                    let badge_rect = Rect::from_min_size(
                                        pos2(right_x - badge_w, row_rect.center().y - 7.0),
                                        vec2(badge_w, 14.0),
                                    );
                                    ui.painter().rect(
                                        badge_rect,
                                        CornerRadius::same(3),
                                        if is_active {
                                            BG_CANVAS
                                        } else {
                                            BG_SIDEBAR.gamma_multiply(0.85)
                                        },
                                        Stroke::new(
                                            hl,
                                            if is_active {
                                                ACCENT.gamma_multiply(0.45)
                                            } else {
                                                BORDER.gamma_multiply(0.75)
                                            },
                                        ),
                                        StrokeKind::Inside,
                                    );
                                    ui.painter().galley(
                                        pos2(
                                            badge_rect.center().x - cnt_g.size().x * 0.5,
                                            badge_rect.center().y - cnt_g.size().y * 0.5,
                                        ),
                                        cnt_g,
                                        cnt_col,
                                    );

                                    if row_resp.clicked() {
                                        action = ExplorerAction::SelectTable {
                                            doc_path: tbl.doc_path.clone(),
                                            table_idx: tbl.table_idx,
                                        };
                                    }
                                }

                                for sf in matching_server {
                                    let is_active = active_doc.is_some_and(|p| p == &sf.path);
                                    let (row_rect, row_resp) = ui.allocate_exact_size(
                                        vec2(ui.available_width(), 22.0),
                                        Sense::click(),
                                    );
                                    if row_resp.hovered() {
                                        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                        ui.painter().rect_filled(
                                            row_rect,
                                            CornerRadius::ZERO,
                                            BG_HOVER,
                                        );
                                    }
                                    if is_active {
                                        ui.painter().rect_filled(
                                            row_rect,
                                            CornerRadius::ZERO,
                                            ACCENT_TINT,
                                        );
                                        ui.painter().rect_filled(
                                            Rect::from_min_size(
                                                row_rect.left_top(),
                                                vec2(2.0, row_rect.height()),
                                            ),
                                            CornerRadius::ZERO,
                                            ACCENT,
                                        );
                                    }
                                    let short_lbl = sf
                                        .path
                                        .file_name()
                                        .and_then(|n| n.to_str())
                                        .unwrap_or(&sf.label);
                                    ui.painter().text(
                                        pos2(row_rect.left() + 26.0, row_rect.center().y),
                                        egui::Align2::LEFT_CENTER,
                                        short_lbl,
                                        FontId::proportional(10.5),
                                        TEXT_MUTED,
                                    );
                                    ui.painter().text(
                                        pos2(row_rect.right() - 8.0, row_rect.center().y),
                                        egui::Align2::RIGHT_CENTER,
                                        "SRV",
                                        FontId::proportional(9.0),
                                        SKY,
                                    );
                                    if row_resp.clicked() {
                                        action = ExplorerAction::OpenFile {
                                            path: sf.path.clone(),
                                        };
                                    }
                                }
                            }
                        }
                    }
                }
                ExplorerTab::Files => {
                    let client_files: Vec<&WsFile> = files
                        .iter()
                        .filter(|f| !f.linked && !is_locale_file(&f.label))
                        .filter(|f| {
                            needle.is_empty() || f.label.to_ascii_lowercase().contains(&needle)
                        })
                        .collect();
                    let locale_files: Vec<&WsFile> = files
                        .iter()
                        .filter(|f| !f.linked && is_locale_file(&f.label))
                        .filter(|f| {
                            needle.is_empty() || f.label.to_ascii_lowercase().contains(&needle)
                        })
                        .collect();
                    let linked_files: Vec<&WsFile> = files
                        .iter()
                        .filter(|f| f.linked)
                        .filter(|f| {
                            needle.is_empty() || f.label.to_ascii_lowercase().contains(&needle)
                        })
                        .collect();

                    let sections: [(&str, StudioIcon, Color32, Vec<&WsFile>); 3] = [
                        ("Client", StudioIcon::FolderOpen, ACCENT_TEXT, client_files),
                        ("Locale", StudioIcon::Globe, SKY, locale_files),
                        ("Linked Server", StudioIcon::Link, TEXT_SECONDARY, linked_files),
                    ];

                    for (sec_idx, (sec_name, sec_icon, sec_col, sec_files)) in
                        sections.into_iter().enumerate()
                    {
                        if sec_files.is_empty() {
                            continue;
                        }
                        if sec_idx > 0 {
                            let sep = ui.available_rect_before_wrap();
                            ui.painter().line_segment(
                                [
                                    pos2(sep.left() + 8.0, sep.top()),
                                    pos2(sep.right() - 8.0, sep.top()),
                                ],
                                Stroke::new(hl, BORDER.gamma_multiply(0.6)),
                            );
                        }
                        let collapsed =
                            needle.is_empty() && state.collapsed_file_groups.contains(sec_name);
                        let expanded = !collapsed;
                        let (hdr_rect, hdr_resp) = ui.allocate_exact_size(
                            vec2(ui.available_width(), 24.0),
                            Sense::click(),
                        );
                        if hdr_resp.hovered() {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                        }
                        let hdr_hover_t = ui.ctx().animate_bool_with_time(
                            Id::unique(("exp_file_sec_hov", sec_name)),
                            hdr_resp.hovered(),
                            0.14,
                        );
                        if hdr_hover_t > 0.001 {
                            ui.painter().rect_filled(
                                hdr_rect,
                                CornerRadius::ZERO,
                                lerp_bg(Color32::TRANSPARENT, BG_HOVER, hdr_hover_t),
                            );
                        }
                        let open_t = ui.ctx().animate_bool_with_time(
                            Id::unique(("exp_file_sec_open", sec_name)),
                            expanded,
                            0.14,
                        );
                        paint_animated_chevron(
                            ui.painter(),
                            pos2(hdr_rect.left() + 11.0, hdr_rect.center().y),
                            open_t,
                            TEXT_MUTED,
                        );
                        paint_icon(
                            ui.painter(),
                            pos2(hdr_rect.left() + 24.0, hdr_rect.center().y),
                            11.5,
                            sec_icon,
                            sec_col,
                        );
                        ui.painter().text(
                            pos2(hdr_rect.left() + 35.0, hdr_rect.center().y),
                            egui::Align2::LEFT_CENTER,
                            sec_name.to_ascii_uppercase(),
                            FontId::proportional(9.5),
                            TEXT_SECONDARY,
                        );
                        ui.painter().text(
                            pos2(hdr_rect.right() - 10.0, hdr_rect.center().y),
                            egui::Align2::RIGHT_CENTER,
                            format!("{}", sec_files.len()),
                            FontId::monospace(9.5),
                            TEXT_DIM,
                        );
                        if hdr_resp.clicked() {
                            if collapsed {
                                state.collapsed_file_groups.remove(sec_name);
                            } else {
                                state.collapsed_file_groups.insert(sec_name.to_string());
                            }
                        }
                        if expanded {
                            for f in sec_files {
                                if let Some(act) = draw_file_row(ui, f, active_doc) {
                                    action = act;
                                }
                            }
                        }
                    }
                }
            }
        });

    action
}

fn draw_file_row(
    ui: &mut Ui,
    f: &WsFile,
    active_doc: Option<&PathBuf>,
) -> Option<ExplorerAction> {
    let is_active = active_doc.is_some_and(|p| p == &f.path);
    let (rect, resp) = ui.allocate_exact_size(vec2(ui.available_width(), 22.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(
        Id::unique(("exp_file_hov", &f.path)),
        resp.hovered(),
        0.14,
    );
    if is_active {
        ui.painter()
            .rect_filled(rect, CornerRadius::ZERO, ACCENT_TINT);
        ui.painter().rect_filled(
            Rect::from_min_size(rect.left_top(), vec2(2.0, rect.height())),
            CornerRadius::ZERO,
            ACCENT,
        );
    } else if hover_t > 0.001 {
        ui.painter()
            .rect_filled(rect, CornerRadius::ZERO, lerp_bg(Color32::TRANSPARENT, BG_HOVER, hover_t));
    }
    let col = if f.error.is_some() {
        DANGER
    } else if is_active {
        Color32::WHITE
    } else {
        TEXT_PRIMARY
    };
    let ico_col = if f.error.is_some() {
        DANGER
    } else if is_active {
        ACCENT_TEXT
    } else {
        TEXT_DIM
    };
    paint_icon(
        ui.painter(),
        pos2(rect.left() + 18.0, rect.center().y),
        11.0,
        StudioIcon::FileCode,
        ico_col,
    );
    ui.painter().text(
        pos2(rect.left() + 28.0, rect.center().y),
        egui::Align2::LEFT_CENTER,
        &f.label,
        FontId::proportional(11.0),
        col,
    );
    let kb = f.size.div_ceil(1024);
    ui.painter().text(
        pos2(rect.right() - 8.0, rect.center().y),
        egui::Align2::RIGHT_CENTER,
        format!("{}K", kb),
        FontId::monospace(9.5),
        TEXT_DIM,
    );
    if let Some(ref err) = f.error {
        resp.clone().on_hover_text(err);
    }
    if resp.clicked() {
        Some(ExplorerAction::OpenFile {
            path: f.path.clone(),
        })
    } else {
        None
    }
}
