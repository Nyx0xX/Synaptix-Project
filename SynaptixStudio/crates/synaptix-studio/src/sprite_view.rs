use crate::emblems;
use crate::stage_3d::Stage3dState;
use crate::theme::{
    self, ACCENT, ACCENT_TEXT, ACCENT_TINT, AMBER, BEVEL_TOP, BG_CANVAS, BG_CARD, BG_FOOTER,
    BG_HOVER, BG_MAIN, BG_PANEL_SUB, BG_SIDEBAR, BORDER, BORDER_HOVER, BORDER_LIGHT, DANGER, SKY,
    SUCCESS, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY,
};
use crate::widgets::{
    draw_locale_bar, paint_animated_chevron, paint_icon, studio_btn, studio_compact_btn,
    studio_icon_btn, tool_icon_btn, toolbar_divider, AlertKind, AlertState, ButtonVariant,
    Dxt1ConfirmModal, StudioIcon, ToolBtnKind,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, ColorImage, CornerRadius, CursorIcon, DragValue,
    FontId, Id, Layout, Modal, Pos2, Rect, Response, RichText, ScrollArea, Sense, Slider, Stroke,
    StrokeKind, TextureHandle, TextureOptions, Ui, UiBuilder,
};
use rfd::FileDialog;
use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::fs;
use std::path::{Path, PathBuf};
use synaptix_core::{AppSettings, WorkspacePaths};
use synaptix_sprite::{
    batch_export_cells, create_blank_sprite, expand_atlas_height, export_contact_sheet_png,
    export_png, import_png_resized, patch_subrect_rgba, ContainerKind, D3dFormat, GridLayout,
    SprSection, SpriteDocument,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CanvasBgMode {
    DarkSlate,
    NeutralGray,
    Obsidian,
    Checker,
}

impl CanvasBgMode {
    fn label(self) -> &'static str {
        match self {
            Self::DarkSlate => "Dark Slate",
            Self::NeutralGray => "Neutral Gray",
            Self::Obsidian => "Obsidian",
            Self::Checker => "Checkerboard",
        }
    }

    fn fill_color(self) -> Color32 {
        match self {
            Self::DarkSlate => Color32::from_rgb(0x11, 0x14, 0x1C),
            Self::NeutralGray => Color32::from_rgb(0x52, 0x58, 0x64),
            Self::Obsidian => Color32::from_rgb(0x07, 0x09, 0x0D),
            Self::Checker => Color32::from_rgb(0x1E, 0x22, 0x2B),
        }
    }

    fn stage_rgb_and_checker(self) -> ([f32; 3], bool) {
        match self {
            Self::DarkSlate => ([0.067, 0.078, 0.110], false),
            Self::NeutralGray => ([0.322, 0.345, 0.392], false),
            Self::Obsidian => ([0.027, 0.035, 0.051], false),
            Self::Checker => ([0.118, 0.133, 0.169], true),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StageMode {
    /// Pixel-perfect 2D inspector (default).
    Inspector2D,
    /// Interactive OpenGL / software-fallback 3D lit inspection stage.
    Stage3D,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ChannelFilter {
    Rgba,
    Red,
    Green,
    Blue,
    Alpha,
}

impl ChannelFilter {
    fn code(self) -> u64 {
        match self {
            Self::Rgba => 0,
            Self::Red => 1,
            Self::Green => 2,
            Self::Blue => 3,
            Self::Alpha => 4,
        }
    }

    fn label(self) -> &'static str {
        match self {
            Self::Rgba => "RGB",
            Self::Red => "R",
            Self::Green => "G",
            Self::Blue => "B",
            Self::Alpha => "A",
        }
    }

    fn accent(self) -> Color32 {
        match self {
            Self::Rgba => ACCENT,
            Self::Red => DANGER,
            Self::Green => SUCCESS,
            Self::Blue => SKY,
            Self::Alpha => TEXT_PRIMARY,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CanvasViewMode {
    /// Interactive contact sheet showing all frames across all sections (like `journal_415_sheet.png`).
    ContactSheet,
    /// Single sprite entry / icon grid atlas view.
    SingleSheet,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum LayoutSelection {
    Auto,
    SingleLogical,
    FullTexture,
    Cell64,
    Cell32,
    Cell16,
    CustomCell,
    CustomGrid,
}

struct CachedAtlasTexture {
    sec_idx: usize,
    img_idx: usize,
    revision: u64,
    nearest: bool,
    channel: ChannelFilter,
    handle: TextureHandle,
}

struct SheetFrameTexture {
    sec_idx: usize,
    img_idx: usize,
    global_idx: usize,
    width_rf: u32,
    height_rf: u32,
    actual_width: u32,
    actual_height: u32,
    dirty: bool,
    handle: TextureHandle,
}

struct CachedContactSheet {
    revision: u64,
    nearest: bool,
    channel: ChannelFilter,
    frames: Vec<SheetFrameTexture>,
}

#[derive(Debug, Clone)]
struct FolderEntry {
    path: PathBuf,
    display_rel: String,
}

struct AddSpriteModalState {
    open: bool,
    width: u32,
    height: u32,
    format: D3dFormat,
}

impl Default for AddSpriteModalState {
    fn default() -> Self {
        Self {
            open: false,
            width: 512,
            height: 512,
            format: D3dFormat::Dxt1,
        }
    }
}

pub struct SpriteStudioView {
    config_open: bool,
    doc: Option<SpriteDocument>,
    view_mode: CanvasViewMode,
    stage_mode: StageMode,
    stage_3d: Stage3dState,
    stage_3d_focus_cell: bool,
    active_sec: usize,
    active_img: usize,
    companion_full_path: Option<PathBuf>,

    linked_folder: Option<PathBuf>,
    folder_files: Vec<FolderEntry>,
    folder_filter: String,
    collapsed_folders: HashSet<String>,
    section_expanded: Vec<bool>,

    selected_cells: BTreeSet<usize>,
    last_clicked_cell: Option<usize>,
    show_index: bool,
    show_logical_bound: bool,
    show_pixel_grid: bool,
    bg_mode: CanvasBgMode,
    channel_filter: ChannelFilter,

    fit_to_width: bool,
    zoom: f32,
    effective_scale: f32,
    jump_input: String,
    pending_scroll_to_cell: Option<usize>,
    pending_scroll_to_group: Option<usize>,

    custom_cell_w: u32,
    custom_cell_h: u32,
    custom_cols: u32,
    custom_rows: u32,

    tex_revision: u64,
    tex_cache: Option<CachedAtlasTexture>,
    sheet_cache: Option<CachedContactSheet>,
    add_modal: AddSpriteModalState,
}

impl Default for SpriteStudioView {
    fn default() -> Self {
        Self {
            config_open: false,
            doc: None,
            view_mode: CanvasViewMode::ContactSheet,
            stage_mode: StageMode::Inspector2D,
            stage_3d: Stage3dState::default(),
            stage_3d_focus_cell: true,
            active_sec: 0,
            active_img: 0,
            companion_full_path: None,
            linked_folder: None,
            folder_files: Vec::new(),
            folder_filter: String::new(),
            collapsed_folders: HashSet::new(),
            section_expanded: Vec::new(),
            selected_cells: BTreeSet::new(),
            last_clicked_cell: None,
            show_index: true,
            show_logical_bound: true,
            show_pixel_grid: true,
            bg_mode: CanvasBgMode::DarkSlate,
            channel_filter: ChannelFilter::Rgba,
            fit_to_width: false,
            zoom: 1.0,
            effective_scale: 1.0,
            jump_input: String::new(),
            pending_scroll_to_cell: None,
            pending_scroll_to_group: None,
            custom_cell_w: 64,
            custom_cell_h: 64,
            custom_cols: 8,
            custom_rows: 5,
            tex_revision: 0,
            tex_cache: None,
            sheet_cache: None,
            add_modal: AddSpriteModalState::default(),
        }
    }
}

impl SpriteStudioView {
    pub fn destroy_gl(&mut self, gl: Option<&eframe::glow::Context>) {
        self.stage_3d.destroy_gl(gl);
    }

    pub fn set_autotest_stage_3d(&mut self, enabled: bool) {
        self.stage_mode = if enabled {
            StageMode::Stage3D
        } else {
            StageMode::Inspector2D
        };
    }

    pub fn new(settings: &AppSettings, paths: &WorkspacePaths) -> Self {
        let mut view = Self::default();
        if let Some(dir) = settings.last_sprite_dir_for(paths.version) {
            let p = PathBuf::from(dir);
            if p.is_dir() {
                view.scan_folder(p);
            }
        }
        if view.linked_folder.is_none() && paths.sprite_input_dir.is_dir() {
            view.scan_folder(paths.sprite_input_dir.clone());
        }
        view
    }

    pub fn switch_version(&mut self, settings: &AppSettings, paths: &WorkspacePaths) {
        self.linked_folder = None;
        self.folder_files.clear();
        if let Some(dir) = settings.last_sprite_dir_for(paths.version) {
            let p = PathBuf::from(dir);
            if p.is_dir() {
                self.scan_folder(p);
            }
        }
        if self.linked_folder.is_none() && paths.sprite_input_dir.is_dir() {
            self.scan_folder(paths.sprite_input_dir.clone());
        }
    }

    fn scan_folder(&mut self, root: PathBuf) {
        let mut entries = Vec::new();
        collect_sprite_files(&root, &root, &mut entries);
        entries.sort_by(|a, b| a.display_rel.to_lowercase().cmp(&b.display_rel.to_lowercase()));
        let mut collapsed = HashSet::new();
        for e in &entries {
            let mut prefix = String::new();
            let parts: Vec<&str> = e.display_rel.split('/').collect();
            for dir in &parts[..parts.len().saturating_sub(1)] {
                if !prefix.is_empty() {
                    prefix.push('/');
                }
                prefix.push_str(dir);
                collapsed.insert(prefix.clone());
            }
        }
        self.collapsed_folders = collapsed;
        self.linked_folder = Some(root);
        self.folder_files = entries;
    }

    fn total_doc_frames(&self) -> usize {
        self.doc
            .as_ref()
            .map(|d| d.sections.iter().map(|s| s.images.len()).sum())
            .unwrap_or(0)
    }

    fn global_to_sec_img(&self, global_idx: usize) -> Option<(usize, usize)> {
        let doc = self.doc.as_ref()?;
        let mut acc = 0usize;
        for (s_idx, sec) in doc.sections.iter().enumerate() {
            if global_idx < acc + sec.images.len() {
                return Some((s_idx, global_idx - acc));
            }
            acc += sec.images.len();
        }
        None
    }

    fn sec_img_to_global(&self, sec_idx: usize, img_idx: usize) -> usize {
        let Some(doc) = &self.doc else { return 0 };
        let mut acc = 0usize;
        for (s, sec) in doc.sections.iter().enumerate() {
            if s == sec_idx {
                return acc + img_idx;
            }
            acc += sec.images.len();
        }
        acc
    }

    pub fn open_and_select_slot(
        &mut self,
        path: &Path,
        sec_idx: usize,
        img_idx: usize,
        cell_idx: usize,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        let same_doc = self
            .doc
            .as_ref()
            .is_some_and(|d| d.path.to_string_lossy().eq_ignore_ascii_case(&path.to_string_lossy()));
        if !same_doc {
            self.open_file(path, alert, toast);
        }
        if let Some(ref doc) = self.doc {
            let s = sec_idx.min(doc.sections.len().saturating_sub(1));
            let i = doc
                .sections
                .get(s)
                .map(|sec| img_idx.min(sec.images.len().saturating_sub(1)))
                .unwrap_or(0);
            self.view_mode = CanvasViewMode::SingleSheet;
            self.fit_to_width = false;
            self.active_sec = s;
            self.active_img = i;
            self.selected_cells.clear();
            self.selected_cells.insert(cell_idx);
            self.last_clicked_cell = Some(cell_idx);
            self.pending_scroll_to_cell = Some(cell_idx);
            self.tex_cache = None;
            self.tex_revision = self.tex_revision.wrapping_add(1);
            *toast = Some(format!(
                "Opened {} · Sheet #{i} · Slot #{cell_idx}",
                path.file_name().and_then(|n| n.to_str()).unwrap_or("item.spr")
            ));
        }
    }

    pub fn open_file(&mut self, path: &Path, alert: &mut Option<AlertState>, toast: &mut Option<String>) {
        match SpriteDocument::open(path) {
            Ok(doc) => {
                self.section_expanded = vec![true; doc.sections.len()];
                let total_imgs: usize = doc.sections.iter().map(|s| s.images.len()).sum();
                let first_is_single = doc
                    .sections
                    .first()
                    .and_then(|s| s.images.first())
                    .map(|img| {
                        matches!(
                            img.effective_layout(),
                            GridLayout::SingleLogical | GridLayout::FullTexture
                        )
                    })
                    .unwrap_or(true);

                // Multi-frame UI sprites (e.g. journal.spr, inventory.spr, CashShop.spr, common.spr)
                // open directly in All-Frames Contact Sheet view like journal_415_sheet.png.
                self.view_mode = if total_imgs > 1 && (doc.sections.len() > 1 || first_is_single) {
                    self.fit_to_width = true;
                    CanvasViewMode::ContactSheet
                } else {
                    self.fit_to_width = false;
                    CanvasViewMode::SingleSheet
                };

                self.companion_full_path = if total_imgs == 1 {
                    find_full_companion_spr(path)
                } else {
                    None
                };

                let has_cells = doc
                    .sections
                    .first()
                    .and_then(|s| s.images.first())
                    .map(|img| !img.cell_rects().is_empty())
                    .unwrap_or(false);

                self.doc = Some(doc);
                self.active_sec = 0;
                self.active_img = 0;
                self.selected_cells.clear();
                if total_imgs > 0 && (self.view_mode == CanvasViewMode::ContactSheet || has_cells) {
                    self.selected_cells.insert(0);
                    self.last_clicked_cell = Some(0);
                } else {
                    self.last_clicked_cell = None;
                }
                self.tex_cache = None;
                self.sheet_cache = None;
                self.tex_revision += 1;

                let fname = path.file_name().unwrap_or_default().to_string_lossy();
                if let Some(comp) = &self.companion_full_path {
                    *toast = Some(format!(
                        "Opened {} (1-frame stub). Full version available at {}",
                        fname,
                        comp.display()
                    ));
                } else {
                    *toast = Some(format!(
                        "Opened {} ({} section(s), {} frame(s))",
                        fname,
                        self.doc.as_ref().map(|d| d.sections.len()).unwrap_or(0),
                        total_imgs
                    ));
                }
            }
            Err(e) => {
                *alert = Some(AlertState {
                    title: "Open Sprite Failed".into(),
                    message: format!("Could not open {}:\n{}", path.display(), e),
                    kind: AlertKind::Error,
                });
            }
        }
    }

    fn current_entry_mut(&mut self) -> Option<&mut synaptix_sprite::SpriteEntry> {
        let doc = self.doc.as_mut()?;
        let sec = doc.sections.get_mut(self.active_sec)?;
        sec.images.get_mut(self.active_img)
    }

    fn current_entry(&self) -> Option<&synaptix_sprite::SpriteEntry> {
        let doc = self.doc.as_ref()?;
        let sec = doc.sections.get(self.active_sec)?;
        sec.images.get(self.active_img)
    }

    fn ensure_gpu_texture(&mut self, ctx: &egui::Context) -> Option<(egui::TextureId, u32, u32)> {
        let nearest = self.zoom >= 1.0;
        let channel = self.channel_filter;
        let need_rebuild = match &self.tex_cache {
            Some(c) => {
                c.sec_idx != self.active_sec
                    || c.img_idx != self.active_img
                    || c.revision != self.tex_revision
                    || c.nearest != nearest
                    || c.channel != channel
            }
            None => true,
        };

        if need_rebuild {
            let entry = self.current_entry_mut()?;
            let w = entry.actual_width;
            let h = entry.actual_height;
            let rgba = entry.ensure_decoded().ok()?;
            let color_img = if channel == ChannelFilter::Rgba {
                ColorImage::from_rgba_unmultiplied([w as usize, h as usize], rgba)
            } else {
                let filtered = apply_channel_filter(rgba, channel);
                ColorImage::from_rgba_unmultiplied([w as usize, h as usize], &filtered)
            };
            let opts = if nearest {
                TextureOptions::NEAREST
            } else {
                TextureOptions::LINEAR
            };
            let handle = ctx.load_texture(
                format!(
                    "sprite_atlas_{}_{}_{}_{}",
                    self.active_sec,
                    self.active_img,
                    self.tex_revision,
                    channel.code()
                ),
                color_img,
                opts,
            );
            self.tex_cache = Some(CachedAtlasTexture {
                sec_idx: self.active_sec,
                img_idx: self.active_img,
                revision: self.tex_revision,
                nearest,
                channel,
                handle,
            });
        }

        let cache = self.tex_cache.as_ref()?;
        let entry = self.current_entry()?;
        Some((cache.handle.id(), entry.actual_width, entry.actual_height))
    }

    fn ensure_contact_sheet_cache(&mut self, ctx: &egui::Context) -> bool {
        let nearest = self.zoom >= 1.0;
        let channel = self.channel_filter;
        let need_rebuild = match &self.sheet_cache {
            Some(c) => {
                c.revision != self.tex_revision
                    || c.nearest != nearest
                    || c.channel != channel
            }
            None => true,
        };

        if need_rebuild {
            let Some(doc) = self.doc.as_mut() else {
                return false;
            };
            let opts = if nearest {
                TextureOptions::NEAREST
            } else {
                TextureOptions::LINEAR
            };
            let mut frames = Vec::new();
            let mut g_idx = 0usize;
            for (s_idx, sec) in doc.sections.iter_mut().enumerate() {
                for (i_idx, entry) in sec.images.iter_mut().enumerate() {
                    let w = entry.actual_width.max(1);
                    let h = entry.actual_height.max(1);
                    let Ok(rgba) = entry.ensure_decoded() else {
                        continue;
                    };
                    let color_img = if channel == ChannelFilter::Rgba {
                        ColorImage::from_rgba_unmultiplied([w as usize, h as usize], rgba)
                    } else {
                        let filtered = apply_channel_filter(rgba, channel);
                        ColorImage::from_rgba_unmultiplied([w as usize, h as usize], &filtered)
                    };
                    let handle = ctx.load_texture(
                        format!(
                            "sheet_frame_{}_{}_{}_{}",
                            s_idx,
                            i_idx,
                            self.tex_revision,
                            channel.code()
                        ),
                        color_img,
                        opts,
                    );
                    frames.push(SheetFrameTexture {
                        sec_idx: s_idx,
                        img_idx: i_idx,
                        global_idx: g_idx,
                        width_rf: entry.width_rf,
                        height_rf: entry.height_rf,
                        actual_width: entry.actual_width,
                        actual_height: entry.actual_height,
                        dirty: entry.dirty,
                        handle,
                    });
                    g_idx += 1;
                }
            }
            self.sheet_cache = Some(CachedContactSheet {
                revision: self.tex_revision,
                nearest,
                channel,
                frames,
            });
        }
        self.sheet_cache.is_some()
    }

    #[allow(clippy::too_many_arguments)]
    pub fn ui(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        paths: &WorkspacePaths,
        settings: &mut AppSettings,
        on_locales_saved: &mut bool,
        status_toast: &mut Option<String>,
        alert: &mut Option<AlertState>,
        dxt1_modal: &mut Option<Dxt1ConfirmModal>,
    ) {
        // Left Panel (270px): File Browser + Multi-Section Sprite Tree
        egui::Panel::left("sprite_left_panel")
            .exact_size(270.0)
            .resizable(false)
            .show_separator_line(false)
            .frame(
                egui::Frame::new()
                    .fill(theme::BG_MAIN)
                    .inner_margin(egui::Margin::ZERO),
            )
            .show(ui, |ui| {
                let pr = ui.max_rect();
                ui.painter().line_segment(
                    [pos2(pr.right() - 0.5, pr.top()), pos2(pr.right() - 0.5, pr.bottom())],
                    Stroke::new(1.0, BORDER),
                );
                self.draw_left_panel(ui, licensed, paths, settings, status_toast, alert);
            });

        // Bottom Selection Footer (120px)
        egui::Panel::bottom("sprite_footer")
            .exact_size(120.0)
            .show_separator_line(false)
            .frame(
                egui::Frame::new()
                    .fill(BG_FOOTER)
                    .inner_margin(egui::Margin::symmetric(14, 10)),
            )
            .show(ui, |ui| {
                let fr = ui.max_rect().expand2(vec2(14.0, 10.0));
                ui.painter().line_segment(
                    [pos2(fr.left(), fr.top() + 0.5), pos2(fr.right(), fr.top() + 0.5)],
                    Stroke::new(1.0, BORDER),
                );
                self.draw_footer(ui, licensed, paths, settings, status_toast, alert, dxt1_modal);
            });

        // Center: Optional LocaleBar + Canvas Controls + GPU Canvas / 3D Stage
        egui::CentralPanel::default()
            .frame(
                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .inner_margin(egui::Margin::ZERO),
            )
            .show(ui, |ui| {
                if self.config_open {
                    let (_changed, saved) = draw_locale_bar(ui, &mut settings.selected_locales);
                    if saved {
                        let _ = settings.save();
                        *on_locales_saved = true;
                        *status_toast = Some("Locale settings saved successfully.".into());
                    }
                }

                self.draw_canvas_toolbar(ui, licensed, status_toast, alert);
                if self.doc.is_none() {
                    self.stage_3d.clear_texture();
                    self.draw_empty_canvas_placeholder(
                        ui,
                        licensed,
                        paths,
                        settings,
                        status_toast,
                        alert,
                    );
                } else {
                    match self.stage_mode {
                        StageMode::Stage3D => self.draw_3d_stage_canvas(ui, licensed),
                        StageMode::Inspector2D => match self.view_mode {
                            CanvasViewMode::ContactSheet => {
                                self.draw_contact_sheet_canvas(ui, licensed)
                            }
                            CanvasViewMode::SingleSheet => self.draw_single_canvas(ui, licensed),
                        },
                    }
                }
            });

        self.draw_add_sprite_modal(ui.ctx(), alert, status_toast);
    }

    fn draw_left_panel(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        paths: &WorkspacePaths,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
        alert: &mut Option<AlertState>,
    ) {
        ui.add_space(11.0);
        ui.horizontal(|ui| {
            ui.spacing_mut().item_spacing.x = 0.0;
            ui.add_space(12.0);
            let (icon_r, _) = ui.allocate_exact_size(vec2(15.0, 16.0), Sense::hover());
            paint_icon(
                ui.painter(),
                icon_r.center(),
                13.5,
                StudioIcon::SpriteGrid,
                ACCENT,
            );
            ui.add_space(7.0);
            ui.label(
                RichText::new("SPRITE STUDIO")
                    .color(TEXT_PRIMARY)
                    .font(crate::theme::font_bold(11.5)),
            );
        });
        ui.add_space(5.0);
        let div_r = ui.available_rect_before_wrap();
        ui.painter().line_segment(
            [
                pos2(div_r.left() + 12.0, div_r.top()),
                pos2(div_r.right() - 12.0, div_r.top()),
            ],
            Stroke::new(1.0, BORDER),
        );
        ui.add_space(7.0);

        ui.horizontal(|ui| {
            ui.spacing_mut().item_spacing.x = 0.0;
            ui.add_space(12.0);
            ui.label(
                RichText::new("SPRITE SHEETS")
                    .color(TEXT_MUTED)
                    .font(crate::theme::font_bold(9.5)),
            );
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 4.0;
                ui.add_space(8.0);
                if studio_icon_btn(
                    ui,
                    StudioIcon::Settings,
                    "Locale Settings",
                    self.config_open,
                    true,
                    true,
                    22.0,
                )
                .clicked()
                {
                    self.config_open = !self.config_open;
                }
                if studio_icon_btn(
                    ui,
                    StudioIcon::Refresh,
                    "Refresh Folder",
                    false,
                    true,
                    true,
                    22.0,
                )
                .clicked()
                {
                    if let Some(dir) = self.linked_folder.clone() {
                        self.scan_folder(dir);
                    }
                    *toast = Some("Sprite sheets refreshed.".into());
                }
            });
        });

        let inner_rect = ui.available_rect_before_wrap().shrink2(vec2(12.0, 6.0));
        ui.scope_builder(
            UiBuilder::new()
                .max_rect(inner_rect)
                .layout(Layout::top_down(Align::Min)),
            |ui| {
                let full_w = ui.available_width();

                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = 6.0;
                    if studio_btn(
                        ui,
                        Some(StudioIcon::FileOpen),
                        "Open File",
                        ButtonVariant::Secondary,
                        licensed,
                    )
                    .on_hover_text("Open an .spr, .dds, or .bmp file")
                    .clicked()
                    {
                        if let Some(p) = FileDialog::new()
                            .set_title("Open Sprite File")
                            .set_directory(&paths.sprite_input_dir)
                            .add_filter("RF Sprite Assets", &["spr", "SPR", "dds", "DDS", "bmp", "BMP"])
                            .pick_file()
                        {
                            self.open_file(&p, alert, toast);
                        }
                    }

                    if studio_btn(
                        ui,
                        Some(StudioIcon::FolderOpen),
                        "Browse",
                        ButtonVariant::Secondary,
                        licensed,
                    )
                    .on_hover_text("Select SpriteImage folder to browse")
                    .clicked()
                    {
                        let start = self
                            .linked_folder
                            .as_deref()
                            .unwrap_or(&paths.sprite_input_dir);
                        if let Some(dir) = FileDialog::new()
                            .set_title("Select SpriteImage Folder")
                            .set_directory(start)
                            .pick_folder()
                        {
                            settings.set_last_sprite_dir_for(
                                paths.version,
                                dir.to_string_lossy().to_string(),
                            );
                            let _ = settings.save();
                            self.scan_folder(dir);
                            *toast = Some(format!("Loaded {} sprite files.", self.folder_files.len()));
                        }
                    }
                });

                ui.add_space(6.0);

                // Active Document Section/Sheet Tree Card
                let has_folder_list = !self.folder_files.is_empty() || self.linked_folder.is_some();
                let doc_tree_h = if self.doc.is_none() {
                    44.0
                } else if !has_folder_list {
                    (ui.available_height() - 8.0).max(120.0)
                } else {
                    (ui.available_height() * 0.44).clamp(140.0, 260.0)
                };

                egui::Frame::new()
                    .fill(BG_CANVAS)
                    .stroke(Stroke::new(1.0, BORDER))
                    .corner_radius(CornerRadius::same(5))
                    .inner_margin(egui::Margin::same(6))
                    .show(ui, |ui| {
                        ui.set_min_width(full_w - 14.0);
                        if self.doc.is_some() {
                            ScrollArea::vertical()
                                .id_salt("sprite_doc_tree")
                                .auto_shrink([false, false])
                                .max_height(doc_tree_h)
                                .show(ui, |ui| {
                                    ui.set_min_width(ui.available_width());
                                    self.draw_doc_tree(ui, licensed);
                                });
                        } else {
                            ui.set_min_height(32.0);
                            ui.vertical_centered(|ui| {
                                ui.add_space(8.0);
                                ui.label(
                                    RichText::new("No sprite file loaded")
                                        .color(TEXT_DIM)
                                        .size(10.5),
                                );
                            });
                        }
                    });

                if has_folder_list {
                    let filter_lower = self.folder_filter.trim().to_ascii_lowercase();
                    let filtered_indices: Vec<usize> = self
                        .folder_files
                        .iter()
                        .enumerate()
                        .filter(|(_, e)| {
                            filter_lower.is_empty()
                                || e.display_rel.to_ascii_lowercase().contains(&filter_lower)
                        })
                        .map(|(i, _)| i)
                        .collect();

                    ui.add_space(8.0);
                    ui.horizontal(|ui| {
                        ui.label(
                            RichText::new("FOLDER BROWSER")
                                .color(TEXT_MUTED)
                                .font(crate::theme::font_bold(9.5)),
                        );
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            let count_lbl = if filter_lower.is_empty() {
                                format!("{} files", self.folder_files.len())
                            } else {
                                format!("{}/{} files", filtered_indices.len(), self.folder_files.len())
                            };
                            ui.label(RichText::new(count_lbl).color(TEXT_DIM).size(9.5));
                        });
                    });
                    ui.add_space(3.0);

                    let (browser_rows, all_folder_keys) = build_folder_browser_rows(
                        &self.folder_files,
                        &filtered_indices,
                        &self.collapsed_folders,
                        !filter_lower.is_empty(),
                    );
                    let has_folders = !all_folder_keys.is_empty();

                    ui.horizontal(|ui| {
                        ui.spacing_mut().item_spacing.x = 4.0;
                        let has_filter = !self.folder_filter.is_empty();
                        let btn_reserve = 48.0 + if has_filter { 26.0 } else { 0.0 };
                        let text_w = (full_w - btn_reserve).max(60.0);
                        ui.add(
                            egui::TextEdit::singleline(&mut self.folder_filter)
                                .hint_text("Search .spr / .dds / .bmp...")
                                .desired_width(text_w)
                                .font(FontId::proportional(11.0)),
                        );
                        if has_filter
                            && studio_icon_btn(
                                ui,
                                StudioIcon::Close,
                                "Clear search filter",
                                false,
                                true,
                                true,
                                22.0,
                            )
                            .clicked()
                        {
                            self.folder_filter.clear();
                        }
                        if studio_icon_btn(
                            ui,
                            StudioIcon::ExpandAll,
                            "Expand All Folders",
                            false,
                            true,
                            has_folders,
                            22.0,
                        )
                        .clicked()
                        {
                            self.collapsed_folders.clear();
                        }
                        if studio_icon_btn(
                            ui,
                            StudioIcon::CollapseAll,
                            "Collapse All Folders",
                            false,
                            true,
                            has_folders,
                            22.0,
                        )
                        .clicked()
                        {
                            self.collapsed_folders = all_folder_keys.iter().cloned().collect();
                        }
                    });
                    ui.add_space(4.0);

                    let mut clicked_path: Option<PathBuf> = None;
                    let mut toggle_folder: Option<String> = None;
                    let active_path = self.doc.as_ref().map(|d| d.path.clone());
                    let browser_h = ui.available_height().max(60.0);

                    egui::Frame::new()
                        .fill(BG_CANVAS)
                        .stroke(Stroke::new(1.0, BORDER))
                        .corner_radius(CornerRadius::same(5))
                        .inner_margin(egui::Margin::same(4))
                        .show(ui, |ui| {
                            ui.set_min_width(full_w - 10.0);
                            ui.set_min_height((browser_h - 10.0).max(40.0));
                            if browser_rows.is_empty() {
                                ui.vertical_centered(|ui| {
                                    ui.add_space(16.0);
                                    let msg = if self.folder_files.is_empty() {
                                        "Folder is empty.\nClick 'Browse' to select SpriteImage."
                                    } else {
                                        "No matching sprite files."
                                    };
                                    ui.label(RichText::new(msg).color(TEXT_DIM).size(10.0));
                                });
                            } else {
                                let row_h = 22.0;
                                ScrollArea::vertical()
                                    .id_salt("sprite_folder_browser")
                                    .auto_shrink([false, false])
                                    .max_height((browser_h - 10.0).max(40.0))
                                    .show_rows(ui, row_h, browser_rows.len(), |ui, row_range| {
                                        ui.set_min_width(ui.available_width());
                                        for row_idx in row_range {
                                            match &browser_rows[row_idx] {
                                                FolderBrowserRow::Folder {
                                                    key,
                                                    name,
                                                    depth,
                                                    file_count,
                                                    expanded,
                                                } => {
                                                    if draw_folder_dir_row(
                                                        ui,
                                                        key,
                                                        name,
                                                        *depth,
                                                        *file_count,
                                                        *expanded,
                                                    ) {
                                                        toggle_folder = Some(key.clone());
                                                    }
                                                }
                                                FolderBrowserRow::File {
                                                    entry_idx,
                                                    name,
                                                    depth,
                                                } => {
                                                    let entry = &self.folder_files[*entry_idx];
                                                    let selected =
                                                        active_path.as_ref() == Some(&entry.path);
                                                    if draw_folder_file_row(
                                                        ui,
                                                        name,
                                                        &entry.display_rel,
                                                        *depth,
                                                        selected,
                                                        licensed,
                                                    ) && licensed
                                                    {
                                                        clicked_path = Some(entry.path.clone());
                                                    }
                                                }
                                            }
                                        }
                                    });
                            }
                        });

                    if let Some(key) = toggle_folder {
                        if self.collapsed_folders.contains(&key) {
                            self.collapsed_folders.remove(&key);
                        } else {
                            self.collapsed_folders.insert(key);
                        }
                    }
                    if let Some(p) = clicked_path {
                        self.open_file(&p, alert, toast);
                    }
                }
            },
        );
    }

    fn draw_doc_tree(&mut self, ui: &mut Ui, licensed: bool) {
        let Some(doc) = &self.doc else { return };
        let fname = doc
            .path
            .file_name()
            .unwrap_or_default()
            .to_string_lossy()
            .to_string();
        let multi_sec = doc.sections.len() > 1;
        let total_frames: usize = doc.sections.iter().map(|s| s.images.len()).sum();
        let dirty_tag = if doc.has_dirty() { " *" } else { "" };

        // Root node row: clicking switches to All-Frames Contact Sheet view
        let root_selected = self.view_mode == CanvasViewMode::ContactSheet && total_frames > 1;
        let mut switch_to_contact_sheet = false;
        let mut expand_all_secs = false;
        let mut collapse_all_secs = false;
        ui.horizontal(|ui| {
            ui.spacing_mut().item_spacing.x = 2.0;
            let row_w = (ui.available_width() - if multi_sec { 40.0 } else { 0.0 }).max(80.0);
            let (r, resp) = ui.allocate_exact_size(vec2(row_w, 24.0), Sense::click());
            let hovered = licensed && resp.hovered();
            if hovered {
                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
            }
            let hover_t = ui
                .ctx()
                .animate_bool_with_time(Id::unique("spr_doc_root_hov"), hovered, 0.12);
            if root_selected {
                ui.painter().rect_filled(r, CornerRadius::same(4), ACCENT_TINT);
                let pill = Rect::from_min_size(pos2(r.left() + 2.0, r.top() + 5.0), vec2(2.0, 14.0));
                ui.painter().rect_filled(pill, CornerRadius::same(1), ACCENT);
            } else if hover_t > 0.001 {
                ui.painter().rect_filled(
                    r,
                    CornerRadius::same(4),
                    lerp_rgba(Color32::TRANSPARENT, BG_HOVER, hover_t),
                );
            }
            let cy = r.center().y;
            let root_fg = if root_selected {
                ACCENT_TEXT
            } else if hovered {
                TEXT_PRIMARY
            } else {
                TEXT_SECONDARY
            };
            let root_icon_col = if root_selected { ACCENT } else { ACCENT_TEXT };
            paint_animated_chevron(ui.painter(), pos2(r.left() + 10.0, cy), 1.0, TEXT_MUTED);
            paint_icon(
                ui.painter(),
                pos2(r.left() + 23.0, cy),
                12.5,
                StudioIcon::FolderOpen,
                root_icon_col,
            );
            ui.painter_at(r.shrink2(vec2(4.0, 0.0))).text(
                pos2(r.left() + 34.0, cy),
                Align2::LEFT_CENTER,
                format!("{}{} ({} frames)", fname, dirty_tag, total_frames),
                FontId::proportional(10.5),
                root_fg,
            );
            if resp.clicked() && licensed && total_frames > 1 {
                switch_to_contact_sheet = true;
            }
            if multi_sec {
                if studio_icon_btn(
                    ui,
                    StudioIcon::ExpandAll,
                    "Expand All Groups",
                    false,
                    false,
                    true,
                    18.0,
                )
                .clicked()
                {
                    expand_all_secs = true;
                }
                if studio_icon_btn(
                    ui,
                    StudioIcon::CollapseAll,
                    "Collapse All Groups",
                    false,
                    false,
                    true,
                    18.0,
                )
                .clicked()
                {
                    collapse_all_secs = true;
                }
            }
        });

        let mut next_selection: Option<(usize, usize, usize, bool)> = None;
        let mut clicked_group: Option<usize> = None;
        let mut global_idx = 0usize;

        for (sec_idx, sec) in doc.sections.iter().enumerate() {
            if self.section_expanded.len() <= sec_idx {
                self.section_expanded.resize(sec_idx + 1, true);
            }
            if multi_sec {
                let sec_dirty = sec.images.iter().any(|i| i.dirty);
                let expanded = self.section_expanded[sec_idx];
                let lbl = format!(
                    "Group {} ({} frames){}",
                    sec_idx,
                    sec.images.len(),
                    if sec_dirty { " *" } else { "" }
                );
                let row_w = ui.available_width();
                let (r, resp) = ui.allocate_exact_size(vec2(row_w, 22.0), Sense::click());
                if resp.hovered() {
                    ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
                }
                let hover_t = ui.ctx().animate_bool_with_time(
                    Id::unique(("spr_sec_hov", sec_idx)),
                    resp.hovered(),
                    0.12,
                );
                if hover_t > 0.001 {
                    ui.painter().rect_filled(
                        r,
                        CornerRadius::same(4),
                        lerp_rgba(Color32::TRANSPARENT, BG_HOVER, hover_t),
                    );
                }
                let open_t = ui.ctx().animate_bool_with_time(
                    Id::unique(("spr_sec_open", sec_idx)),
                    expanded,
                    0.14,
                );
                let cy = r.center().y;
                let grp_icon_col = if sec_dirty { AMBER } else { ACCENT };
                let grp_txt_col = if sec_dirty {
                    AMBER
                } else if resp.hovered() {
                    TEXT_PRIMARY
                } else {
                    TEXT_SECONDARY
                };
                paint_animated_chevron(ui.painter(), pos2(r.left() + 15.0, cy), open_t, TEXT_MUTED);
                paint_icon(
                    ui.painter(),
                    pos2(r.left() + 28.0, cy),
                    12.0,
                    StudioIcon::FolderOpen,
                    grp_icon_col,
                );
                ui.painter_at(r.shrink2(vec2(4.0, 0.0))).text(
                    pos2(r.left() + 39.0, cy),
                    Align2::LEFT_CENTER,
                    lbl,
                    FontId::proportional(10.5),
                    grp_txt_col,
                );
                if resp.clicked() {
                    let arrow_hit = resp
                        .interact_pointer_pos()
                        .map(|p| p.x <= r.left() + 26.0)
                        .unwrap_or(false);
                    if arrow_hit || self.view_mode == CanvasViewMode::SingleSheet {
                        self.section_expanded[sec_idx] = !expanded;
                    } else {
                        self.section_expanded[sec_idx] = true;
                        clicked_group = Some(sec_idx);
                    }
                }
            }

            if !multi_sec || self.section_expanded[sec_idx] {
                for (img_idx, img) in sec.images.iter().enumerate() {
                    let g_idx = global_idx + img_idx;
                    let is_cur = match self.view_mode {
                        CanvasViewMode::ContactSheet => self.selected_cells.contains(&g_idx),
                        CanvasViewMode::SingleSheet => {
                            sec_idx == self.active_sec && img_idx == self.active_img
                        }
                    };
                    let indent = if multi_sec { 26.0 } else { 18.0 };
                    let dirty_mark = if img.dirty { " *" } else { "" };
                    let label = format!(
                        "#{}  {}_{}x{}  {}{}",
                        g_idx,
                        if multi_sec {
                            format!("S{}.{}", sec_idx, img_idx)
                        } else {
                            format!("Map{}", img_idx)
                        },
                        img.width_rf,
                        img.height_rf,
                        img.format.short_label(),
                        dirty_mark
                    );
                    let (clicked, dbl_clicked) =
                        draw_sprite_sheet_row(ui, indent, &label, is_cur, img.dirty, licensed);
                    if (clicked || dbl_clicked) && licensed {
                        next_selection = Some((sec_idx, img_idx, g_idx, dbl_clicked));
                    }
                }
            }
            global_idx += sec.images.len();
        }

        if switch_to_contact_sheet {
            let cur_g = self.sec_img_to_global(self.active_sec, self.active_img);
            self.view_mode = CanvasViewMode::ContactSheet;
            self.selected_cells.clear();
            self.selected_cells.insert(cur_g);
            self.last_clicked_cell = Some(cur_g);
        }

        if expand_all_secs {
            self.section_expanded.fill(true);
        } else if collapse_all_secs {
            self.section_expanded.fill(false);
        }

        if let Some(grp) = clicked_group {
            self.view_mode = CanvasViewMode::ContactSheet;
            self.pending_scroll_to_group = Some(grp);
        }

        if let Some((s, i, g_idx, dbl)) = next_selection {
            self.active_sec = s;
            self.active_img = i;
            self.tex_cache = None;
            if dbl {
                self.view_mode = CanvasViewMode::SingleSheet;
                self.selected_cells.clear();
                self.selected_cells.insert(0);
                self.last_clicked_cell = Some(0);
            } else if self.view_mode == CanvasViewMode::ContactSheet {
                self.selected_cells.clear();
                self.selected_cells.insert(g_idx);
                self.last_clicked_cell = Some(g_idx);
                self.pending_scroll_to_cell = Some(g_idx);
            } else {
                self.selected_cells.clear();
                let has_cells = self
                    .current_entry()
                    .map(|e| !e.cell_rects().is_empty())
                    .unwrap_or(false);
                if has_cells {
                    self.selected_cells.insert(0);
                    self.last_clicked_cell = Some(0);
                } else {
                    self.last_clicked_cell = None;
                }
            }
        }
    }

    fn draw_canvas_toolbar(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        toast: &mut Option<String>,
        alert: &mut Option<AlertState>,
    ) {
        let avail_w = ui.available_width();
        let (bar_rect, _) = ui.allocate_exact_size(vec2(avail_w, 36.0), Sense::hover());
        ui.painter().rect_filled(bar_rect, CornerRadius::ZERO, theme::BG_MAIN);
        ui.painter().line_segment(
            [
                pos2(bar_rect.left(), bar_rect.bottom() - 0.5),
                pos2(bar_rect.right(), bar_rect.bottom() - 0.5),
            ],
            Stroke::new(1.0, BORDER),
        );

        let toolbar_enabled = licensed && self.current_entry().is_some();
        let total_frames = self.total_doc_frames();
        let inner = bar_rect.shrink2(vec2(10.0, 4.0));
        let mut load_companion: Option<PathBuf> = None;

        ui.scope_builder(
            UiBuilder::new()
                .max_rect(inner)
                .layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.spacing_mut().item_spacing.x = 4.0;
                ui.spacing_mut().button_padding = vec2(7.0, 3.0);
                ui.add_enabled_ui(toolbar_enabled, |ui| {
                    // 1. View Mode Switcher: Recessed Machined Segmented Control
                    if total_frames > 1 {
                        let is_sheet = self.view_mode == CanvasViewMode::ContactSheet;
                        let sheet_lbl = format!("All Frames ({})", total_frames);
                        let single_lbl = format!("Single Map (S{}.#{})", self.active_sec, self.active_img);
                        let view_items = [
                            SegItem {
                                icon: Some(StudioIcon::ContactSheet),
                                label: &sheet_lbl,
                                tooltip: "Display all sections & frames together on one contact sheet",
                            },
                            SegItem {
                                icon: Some(StudioIcon::SpriteGrid),
                                label: &single_lbl,
                                tooltip: "Inspect or grid-slice the active Sprite Map entry individually",
                            },
                        ];
                        if let Some(chosen_view) = draw_segmented_group(
                            ui,
                            "sprite_view_mode_seg",
                            &view_items,
                            if is_sheet { 0 } else { 1 },
                            toolbar_enabled,
                        ) {
                            if chosen_view == 0 && !is_sheet {
                                let g = self.sec_img_to_global(self.active_sec, self.active_img);
                                self.view_mode = CanvasViewMode::ContactSheet;
                                self.selected_cells.clear();
                                self.selected_cells.insert(g);
                                self.last_clicked_cell = Some(g);
                            } else if chosen_view == 1 && is_sheet {
                                self.view_mode = CanvasViewMode::SingleSheet;
                                self.selected_cells.clear();
                                self.selected_cells.insert(0);
                                self.last_clicked_cell = Some(0);
                            }
                        }
                        toolbar_divider(ui, 16.0);
                    }

                    // Companion Full SPR loader button if user opened a 1-frame stub file
                    if let Some(comp) = &self.companion_full_path {
                        if studio_compact_btn(
                            ui,
                            Some(StudioIcon::Layers),
                            "Load Full 34-Frame SPR",
                            ButtonVariant::AccentSubtle,
                            toolbar_enabled,
                        )
                        .on_hover_text(format!(
                            "This file only contains 1 stub frame. Click to open full version:\n{}",
                            comp.display()
                        ))
                        .clicked()
                        {
                            load_companion = Some(comp.clone());
                        }
                        toolbar_divider(ui, 16.0);
                    }

                    // 2. Grid Layout Selector (only in SingleSheet mode)
                    if self.view_mode == CanvasViewMode::SingleSheet {
                        let (detected_lbl, cur_sel) = if let Some(entry) = self.current_entry() {
                            let sel = match entry.layout_override {
                                None => LayoutSelection::Auto,
                                Some(GridLayout::SingleLogical) => LayoutSelection::SingleLogical,
                                Some(GridLayout::FullTexture) => LayoutSelection::FullTexture,
                                Some(GridLayout::UniformCell { cell_w: 64, cell_h: 64 }) => LayoutSelection::Cell64,
                                Some(GridLayout::UniformCell { cell_w: 32, cell_h: 32 }) => LayoutSelection::Cell32,
                                Some(GridLayout::UniformCell { cell_w: 16, cell_h: 16 }) => LayoutSelection::Cell16,
                                Some(GridLayout::UniformCell { .. }) => LayoutSelection::CustomCell,
                                Some(GridLayout::FixedGrid { .. }) => LayoutSelection::CustomGrid,
                            };
                            (entry.detected_layout.label(), sel)
                        } else {
                            ("None".into(), LayoutSelection::Auto)
                        };

                        let combo_text = match cur_sel {
                            LayoutSelection::Auto => format!("Auto: {}", detected_lbl),
                            LayoutSelection::SingleLogical => "Single (Logical)".into(),
                            LayoutSelection::FullTexture => "Full Texture".into(),
                            LayoutSelection::Cell64 => "Grid 64x64".into(),
                            LayoutSelection::Cell32 => "Grid 32x32".into(),
                            LayoutSelection::Cell16 => "Grid 16x16".into(),
                            LayoutSelection::CustomCell => format!("Custom {}x{}px", self.custom_cell_w, self.custom_cell_h),
                            LayoutSelection::CustomGrid => format!("Custom {}x{} cells", self.custom_cols, self.custom_rows),
                        };

                        ui.label(RichText::new("Layout:").color(TEXT_MUTED).size(10.0).strong());
                        let mut chosen = cur_sel;
                        egui::ComboBox::from_id_salt("sprite_layout_combo")
                            .selected_text(RichText::new(combo_text).size(10.0))
                            .width(106.0)
                            .show_ui(ui, |ui| {
                                ui.selectable_value(&mut chosen, LayoutSelection::Auto, format!("Auto ({})", detected_lbl));
                                ui.selectable_value(&mut chosen, LayoutSelection::SingleLogical, "Single (Logical)");
                                ui.selectable_value(&mut chosen, LayoutSelection::FullTexture, "Full Texture");
                                ui.selectable_value(&mut chosen, LayoutSelection::Cell64, "Grid 64x64");
                                ui.selectable_value(&mut chosen, LayoutSelection::Cell32, "Grid 32x32");
                                ui.selectable_value(&mut chosen, LayoutSelection::Cell16, "Grid 16x16");
                                ui.selectable_value(&mut chosen, LayoutSelection::CustomCell, "Custom Cell WxH");
                                ui.selectable_value(&mut chosen, LayoutSelection::CustomGrid, "Custom Grid Cols x Rows");
                            });

                        if chosen != cur_sel {
                            self.selected_cells.clear();
                            self.last_clicked_cell = None;
                            let cw = self.custom_cell_w;
                            let ch = self.custom_cell_h;
                            let cols = self.custom_cols;
                            let rows = self.custom_rows;
                            if let Some(entry) = self.current_entry_mut() {
                                entry.layout_override = match chosen {
                                    LayoutSelection::Auto => None,
                                    LayoutSelection::SingleLogical => Some(GridLayout::SingleLogical),
                                    LayoutSelection::FullTexture => Some(GridLayout::FullTexture),
                                    LayoutSelection::Cell64 => Some(GridLayout::UniformCell { cell_w: 64, cell_h: 64 }),
                                    LayoutSelection::Cell32 => Some(GridLayout::UniformCell { cell_w: 32, cell_h: 32 }),
                                    LayoutSelection::Cell16 => Some(GridLayout::UniformCell { cell_w: 16, cell_h: 16 }),
                                    LayoutSelection::CustomCell => Some(GridLayout::UniformCell {
                                        cell_w: cw,
                                        cell_h: ch,
                                    }),
                                    LayoutSelection::CustomGrid => Some(GridLayout::FixedGrid {
                                        cols,
                                        rows,
                                    }),
                                };
                            }
                        }

                        if chosen == LayoutSelection::CustomCell {
                            let cw_chg = ui.add(DragValue::new(&mut self.custom_cell_w).range(4..=2048).prefix("W:")).changed();
                            let ch_chg = ui.add(DragValue::new(&mut self.custom_cell_h).range(4..=2048).prefix("H:")).changed();
                            if cw_chg || ch_chg {
                                let cw = self.custom_cell_w;
                                let ch = self.custom_cell_h;
                                if let Some(entry) = self.current_entry_mut() {
                                    entry.layout_override = Some(GridLayout::UniformCell {
                                        cell_w: cw,
                                        cell_h: ch,
                                    });
                                }
                            }
                        } else if chosen == LayoutSelection::CustomGrid {
                            let c_chg = ui.add(DragValue::new(&mut self.custom_cols).range(1..=128).prefix("C:")).changed();
                            let r_chg = ui.add(DragValue::new(&mut self.custom_rows).range(1..=128).prefix("R:")).changed();
                            if c_chg || r_chg {
                                let cols = self.custom_cols;
                                let rows = self.custom_rows;
                                if let Some(entry) = self.current_entry_mut() {
                                    entry.layout_override = Some(GridLayout::FixedGrid {
                                        cols,
                                        rows,
                                    });
                                }
                            }
                        }

                        toolbar_divider(ui, 16.0);
                    }

                    // 3. Jump #
                    ui.label(RichText::new("Jump #").color(TEXT_MUTED).size(10.0).strong());
                    let resp = ui.add(
                        egui::TextEdit::singleline(&mut self.jump_input)
                            .hint_text("idx")
                            .desired_width(32.0),
                    );
                    let enter = resp.lost_focus() && ui.input(|i| i.key_pressed(egui::Key::Enter));
                    let go_clicked = studio_compact_btn(
                        ui,
                        Some(StudioIcon::ArrowRight),
                        "Go",
                        ButtonVariant::Secondary,
                        toolbar_enabled,
                    )
                    .on_hover_text("Jump to frame / cell index")
                    .clicked();
                    if enter || go_clicked {
                        if let Ok(idx) = self.jump_input.trim().parse::<usize>() {
                            match self.view_mode {
                                CanvasViewMode::ContactSheet => {
                                    if idx < total_frames {
                                        if let Some((s, i)) = self.global_to_sec_img(idx) {
                                            self.active_sec = s;
                                            self.active_img = i;
                                            self.tex_cache = None;
                                        }
                                        self.selected_cells.clear();
                                        self.selected_cells.insert(idx);
                                        self.last_clicked_cell = Some(idx);
                                        self.pending_scroll_to_cell = Some(idx);
                                    } else {
                                        *toast = Some(format!("Frame #{} out of range (0..{}).", idx, total_frames));
                                    }
                                }
                                CanvasViewMode::SingleSheet => {
                                    if let Some(entry) = self.current_entry() {
                                        let total = entry.cell_rects().len();
                                        if idx < total {
                                            self.selected_cells.clear();
                                            self.selected_cells.insert(idx);
                                            self.last_clicked_cell = Some(idx);
                                            self.pending_scroll_to_cell = Some(idx);
                                        } else {
                                            *toast = Some(format!("Index #{} out of range (0..{}).", idx, total));
                                        }
                                    }
                                }
                            }
                        }
                    }

                    toolbar_divider(ui, 16.0);

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::CropBound),
                        "Bound",
                        if self.show_logical_bound {
                            ButtonVariant::Active
                        } else {
                            ButtonVariant::Ghost
                        },
                        toolbar_enabled,
                    )
                    .on_hover_text("Crop / highlight logical sprite size (width_rf x height_rf)")
                    .clicked()
                    {
                        self.show_logical_bound = !self.show_logical_bound;
                    }

                    toolbar_divider(ui, 16.0);

                    // 5. Sheet Expansion & Structure Tools
                    if self.view_mode == CanvasViewMode::SingleSheet {
                        if studio_compact_btn(
                            ui,
                            Some(StudioIcon::ExpandHeight),
                            "2x Height",
                            ButtonVariant::Ghost,
                            toolbar_enabled,
                        )
                        .on_hover_text("Double atlas height (preserves width & existing Item.edf icon IDs)")
                        .clicked()
                        {
                            if let Some(entry) = self.current_entry_mut() {
                                let new_h = (entry.actual_height * 2).min(4096);
                                if new_h <= entry.actual_height {
                                    *alert = Some(AlertState {
                                        title: "Max Height Reached".into(),
                                        message: "Texture height is already at 4096px limit.".into(),
                                        kind: AlertKind::Warning,
                                    });
                                } else {
                                    match expand_atlas_height(entry, new_h) {
                                        Ok(()) => {
                                            self.tex_revision += 1;
                                            *toast = Some(format!("Expanded height to {}px (lossless).", new_h));
                                        }
                                        Err(e) => {
                                            *alert = Some(AlertState {
                                                title: "Expand Failed".into(),
                                                message: e.to_string(),
                                                kind: AlertKind::Error,
                                            });
                                        }
                                    }
                                }
                            }
                        }
                    }

                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Plus),
                        "Add",
                        ButtonVariant::Ghost,
                        toolbar_enabled,
                    )
                    .on_hover_text("Append new blank sprite entry to current section")
                    .clicked()
                    {
                        self.add_modal.open = true;
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Duplicate),
                        "Duplicate",
                        ButtonVariant::Ghost,
                        toolbar_enabled,
                    )
                    .on_hover_text("Duplicate current sprite entry")
                    .clicked()
                    {
                        if let Some(doc) = &mut self.doc {
                            if let Some(sec) = doc.sections.get_mut(self.active_sec) {
                                if let Some(mut cloned) = sec.images.get(self.active_img).cloned() {
                                    cloned.dirty = true;
                                    sec.images.push(cloned);
                                    self.active_img = sec.images.len() - 1;
                                    self.tex_cache = None;
                                    self.sheet_cache = None;
                                    self.tex_revision += 1;
                                    *toast = Some(format!("Duplicated as S{}.#{}", self.active_sec, self.active_img));
                                }
                            }
                        }
                    }
                    if studio_compact_btn(
                        ui,
                        Some(StudioIcon::Trash),
                        "Delete",
                        ButtonVariant::Danger,
                        toolbar_enabled,
                    )
                    .on_hover_text("Delete current sprite entry")
                    .clicked()
                    {
                        if let Some(doc) = &mut self.doc {
                            if let Some(sec) = doc.sections.get_mut(self.active_sec) {
                                if sec.images.len() > 1 {
                                    sec.images.remove(self.active_img);
                                    if self.active_img >= sec.images.len() {
                                        self.active_img = sec.images.len() - 1;
                                    }
                                    self.tex_cache = None;
                                    self.sheet_cache = None;
                                    self.tex_revision += 1;
                                    self.selected_cells.clear();
                                    *toast = Some("Sprite entry deleted.".into());
                                } else {
                                    *toast = Some("Cannot delete the only sprite in this section.".into());
                                }
                            }
                        }
                    }
                });
            },
        );

        if let Some(p) = load_companion {
            self.open_file(&p, alert, toast);
        }
    }

    /// Renders all sections & frames together on one interactive Contact Sheet (like `journal_415_sheet.png`).
    fn draw_contact_sheet_canvas(&mut self, ui: &mut Ui, licensed: bool) {
        if !self.ensure_contact_sheet_cache(ui.ctx()) {
            return;
        }

        let canvas_avail = ui.available_rect_before_wrap();
        if ui.rect_contains_pointer(canvas_avail) {
            let (ctrl, scroll_y) = ui.input(|i| (i.modifiers.ctrl, i.smooth_scroll_delta.y));
            if ctrl && scroll_y.abs() > 0.1 {
                self.fit_to_width = false;
                let factor = if scroll_y > 0.0 { 1.15 } else { 1.0 / 1.15 };
                self.zoom = (self.zoom * factor).clamp(0.25, 16.0);
            }
        }

        let pad_x = 16.0;
        let pad_y = 54.0;
        let gap_x = 12.0;
        let gap_y = 10.0;
        let label_h = 16.0;

        struct PlacedFrame {
            global_idx: usize,
            sec_idx: usize,
            img_idx: usize,
            box_rect: Rect,
            img_rect: Rect,
            uv: Rect,
            label: String,
            dirty: bool,
            tex_id: egui::TextureId,
        }

        struct PlacedGroup {
            sec_idx: usize,
            title: String,
            dirty: bool,
            pos: Pos2,
        }

        let compute_layout = |scale: f32, max_row_w: f32| -> (Vec<PlacedGroup>, Vec<PlacedFrame>, f32, f32) {
            let mut groups = Vec::new();
            let mut frames = Vec::new();
            let mut cur_y = pad_y;
            let mut max_x = 0.0f32;

            if let (Some(doc), Some(cache)) = (&self.doc, &self.sheet_cache) {
                let mut f_cursor = 0usize;
                for (sec_idx, sec) in doc.sections.iter().enumerate() {
                    if sec.images.is_empty() {
                        continue;
                    }
                    let sec_dirty = sec.images.iter().any(|i| i.dirty);
                    groups.push(PlacedGroup {
                        sec_idx,
                        title: format!("Group {} ({} frames)", sec_idx, sec.images.len()),
                        dirty: sec_dirty,
                        pos: pos2(pad_x, cur_y),
                    });
                    cur_y += 20.0;

                    let mut row_x = pad_x;
                    let mut row_h = 0.0f32;

                    for _ in 0..sec.images.len() {
                        let Some(ft) = cache.frames.get(f_cursor) else {
                            break;
                        };
                        f_cursor += 1;

                        let (src_w, src_h, uv) = if self.show_logical_bound {
                            let wrf = ft.width_rf.max(1).min(ft.actual_width.max(1));
                            let hrf = ft.height_rf.max(1).min(ft.actual_height.max(1));
                            (
                                wrf,
                                hrf,
                                Rect::from_min_max(
                                    pos2(0.0, 0.0),
                                    pos2(
                                        wrf as f32 / ft.actual_width.max(1) as f32,
                                        hrf as f32 / ft.actual_height.max(1) as f32,
                                    ),
                                ),
                            )
                        } else {
                            (
                                ft.actual_width.max(1),
                                ft.actual_height.max(1),
                                Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
                            )
                        };

                        let disp_w = (src_w as f32 * scale).max(11.0);
                        let disp_h = (src_h as f32 * scale).max(11.0);
                        let box_w = disp_w + 4.0;
                        let box_h = disp_h + 4.0;
                        let label = format!("#{}_{}x{}", ft.global_idx, ft.width_rf, ft.height_rf);
                        let min_slot_w = if self.show_index {
                            (label.len() as f32 * 5.4).max(box_w)
                        } else {
                            box_w
                        };

                        if row_x > pad_x && row_x + min_slot_w > pad_x + max_row_w {
                            cur_y += row_h + gap_y;
                            row_x = pad_x;
                            row_h = 0.0;
                        }

                        let box_rect = Rect::from_min_size(pos2(row_x, cur_y), vec2(box_w, box_h));
                        let img_rect = Rect::from_center_size(box_rect.center(), vec2(disp_w, disp_h));

                        frames.push(PlacedFrame {
                            global_idx: ft.global_idx,
                            sec_idx: ft.sec_idx,
                            img_idx: ft.img_idx,
                            box_rect,
                            img_rect,
                            uv,
                            label,
                            dirty: ft.dirty,
                            tex_id: ft.handle.id(),
                        });

                        row_x += min_slot_w + gap_x;
                        max_x = max_x.max(row_x + pad_x);
                        row_h = row_h.max(box_h + if self.show_index { label_h } else { 2.0 });
                    }

                    cur_y += row_h + 12.0;
                }
            }
            (groups, frames, max_x, cur_y + pad_y)
        };

        let mut scale = if self.fit_to_width {
            let (_, _, unscaled_w, unscaled_h) = compute_layout(1.0, 880.0);
            let sx = (canvas_avail.width() - 24.0) / unscaled_w.max(1.0);
            let sy = (canvas_avail.height() - 16.0) / unscaled_h.max(1.0);
            sx.min(sy).clamp(0.32, 1.0)
        } else {
            self.zoom
        };
        let mut target_row_w = (canvas_avail.width() - 36.0).max(860.0 * scale);
        let (mut placed_groups, mut placed_frames, mut max_x, mut end_y) =
            compute_layout(scale, target_row_w);

        if self.fit_to_width && end_y > canvas_avail.height() - 4.0 {
            let ratio = ((canvas_avail.height() - 180.0).max(120.0)) / (end_y - 180.0).max(1.0);
            scale = (scale * ratio).clamp(0.30, 1.0);
            target_row_w = (canvas_avail.width() - 36.0).max(860.0 * scale);
            (placed_groups, placed_frames, max_x, end_y) = compute_layout(scale, target_row_w);
        }
        self.effective_scale = scale;

        let total_size = vec2(
            max_x.max(canvas_avail.width()),
            end_y.max(canvas_avail.height()),
        );
        let mut clicked_frame: Option<(usize, usize, usize, bool)> = None;

        ScrollArea::both()
            .id_salt("sprite_contact_sheet_scroll")
            .auto_shrink([false, false])
            .show(ui, |ui| {
                let (sheet_rect, resp) = ui.allocate_exact_size(total_size, Sense::click());
                let origin = sheet_rect.min.to_vec2();
                let clip = ui.clip_rect();
                let p = ui.painter_at(clip);

                // Sheet background
                p.rect_filled(clip, CornerRadius::ZERO, BG_CANVAS);

                // Group titles
                for grp in &placed_groups {
                    let g_pos = grp.pos + origin;
                    if g_pos.y + 20.0 >= clip.top() && g_pos.y <= clip.bottom() {
                        let pip_col = if grp.dirty { AMBER } else { ACCENT };
                        let txt_col = if grp.dirty { AMBER } else { TEXT_SECONDARY };
                        p.rect_filled(
                            Rect::from_min_size(pos2(g_pos.x, g_pos.y + 2.5), vec2(2.0, 10.5)),
                            CornerRadius::same(1),
                            pip_col,
                        );
                        p.text(
                            pos2(g_pos.x + 7.0, g_pos.y),
                            Align2::LEFT_TOP,
                            &grp.title,
                            FontId::proportional(11.0),
                            txt_col,
                        );
                    }
                    if self.pending_scroll_to_group == Some(grp.sec_idx) {
                        let target = Rect::from_min_size(g_pos, vec2(200.0, 40.0));
                        ui.scroll_to_rect(target, Some(Align::TOP));
                    }
                }
                self.pending_scroll_to_group = None;

                let sel_fill =
                    Color32::from_rgba_unmultiplied(ACCENT.r(), ACCENT.g(), ACCENT.b(), 72);

                for pf in &placed_frames {
                    let b_rect = pf.box_rect.translate(origin);
                    let i_rect = pf.img_rect.translate(origin);
                    let full_slot = Rect::from_min_max(b_rect.min, pos2(b_rect.right() + 24.0, b_rect.bottom() + label_h));

                    if self.pending_scroll_to_cell == Some(pf.global_idx) {
                        ui.scroll_to_rect(full_slot, Some(Align::Center));
                    }

                    if !full_slot.intersects(clip) {
                        continue;
                    }

                    // 1. Frame background
                    let vis_box = b_rect.intersect(clip);
                    if vis_box.width() > 0.0 && vis_box.height() > 0.0 {
                        let bp = ui.painter_at(vis_box);
                        paint_canvas_backdrop(&bp, b_rect, vis_box, self.bg_mode, 10.0, CornerRadius::same(2));

                        // 2. Sprite frame texture
                        bp.image(pf.tex_id, i_rect, pf.uv, Color32::WHITE);
                    }

                    // 3. Frame border & selection highlight
                    let is_sel = self.selected_cells.contains(&pf.global_idx);
                    if is_sel {
                        p.rect(
                            b_rect,
                            CornerRadius::same(2),
                            sel_fill,
                            Stroke::new(1.8, ACCENT),
                            StrokeKind::Inside,
                        );
                    } else {
                        let bd_col = if pf.dirty { AMBER } else { BORDER_LIGHT };
                        p.rect_stroke(
                            b_rect,
                            CornerRadius::same(2),
                            Stroke::new(1.0, bd_col),
                            StrokeKind::Inside,
                        );
                    }

                    // 4. Label below frame (#0_400x530 .. #33_20x20)
                    if self.show_index {
                        let lbl_col = if is_sel {
                            ACCENT_TEXT
                        } else if pf.dirty {
                            AMBER
                        } else {
                            TEXT_MUTED
                        };
                        p.text(
                            pos2(b_rect.left(), b_rect.bottom() + 2.0),
                            Align2::LEFT_TOP,
                            &pf.label,
                            FontId::proportional(10.0),
                            lbl_col,
                        );
                    }
                }
                self.pending_scroll_to_cell = None;

                // Hit-test clicks & double-clicks on frames
                if licensed && (resp.clicked() || resp.double_clicked()) {
                    if let Some(pointer_pos) = resp.interact_pointer_pos() {
                        let dbl = resp.double_clicked();
                        for pf in &placed_frames {
                            let b_rect = pf.box_rect.translate(origin);
                            let hit_rect = Rect::from_min_max(
                                b_rect.min,
                                pos2(b_rect.right().max(b_rect.left() + 28.0), b_rect.bottom() + label_h),
                            );
                            if hit_rect.contains(pointer_pos) {
                                clicked_frame = Some((pf.sec_idx, pf.img_idx, pf.global_idx, dbl));
                                break;
                            }
                        }
                    }
                }
            });

        if let Some((s_idx, i_idx, g_idx, dbl)) = clicked_frame {
            self.active_sec = s_idx;
            self.active_img = i_idx;
            self.tex_cache = None;

            if dbl {
                self.view_mode = CanvasViewMode::SingleSheet;
                self.selected_cells.clear();
                self.selected_cells.insert(0);
                self.last_clicked_cell = Some(0);
            } else {
                let (shift, ctrl) = ui.input(|i| (i.modifiers.shift, i.modifiers.ctrl));
                if shift {
                    if let Some(anchor) = self.last_clicked_cell {
                        if !ctrl {
                            self.selected_cells.clear();
                        }
                        let lo = anchor.min(g_idx);
                        let hi = anchor.max(g_idx);
                        for idx in lo..=hi {
                            self.selected_cells.insert(idx);
                        }
                    } else {
                        self.selected_cells.clear();
                        self.selected_cells.insert(g_idx);
                        self.last_clicked_cell = Some(g_idx);
                    }
                } else if ctrl {
                    if self.selected_cells.contains(&g_idx) {
                        self.selected_cells.remove(&g_idx);
                    } else {
                        self.selected_cells.insert(g_idx);
                    }
                    self.last_clicked_cell = Some(g_idx);
                } else {
                    self.selected_cells.clear();
                    self.selected_cells.insert(g_idx);
                    self.last_clicked_cell = Some(g_idx);
                }
            }
        }

        self.draw_floating_canvas_hud(ui, canvas_avail, licensed, false);
    }

    fn draw_empty_canvas_placeholder(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        paths: &WorkspacePaths,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
        alert: &mut Option<AlertState>,
    ) {
        let r = ui.available_rect_before_wrap();
        let c = r.center();
        let animated = emblems::is_window_active(ui.ctx());

        // Subtle studio vertical slate gradient backdrop
        emblems::paint_vertical_gradient(
            ui.painter(),
            r,
            Color32::from_rgb(0x0D, 0x10, 0x17),
            BG_CANVAS,
        );

        let crest_center = pos2(c.x, c.y - 54.0);
        emblems::paint_ether_crest(ui, crest_center, 42.0, ACCENT, animated, false);

        let p = ui.painter();
        p.text(
            pos2(c.x, c.y + 8.0),
            Align2::CENTER_CENTER,
            "SPRITE STUDIO",
            crate::theme::font_bold(15.0),
            TEXT_PRIMARY,
        );
        p.text(
            pos2(c.x, c.y + 28.0),
            Align2::CENTER_CENTER,
            "Open an .spr, .dds, or .bmp asset to inspect pixels, channels, or 3D lit preview.",
            FontId::proportional(11.5),
            TEXT_MUTED,
        );

        // Quick-open actions centered cleanly below the Ether Crest
        let btn_row_w = 276.0;
        let btn_rect = Rect::from_center_size(pos2(c.x, c.y + 64.0), vec2(btn_row_w, 30.0));
        let mut picked_file: Option<PathBuf> = None;
        let mut picked_dir: Option<PathBuf> = None;
        ui.scope_builder(
            UiBuilder::new()
                .max_rect(btn_rect)
                .layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.spacing_mut().item_spacing.x = 10.0;
                ui.add_space(10.0);
                if studio_btn(
                    ui,
                    Some(StudioIcon::FileOpen),
                    "Open Sprite File",
                    ButtonVariant::Primary,
                    licensed,
                )
                .on_hover_text("Open an .spr, .dds, or .bmp file")
                .clicked()
                {
                    picked_file = FileDialog::new()
                        .set_title("Open Sprite File")
                        .set_directory(&paths.sprite_input_dir)
                        .add_filter(
                            "RF Sprite Assets",
                            &["spr", "SPR", "dds", "DDS", "bmp", "BMP"],
                        )
                        .pick_file();
                }
                if studio_btn(
                    ui,
                    Some(StudioIcon::FolderOpen),
                    "Browse Folder",
                    ButtonVariant::Secondary,
                    licensed,
                )
                .on_hover_text("Link a SpriteImage directory in the left browser")
                .clicked()
                {
                    let start = self
                        .linked_folder
                        .as_deref()
                        .unwrap_or(&paths.sprite_input_dir);
                    picked_dir = FileDialog::new()
                        .set_title("Select SpriteImage Folder")
                        .set_directory(start)
                        .pick_folder();
                }
            },
        );

        if let Some(p) = picked_file {
            self.open_file(&p, alert, toast);
        }
        if let Some(dir) = picked_dir {
            settings.set_last_sprite_dir_for(paths.version, dir.to_string_lossy().to_string());
            let _ = settings.save();
            self.scan_folder(dir);
            *toast = Some(format!("Loaded {} sprite files.", self.folder_files.len()));
        }
    }

    fn draw_single_canvas(&mut self, ui: &mut Ui, licensed: bool) {
        let Some((tex_id, tex_w, tex_h)) = self.ensure_gpu_texture(ui.ctx()) else {
            return;
        };

        let Some((wrf, hrf, rects)) = self.current_entry().map(|entry| {
            let layout = entry.effective_layout();
            let rects = layout.cell_rects(entry.width_rf, entry.height_rf, tex_w, tex_h);
            (entry.width_rf, entry.height_rf, rects)
        }) else {
            return;
        };

        let canvas_avail = ui.available_rect_before_wrap();
        if ui.rect_contains_pointer(canvas_avail) {
            let (ctrl, scroll_y) = ui.input(|i| (i.modifiers.ctrl, i.smooth_scroll_delta.y));
            if ctrl && scroll_y.abs() > 0.1 {
                self.fit_to_width = false;
                let factor = if scroll_y > 0.0 { 1.15 } else { 1.0 / 1.15 };
                self.zoom = (self.zoom * factor).clamp(0.25, 16.0);
            }
        }

        let scale = if self.fit_to_width {
            let sx = (canvas_avail.width() - 36.0) / (tex_w.max(1) as f32);
            let sy = (canvas_avail.height() - 72.0) / (tex_h.max(1) as f32);
            sx.min(sy).clamp(0.25, 16.0)
        } else {
            self.zoom.clamp(0.25, 16.0)
        };
        self.effective_scale = scale;

        let sprite_size = vec2(tex_w as f32 * scale, tex_h as f32 * scale);
        let pad_x = 16.0;
        let top_pad = 54.0;
        let bot_pad = 16.0;
        let alloc_size = vec2(
            (sprite_size.x + pad_x * 2.0).max(canvas_avail.width()),
            (sprite_size.y + top_pad + bot_pad).max(canvas_avail.height()),
        );
        let mut clicked_cell: Option<usize> = None;
        let hairline_w = emblems::hairline(ui.ctx());

        ScrollArea::both()
            .id_salt("sprite_canvas_scroll")
            .auto_shrink([false, false])
            .show(ui, |ui| {
                let (outer_rect, resp) = ui.allocate_exact_size(alloc_size, Sense::click());
                let sprite_min = pos2(
                    outer_rect.left() + ((outer_rect.width() - sprite_size.x) * 0.5).max(pad_x),
                    outer_rect.top()
                        + ((outer_rect.height() - top_pad - bot_pad - sprite_size.y) * 0.5)
                            .max(0.0)
                        + top_pad,
                );
                let canvas_rect = Rect::from_min_size(sprite_min, sprite_size);
                let vis = canvas_rect.intersect(ui.clip_rect());

                if vis.width() > 0.0 && vis.height() > 0.0 {
                    let p = ui.painter_at(vis);
                    paint_canvas_backdrop(&p, canvas_rect, vis, self.bg_mode, 16.0, CornerRadius::ZERO);

                    p.image(
                        tex_id,
                        canvas_rect,
                        Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
                        Color32::WHITE,
                    );

                    // Crisp hairline pixel grid overlay at >= 600% zoom
                    if self.show_pixel_grid && scale >= 6.0 {
                        let grid_col = match self.bg_mode {
                            CanvasBgMode::NeutralGray => {
                                Color32::from_rgba_unmultiplied(15, 20, 30, 58)
                            }
                            _ => Color32::from_rgba_unmultiplied(230, 238, 250, 34),
                        };
                        let stroke = Stroke::new(hairline_w, grid_col);
                        let x0 = ((vis.left() - canvas_rect.left()) / scale)
                            .floor()
                            .max(0.0) as u32;
                        let x1 = (((vis.right() - canvas_rect.left()) / scale).ceil().max(0.0)
                            as u32)
                            .min(tex_w);
                        let y0 = ((vis.top() - canvas_rect.top()) / scale)
                            .floor()
                            .max(0.0) as u32;
                        let y1 = (((vis.bottom() - canvas_rect.top()) / scale).ceil().max(0.0)
                            as u32)
                            .min(tex_h);

                        for gx in x0..=x1 {
                            let x = canvas_rect.left() + gx as f32 * scale;
                            p.line_segment([pos2(x, vis.top()), pos2(x, vis.bottom())], stroke);
                        }
                        for gy in y0..=y1 {
                            let y = canvas_rect.top() + gy as f32 * scale;
                            p.line_segment([pos2(vis.left(), y), pos2(vis.right(), y)], stroke);
                        }
                    }

                    p.rect_stroke(
                        canvas_rect,
                        CornerRadius::ZERO,
                        Stroke::new(hairline_w.max(1.0), BORDER_LIGHT),
                        StrokeKind::Inside,
                    );

                    if self.show_logical_bound && (wrf != tex_w || hrf != tex_h) {
                        let logical_rect = Rect::from_min_size(
                            canvas_rect.min,
                            vec2(wrf as f32 * scale, hrf as f32 * scale),
                        );
                        p.rect_stroke(
                            logical_rect,
                            CornerRadius::ZERO,
                            Stroke::new(
                                1.5,
                                Color32::from_rgba_unmultiplied(ACCENT.r(), ACCENT.g(), ACCENT.b(), 190),
                            ),
                            StrokeKind::Inside,
                        );
                    }

                    let show_grid_lines = rects.len() > 1;
                    let sel_fill = Color32::from_rgba_unmultiplied(
                        ACCENT.r(),
                        ACCENT.g(),
                        ACCENT.b(),
                        72,
                    );

                    for (idx, (cx, cy, cell_w, cell_h)) in rects.iter().enumerate() {
                        let cell_rect = Rect::from_min_size(
                            pos2(
                                canvas_rect.left() + *cx as f32 * scale,
                                canvas_rect.top() + *cy as f32 * scale,
                            ),
                            vec2(*cell_w as f32 * scale, *cell_h as f32 * scale),
                        );
                        if !cell_rect.intersects(vis) {
                            continue;
                        }
                        if show_grid_lines {
                            p.rect_stroke(
                                cell_rect,
                                CornerRadius::ZERO,
                                Stroke::new(
                                    hairline_w.max(0.75),
                                    Color32::from_rgba_unmultiplied(255, 255, 255, 24),
                                ),
                                StrokeKind::Inside,
                            );
                        }
                        if self.show_index {
                            let txt = format!("{} ", idx);
                            let font = FontId::monospace((10.0 * scale).clamp(8.0, 13.0));
                            p.text(
                                pos2(cell_rect.right() - 2.0, cell_rect.top() + 2.0),
                                Align2::RIGHT_TOP,
                                &txt,
                                font.clone(),
                                Color32::from_black_alpha(190),
                            );
                            p.text(
                                pos2(cell_rect.right() - 3.0, cell_rect.top() + 1.0),
                                Align2::RIGHT_TOP,
                                &txt,
                                font,
                                Color32::WHITE,
                            );
                        }
                        if self.selected_cells.contains(&idx) {
                            p.rect(
                                cell_rect,
                                CornerRadius::ZERO,
                                sel_fill,
                                Stroke::new(1.5, ACCENT),
                                StrokeKind::Inside,
                            );
                        }
                    }
                }

                if let Some(target_idx) = self.pending_scroll_to_cell.take() {
                    if let Some((cx, cy, cell_w, cell_h)) = rects.get(target_idx) {
                        let target_rect = Rect::from_min_size(
                            pos2(
                                canvas_rect.left() + *cx as f32 * scale,
                                canvas_rect.top() + *cy as f32 * scale,
                            ),
                            vec2(*cell_w as f32 * scale, *cell_h as f32 * scale),
                        );
                        ui.scroll_to_rect(target_rect, Some(Align::Center));
                    }
                }

                if licensed && resp.clicked() {
                    if let Some(pointer_pos) = resp.interact_pointer_pos() {
                        if canvas_rect.contains(pointer_pos) {
                            let lx = ((pointer_pos.x - canvas_rect.left()) / scale).max(0.0) as u32;
                            let ly = ((pointer_pos.y - canvas_rect.top()) / scale).max(0.0) as u32;
                            if let Some(idx) = rects.iter().position(|&(rx, ry, rw, rh)| {
                                lx >= rx && lx < rx + rw && ly >= ry && ly < ry + rh
                            }) {
                                clicked_cell = Some(idx);
                            }
                        }
                    }
                }
            });

        if let Some(idx) = clicked_cell {
            let (shift, ctrl) = ui.input(|i| (i.modifiers.shift, i.modifiers.ctrl));
            if shift {
                if let Some(anchor) = self.last_clicked_cell {
                    if !ctrl {
                        self.selected_cells.clear();
                    }
                    let lo = anchor.min(idx);
                    let hi = anchor.max(idx);
                    for i in lo..=hi {
                        self.selected_cells.insert(i);
                    }
                } else {
                    self.selected_cells.clear();
                    self.selected_cells.insert(idx);
                    self.last_clicked_cell = Some(idx);
                }
            } else if ctrl {
                if self.selected_cells.contains(&idx) {
                    self.selected_cells.remove(&idx);
                } else {
                    self.selected_cells.insert(idx);
                }
                self.last_clicked_cell = Some(idx);
            } else {
                self.selected_cells.clear();
                self.selected_cells.insert(idx);
                self.last_clicked_cell = Some(idx);
            }
        }

        self.draw_floating_canvas_hud(ui, canvas_avail, licensed, false);
    }

    /// Renders the interactive 3D Lit Preview Stage with floating controls & active sprite/cell upload.
    fn draw_3d_stage_canvas(&mut self, ui: &mut Ui, licensed: bool) {
        let canvas_avail = ui.available_rect_before_wrap();
        if canvas_avail.width() < 4.0 || canvas_avail.height() < 4.0 {
            return;
        }

        // Ensure egui fallback texture is up to date (also powers footer preview!)
        let fallback_base = self.ensure_gpu_texture(ui.ctx());
        let channel = self.channel_filter;
        let focus_cell = self.stage_3d_focus_cell;
        let show_bound = self.show_logical_bound;

        // Resolve which subrect (selected atlas icon cell, logical bound, or full sheet) to project onto the 3D card
        let selected_cell_idx = self
            .last_clicked_cell
            .or_else(|| self.selected_cells.iter().next().copied())
            .unwrap_or(0);

        let mut is_multi_cell_atlas = false;
        let mut stage_aspect = 1.0_f32;
        let mut fallback_uv = Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0));

        let active_sec = self.active_sec;
        let active_img = self.active_img;
        let tex_rev = self.tex_revision;
        let view_mode = self.view_mode;

        if let Some(entry) = self
            .doc
            .as_mut()
            .and_then(|d| d.sections.get_mut(active_sec))
            .and_then(|s| s.images.get_mut(active_img))
        {
            let aw = entry.actual_width.max(1);
            let ah = entry.actual_height.max(1);
            let wrf = entry.width_rf.max(1).min(aw);
            let hrf = entry.height_rf.max(1).min(ah);
            let rects = entry.cell_rects();
            is_multi_cell_atlas = rects.len() > 1;

            let (rx, ry, rw, rh, cell_tag) =
                if is_multi_cell_atlas && focus_cell && view_mode == CanvasViewMode::SingleSheet {
                    if let Some(&(cx, cy, cw, ch)) = rects.get(selected_cell_idx) {
                        (cx, cy, cw.max(1), ch.max(1), (selected_cell_idx as u64) + 1)
                    } else {
                        (0, 0, aw, ah, 0)
                    }
                } else if show_bound && (wrf != aw || hrf != ah) {
                    (0, 0, wrf, hrf, u64::MAX - 1)
                } else {
                    (0, 0, aw, ah, 0)
                };

            stage_aspect = (rw as f32 / rh as f32).clamp(0.25, 4.0);
            fallback_uv = Rect::from_min_max(
                pos2(rx as f32 / aw as f32, ry as f32 / ah as f32),
                pos2((rx + rw) as f32 / aw as f32, (ry + rh) as f32 / ah as f32),
            );

            // Compute a stable composite source key so GPU upload runs ONLY when pixels/selection/channel change
            let source_key = mix_u64(tex_rev)
                ^ mix_u64(((active_sec as u64) << 24) | (active_img as u64))
                ^ mix_u64((cell_tag << 8) | channel.code())
                ^ mix_u64(((rw as u64) << 16) | (rh as u64));

            if let Ok(rgba) = entry.ensure_decoded() {
                if rx == 0 && ry == 0 && rw == aw && rh == ah {
                    if channel == ChannelFilter::Rgba {
                        self.stage_3d.sync_texture(source_key, aw, ah, rgba);
                    } else {
                        let filtered = apply_channel_filter(rgba, channel);
                        self.stage_3d.sync_texture(source_key, aw, ah, &filtered);
                    }
                } else {
                    let sub = extract_subrect_rgba(rgba, aw, ah, rx, ry, rw, rh);
                    if channel == ChannelFilter::Rgba {
                        self.stage_3d.sync_texture(source_key, rw, rh, &sub);
                    } else {
                        let filtered = apply_channel_filter(&sub, channel);
                        self.stage_3d.sync_texture(source_key, rw, rh, &filtered);
                    }
                }
            }
        }

        let (sub_rgb, sub_checker) = self.bg_mode.stage_rgb_and_checker();
        self.stage_3d.set_card_backdrop(sub_rgb, sub_checker);

        let fallback_tex = fallback_base.map(|(tid, _, _)| (tid, fallback_uv));
        self.stage_3d
            .paint(ui, canvas_avail, stage_aspect, fallback_tex);

        // Floating 3D HUD overlay (top controls + metadata badge)
        self.draw_floating_canvas_hud(ui, canvas_avail, licensed, is_multi_cell_atlas);

        // Subtle bottom-center interaction hint pill
        let hint_text = if self.stage_3d.is_using_fallback() {
            "Drag to Orbit  ·  Scroll to Zoom  ·  Double-Click to Reset  ·  Software 3D"
        } else {
            "Drag to Orbit  ·  Scroll to Zoom  ·  Double-Click to Reset"
        };
        let hint_font = FontId::monospace(9.5);
        let hint_galley = ui
            .painter()
            .layout_no_wrap(hint_text.to_string(), hint_font, TEXT_MUTED);
        let pill_w = (hint_galley.size().x + 20.0).min(canvas_avail.width() - 24.0);
        let pill_rect = Rect::from_center_size(
            pos2(canvas_avail.center().x, canvas_avail.bottom() - 20.0),
            vec2(pill_w, 22.0),
        );
        emblems::paint_metallic_panel(
            ui.painter(),
            pill_rect,
            Color32::from_rgba_unmultiplied(0x16, 0x1B, 0x26, 215),
            Color32::from_rgba_unmultiplied(0x0E, 0x12, 0x1A, 225),
            BORDER,
            BEVEL_TOP,
            5.0,
        );
        ui.painter_at(pill_rect.shrink2(vec2(6.0, 0.0))).galley(
            pos2(
                pill_rect.center().x - hint_galley.size().x * 0.5,
                pill_rect.center().y - hint_galley.size().y * 0.5,
            ),
            hint_galley,
            TEXT_MUTED,
        );
    }

    /// Renders the sleek floating HUD bar over the canvas (both 2D Inspector and 3D Stage modes)
    /// plus the crisp tabular `JetBrains Mono` metadata pill.
    fn draw_floating_canvas_hud(
        &mut self,
        ui: &mut Ui,
        canvas_rect: Rect,
        licensed: bool,
        is_multi_cell_atlas: bool,
    ) {
        if canvas_rect.width() < 120.0 || canvas_rect.height() < 60.0 {
            return;
        }

        let is_3d = self.stage_mode == StageMode::Stage3D;
        let meta_text = self.format_metadata_badge(is_3d && is_multi_cell_atlas && self.stage_3d_focus_cell);
        let meta_font = FontId::monospace(10.0);
        let meta_galley = ui
            .painter()
            .layout_no_wrap(meta_text, meta_font, TEXT_SECONDARY);
        let meta_w = (meta_galley.size().x + 18.0).clamp(80.0, 320.0);

        // Compute left HUD bar width cleanly based on mode
        let hud_h = 32.0;
        let pad_margin = 10.0;
        let show_meta_top = canvas_rect.width() >= 760.0;
        let max_hud_w = if show_meta_top {
            (canvas_rect.width() - meta_w - pad_margin * 3.0).max(240.0)
        } else {
            (canvas_rect.width() - pad_margin * 2.0).max(200.0)
        };
        let desired_hud_w: f32 = if is_3d {
            if is_multi_cell_atlas && self.view_mode == CanvasViewMode::SingleSheet {
                572.0
            } else {
                492.0
            }
        } else {
            612.0
        };
        let hud_w = desired_hud_w.min(max_hud_w);
        let hud_rect = Rect::from_min_size(
            pos2(canvas_rect.left() + pad_margin, canvas_rect.top() + pad_margin),
            vec2(hud_w, hud_h),
        );

        emblems::paint_metallic_panel(
            ui.painter(),
            hud_rect,
            Color32::from_rgba_unmultiplied(0x16, 0x1B, 0x25, 240),
            Color32::from_rgba_unmultiplied(0x0E, 0x12, 0x19, 246),
            BORDER_LIGHT,
            BEVEL_TOP,
            6.0,
        );

        let inner_hud = hud_rect.shrink2(vec2(6.0, 4.0));
        ui.scope_builder(
            UiBuilder::new()
                .max_rect(inner_hud)
                .layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.spacing_mut().item_spacing.x = 5.0;

                // 1. 2D | 3D Stage segmented toggle
                let mode_items = [
                    SegItem {
                        icon: None,
                        label: "2D",
                        tooltip: "Pixel-perfect 2D sprite & atlas inspector",
                    },
                    SegItem {
                        icon: None,
                        label: "3D Stage",
                        tooltip: "Interactive 3D lit inspection card (drag to orbit, scroll to zoom)",
                    },
                ];
                if let Some(chosen) = draw_segmented_group(
                    ui,
                    "sprite_stage_mode_seg",
                    &mode_items,
                    if is_3d { 1 } else { 0 },
                    licensed,
                ) {
                    self.stage_mode = if chosen == 1 {
                        StageMode::Stage3D
                    } else {
                        StageMode::Inspector2D
                    };
                }

                toolbar_divider(ui, 16.0);

                if !is_3d {
                    // 2. Zoom controls (25%..1600%, Fit, 1:1)
                    let cur_scale = if self.fit_to_width {
                        self.effective_scale
                    } else {
                        self.zoom
                    };
                    if draw_hud_pill_btn(ui, "-", "Zoom out", false, licensed, 20.0) {
                        self.fit_to_width = false;
                        self.zoom = step_zoom_down(cur_scale);
                    }
                    let pct_str = format!("{}%", (cur_scale * 100.0).round() as i32);
                    let pct_rect_w = 40.0;
                    let (pr, _) = ui.allocate_exact_size(vec2(pct_rect_w, 22.0), Sense::hover());
                    ui.painter().text(
                        pr.center(),
                        Align2::CENTER_CENTER,
                        pct_str,
                        FontId::monospace(10.0),
                        ACCENT_TEXT,
                    );
                    if draw_hud_pill_btn(ui, "+", "Zoom in", false, licensed, 20.0) {
                        self.fit_to_width = false;
                        self.zoom = step_zoom_up(cur_scale);
                    }
                    let is_1to1 = !self.fit_to_width && (self.zoom - 1.0).abs() < 0.01;
                    if draw_hud_pill_btn(ui, "1:1", "Actual pixels (100%)", is_1to1, licensed, 28.0) {
                        self.fit_to_width = false;
                        self.zoom = 1.0;
                    }
                    if draw_hud_pill_btn(ui, "Fit", "Fit sprite to viewport", self.fit_to_width, licensed, 28.0) {
                        self.fit_to_width = !self.fit_to_width;
                    }

                    toolbar_divider(ui, 16.0);

                    // 3. Pixel Grid toggle (>= 600% zoom)
                    let grid_tip = if self.effective_scale >= 6.0 {
                        "Toggle pixel grid overlay (active)"
                    } else {
                        "Pixel grid overlay (appears automatically at >= 600% zoom)"
                    };
                    if draw_hud_pill_btn(ui, "Grid", grid_tip, self.show_pixel_grid, licensed, 36.0) {
                        self.show_pixel_grid = !self.show_pixel_grid;
                    }

                    toolbar_divider(ui, 16.0);
                } else {
                    // 3D Stage interactive controls
                    if draw_hud_pill_btn(
                        ui,
                        "Turntable",
                        "Toggle calm turntable auto-spin (pauses while dragging)",
                        self.stage_3d.turntable,
                        licensed,
                        66.0,
                    ) {
                        self.stage_3d.turntable = !self.stage_3d.turntable;
                    }
                    if draw_hud_pill_btn(
                        ui,
                        "Reset",
                        "Smoothly reset camera to default three-quarter angle (or double-click)",
                        false,
                        licensed,
                        44.0,
                    ) {
                        self.stage_3d.reset_view();
                    }
                    if is_multi_cell_atlas && self.view_mode == CanvasViewMode::SingleSheet {
                        let cell_lbl = if self.stage_3d_focus_cell { "Cell" } else { "Sheet" };
                        let tip = if self.stage_3d_focus_cell {
                            "Inspecting selected atlas cell — click to view full atlas sheet"
                        } else {
                            "Inspecting full atlas sheet — click to focus selected icon cell"
                        };
                        if draw_hud_pill_btn(
                            ui,
                            cell_lbl,
                            tip,
                            self.stage_3d_focus_cell,
                            licensed,
                            46.0,
                        ) {
                            self.stage_3d_focus_cell = !self.stage_3d_focus_cell;
                        }
                    }

                    toolbar_divider(ui, 16.0);
                }

                // 4. Calibrated Backdrop Switcher (Dark Slate / Neutral Gray / Obsidian / Checker)
                if let Some(new_bg) = draw_backdrop_swatches(ui, self.bg_mode, licensed) {
                    self.bg_mode = new_bg;
                }

                toolbar_divider(ui, 16.0);

                // 5. Channel Inspection Switcher (RGB | R | G | B | A)
                if let Some(new_ch) = draw_channel_switcher(ui, self.channel_filter, licensed) {
                    self.channel_filter = new_ch;
                }
            },
        );

        // Tabular JetBrains Mono metadata badge (top-right when wide, bottom-right when narrow)
        let meta_rect = if show_meta_top {
            Rect::from_min_size(
                pos2(
                    canvas_rect.right() - meta_w - pad_margin,
                    canvas_rect.top() + pad_margin + 3.0,
                ),
                vec2(meta_w, 26.0),
            )
        } else {
            Rect::from_min_size(
                pos2(
                    canvas_rect.right() - meta_w - pad_margin,
                    canvas_rect.bottom() - 26.0 - pad_margin,
                ),
                vec2(meta_w, 26.0),
            )
        };
        emblems::paint_metallic_panel(
            ui.painter(),
            meta_rect,
            Color32::from_rgba_unmultiplied(0x18, 0x1E, 0x2B, 232),
            Color32::from_rgba_unmultiplied(0x10, 0x14, 0x1D, 240),
            BORDER,
            BEVEL_TOP,
            5.0,
        );
        ui.painter_at(meta_rect.shrink2(vec2(6.0, 0.0))).galley(
            pos2(
                meta_rect.center().x - meta_galley.size().x * 0.5,
                meta_rect.center().y - meta_galley.size().y * 0.5,
            ),
            meta_galley,
            TEXT_SECONDARY,
        );
    }

    fn format_metadata_badge(&self, focus_cell_3d: bool) -> String {
        let Some(doc) = &self.doc else {
            return String::new();
        };
        let Some(entry) = self.current_entry() else {
            return String::new();
        };

        let dim_part = if focus_cell_3d && self.view_mode == CanvasViewMode::SingleSheet {
            let rects = entry.cell_rects();
            let idx = self
                .last_clicked_cell
                .or_else(|| self.selected_cells.iter().next().copied())
                .unwrap_or(0);
            if let Some(&(_, _, cw, ch)) = rects.get(idx) {
                format!("#{idx} {cw}x{ch}")
            } else {
                format!("{}x{}", entry.actual_width, entry.actual_height)
            }
        } else if entry.width_rf != entry.actual_width || entry.height_rf != entry.actual_height {
            format!(
                "{}x{} ({}x{})",
                entry.width_rf, entry.height_rf, entry.actual_width, entry.actual_height
            )
        } else {
            format!("{}x{}", entry.actual_width, entry.actual_height)
        };

        let fmt = entry.format.short_label();
        let meta_tail = match &doc.kind {
            ContainerKind::StandaloneDds { header, .. } => {
                let flags = u32::from_le_bytes([header[8], header[9], header[10], header[11]]);
                let mips =
                    u32::from_le_bytes([header[28], header[29], header[30], header[31]]).max(1);
                format!("MIP {mips} · 0x{flags:X}")
            }
            ContainerKind::Spr { .. } => {
                format!("S{}.#{} · SPR", self.active_sec, self.active_img)
            }
            ContainerKind::StandaloneBmp => "BMP · MIP 1".to_string(),
        };

        if self.channel_filter != ChannelFilter::Rgba {
            format!("{dim_part} · {fmt} · {meta_tail} · {}", self.channel_filter.label())
        } else {
            format!("{dim_part} · {fmt} · {meta_tail}")
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn draw_footer(
        &mut self,
        ui: &mut Ui,
        licensed: bool,
        paths: &WorkspacePaths,
        settings: &mut AppSettings,
        toast: &mut Option<String>,
        alert: &mut Option<AlertState>,
        dxt1_modal: &mut Option<Dxt1ConfirmModal>,
    ) {
        let entry_snapshot = self.current_entry().map(|e| {
            (
                e.format,
                e.width_rf,
                e.height_rf,
                e.actual_width,
                e.actual_height,
                e.effective_layout(),
                e.cell_rects(),
                e.dirty,
            )
        });
        let doc_name = self
            .doc
            .as_ref()
            .and_then(|d| d.path.file_name())
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "No file loaded".into());

        let rect = ui.max_rect();
        let cy = rect.center().y;

        // 1. Left Zone 1: 100x100 Preview Card with 1px BEVEL_TOP
        let preview_box_rect = Rect::from_min_size(pos2(rect.left(), cy - 50.0), vec2(100.0, 100.0));
        ui.painter().rect(
            preview_box_rect,
            CornerRadius::same(6),
            BG_CARD,
            Stroke::new(1.0, BORDER),
            StrokeKind::Inside,
        );
        ui.painter().line_segment(
            [
                pos2(preview_box_rect.left() + 5.0, preview_box_rect.top() + 1.0),
                pos2(preview_box_rect.right() - 5.0, preview_box_rect.top() + 1.0),
            ],
            Stroke::new(1.0, BEVEL_TOP),
        );
        let prev_rect = preview_box_rect.shrink(9.0);
        let prev_painter = ui.painter_at(prev_rect);
        paint_canvas_backdrop(
            &prev_painter,
            prev_rect,
            prev_rect,
            self.bg_mode,
            10.0,
            CornerRadius::same(4),
        );
        prev_painter.rect_stroke(
            prev_rect,
            CornerRadius::same(4),
            Stroke::new(1.0, BORDER),
            StrokeKind::Inside,
        );

        // Resolve preview texture + UV for either ContactSheet or SingleSheet mode
        let preview_quad: Option<(egui::TextureId, u32, u32, Rect)> = match self.view_mode {
            CanvasViewMode::ContactSheet => {
                let g_idx = self
                    .last_clicked_cell
                    .or_else(|| self.selected_cells.iter().next().copied())
                    .unwrap_or(0);
                self.sheet_cache
                    .as_ref()
                    .and_then(|c| c.frames.get(g_idx))
                    .map(|ft| {
                        let cw = ft.width_rf.max(1).min(ft.actual_width.max(1));
                        let ch = ft.height_rf.max(1).min(ft.actual_height.max(1));
                        let uv = Rect::from_min_max(
                            pos2(0.0, 0.0),
                            pos2(
                                cw as f32 / ft.actual_width.max(1) as f32,
                                ch as f32 / ft.actual_height.max(1) as f32,
                            ),
                        );
                        (ft.handle.id(), cw, ch, uv)
                    })
            }
            CanvasViewMode::SingleSheet => {
                let tex_id = self.tex_cache.as_ref().map(|c| c.handle.id());
                if let (Some(tid), Some((_, _, _, aw, ah, _, ref rects, _))) = (tex_id, &entry_snapshot) {
                    let preview_idx = self
                        .last_clicked_cell
                        .or_else(|| self.selected_cells.iter().next().copied())
                        .unwrap_or(0);
                    rects.get(preview_idx).map(|&(cx, cy_cell, cw, ch)| {
                        let uv = Rect::from_min_max(
                            Pos2::new(cx as f32 / *aw as f32, cy_cell as f32 / *ah as f32),
                            Pos2::new((cx + cw) as f32 / *aw as f32, (cy_cell + ch) as f32 / *ah as f32),
                        );
                        (tid, cw, ch, uv)
                    })
                } else {
                    None
                }
            }
        };

        if let Some((tex_id, cw, ch, uv)) = preview_quad {
            let aspect = cw as f32 / (ch as f32).max(1.0);
            let draw_size = if aspect >= 1.0 {
                vec2(78.0, (78.0 / aspect).max(4.0))
            } else {
                vec2((78.0 * aspect).max(4.0), 78.0)
            };
            let fit_rect = Rect::from_center_size(prev_rect.center(), draw_size);
            prev_painter.image(tex_id, fit_rect, uv, Color32::WHITE);
        } else {
            paint_icon(
                &prev_painter,
                prev_rect.center(),
                22.0,
                StudioIcon::SpriteGrid,
                TEXT_DIM,
            );
        }

        // 2. Left Zone 2: Selection Contextual Actions (Replace & Export Selected Icon)
        let ctx_rect = Rect::from_min_size(pos2(rect.left() + 114.0, cy - 32.0), vec2(28.0, 64.0));
        ui.scope_builder(
            UiBuilder::new()
                .max_rect(ctx_rect)
                .layout(Layout::top_down(Align::Min)),
            |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                let has_sel = !self.selected_cells.is_empty() && entry_snapshot.is_some();
                if tool_icon_btn(ui, ToolBtnKind::Replace, "Replace Selected Image(s)", 28.0, false, licensed && has_sel).clicked() {
                    if let Some(files) = FileDialog::new()
                        .set_title("Select Replacement PNG Image(s)")
                        .add_filter("PNG Images", &["png", "PNG"])
                        .pick_files()
                    {
                        let mut sorted_files = files;
                        sorted_files.sort();
                        let is_dxt1 = entry_snapshot
                            .as_ref()
                            .map(|(fmt, ..)| fmt.is_dxt1())
                            .unwrap_or(false);
                        if is_dxt1 && !settings.skip_dxt1_warning {
                            *dxt1_modal = Some(Dxt1ConfirmModal {
                                dont_show_again: false,
                                pending_paths: sorted_files,
                            });
                        } else {
                            self.apply_replace_paths(&sorted_files, alert, toast);
                        }
                    }
                }
                if tool_icon_btn(ui, ToolBtnKind::ExportIcon, "Export Selected Icon(s) (.png)", 28.0, false, licensed && has_sel).clicked() {
                    self.export_selected_cells(paths, settings, alert, toast);
                }
            },
        );

        // 3. Vertical Divider 1
        let div_x = rect.left() + 156.0;
        ui.painter().line_segment(
            [pos2(div_x, cy - 40.0), pos2(div_x, cy + 40.0)],
            Stroke::new(1.0, BORDER),
        );

        // 4. Left Zone 3: Global File Operations
        let file_ops_rect = Rect::from_min_size(pos2(rect.left() + 170.0, cy - 23.0), vec2(214.0, 48.0));
        ui.scope_builder(
            UiBuilder::new()
                .max_rect(file_ops_rect)
                .layout(Layout::top_down(Align::Min)),
            |ui| {
                ui.spacing_mut().item_spacing.y = 5.0;
                ui.label(RichText::new("FILE ACTIONS").color(TEXT_MUTED).size(8.5).strong());
                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = 6.0;
                    if tool_icon_btn(ui, ToolBtnKind::Open, "Open SPR / DDS / BMP", 28.0, false, licensed).clicked() {
                        if let Some(p) = FileDialog::new()
                            .set_title("Open Sprite File")
                            .set_directory(&paths.sprite_input_dir)
                            .add_filter("RF Sprite Assets", &["spr", "SPR", "dds", "DDS", "bmp", "BMP"])
                            .pick_file()
                        {
                            self.open_file(&p, alert, toast);
                        }
                    }
                    if tool_icon_btn(ui, ToolBtnKind::SaveAs, "Save As (SPR / DDS / BMP)", 28.0, false, licensed && self.doc.is_some()).clicked() {
                        self.save_document_as(paths, settings, alert, toast);
                    }
                    let export_tip = if self.view_mode == CanvasViewMode::ContactSheet && self.total_doc_frames() > 1 {
                        "Export Composite Contact Sheet (.png)"
                    } else {
                        "Export Active Sheet (.png)"
                    };
                    if tool_icon_btn(ui, ToolBtnKind::ExportPng, export_tip, 28.0, false, licensed && entry_snapshot.is_some()).clicked() {
                        self.export_active_sheet_png(paths, settings, alert, toast);
                    }
                    let total_frames = self.total_doc_frames();
                    let can_batch = licensed && self.doc.is_some();
                    let batch_resp = draw_footer_batch_btn(
                        ui,
                        StudioIcon::Layers,
                        "Batch All",
                        "Batch export all sheets or split cells to PNG",
                        can_batch,
                    );
                    if can_batch {
                        let mut choice: Option<bool> = None;
                        let _ = egui::Popup::menu(&batch_resp).gap(4.0).show(|ui| {
                            if ui
                                .button(format!("Export All Sheets ({} PNGs)", total_frames))
                                .clicked()
                            {
                                choice = Some(false);
                                ui.close();
                            }
                            if ui.button("Export All Cells (Split Grid)").clicked() {
                                choice = Some(true);
                                ui.close();
                            }
                        });
                        if let Some(split) = choice {
                            self.batch_export_all(paths, settings, alert, toast, split);
                        }
                    }
                });
            },
        );

        // 5. Right Zone 1 (Far Right): Info Card (226x84) with 1px BEVEL_TOP
        let info_w = 226.0;
        let info_rect = Rect::from_min_size(pos2(rect.right() - info_w, cy - 42.0), vec2(info_w, 84.0));
        ui.painter().rect(
            info_rect,
            CornerRadius::same(6),
            BG_CARD,
            Stroke::new(1.0, BORDER),
            StrokeKind::Inside,
        );
        ui.painter().line_segment(
            [
                pos2(info_rect.left() + 5.0, info_rect.top() + 1.0),
                pos2(info_rect.right() - 5.0, info_rect.top() + 1.0),
            ],
            Stroke::new(1.0, BEVEL_TOP),
        );
        let doc_dirty = self.doc.as_ref().map(|d| d.has_dirty()).unwrap_or(false);
        if self.doc.is_some() {
            let status_bar_rect = Rect::from_min_size(
                pos2(info_rect.left() + 3.0, info_rect.top() + 10.0),
                vec2(2.0, info_rect.height() - 20.0),
            );
            ui.painter().rect_filled(
                status_bar_rect,
                CornerRadius::same(1),
                if doc_dirty { AMBER } else { ACCENT },
            );
        }
        let info_inner = info_rect.shrink2(vec2(11.0, 8.0));
        let ip = ui.painter_at(info_inner);
        let dirty_s = if doc_dirty { " *" } else { "" };
        let total_frames = self.total_doc_frames();
        let num_secs = self.doc.as_ref().map(|d| d.sections.len()).unwrap_or(0);
        let header_line = if total_frames > 1 {
            format!("{}{} ({} grp, {} frm)", doc_name, dirty_s, num_secs, total_frames)
        } else {
            format!("{}{}", doc_name, dirty_s)
        };
        ip.text(
            pos2(info_inner.left(), info_inner.top() + 11.0),
            Align2::LEFT_CENTER,
            header_line,
            FontId::proportional(11.0),
            if self.doc.is_some() { ACCENT_TEXT } else { TEXT_MUTED },
        );
        if let Some((fmt, wrf, hrf, aw, ah, layout, ref rects, _)) = entry_snapshot {
            let sel_line = match self.view_mode {
                CanvasViewMode::ContactSheet => {
                    if self.selected_cells.len() <= 1 {
                        let g_idx = self.last_clicked_cell.unwrap_or(0);
                        format!(
                            "Frame #{} (S{}.#{}) | {}",
                            g_idx,
                            self.active_sec,
                            self.active_img,
                            fmt.short_label()
                        )
                    } else {
                        let last = self.last_clicked_cell.unwrap_or(0);
                        format!(
                            "{} frames (last #{}) | {}",
                            self.selected_cells.len(),
                            last,
                            fmt.short_label()
                        )
                    }
                }
                CanvasViewMode::SingleSheet => {
                    let (cols, _, _, _) = layout.dimensions(wrf, hrf, aw, ah);
                    if self.selected_cells.is_empty() {
                        format!(
                            "S{}.#{} | {} | {} cells",
                            self.active_sec,
                            self.active_img,
                            fmt.short_label(),
                            rects.len()
                        )
                    } else if self.selected_cells.len() == 1 {
                        let idx = self.selected_cells.iter().next().copied().unwrap_or(0);
                        let r = idx as u32 / cols.max(1);
                        let c = idx as u32 % cols.max(1);
                        format!("Icon #{}: ({}, {}) | {}", idx, c, r, fmt.short_label())
                    } else {
                        let last = self.last_clicked_cell.unwrap_or(0);
                        format!(
                            "{} selected (last #{}) | {}",
                            self.selected_cells.len(),
                            last,
                            fmt.short_label()
                        )
                    }
                }
            };
            ip.text(
                pos2(info_inner.left(), info_inner.top() + 34.0),
                Align2::LEFT_CENTER,
                format!("Size: {}x{}  (Tex: {}x{})", wrf, hrf, aw, ah),
                FontId::proportional(10.0),
                TEXT_MUTED,
            );
            ip.text(
                pos2(info_inner.left(), info_inner.top() + 55.0),
                Align2::LEFT_CENTER,
                sel_line,
                FontId::proportional(10.0),
                TEXT_PRIMARY,
            );
        } else {
            ip.text(
                pos2(info_inner.left(), info_inner.top() + 36.0),
                Align2::LEFT_CENTER,
                "Open an SPR, DDS, or BMP file.",
                FontId::proportional(10.0),
                TEXT_DIM,
            );
        }

        // 6. Right Zone 2 (To the left of Info Card): View & Zoom Controls
        let zoom_w = 174.0;
        let zoom_rect = Rect::from_min_size(
            pos2((info_rect.left() - 14.0 - zoom_w).max(file_ops_rect.right() + 8.0), cy - 29.0),
            vec2(zoom_w, 58.0),
        );
        if zoom_rect.right() <= info_rect.left() - 4.0 {
            let row1_rect = Rect::from_min_size(pos2(zoom_rect.right() - 102.0, zoom_rect.top()), vec2(102.0, 24.0));
            ui.scope_builder(
                UiBuilder::new()
                    .max_rect(row1_rect)
                    .layout(Layout::left_to_right(Align::Center)),
                |ui| {
                    ui.spacing_mut().item_spacing.x = 6.0;
                    if tool_icon_btn(ui, ToolBtnKind::ShowIndex, "Show Frame / Icon Index", 24.0, self.show_index, licensed).clicked() {
                        self.show_index = !self.show_index;
                    }
                    toolbar_divider(ui, 14.0);
                    let is_orig = !self.fit_to_width && (self.zoom - 1.0).abs() < 0.01;
                    if tool_icon_btn(ui, ToolBtnKind::Original, "Original Size (1:1)", 24.0, is_orig, licensed).clicked() {
                        self.fit_to_width = false;
                        self.zoom = 1.0;
                    }
                    if tool_icon_btn(ui, ToolBtnKind::Fit, "Fit Width", 24.0, self.fit_to_width, licensed).clicked() {
                        self.fit_to_width = true;
                    }
                },
            );

            let row2_rect = Rect::from_min_size(pos2(zoom_rect.left(), zoom_rect.top() + 32.0), vec2(zoom_w, 24.0));
            ui.scope_builder(
                UiBuilder::new()
                    .max_rect(row2_rect)
                    .layout(Layout::left_to_right(Align::Center)),
                |ui| {
                    ui.spacing_mut().item_spacing.x = 6.0;
                    ui.spacing_mut().slider_width = 96.0;
                    let (mag_r, _) = ui.allocate_exact_size(vec2(14.0, 14.0), Sense::hover());
                    paint_icon(
                        ui.painter(),
                        mag_r.center(),
                        13.0,
                        StudioIcon::Search,
                        TEXT_MUTED,
                    );

                    let mut pct = ((if self.fit_to_width {
                        self.effective_scale
                    } else {
                        self.zoom
                    }) * 100.0)
                        .round()
                        .clamp(25.0, 1600.0) as i32;
                    if ui
                        .add_enabled(licensed, Slider::new(&mut pct, 25..=1600).show_value(false))
                        .changed()
                    {
                        self.fit_to_width = false;
                        self.zoom = pct as f32 / 100.0;
                    }
                    ui.label(
                        RichText::new(format!("{}%", pct))
                            .font(FontId::monospace(10.5))
                            .color(ACCENT_TEXT)
                            .strong(),
                    );
                },
            );
        }
    }

    pub fn apply_replace_paths(
        &mut self,
        filepaths: &[PathBuf],
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        if filepaths.is_empty() || self.selected_cells.is_empty() {
            return;
        }
        let selected: Vec<usize> = self.selected_cells.iter().copied().collect();

        if self.view_mode == CanvasViewMode::ContactSheet {
            let mut replaced = 0usize;
            for (i, &g_idx) in selected.iter().enumerate() {
                let fp = if filepaths.len() == 1 {
                    &filepaths[0]
                } else if i < filepaths.len() {
                    &filepaths[i]
                } else {
                    break;
                };
                let Some((s_idx, i_idx)) = self.global_to_sec_img(g_idx) else {
                    continue;
                };
                let Some(doc) = self.doc.as_mut() else { break };
                let Some(entry) = doc.sections.get_mut(s_idx).and_then(|s| s.images.get_mut(i_idx)) else {
                    continue;
                };
                let rw = entry.width_rf.max(1).min(entry.actual_width.max(1));
                let rh = entry.height_rf.max(1).min(entry.actual_height.max(1));
                match import_png_resized(fp, rw, rh) {
                    Ok(rgba) => {
                        if let Err(e) = patch_subrect_rgba(entry, 0, 0, rw, rh, &rgba) {
                            *alert = Some(AlertState {
                                title: "Replace Failed".into(),
                                message: e.to_string(),
                                kind: AlertKind::Error,
                            });
                            return;
                        }
                        replaced += 1;
                    }
                    Err(e) => {
                        *alert = Some(AlertState {
                            title: "Load PNG Failed".into(),
                            message: format!("{}: {}", fp.display(), e),
                            kind: AlertKind::Error,
                        });
                        return;
                    }
                }
            }
            if replaced > 0 {
                self.tex_cache = None;
                self.sheet_cache = None;
                self.tex_revision += 1;
                *toast = Some(format!("Replaced {} frame(s) losslessly in memory.", replaced));
            }
            return;
        }

        let Some(entry) = self.current_entry_mut() else { return };
        let rects = entry.cell_rects();

        let mut replaced = 0usize;
        if filepaths.len() == 1 {
            let fp = &filepaths[0];
            for &cell_idx in &selected {
                let Some(&(rx, ry, rw, rh)) = rects.get(cell_idx) else { continue };
                match import_png_resized(fp, rw, rh) {
                    Ok(rgba) => {
                        if let Err(e) = patch_subrect_rgba(entry, rx, ry, rw, rh, &rgba) {
                            *alert = Some(AlertState {
                                title: "Replace Failed".into(),
                                message: e.to_string(),
                                kind: AlertKind::Error,
                            });
                            return;
                        }
                        replaced += 1;
                    }
                    Err(e) => {
                        *alert = Some(AlertState {
                            title: "Load PNG Failed".into(),
                            message: format!("{}: {}", fp.display(), e),
                            kind: AlertKind::Error,
                        });
                        return;
                    }
                }
            }
        } else {
            for (i, &cell_idx) in selected.iter().enumerate() {
                if i >= filepaths.len() {
                    break;
                }
                let Some(&(rx, ry, rw, rh)) = rects.get(cell_idx) else { continue };
                if let Ok(rgba) = import_png_resized(&filepaths[i], rw, rh) {
                    if patch_subrect_rgba(entry, rx, ry, rw, rh, &rgba).is_ok() {
                        replaced += 1;
                    }
                }
            }
        }

        if replaced > 0 {
            self.sheet_cache = None;
            self.tex_revision += 1;
            *toast = Some(format!("Replaced {} cell(s) losslessly in memory.", replaced));
        }
    }

    fn copy_to_extra_locales(
        &self,
        saved_path: &Path,
        paths: &WorkspacePaths,
        settings: &AppSettings,
        all_locales: bool,
    ) {
        let Some(fname) = saved_path.file_name() else { return };
        let slice = if all_locales {
            &settings.selected_locales[..]
        } else if settings.selected_locales.len() > 1 {
            &settings.selected_locales[1..]
        } else {
            &[]
        };

        for loc in slice {
            let dir = paths.sprite_output_dir.join(loc);
            let _ = fs::create_dir_all(&dir);
            let dst = dir.join(fname);
            if dst != saved_path {
                let _ = fs::copy(saved_path, dst);
            }
        }
    }

    fn export_selected_cells(
        &mut self,
        paths: &WorkspacePaths,
        settings: &AppSettings,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        let base_loc = settings
            .selected_locales
            .first()
            .map(|s| s.as_str())
            .unwrap_or("en-ph");
        let target_dir = paths.sprite_output_dir.join(base_loc);
        let _ = fs::create_dir_all(&target_dir);

        let spr_stem = self
            .doc
            .as_ref()
            .and_then(|d| d.path.file_stem())
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "icon_sheet".into());
        let selected: Vec<usize> = self.selected_cells.iter().copied().collect();

        if self.view_mode == CanvasViewMode::ContactSheet {
            if selected.len() == 1 {
                let g_idx = selected[0];
                let Some((s_idx, i_idx)) = self.global_to_sec_img(g_idx) else { return };
                let Some(entry) = self
                    .doc
                    .as_mut()
                    .and_then(|d| d.sections.get_mut(s_idx))
                    .and_then(|s| s.images.get_mut(i_idx))
                else {
                    return;
                };
                let tex_w = entry.actual_width;
                let rw = entry.width_rf.max(1).min(entry.actual_width.max(1));
                let rh = entry.height_rf.max(1).min(entry.actual_height.max(1));
                let Ok(rgba) = entry.ensure_decoded().map(|b| b.to_vec()) else { return };
                let default_name = format!("{}_#{}_{}x{}.png", spr_stem, g_idx, rw, rh);
                if let Some(out_path) = FileDialog::new()
                    .set_title("Export Selected Frame")
                    .set_directory(&target_dir)
                    .set_file_name(&default_name)
                    .add_filter("PNG Image", &["png"])
                    .save_file()
                {
                    match export_png(&out_path, tex_w, &rgba, (0, 0, rw, rh)) {
                        Ok(()) => {
                            self.copy_to_extra_locales(&out_path, paths, settings, false);
                            *alert = Some(AlertState {
                                title: "Success".into(),
                                message: format!("Saved:\n{}", out_path.display()),
                                kind: AlertKind::Success,
                            });
                        }
                        Err(e) => {
                            *alert = Some(AlertState {
                                title: "Export Failed".into(),
                                message: e.to_string(),
                                kind: AlertKind::Error,
                            });
                        }
                    }
                }
            } else if let Some(dir) = FileDialog::new()
                .set_title("Select Directory to Export Selected Frames")
                .set_directory(&target_dir)
                .pick_folder()
            {
                let mut count = 0usize;
                for &g_idx in &selected {
                    let Some((s_idx, i_idx)) = self.global_to_sec_img(g_idx) else { continue };
                    let Some(entry) = self
                        .doc
                        .as_mut()
                        .and_then(|d| d.sections.get_mut(s_idx))
                        .and_then(|s| s.images.get_mut(i_idx))
                    else {
                        continue;
                    };
                    let tex_w = entry.actual_width;
                    let rw = entry.width_rf.max(1).min(entry.actual_width.max(1));
                    let rh = entry.height_rf.max(1).min(entry.actual_height.max(1));
                    let Ok(rgba) = entry.ensure_decoded().map(|b| b.to_vec()) else { continue };
                    let out_path = dir.join(format!("{}_#{}_{}x{}.png", spr_stem, g_idx, rw, rh));
                    if export_png(&out_path, tex_w, &rgba, (0, 0, rw, rh)).is_ok() {
                        self.copy_to_extra_locales(&out_path, paths, settings, true);
                        count += 1;
                    }
                }
                *toast = Some(format!("Batch exported {} frame(s).", count));
            }
            return;
        }

        let sec_idx = self.active_sec;
        let img_idx = self.active_img;
        let Some(entry) = self.current_entry_mut() else { return };
        let tex_w = entry.actual_width;
        let rects = entry.cell_rects();
        let Ok(rgba) = entry.ensure_decoded().map(|b| b.to_vec()) else { return };

        if selected.len() == 1 {
            let cell_idx = selected[0];
            let Some(&rect) = rects.get(cell_idx) else { return };
            let default_name = format!("{}_s{}_m{}_idx_{}.png", spr_stem, sec_idx, img_idx, cell_idx);
            if let Some(out_path) = FileDialog::new()
                .set_title("Export Selected Icon")
                .set_directory(&target_dir)
                .set_file_name(&default_name)
                .add_filter("PNG Image", &["png"])
                .save_file()
            {
                match export_png(&out_path, tex_w, &rgba, rect) {
                    Ok(()) => {
                        self.copy_to_extra_locales(&out_path, paths, settings, false);
                        *alert = Some(AlertState {
                            title: "Success".into(),
                            message: format!("Saved:\n{}", out_path.display()),
                            kind: AlertKind::Success,
                        });
                    }
                    Err(e) => {
                        *alert = Some(AlertState {
                            title: "Export Failed".into(),
                            message: e.to_string(),
                            kind: AlertKind::Error,
                        });
                    }
                }
            }
        } else if let Some(dir) = FileDialog::new()
            .set_title("Select Directory to Export Icons")
            .set_directory(&target_dir)
            .pick_folder()
        {
            let mut count = 0usize;
            for &cell_idx in &selected {
                let Some(&rect) = rects.get(cell_idx) else { continue };
                let out_path = dir.join(format!("{}_s{}_m{}_idx_{}.png", spr_stem, sec_idx, img_idx, cell_idx));
                if export_png(&out_path, tex_w, &rgba, rect).is_ok() {
                    self.copy_to_extra_locales(&out_path, paths, settings, true);
                    count += 1;
                }
            }
            *toast = Some(format!("Batch exported {} icon(s).", count));
        }
    }

    fn export_active_sheet_png(
        &mut self,
        paths: &WorkspacePaths,
        settings: &AppSettings,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        let base_loc = settings
            .selected_locales
            .first()
            .map(|s| s.as_str())
            .unwrap_or("en-ph");
        let target_dir = paths.sprite_output_dir.join(base_loc);
        let _ = fs::create_dir_all(&target_dir);
        let stem = self
            .doc
            .as_ref()
            .and_then(|d| d.path.file_stem())
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "sheet".into());

        if self.view_mode == CanvasViewMode::ContactSheet && self.total_doc_frames() > 1 {
            let Some(doc) = &self.doc else { return };
            if let Some(out_path) = FileDialog::new()
                .set_title("Export Composite Contact Sheet to PNG")
                .set_directory(&target_dir)
                .set_file_name(&format!("{}_contact_sheet.png", stem))
                .add_filter("PNG Image", &["png"])
                .save_file()
            {
                match export_contact_sheet_png(doc, &out_path) {
                    Ok((w, h)) => {
                        self.copy_to_extra_locales(&out_path, paths, settings, false);
                        *toast = Some(format!("Exported contact sheet ({}x{}) to {}", w, h, out_path.display()));
                        *alert = Some(AlertState {
                            title: "Success".into(),
                            message: format!("Saved composite contact sheet ({}x{}):\n{}", w, h, out_path.display()),
                            kind: AlertKind::Success,
                        });
                    }
                    Err(e) => {
                        *alert = Some(AlertState {
                            title: "Export Failed".into(),
                            message: e.to_string(),
                            kind: AlertKind::Error,
                        });
                    }
                }
            }
            return;
        }

        let sec_idx = self.active_sec;
        let img_idx = self.active_img;

        let Some(entry) = self.current_entry_mut() else { return };
        let tex_w = entry.actual_width;
        let tex_h = entry.actual_height;
        let Ok(rgba) = entry.ensure_decoded().map(|b| b.to_vec()) else { return };

        if let Some(out_path) = FileDialog::new()
            .set_title("Export Image Sheet to PNG")
            .set_directory(&target_dir)
            .set_file_name(&format!("{}_s{}_m{}.png", stem, sec_idx, img_idx))
            .add_filter("PNG Image", &["png"])
            .save_file()
        {
            match export_png(&out_path, tex_w, &rgba, (0, 0, tex_w, tex_h)) {
                Ok(()) => {
                    self.copy_to_extra_locales(&out_path, paths, settings, false);
                    *toast = Some(format!("Exported sheet to {}", out_path.display()));
                }
                Err(e) => {
                    *alert = Some(AlertState {
                        title: "Export Failed".into(),
                        message: e.to_string(),
                        kind: AlertKind::Error,
                    });
                }
            }
        }
    }

    fn save_document_as(
        &mut self,
        paths: &WorkspacePaths,
        settings: &AppSettings,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        let base_loc = settings
            .selected_locales
            .first()
            .map(|s| s.as_str())
            .unwrap_or("en-ph");
        let target_dir = paths.sprite_output_dir.join(base_loc);
        let _ = fs::create_dir_all(&target_dir);

        let default_name = self
            .doc
            .as_ref()
            .and_then(|d| d.path.file_name())
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "item.spr".into());

        if let Some(out_path) = FileDialog::new()
            .set_title("Save Sprite File As...")
            .set_directory(&target_dir)
            .set_file_name(&default_name)
            .add_filter("RF Sprite Container", &["spr", "SPR"])
            .add_filter("DirectDraw Surface", &["dds", "DDS"])
            .add_filter("Bitmap", &["bmp", "BMP"])
            .save_file()
        {
            let res = if let Some(doc) = &mut self.doc {
                doc.save_to(&out_path).map(|()| doc.clear_dirty())
            } else {
                Ok(())
            };
            match res {
                Ok(()) => {
                    self.copy_to_extra_locales(&out_path, paths, settings, false);
                    *toast = Some(format!("Saved {}", out_path.display()));
                    *alert = Some(AlertState {
                        title: "Success".into(),
                        message: format!("Saved:\n{}", out_path.display()),
                        kind: AlertKind::Success,
                    });
                }
                Err(e) => {
                    *alert = Some(AlertState {
                        title: "Save Failed".into(),
                        message: e.to_string(),
                        kind: AlertKind::Error,
                    });
                }
            }
        }
    }

    fn batch_export_all(
        &self,
        paths: &WorkspacePaths,
        settings: &AppSettings,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
        split_cells: bool,
    ) {
        let Some(doc) = &self.doc else { return };
        let base_loc = settings
            .selected_locales
            .first()
            .map(|s| s.as_str())
            .unwrap_or("en-ph");
        let target_dir = paths.sprite_output_dir.join(base_loc);
        let _ = fs::create_dir_all(&target_dir);
        let stem = doc
            .path
            .file_stem()
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "sprite".into());

        let title = if split_cells {
            "Select Directory for Batch Export (All Cells)"
        } else {
            "Select Directory for Batch Export (All Sheets)"
        };

        if let Some(out_dir) = FileDialog::new()
            .set_title(title)
            .set_directory(&target_dir)
            .pick_folder()
        {
            match batch_export_cells(doc, &stem, &out_dir, split_cells) {
                Ok(count) => {
                    *toast = Some(format!("Batch exported {} PNG files.", count));
                    *alert = Some(AlertState {
                        title: "Batch Export Complete".into(),
                        message: format!("Exported {} PNG file(s) to:\n{}", count, out_dir.display()),
                        kind: AlertKind::Success,
                    });
                }
                Err(e) => {
                    *alert = Some(AlertState {
                        title: "Batch Export Failed".into(),
                        message: e.to_string(),
                        kind: AlertKind::Error,
                    });
                }
            }
        }
    }

    fn draw_add_sprite_modal(
        &mut self,
        ctx: &egui::Context,
        alert: &mut Option<AlertState>,
        toast: &mut Option<String>,
    ) {
        if !self.add_modal.open {
            return;
        }
        Modal::new(Id::unique("add_sprite_modal"))
            .backdrop_color(Color32::from_black_alpha(150))
            .frame(theme::modal_frame())
            .show(ctx, |ui| {
                ui.set_width(336.0);
                ui.horizontal(|ui| {
                    let (ic_r, _) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
                    paint_icon(ui.painter(), ic_r.center(), 14.0, StudioIcon::Plus, ACCENT);
                    ui.label(
                        RichText::new("Add Blank Sprite Entry")
                            .color(TEXT_PRIMARY)
                            .size(13.5)
                            .strong(),
                    );
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if studio_icon_btn(ui, StudioIcon::Close, "Close", false, false, true, 22.0)
                            .clicked()
                        {
                            self.add_modal.open = false;
                        }
                    });
                });
                ui.add_space(6.0);
                let hr = ui.available_rect_before_wrap();
                ui.painter().line_segment(
                    [pos2(hr.left(), hr.top()), pos2(hr.right(), hr.top())],
                    Stroke::new(1.0, BORDER),
                );
                ui.add_space(10.0);

                ui.horizontal(|ui| {
                    ui.label(RichText::new("Width:").color(TEXT_SECONDARY));
                    ui.add(DragValue::new(&mut self.add_modal.width).range(4..=4096).suffix(" px"));
                    ui.add_space(8.0);
                    ui.label(RichText::new("Height:").color(TEXT_SECONDARY));
                    ui.add(DragValue::new(&mut self.add_modal.height).range(4..=4096).suffix(" px"));
                });
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    ui.label(RichText::new("Format:").color(TEXT_SECONDARY));
                    egui::ComboBox::from_id_salt("add_fmt_combo")
                        .selected_text(self.add_modal.format.short_label())
                        .width(148.0)
                        .show_ui(ui, |ui| {
                            ui.selectable_value(&mut self.add_modal.format, D3dFormat::Dxt1, "DXT1");
                            ui.selectable_value(&mut self.add_modal.format, D3dFormat::Dxt5, "DXT5");
                            ui.selectable_value(&mut self.add_modal.format, D3dFormat::A8R8G8B8, "A8R8G8B8 (21)");
                        });
                });

                ui.add_space(14.0);
                ui.horizontal(|ui| {
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        ui.spacing_mut().item_spacing.x = 8.0;
                        if studio_btn(
                            ui,
                            Some(StudioIcon::Plus),
                            "Add",
                            ButtonVariant::Primary,
                            true,
                        )
                        .clicked()
                        {
                            let w = self.add_modal.width;
                            let h = self.add_modal.height;
                            let fmt = self.add_modal.format;
                            match create_blank_sprite(
                                fmt,
                                w,
                                h,
                                w.next_power_of_two().max(4),
                                h.next_power_of_two().max(4),
                            ) {
                                Ok(entry) => {
                                    if let Some(doc) = &mut self.doc {
                                        if doc.sections.is_empty() {
                                            doc.sections.push(SprSection { images: Vec::new() });
                                        }
                                        let sec_idx =
                                            self.active_sec.min(doc.sections.len().saturating_sub(1));
                                        if let Some(sec) = doc.sections.get_mut(sec_idx) {
                                            sec.images.push(entry);
                                            self.active_sec = sec_idx;
                                            self.active_img = sec.images.len().saturating_sub(1);
                                            self.tex_cache = None;
                                            self.sheet_cache = None;
                                            self.tex_revision = self.tex_revision.wrapping_add(1);
                                            *toast = Some(format!("Added blank {}x{} sprite.", w, h));
                                        }
                                    }
                                    self.add_modal.open = false;
                                }
                                Err(e) => {
                                    *alert = Some(AlertState {
                                        title: "Create Failed".into(),
                                        message: e.to_string(),
                                        kind: AlertKind::Error,
                                    });
                                }
                            }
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
                            self.add_modal.open = false;
                        }
                    });
                });
            });
    }
}

/// Checks if a 1-frame stub `.spr` (e.g. `SpriteImage\journal.spr`, 4,132 bytes) has a full
/// multi-section companion in `common\`, `en-ph\`, or `en-gb\` within the same folder or client root.
fn find_full_companion_spr(path: &Path) -> Option<PathBuf> {
    let fname = path.file_name()?;
    let cur_len = fs::metadata(path).ok()?.len();
    if cur_len > 16384 {
        return None;
    }
    let parent = path.parent()?;
    for sub in ["common", "en-ph", "en-gb", "en-id", "ru-ru"] {
        let cand = parent.join(sub).join(fname);
        if let Ok(meta) = fs::metadata(&cand) {
            if meta.is_file() && meta.len() > cur_len * 4 {
                return Some(cand);
            }
        }
    }
    None
}

fn lerp_rgba(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    let inv = 1.0 - t;
    Color32::from_rgba_unmultiplied(
        (a.r() as f32 * inv + b.r() as f32 * t).round() as u8,
        (a.g() as f32 * inv + b.g() as f32 * t).round() as u8,
        (a.b() as f32 * inv + b.b() as f32 * t).round() as u8,
        (a.a() as f32 * inv + b.a() as f32 * t).round() as u8,
    )
}

struct SegItem<'a> {
    icon: Option<StudioIcon>,
    label: &'a str,
    tooltip: &'a str,
}

fn draw_segmented_group(
    ui: &mut Ui,
    id_salt: &'static str,
    items: &[SegItem<'_>],
    active_idx: usize,
    enabled: bool,
) -> Option<usize> {
    let font_id = FontId::proportional(10.5);
    let pad_x = 7.5;
    let icon_sz = 12.0;
    let icon_gap = 4.5;
    let seg_gap = 2.0;

    let seg_widths: Vec<f32> = items
        .iter()
        .map(|item| {
            let g = ui
                .painter()
                .layout_no_wrap(item.label.to_string(), font_id.clone(), TEXT_PRIMARY);
            let icon_part = if item.icon.is_some() {
                icon_sz + icon_gap
            } else {
                0.0
            };
            (pad_x * 2.0 + icon_part + g.size().x).ceil()
        })
        .collect();

    let total_w = 4.0
        + seg_widths.iter().sum::<f32>()
        + seg_gap * (items.len().saturating_sub(1) as f32);
    let (track_rect, _) = ui.allocate_exact_size(vec2(total_w, 24.0), Sense::hover());

    let track_bg = if enabled {
        BG_SIDEBAR
    } else {
        BG_SIDEBAR.gamma_multiply(0.55)
    };
    let track_bd = if enabled {
        BORDER
    } else {
        BORDER.gamma_multiply(0.5)
    };
    ui.painter().rect(
        track_rect,
        CornerRadius::same(5),
        track_bg,
        Stroke::new(1.0, track_bd),
        StrokeKind::Inside,
    );

    let mut clicked_idx = None;
    let mut cur_x = track_rect.left() + 2.0;

    for (idx, item) in items.iter().enumerate() {
        let seg_w = seg_widths[idx];
        let seg_rect = Rect::from_min_size(pos2(cur_x, track_rect.top() + 2.0), vec2(seg_w, 20.0));
        let seg_id = Id::unique((id_salt, idx));
        let sense = if enabled { Sense::click() } else { Sense::hover() };
        let resp = ui.interact(seg_rect, seg_id, sense);
        let hovered = enabled && resp.hovered();
        if hovered {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let hover_t = ui.ctx().animate_bool_with_time(seg_id, hovered, 0.12);
        let active = idx == active_idx;

        if active {
            let thumb_bg = if enabled {
                BG_CARD
            } else {
                BG_CARD.gamma_multiply(0.55)
            };
            let thumb_bd = if enabled {
                BORDER_LIGHT
            } else {
                BORDER.gamma_multiply(0.55)
            };
            ui.painter().rect(
                seg_rect,
                CornerRadius::same(4),
                thumb_bg,
                Stroke::new(1.0, thumb_bd),
                StrokeKind::Inside,
            );
            if enabled {
                ui.painter().line_segment(
                    [
                        pos2(seg_rect.left() + 3.5, seg_rect.top() + 1.0),
                        pos2(seg_rect.right() - 3.5, seg_rect.top() + 1.0),
                    ],
                    Stroke::new(1.0, BEVEL_TOP),
                );
            }
        } else if hover_t > 0.001 {
            ui.painter().rect_filled(
                seg_rect,
                CornerRadius::same(4),
                lerp_rgba(Color32::TRANSPARENT, BG_HOVER.gamma_multiply(0.65), hover_t),
            );
        }

        let (icon_col, text_col) = if !enabled {
            let dim = TEXT_DIM.gamma_multiply(0.6);
            (dim, dim)
        } else if active {
            (ACCENT, TEXT_PRIMARY)
        } else {
            (
                lerp_rgba(TEXT_DIM, TEXT_SECONDARY, hover_t),
                lerp_rgba(TEXT_MUTED, TEXT_PRIMARY, hover_t),
            )
        };

        let mut tx = seg_rect.left() + pad_x;
        let cy = seg_rect.center().y;
        if let Some(ic) = item.icon {
            paint_icon(ui.painter(), pos2(tx + icon_sz * 0.5, cy), icon_sz, ic, icon_col);
            tx += icon_sz + icon_gap;
        }
        let galley = ui
            .painter()
            .layout_no_wrap(item.label.to_string(), font_id.clone(), text_col);
        ui.painter()
            .galley(pos2(tx, cy - galley.size().y * 0.5), galley, text_col);

        let resp = if !item.tooltip.is_empty() {
            resp.on_hover_text(item.tooltip)
        } else {
            resp
        };
        if enabled && resp.clicked() && !active {
            clicked_idx = Some(idx);
        }

        cur_x += seg_w + seg_gap;
    }

    clicked_idx
}

fn draw_footer_batch_btn(
    ui: &mut Ui,
    icon: StudioIcon,
    label: &str,
    tooltip: &str,
    enabled: bool,
) -> Response {
    let font_id = FontId::proportional(10.5);
    let measure_g = ui
        .painter()
        .layout_no_wrap(label.to_string(), font_id.clone(), TEXT_PRIMARY);
    let pad_x = 9.0;
    let icon_sz = 13.0;
    let gap = 5.5;
    let w = (pad_x * 2.0 + icon_sz + gap + measure_g.size().x).ceil();
    let h = 28.0;
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(resp.id, hovered, 0.12);

    let (bg, bd, icon_col, text_col) = if !enabled {
        (
            BG_CARD.gamma_multiply(0.45),
            BORDER.gamma_multiply(0.5),
            TEXT_DIM.gamma_multiply(0.55),
            TEXT_DIM.gamma_multiply(0.55),
        )
    } else if pressed {
        (theme::BG_ACTIVE, BORDER_HOVER, ACCENT, TEXT_PRIMARY)
    } else {
        (
            lerp_rgba(BG_CARD, BG_HOVER, hover_t),
            lerp_rgba(BORDER, BORDER_HOVER, hover_t),
            lerp_rgba(TEXT_SECONDARY, ACCENT, hover_t),
            lerp_rgba(TEXT_PRIMARY, Color32::WHITE, hover_t),
        )
    };

    let p = ui.painter();
    p.rect(
        rect,
        CornerRadius::same(5),
        bg,
        Stroke::new(1.0, bd),
        StrokeKind::Inside,
    );
    if enabled && !pressed {
        p.line_segment(
            [
                pos2(rect.left() + 4.0, rect.top() + 1.0),
                pos2(rect.right() - 4.0, rect.top() + 1.0),
            ],
            Stroke::new(1.0, BEVEL_TOP),
        );
    }

    let y_off = if pressed { 0.5 } else { 0.0 };
    let cy = rect.center().y + y_off;
    let icon_c = pos2(rect.left() + pad_x + icon_sz * 0.5, cy);
    paint_icon(p, icon_c, icon_sz, icon, icon_col);
    let galley = p.layout_no_wrap(label.to_string(), font_id, text_col);
    p.galley(
        pos2(rect.left() + pad_x + icon_sz + gap, cy - galley.size().y * 0.5),
        galley,
        text_col,
    );

    resp.on_hover_text(tooltip)
}

fn draw_sprite_sheet_row(
    ui: &mut Ui,
    indent: f32,
    label: &str,
    selected: bool,
    dirty: bool,
    enabled: bool,
) -> (bool, bool) {
    let row_w = ui.available_width();
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (r, resp) = ui.allocate_exact_size(vec2(row_w, 21.0), sense);
    let hovered = enabled && resp.hovered();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(resp.id, hovered, 0.12);

    if selected {
        ui.painter().rect_filled(r, CornerRadius::same(4), ACCENT_TINT);
        let pill = Rect::from_min_size(pos2(r.left() + indent - 8.0, r.top() + 3.5), vec2(2.0, 14.0));
        ui.painter().rect_filled(pill, CornerRadius::same(1), ACCENT);
    } else if hover_t > 0.001 {
        ui.painter().rect_filled(
            r,
            CornerRadius::same(4),
            lerp_rgba(Color32::TRANSPARENT, BG_HOVER, hover_t),
        );
    }

    let (icon_col, text_col) = if selected {
        (ACCENT, ACCENT_TEXT)
    } else if dirty {
        (AMBER, AMBER)
    } else if hovered {
        (TEXT_SECONDARY, TEXT_PRIMARY)
    } else {
        (TEXT_DIM, TEXT_MUTED)
    };

    let cy = r.center().y;
    paint_icon(
        ui.painter(),
        pos2(r.left() + indent + 4.0, cy),
        11.5,
        StudioIcon::SpriteGrid,
        icon_col,
    );
    ui.painter_at(r.shrink2(vec2(4.0, 0.0))).text(
        pos2(r.left() + indent + 14.0, cy),
        Align2::LEFT_CENTER,
        label,
        FontId::proportional(10.0),
        text_col,
    );

    (resp.clicked(), resp.double_clicked())
}

#[derive(Default)]
struct FolderTreeNode {
    subdirs: BTreeMap<String, FolderTreeNode>,
    files: Vec<(String, usize)>,
    total_files: usize,
}

impl FolderTreeNode {
    fn insert(&mut self, parts: &[&str], entry_idx: usize) {
        self.total_files += 1;
        if parts.len() <= 1 {
            let name = parts.first().copied().unwrap_or("").to_string();
            self.files.push((name, entry_idx));
        } else {
            self.subdirs
                .entry(parts[0].to_string())
                .or_default()
                .insert(&parts[1..], entry_idx);
        }
    }

    fn flatten(
        &self,
        parent_key: &str,
        depth: usize,
        collapsed: &HashSet<String>,
        force_expand: bool,
        rows: &mut Vec<FolderBrowserRow>,
        all_keys: &mut Vec<String>,
    ) {
        let mut sub_keys: Vec<&String> = self.subdirs.keys().collect();
        sub_keys.sort_by(|a, b| a.to_ascii_lowercase().cmp(&b.to_ascii_lowercase()));

        for dir_name in sub_keys {
            let child = &self.subdirs[dir_name];
            let key = if parent_key.is_empty() {
                dir_name.clone()
            } else {
                format!("{parent_key}/{dir_name}")
            };
            all_keys.push(key.clone());
            let expanded = force_expand || !collapsed.contains(&key);
            rows.push(FolderBrowserRow::Folder {
                key: key.clone(),
                name: dir_name.clone(),
                depth,
                file_count: child.total_files,
                expanded,
            });
            if expanded {
                child.flatten(&key, depth + 1, collapsed, force_expand, rows, all_keys);
            }
        }

        let mut files = self.files.clone();
        files.sort_by(|a, b| a.0.to_ascii_lowercase().cmp(&b.0.to_ascii_lowercase()));
        for (name, entry_idx) in files {
            rows.push(FolderBrowserRow::File {
                entry_idx,
                name,
                depth,
            });
        }
    }
}

enum FolderBrowserRow {
    Folder {
        key: String,
        name: String,
        depth: usize,
        file_count: usize,
        expanded: bool,
    },
    File {
        entry_idx: usize,
        name: String,
        depth: usize,
    },
}

fn build_folder_browser_rows(
    entries: &[FolderEntry],
    filtered_indices: &[usize],
    collapsed: &HashSet<String>,
    force_expand: bool,
) -> (Vec<FolderBrowserRow>, Vec<String>) {
    let mut root = FolderTreeNode::default();
    for &idx in filtered_indices {
        let parts: Vec<&str> = entries[idx].display_rel.split('/').collect();
        root.insert(&parts, idx);
    }
    let mut rows = Vec::new();
    let mut all_keys = Vec::new();
    root.flatten("", 0, collapsed, force_expand, &mut rows, &mut all_keys);
    (rows, all_keys)
}

fn draw_folder_dir_row(
    ui: &mut Ui,
    key: &str,
    name: &str,
    depth: usize,
    file_count: usize,
    expanded: bool,
) -> bool {
    let row_w = ui.available_width();
    let (r, resp) = ui.allocate_exact_size(vec2(row_w, 22.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(Id::unique(("spr_fb_hov", key)), resp.hovered(), 0.12);
    if hover_t > 0.001 {
        ui.painter().rect_filled(
            r,
            CornerRadius::same(4),
            lerp_rgba(Color32::TRANSPARENT, BG_HOVER, hover_t),
        );
    }

    for d in 0..depth {
        let gx = r.left() + 10.0 + d as f32 * 12.0;
        ui.painter().line_segment(
            [pos2(gx, r.top()), pos2(gx, r.bottom())],
            Stroke::new(1.0, BORDER),
        );
    }

    let cy = r.center().y;
    let indent = depth as f32 * 12.0;
    let open_t = ui
        .ctx()
        .animate_bool_with_time(Id::unique(("spr_fb_open", key)), expanded, 0.14);
    paint_animated_chevron(
        ui.painter(),
        pos2(r.left() + 10.0 + indent, cy),
        open_t,
        TEXT_MUTED,
    );
    paint_icon(
        ui.painter(),
        pos2(r.left() + 23.0 + indent, cy),
        12.0,
        StudioIcon::FolderOpen,
        if expanded { ACCENT_TEXT } else { TEXT_MUTED },
    );

    let count_str = format!("{file_count}");
    let count_w = count_str.len() as f32 * 6.0 + 10.0;
    let text_clip = Rect::from_min_max(
        pos2(r.left() + 33.0 + indent, r.top()),
        pos2((r.right() - count_w - 4.0).max(r.left() + 40.0 + indent), r.bottom()),
    );
    ui.painter_at(text_clip).text(
        pos2(r.left() + 34.0 + indent, cy),
        Align2::LEFT_CENTER,
        name,
        FontId::proportional(10.5),
        if expanded || resp.hovered() {
            TEXT_PRIMARY
        } else {
            TEXT_SECONDARY
        },
    );
    ui.painter().text(
        pos2(r.right() - 6.0, cy),
        Align2::RIGHT_CENTER,
        count_str,
        FontId::monospace(9.5),
        TEXT_DIM,
    );

    resp.clicked()
}

fn draw_folder_file_row(
    ui: &mut Ui,
    name: &str,
    full_rel: &str,
    depth: usize,
    selected: bool,
    enabled: bool,
) -> bool {
    let row_w = ui.available_width();
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (r, resp) = ui.allocate_exact_size(vec2(row_w, 22.0), sense);
    let hovered = enabled && resp.hovered();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(resp.id, hovered, 0.12);

    if selected {
        ui.painter().rect_filled(r, CornerRadius::same(4), ACCENT_TINT);
        let pill = Rect::from_min_size(pos2(r.left() + 2.0, r.top() + 4.0), vec2(2.0, 14.0));
        ui.painter().rect_filled(pill, CornerRadius::same(1), ACCENT);
    } else if hover_t > 0.001 {
        ui.painter().rect_filled(
            r,
            CornerRadius::same(4),
            lerp_rgba(Color32::TRANSPARENT, BG_HOVER, hover_t),
        );
    }

    for d in 0..depth {
        let gx = r.left() + 10.0 + d as f32 * 12.0;
        ui.painter().line_segment(
            [pos2(gx, r.top()), pos2(gx, r.bottom())],
            Stroke::new(1.0, BORDER),
        );
    }

    let (icon_col, text_col) = if selected {
        (ACCENT, ACCENT_TEXT)
    } else if hovered {
        (TEXT_SECONDARY, TEXT_PRIMARY)
    } else {
        (TEXT_DIM, TEXT_SECONDARY)
    };

    let cy = r.center().y;
    let indent = depth as f32 * 12.0;
    paint_icon(
        ui.painter(),
        pos2(r.left() + 12.0 + indent, cy),
        11.5,
        StudioIcon::SpriteGrid,
        icon_col,
    );
    let clip = Rect::from_min_max(
        pos2(r.left() + 20.0 + indent, r.top()),
        pos2((r.right() - 4.0).max(r.left() + 24.0 + indent), r.bottom()),
    );
    ui.painter_at(clip).text(
        pos2(r.left() + 22.0 + indent, cy),
        Align2::LEFT_CENTER,
        name,
        FontId::proportional(10.5),
        text_col,
    );

    let clicked = resp.clicked();
    if depth > 0 {
        resp.on_hover_text(full_rel);
    }
    clicked
}

fn collect_sprite_files(root: &Path, dir: &Path, out: &mut Vec<FolderEntry>) {
    let Ok(rd) = fs::read_dir(dir) else { return };
    for entry in rd.flatten() {
        let p = entry.path();
        if p.is_dir() {
            collect_sprite_files(root, &p, out);
        } else if let Some(ext) = p.extension().and_then(|s| s.to_str()) {
            if matches!(ext.to_ascii_lowercase().as_str(), "spr" | "dds" | "bmp") {
                let rel = p
                    .strip_prefix(root)
                    .unwrap_or(&p)
                    .to_string_lossy()
                    .replace('\\', "/");
                out.push(FolderEntry {
                    path: p,
                    display_rel: rel,
                });
            }
        }
    }
}

fn mix_u64(mut x: u64) -> u64 {
    x ^= x >> 30;
    x = x.wrapping_mul(0xbf58_476d_1ce4_e5b9);
    x ^= x >> 27;
    x = x.wrapping_mul(0x94d0_49bb_1331_11eb);
    x ^ (x >> 31)
}

fn step_zoom_up(cur: f32) -> f32 {
    const STOPS: &[f32] = &[0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0];
    for &s in STOPS {
        if s > cur + 0.02 {
            return s;
        }
    }
    16.0
}

fn step_zoom_down(cur: f32) -> f32 {
    const STOPS: &[f32] = &[0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0];
    for &s in STOPS.iter().rev() {
        if s < cur - 0.02 {
            return s;
        }
    }
    0.25
}

fn apply_channel_filter(rgba: &[u8], channel: ChannelFilter) -> Vec<u8> {
    if channel == ChannelFilter::Rgba {
        return rgba.to_vec();
    }
    let mut out = Vec::with_capacity(rgba.len());
    for px in rgba.chunks_exact(4) {
        match channel {
            ChannelFilter::Rgba => out.extend_from_slice(px),
            ChannelFilter::Red => out.extend_from_slice(&[px[0], 0, 0, 255]),
            ChannelFilter::Green => out.extend_from_slice(&[0, px[1], 0, 255]),
            ChannelFilter::Blue => out.extend_from_slice(&[0, 0, px[2], 255]),
            ChannelFilter::Alpha => out.extend_from_slice(&[px[3], px[3], px[3], 255]),
        }
    }
    out
}

fn extract_subrect_rgba(
    rgba: &[u8],
    tex_w: u32,
    tex_h: u32,
    rx: u32,
    ry: u32,
    rw: u32,
    rh: u32,
) -> Vec<u8> {
    let w = rw.max(1);
    let h = rh.max(1);
    let mut out = vec![0u8; (w as usize).saturating_mul(h as usize).saturating_mul(4)];
    let stride = (tex_w as usize).saturating_mul(4);
    for y in 0..h {
        let src_y = ry.saturating_add(y);
        if src_y >= tex_h {
            continue;
        }
        for x in 0..w {
            let src_x = rx.saturating_add(x);
            if src_x >= tex_w {
                continue;
            }
            let src_off = (src_y as usize)
                .saturating_mul(stride)
                .saturating_add((src_x as usize).saturating_mul(4));
            let dst_off = ((y as usize)
                .saturating_mul(w as usize)
                .saturating_add(x as usize))
            .saturating_mul(4);
            if let (Some(src_px), Some(dst_px)) = (
                rgba.get(src_off..src_off + 4),
                out.get_mut(dst_off..dst_off + 4),
            ) {
                dst_px.copy_from_slice(src_px);
            }
        }
    }
    out
}

fn paint_canvas_backdrop(
    painter: &egui::Painter,
    bounds: Rect,
    vis: Rect,
    mode: CanvasBgMode,
    tile: f32,
    radius: CornerRadius,
) {
    match mode {
        CanvasBgMode::DarkSlate | CanvasBgMode::NeutralGray | CanvasBgMode::Obsidian => {
            painter.rect_filled(bounds, radius, mode.fill_color());
        }
        CanvasBgMode::Checker => {
            painter.rect_filled(bounds, radius, Color32::from_rgb(0x1E, 0x22, 0x2B));
            let c2 = Color32::from_rgb(0x28, 0x2E, 0x3A);
            let x0 = ((vis.left() - bounds.left()) / tile).floor() as i32;
            let x1 = ((vis.right() - bounds.left()) / tile).ceil() as i32;
            let y0 = ((vis.top() - bounds.top()) / tile).floor() as i32;
            let y1 = ((vis.bottom() - bounds.top()) / tile).ceil() as i32;
            for gy in y0..y1 {
                for gx in x0..x1 {
                    if (gx + gy) & 1 == 0 {
                        let rx = bounds.left() + gx as f32 * tile;
                        let ry = bounds.top() + gy as f32 * tile;
                        painter.rect_filled(
                            Rect::from_min_size(pos2(rx, ry), vec2(tile, tile)),
                            CornerRadius::ZERO,
                            c2,
                        );
                    }
                }
            }
        }
    }
}

fn draw_hud_pill_btn(
    ui: &mut Ui,
    label: &str,
    tooltip: &str,
    active: bool,
    enabled: bool,
    width: f32,
) -> bool {
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(width, 22.0), sense);
    let hovered = enabled && resp.hovered();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(resp.id, hovered, 0.12);

    let (bg, bd, fg) = if !enabled {
        (
            BG_PANEL_SUB.gamma_multiply(0.5),
            BORDER.gamma_multiply(0.5),
            TEXT_DIM.gamma_multiply(0.6),
        )
    } else if active {
        (ACCENT_TINT, ACCENT, ACCENT_TEXT)
    } else {
        (
            lerp_rgba(BG_MAIN, BG_HOVER, hover_t),
            lerp_rgba(BORDER, BORDER_HOVER, hover_t),
            lerp_rgba(TEXT_SECONDARY, TEXT_PRIMARY, hover_t),
        )
    };

    ui.painter().rect(
        rect,
        CornerRadius::same(4),
        bg,
        Stroke::new(1.0, bd),
        StrokeKind::Inside,
    );
    ui.painter().text(
        rect.center(),
        Align2::CENTER_CENTER,
        label,
        FontId::proportional(10.0),
        fg,
    );

    let clicked = enabled && resp.clicked();
    if !tooltip.is_empty() {
        resp.on_hover_text(tooltip);
    }
    clicked
}

fn draw_backdrop_swatches(
    ui: &mut Ui,
    active: CanvasBgMode,
    enabled: bool,
) -> Option<CanvasBgMode> {
    const MODES: [CanvasBgMode; 4] = [
        CanvasBgMode::DarkSlate,
        CanvasBgMode::NeutralGray,
        CanvasBgMode::Obsidian,
        CanvasBgMode::Checker,
    ];
    let sw = 16.0;
    let gap = 3.0;
    let total_w = 6.0 + sw * 4.0 + gap * 3.0;
    let (track, _) = ui.allocate_exact_size(vec2(total_w, 22.0), Sense::hover());
    ui.painter().rect(
        track,
        CornerRadius::same(4),
        BG_SIDEBAR,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );

    let mut chosen = None;
    let mut x = track.left() + 3.0;
    let y = track.top() + 3.0;
    for (idx, mode) in MODES.iter().enumerate() {
        let r = Rect::from_min_size(pos2(x, y), vec2(sw, sw));
        let id = Id::unique(("sprite_hud_bg_swatch", idx));
        let resp = ui.interact(r, id, if enabled { Sense::click() } else { Sense::hover() });
        if enabled && resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let p = ui.painter_at(r);
        paint_canvas_backdrop(&p, r, r, *mode, 4.0, CornerRadius::same(3));

        let is_sel = *mode == active;
        let stroke = if is_sel {
            Stroke::new(1.5, ACCENT)
        } else if enabled && resp.hovered() {
            Stroke::new(1.0, BORDER_HOVER)
        } else {
            Stroke::new(1.0, BORDER_LIGHT)
        };
        ui.painter()
            .rect_stroke(r, CornerRadius::same(3), stroke, StrokeKind::Inside);

        let resp = resp.on_hover_text(format!("Backdrop: {}", mode.label()));
        if enabled && resp.clicked() && !is_sel {
            chosen = Some(*mode);
        }
        x += sw + gap;
    }
    chosen
}

fn draw_channel_switcher(
    ui: &mut Ui,
    active: ChannelFilter,
    enabled: bool,
) -> Option<ChannelFilter> {
    const CHANNELS: [(ChannelFilter, f32, &str); 5] = [
        (ChannelFilter::Rgba, 28.0, "Full RGBA composite"),
        (ChannelFilter::Red, 18.0, "Inspect Red channel"),
        (ChannelFilter::Green, 18.0, "Inspect Green channel"),
        (ChannelFilter::Blue, 18.0, "Inspect Blue channel"),
        (ChannelFilter::Alpha, 18.0, "Inspect Alpha mask"),
    ];
    let gap = 2.0;
    let total_w = 4.0 + CHANNELS.iter().map(|c| c.1).sum::<f32>() + gap * 4.0;
    let (track, _) = ui.allocate_exact_size(vec2(total_w, 22.0), Sense::hover());
    ui.painter().rect(
        track,
        CornerRadius::same(4),
        BG_SIDEBAR,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );

    let mut chosen = None;
    let mut x = track.left() + 2.0;
    for (idx, (ch, w, tip)) in CHANNELS.iter().enumerate() {
        let r = Rect::from_min_size(pos2(x, track.top() + 2.0), vec2(*w, 18.0));
        let id = Id::unique(("sprite_hud_channel_pill", idx));
        let resp = ui.interact(r, id, if enabled { Sense::click() } else { Sense::hover() });
        let hovered = enabled && resp.hovered();
        if hovered {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let is_sel = *ch == active;
        let accent = ch.accent();

        if is_sel {
            ui.painter().rect(
                r,
                CornerRadius::same(3),
                BG_CARD,
                Stroke::new(1.0, accent.gamma_multiply(0.85)),
                StrokeKind::Inside,
            );
        } else if hovered {
            ui.painter()
                .rect_filled(r, CornerRadius::same(3), BG_HOVER.gamma_multiply(0.65));
        }

        let fg = if !enabled {
            TEXT_DIM.gamma_multiply(0.6)
        } else if is_sel {
            accent
        } else if hovered {
            TEXT_PRIMARY
        } else {
            TEXT_MUTED
        };
        ui.painter().text(
            r.center(),
            Align2::CENTER_CENTER,
            ch.label(),
            FontId::monospace(9.5),
            fg,
        );

        let resp = resp.on_hover_text(*tip);
        if enabled && resp.clicked() && !is_sel {
            chosen = Some(*ch);
        }
        x += *w + gap;
    }
    chosen
}
