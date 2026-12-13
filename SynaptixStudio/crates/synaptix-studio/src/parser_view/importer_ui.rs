use crate::theme::{
    self, ACCENT, ACCENT_TEXT, ACCENT_TINT, AMBER, AMBER_TINT, BEVEL_TOP, BG_HOVER, BG_PANEL_SUB,
    BG_SIDEBAR, BORDER, SKY, SKY_TINT, SUCCESS, SUCCESS_DARK, TEXT_BLUE, TEXT_DIM, TEXT_MUTED,
    TEXT_PRIMARY, TEXT_SECONDARY,
};
use crate::widgets::{
    modal_close_btn, paint_icon, studio_btn, studio_compact_btn, ButtonVariant, StudioIcon,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Id, Key, Layout,
    Modal, Rect, RichText, ScrollArea, Sense, Stroke, StrokeKind,
};
use std::collections::{HashMap, HashSet};
use std::path::PathBuf;
use synaptix_parser::extended_importer::{
    ExtendedApplyReport, ExtendedDomain, ExtendedImportOptions, ExtendedScanResult,
    ExtendedSelection,
};
use synaptix_parser::item_importer::{
    DonorScanResult, ImportApplyReport, ImportOptions, ImportSelection,
};
use synaptix_sprite::{extract_icon_rgba, parse_model_hex, SpriteDocument};

#[derive(Clone, Copy, PartialEq, Eq, Default)]
pub enum ImporterTab {
    #[default]
    Items,
    Extended,
}

pub struct ImporterModalState {
    pub open: bool,
    pub active_tab: ImporterTab,
    pub donor_dir: PathBuf,
    pub target_client_root: PathBuf,
    pub base_item_spr: PathBuf,
    pub scan: Option<DonorScanResult>,
    pub selected_category: usize,
    pub search_query: String,
    pub selected_keys: HashSet<(usize, usize)>,
    pub name_overrides: HashMap<(usize, usize), String>,
    pub merge_resource_edf: bool,
    pub copy_3d_assets: bool,
    pub patch_sprite_icons: bool,
    pub import_set_effects: bool,
    pub import_combines: bool,
    pub import_stores: bool,
    pub import_timers: bool,
    pub import_effects: bool,
    pub import_make_data: bool,
    pub only_existing_models: bool,
    pub last_report: Option<ImportApplyReport>,
    pub donor_spr: Option<SpriteDocument>,
    pub icon_textures: HashMap<(String, String), Option<egui::TextureHandle>>,
    pub ext_scan: Option<ExtendedScanResult>,
    pub ext_domain: ExtendedDomain,
    pub ext_search: String,
    pub ext_selected: HashSet<(ExtendedDomain, usize)>,
    pub ext_name_overrides: HashMap<(ExtendedDomain, usize), String>,
    pub ext_last_report: Option<ExtendedApplyReport>,
}

impl Default for ImporterModalState {
    fn default() -> Self {
        let tw_default = PathBuf::from(r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable");
        let donor_dir = if tw_default.is_dir() {
            tw_default
        } else {
            PathBuf::new()
        };
        Self {
            open: false,
            active_tab: ImporterTab::Items,
            donor_dir,
            target_client_root: PathBuf::new(),
            base_item_spr: PathBuf::new(),
            scan: None,
            selected_category: 6,
            search_query: String::new(),
            selected_keys: HashSet::new(),
            name_overrides: HashMap::new(),
            merge_resource_edf: true,
            copy_3d_assets: true,
            patch_sprite_icons: true,
            import_set_effects: true,
            import_combines: true,
            import_stores: false,
            import_timers: true,
            import_effects: true,
            import_make_data: false,
            only_existing_models: false,
            last_report: None,
            donor_spr: None,
            icon_textures: HashMap::new(),
            ext_scan: None,
            ext_domain: ExtendedDomain::PotionEffects,
            ext_search: String::new(),
            ext_selected: HashSet::new(),
            ext_name_overrides: HashMap::new(),
            ext_last_report: None,
        }
    }
}

pub enum ImporterAction {
    None,
    BrowseDonor,
    BrowseTargetClient,
    ScanDonor,
    ApplySelected(Vec<ImportSelection>, ImportOptions),
    ApplyExtended(Vec<ExtendedSelection>, ExtendedImportOptions),
}

fn draw_header_pill(ui: &mut egui::Ui, label: &str, text_col: Color32, fill_col: Color32) {
    egui::Frame::new()
        .fill(fill_col)
        .stroke(Stroke::new(1.0, text_col.gamma_multiply(0.35)))
        .corner_radius(CornerRadius::same(4))
        .inner_margin(egui::Margin::symmetric(6, 2))
        .show(ui, |ui| {
            ui.label(RichText::new(label).color(text_col).size(10.0).strong());
        });
}

fn draw_segmented_tab_bar(ui: &mut egui::Ui, state: &mut ImporterModalState) {
    let items_total = state.scan.as_ref().map(|s| s.candidates.len()).unwrap_or(0);
    let items_sel = state.selected_keys.len();
    let ext_total = state.ext_scan.as_ref().map(|s| s.candidates.len()).unwrap_or(0);
    let ext_sel = state.ext_selected.len();

    egui::Frame::new()
        .fill(BG_SIDEBAR)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(5))
        .inner_margin(egui::Margin::symmetric(4, 3))
        .show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = 4.0;
                for (tab, label, total, sel) in [
                    (ImporterTab::Items, "Items (44 Tables)", items_total, items_sel),
                    (
                        ImporterTab::Extended,
                        "Extended (Effects · Timers · Craft · Monsters)",
                        ext_total,
                        ext_sel,
                    ),
                ] {
                    let active = state.active_tab == tab;
                    let badge = if sel > 0 {
                        format!("{sel}/+{total}")
                    } else {
                        format!("+{total}")
                    };
                    let badge_col = if sel > 0 {
                        ACCENT
                    } else if total > 0 {
                        SKY
                    } else {
                        TEXT_DIM
                    };

                    let btn_frame = egui::Frame::new()
                        .fill(if active { ACCENT_TINT } else { Color32::TRANSPARENT })
                        .stroke(if active {
                            Stroke::new(1.0, ACCENT.gamma_multiply(0.45))
                        } else {
                            Stroke::NONE
                        })
                        .corner_radius(CornerRadius::same(4))
                        .inner_margin(egui::Margin::symmetric(10, 4));

                    let resp = btn_frame
                        .show(ui, |ui| {
                            ui.horizontal(|ui| {
                                ui.spacing_mut().item_spacing.x = 6.0;
                                ui.label(
                                    RichText::new(label)
                                        .color(if active { ACCENT_TEXT } else { TEXT_SECONDARY })
                                        .size(11.5)
                                        .strong(),
                                );
                                egui::Frame::new()
                                    .fill(if active {
                                        BG_SIDEBAR
                                    } else {
                                        BG_PANEL_SUB
                                    })
                                    .corner_radius(CornerRadius::same(3))
                                    .inner_margin(egui::Margin::symmetric(5, 1))
                                    .show(ui, |ui| {
                                        ui.label(
                                            RichText::new(badge)
                                                .color(badge_col)
                                                .monospace()
                                                .size(10.0)
                                                .strong(),
                                        );
                                    });
                            });
                        })
                        .response
                        .interact(Sense::click());

                    if resp.hovered() {
                        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                    }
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
                        state.active_tab = tab;
                    }
                }
            });
        });
}

pub fn draw_importer_modal(
    ctx: &egui::Context,
    state: &mut ImporterModalState,
    busy: bool,
) -> ImporterAction {
    if !state.open {
        return ImporterAction::None;
    }

    let mut action = ImporterAction::None;
    let mut close = false;

    Modal::new(Id::unique("parser_cross_version_importer_modal"))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(1080.0);
            ui.set_max_width(1080.0);
            ui.set_height(650.0);
            ui.set_max_height(650.0);

            // Header
            ui.horizontal(|ui| {
                let (ic_rect, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                paint_icon(ui.painter(), ic_rect.center(), 15.0, StudioIcon::Download, ACCENT);
                ui.label(
                    RichText::new("Cross-Version Item Importer (RF 4.55 -> AoP 4.15)")
                        .color(Color32::WHITE)
                        .size(14.5)
                        .strong(),
                );
                ui.add_space(6.0);
                if let Some(ref sc) = state.scan {
                    ui.label(
                        RichText::new(format!(
                            "Donor: {}  |  {} new items",
                            sc.donor_version.label(),
                            theme::format_count(sc.candidates.len()),
                        ))
                        .color(TEXT_BLUE)
                        .size(11.0),
                    );
                    if sc.donor_has_resource_edf {
                        draw_header_pill(
                            ui,
                            &format!("Resource.edf (+{} models)", sc.new_model_count),
                            AMBER,
                            AMBER_TINT,
                        );
                    } else {
                        draw_header_pill(ui, "No Resource.edf", TEXT_DIM, BG_PANEL_SUB);
                    }
                    if sc.donor_item_spr.is_some() {
                        draw_header_pill(
                            ui,
                            &format!("item.spr (+{} icons)", sc.new_icon_count),
                            SKY,
                            SKY_TINT,
                        );
                    } else {
                        draw_header_pill(ui, "No item.spr", TEXT_DIM, BG_PANEL_SUB);
                    }
                }
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if modal_close_btn(ui, "importer_modal_close").clicked() {
                        close = true;
                    }
                });
            });

            ui.add_space(5.0);
            draw_segmented_tab_bar(ui, state);
            ui.add_space(5.0);

            // Compact 2-Row Path Bar
            // Row 1: Donor DataTable + Browse + Scan Donor + Selected count
            ui.horizontal(|ui| {
                ui.add_sized(
                    vec2(106.0, 20.0),
                    egui::Label::new(RichText::new("Donor DataTable:").color(TEXT_MUTED).size(11.0)),
                );
                let mut dir_str = state.donor_dir.display().to_string();
                let resp = ui.add(
                    egui::TextEdit::singleline(&mut dir_str)
                        .desired_width(520.0)
                        .font(FontId::monospace(11.0)),
                );
                if resp.changed() {
                    state.donor_dir = PathBuf::from(dir_str);
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::FolderOpen),
                    "Browse...",
                    ButtonVariant::Secondary,
                    !busy,
                )
                .clicked()
                {
                    action = ImporterAction::BrowseDonor;
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::Search),
                    "Scan Donor",
                    ButtonVariant::Primary,
                    !busy && state.donor_dir.is_dir(),
                )
                .clicked()
                {
                    action = ImporterAction::ScanDonor;
                }

                let active_sel_count = match state.active_tab {
                    ImporterTab::Items => state.selected_keys.len(),
                    ImporterTab::Extended => state.ext_selected.len(),
                };
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.label(
                        RichText::new(format!("{active_sel_count} selected"))
                            .color(if active_sel_count == 0 {
                                TEXT_MUTED
                            } else {
                                ACCENT
                            })
                            .size(11.5)
                            .strong(),
                    );
                });
            });

            ui.add_space(3.0);

            // Row 2: Target Client Root + Browse + Pipeline Checkboxes
            ui.horizontal(|ui| {
                ui.add_sized(
                    vec2(106.0, 20.0),
                    egui::Label::new(
                        RichText::new("Target Client Root:").color(TEXT_MUTED).size(11.0),
                    ),
                );
                let mut target_str = state.target_client_root.display().to_string();
                let resp = ui.add(
                    egui::TextEdit::singleline(&mut target_str)
                        .hint_text("AoP 4.15 client folder (contains Chef/Mesh, SpriteImage...)")
                        .desired_width(330.0)
                        .font(FontId::monospace(11.0)),
                );
                if resp.changed() {
                    state.target_client_root = PathBuf::from(target_str);
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::FolderOpen),
                    "Browse...",
                    ButtonVariant::Secondary,
                    !busy,
                )
                .clicked()
                {
                    action = ImporterAction::BrowseTargetClient;
                }
                ui.add_space(4.0);
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing.x = 6.0;
                    ui.checkbox(&mut state.merge_resource_edf, "Resource.edf")
                        .on_hover_text(
                            "Merge missing mesh/bone/animation rows into Target Resource.edf",
                        );
                    ui.checkbox(&mut state.copy_3d_assets, "3D Mesh/Tex")
                        .on_hover_text(
                            "Copy missing .msh/.dds/.bbm/.bn/.ani files to Target Client Root",
                        );
                    if state.active_tab == ImporterTab::Items {
                        let spr_tip = if state.base_item_spr.as_os_str().is_empty() {
                            "Patch missing item icons into Target SpriteImage/item.spr".to_string()
                        } else {
                            format!(
                                "Patch missing item icons into item.spr (base: {})",
                                state.base_item_spr.display()
                            )
                        };
                        ui.checkbox(&mut state.patch_sprite_icons, "item.spr")
                            .on_hover_text(spr_tip);
                        ui.checkbox(&mut state.import_set_effects, "Set Effects")
                            .on_hover_text("Migrate matching ItemSetEffect.edf & SetItemEff.dat rows");
                        ui.checkbox(&mut state.import_combines, "Combines")
                            .on_hover_text("Migrate matching ItemCombine.edf & CombineTable.dat recipes");
                        ui.checkbox(&mut state.import_stores, "Store/Cash")
                            .on_hover_text("Migrate matching Store.edf, StoreList.dat, & ItemCash.edf entries");
                        ui.checkbox(&mut state.import_timers, "Timers")
                            .on_hover_text("Sync linked TimeItem.edf & TimeItem.dat entries");
                        ui.checkbox(&mut state.import_effects, "Effects")
                            .on_hover_text("Sync linked PotionItemEffect & BulletItemEffect entries");
                    }
                });
            });

            match state.active_tab {
                ImporterTab::Items => {
                    if let Some(ref rep) = state.last_report {
                        ui.add_space(4.0);
                        egui::Frame::new()
                            .fill(SUCCESS_DARK)
                            .stroke(Stroke::new(1.0, SUCCESS.gamma_multiply(0.45)))
                            .corner_radius(CornerRadius::same(4))
                            .inner_margin(egui::Margin::symmetric(8, 4))
                            .show(ui, |ui| {
                                ui.label(
                                    RichText::new(format!(
                                        "Last Apply: {} item(s) -> {} Client, {} ND, {} Server ({}) | Res: {}m+{}b+{}a | 3D: {}m+{}t | item.spr: {} | Rel: {} set, {} comb, {} store, {} tmr, {} eff",
                                        rep.imported_items,
                                        rep.client_tables_updated,
                                        rep.nditem_names_added,
                                        rep.server_files_updated.len(),
                                        rep.server_files_updated.join(", "),
                                        rep.resources_merged,
                                        rep.bones_merged,
                                        rep.animations_merged,
                                        rep.mesh_files_copied,
                                        rep.texture_files_copied,
                                        rep.icons_patched,
                                        rep.set_effects_imported,
                                        rep.combines_imported,
                                        rep.store_entries_added,
                                        rep.timers_imported,
                                        rep.effects_imported,
                                    ))
                                    .color(SUCCESS)
                                    .size(10.5),
                                );
                            });
                    }
                }
                ImporterTab::Extended => {
                    if let Some(ref rep) = state.ext_last_report {
                        ui.add_space(4.0);
                        egui::Frame::new()
                            .fill(SUCCESS_DARK)
                            .stroke(Stroke::new(1.0, SUCCESS.gamma_multiply(0.45)))
                            .corner_radius(CornerRadius::same(4))
                            .inner_margin(egui::Margin::symmetric(8, 4))
                            .show(ui, |ui| {
                                ui.label(
                                    RichText::new(format!(
                                        "Last Extended Apply: {} total ({} pot, {} bul, {} skl, {} tmr, {} make, {} mob) -> {} Client, {} Server | Res: {} | 3D: {}m+{}t{}",
                                        rep.imported_count,
                                        rep.potion_effects_imported,
                                        rep.bullet_effects_imported,
                                        rep.skills_imported,
                                        rep.timers_imported,
                                        rep.make_data_imported,
                                        rep.monsters_imported,
                                        rep.client_files_updated.len(),
                                        rep.server_files_updated.len(),
                                        rep.resources_merged,
                                        rep.mesh_files_copied,
                                        rep.texture_files_copied,
                                        if rep.warnings.is_empty() {
                                            String::new()
                                        } else {
                                            format!(" | {} warning(s)", rep.warnings.len())
                                        },
                                    ))
                                    .color(SUCCESS)
                                    .size(10.5),
                                );
                            });
                    }
                }
            }

            ui.add_space(6.0);
            let div = ui.available_rect_before_wrap();
            ui.painter().line_segment(
                [pos2(div.left(), div.top()), pos2(div.right(), div.top())],
                Stroke::new(1.0, BORDER),
            );
            ui.add_space(6.0);

            match state.active_tab {
                ImporterTab::Items => {
                    draw_items_tab_body(ui, state, busy, &mut action, &mut close);
                }
                ImporterTab::Extended => {
                    draw_extended_tab_body(ui, state, busy, &mut action, &mut close);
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

fn draw_items_tab_body(
    ui: &mut egui::Ui,
    state: &mut ImporterModalState,
    busy: bool,
    action: &mut ImporterAction,
    close: &mut bool,
) {
    // Body: 2-Pane Split
    let body_h = (ui.available_height() - 40.0).max(200.0);
    ui.allocate_ui_with_layout(
        vec2(ui.available_width(), body_h),
        Layout::left_to_right(Align::Min),
        |ui| {
            // Left Category List (214px)
            let left_resp = egui::Frame::new()
                .fill(BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(6.0)
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(204.0);
                        ui.set_height(body_h - 14.0);
                        ui.label(
                            RichText::new("NEW ITEMS BY TABLE")
                                .color(TEXT_DIM)
                                .size(10.0)
                                .strong(),
                        );
                        ui.add_space(4.0);
                        ScrollArea::vertical()
                            .id_salt("importer_cat_scroll")
                            .auto_shrink([false, false])
                            .show(ui, |ui| {
                                if let Some(ref sc) = state.scan {
                                    for cat in &sc.categories {
                                        if cat.new_count == 0 {
                                            continue;
                                        }
                                        let active = state.selected_category == cat.table_idx;
                                        let sel_in_cat = state
                                            .selected_keys
                                            .iter()
                                            .filter(|&&(ti, _)| ti == cat.table_idx)
                                            .count();
                                        let (r, resp) = ui.allocate_exact_size(
                                            vec2(190.0, 24.0),
                                            Sense::click(),
                                        );
                                        if resp.hovered() {
                                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                        }
                                        if active {
                                            ui.painter().rect_filled(
                                                r,
                                                CornerRadius::same(4),
                                                ACCENT_TINT,
                                            );
                                            ui.painter().rect_filled(
                                                Rect::from_min_max(
                                                    pos2(r.left(), r.top() + 3.0),
                                                    pos2(r.left() + 2.0, r.bottom() - 3.0),
                                                ),
                                                CornerRadius::same(1),
                                                ACCENT,
                                            );
                                        } else if resp.hovered() {
                                            ui.painter().rect_filled(
                                                r,
                                                CornerRadius::same(4),
                                                BG_HOVER,
                                            );
                                        }
                                        let dot_col = if cat.advisory.is_some() {
                                            AMBER
                                        } else if cat.has_server_dat {
                                            SUCCESS
                                        } else {
                                            TEXT_DIM
                                        };
                                        ui.painter().circle_filled(
                                            pos2(r.left() + 9.0, r.center().y),
                                            3.0,
                                            dot_col,
                                        );
                                        ui.painter().text(
                                            pos2(r.left() + 17.0, r.center().y),
                                            Align2::LEFT_CENTER,
                                            &cat.table_name,
                                            FontId::proportional(11.0),
                                            if active { ACCENT_TEXT } else { TEXT_PRIMARY },
                                        );
                                        let badge = if sel_in_cat > 0 {
                                            format!("{sel_in_cat}/+{}", cat.new_count)
                                        } else {
                                            format!("+{}", cat.new_count)
                                        };
                                        ui.painter().text(
                                            pos2(r.right() - 6.0, r.center().y),
                                            Align2::RIGHT_CENTER,
                                            badge,
                                            FontId::monospace(10.0),
                                            if sel_in_cat > 0 { ACCENT } else { TEXT_MUTED },
                                        );
                                        if resp.clicked() {
                                            state.selected_category = cat.table_idx;
                                        }
                                    }
                                } else {
                                    ui.label(
                                        RichText::new(
                                            "Click 'Scan Donor' to inspect TW 4.55 items.",
                                        )
                                        .color(TEXT_DIM)
                                        .size(11.0),
                                    );
                                }
                            });
                    });
                });
            let lr = left_resp.response.rect;
            ui.painter().line_segment(
                [
                    pos2(lr.left() + 4.0, lr.top() + 1.0),
                    pos2(lr.right() - 4.0, lr.top() + 1.0),
                ],
                Stroke::new(1.0, BEVEL_TOP),
            );

            ui.add_space(8.0);

            // Right Candidate Grid
            ui.vertical(|ui| {
                let right_w = ui.available_width();
                // Filter toolbar
                ui.horizontal(|ui| {
                    ui.add(
                        egui::TextEdit::singleline(&mut state.search_query)
                            .hint_text("Filter by code, name, level, model...")
                            .desired_width(240.0)
                            .font(FontId::proportional(11.0)),
                    );
                    ui.checkbox(&mut state.only_existing_models, "Only models in 4.15");

                    let needle = state.search_query.trim().to_ascii_lowercase();
                    let visible_keys: Vec<(usize, usize)> = state
                        .scan
                        .as_ref()
                        .map(|sc| {
                            sc.candidates
                                .iter()
                                .filter(|c| c.table_idx == state.selected_category)
                                .filter(|c| {
                                    !state.only_existing_models || c.model_in_target_resource
                                })
                                .filter(|c| {
                                    needle.is_empty()
                                        || c.code.to_ascii_lowercase().contains(&needle)
                                        || c.source_name
                                            .to_ascii_lowercase()
                                            .contains(&needle)
                                        || c.target_name
                                            .to_ascii_lowercase()
                                            .contains(&needle)
                                        || c.level_lim.contains(&needle)
                                })
                                .map(|c| (c.table_idx, c.donor_row))
                                .collect()
                        })
                        .unwrap_or_default();

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Check),
                        "Select Visible",
                        ButtonVariant::Secondary,
                        !visible_keys.is_empty(),
                    )
                    .clicked()
                    {
                        for k in visible_keys {
                            state.selected_keys.insert(k);
                        }
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Close),
                        "Clear",
                        ButtonVariant::Secondary,
                        !state.selected_keys.is_empty(),
                    )
                    .clicked()
                    {
                        state.selected_keys.clear();
                    }
                });

                // Advisory banner if any
                if let Some(adv) = state.scan.as_ref().and_then(|sc| {
                    sc.categories
                        .iter()
                        .find(|c| c.table_idx == state.selected_category)
                        .and_then(|c| c.advisory.as_ref())
                }) {
                    ui.add_space(4.0);
                    egui::Frame::new()
                        .fill(AMBER_TINT)
                        .stroke(Stroke::new(1.0, AMBER.gamma_multiply(0.5)))
                        .corner_radius(CornerRadius::same(4))
                        .inner_margin(6.0)
                        .show(ui, |ui| {
                            ui.set_width(right_w - 14.0);
                            ui.label(
                                RichText::new(format!("Note: {adv}"))
                                    .color(AMBER)
                                    .size(10.5),
                            );
                        });
                }

                ui.add_space(4.0);

                // Table Header
                ui.horizontal(|ui| {
                    ui.add_sized(vec2(22.0, 16.0), egui::Label::new(""));
                    ui.add_sized(
                        vec2(26.0, 16.0),
                        egui::Label::new(RichText::new("Icon").color(TEXT_DIM).size(10.0)),
                    );
                    ui.add_sized(
                        vec2(68.0, 16.0),
                        egui::Label::new(RichText::new("Code").color(TEXT_DIM).size(10.0)),
                    );
                    ui.add_sized(
                        vec2(138.0, 16.0),
                        egui::Label::new(
                            RichText::new("Source (4.55)").color(TEXT_DIM).size(10.0),
                        ),
                    );
                    ui.add_sized(
                        vec2(154.0, 16.0),
                        egui::Label::new(
                            RichText::new("Target Name (4.15)").color(TEXT_DIM).size(10.0),
                        ),
                    );
                    ui.add_sized(
                        vec2(28.0, 16.0),
                        egui::Label::new(RichText::new("Lv").color(TEXT_DIM).size(10.0)),
                    );
                    ui.add_sized(
                        vec2(44.0, 16.0),
                        egui::Label::new(RichText::new("Mesh").color(TEXT_DIM).size(10.0)),
                    );
                    ui.add_sized(
                        vec2(52.0, 16.0),
                        egui::Label::new(
                            RichText::new("Icon Status").color(TEXT_DIM).size(10.0),
                        ),
                    );
                    ui.label(
                        RichText::new("Auto-Donor (4.15 Server)")
                            .color(TEXT_DIM)
                            .size(10.0),
                    );
                });

                // Virtualized Candidate Rows
                let needle = state.search_query.trim().to_ascii_lowercase();
                let row_indices: Vec<usize> = state
                    .scan
                    .as_ref()
                    .map(|sc| {
                        sc.candidates
                            .iter()
                            .enumerate()
                            .filter(|(_, c)| c.table_idx == state.selected_category)
                            .filter(|(_, c)| {
                                !state.only_existing_models || c.model_in_target_resource
                            })
                            .filter(|(_, c)| {
                                needle.is_empty()
                                    || c.code.to_ascii_lowercase().contains(&needle)
                                    || c.source_name.to_ascii_lowercase().contains(&needle)
                                    || c.target_name.to_ascii_lowercase().contains(&needle)
                                    || c.level_lim.contains(&needle)
                            })
                            .map(|(i, _)| i)
                            .collect()
                    })
                    .unwrap_or_default();

                let row_h = 26.0;
                ScrollArea::vertical()
                    .id_salt("importer_rows_scroll")
                    .auto_shrink([false, false])
                    .show_rows(ui, row_h, row_indices.len(), |ui, range| {
                        let Some(ref sc) = state.scan else { return };
                        for pos in range {
                            let c = &sc.candidates[row_indices[pos]];
                            let key = (c.table_idx, c.donor_row);
                            let mut checked = state.selected_keys.contains(&key);
                            ui.horizontal(|ui| {
                                ui.set_height(row_h);
                                if ui.checkbox(&mut checked, "").changed() {
                                    if checked {
                                        state.selected_keys.insert(key);
                                    } else {
                                        state.selected_keys.remove(&key);
                                    }
                                }

                                // Lazily extract 64x64 icon RGBA and render 22x22 beveled frame
                                let icon_key = (c.model_hex.clone(), c.icon_id.clone());
                                if !state.icon_textures.contains_key(&icon_key) {
                                    let tex = state.donor_spr.as_mut().and_then(|spr| {
                                        let model_id = parse_model_hex(&c.model_hex)?;
                                        let icon_id = c.icon_id.trim().parse::<u32>().ok()?;
                                        let (w, h, rgba) =
                                            extract_icon_rgba(spr, model_id, icon_id, 64)
                                                .ok()??;
                                        let color_img =
                                            egui::ColorImage::from_rgba_unmultiplied(
                                                [w as usize, h as usize],
                                                &rgba,
                                            );
                                        let tex_name = format!(
                                            "importer_icon_{}_{}",
                                            c.model_hex, c.icon_id
                                        );
                                        Some(ui.ctx().load_texture(
                                            tex_name,
                                            color_img,
                                            egui::TextureOptions::LINEAR,
                                        ))
                                    });
                                    state.icon_textures.insert(icon_key.clone(), tex);
                                }

                                let (slot_rect, icon_resp) = ui.allocate_exact_size(
                                    vec2(26.0, row_h),
                                    Sense::hover(),
                                );
                                let frame_rect = Rect::from_center_size(
                                    slot_rect.center(),
                                    vec2(22.0, 22.0),
                                );
                                ui.painter().rect_filled(
                                    frame_rect,
                                    CornerRadius::same(3),
                                    BG_SIDEBAR,
                                );
                                ui.painter().rect_stroke(
                                    frame_rect,
                                    CornerRadius::same(3),
                                    Stroke::new(1.0, BORDER),
                                    StrokeKind::Inside,
                                );
                                ui.painter().line_segment(
                                    [
                                        pos2(frame_rect.left() + 2.0, frame_rect.top() + 1.0),
                                        pos2(
                                            frame_rect.right() - 2.0,
                                            frame_rect.top() + 1.0,
                                        ),
                                    ],
                                    Stroke::new(1.0, BEVEL_TOP),
                                );

                                if let Some(Some(tex)) = state.icon_textures.get(&icon_key) {
                                    let img_rect = frame_rect.shrink(2.0);
                                    ui.painter().image(
                                        tex.id(),
                                        img_rect,
                                        Rect::from_min_max(
                                            pos2(0.0, 0.0),
                                            pos2(1.0, 1.0),
                                        ),
                                        Color32::WHITE,
                                    );
                                    icon_resp.on_hover_ui(|ui| {
                                        ui.vertical_centered(|ui| {
                                            ui.image((tex.id(), vec2(64.0, 64.0)));
                                            let slot_str = match (
                                                c.icon_sheet,
                                                c.icon_local_idx,
                                            ) {
                                                (Some(s), Some(idx)) => {
                                                    format!("Sheet #{s} · Slot #{idx}")
                                                }
                                                _ => "Atlas slot unresolved".to_string(),
                                            };
                                            ui.label(
                                                RichText::new(slot_str)
                                                    .color(SKY)
                                                    .size(10.5)
                                                    .strong(),
                                            );
                                            ui.label(
                                                RichText::new(format!(
                                                    "Model: {}",
                                                    c.model_hex
                                                ))
                                                .color(TEXT_MUTED)
                                                .monospace()
                                                .size(10.0),
                                            );
                                        });
                                    });
                                } else {
                                    ui.painter().text(
                                        frame_rect.center(),
                                        Align2::CENTER_CENTER,
                                        "-",
                                        FontId::monospace(9.5),
                                        TEXT_DIM,
                                    );
                                }

                                ui.add_sized(
                                    vec2(68.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.suggested_code)
                                            .color(ACCENT_TEXT)
                                            .monospace()
                                            .size(10.5),
                                    )
                                    .truncate(),
                                );
                                ui.add_sized(
                                    vec2(138.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.source_name)
                                            .color(TEXT_SECONDARY)
                                            .size(10.5),
                                    )
                                    .truncate(),
                                );
                                let mut name_val = state
                                    .name_overrides
                                    .get(&key)
                                    .cloned()
                                    .unwrap_or_else(|| c.target_name.clone());
                                let ne = ui.add_sized(
                                    vec2(154.0, 20.0),
                                    egui::TextEdit::singleline(&mut name_val)
                                        .font(FontId::proportional(10.5)),
                                );
                                if ne.changed() {
                                    state.name_overrides.insert(key, name_val);
                                }
                                ui.add_sized(
                                    vec2(28.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.level_lim)
                                            .color(SKY)
                                            .monospace()
                                            .size(10.5),
                                    ),
                                );

                                // Mesh badge
                                let (m_lbl, m_col) = if c.model_in_target_resource {
                                    ("4.15", SUCCESS)
                                } else {
                                    ("New", AMBER)
                                };
                                let mesh_resp = ui.add_sized(
                                    vec2(44.0, row_h),
                                    egui::Label::new(
                                        RichText::new(m_lbl)
                                            .color(m_col)
                                            .size(10.0)
                                            .strong(),
                                    ),
                                );
                                if !c.model_in_target_resource {
                                    mesh_resp.on_hover_text(format!(
                                        "Resource.edf + {} file(s)",
                                        c.mesh_asset_count
                                    ));
                                }

                                // Icon Status badge
                                if c.icon_in_target_spr {
                                    ui.add_sized(
                                        vec2(52.0, row_h),
                                        egui::Label::new(
                                            RichText::new("4.15")
                                                .color(SUCCESS)
                                                .size(10.0)
                                                .strong(),
                                        ),
                                    );
                                } else if let Some(sheet) = c.icon_sheet {
                                    let slot_idx = c.icon_local_idx.unwrap_or(0);
                                    ui.add_sized(
                                        vec2(52.0, row_h),
                                        egui::Label::new(
                                            RichText::new("Patch")
                                                .color(SKY)
                                                .size(10.0)
                                                .strong(),
                                        ),
                                    )
                                    .on_hover_text(format!(
                                        "Sheet #{sheet} · Slot #{slot_idx}"
                                    ));
                                } else {
                                    ui.add_sized(
                                        vec2(52.0, row_h),
                                        egui::Label::new(
                                            RichText::new("-")
                                                .color(TEXT_DIM)
                                                .size(10.0),
                                        ),
                                    );
                                }

                                ui.add_sized(
                                    vec2(170.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.auto_donor_label)
                                            .color(TEXT_DIM)
                                            .size(10.0),
                                    )
                                    .truncate(),
                                );
                            });
                        }
                    });
            });
        },
    );

    ui.add_space(6.0);
    // Footer
    ui.horizontal(|ui| {
        ui.label(
            RichText::new("Applies changes in memory (Client Item.edf + NDItem.edf + Server .dat + *_str.dat) & copies 3D/sprite assets. Click Save All after review.")
                .color(TEXT_DIM)
                .size(10.5),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            let can_apply =
                !busy && !state.selected_keys.is_empty() && state.scan.is_some();
            let import_lbl =
                format!("Import {} Selected -> 4.15", state.selected_keys.len());
            if studio_btn(
                ui,
                Some(StudioIcon::Download),
                &import_lbl,
                ButtonVariant::Primary,
                can_apply,
            )
            .clicked()
            {
                if let Some(ref sc) = state.scan {
                    let mut sels = Vec::with_capacity(state.selected_keys.len());
                    for c in &sc.candidates {
                        let k = (c.table_idx, c.donor_row);
                        if state.selected_keys.contains(&k) {
                            sels.push(ImportSelection {
                                table_idx: c.table_idx,
                                donor_row: c.donor_row,
                                override_code: Some(c.suggested_code.clone()),
                                override_name: state
                                    .name_overrides
                                    .get(&k)
                                    .cloned()
                                    .or_else(|| Some(c.target_name.clone())),
                                donor_server_row: c.auto_donor_row,
                            });
                        }
                    }
                    let opts = ImportOptions {
                        merge_resource_edf: state.merge_resource_edf,
                        copy_3d_assets: state.copy_3d_assets,
                        patch_sprite_icons: state.patch_sprite_icons,
                        import_set_effects: state.import_set_effects,
                        import_combines: state.import_combines,
                        import_stores: state.import_stores,
                        import_timers: state.import_timers,
                        import_effects: state.import_effects,
                        import_make_data: state.import_make_data,
                        target_client_root: (!state
                            .target_client_root
                            .as_os_str()
                            .is_empty())
                        .then(|| state.target_client_root.clone()),
                        base_target_item_spr: (!state.base_item_spr.as_os_str().is_empty())
                            .then(|| state.base_item_spr.clone()),
                    };
                    *action = ImporterAction::ApplySelected(sels, opts);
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
                *close = true;
            }
        });
    });
}

fn draw_extended_tab_body(
    ui: &mut egui::Ui,
    state: &mut ImporterModalState,
    busy: bool,
    action: &mut ImporterAction,
    close: &mut bool,
) {
    let body_h = (ui.available_height() - 40.0).max(200.0);
    ui.allocate_ui_with_layout(
        vec2(ui.available_width(), body_h),
        Layout::left_to_right(Align::Min),
        |ui| {
            // Left Domain List (214px)
            let left_resp = egui::Frame::new()
                .fill(BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, BORDER))
                .corner_radius(CornerRadius::same(5))
                .inner_margin(6.0)
                .show(ui, |ui| {
                    ui.vertical(|ui| {
                        ui.set_width(204.0);
                        ui.set_height(body_h - 14.0);
                        ui.label(
                            RichText::new("EXTENDED DOMAINS")
                                .color(TEXT_DIM)
                                .size(10.0)
                                .strong(),
                        );
                        ui.add_space(4.0);
                        ScrollArea::vertical()
                            .id_salt("importer_ext_dom_scroll")
                            .auto_shrink([false, false])
                            .show(ui, |ui| {
                                if let Some(ref sc) = state.ext_scan {
                                    for &dom in ExtendedDomain::all() {
                                        let sum = sc.summaries.iter().find(|s| s.domain == dom);
                                        let new_count = sum.map(|s| s.new_count).unwrap_or(0);
                                        let has_server =
                                            sum.map(|s| s.has_server_dat).unwrap_or(false);
                                        let active = state.ext_domain == dom;
                                        let sel_in_dom = state
                                            .ext_selected
                                            .iter()
                                            .filter(|&&(d, _)| d == dom)
                                            .count();

                                        let (r, resp) = ui.allocate_exact_size(
                                            vec2(190.0, 26.0),
                                            Sense::click(),
                                        );
                                        if resp.hovered() {
                                            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                                        }
                                        if active {
                                            ui.painter().rect_filled(
                                                r,
                                                CornerRadius::same(4),
                                                ACCENT_TINT,
                                            );
                                            ui.painter().rect_filled(
                                                Rect::from_min_max(
                                                    pos2(r.left(), r.top() + 3.0),
                                                    pos2(r.left() + 2.0, r.bottom() - 3.0),
                                                ),
                                                CornerRadius::same(1),
                                                ACCENT,
                                            );
                                        } else if resp.hovered() {
                                            ui.painter().rect_filled(
                                                r,
                                                CornerRadius::same(4),
                                                BG_HOVER,
                                            );
                                        }
                                        let dot_col = if new_count == 0 {
                                            TEXT_DIM
                                        } else if has_server {
                                            SUCCESS
                                        } else {
                                            AMBER
                                        };
                                        ui.painter().circle_filled(
                                            pos2(r.left() + 9.0, r.center().y),
                                            3.0,
                                            dot_col,
                                        );
                                        ui.painter().text(
                                            pos2(r.left() + 17.0, r.center().y),
                                            Align2::LEFT_CENTER,
                                            dom.label(),
                                            FontId::proportional(11.0),
                                            if active { ACCENT_TEXT } else { TEXT_PRIMARY },
                                        );
                                        let badge = if sel_in_dom > 0 {
                                            format!("{sel_in_dom}/+{new_count}")
                                        } else {
                                            format!("+{new_count}")
                                        };
                                        ui.painter().text(
                                            pos2(r.right() - 6.0, r.center().y),
                                            Align2::RIGHT_CENTER,
                                            badge,
                                            FontId::monospace(10.0),
                                            if sel_in_dom > 0 {
                                                ACCENT
                                            } else if new_count > 0 {
                                                TEXT_MUTED
                                            } else {
                                                TEXT_DIM
                                            },
                                        );
                                        if resp.clicked() {
                                            state.ext_domain = dom;
                                        }
                                    }
                                } else {
                                    ui.label(
                                        RichText::new(
                                            "Click 'Scan Donor' to inspect extended tables.",
                                        )
                                        .color(TEXT_DIM)
                                        .size(11.0),
                                    );
                                }
                            });
                    });
                });
            let lr = left_resp.response.rect;
            ui.painter().line_segment(
                [
                    pos2(lr.left() + 4.0, lr.top() + 1.0),
                    pos2(lr.right() - 4.0, lr.top() + 1.0),
                ],
                Stroke::new(1.0, BEVEL_TOP),
            );

            ui.add_space(8.0);

            // Right Extended Candidate Grid
            ui.vertical(|ui| {
                // Filter toolbar
                ui.horizontal(|ui| {
                    ui.add(
                        egui::TextEdit::singleline(&mut state.ext_search)
                            .hint_text("Filter by code, name, detail...")
                            .desired_width(280.0)
                            .font(FontId::proportional(11.0)),
                    );

                    let needle = state.ext_search.trim().to_ascii_lowercase();
                    let visible_keys: Vec<(ExtendedDomain, usize)> = state
                        .ext_scan
                        .as_ref()
                        .map(|sc| {
                            sc.candidates
                                .iter()
                                .filter(|c| c.domain == state.ext_domain)
                                .filter(|c| {
                                    needle.is_empty()
                                        || c.code.to_ascii_lowercase().contains(&needle)
                                        || c.suggested_code.to_ascii_lowercase().contains(&needle)
                                        || c.source_name.to_ascii_lowercase().contains(&needle)
                                        || c.target_name.to_ascii_lowercase().contains(&needle)
                                        || c.detail.to_ascii_lowercase().contains(&needle)
                                })
                                .map(|c| (c.domain, c.donor_row))
                                .collect()
                        })
                        .unwrap_or_default();

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Check),
                        "Select Visible",
                        ButtonVariant::Secondary,
                        !visible_keys.is_empty(),
                    )
                    .clicked()
                    {
                        for k in visible_keys {
                            state.ext_selected.insert(k);
                        }
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Close),
                        "Clear",
                        ButtonVariant::Secondary,
                        !state.ext_selected.is_empty(),
                    )
                    .clicked()
                    {
                        state.ext_selected.clear();
                    }

                    if let Some(sum) = state.ext_scan.as_ref().and_then(|sc| {
                        sc.summaries.iter().find(|s| s.domain == state.ext_domain)
                    }) {
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            ui.label(
                                RichText::new(format!(
                                    "4.15: {} rows | 4.55: {} rows{}",
                                    sum.target_rows,
                                    sum.donor_rows,
                                    if sum.has_server_dat { "" } else { " (Client only)" }
                                ))
                                .color(TEXT_DIM)
                                .size(10.5),
                            );
                        });
                    }
                });

                ui.add_space(4.0);

                // Table Header
                ui.horizontal(|ui| {
                    ui.add_sized(vec2(22.0, 16.0), egui::Label::new(""));
                    ui.add_sized(
                        vec2(96.0, 16.0),
                        egui::Label::new(RichText::new("Code").color(TEXT_DIM).size(10.0)),
                    );
                    ui.add_sized(
                        vec2(160.0, 16.0),
                        egui::Label::new(
                            RichText::new("Source (4.55)").color(TEXT_DIM).size(10.0),
                        ),
                    );
                    ui.add_sized(
                        vec2(170.0, 16.0),
                        egui::Label::new(
                            RichText::new("Target Name (4.15)").color(TEXT_DIM).size(10.0),
                        ),
                    );
                    ui.add_sized(
                        vec2(170.0, 16.0),
                        egui::Label::new(RichText::new("Detail").color(TEXT_DIM).size(10.0)),
                    );
                    ui.label(
                        RichText::new("Auto-Donor (4.15)")
                            .color(TEXT_DIM)
                            .size(10.0),
                    );
                });

                let needle = state.ext_search.trim().to_ascii_lowercase();
                let row_indices: Vec<usize> = state
                    .ext_scan
                    .as_ref()
                    .map(|sc| {
                        sc.candidates
                            .iter()
                            .enumerate()
                            .filter(|(_, c)| c.domain == state.ext_domain)
                            .filter(|(_, c)| {
                                needle.is_empty()
                                    || c.code.to_ascii_lowercase().contains(&needle)
                                    || c.suggested_code.to_ascii_lowercase().contains(&needle)
                                    || c.source_name.to_ascii_lowercase().contains(&needle)
                                    || c.target_name.to_ascii_lowercase().contains(&needle)
                                    || c.detail.to_ascii_lowercase().contains(&needle)
                            })
                            .map(|(i, _)| i)
                            .collect()
                    })
                    .unwrap_or_default();

                let row_h = 26.0;
                ScrollArea::vertical()
                    .id_salt("importer_ext_rows_scroll")
                    .auto_shrink([false, false])
                    .show_rows(ui, row_h, row_indices.len(), |ui, range| {
                        let Some(ref sc) = state.ext_scan else { return };
                        for pos in range {
                            let c = &sc.candidates[row_indices[pos]];
                            let key = (c.domain, c.donor_row);
                            let mut checked = state.ext_selected.contains(&key);
                            ui.horizontal(|ui| {
                                ui.set_height(row_h);
                                if ui.checkbox(&mut checked, "").changed() {
                                    if checked {
                                        state.ext_selected.insert(key);
                                    } else {
                                        state.ext_selected.remove(&key);
                                    }
                                }

                                let code_disp = if c.suggested_code.is_empty() {
                                    &c.code
                                } else {
                                    &c.suggested_code
                                };
                                ui.add_sized(
                                    vec2(96.0, row_h),
                                    egui::Label::new(
                                        RichText::new(code_disp)
                                            .color(ACCENT_TEXT)
                                            .monospace()
                                            .size(10.5),
                                    )
                                    .truncate(),
                                );
                                ui.add_sized(
                                    vec2(160.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.source_name)
                                            .color(TEXT_SECONDARY)
                                            .size(10.5),
                                    )
                                    .truncate(),
                                );
                                let mut name_val = state
                                    .ext_name_overrides
                                    .get(&key)
                                    .cloned()
                                    .unwrap_or_else(|| c.target_name.clone());
                                let ne = ui.add_sized(
                                    vec2(170.0, 20.0),
                                    egui::TextEdit::singleline(&mut name_val)
                                        .font(FontId::proportional(10.5)),
                                );
                                if ne.changed() {
                                    state.ext_name_overrides.insert(key, name_val);
                                }
                                ui.add_sized(
                                    vec2(170.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.detail).color(SKY).size(10.0),
                                    )
                                    .truncate(),
                                );
                                ui.add_sized(
                                    vec2(170.0, row_h),
                                    egui::Label::new(
                                        RichText::new(&c.auto_donor_label)
                                            .color(TEXT_DIM)
                                            .size(10.0),
                                    )
                                    .truncate(),
                                );
                            });
                        }
                    });
            });
        },
    );

    ui.add_space(6.0);
    // Footer
    ui.horizontal(|ui| {
        ui.label(
            RichText::new("Applies changes in memory to Client & Server extended tables (+ Resource.edf/3D assets for Skills/Monsters). Click Save All after review.")
                .color(TEXT_DIM)
                .size(10.5),
        );
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            let can_apply =
                !busy && !state.ext_selected.is_empty() && state.ext_scan.is_some();
            let import_lbl =
                format!("Import {} Extended -> 4.15", state.ext_selected.len());
            if studio_btn(
                ui,
                Some(StudioIcon::Download),
                &import_lbl,
                ButtonVariant::Primary,
                can_apply,
            )
            .clicked()
            {
                if let Some(ref sc) = state.ext_scan {
                    let mut sels = Vec::with_capacity(state.ext_selected.len());
                    for c in &sc.candidates {
                        let k = (c.domain, c.donor_row);
                        if state.ext_selected.contains(&k) {
                            sels.push(ExtendedSelection {
                                domain: c.domain,
                                donor_row: c.donor_row,
                                override_code: Some(c.suggested_code.clone()),
                                override_name: state
                                    .ext_name_overrides
                                    .get(&k)
                                    .cloned()
                                    .or_else(|| Some(c.target_name.clone())),
                                donor_server_row: c.auto_donor_row,
                            });
                        }
                    }
                    let opts = ExtendedImportOptions {
                        merge_resource_edf: state.merge_resource_edf,
                        copy_3d_assets: state.copy_3d_assets,
                        target_client_root: (!state
                            .target_client_root
                            .as_os_str()
                            .is_empty())
                        .then(|| state.target_client_root.clone()),
                    };
                    *action = ImporterAction::ApplyExtended(sels, opts);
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
                *close = true;
            }
        });
    });
}
