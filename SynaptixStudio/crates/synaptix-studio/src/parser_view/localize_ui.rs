use crate::theme::{
    self, ACCENT, AMBER, BEVEL_TOP, BG_CANVAS, BG_CARD, BG_HOVER, BORDER, BORDER_LIGHT, DANGER,
    DANGER_DARK, SUCCESS, TEXT_BLUE, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY,
};
use crate::widgets::{
    modal_close_btn, paint_icon, studio_btn, studio_compact_btn, studio_icon_btn, ButtonVariant,
    StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, FontId, Id, Key, Layout, Modal,
    RichText, ScrollArea, Sense, Stroke, Ui,
};
use std::collections::HashSet;
use synaptix_parser::encoding::{all_ida_locales, encode_str, encoding_for_locale, TextEncoding};
use synaptix_parser::localize::{
    LocalizationPreview, OfflineTranslator, TranslationLayer, TranslationMemory,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LocalizeTab {
    OfflineEngine,
    TranslationPack,
    ReviewAndApply,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ReviewFilter {
    All,
    Tm,
    Pattern,
    Glossary,
    Pack,
    Errors,
}

pub struct LocalizeModalState {
    pub open: bool,
    pub sub_tab: LocalizeTab,
    pub src_locale: String,
    pub dst_locale: String,

    // Inline + New Locale bar
    pub new_locale_open: bool,
    pub new_locale_code: String,
    pub new_locale_overwrite: bool,

    // Offline 3-layer translator state
    pub translator: OfflineTranslator,
    pub new_pattern_src: String,
    pub new_pattern_dst: String,
    pub new_glossary_src: String,
    pub new_glossary_dst: String,
    pub new_protected_term: String,

    // Review & Apply state
    pub preview: Option<LocalizationPreview>,
    pub review_filter: ReviewFilter,
    pub review_search: String,
    pub skip_errors: bool,
    pub status_note: String,
    pub batch_locales: HashSet<String>,
}

impl Default for LocalizeModalState {
    fn default() -> Self {
        let mut batch_locales = HashSet::new();
        batch_locales.insert("en-id".to_string());
        batch_locales.insert("ru-ru".to_string());
        Self {
            open: false,
            sub_tab: LocalizeTab::OfflineEngine,
            src_locale: "en-ph".to_string(),
            dst_locale: "en-id".to_string(),
            new_locale_open: false,
            new_locale_code: "ru-ru".to_string(),
            new_locale_overwrite: false,
            translator: OfflineTranslator::new(),
            new_pattern_src: String::new(),
            new_pattern_dst: String::new(),
            new_glossary_src: String::new(),
            new_glossary_dst: String::new(),
            new_protected_term: String::new(),
            preview: None,
            review_filter: ReviewFilter::All,
            review_search: String::new(),
            skip_errors: true,
            status_note: String::new(),
            batch_locales,
        }
    }
}

pub enum LocalizeAction {
    None,
    ToggleUtf8Nd,
    CloneLocale {
        src: String,
        dst: String,
        overwrite: bool,
    },
    HarvestSibling(String),
    HarvestPickFolder,
    AutoHarvestOfficialTm,
    LoadPresetForTarget,
    BatchSyncLocales(Vec<String>),
    LoadTmTsv,
    SaveTmTsv,
    LoadRulesTsv,
    SaveRulesTsv,
    RunAutoTranslate,
    ExportPack {
        missing_only: bool,
        is_xlsx: bool,
    },
    ImportPackPreview,
    ApplyAndSave,
}

pub fn active_dst_encoding(dst_locale: &str, force_utf8_nd: bool) -> TextEncoding {
    if force_utf8_nd {
        TextEncoding::Utf8
    } else {
        encoding_for_locale(dst_locale)
    }
}

pub fn draw_localize_modal(
    ctx: &egui::Context,
    state: &mut LocalizeModalState,
    locales: &[String],
    force_utf8_nd: bool,
    busy: bool,
) -> LocalizeAction {
    let mut action = LocalizeAction::None;
    if !state.open {
        return action;
    }

    let mut close = false;
    let modal_w = (ctx.content_rect().width() - 48.0).clamp(640.0, 920.0);
    let modal_h = (ctx.content_rect().height() - 64.0).clamp(480.0, 640.0);
    let dst_enc = active_dst_encoding(&state.dst_locale, force_utf8_nd);

    Modal::new(Id::unique("parser_localize_studio_modal"))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(modal_w);
            ui.set_height(modal_h);

            // ── Header ───────────────────────────────────────────────────────
            ui.horizontal(|ui| {
                let (ic_rect, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                paint_icon(ui.painter(), ic_rect.center(), 15.0, StudioIcon::Globe, ACCENT);
                ui.label(
                    RichText::new("Offline Localization Studio")
                        .color(Color32::WHITE)
                        .size(15.0)
                        .strong(),
                );
                ui.add_space(8.0);

                // Source -> Target locale selectors
                egui::ComboBox::from_id_salt("loc_src_combo")
                    .width(76.0)
                    .selected_text(RichText::new(&state.src_locale).size(11.0).color(TEXT_PRIMARY))
                    .show_ui(ui, |ui| {
                        for loc in locales {
                            let sel = loc.eq_ignore_ascii_case(&state.src_locale);
                            if ui.selectable_label(sel, loc).clicked() {
                                state.src_locale = loc.clone();
                            }
                        }
                    });
                let (arr_rect, _) = ui.allocate_exact_size(vec2(16.0, 18.0), Sense::hover());
                paint_icon(
                    ui.painter(),
                    arr_rect.center(),
                    12.5,
                    StudioIcon::ArrowRight,
                    ACCENT,
                );
                egui::ComboBox::from_id_salt("loc_dst_combo")
                    .width(76.0)
                    .selected_text(
                        RichText::new(&state.dst_locale)
                            .size(11.0)
                            .color(ACCENT)
                            .strong(),
                    )
                    .show_ui(ui, |ui| {
                        for loc in locales {
                            let sel = loc.eq_ignore_ascii_case(&state.dst_locale);
                            if ui.selectable_label(sel, loc).clicked() {
                                state.dst_locale = loc.clone();
                            }
                        }
                    });

                // New Locale inline toggle
                let new_loc_variant = if state.new_locale_open {
                    ButtonVariant::Active
                } else {
                    ButtonVariant::AccentSubtle
                };
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Plus),
                    "New Locale",
                    new_loc_variant,
                    true,
                )
                .clicked()
                {
                    state.new_locale_open = !state.new_locale_open;
                }

                // Encoding badge + UTF-8 ND toggle
                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(1.0, BORDER))
                    .corner_radius(CornerRadius::same(4))
                    .inner_margin(egui::Margin::symmetric(6, 3))
                    .show(ui, |ui| {
                        ui.label(
                            RichText::new(dst_enc.codepage_label())
                                .color(if force_utf8_nd { ACCENT } else { TEXT_BLUE })
                                .monospace()
                                .size(10.5),
                        );
                    });
                let utf8_variant = if force_utf8_nd {
                    ButtonVariant::Active
                } else {
                    ButtonVariant::Secondary
                };
                if studio_compact_btn(ui, Some(StudioIcon::Globe), "UTF-8 ND", utf8_variant, true)
                    .on_hover_text("Force UTF-8 encoding for ND*.edf, Hint.edf, UIHelp.edf")
                    .clicked()
                {
                    action = LocalizeAction::ToggleUtf8Nd;
                }

                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if modal_close_btn(ui, "localize_modal_close").clicked() {
                        close = true;
                    }
                });
            });

            // Inline New Locale bar
            if state.new_locale_open {
                ui.add_space(6.0);
                let nl_resp = egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(1.0, BORDER_LIGHT))
                    .corner_radius(CornerRadius::same(5))
                    .inner_margin(egui::Margin::symmetric(10, 6))
                    .show(ui, |ui| {
                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new("Target IDA Locale:")
                                    .color(TEXT_MUTED)
                                    .size(11.0),
                            );
                            let selected_label = all_ida_locales()
                                .iter()
                                .find(|p| p.code.eq_ignore_ascii_case(&state.new_locale_code))
                                .map(|p| format!("{} - {}", p.code, p.label))
                                .unwrap_or_else(|| state.new_locale_code.clone());
                            egui::ComboBox::from_id_salt("loc_new_ida_combo")
                                .width(230.0)
                                .selected_text(RichText::new(selected_label).size(11.0))
                                .show_ui(ui, |ui| {
                                    for prof in all_ida_locales() {
                                        let sel =
                                            prof.code.eq_ignore_ascii_case(&state.new_locale_code);
                                        let lbl = format!(
                                            "{} - {} ({})",
                                            prof.code,
                                            prof.label,
                                            prof.encoding.codepage_label()
                                        );
                                        if ui.selectable_label(sel, lbl).clicked() {
                                            state.new_locale_code = prof.code.to_string();
                                        }
                                    }
                                });
                            ui.checkbox(&mut state.new_locale_overwrite, "Overwrite");
                            if studio_compact_btn(
                                ui,
                                Some(StudioIcon::Globe),
                                "Clone from Source",
                                ButtonVariant::Primary,
                                !busy,
                            )
                            .clicked()
                            {
                                action = LocalizeAction::CloneLocale {
                                    src: state.src_locale.clone(),
                                    dst: state.new_locale_code.clone(),
                                    overwrite: state.new_locale_overwrite,
                                };
                            }
                        });
                    });
                let nr = nl_resp.response.rect;
                ui.painter().line_segment(
                    [
                        pos2(nr.left() + 4.0, nr.top() + 1.0),
                        pos2(nr.right() - 4.0, nr.top() + 1.0),
                    ],
                    Stroke::new(1.0, BEVEL_TOP),
                );
            }

            ui.add_space(8.0);

            // ── 3 Sub-Tabs ───────────────────────────────────────────────────
            ui.horizontal(|ui| {
                let preview_cnt = state.preview.as_ref().map(|p| p.entries.len()).unwrap_or(0);
                let review_lbl = if preview_cnt > 0 {
                    format!("Review & Apply ({preview_cnt})")
                } else {
                    "Review & Apply".to_string()
                };
                for (tab, icon, label) in [
                    (LocalizeTab::OfflineEngine, StudioIcon::Spark, "Offline Engine"),
                    (
                        LocalizeTab::TranslationPack,
                        StudioIcon::Globe,
                        "Translation Pack (.xlsx / .tsv)",
                    ),
                    (
                        LocalizeTab::ReviewAndApply,
                        StudioIcon::Check,
                        review_lbl.as_str(),
                    ),
                ] {
                    let active = state.sub_tab == tab;
                    let variant = if active {
                        ButtonVariant::Active
                    } else {
                        ButtonVariant::Secondary
                    };
                    let resp = studio_btn(ui, Some(icon), label, variant, true);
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
                        state.sub_tab = tab;
                    }
                }
                if !state.status_note.is_empty() {
                    ui.add_space(8.0);
                    ui.label(RichText::new(&state.status_note).color(ACCENT).size(10.5));
                }
            });

            ui.add_space(8.0);
            let div = ui.available_rect_before_wrap();
            ui.painter().line_segment(
                [pos2(div.left(), div.top()), pos2(div.right(), div.top())],
                Stroke::new(1.0, BORDER),
            );
            ui.add_space(8.0);

            // ── Tab Body ─────────────────────────────────────────────────────
            match state.sub_tab {
                LocalizeTab::OfflineEngine => {
                    draw_offline_engine_tab(ui, state, locales, busy, &mut action);
                }
                LocalizeTab::TranslationPack => {
                    draw_pack_tab(ui, state, busy, &mut action);
                }
                LocalizeTab::ReviewAndApply => {
                    draw_review_tab(ui, state, dst_enc, busy, &mut action);
                }
            }

            if ctx.input(|i| i.key_pressed(Key::Escape)) {
                close = true;
            }
        });

    if close {
        state.open = false;
    }
    action
}

fn draw_offline_engine_tab(
    ui: &mut Ui,
    state: &mut LocalizeModalState,
    locales: &[String],
    busy: bool,
    action: &mut LocalizeAction,
) {
    // 1. Translation Memory (TM) card
    let tm_resp = egui::Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(6))
        .inner_margin(egui::Margin::symmetric(12, 8))
        .show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Translation Memory (TM)")
                        .color(Color32::WHITE)
                        .size(12.0)
                        .strong(),
                );
                ui.add_space(6.0);
                ui.label(
                    RichText::new(format!("{} pair(s)", state.translator.tm.len()))
                        .color(ACCENT)
                        .monospace()
                        .size(11.0),
                );
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Trash),
                        "Clear TM",
                        ButtonVariant::Danger,
                        true,
                    )
                    .clicked()
                    {
                        state.translator.tm = TranslationMemory::new();
                        state.status_note = "Cleared Translation Memory.".into();
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Save),
                        "Save TM (.tsv)",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        *action = LocalizeAction::SaveTmTsv;
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Upload),
                        "Load TM (.tsv)",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        *action = LocalizeAction::LoadTmTsv;
                    }
                });
            });
            ui.add_space(6.0);
            ui.horizontal_wrapped(|ui| {
                ui.label(
                    RichText::new("Harvest from Locale Folder:")
                        .color(TEXT_MUTED)
                        .size(11.0),
                );
                for loc in locales {
                    if loc.eq_ignore_ascii_case(&state.src_locale) {
                        continue;
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Globe),
                        &format!("Harvest {loc}"),
                        ButtonVariant::Secondary,
                        !busy,
                    )
                    .clicked()
                    {
                        *action = LocalizeAction::HarvestSibling(loc.clone());
                    }
                }
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Spark),
                    "Auto-Harvest Official RF TM (4.55/4.15)",
                    ButtonVariant::Primary,
                    !busy,
                )
                .clicked()
                {
                    *action = LocalizeAction::AutoHarvestOfficialTm;
                }
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::FolderOpen),
                    "Pick External Folder...",
                    ButtonVariant::AccentSubtle,
                    !busy,
                )
                .clicked()
                {
                    *action = LocalizeAction::HarvestPickFolder;
                }
            });
            ui.add_space(5.0);
            ui.horizontal_wrapped(|ui| {
                ui.label(
                    RichText::new("BATCH SYNC FROM MASTER:")
                        .color(TEXT_DIM)
                        .size(10.0)
                        .strong(),
                );
                for &loc in ["en-id", "ru-ru", "pt-br", "zh-tw", "zh-cn", "ko-kr", "ja-jp", "th-th"].iter() {
                    if loc.eq_ignore_ascii_case(&state.src_locale) {
                        continue;
                    }
                    let mut checked = state.batch_locales.contains(loc);
                    if ui.checkbox(&mut checked, loc).changed() {
                        if checked {
                            state.batch_locales.insert(loc.to_string());
                        } else {
                            state.batch_locales.remove(loc);
                        }
                    }
                }
                if studio_compact_btn(
                    ui,
                    Some(StudioIcon::Sync),
                    "Sync Selected Locales",
                    ButtonVariant::AccentSubtle,
                    !busy && !state.batch_locales.is_empty(),
                )
                .clicked()
                {
                    let mut list: Vec<String> = state.batch_locales.iter().cloned().collect();
                    list.sort();
                    *action = LocalizeAction::BatchSyncLocales(list);
                }
            });
        });
    let tmr = tm_resp.response.rect;
    ui.painter().line_segment(
        [
            pos2(tmr.left() + 5.0, tmr.top() + 1.0),
            pos2(tmr.right() - 5.0, tmr.top() + 1.0),
        ],
        Stroke::new(1.0, BEVEL_TOP),
    );

    ui.add_space(8.0);

    // 2. Rules toolbar (Starter, Load Rules, Save Rules)
    ui.horizontal(|ui| {
        ui.label(
            RichText::new("Rules: Stat Patterns / RF Glossary / Protected Terms")
                .color(TEXT_PRIMARY)
                .size(11.5)
                .strong(),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            if studio_compact_btn(
                ui,
                Some(StudioIcon::Save),
                "Save Rules (.tsv)",
                ButtonVariant::Secondary,
                true,
            )
            .clicked()
            {
                *action = LocalizeAction::SaveRulesTsv;
            }
            if studio_compact_btn(
                ui,
                Some(StudioIcon::Upload),
                "Load Rules (.tsv)",
                ButtonVariant::Secondary,
                true,
            )
            .clicked()
            {
                *action = LocalizeAction::LoadRulesTsv;
            }
            let preset_lbl = format!("Load {} Preset", state.dst_locale);
            if studio_compact_btn(
                ui,
                Some(StudioIcon::Spark),
                &preset_lbl,
                ButtonVariant::AccentSubtle,
                true,
            )
            .clicked()
            {
                *action = LocalizeAction::LoadPresetForTarget;
            }
        });
    });
    ui.add_space(6.0);

    // 3 compact editable panels side-by-side
    let avail_w = ui.available_width();
    let col_w = ((avail_w - 16.0) / 3.0).max(180.0);
    let panel_h = (ui.available_height() - 48.0).max(145.0);

    ui.horizontal(|ui| {
        // Column 1: Stat Patterns
        draw_pair_editor_card(
            ui,
            col_w,
            panel_h,
            "Stat Patterns",
            &mut state.translator.patterns,
            &mut state.new_pattern_src,
            &mut state.new_pattern_dst,
            "Pattern ({0})",
            "Template ({0})",
            "loc_patterns_scroll",
        );
        // Column 2: RF Glossary
        draw_pair_editor_card(
            ui,
            col_w,
            panel_h,
            "RF Glossary",
            &mut state.translator.glossary,
            &mut state.new_glossary_src,
            &mut state.new_glossary_dst,
            "Source term",
            "Target term",
            "loc_glossary_scroll",
        );
        // Column 3: Protected Terms
        draw_protected_editor_card(
            ui,
            col_w,
            panel_h,
            &mut state.translator.protected_terms,
            &mut state.new_protected_term,
        );
    });

    ui.add_space(8.0);

    // Prominent Run Offline Auto-Translate (Preview) button
    ui.horizontal(|ui| {
        ui.label(
            RichText::new("Offline Rules: Translation Memory -> Stat Patterns -> Glossary")
                .color(TEXT_MUTED)
                .size(10.5),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            if studio_btn(
                ui,
                Some(StudioIcon::Spark),
                "Run Offline Auto-Translate",
                ButtonVariant::Primary,
                !busy,
            )
            .clicked()
            {
                *action = LocalizeAction::RunAutoTranslate;
            }
        });
    });
}

#[allow(clippy::too_many_arguments)]
fn draw_pair_editor_card(
    ui: &mut Ui,
    w: f32,
    h: f32,
    title: &str,
    items: &mut Vec<(String, String)>,
    new_src: &mut String,
    new_dst: &mut String,
    src_hint: &str,
    dst_hint: &str,
    scroll_id: &str,
) {
    ui.allocate_ui_with_layout(vec2(w, h), Layout::top_down(Align::LEFT), |ui| {
        let card_resp = egui::Frame::new()
            .fill(BG_CANVAS)
            .stroke(Stroke::new(1.0, BORDER))
            .corner_radius(CornerRadius::same(6))
            .inner_margin(egui::Margin::same(8))
            .show(ui, |ui| {
                ui.set_width(w - 18.0);
                ui.set_height(h - 18.0);
                ui.horizontal(|ui| {
                    ui.label(RichText::new(title).color(Color32::WHITE).size(11.0).strong());
                    ui.label(
                        RichText::new(format!("({})", items.len()))
                            .color(TEXT_MUTED)
                            .size(10.5),
                    );
                });
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    let field_w = ((w - 58.0) * 0.5).max(50.0);
                    ui.add(
                        egui::TextEdit::singleline(new_src)
                            .hint_text(src_hint)
                            .desired_width(field_w)
                            .font(FontId::proportional(10.5)),
                    );
                    ui.add(
                        egui::TextEdit::singleline(new_dst)
                            .hint_text(dst_hint)
                            .desired_width(field_w)
                            .font(FontId::proportional(10.5)),
                    );
                    if studio_icon_btn(ui, StudioIcon::Plus, "Add entry", false, true, true, 20.0)
                        .clicked()
                    {
                        let s = new_src.trim().to_string();
                        let d = new_dst.trim().to_string();
                        if !s.is_empty() && !d.is_empty() {
                            items.push((s, d));
                            new_src.clear();
                            new_dst.clear();
                        }
                    }
                });
                ui.add_space(4.0);
                let mut remove_idx = None;
                ScrollArea::vertical()
                    .id_salt(scroll_id)
                    .max_height((h - 82.0).max(80.0))
                    .show(ui, |ui| {
                        for (idx, (s, d)) in items.iter_mut().enumerate() {
                            ui.horizontal(|ui| {
                                let fw = ((w - 58.0) * 0.5).max(48.0);
                                ui.add(
                                    egui::TextEdit::singleline(s)
                                        .desired_width(fw)
                                        .font(FontId::proportional(10.0)),
                                );
                                ui.add(
                                    egui::TextEdit::singleline(d)
                                        .desired_width(fw)
                                        .font(FontId::proportional(10.0)),
                                );
                                if studio_icon_btn(
                                    ui,
                                    StudioIcon::Close,
                                    "Remove entry",
                                    false,
                                    false,
                                    true,
                                    18.0,
                                )
                                .clicked()
                                {
                                    remove_idx = Some(idx);
                                }
                            });
                        }
                    });
                if let Some(idx) = remove_idx {
                    items.remove(idx);
                }
            });
        let cr = card_resp.response.rect;
        ui.painter().line_segment(
            [
                pos2(cr.left() + 5.0, cr.top() + 1.0),
                pos2(cr.right() - 5.0, cr.top() + 1.0),
            ],
            Stroke::new(1.0, BEVEL_TOP),
        );
    });
}

fn draw_protected_editor_card(
    ui: &mut Ui,
    w: f32,
    h: f32,
    terms: &mut Vec<String>,
    new_term: &mut String,
) {
    ui.allocate_ui_with_layout(vec2(w, h), Layout::top_down(Align::LEFT), |ui| {
        let card_resp = egui::Frame::new()
            .fill(BG_CANVAS)
            .stroke(Stroke::new(1.0, BORDER))
            .corner_radius(CornerRadius::same(6))
            .inner_margin(egui::Margin::same(8))
            .show(ui, |ui| {
                ui.set_width(w - 18.0);
                ui.set_height(h - 18.0);
                ui.horizontal(|ui| {
                    ui.label(
                        RichText::new("Protected Terms")
                            .color(Color32::WHITE)
                            .size(11.0)
                            .strong(),
                    );
                    ui.label(
                        RichText::new(format!("({})", terms.len()))
                            .color(TEXT_MUTED)
                            .size(10.5),
                    );
                });
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    let fw = (w - 54.0).max(70.0);
                    ui.add(
                        egui::TextEdit::singleline(new_term)
                            .hint_text("Term to keep untranslated...")
                            .desired_width(fw)
                            .font(FontId::proportional(10.5)),
                    );
                    if studio_icon_btn(ui, StudioIcon::Plus, "Add term", false, true, true, 20.0)
                        .clicked()
                    {
                        let t = new_term.trim().to_string();
                        if !t.is_empty() && !terms.iter().any(|x| x == &t) {
                            terms.push(t);
                            new_term.clear();
                        }
                    }
                });
                ui.add_space(4.0);
                let mut remove_idx = None;
                ScrollArea::vertical()
                    .id_salt("loc_protected_scroll")
                    .max_height((h - 82.0).max(80.0))
                    .show(ui, |ui| {
                        for (idx, term) in terms.iter_mut().enumerate() {
                            ui.horizontal(|ui| {
                                let fw = (w - 54.0).max(60.0);
                                ui.add(
                                    egui::TextEdit::singleline(term)
                                        .desired_width(fw)
                                        .font(FontId::proportional(10.0)),
                                );
                                if studio_icon_btn(
                                    ui,
                                    StudioIcon::Close,
                                    "Remove term",
                                    false,
                                    false,
                                    true,
                                    18.0,
                                )
                                .clicked()
                                {
                                    remove_idx = Some(idx);
                                }
                            });
                        }
                    });
                if let Some(idx) = remove_idx {
                    terms.remove(idx);
                }
            });
        let cr = card_resp.response.rect;
        ui.painter().line_segment(
            [
                pos2(cr.left() + 5.0, cr.top() + 1.0),
                pos2(cr.right() - 5.0, cr.top() + 1.0),
            ],
            Stroke::new(1.0, BEVEL_TOP),
        );
    });
}

fn draw_pack_tab(
    ui: &mut Ui,
    state: &mut LocalizeModalState,
    busy: bool,
    action: &mut LocalizeAction,
) {
    let exp_resp = egui::Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(6))
        .inner_margin(egui::Margin::same(16))
        .show(ui, |ui| {
            ui.label(
                RichText::new("Deduplicated Offline Translation Pack")
                    .color(Color32::WHITE)
                    .size(13.0)
                    .strong(),
            );
            ui.add_space(4.0);
            ui.label(
                RichText::new(format!(
                    "Exports unique strings between {} -> {} with Hash, MaxBytes, and occurrence counts for external or AI-assisted translation.",
                    state.src_locale, state.dst_locale
                ))
                .color(TEXT_MUTED)
                .size(11.0),
            );
            ui.add_space(12.0);
            ui.horizontal(|ui| {
                if studio_btn(
                    ui,
                    Some(StudioIcon::Download),
                    "Export Missing Only (Unique .xlsx)",
                    ButtonVariant::Primary,
                    !busy,
                )
                .clicked()
                {
                    *action = LocalizeAction::ExportPack {
                        missing_only: true,
                        is_xlsx: true,
                    };
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::Download),
                    "Export All (Unique .xlsx)",
                    ButtonVariant::Secondary,
                    !busy,
                )
                .clicked()
                {
                    *action = LocalizeAction::ExportPack {
                        missing_only: false,
                        is_xlsx: true,
                    };
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::Download),
                    "Export Missing (.tsv)",
                    ButtonVariant::Secondary,
                    !busy,
                )
                .clicked()
                {
                    *action = LocalizeAction::ExportPack {
                        missing_only: true,
                        is_xlsx: false,
                    };
                }
            });
        });
    let er = exp_resp.response.rect;
    ui.painter().line_segment(
        [
            pos2(er.left() + 5.0, er.top() + 1.0),
            pos2(er.right() - 5.0, er.top() + 1.0),
        ],
        Stroke::new(1.0, BEVEL_TOP),
    );

    ui.add_space(12.0);

    let imp_resp = egui::Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(6))
        .inner_margin(egui::Margin::same(16))
        .show(ui, |ui| {
            ui.label(
                RichText::new("Import Translation Pack & Preview")
                    .color(Color32::WHITE)
                    .size(13.0)
                    .strong(),
            );
            ui.add_space(4.0);
            ui.label(
                RichText::new("Imports a translated .xlsx or .tsv pack, validates CodePage, byte limits, placeholders, and rich tags, then opens Review & Apply.")
                    .color(TEXT_MUTED)
                    .size(11.0),
            );
            ui.add_space(12.0);
            if studio_btn(
                ui,
                Some(StudioIcon::Upload),
                "Import Pack & Preview (.xlsx / .tsv)",
                ButtonVariant::AccentSubtle,
                !busy,
            )
            .clicked()
            {
                *action = LocalizeAction::ImportPackPreview;
            }
        });
    let ir = imp_resp.response.rect;
    ui.painter().line_segment(
        [
            pos2(ir.left() + 5.0, ir.top() + 1.0),
            pos2(ir.right() - 5.0, ir.top() + 1.0),
        ],
        Stroke::new(1.0, BEVEL_TOP),
    );
}

fn draw_review_tab(
    ui: &mut Ui,
    state: &mut LocalizeModalState,
    dst_enc: TextEncoding,
    busy: bool,
    action: &mut LocalizeAction,
) {
    let Some(ref preview) = state.preview else {
        ui.centered_and_justified(|ui| {
            ui.label(
                RichText::new("No preview loaded yet. Run Offline Auto-Translate or Import a Translation Pack first.")
                    .color(TEXT_MUTED)
                    .size(12.0),
            );
        });
        return;
    };

    // Compute summary metrics
    let total = preview.entries.len();
    let mut unique_src: HashSet<&str> = HashSet::with_capacity(total);
    let mut tm_cnt = 0usize;
    let mut pat_cnt = 0usize;
    let mut gloss_cnt = 0usize;
    let mut pack_cnt = 0usize;
    let mut untrans_cnt = 0usize;
    for e in &preview.entries {
        unique_src.insert(&e.source);
        match e.layer {
            TranslationLayer::ExactTm => tm_cnt += 1,
            TranslationLayer::StatPattern => pat_cnt += 1,
            TranslationLayer::Glossary => gloss_cnt += 1,
            TranslationLayer::PackImport => pack_cnt += 1,
        }
        if e.proposed_target.trim().is_empty() || e.proposed_target == e.source {
            untrans_cnt += 1;
        }
    }

    // Summary badges
    ui.horizontal_wrapped(|ui| {
        summary_badge(ui, "Total", total, TEXT_PRIMARY);
        summary_badge(ui, "Unique", unique_src.len(), TEXT_BLUE);
        summary_badge(ui, "TM", tm_cnt, ACCENT);
        summary_badge(ui, "Pattern", pat_cnt, SUCCESS);
        summary_badge(ui, "Glossary", gloss_cnt, AMBER);
        summary_badge(ui, "Pack", pack_cnt, TEXT_BLUE);
        summary_badge(ui, "Untranslated", untrans_cnt, TEXT_MUTED);
        summary_badge(
            ui,
            "Errors/Overflow",
            preview.error_count,
            if preview.error_count > 0 { DANGER } else { SUCCESS },
        );
    });

    ui.add_space(6.0);

    // Filter pills + search + skip checkbox
    ui.horizontal(|ui| {
        for (flt, lbl) in [
            (ReviewFilter::All, "All"),
            (ReviewFilter::Tm, "TM"),
            (ReviewFilter::Pattern, "Pattern"),
            (ReviewFilter::Glossary, "Glossary"),
            (ReviewFilter::Pack, "Pack"),
            (ReviewFilter::Errors, "Errors"),
        ] {
            let active = state.review_filter == flt;
            let variant = if active {
                ButtonVariant::Active
            } else {
                ButtonVariant::Secondary
            };
            if studio_compact_btn(ui, None, lbl, variant, true).clicked() {
                state.review_filter = flt;
            }
        }
        ui.add_space(8.0);
        ui.add(
            egui::TextEdit::singleline(&mut state.review_search)
                .hint_text("Search file, table, source, target...")
                .desired_width(210.0)
                .font(FontId::proportional(11.0)),
        );
        ui.checkbox(&mut state.skip_errors, "Skip overflow/error rows");
    });

    ui.add_space(6.0);

    let needle = state.review_search.trim().to_ascii_lowercase();
    let filtered: Vec<_> = preview
        .entries
        .iter()
        .filter(|e| match state.review_filter {
            ReviewFilter::All => true,
            ReviewFilter::Tm => e.layer == TranslationLayer::ExactTm,
            ReviewFilter::Pattern => e.layer == TranslationLayer::StatPattern,
            ReviewFilter::Glossary => e.layer == TranslationLayer::Glossary,
            ReviewFilter::Pack => e.layer == TranslationLayer::PackImport,
            ReviewFilter::Errors => e.error.is_some(),
        })
        .filter(|e| {
            if needle.is_empty() {
                return true;
            }
            e.file_name.to_ascii_lowercase().contains(&needle)
                || e.table_name.to_ascii_lowercase().contains(&needle)
                || e.source.to_ascii_lowercase().contains(&needle)
                || e.proposed_target.to_ascii_lowercase().contains(&needle)
        })
        .collect();

    // Virtualized table header
    let avail_w = ui.available_width();
    let row_h = 22.0;
    let (hdr_r, _) = ui.allocate_exact_size(vec2(avail_w, 20.0), Sense::hover());
    ui.painter().rect_filled(hdr_r, CornerRadius::ZERO, BG_CARD);
    let cols = [
        (4.0, "File"),
        (100.0, "Table"),
        (195.0, "Row"),
        (240.0, "Column"),
        (320.0, "Layer"),
        (380.0, "Source"),
        (580.0, "Proposed Target"),
        (avail_w - 86.0, "Bytes/Max"),
    ];
    for (x, title) in cols {
        ui.painter().text(
            pos2(hdr_r.left() + x, hdr_r.center().y),
            Align2::LEFT_CENTER,
            title,
            FontId::proportional(10.5),
            TEXT_DIM,
        );
    }

    let scroll_h = (ui.available_height() - 44.0).max(120.0);
    ScrollArea::vertical()
        .id_salt("loc_review_diff_scroll")
        .max_height(scroll_h)
        .show_rows(ui, row_h, filtered.len(), |ui, range| {
            for idx in range {
                let e = filtered[idx];
                let (r, resp) = ui.allocate_exact_size(vec2(avail_w, row_h), Sense::hover());
                let bg = if e.error.is_some() {
                    DANGER_DARK
                } else if idx % 2 == 1 {
                    BG_CANVAS
                } else {
                    BG_CARD
                };
                ui.painter().rect_filled(r, CornerRadius::ZERO, bg);
                if resp.hovered() {
                    ui.painter().rect_filled(r, CornerRadius::ZERO, BG_HOVER);
                }

                let byte_len = encode_str(dst_enc, &e.proposed_target)
                    .map(|b| b.len())
                    .unwrap_or_else(|_| e.proposed_target.len());
                let over = e.error.is_some() || byte_len > e.max_bytes;

                ui.painter().text(
                    pos2(r.left() + 4.0, r.center().y),
                    Align2::LEFT_CENTER,
                    truncate_str(&e.file_name, 13),
                    FontId::proportional(10.5),
                    TEXT_MUTED,
                );
                ui.painter().text(
                    pos2(r.left() + 100.0, r.center().y),
                    Align2::LEFT_CENTER,
                    truncate_str(&e.table_name, 13),
                    FontId::proportional(10.5),
                    TEXT_PRIMARY,
                );
                ui.painter().text(
                    pos2(r.left() + 195.0, r.center().y),
                    Align2::LEFT_CENTER,
                    format!("{}", e.row),
                    FontId::monospace(10.0),
                    TEXT_DIM,
                );
                ui.painter().text(
                    pos2(r.left() + 240.0, r.center().y),
                    Align2::LEFT_CENTER,
                    truncate_str(&e.col_name, 11),
                    FontId::proportional(10.5),
                    TEXT_BLUE,
                );
                ui.painter().text(
                    pos2(r.left() + 320.0, r.center().y),
                    Align2::LEFT_CENTER,
                    e.layer.label(),
                    FontId::proportional(10.0),
                    ACCENT,
                );
                ui.painter().text(
                    pos2(r.left() + 380.0, r.center().y),
                    Align2::LEFT_CENTER,
                    truncate_str(&e.source, 26),
                    FontId::proportional(10.5),
                    TEXT_MUTED,
                );
                ui.painter().text(
                    pos2(r.left() + 580.0, r.center().y),
                    Align2::LEFT_CENTER,
                    truncate_str(&e.proposed_target, 28),
                    FontId::proportional(10.5),
                    if over { DANGER } else { Color32::WHITE },
                );
                ui.painter().text(
                    pos2(r.left() + avail_w - 86.0, r.center().y),
                    Align2::LEFT_CENTER,
                    format!("{byte_len}/{}", e.max_bytes),
                    FontId::monospace(10.0),
                    if over { DANGER } else { SUCCESS },
                );

                if let Some(ref err) = e.error {
                    resp.on_hover_text(format!(
                        "{err}\nSrc: {}\nDst: {}",
                        e.source, e.proposed_target
                    ));
                } else {
                    resp.on_hover_text(format!("Src: {}\nDst: {}", e.source, e.proposed_target));
                }
            }
        });

    ui.add_space(8.0);
    ui.horizontal(|ui| {
        ui.label(
            RichText::new(format!(
                "Valid: {}  |  Errors: {}  |  Showing: {}",
                preview.valid_count,
                preview.error_count,
                filtered.len()
            ))
            .color(TEXT_MUTED)
            .size(11.0),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            let can_apply = !busy
                && preview.valid_count > 0
                && (state.skip_errors || preview.error_count == 0);
            if studio_btn(
                ui,
                Some(StudioIcon::Check),
                "Apply & Save (with Backup)",
                ButtonVariant::Primary,
                can_apply,
            )
            .clicked()
            {
                *action = LocalizeAction::ApplyAndSave;
            }
        });
    });
}

fn summary_badge(ui: &mut Ui, label: &str, count: usize, color: Color32) {
    egui::Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(4))
        .inner_margin(egui::Margin::symmetric(6, 3))
        .show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.label(RichText::new(label).color(TEXT_DIM).size(10.0));
                ui.label(
                    RichText::new(format!("{count}"))
                        .color(color)
                        .monospace()
                        .size(10.5)
                        .strong(),
                );
            });
        });
}

fn truncate_str(s: &str, max_chars: usize) -> String {
    let mut out = String::new();
    for (i, ch) in s.chars().enumerate() {
        if i >= max_chars {
            out.push_str("..");
            break;
        }
        if ch == '\n' || ch == '\r' || ch == '\t' {
            out.push(' ');
        } else {
            out.push(ch);
        }
    }
    out
}
