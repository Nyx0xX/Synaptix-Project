use crate::emblems::{hairline, paint_vertical_gradient};
use crate::theme::{
    ACCENT, ACCENT_TEXT, ACCENT_TINT, AMBER, AMBER_TINT, BEVEL_TOP, BG_CANVAS, BG_CARD, BG_HOVER,
    BG_MAIN, BG_PANEL_SUB, BG_ROW_ALT, BORDER, BORDER_LIGHT, SKY, SKY_TINT, TEXT_DIM, TEXT_MUTED,
    TEXT_PRIMARY, TEXT_SECONDARY, TYPE_CODE, TYPE_HEX, TYPE_INT, TYPE_STRING, VIOLET, VIOLET_TINT,
};
use crate::widgets::{
    paint_disclosure_triangle, studio_compact_btn, ButtonVariant, StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Frame, Margin,
    RichText, ScrollArea, Sense, Stroke, StrokeKind, Ui,
};

use crate::docs_potion_data::{EFFECT_PARAM_ROWS, TEMP_EFFECT_ROWS};

const CASHSHOP_MD: &str = include_str!("../../../docs/CASHSHOP_REFERENCE.md");
const POTION_EFFECTS_MD: &str = include_str!("../../../docs/POTION_EFFECTS_REFERENCE.md");

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum DocGroup {
    General,
    Studio,
    Parser,
}

impl DocGroup {
    fn label(self) -> &'static str {
        match self {
            DocGroup::General => "General",
            DocGroup::Studio => "Synaptix Studio",
            DocGroup::Parser => "Parser",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum DocTopic {
    CashShopFlags,
    CashShopSlotsSync,
    MapsChannels,
    PotionInstantEffects,
    EffectParameters,
    StudioWorkspace,
    SpriteDxt1,
    ParserLayouts,
    ParserWorkflow,
}

struct TopicMeta {
    id: DocTopic,
    group: DocGroup,
    title: &'static str,
    keywords: &'static str,
}

const TOPICS: &[TopicMeta] = &[
    TopicMeta {
        id: DocTopic::CashShopFlags,
        group: DocGroup::General,
        title: "CashShop Flags & Bitmask",
        keywords: "cashshop ne be hi gm li itempart itempartbits flags new best hit limited",
    },
    TopicMeta {
        id: DocTopic::CashShopSlotsSync,
        group: DocGroup::General,
        title: "CashShop Slots, Events & Sync",
        keywords: "cashshop slots banner category isview discount event1 event2 nditemcash itemcash cashshop_str",
    },
    TopicMeta {
        id: DocTopic::MapsChannels,
        group: DocGroup::General,
        title: "Maps & Channel Limits",
        keywords: "map maplimitpatch 100 127 255 zoneserver channel ch2 ch3 channelnodrop map_data.spt radar",
    },
    TopicMeta {
        id: DocTopic::PotionInstantEffects,
        group: DocGroup::General,
        title: "PotionItem & Instant Effects",
        keywords: "potion potionitem potionitemeffect tempeffecttype hp fp sp cure chaos recall teleport revive exp gold pt rune",
    },
    TopicMeta {
        id: DocTopic::EffectParameters,
        group: DocGroup::General,
        title: "EffectParameter (Rate / Plus / State / Have)",
        keywords: "effectparameter contparamcode contparamindex rate plus state have buff debuff exp drop mine speed stealth critical avoid",
    },
    TopicMeta {
        id: DocTopic::StudioWorkspace,
        group: DocGroup::Studio,
        title: "Workspace & Shortcuts",
        keywords: "workspace 4.15 4.55 shortcuts enter esc f12 modal sidebar",
    },
    TopicMeta {
        id: DocTopic::SpriteDxt1,
        group: DocGroup::Studio,
        title: "Sprite Studio & DXT1",
        keywords: "sprite spr dds dxt1 dxt5 atlas item.spr radar.spr",
    },
    TopicMeta {
        id: DocTopic::ParserLayouts,
        group: DocGroup::Parser,
        title: "EDF Envelopes & Layouts",
        keywords: "edf dat encryption plusminus xor f1 chain server stream rfmap rfndmap clcode",
    },
    TopicMeta {
        id: DocTopic::ParserWorkflow,
        group: DocGroup::Parser,
        title: "Localization & Joins",
        keywords: "en-ph ru-ru nditem ndmap joins xlsx importer input output storelist",
    },
];

pub struct DocsStudioView {
    active_topic: DocTopic,
    search_query: String,
    exp_general: bool,
    exp_studio: bool,
    exp_parser: bool,
    flag_ne: bool,
    flag_be: bool,
    flag_hi: bool,
    flag_gm: bool,
    flag_li: bool,
    ep_tab: u8,
    ep_filter: String,
}

impl DocsStudioView {
    pub fn new() -> Self {
        Self {
            active_topic: DocTopic::CashShopFlags,
            search_query: String::new(),
            exp_general: true,
            exp_studio: true,
            exp_parser: true,
            flag_ne: true,
            flag_be: false,
            flag_hi: true,
            flag_gm: false,
            flag_li: false,
            ep_tab: 0,
            ep_filter: String::new(),
        }
    }

    fn group_expanded(&mut self, g: DocGroup) -> &mut bool {
        match g {
            DocGroup::General => &mut self.exp_general,
            DocGroup::Studio => &mut self.exp_studio,
            DocGroup::Parser => &mut self.exp_parser,
        }
    }

    pub fn ui(&mut self, ui: &mut Ui, toast: &mut Option<String>) {
        let total = ui.available_rect_before_wrap();
        ui.painter()
            .rect_filled(total, CornerRadius::ZERO, BG_CANVAS);

        let nav_w = 272.0;
        let nav_rect = egui::Rect::from_min_size(total.min, vec2(nav_w, total.height()));
        let content_rect =
            egui::Rect::from_min_max(pos2(total.left() + nav_w, total.top()), total.max);

        let hl = hairline(ui.ctx());
        ui.painter()
            .rect_filled(nav_rect, CornerRadius::ZERO, BG_PANEL_SUB);
        ui.painter().line_segment(
            [
                pos2(nav_rect.right() - 0.5, nav_rect.top()),
                pos2(nav_rect.right() - 0.5, nav_rect.bottom()),
            ],
            Stroke::new(hl, BORDER),
        );

        let mut nav_ui =
            ui.new_child(egui::UiBuilder::new().max_rect(nav_rect.shrink2(vec2(10.0, 12.0))));
        self.draw_nav(&mut nav_ui);

        let mut body_ui = ui.new_child(egui::UiBuilder::new().max_rect(content_rect));
        body_ui
            .painter()
            .rect_filled(content_rect, CornerRadius::ZERO, BG_MAIN);

        ScrollArea::vertical()
            .id_salt("docs_body_scroll")
            .auto_shrink([false, false])
            .show(&mut body_ui, |ui| {
                Frame::new()
                    .inner_margin(Margin::symmetric(34, 24))
                    .show(ui, |ui| {
                        ui.set_max_width(860.0);
                        self.draw_breadcrumb(ui, toast);
                        ui.add_space(10.0);
                        match self.active_topic {
                            DocTopic::CashShopFlags => self.draw_cashshop_flags(ui, toast),
                            DocTopic::CashShopSlotsSync => self.draw_cashshop_slots_sync(ui),
                            DocTopic::MapsChannels => self.draw_maps_channels(ui, toast),
                            DocTopic::PotionInstantEffects => self.draw_potion_instant_effects(ui),
                            DocTopic::EffectParameters => self.draw_effect_parameters(ui),
                            DocTopic::StudioWorkspace => self.draw_studio_workspace(ui),
                            DocTopic::SpriteDxt1 => self.draw_sprite_dxt1(ui),
                            DocTopic::ParserLayouts => self.draw_parser_layouts(ui),
                            DocTopic::ParserWorkflow => self.draw_parser_workflow(ui, toast),
                        }
                        ui.add_space(28.0);
                    });
            });
    }

    fn draw_nav(&mut self, ui: &mut Ui) {
        let hl = hairline(ui.ctx());
        // Header + Expand/Collapse all
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("D O C U M E N T A T I O N")
                    .font(FontId::proportional(9.5))
                    .color(TEXT_MUTED)
                    .strong(),
            );
            ui.with_layout(egui::Layout::right_to_left(Align::Center), |ui| {
                if ui
                    .add(
                        egui::Button::new(
                            RichText::new("−")
                                .font(FontId::monospace(12.0))
                                .color(TEXT_MUTED),
                        )
                        .frame(false),
                    )
                    .on_hover_text("Collapse all groups")
                    .clicked()
                {
                    self.exp_general = false;
                    self.exp_studio = false;
                    self.exp_parser = false;
                }
                if ui
                    .add(
                        egui::Button::new(
                            RichText::new("+")
                                .font(FontId::monospace(12.0))
                                .color(TEXT_MUTED),
                        )
                        .frame(false),
                    )
                    .on_hover_text("Expand all groups")
                    .clicked()
                {
                    self.exp_general = true;
                    self.exp_studio = true;
                    self.exp_parser = true;
                }
            });
        });
        ui.add_space(6.0);

        // Search filter
        Frame::new()
            .fill(BG_CANVAS)
            .stroke(Stroke::new(hl, BORDER))
            .corner_radius(CornerRadius::same(5))
            .inner_margin(Margin::symmetric(8, 4))
            .show(ui, |ui| {
                ui.horizontal(|ui| {
                    ui.add(
                        egui::TextEdit::singleline(&mut self.search_query)
                            .frame(Frame::NONE)
                            .hint_text("Filter topics...")
                            .desired_width(ui.available_width() - 18.0)
                            .font(FontId::proportional(11.5)),
                    );
                    if !self.search_query.is_empty()
                        && ui
                            .add(
                                egui::Button::new(
                                    RichText::new("x")
                                        .font(FontId::monospace(10.5))
                                        .color(TEXT_MUTED),
                                )
                                .frame(false),
                            )
                            .clicked()
                    {
                        self.search_query.clear();
                    }
                });
            });
        ui.add_space(10.0);

        let q = self.search_query.trim().to_ascii_lowercase();
        ScrollArea::vertical()
            .id_salt("docs_nav_scroll")
            .auto_shrink([false, false])
            .show(ui, |ui| {
                for group in [DocGroup::General, DocGroup::Studio, DocGroup::Parser] {
                    let matching: Vec<&TopicMeta> = TOPICS
                        .iter()
                        .filter(|t| {
                            t.group == group
                                && (q.is_empty()
                                    || t.title.to_ascii_lowercase().contains(&q)
                                    || t.keywords.contains(&q))
                        })
                        .collect();
                    if matching.is_empty() {
                        continue;
                    }

                    let is_open = if !q.is_empty() {
                        true
                    } else {
                        *self.group_expanded(group)
                    };

                    let (g_rect, g_resp) =
                        ui.allocate_exact_size(vec2(ui.available_width(), 26.0), Sense::click());
                    if g_resp.hovered() {
                        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                        ui.painter()
                            .rect_filled(g_rect, CornerRadius::same(4), BG_HOVER);
                    }
                    let tri_c = pos2(g_rect.left() + 10.0, g_rect.center().y);
                    paint_disclosure_triangle(
                        ui.painter(),
                        tri_c,
                        is_open,
                        TEXT_MUTED,
                    );
                    ui.painter().text(
                        pos2(g_rect.left() + 22.0, g_rect.center().y),
                        Align2::LEFT_CENTER,
                        group.label().to_ascii_uppercase(),
                        crate::theme::font_bold(9.5),
                        TEXT_SECONDARY,
                    );
                    if g_resp.clicked() && q.is_empty() {
                        let flag = self.group_expanded(group);
                        *flag = !*flag;
                    }

                    if is_open {
                        for meta in matching {
                            let selected = self.active_topic == meta.id;
                            let (t_rect, t_resp) = ui.allocate_exact_size(
                                vec2(ui.available_width(), 27.0),
                                Sense::click(),
                            );
                            if t_resp.hovered() {
                                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                            }
                            if selected {
                                ui.painter().rect_filled(
                                    t_rect,
                                    CornerRadius::same(4),
                                    ACCENT_TINT,
                                );
                                ui.painter().rect_filled(
                                    egui::Rect::from_min_size(
                                        pos2(t_rect.left() + 12.0, t_rect.top() + 5.0),
                                        vec2(2.0, t_rect.height() - 10.0),
                                    ),
                                    CornerRadius::same(1),
                                    ACCENT,
                                );
                            } else if t_resp.hovered() {
                                ui.painter().rect_filled(
                                    t_rect,
                                    CornerRadius::same(4),
                                    BG_HOVER,
                                );
                            }
                            let text_clip =
                                egui::Rect::from_min_max(pos2(t_rect.left() + 20.0, t_rect.top()), pos2(t_rect.right() - 8.0, t_rect.bottom()));
                            ui.painter().with_clip_rect(text_clip).text(
                                pos2(t_rect.left() + 22.0, t_rect.center().y),
                                Align2::LEFT_CENTER,
                                meta.title,
                                if selected {
                                    crate::theme::font_bold(11.8)
                                } else {
                                    FontId::proportional(11.8)
                                },
                                if selected { ACCENT_TEXT } else { TEXT_PRIMARY },
                            );
                            if t_resp.clicked() {
                                self.active_topic = meta.id;
                            }
                        }
                    }
                    ui.add_space(6.0);
                }
            });
    }

    fn draw_breadcrumb(&self, ui: &mut Ui, toast: &mut Option<String>) {
        let meta = TOPICS
            .iter()
            .find(|t| t.id == self.active_topic)
            .unwrap_or(&TOPICS[0]);

        ui.horizontal(|ui| {
            ui.label(RichText::new("Docs").font(FontId::proportional(11.5)).color(TEXT_MUTED));
            ui.label(RichText::new("/").font(FontId::proportional(11.5)).color(TEXT_DIM));
            ui.label(
                RichText::new(meta.group.label())
                    .font(FontId::proportional(11.5))
                    .color(TEXT_MUTED),
            );
            ui.label(RichText::new("/").font(FontId::proportional(11.5)).color(TEXT_DIM));
            ui.label(
                RichText::new(meta.title)
                    .font(FontId::proportional(11.5))
                    .color(ACCENT_TEXT),
            );

            if matches!(
                self.active_topic,
                DocTopic::CashShopFlags | DocTopic::CashShopSlotsSync
            ) {
                ui.with_layout(egui::Layout::right_to_left(Align::Center), |ui| {
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Copy),
                        "Copy Markdown",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .on_hover_text("Copy CashShop reference Markdown (docs/CASHSHOP_REFERENCE.md)")
                    .clicked()
                    {
                        ui.ctx().copy_text(CASHSHOP_MD.to_string());
                        *toast = Some("Copied CASHSHOP_REFERENCE.md to clipboard.".into());
                    }
                });
            } else if matches!(
                self.active_topic,
                DocTopic::PotionInstantEffects | DocTopic::EffectParameters
            ) {
                ui.with_layout(egui::Layout::right_to_left(Align::Center), |ui| {
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Copy),
                        "Copy Markdown",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .on_hover_text("Copy Potion & EffectParameter reference Markdown (docs/POTION_EFFECTS_REFERENCE.md)")
                    .clicked()
                    {
                        ui.ctx().copy_text(POTION_EFFECTS_MD.to_string());
                        *toast = Some("Copied POTION_EFFECTS_REFERENCE.md to clipboard.".into());
                    }
                });
            }
        });
    }

    fn current_item_part(&self) -> (String, u8) {
        let s0 = if self.flag_ne { "ne" } else { "0" };
        let s1 = if self.flag_be { "be" } else { "0" };
        let s2 = if self.flag_hi { "hi" } else { "0" };
        let s3 = if self.flag_gm { "gm" } else { "0" };
        let s4 = if self.flag_li { "li" } else { "0" };
        let bits = (if self.flag_ne { 0x10 } else { 0 })
            | (if self.flag_be { 0x08 } else { 0 })
            | (if self.flag_hi { 0x04 } else { 0 })
            | (if self.flag_gm { 0x02 } else { 0 })
            | (if self.flag_li { 0x01 } else { 0 });
        (format!("{s0}/{s1}/{s2}/{s3}/{s4}"), bits)
    }

    fn draw_cashshop_flags(&mut self, ui: &mut Ui, toast: &mut Option<String>) {
        doc_h1(
            ui,
            "CashShop Flags & Bitmask (ItemPart)",
            "Badge and filter flags are configured as a 5-segment string on the server and a 5-bit mask on the client.",
        );

        doc_callout(
            ui,
            "RULE",
            ACCENT,
            ACCENT_TINT,
            "Server CashShop.dat (ItemPart) and Client itemcash.edf (ItemPartBits) must match on the same row index (0..999).",
        );

        ui.add_space(16.0);
        doc_h2(ui, "Bitmask & Segment Mapping");
        doc_p(
            ui,
            "CashShop.dat encodes 5 slash-separated tokens (seg0/seg1/seg2/seg3/seg4). Disabled segments use '0'. itemcash.edf packs the same flags into ItemPartBits.",
        );
        ui.add_space(8.0);

        let seg_headers = ["Segment", "Active", "Off", "Client Bit", "Dec", "Hex", "UI Behavior"];
        let seg_rows: &[&[(&str, Color32)]] = &[
            &[("seg0", TYPE_CODE), ("ne", TYPE_STRING), ("0", TEXT_DIM), ("1 << 4", TYPE_HEX), ("16", TYPE_INT), ("0x10", TYPE_HEX), ("New badge and New filter tab", TEXT_SECONDARY)],
            &[("seg1", TYPE_CODE), ("be", TYPE_STRING), ("0", TEXT_DIM), ("1 << 3", TYPE_HEX), ("8", TYPE_INT), ("0x08", TYPE_HEX), ("Best badge (top seller)", TEXT_SECONDARY)],
            &[("seg2", TYPE_CODE), ("hi", TYPE_STRING), ("0", TEXT_DIM), ("1 << 2", TYPE_HEX), ("4", TYPE_INT), ("0x04", TYPE_HEX), ("Hit badge (popular item)", TEXT_SECONDARY)],
            &[("seg3", TYPE_CODE), ("gm", TYPE_STRING), ("0", TEXT_DIM), ("1 << 1", TYPE_HEX), ("2", TYPE_INT), ("0x02", TYPE_HEX), ("GM badge (GM recommendation)", TEXT_SECONDARY)],
            &[("seg4", TYPE_CODE), ("li", TYPE_STRING), ("0", TEXT_DIM), ("1 << 0", TYPE_HEX), ("1", TYPE_INT), ("0x01", TYPE_HEX), ("Limited badge (limited offer)", TEXT_SECONDARY)],
        ];
        doc_table(ui, &seg_headers, &[72.0, 58.0, 48.0, 76.0, 50.0, 56.0, 420.0], seg_rows);

        ui.add_space(20.0);
        doc_h2(ui, "Interactive Flag Calculator");
        doc_p(
            ui,
            "Toggle badges below to generate the exact server string and client bitmask.",
        );
        ui.add_space(6.0);

        let hl = hairline(ui.ctx());
        let calc_resp = Frame::new()
            .fill(BG_PANEL_SUB)
            .stroke(Stroke::new(hl, BORDER_LIGHT))
            .corner_radius(CornerRadius::same(5))
            .inner_margin(Margin::symmetric(14, 12))
            .show(ui, |ui| {
                ui.horizontal_wrapped(|ui| {
                    flag_pill(ui, &mut self.flag_ne, "ne (New)", "0x10", ACCENT, ACCENT_TINT);
                    flag_pill(ui, &mut self.flag_be, "be (Best)", "0x08", AMBER, AMBER_TINT);
                    flag_pill(ui, &mut self.flag_hi, "hi (Hit)", "0x04", SKY, SKY_TINT);
                    flag_pill(ui, &mut self.flag_gm, "gm (GM)", "0x02", VIOLET, VIOLET_TINT);
                    flag_pill(ui, &mut self.flag_li, "li (Limited)", "0x01", AMBER, AMBER_TINT);
                    ui.with_layout(egui::Layout::right_to_left(Align::Center), |ui| {
                        if studio_compact_btn(
                            ui,
                            Some(StudioIcon::Reset),
                            "Reset",
                            ButtonVariant::Secondary,
                            true,
                        )
                        .clicked()
                        {
                            self.flag_ne = false;
                            self.flag_be = false;
                            self.flag_hi = false;
                            self.flag_gm = false;
                            self.flag_li = false;
                        }
                    });
                });

                ui.add_space(10.0);
                draw_hairline(ui);
                ui.add_space(10.0);

                let (part_str, bits) = self.current_item_part();
                let hex_str = format!("0x{bits:02x}");
                ui.horizontal_wrapped(|ui| {
                    ui.label(RichText::new("Server:").font(FontId::proportional(11.5)).color(TEXT_MUTED));
                    code_chip(ui, &part_str, TYPE_STRING);
                    if studio_compact_btn(ui, Some(StudioIcon::Copy), "Copy", ButtonVariant::Secondary, true).clicked() {
                        ui.ctx().copy_text(part_str.clone());
                        *toast = Some(format!("Copied ItemPart: {part_str}"));
                    }
                    ui.add_space(16.0);
                    ui.label(RichText::new("Client:").font(FontId::proportional(11.5)).color(TEXT_MUTED));
                    code_chip(ui, &format!("{bits} ({hex_str})"), TYPE_INT);
                    if studio_compact_btn(ui, Some(StudioIcon::Copy), "Copy Hex", ButtonVariant::Secondary, true).clicked() {
                        ui.ctx().copy_text(hex_str.clone());
                        *toast = Some(format!("Copied ItemPartBits: {hex_str}"));
                    }
                    ui.add_space(12.0);
                    ui.label(
                        RichText::new(format!("bin {bits:05b}"))
                            .font(FontId::monospace(11.5))
                            .color(TYPE_HEX),
                    );
                });
            });
        let cr = calc_resp.response.rect;
        ui.painter().line_segment(
            [pos2(cr.left() + 4.0, cr.top() + 1.0), pos2(cr.right() - 4.0, cr.top() + 1.0)],
            Stroke::new(hl, BEVEL_TOP),
        );

        ui.add_space(20.0);
        doc_h2(ui, "Verified Live Combinations (AoP 4.15)");
        let combo_headers = ["ItemPart", "Bits", "Hex", "Binary", "Live Sample", "Badges"];
        let combo_rows: &[&[(&str, Color32)]] = &[
            &[("0/0/0/0/0", TYPE_STRING), ("0", TYPE_INT), ("0x00", TYPE_HEX), ("00000", TEXT_MUTED), ("cash268 (ipcsa06)", TYPE_CODE), ("None", TEXT_SECONDARY)],
            &[("ne/0/0/0/0", TYPE_STRING), ("16", TYPE_INT), ("0x10", TYPE_HEX), ("10000", TEXT_MUTED), ("cash001 (ipwhp02)", TYPE_CODE), ("New", TEXT_SECONDARY)],
            &[("0/0/hi/0/0", TYPE_STRING), ("4", TYPE_INT), ("0x04", TYPE_HEX), ("00100", TEXT_MUTED), ("cash010 (iqcsa10)", TYPE_CODE), ("Hit", TEXT_SECONDARY)],
            &[("ne/0/hi/0/0", TYPE_STRING), ("20", TYPE_INT), ("0x14", TYPE_HEX), ("10100", TEXT_MUTED), ("cash002 (ipcsb19)", TYPE_CODE), ("New + Hit", TEXT_SECONDARY)],
            &[("0/0/hi/gm/0", TYPE_STRING), ("6", TYPE_INT), ("0x06", TYPE_HEX), ("00110", TEXT_MUTED), ("cash256 (ipcsa39)", TYPE_CODE), ("Hit + GM", TEXT_SECONDARY)],
            &[("0/be/hi/0/0", TYPE_STRING), ("12", TYPE_INT), ("0x0C", TYPE_HEX), ("01100", TEXT_MUTED), ("cash003 (recsa01)", TYPE_CODE), ("Best + Hit", TEXT_SECONDARY)],
            &[("0/be/hi/0/li", TYPE_STRING), ("13", TYPE_INT), ("0x0D", TYPE_HEX), ("01101", TEXT_MUTED), ("cash095 (iacsa01)", TYPE_CODE), ("Best + Hit + Limited", TEXT_SECONDARY)],
            &[("0/be/hi/gm/0", TYPE_STRING), ("14", TYPE_INT), ("0x0E", TYPE_HEX), ("01110", TEXT_MUTED), ("cash265 (ipcsa03)", TYPE_CODE), ("Best + Hit + GM", TEXT_SECONDARY)],
            &[("ne/0/0/0/li", TYPE_STRING), ("17", TYPE_INT), ("0x11", TYPE_HEX), ("10001", TEXT_MUTED), ("cash231 (ipevn04)", TYPE_CODE), ("New + Limited", TEXT_SECONDARY)],
            &[("ne/0/0/gm/0", TYPE_STRING), ("18", TYPE_INT), ("0x12", TYPE_HEX), ("10010", TEXT_MUTED), ("cash243 (ipcsb09)", TYPE_CODE), ("New + GM", TEXT_SECONDARY)],
        ];
        doc_table(ui, &combo_headers, &[126.0, 56.0, 58.0, 68.0, 175.0, 260.0], combo_rows);
    }

    fn draw_cashshop_slots_sync(&self, ui: &mut Ui) {
        doc_h1(
            ui,
            "CashShop Slots, Events & Sync",
            "How RF Online AoP 4.15 routes CashShop rows into banners, category tabs, events, and server/client validation.",
        );

        doc_h2(ui, "Slot Routing & Flags (RF_Online_415.bin.c)");
        let slot_headers = ["Field / Range", "Values", "Runtime Behavior"];
        let slot_rows: &[&[(&str, Color32)]] = &[
            &[("Index 0..8", TYPE_CODE), ("cash001..cash009", TYPE_STRING), ("Top Featured Banner area (first 3 active entries rendered).", TEXT_SECONDARY)],
            &[("Index >= 9", TYPE_CODE), ("cash010..cash1000", TYPE_STRING), ("Regular Cash Shop catalog sorted by ItemKind tab.", TEXT_SECONDARY)],
            &[("Empty Placeholders", TYPE_CODE), ("554..999", TYPE_INT), ("Unused slots (iyhaa02, price 999999, IsView = 0).", TEXT_SECONDARY)],
            &[("IsView", TYPE_CODE), ("0 / 1", TYPE_INT), ("0 = hidden from UI; 1 = visible if target item IsCash == 1.", TEXT_SECONDARY)],
            &[("Discount", TYPE_CODE), ("-1 / 0..N", TYPE_INT), ("-1 = no discount (live AoP 4.15 default).", TEXT_SECONDARY)],
            &[("Event1 (m_nCsEvent[0])", TYPE_CODE), ("0, 1, 2, 3", TYPE_INT), ("1..3 = Set Plus Event slot 1..3; 0 = disabled.", TEXT_SECONDARY)],
            &[("Event2 (m_nCsEvent[1])", TYPE_CODE), ("0 / 1", TYPE_INT), ("1 = include item in Event category tab (16); 0 = disabled.", TEXT_SECONDARY)],
            &[("Event3..Event8", TYPE_CODE), ("0", TEXT_DIM), ("Reserved (always 0 in live AoP 4.15).", TEXT_SECONDARY)],
        ];
        doc_table(ui, &slot_headers, &[180.0, 150.0, 470.0], slot_rows);

        ui.add_space(20.0);
        doc_h2(ui, "4-File Parity Checklist");
        let sync_headers = ["Side", "File", "Record", "Must Stay Synchronized"];
        let sync_rows: &[&[(&str, Color32)]] = &[
            &[("Server", ACCENT_TEXT), ("Script\\CashShop.dat", TYPE_CODE), ("240 B x 1000", TEXT_MUTED), ("Code, CashCode, CsPrice, IsView, ItemPart, Discount, Event1..8", TEXT_SECONDARY)],
            &[("Server", ACCENT_TEXT), ("Script\\CashShop_str.dat", TYPE_CODE), ("104 B x 1000", TEXT_MUTED), ("Value1..9 regional prices (kor..tpe)", TEXT_SECONDARY)],
            &[("Client", SKY), ("DataTable\\itemcash.edf", TYPE_CODE), ("64 B x 1000", TEXT_MUTED), ("ItemKind, CashCode (clcode), IsView, ItemPartBits, Discount, Event1..8", TEXT_SECONDARY)],
            &[("Client", SKY), ("DataTable\\<loc>\\NDItemCash.edf", TYPE_CODE), ("4 B x 1000", TEXT_MUTED), ("uint32 price per row matching CsPrice (en-ph, ru-ru)", TEXT_SECONDARY)],
        ];
        doc_table(ui, &sync_headers, &[68.0, 225.0, 105.0, 400.0], sync_rows);

        ui.add_space(12.0);
        doc_callout(
            ui,
            "WARN",
            AMBER,
            AMBER_TINT,
            "If the target item does not have IsCash == 1 in Item.edf / server item DAT, the client drops it with '-- Not CashItem --'.",
        );
    }

    fn draw_maps_channels(&self, ui: &mut Ui, toast: &mut Option<String>) {
        doc_h1(
            ui,
            "Maps & Channel Limits",
            "Verified engine boundaries across ZoneServer, Client RF_Online.bin, SynaptixGuard, and HD Radar.",
        );

        let headers = ["Subsystem", "Hard Limit", "Current", "Notes"];
        let rows: &[&[(&str, Color32)]] = &[
            &[("ZoneServer Engine", TYPE_CODE), ("100 maps", TYPE_INT), ("76 / 100", ACCENT_TEXT), ("Fixed [100] arrays (szMapName, g_AreaIndexTable).", TEXT_SECONDARY)],
            &[("ZoneServer GUI Map Tab", TYPE_CODE), ("60 tree items", TYPE_INT), ("Patched -> 60", ACCENT_TEXT), ("CMapTab::m_hMap[60] patched in AutoLoot.cpp (0xA8D1 / 0xAE4F).", TEXT_SECONDARY)],
            &[("Client MapLimitPatch", TYPE_CODE), ("127 (imm8)", TYPE_INT), ("Synced by Server", ACCENT_TEXT), ("ControlPlane patches cmp [eax+8], imm8 at VA 0x0075C5F8.", TEXT_SECONDARY)],
            &[("Wire Protocol MapCode", TYPE_CODE), ("255 (uint8)", TYPE_INT), ("Protocol cap", TEXT_MUTED), ("1-byte byMapCode in packets caps maximum addressable maps at 255.", TEXT_SECONDARY)],
            &[("HD Radar (radar.index)", TYPE_CODE), ("1,024 rows", TYPE_INT), ("84 / 1,024", ACCENT_TEXT), ("Baked via RadarBake.py; channels alias base map *-radar.spr.", TEXT_SECONDARY)],
        ];
        doc_table(ui, &headers, &[175.0, 110.0, 120.0, 395.0], rows);

        ui.add_space(18.0);
        doc_h2(ui, "Channel No-Drop Architecture (_Ch2 / _Ch3)");
        doc_p(
            ui,
            "Channel maps reuse base client .bsp/.r3t geometry via Map.edf Location and clone server spawn files. Monster item drops are suppressed in Synaptix-core.dll (AutoLoot::hkCheckLootItem) based on Map_Data.spt suffixes while keeping EXP normal.",
        );
        ui.add_space(8.0);
        doc_code_block(
            ui,
            "Synaptix/Mods/Mod_ChannelNoDrop.lua",
            "Suffixes = { '_Ch2', '_Ch3' }  -- Suppresses monster loot while preserving normal EXP",
            toast,
        );
        ui.add_space(8.0);
        doc_callout(
            ui,
            "NOTE",
            SKY,
            SKY_TINT,
            "Config lives in Synaptix/Config/ModConfig.lua (ChannelNoDrop) and Synaptix/Mods/Mod_ChannelNoDrop.lua (Suffixes = {'_Ch2', '_Ch3'}).",
        );
    }

    fn draw_studio_workspace(&self, ui: &mut Ui) {
        doc_h1(
            ui,
            "Workspace & Keyboard Shortcuts",
            "Navigation, version switching, and modal behavior in Synaptix Studio.",
        );

        doc_h2(ui, "Version Switcher & Directories");
        doc_p(
            ui,
            "Use the top titlebar pill (AoP 4.15 / RF 4.55) to switch the active workspace root under Synaptix Studio/<version>/. ParserStudio reads schemas matched to the active layout, while File -> Open Folder lets you inspect any external Client DataTable or Server Script folder.",
        );
        ui.add_space(14.0);

        doc_h2(ui, "Global Keyboard Shortcuts");
        let headers = ["Shortcut", "Scope", "Action"];
        let rows: &[&[(&str, Color32)]] = &[
            &[("Enter", TYPE_CODE), ("All Modals & Inputs", TEXT_SECONDARY), ("Submit / Activate / Verify / Confirm OK.", TEXT_SECONDARY)],
            &[("Esc", TYPE_CODE), ("All Modals & Popups", TEXT_SECONDARY), ("Cancel / Dismiss the top-most modal.", TEXT_SECONDARY)],
            &[("F12", TYPE_CODE), ("Global Window", TEXT_SECONDARY), ("Open Developer Access code modal.", TEXT_SECONDARY)],
            &[("Ctrl+K", TYPE_CODE), ("ParserStudio", TEXT_SECONDARY), ("Open Command Palette.", TEXT_SECONDARY)],
            &[("Ctrl+F / Ctrl+H", TYPE_CODE), ("ParserStudio", TEXT_SECONDARY), ("Open Find & Replace dialog.", TEXT_SECONDARY)],
            &[("Ctrl+G", TYPE_CODE), ("ParserStudio", TEXT_SECONDARY), ("Go to Row index.", TEXT_SECONDARY)],
        ];
        doc_table(ui, &headers, &[140.0, 180.0, 440.0], rows);
    }

    fn draw_sprite_dxt1(&self, ui: &mut Ui) {
        doc_h1(
            ui,
            "Sprite Studio & DXT1 Atlases",
            "Viewing, extracting, and losslessly patching RF Online .spr, .dds, and .bmp textures.",
        );

        let headers = ["Asset Type", "Format", "Grid / Notes"];
        let rows: &[&[(&str, Color32)]] = &[
            &[("Item Icons (item.spr)", TYPE_CODE), ("DXT1 / DXT5 SPR v1.1", TYPE_STRING), ("Multi-sheet atlas with 64x64 item slots; supports lossless block patch.", TEXT_SECONDARY)],
            &[("Minimaps (Map/*.spr)", TYPE_CODE), ("DXT1 SPR v1.1", TYPE_STRING), ("512x512 texture; north-up aligned to .bsp bounds.", TEXT_SECONDARY)],
            &[("HD Radar (*-radar.spr)", TYPE_CODE), ("DXT1 2048x2048", TYPE_STRING), ("Generated by RadarBake.py; registered in Synaptix/Maps/radar.index.", TEXT_SECONDARY)],
        ];
        doc_table(ui, &headers, &[185.0, 165.0, 430.0], rows);

        ui.add_space(14.0);
        doc_callout(
            ui,
            "RULE",
            AMBER,
            AMBER_TINT,
            "DXT1 uses 1-bit alpha transparency. Composite glowing or semi-transparent icons over a solid dark background (e.g. RGB 8,8,8) before patching.",
        );
    }

    fn draw_parser_layouts(&self, ui: &mut Ui) {
        doc_h1(
            ui,
            "EDF Envelopes & Container Layouts",
            "Binary containers and item code encodings supported natively by synaptix-parser.",
        );

        doc_h2(ui, "EDF Encryption Envelopes");
        doc_p(
            ui,
            "Client .edf files start with the 29-byte OdinTeam magic header, u32 payload length, cipher payload, and 256-byte key. synaptix-parser supports both standard PlusMinus (key after payload, transformed via sub_5CBB00) and legacy Xor envelopes, re-sealing untouched envelopes byte-for-byte.",
        );
        ui.add_space(14.0);

        doc_h2(ui, "Container Layouts");
        let headers = ["Layout", "Typical Files", "Structure"];
        let rows: &[&[(&str, Color32)]] = &[
            &[("F1", TYPE_CODE), ("Item.edf, Character.edf, Skill.edf", TYPE_STRING), ("[u16 0xF1nn][u32 len][u32 self_off][count][row_size][rows].", TEXT_SECONDARY)],
            &[("Chain", TYPE_CODE), ("Store.edf, itemcash.edf, SetItemEff.edf", TYPE_STRING), ("Repeated [count][row_size][rows] blocks to EOF.", TEXT_SECONDARY)],
            &[("Server", TYPE_CODE), ("*.dat (StoreList, CashShop, TOWNItem)", TYPE_STRING), ("[count][ncols][row_size][rows].", TEXT_SECONDARY)],
            &[("Stream", TYPE_CODE), ("NDItem.edf, NDCharacter.edf, NDStore.edf", TYPE_STRING), ("Variable-length localized strings indexed against host tables.", TEXT_SECONDARY)],
            &[("rfmap / rfndmap", TYPE_CODE), ("Map.edf, NDMap.edf", TYPE_STRING), ("Nested map headers, portals, portal links, mines, areas, minimaps.", TEXT_SECONDARY)],
        ];
        doc_table(ui, &headers, &[130.0, 260.0, 410.0], rows);
    }

    fn draw_parser_workflow(&self, ui: &mut Ui, toast: &mut Option<String>) {
        doc_h1(
            ui,
            "Localization Joins & Sync Workflow",
            "Keeping Parser input/output folders, localized ND tables, and live game binaries aligned.",
        );

        doc_callout(
            ui,
            "NOTE",
            ACCENT,
            ACCENT_TINT,
            "NDItem.edf and NDMap.edf store zero row counts of their own; Parser joins them positionally against host tables (Item.edf / Map.edf).",
        );

        ui.add_space(16.0);
        doc_h2(ui, "Key Consistency Rules");
        let headers = ["Rule", "Details"];
        let rows: &[&[(&str, Color32)]] = &[
            &[("NDMap <-> Map.edf", TYPE_CODE), ("Portal count and Area count per map must match Map.edf exactly.", TEXT_SECONDARY)],
            &[("Locale Fallback", TYPE_CODE), ("ND joins resolve active locale (en-ph / ru-ru) with sibling fallback.", TEXT_SECONDARY)],
            &[("Server <-> Client Sync", TYPE_CODE), ("Keep SynaptixGuard/content/client and Parser input/output updated before Deploy-Release.ps1 -Apply.", TEXT_SECONDARY)],
        ];
        doc_table(ui, &headers, &[180.0, 610.0], rows);

        ui.add_space(14.0);
        doc_code_block(
            ui,
            "RELEASE SYNC COMMAND",
            ".\\Deploy-Release.ps1 -Apply",
            toast,
        );
    }

    fn draw_potion_instant_effects(&mut self, ui: &mut Ui) {
        doc_h1(
            ui,
            "PotionItem & Instant Effects (TempEffectType)",
            "PotionItem.dat links via EffCode to PotionItemEffect.dat, which triggers Instant effects (TempEffectType) and/or up to 5 Continuous buffs/debuffs.",
        );

        doc_callout(
            ui,
            "LINKING",
            ACCENT,
            ACCENT_TINT,
            "PotionItem.dat (712 rows) -> EffCode -> PotionItemEffect.dat.Code (711 rows). Instant potions use TempEffectType; duration buffs use ContParamCode1..5 + ContEffSec1..7.",
        );

        ui.add_space(16.0);
        doc_h2(ui, "Key PotionItem & PotionItemEffect Fields");
        let f_headers = ["Field", "Values", "Meaning"];
        let f_rows: &[&[(&str, Color32)]] = &[
            &[("UseState", TYPE_CODE), ("0 / 1 / 3", TYPE_INT), ("0 = Alive/Normal, 1 = Dead (Revival), 3 = Any/Special.", TEXT_SECONDARY)],
            &[("ActTarget", TYPE_CODE), ("Bitmask", TYPE_STRING), ("10000/10000000 = Self, 01000 = Friendly, 00100 = Enemy, 11000 = Self+Party.", TEXT_SECONDARY)],
            &[("EffArea", TYPE_CODE), ("0 / 1 / 4", TYPE_INT), ("0 = Single target, 1 = Radius (EffAreaVal), 4 = Party/Wide.", TEXT_SECONDARY)],
            &[("ContEffectType", TYPE_CODE), ("-1 / 0 / 1", TYPE_INT), ("-1 = None (Instant only), 0 = Debuff, 1 = Buff.", TEXT_SECONDARY)],
            &[("ContParamCode1..5", TYPE_CODE), ("0 / 1 / 2", TYPE_INT), ("0 = EP.Rate (Multiplier), 1 = EP.Plus (Flat), 2 = EP.State (Status).", TEXT_SECONDARY)],
        ];
        doc_table(ui, &f_headers, &[150.0, 100.0, 540.0], f_rows);

        ui.add_space(18.0);
        doc_h2(ui, "Instant Potion Effects (TempEffectType 27..76)");
        self.draw_doc_filter_bar(ui, "Filter TempEffectType (e.g. HP, EXP, Gold, PT, Rune, Recall)...");
        ui.add_space(8.0);

        let q = self.ep_filter.trim().to_ascii_lowercase();
        let owned_rows: Vec<[(&str, Color32); 5]> = TEMP_EFFECT_ROWS
            .iter()
            .filter(|r| {
                q.is_empty()
                    || r.type_id.to_ascii_lowercase().contains(&q)
                    || r.example.to_ascii_lowercase().contains(&q)
                    || r.behavior.to_ascii_lowercase().contains(&q)
                    || r.value_hint.to_ascii_lowercase().contains(&q)
            })
            .map(|r| {
                [
                    (r.type_id, TYPE_INT),
                    (r.param_code, TYPE_HEX),
                    (r.value_hint, TYPE_STRING),
                    (r.example, TYPE_CODE),
                    (r.behavior, TEXT_SECONDARY),
                ]
            })
            .collect();
        let refs: Vec<&[(&str, Color32)]> = owned_rows.iter().map(|r| r.as_slice()).collect();
        let t_headers = ["Type", "Param", "TempValue1", "Example (Code/Eff)", "Behavior"];
        doc_table(ui, &t_headers, &[52.0, 56.0, 118.0, 134.0, 430.0], &refs);
    }

    fn draw_effect_parameters(&mut self, ui: &mut Ui) {
        doc_h1(
            ui,
            "EffectParameter (Rate / Plus / State / Have)",
            "Complete AoP 2016+ parameter enums from EffectParameter.lua used by ContParamCode1..5 + ContParamIndex1..5 (and passive EP.Have items).",
        );

        doc_callout(
            ui,
            "SOURCE",
            SKY,
            SKY_TINT,
            "EffectParameter.lua is complete for continuous/passive effects (Rate=0, Plus=1, State=2, Have=Passive). Instant potions (HP/FP/SP/EXP/PT/Recall) use TempEffectType instead.",
        );

        ui.add_space(12.0);
        ui.horizontal_wrapped(|ui| {
            let tabs: &[(u8, &str)] = &[
                (0, "All (207)"),
                (1, "Rate (Code 0)"),
                (2, "Plus (Code 1)"),
                (3, "State (Code 2)"),
                (4, "Have (Passive)"),
            ];
            for &(id, lbl) in tabs {
                let active = self.ep_tab == id;
                if studio_compact_btn(
                    ui,
                    None,
                    lbl,
                    if active {
                        ButtonVariant::Primary
                    } else {
                        ButtonVariant::Secondary
                    },
                    true,
                )
                .clicked()
                {
                    self.ep_tab = id;
                }
            }
        });
        ui.add_space(8.0);
        self.draw_doc_filter_bar(ui, "Search enum name, index, or description (e.g. Exp, Drop, Mine, Stealth, 34)...");
        ui.add_space(8.0);

        let q = self.ep_filter.trim().to_ascii_lowercase();
        let owned_rows: Vec<[(&str, Color32); 5]> = EFFECT_PARAM_ROWS
            .iter()
            .filter(|r| self.ep_tab == 0 || r.group == self.ep_tab)
            .filter(|r| {
                q.is_empty()
                    || r.group_label.to_ascii_lowercase().contains(&q)
                    || r.index.to_ascii_lowercase().contains(&q)
                    || r.enum_name.to_ascii_lowercase().contains(&q)
                    || r.meaning.to_ascii_lowercase().contains(&q)
            })
            .map(|r| {
                let gcol = match r.group {
                    1 => ACCENT,
                    2 => SKY,
                    3 => AMBER,
                    _ => VIOLET,
                };
                [
                    (r.group_label, gcol),
                    (r.code, TYPE_HEX),
                    (r.index, TYPE_INT),
                    (r.enum_name, TYPE_CODE),
                    (r.meaning, TEXT_SECONDARY),
                ]
            })
            .collect();
        let refs: Vec<&[(&str, Color32)]> = owned_rows.iter().map(|r| r.as_slice()).collect();
        let headers = ["Group", "Code", "Index", "Enum Name", "Meaning / Live Potion Example"];
        doc_table(ui, &headers, &[62.0, 48.0, 54.0, 236.0, 390.0], &refs);
    }

    fn draw_doc_filter_bar(&mut self, ui: &mut Ui, hint: &str) {
        let hl = hairline(ui.ctx());
        Frame::new()
            .fill(BG_CANVAS)
            .stroke(Stroke::new(hl, BORDER))
            .corner_radius(CornerRadius::same(5))
            .inner_margin(Margin::symmetric(10, 5))
            .show(ui, |ui| {
                ui.horizontal(|ui| {
                    ui.add(
                        egui::TextEdit::singleline(&mut self.ep_filter)
                            .frame(Frame::NONE)
                            .hint_text(hint)
                            .desired_width(ui.available_width() - 26.0)
                            .font(FontId::proportional(11.5)),
                    );
                    if !self.ep_filter.is_empty()
                        && ui
                            .add(
                                egui::Button::new(
                                    RichText::new("x")
                                        .font(FontId::monospace(10.5))
                                        .color(TEXT_MUTED),
                                )
                                .frame(false),
                            )
                            .clicked()
                    {
                        self.ep_filter.clear();
                    }
                });
            });
    }
}

fn doc_h1(ui: &mut Ui, title: &str, subtitle: &str) {
    ui.label(
        RichText::new(title)
            .font(crate::theme::font_bold(22.0))
            .color(TEXT_PRIMARY),
    );
    ui.add_space(4.0);
    ui.label(
        RichText::new(subtitle)
            .font(FontId::proportional(12.5))
            .color(TEXT_SECONDARY),
    );
    ui.add_space(12.0);
    draw_hairline(ui);
    ui.add_space(14.0);
}

fn doc_h2(ui: &mut Ui, title: &str) {
    ui.label(
        RichText::new(title)
            .font(crate::theme::font_bold(15.0))
            .color(TEXT_PRIMARY),
    );
    ui.add_space(6.0);
}

fn doc_p(ui: &mut Ui, text: &str) {
    ui.add(
        egui::Label::new(
            RichText::new(text)
                .font(FontId::proportional(12.0))
                .color(TEXT_SECONDARY),
        )
        .wrap(),
    );
}

fn doc_callout(ui: &mut Ui, tag: &str, accent: Color32, bg: Color32, body: &str) {
    let hl = hairline(ui.ctx());
    let inner = Frame::new()
        .fill(bg)
        .stroke(Stroke::new(hl, accent.gamma_multiply(0.32)))
        .corner_radius(CornerRadius::same(4))
        .inner_margin(Margin {
            left: 14,
            right: 14,
            top: 9,
            bottom: 9,
        })
        .show(ui, |ui| {
            ui.set_width(ui.available_width());
            ui.horizontal_wrapped(|ui| {
                ui.label(
                    RichText::new(tag)
                        .font(crate::theme::font_mono_bold(10.0))
                        .color(accent),
                );
                ui.add_space(6.0);
                ui.label(
                    RichText::new(body)
                        .font(FontId::proportional(12.0))
                        .color(TEXT_PRIMARY),
                );
            });
        })
        .response
        .rect;

    ui.painter().rect_filled(
        egui::Rect::from_min_size(inner.min, vec2(2.0, inner.height())),
        CornerRadius::ZERO,
        accent,
    );
    ui.painter().line_segment(
        [
            pos2(inner.left() + 3.0, inner.top() + 0.5),
            pos2(inner.right() - 3.0, inner.top() + 0.5),
        ],
        Stroke::new(hl, BEVEL_TOP),
    );
}

fn doc_code_block(ui: &mut Ui, label: &str, code: &str, toast: &mut Option<String>) {
    let hl = hairline(ui.ctx());
    let rect = Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(hl, BORDER))
        .corner_radius(CornerRadius::same(4))
        .inner_margin(Margin {
            left: 14,
            right: 10,
            top: 8,
            bottom: 8,
        })
        .show(ui, |ui| {
            ui.set_width(ui.available_width());
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new(label)
                        .font(FontId::monospace(9.5))
                        .color(TEXT_MUTED),
                );
                ui.with_layout(egui::Layout::right_to_left(Align::Center), |ui| {
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Copy),
                        "Copy",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                    {
                        ui.ctx().copy_text(code.to_string());
                        *toast = Some(format!("Copied: {code}"));
                    }
                });
            });
            ui.add_space(4.0);
            ui.add(
                egui::Label::new(
                    RichText::new(code)
                        .font(FontId::monospace(11.5))
                        .color(ACCENT_TEXT),
                )
                .wrap(),
            );
        })
        .response
        .rect;

    ui.painter().rect_filled(
        egui::Rect::from_min_size(rect.min, vec2(2.0, rect.height())),
        CornerRadius::ZERO,
        ACCENT,
    );
}

fn draw_hairline(ui: &mut Ui) {
    let hl = hairline(ui.ctx());
    let (r, _) = ui.allocate_exact_size(vec2(ui.available_width(), 1.0), Sense::hover());
    ui.painter().line_segment(
        [pos2(r.left(), r.center().y), pos2(r.right(), r.center().y)],
        Stroke::new(hl, BORDER),
    );
}

fn code_chip(ui: &mut Ui, text: &str, col: Color32) {
    let hl = hairline(ui.ctx());
    let rect = Frame::new()
        .fill(BG_CANVAS)
        .stroke(Stroke::new(hl, BORDER_LIGHT))
        .corner_radius(CornerRadius::same(4))
        .inner_margin(Margin {
            left: 10,
            right: 8,
            top: 3,
            bottom: 3,
        })
        .show(ui, |ui| {
            ui.label(RichText::new(text).font(FontId::monospace(12.0)).color(col).strong());
        })
        .response
        .rect;
    ui.painter().rect_filled(
        egui::Rect::from_min_size(rect.min, vec2(2.0, rect.height())),
        CornerRadius::ZERO,
        ACCENT,
    );
}

fn flag_pill(
    ui: &mut Ui,
    value: &mut bool,
    label: &str,
    hex: &str,
    accent: Color32,
    tint: Color32,
) {
    let text = format!("{label} {hex}");
    let font = FontId::monospace(10.5);
    let text_w = ui.painter().layout_no_wrap(text.clone(), font.clone(), TEXT_PRIMARY).size().x;
    let pill_w = (text_w + 32.0).max(106.0);
    let (rect, resp) = ui.allocate_exact_size(vec2(pill_w, 28.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let active = *value;
    let p = ui.painter();
    p.rect_filled(
        rect,
        CornerRadius::same(4),
        if active {
            tint
        } else if resp.hovered() {
            BG_HOVER
        } else {
            BG_CANVAS
        },
    );
    p.rect_stroke(
        rect,
        CornerRadius::same(4),
        Stroke::new(1.0, if active { accent } else { BORDER_LIGHT }),
        StrokeKind::Inside,
    );
    let dot_c = pos2(rect.left() + 12.0, rect.center().y);
    if active {
        p.circle_filled(dot_c, 3.5, accent);
    } else {
        p.circle_stroke(dot_c, 3.5, Stroke::new(1.0, TEXT_DIM));
    }
    p.text(
        pos2(rect.left() + 22.0, rect.center().y),
        Align2::LEFT_CENTER,
        &text,
        FontId::monospace(10.5),
        if active { TEXT_PRIMARY } else { TEXT_MUTED },
    );
    if resp.clicked() {
        *value = !*value;
    }
}

fn doc_table(ui: &mut Ui, headers: &[&str], widths: &[f32], rows: &[&[(&str, Color32)]]) {
    let hl = hairline(ui.ctx());
    let total_w: f32 = widths.iter().sum::<f32>().min(ui.available_width().max(640.0));
    let scale = total_w / widths.iter().sum::<f32>();

    // Metallic header bar with crisp top/bottom hairlines & 1px bevel
    let (h_rect, _) = ui.allocate_exact_size(vec2(total_w, 26.0), Sense::hover());
    paint_vertical_gradient(ui.painter(), h_rect, BG_CARD, BG_PANEL_SUB);
    ui.painter().line_segment(
        [pos2(h_rect.left(), h_rect.top() + 0.5), pos2(h_rect.right(), h_rect.top() + 0.5)],
        Stroke::new(hl, BEVEL_TOP),
    );
    ui.painter().line_segment(
        [pos2(h_rect.left(), h_rect.top()), pos2(h_rect.right(), h_rect.top())],
        Stroke::new(hl, BORDER),
    );
    ui.painter().line_segment(
        [pos2(h_rect.left(), h_rect.bottom()), pos2(h_rect.right(), h_rect.bottom())],
        Stroke::new(hl, BORDER_LIGHT),
    );
    let mut x = h_rect.left() + 8.0;
    for (hdr, &w) in headers.iter().zip(widths.iter()) {
        ui.painter().text(
            pos2(x, h_rect.center().y),
            Align2::LEFT_CENTER,
            hdr.to_ascii_uppercase(),
            crate::theme::font_bold(9.5),
            TEXT_MUTED,
        );
        x += w * scale;
    }

    for (ri, row) in rows.iter().enumerate() {
        let (r_rect, _) = ui.allocate_exact_size(vec2(total_w, 26.0), Sense::hover());
        if ri % 2 == 1 {
            ui.painter()
                .rect_filled(r_rect, CornerRadius::ZERO, BG_ROW_ALT.gamma_multiply(0.55));
        }
        ui.painter().line_segment(
            [pos2(r_rect.left(), r_rect.bottom()), pos2(r_rect.right(), r_rect.bottom())],
            Stroke::new(hl, BORDER.gamma_multiply(0.55)),
        );
        let mut rx = r_rect.left() + 8.0;
        for ((text, col), &w) in row.iter().zip(widths.iter()) {
            ui.painter().text(
                pos2(rx, r_rect.center().y),
                Align2::LEFT_CENTER,
                *text,
                FontId::monospace(11.0),
                *col,
            );
            rx += w * scale;
        }
    }
}
