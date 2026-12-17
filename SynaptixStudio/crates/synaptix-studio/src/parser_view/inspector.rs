use crate::emblems::{hairline, paint_vertical_gradient};
use crate::theme::{
    ACCENT, ACCENT_TINT, AMBER, BEVEL_TOP, BG_BTN_ALT, BG_CANVAS, BG_CARD, BG_HOVER, BG_PANEL_SUB,
    BORDER, BORDER_LIGHT, DANGER, DANGER_DARK, SKY, SUCCESS, SUCCESS_DARK, TEXT_BLUE, TEXT_DIM,
    TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY, TYPE_CODE, TYPE_FLOAT, TYPE_HEX, TYPE_INT,
    TYPE_NIBBLES, TYPE_RAW, TYPE_STRING, TYPE_ZERO,
};
use crate::widgets::{
    modal_close_btn, paint_animated_chevron, paint_icon, studio_compact_btn, studio_icon_btn,
    ButtonVariant, StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Id, Layout, Rect,
    RichText, ScrollArea, Sense, Stroke, StrokeKind, Ui,
};
use std::path::PathBuf;
use synaptix_parser::codec::Kind;
use synaptix_parser::inspector::RowInspection;

#[derive(Default)]
pub struct InspectorState {
    pub open: bool,
    pub edit_col: Option<usize>,
    pub edit_buf: String,
    pub edit_err: Option<String>,
    pub edit_focus_requested: bool,
    pub raw_expanded: bool,
    pub visual_collapsed: bool,
    pub relations_collapsed: bool,
    pub fields_collapsed: bool,
    pub linked_collapsed: bool,
    pub raw_collapsed: bool,
}

pub enum InspectorAction {
    None,
    Close,
    SelectCol(usize),
    CommitField {
        col: usize,
        value: String,
    },
    ApplyServerValue {
        col: usize,
        value: String,
    },
    JumpToRecord {
        doc_path: PathBuf,
        table_idx: usize,
        file_row: usize,
    },
    JumpToSpriteStudio {
        sheet_idx: usize,
        cell_idx: usize,
    },
}

pub fn draw_inspector(
    ui: &mut Ui,
    state: &mut InspectorState,
    inspection: Option<&RowInspection>,
    active_col: usize,
    encoding: synaptix_parser::encoding::TextEncoding,
    icon_tex: Option<&egui::TextureHandle>,
    can_jump_sprite: bool,
) -> InspectorAction {
    let mut action = InspectorAction::None;
    let hl = hairline(ui.ctx());

    ui.add_space(6.0);
    // Header bar
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        let (ic_rect, _) = ui.allocate_exact_size(vec2(14.0, 14.0), Sense::hover());
        paint_icon(ui.painter(), ic_rect.center(), 12.5, StudioIcon::Inspector, ACCENT);
        ui.label(
            RichText::new("I N S P E C T O R")
                .color(ACCENT)
                .size(9.5)
                .strong(),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            ui.add_space(8.0);
            if modal_close_btn(ui, "inspector_close_btn").clicked() {
                action = InspectorAction::Close;
            }
            if studio_icon_btn(
                ui,
                StudioIcon::CollapseAll,
                "Collapse All Sections",
                false,
                false,
                true,
                20.0,
            )
            .clicked()
            {
                state.visual_collapsed = true;
                state.relations_collapsed = true;
                state.fields_collapsed = true;
                state.linked_collapsed = true;
                state.raw_collapsed = true;
            }
            if studio_icon_btn(
                ui,
                StudioIcon::ExpandAll,
                "Expand All Sections",
                false,
                false,
                true,
                20.0,
            )
            .clicked()
            {
                state.visual_collapsed = false;
                state.relations_collapsed = false;
                state.fields_collapsed = false;
                state.linked_collapsed = false;
                state.raw_collapsed = false;
            }
        });
    });

    let Some(insp) = inspection else {
        ui.add_space(20.0);
        ui.horizontal(|ui| {
            ui.add_space(12.0);
            ui.label(
                RichText::new("Select a row in the grid to inspect its fields, relations, linked records, and raw bytes.")
                    .color(TEXT_DIM)
                    .size(11.5),
            );
        });
        return action;
    };

    // Row Title & Subtitle
    ui.horizontal(|ui| {
        ui.add_space(10.0);
        ui.vertical(|ui| {
            ui.label(
                RichText::new(&insp.title)
                    .color(TYPE_STRING)
                    .size(13.5)
                    .strong(),
            );
            ui.label(RichText::new(&insp.subtitle).color(TEXT_MUTED).size(10.0));
        });
    });

    ui.add_space(6.0);
    let div = ui.available_rect_before_wrap();
    ui.painter().line_segment(
        [pos2(div.left(), div.top()), pos2(div.right(), div.top())],
        Stroke::new(hl, BORDER),
    );

    ScrollArea::vertical()
        .id_salt("parser_inspector_scroll")
        .auto_shrink([false, false])
        .show(ui, |ui| {
            ui.set_min_width(ui.available_width());
            ui.add_space(6.0);

            // 0. Visual & 3D Asset Preview Card
            if let Some(ref vis) = insp.item_visual {
                if draw_inspector_section_hdr(
                    ui,
                    "insp_sec_visual",
                    "VISUAL & 3D ASSET",
                    ACCENT,
                    &mut state.visual_collapsed,
                ) {
                    let vis_resp = egui::Frame::new()
                        .fill(BG_CARD)
                        .stroke(Stroke::new(hl, BORDER_LIGHT))
                        .corner_radius(CornerRadius::same(6))
                        .inner_margin(egui::Margin::symmetric(10, 8))
                        .show(ui, |ui| {
                            ui.set_min_width(ui.available_width());
                            ui.horizontal(|ui| {
                                // Left: 64x64 Icon Frame
                                let (icon_box, _) =
                                    ui.allocate_exact_size(vec2(64.0, 64.0), Sense::hover());
                                ui.painter().rect(
                                    icon_box,
                                    CornerRadius::same(5),
                                    BG_CANVAS,
                                    Stroke::new(hl, BORDER_LIGHT),
                                    StrokeKind::Inside,
                                );
                                if let Some(tex) = icon_tex {
                                    ui.painter().image(
                                        tex.id(),
                                        icon_box.shrink(2.0),
                                        Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
                                        Color32::WHITE,
                                    );
                                } else {
                                    ui.painter().text(
                                        icon_box.center(),
                                        Align2::CENTER_CENTER,
                                        "No Icon",
                                        FontId::proportional(9.5),
                                        TEXT_DIM,
                                    );
                                }

                                ui.add_space(8.0);
                                ui.vertical(|ui| {
                                    ui.horizontal(|ui| {
                                        ui.label(
                                            RichText::new(format!("Model: 0x{}", vis.model_hex))
                                                .color(TYPE_HEX)
                                                .monospace()
                                                .size(10.5)
                                                .strong(),
                                        );
                                        let (res_lbl, res_fg, res_bg) = if vis.resource_found {
                                            ("Resource OK", SUCCESS, SUCCESS_DARK)
                                        } else {
                                            ("Missing Res", AMBER, Color32::from_rgb(0x3a, 0x2d, 0x18))
                                        };
                                        egui::Frame::new()
                                            .fill(res_bg)
                                            .corner_radius(CornerRadius::same(3))
                                            .inner_margin(egui::Margin::symmetric(5, 1))
                                            .show(ui, |ui| {
                                                ui.label(
                                                    RichText::new(res_lbl)
                                                        .color(res_fg)
                                                        .size(9.0)
                                                        .strong(),
                                                );
                                            });
                                    });
                                    let icon_desc = match (vis.icon_id, vis.icon_sheet, vis.icon_local_idx) {
                                        (Some(iid), Some(s), Some(l)) => {
                                            format!("Icon #{iid} · Sheet #{s} · Slot #{l}")
                                        }
                                        (Some(iid), _, _) => format!("Icon #{iid} (Unmapped)"),
                                        _ => "No Icon ID".to_string(),
                                    };
                                    ui.label(RichText::new(icon_desc).color(SKY).size(10.0));
                                    if let Some(ref mf) = vis.mesh_file {
                                        let full_mesh = match &vis.mesh_path {
                                            Some(p) => format!("{p}{mf}"),
                                            None => mf.clone(),
                                        };
                                        ui.add(
                                            egui::Label::new(
                                                RichText::new(format!("Mesh: {full_mesh}"))
                                                    .color(TEXT_SECONDARY)
                                                    .monospace()
                                                    .size(9.5),
                                            )
                                            .truncate(),
                                        )
                                        .on_hover_text(full_mesh);
                                    }
                                    if let Some(ref tp) = vis.texture_path {
                                        ui.add(
                                            egui::Label::new(
                                                RichText::new(format!("Tex:  {tp}"))
                                                    .color(TEXT_MUTED)
                                                    .monospace()
                                                    .size(9.5),
                                            )
                                            .truncate(),
                                        )
                                        .on_hover_text(tp);
                                    }
                                    if can_jump_sprite {
                                        if let (Some(sheet), Some(slot)) =
                                            (vis.icon_sheet, vis.icon_local_idx)
                                        {
                                            ui.add_space(3.0);
                                            if studio_compact_btn(
                                                ui,
                                                Some(StudioIcon::ExternalLink),
                                                "Open in Sprite Studio",
                                                ButtonVariant::AccentSubtle,
                                                true,
                                            )
                                            .clicked()
                                            {
                                                action = InspectorAction::JumpToSpriteStudio {
                                                    sheet_idx: sheet,
                                                    cell_idx: slot as usize,
                                                };
                                            }
                                        }
                                    }
                                });
                            });
                        });
                    let vr = vis_resp.response.rect;
                    ui.painter().line_segment(
                        [
                            pos2(vr.left() + 5.0, vr.top() + 1.0),
                            pos2(vr.right() - 5.0, vr.top() + 1.0),
                        ],
                        Stroke::new(1.0, BEVEL_TOP),
                    );
                }
                ui.add_space(8.0);
            }

            // 1. Full-width Relation / Formula Card
            if !insp.relations.writes.is_empty() || !insp.relations.feeds.is_empty() {
                if draw_inspector_section_hdr(
                    ui,
                    "insp_sec_relations",
                    "RELATIONS & FORMULA",
                    SKY,
                    &mut state.relations_collapsed,
                ) {
                    let rel_resp = egui::Frame::new()
                        .fill(BG_CARD)
                        .stroke(Stroke::new(hl, BORDER_LIGHT))
                        .corner_radius(CornerRadius::same(6))
                        .inner_margin(egui::Margin::symmetric(10, 8))
                        .show(ui, |ui| {
                            ui.set_min_width(ui.available_width());
                            for w in &insp.relations.writes {
                                ui.label(
                                    RichText::new(&w.formula)
                                        .color(TEXT_BLUE)
                                        .monospace()
                                        .size(10.5),
                                );
                                if let Some(ref exp) = w.expected {
                                    ui.horizontal(|ui| {
                                        let is_match = w.holds == Some(true);
                                        let (badge_txt, badge_fg, badge_bg) = if is_match {
                                            ("Match", SUCCESS, SUCCESS_DARK)
                                        } else {
                                            ("Drift", AMBER, Color32::from_rgb(0x3a, 0x2d, 0x18))
                                        };
                                        egui::Frame::new()
                                            .fill(badge_bg)
                                            .corner_radius(CornerRadius::same(3))
                                            .inner_margin(egui::Margin::symmetric(5, 1))
                                            .show(ui, |ui| {
                                                ui.label(
                                                    RichText::new(badge_txt)
                                                        .color(badge_fg)
                                                        .size(9.5)
                                                        .strong(),
                                                );
                                            });
                                        ui.label(
                                            RichText::new(format!("Expected: {exp}"))
                                                .color(if is_match { SUCCESS } else { AMBER })
                                                .monospace()
                                                .size(10.5),
                                        );
                                        if !is_match {
                                            if studio_compact_btn(
                                                ui,
                                                Some(StudioIcon::Sync),
                                                "Apply",
                                                ButtonVariant::AccentSubtle,
                                                true,
                                            )
                                            .clicked()
                                            {
                                                action = InspectorAction::ApplyServerValue {
                                                    col: active_col,
                                                    value: exp.clone(),
                                                };
                                            }
                                        }
                                    });
                                }
                                if let Some(ref err) = w.error {
                                    ui.label(RichText::new(err).color(DANGER).size(10.0));
                                }
                            }
                            if !insp.relations.feeds.is_empty() {
                                ui.add_space(2.0);
                                ui.label(
                                    RichText::new(format!(
                                        "Feeds {} client column(s):",
                                        insp.relations.feeds.len()
                                    ))
                                    .color(TEXT_MUTED)
                                    .size(10.0),
                                );
                                for f in insp.relations.feeds.iter().take(6) {
                                    let tgt = f
                                        .target
                                        .as_ref()
                                        .map(|(_, t, c)| format!("{t}.{c}"))
                                        .unwrap_or_default();
                                    ui.label(
                                        RichText::new(format!(
                                            "  {} -> {} ({})",
                                            f.kind, tgt, f.formula
                                        ))
                                        .color(TEXT_PRIMARY)
                                        .size(10.0),
                                    );
                                }
                            }
                        });
                    let rr = rel_resp.response.rect;
                    ui.painter().line_segment(
                        [
                            pos2(rr.left() + 5.0, rr.top() + 1.0),
                            pos2(rr.right() - 5.0, rr.top() + 1.0),
                        ],
                        Stroke::new(1.0, BEVEL_TOP),
                    );
                }
                ui.add_space(8.0);
            }

            // 2. Sleek 2-Column Property-Sheet Rows (25px compact rows)
            let fields_open = draw_inspector_section_hdr(
                ui,
                "insp_sec_fields",
                &format!("FIELDS ({})", insp.fields.len()),
                TEXT_MUTED,
                &mut state.fields_collapsed,
            );
            if fields_open {
                ui.add_space(2.0);
                for field in &insp.fields {
                    let is_active = field.col == active_col;
                    let is_editing = state.edit_col == Some(field.col);
                    let row_bg = if is_active {
                        ACCENT_TINT
                    } else {
                        Color32::TRANSPARENT
                    };
                    let avail_w = ui.available_width();

                    if is_editing {
                        let is_multiline = matches!(field.kind, Kind::Text)
                            || field.rich_runs.is_some()
                            || state.edit_buf.contains('\n');
                        let limit = super::grid::evaluate_field_limit(
                            field.kind,
                            field.size,
                            &field.type_label,
                            &state.edit_buf,
                            encoding,
                        );
                        let frame_resp = egui::Frame::new()
                            .fill(ACCENT_TINT)
                            .inner_margin(egui::Margin::symmetric(8, 6))
                            .show(ui, |ui| {
                                ui.set_min_width(ui.available_width());
                                ui.horizontal(|ui| {
                                    ui.label(
                                        RichText::new(&field.name)
                                            .color(TEXT_PRIMARY)
                                            .size(11.0)
                                            .strong(),
                                    );
                                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                        ui.label(
                                            RichText::new(&field.type_label)
                                                .color(TEXT_DIM)
                                                .monospace()
                                                .size(9.5),
                                        );
                                    });
                                });
                                let te_w = ui.available_width();
                                let te = if is_multiline {
                                    egui::TextEdit::multiline(&mut state.edit_buf)
                                        .desired_width(te_w)
                                        .desired_rows(4)
                                        .font(FontId::monospace(11.0))
                                } else {
                                    egui::TextEdit::singleline(&mut state.edit_buf)
                                        .desired_width(te_w)
                                        .font(FontId::monospace(11.0))
                                };
                                let resp = ui.add(te);
                                if state.edit_focus_requested {
                                    resp.request_focus();
                                    state.edit_focus_requested = false;
                                }
                                if resp.changed() {
                                    state.edit_err = None;
                                }

                                if limit.max_bytes.is_some() {
                                    ui.add_space(3.0);
                                    let (bar_rect, _) = ui.allocate_exact_size(
                                        vec2(ui.available_width(), 3.0),
                                        Sense::hover(),
                                    );
                                    ui.painter().rect_filled(
                                        bar_rect,
                                        CornerRadius::same(2),
                                        BG_CANVAS,
                                    );
                                    let fill_col = if limit.is_over {
                                        DANGER
                                    } else if limit.is_warn {
                                        AMBER
                                    } else {
                                        SUCCESS
                                    };
                                    let fill_w =
                                        (bar_rect.width() * limit.ratio.clamp(0.0, 1.0)).max(2.0);
                                    ui.painter().rect_filled(
                                        Rect::from_min_size(
                                            bar_rect.min,
                                            vec2(fill_w, bar_rect.height()),
                                        ),
                                        CornerRadius::same(2),
                                        fill_col,
                                    );
                                }

                                let lbl_col = if limit.is_over {
                                    DANGER
                                } else if limit.is_warn {
                                    AMBER
                                } else {
                                    TEXT_MUTED
                                };
                                ui.label(
                                    RichText::new(&limit.label)
                                        .color(lbl_col)
                                        .monospace()
                                        .size(9.5),
                                );
                                ui.label(RichText::new(&limit.hint).color(TEXT_DIM).size(9.0));

                                if matches!(field.kind, Kind::Str | Kind::Text)
                                    && !state.edit_buf.trim().is_empty()
                                {
                                    if let Some((bug_kind, reason)) =
                                        synaptix_parser::health::inspect_string_bug(
                                            state.edit_buf.trim(),
                                            &field.name,
                                            field.rich_runs.is_some(),
                                            true,
                                        )
                                    {
                                        ui.label(
                                            RichText::new(format!("[{}] {}", bug_kind.label(), reason))
                                                .color(AMBER)
                                                .size(9.5),
                                        );
                                    }
                                }

                                if let Some(ref err) = state.edit_err {
                                    ui.label(RichText::new(err).color(DANGER).size(10.0));
                                }

                                ui.add_space(4.0);
                                let mut save_now = false;
                                let mut cancel_now = false;
                                ui.horizontal(|ui| {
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
                                            cancel_now = true;
                                        }
                                        let can_save = !limit.is_over;
                                        if studio_compact_btn(
                                            ui,
                                            Some(StudioIcon::Check),
                                            "Save",
                                            ButtonVariant::Primary,
                                            can_save,
                                        )
                                        .clicked()
                                        {
                                            save_now = true;
                                        }
                                    });
                                });
                                let ctrl = ui.input(|i| i.modifiers.ctrl || i.modifiers.command);
                                if ui.input(|i| i.key_pressed(egui::Key::Escape)) {
                                    cancel_now = true;
                                } else if (!is_multiline && ui.input(|i| i.key_pressed(egui::Key::Enter)))
                                    || (is_multiline
                                        && ctrl
                                        && ui.input(|i| i.key_pressed(egui::Key::Enter)))
                                {
                                    save_now = !limit.is_over;
                                }

                                if cancel_now {
                                    state.edit_col = None;
                                    state.edit_err = None;
                                } else if save_now {
                                    action = InspectorAction::CommitField {
                                        col: field.col,
                                        value: state.edit_buf.clone(),
                                    };
                                    state.edit_col = None;
                                }
                            });
                        let r = frame_resp.response.rect;
                        ui.painter().rect_filled(
                            egui::Rect::from_min_size(r.min, vec2(2.0, r.height())),
                            CornerRadius::ZERO,
                            ACCENT,
                        );
                    } else {
                        let row_h = 25.0;
                        let (rect, resp) =
                            ui.allocate_exact_size(vec2(avail_w, row_h), Sense::click());
                        if resp.hovered() {
                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                        }
                        let bg = if is_active {
                            row_bg
                        } else if resp.hovered() {
                            BG_HOVER
                        } else {
                            Color32::TRANSPARENT
                        };
                        if bg != Color32::TRANSPARENT {
                            ui.painter().rect_filled(rect, CornerRadius::ZERO, bg);
                        }
                        if is_active {
                            ui.painter().rect_filled(
                                egui::Rect::from_min_size(rect.min, vec2(2.0, rect.height())),
                                CornerRadius::ZERO,
                                ACCENT,
                            );
                        }
                        ui.painter().line_segment(
                            [rect.left_bottom(), rect.right_bottom()],
                            Stroke::new(hl, BORDER.gamma_multiply(0.7)),
                        );

                        // Left column (dynamic width): dirty dot + field name
                        let label_w = (avail_w * 0.36).clamp(96.0, 190.0);
                        let max_label_chars = ((label_w - 16.0) / 6.2).floor().max(8.0) as usize;
                        let mut lx = rect.left() + 10.0;
                        if field.dirty {
                            ui.painter()
                                .circle_filled(pos2(lx + 2.0, rect.center().y), 2.5, AMBER);
                            lx += 8.0;
                        }
                        let name_col = if is_active {
                            TEXT_PRIMARY
                        } else {
                            TEXT_SECONDARY
                        };
                        let name_short: String = if field.name.chars().count() > max_label_chars {
                            let mut s: String = field
                                .name
                                .chars()
                                .take(max_label_chars.saturating_sub(2).max(1))
                                .collect();
                            s.push_str("..");
                            s
                        } else {
                            field.name.clone()
                        };
                        ui.painter().text(
                            pos2(lx, rect.center().y),
                            Align2::LEFT_CENTER,
                            &name_short,
                            FontId::proportional(11.0),
                            name_col,
                        );

                        // Right column: value with TYPE_* color (or TYPE_ZERO)
                        let trimmed = field.value.trim();
                        let is_zero = trimmed.is_empty()
                            || trimmed == "0"
                            || trimmed == "0.0"
                            || trimmed == "0.00"
                            || trimmed == "-1";
                        let val_col = if is_zero {
                            TYPE_ZERO
                        } else {
                            match field.kind {
                                Kind::Code => TYPE_CODE,
                                Kind::Str | Kind::Text => TYPE_STRING,
                                Kind::F32 | Kind::F64 => TYPE_FLOAT,
                                Kind::Hex | Kind::Xeh => TYPE_HEX,
                                Kind::Nibbles => TYPE_NIBBLES,
                                Kind::Raw => TYPE_RAW,
                                Kind::I8
                                | Kind::U8
                                | Kind::I16
                                | Kind::U16
                                | Kind::I32
                                | Kind::U32
                                | Kind::U64 => TYPE_INT,
                            }
                        };
                        let string_bug = if matches!(field.kind, Kind::Str | Kind::Text) {
                            synaptix_parser::health::inspect_string_bug(
                                trimmed,
                                &field.name,
                                field.rich_runs.is_some(),
                                true,
                            )
                        } else {
                            None
                        };
                        let mut right_reserve = 8.0;
                        let copy_rect = Rect::from_center_size(
                            pos2(rect.right() - 14.0, rect.center().y),
                            vec2(18.0, 18.0),
                        );
                        let copy_resp = ui.interact(
                            copy_rect,
                            Id::unique(("insp_copy_field", field.col)),
                            Sense::click(),
                        );
                        let show_copy = resp.hovered() || copy_resp.hovered();
                        if show_copy {
                            right_reserve += 22.0;
                            if copy_resp.hovered() {
                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                ui.painter()
                                    .rect_filled(copy_rect, CornerRadius::same(3), BG_BTN_ALT);
                            }
                            paint_icon(
                                ui.painter(),
                                copy_rect.center(),
                                11.0,
                                StudioIcon::Copy,
                                if copy_resp.hovered() {
                                    ACCENT
                                } else {
                                    TEXT_MUTED
                                },
                            );
                            copy_resp.clone().on_hover_text("Copy field value");
                        }
                        if let Some((bug_kind, _)) = string_bug {
                            let pill_g = ui.painter().layout_no_wrap(
                                bug_kind.label().to_string(),
                                FontId::proportional(9.0),
                                DANGER,
                            );
                            let pw = pill_g.size().x + 8.0;
                            let px = rect.right() - right_reserve - pw;
                            let prect = Rect::from_min_size(
                                pos2(px, rect.center().y - 7.0),
                                vec2(pw, 14.0),
                            );
                            ui.painter().rect(
                                prect,
                                CornerRadius::same(3),
                                DANGER_DARK,
                                Stroke::new(1.0, DANGER),
                                StrokeKind::Inside,
                            );
                            ui.painter().galley(
                                pos2(prect.left() + 4.0, prect.center().y - pill_g.size().y * 0.5),
                                pill_g,
                                DANGER,
                            );
                        }

                        let val_x = (rect.left() + label_w + 4.0).min(rect.right() - 44.0);
                        let well_right = (rect.right() - right_reserve - 2.0).max(val_x + 36.0);
                        let well_rect = Rect::from_min_max(
                            pos2(val_x, rect.top() + 3.0),
                            pos2(well_right, rect.bottom() - 3.0),
                        );
                        ui.painter().rect(
                            well_rect,
                            CornerRadius::same(3),
                            BG_CANVAS,
                            Stroke::new(
                                hl,
                                if is_active {
                                    ACCENT.gamma_multiply(0.55)
                                } else {
                                    BORDER.gamma_multiply(0.85)
                                },
                            ),
                            StrokeKind::Inside,
                        );
                        let val_avail = (well_rect.width() - 12.0).max(32.0);
                        let max_val_chars = (val_avail / 6.6).floor().max(6.0) as usize;
                        let val_text = if field.value.is_empty() {
                            "(empty)".to_string()
                        } else if field.value.chars().count() > max_val_chars {
                            let mut s: String = field
                                .value
                                .chars()
                                .take(max_val_chars.saturating_sub(3).max(1))
                                .collect();
                            s.push_str("...");
                            s
                        } else {
                            field.value.clone()
                        };
                        let val_clip = ui.painter().with_clip_rect(well_rect.shrink2(vec2(4.0, 0.0)));
                        val_clip.text(
                            pos2(well_rect.left() + 6.0, well_rect.center().y),
                            Align2::LEFT_CENTER,
                            &val_text,
                            FontId::monospace(10.5),
                            val_col,
                        );

                        if copy_resp.clicked() {
                            ui.ctx().copy_text(field.value.clone());
                        } else {
                            if resp.hovered() {
                                let mut tip = format!(
                                    "{} ({})\n{}",
                                    field.name,
                                    field.type_label,
                                    if field.value.is_empty() {
                                        "(empty)"
                                    } else {
                                        &field.value
                                    }
                                );
                                if let Some((kind, reason)) = &string_bug {
                                    tip.push_str(&format!("\n\n[{}] {}", kind.label(), reason));
                                }
                                resp.clone().on_hover_text(tip);
                            }
                            if resp.clicked() {
                                action = InspectorAction::SelectCol(field.col);
                                state.edit_col = Some(field.col);
                                state.edit_buf = field.value.clone();
                                state.edit_err = None;
                                state.edit_focus_requested = true;
                            }
                        }
                    }

                    // Multi-colored rich text preview for Hint.edf / UIHelp.edf
                    if let Some(ref runs) = field.rich_runs {
                        if !runs.is_empty() {
                            ui.add_space(2.0);
                            egui::Frame::new()
                                .fill(BG_CANVAS)
                                .stroke(Stroke::new(hl, BORDER))
                                .corner_radius(CornerRadius::same(3))
                                .inner_margin(egui::Margin::symmetric(8, 4))
                                .show(ui, |ui| {
                                    ui.set_min_width(ui.available_width());
                                    ui.horizontal_wrapped(|ui| {
                                        ui.spacing_mut().item_spacing.x = 0.0;
                                        for run in runs {
                                            let r = ((run.color_argb >> 16) & 0xFF) as u8;
                                            let g = ((run.color_argb >> 8) & 0xFF) as u8;
                                            let b = (run.color_argb & 0xFF) as u8;
                                            let col = if r == 0 && g == 0 && b == 0 {
                                                TEXT_PRIMARY
                                            } else {
                                                Color32::from_rgb(r, g, b)
                                            };
                                            ui.label(RichText::new(&run.text).color(col).size(11.0));
                                        }
                                    });
                                });
                        }
                    }
                }
            }

            // 3. Cross-file Linked Records
            if !insp.linked_records.is_empty() {
                ui.add_space(8.0);
                if draw_inspector_section_hdr(
                    ui,
                    "insp_sec_linked",
                    &format!("LINKED RECORDS ({})", insp.linked_records.len()),
                    TEXT_MUTED,
                    &mut state.linked_collapsed,
                ) {
                    ui.add_space(2.0);
                    for rec in &insp.linked_records {
                        let mut jump = false;
                        let card_resp = egui::Frame::new()
                            .fill(BG_CARD)
                            .stroke(Stroke::new(hl, BORDER))
                            .corner_radius(CornerRadius::same(5))
                            .inner_margin(egui::Margin::symmetric(8, 5))
                            .show(ui, |ui| {
                                ui.set_min_width(ui.available_width());
                                let row_w = ui.available_width();
                                let btn_reserve = 70.0;
                                let text_w = (row_w - btn_reserve).max(80.0);
                                ui.horizontal(|ui| {
                                    let left_resp = ui.allocate_ui_with_layout(
                                        vec2(text_w, 28.0),
                                        Layout::top_down(Align::LEFT),
                                        |ui| {
                                            ui.spacing_mut().item_spacing.y = 2.0;
                                            let tag_col = match rec.tag.as_str() {
                                                "ND NAME" | "ND TEXT" => ACCENT,
                                                "SERVER" => TEXT_BLUE,
                                                "RECIPE" | "COMBINE" => AMBER,
                                                _ => TEXT_MUTED,
                                            };
                                            ui.horizontal(|ui| {
                                                ui.spacing_mut().item_spacing.x = 6.0;
                                                ui.label(
                                                    RichText::new(&rec.tag)
                                                        .color(tag_col)
                                                        .size(9.0)
                                                        .strong(),
                                                );
                                                ui.add(
                                                    egui::Label::new(
                                                        RichText::new(&rec.title)
                                                            .color(TEXT_PRIMARY)
                                                            .size(11.0),
                                                    )
                                                    .truncate(),
                                                );
                                            });
                                            ui.add(
                                                egui::Label::new(
                                                    RichText::new(&rec.detail)
                                                        .color(TEXT_DIM)
                                                        .size(9.5),
                                                )
                                                .truncate(),
                                            );
                                        },
                                    );
                                    let row_click = left_resp.response.interact(Sense::click());
                                    if row_click.hovered() {
                                        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                    }
                                    if row_click.clicked() {
                                        jump = true;
                                    }
                                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                        if studio_compact_btn(
                                            ui,
                                            Some(StudioIcon::ExternalLink),
                                            "Jump",
                                            ButtonVariant::Secondary,
                                            true,
                                        )
                                        .clicked()
                                        {
                                            jump = true;
                                        }
                                    });
                                });
                            });
                        let cr = card_resp.response.rect;
                        ui.painter().line_segment(
                            [
                                pos2(cr.left() + 4.0, cr.top() + 1.0),
                                pos2(cr.right() - 4.0, cr.top() + 1.0),
                            ],
                            Stroke::new(1.0, BEVEL_TOP),
                        );
                        if jump {
                            action = InspectorAction::JumpToRecord {
                                doc_path: rec.doc_path.clone(),
                                table_idx: rec.table_idx,
                                file_row: rec.file_row,
                            };
                        }
                        ui.add_space(3.0);
                    }
                }
            }

            // 4. Raw Row Hex + ASCII Viewer
            ui.add_space(8.0);
            if draw_inspector_section_hdr(
                ui,
                "insp_sec_raw",
                &format!("RAW BYTES ({} bytes)", insp.raw_bytes.len()),
                TEXT_MUTED,
                &mut state.raw_collapsed,
            ) {
                ui.add_space(2.0);
                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(hl, BORDER))
                    .corner_radius(CornerRadius::same(4))
                    .inner_margin(egui::Margin::symmetric(8, 6))
                    .show(ui, |ui| {
                        let highlight = insp.active_field_offset;
                        let bytes_per_row = 8usize;
                        let max_rows = if state.raw_expanded {
                            (insp.raw_bytes.len() + bytes_per_row - 1) / bytes_per_row
                        } else {
                            ((insp.raw_bytes.len() + bytes_per_row - 1) / bytes_per_row).min(16)
                        };
                        for row_idx in 0..max_rows {
                            let base = row_idx * bytes_per_row;
                            let end = (base + bytes_per_row).min(insp.raw_bytes.len());
                            ui.horizontal(|ui| {
                                ui.spacing_mut().item_spacing.x = 3.0;
                                ui.label(
                                    RichText::new(format!("{base:04X}:"))
                                        .color(TEXT_DIM)
                                        .monospace()
                                        .size(10.0),
                                );
                                for idx in base..end {
                                    let in_hl = highlight
                                        .is_some_and(|(off, sz)| idx >= off && idx < off + sz);
                                    let b = insp.raw_bytes[idx];
                                    let mut rt = RichText::new(format!("{b:02X}"))
                                        .monospace()
                                        .size(10.0)
                                        .color(if in_hl {
                                            ACCENT
                                        } else if b == 0 {
                                            TEXT_DIM
                                        } else {
                                            TEXT_PRIMARY
                                        });
                                    if in_hl {
                                        rt = rt.background_color(ACCENT_TINT);
                                    }
                                    ui.label(rt);
                                }
                                for _ in end..(base + bytes_per_row) {
                                    ui.label(RichText::new("  ").monospace().size(10.0));
                                }
                                ui.add_space(4.0);
                                let ascii: String = (base..end)
                                    .map(|idx| {
                                        let b = insp.raw_bytes[idx];
                                        if b.is_ascii_graphic() || b == b' ' {
                                            b as char
                                        } else {
                                            '.'
                                        }
                                    })
                                    .collect();
                                ui.label(
                                    RichText::new(ascii)
                                        .color(TEXT_MUTED)
                                        .monospace()
                                        .size(10.0),
                                );
                            });
                        }
                        let total_rows = (insp.raw_bytes.len() + bytes_per_row - 1) / bytes_per_row;
                        if total_rows > 16 {
                            ui.add_space(3.0);
                            let (btn_icon, btn_lbl) = if state.raw_expanded {
                                (StudioIcon::CollapseAll, "Show less")
                            } else {
                                (StudioIcon::ExpandAll, "Show all bytes")
                            };
                            if studio_compact_btn(
                                ui,
                                Some(btn_icon),
                                btn_lbl,
                                ButtonVariant::Secondary,
                                true,
                            )
                            .clicked()
                            {
                                state.raw_expanded = !state.raw_expanded;
                            }
                        }
                    });
            }
            ui.add_space(12.0);
        });

    action
}

fn draw_inspector_section_hdr(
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
        pos2(rect.left() + 10.0, rect.center().y),
        open_t,
        TEXT_MUTED,
    );
    let galley = ui
        .painter()
        .layout_no_wrap(title.to_string(), FontId::proportional(9.5), title_col);
    let text_x = rect.left() + 22.0;
    let text_right = text_x + galley.size().x;
    ui.painter().galley(
        pos2(text_x, rect.center().y - galley.size().y * 0.5),
        galley,
        title_col,
    );
    let line_x0 = text_right + 8.0;
    let line_x1 = rect.right() - 8.0;
    if line_x1 > line_x0 + 6.0 {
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
