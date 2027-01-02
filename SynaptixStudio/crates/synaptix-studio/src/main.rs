#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod docs_potion_data;
mod docs_view;
mod emblems;
mod modern_view;
mod parser_view;
mod sprite_view;
mod stage_3d;
mod theme;
mod widgets;

use docs_view::DocsStudioView;
use modern_view::{ModernStudioView, ModernSurface};

use eframe::egui::{self, CornerRadius, Key, Stroke, TextureHandle};
use parser_view::ParserStudioView;
use sprite_view::SpriteStudioView;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, Receiver};
use std::sync::Arc;
use synaptix_core::{
    init_security_guard, AppSettings, LicenseManager, StudioVerifyResult, StudioVersion,
    VerifyOutcome, WorkspacePaths,
};
use widgets::{
    draw_about_modal, draw_alert_modal, draw_dev_access_modal, draw_dxt1_confirm_modal,
    draw_license_modal, draw_sidebar, draw_status_bar, draw_title_bar, handle_window_resize_edges,
    ActiveModule, AlertKind, AlertState, Dxt1ConfirmModal, Dxt1ModalDecision, LicenseLedState,
    LicenseModalEvent, LicenseModalState, SidebarClick, TitleBarAction,
};

struct StartupLicenseCheck {
    manager: LicenseManager,
    local_key: Option<String>,
    verify_result: Option<StudioVerifyResult>,
}

struct SynaptixStudioApp {
    paths: WorkspacePaths,
    settings: AppSettings,
    license_manager: Option<LicenseManager>,
    startup_rx: Option<Receiver<StartupLicenseCheck>>,
    last_license_result: Option<StudioVerifyResult>,

    licensed: bool,
    dev_unlocked: Arc<AtomicBool>,
    led_state: LicenseLedState,
    status_message: String,

    active_module: ActiveModule,
    parser_view: ParserStudioView,
    sprite_view: SpriteStudioView,
    docs_view: DocsStudioView,
    modern_view: ModernStudioView,

    logo_tex: Option<TextureHandle>,
    ui_scale: f32,
    applied_ui_scale: f32,
    license_modal: LicenseModalState,
    about_open: bool,
    dev_modal_open: bool,
    dev_code_input: String,
    dev_code_err: String,
    alert: Option<AlertState>,
    dxt1_modal: Option<Dxt1ConfirmModal>,
    frame_count: u32,
    autotest_ready_frames: u32,
    autotest_audit_triggered: bool,
    autotest_start: std::time::Instant,
}

impl SynaptixStudioApp {
    fn new(
        cc: &eframe::CreationContext<'_>,
        paths: WorkspacePaths,
        settings: AppSettings,
        dev_unlocked: Arc<AtomicBool>,
    ) -> Self {
        theme::configure_fonts_and_style(&cc.egui_ctx);
        let logo_tex = theme::load_app_logo_texture(&cc.egui_ctx);

        let (tx, rx) = mpsc::channel();
        let ctx_clone = cc.egui_ctx.clone();
        std::thread::spawn(move || {
            let manager = LicenseManager::new();
            let local_key = manager.get_local_key();
            let verify_result = local_key.as_deref().map(|k| manager.verify_license(k));
            let _ = tx.send(StartupLicenseCheck {
                manager,
                local_key,
                verify_result,
            });
            ctx_clone.request_repaint();
        });

        let mut parser_view = ParserStudioView::new(&settings, &paths);
        if let Ok(auto_dir) = std::env::var("SYNAPTIX_AUTOTEST_PARSER_DIR") {
            let p = std::path::PathBuf::from(auto_dir);
            if p.is_dir() {
                parser_view.open_folder(&p);
            }
        }
        if let Ok(auto_loc) = std::env::var("SYNAPTIX_AUTOTEST_LOCALE") {
            if !auto_loc.trim().is_empty() {
                parser_view.set_pending_autotest_locale(auto_loc.trim().to_string());
            }
        }
        if std::env::var("SYNAPTIX_AUTOTEST_LOCALIZE_MODAL").as_deref() == Ok("1") {
            parser_view.set_pending_autotest_localize_modal(true);
        }
        if let Ok(auto_tbl) = std::env::var("SYNAPTIX_AUTOTEST_PARSER_TABLE") {
            if !auto_tbl.trim().is_empty() {
                parser_view.open_table_by_name(&auto_tbl);
            }
        }
        if std::env::var("SYNAPTIX_AUTOTEST_INSPECTOR").as_deref() == Ok("1") {
            parser_view.set_inspector_open(true);
        }

        let mut sprite_view = SpriteStudioView::new(&settings, &paths);
        if let Ok(auto_spr) = std::env::var("SYNAPTIX_AUTOTEST_SPR") {
            let p = std::path::PathBuf::from(auto_spr);
            if p.is_file() {
                let mut dummy_alert = None;
                let mut dummy_toast = None;
                sprite_view.open_file(&p, &mut dummy_alert, &mut dummy_toast);
            }
        }
        if std::env::var("SYNAPTIX_AUTOTEST_SPRITE_3D").as_deref() == Ok("1") {
            sprite_view.set_autotest_stage_3d(true);
        }

        let autotest_shot = std::env::var("SYNAPTIX_AUTOTEST_SCREENSHOT").is_ok();
        if autotest_shot {
            dev_unlocked.store(true, Ordering::Relaxed);
        }

        let auto_modal = std::env::var("SYNAPTIX_AUTOTEST_MODAL")
            .ok()
            .map(|s| s.to_ascii_lowercase());
        let mut license_modal = LicenseModalState::default();
        let mut initial_lm = None;
        if auto_modal.as_deref() == Some("license") {
            let lm = LicenseManager::new();
            license_modal.open_with(&lm, None);
            initial_lm = Some(lm);
        }
        let about_open = auto_modal.as_deref() == Some("about");

        let mut active_module = match std::env::var("SYNAPTIX_AUTOTEST_MODULE")
            .ok()
            .as_deref()
            .map(str::to_ascii_lowercase)
            .as_deref()
        {
            Some("parser") => ActiveModule::ParserStudio,
            Some("sprite") => ActiveModule::SpriteStudio,
            Some("build" | "pipeline") if paths.version == StudioVersion::RfoModern => {
                ActiveModule::Pipeline
            }
            Some("docs") => ActiveModule::Docs,
            _ if paths.version == StudioVersion::RfoModern => ActiveModule::ParserStudio,
            _ => ActiveModule::Docs,
        };

        let mut modern_view = ModernStudioView::new(&settings, &paths);
        if let Ok(auto_tab) = std::env::var("SYNAPTIX_AUTOTEST_MODERN_TAB") {
            let trimmed = auto_tab.trim().to_ascii_lowercase();
            if !trimmed.is_empty() {
                match trimmed.as_str() {
                    "tables" => active_module = ActiveModule::ParserStudio,
                    "atlas" | "sprites" | "atlas_preview" => {
                        active_module = ActiveModule::SpriteStudio;
                    }
                    "validation" | "gaps" | "validation_and_gaps" | "compile" | "dist"
                    | "import" | "legacy" | "legacy_import" => {
                        if paths.version == StudioVersion::RfoModern {
                            active_module = ActiveModule::Pipeline;
                        }
                        modern_view.set_autotest_tab(&trimmed);
                    }
                    _ => {}
                }
            }
        }

        Self {
            paths,
            settings,
            license_manager: initial_lm,
            startup_rx: Some(rx),
            last_license_result: None,
            licensed: autotest_shot,
            dev_unlocked,
            led_state: if autotest_shot {
                LicenseLedState::Granted
            } else {
                LicenseLedState::Checking
            },
            status_message: if autotest_shot {
                "License verified. Ready.".into()
            } else {
                "Verifying license...".into()
            },
            active_module,
            parser_view,
            sprite_view,
            docs_view: DocsStudioView::new(),
            modern_view,
            logo_tex,
            ui_scale: 1.0,
            applied_ui_scale: 1.0,
            license_modal,
            about_open,
            dev_modal_open: false,
            dev_code_input: String::new(),
            dev_code_err: String::new(),
            alert: None,
            dxt1_modal: None,
            frame_count: 0,
            autotest_ready_frames: 0,
            autotest_audit_triggered: false,
            autotest_start: std::time::Instant::now(),
        }
    }

    fn apply_verify_result(&mut self, res: StudioVerifyResult, show_error_alert: bool) {
        match res.outcome {
            VerifyOutcome::Valid => {
                self.licensed = true;
                self.led_state = LicenseLedState::Granted;
                self.status_message = if res.message.is_empty() {
                    "License verified online. Ready.".into()
                } else {
                    format!("{} Ready.", res.message)
                };
            }
            VerifyOutcome::ValidCached => {
                self.licensed = true;
                self.led_state = LicenseLedState::Cached;
                self.status_message = if res.message.is_empty() {
                    "License verified using signed offline grace cache.".into()
                } else {
                    res.message.clone()
                };
            }
            VerifyOutcome::Expired => {
                self.licensed = false;
                self.led_state = LicenseLedState::Expired;
                self.status_message = format!("License Error: {}", res.message);
                if show_error_alert {
                    self.alert = Some(AlertState {
                        title: "License Expired".into(),
                        message: format!(
                            "{}\nPlease click the license icon at the bottom of the sidebar to activate.",
                            res.message
                        ),
                        kind: AlertKind::Error,
                    });
                }
            }
            VerifyOutcome::Revoked
            | VerifyOutcome::Suspended
            | VerifyOutcome::HwidMismatch
            | VerifyOutcome::InvalidKey
            | VerifyOutcome::SignatureInvalid
            | VerifyOutcome::RollbackDetected
            | VerifyOutcome::SchemaUnsupported
            | VerifyOutcome::UnreachableNoCache => {
                self.licensed = false;
                self.led_state = LicenseLedState::Unlicensed;
                self.status_message = format!("License Error: {}", res.message);
                if show_error_alert {
                    self.alert = Some(AlertState {
                        title: "License Error".into(),
                        message: format!(
                            "{}\nPlease click the license icon at the bottom of the sidebar to activate.",
                            res.message
                        ),
                        kind: AlertKind::Error,
                    });
                }
            }
        }
        self.last_license_result = Some(res);
    }

    fn poll_startup_license(&mut self, ctx: &egui::Context) {
        let Some(rx) = &self.startup_rx else { return };
        if let Ok(chk) = rx.try_recv() {
            self.license_manager = Some(chk.manager);
            self.startup_rx = None;

            if self.dev_unlocked.load(Ordering::Relaxed) {
                return;
            }

            if chk.local_key.is_none() {
                self.licensed = false;
                self.led_state = LicenseLedState::Unlicensed;
                self.last_license_result = None;
                self.status_message = "License Error: No license key found.".into();
                self.alert = Some(AlertState {
                    title: "License Error".into(),
                    message: "No license key found.\nPlease click the license icon at the bottom of the sidebar to activate.".into(),
                    kind: AlertKind::Warning,
                });
            } else if let Some(res) = chk.verify_result {
                self.apply_verify_result(res, true);
            }
        } else {
            emblems::request_anim_repaint(ctx, 50);
        }
    }
}

impl eframe::App for SynaptixStudioApp {
    fn on_exit(&mut self, gl: Option<&eframe::glow::Context>) {
        self.sprite_view.destroy_gl(gl);
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        const UI_SCALE_MIN: f32 = 0.85;
        const UI_SCALE_MAX: f32 = 1.50;

        let ctx = ui.ctx().clone();
        self.poll_startup_license(&ctx);

        // Responsive HD / 4K UI zoom shortcuts: Ctrl + / Ctrl - / Ctrl 0
        let (zoom_in, zoom_out, zoom_reset) = ctx.input_mut(|i| {
            let cmd = egui::Modifiers::COMMAND;
            let zin = i.consume_key(cmd, Key::Plus)
                || i.consume_key(cmd, Key::Equals)
                || i.consume_key(cmd | egui::Modifiers::SHIFT, Key::Equals);
            let zout = i.consume_key(cmd, Key::Minus);
            let zrst = i.consume_key(cmd, Key::Num0);
            (zin, zout, zrst)
        });
        if zoom_in {
            self.ui_scale =
                ((self.ui_scale * 20.0).round() / 20.0 + 0.05).clamp(UI_SCALE_MIN, UI_SCALE_MAX);
        } else if zoom_out {
            self.ui_scale =
                ((self.ui_scale * 20.0).round() / 20.0 - 0.05).clamp(UI_SCALE_MIN, UI_SCALE_MAX);
        } else if zoom_reset {
            self.ui_scale = 1.0;
        }
        if (self.ui_scale - self.applied_ui_scale).abs() > 0.001 {
            ctx.set_zoom_factor(self.ui_scale);
            self.applied_ui_scale = self.ui_scale;
        }

        // Developer Bypass shortcut: F12
        if ctx.input(|i| i.key_pressed(Key::F12)) {
            self.dev_modal_open = true;
            self.dev_code_err.clear();
        }

        handle_window_resize_edges(&ctx);

        // Command Navbar (42px): Hex Seal + Brand + Version Switcher + Command Palette + License Pill + Window Controls
        let dev_unlocked_now = self.dev_unlocked.load(Ordering::Relaxed);
        let mut title_action = TitleBarAction::None;
        egui::Panel::top("studio_titlebar")
            .exact_size(42.0)
            .show_separator_line(false)
            .frame(egui::Frame::NONE)
            .show(ui, |ui| {
                title_action = draw_title_bar(
                    ui,
                    self.logo_tex.as_ref(),
                    self.paths.version,
                    self.led_state,
                    dev_unlocked_now,
                );
            });
        match title_action {
            TitleBarAction::SwitchVersion(new_ver) => {
                self.settings.set_studio_version(new_ver);
                let _ = self.settings.save();
                self.paths = self.paths.with_version(new_ver);
                let _ = self.paths.ensure_directories();
                if new_ver == StudioVersion::RfoModern {
                    self.modern_view.sync_paths(&self.settings, &self.paths);
                } else {
                    if self.active_module == ActiveModule::Pipeline {
                        self.active_module = ActiveModule::ParserStudio;
                    }
                    self.parser_view.switch_version(&self.settings, &self.paths);
                    self.sprite_view.switch_version(&self.settings, &self.paths);
                }
                self.status_message = format!(
                    "Switched workspace to {} ({})",
                    new_ver.display_name(),
                    self.paths.base_dir.display()
                );
            }
            TitleBarAction::OpenCommandPalette => {
                self.active_module = ActiveModule::ParserStudio;
                if self.paths.version != StudioVersion::RfoModern {
                    self.parser_view.open_command_palette();
                }
            }
            TitleBarAction::OpenLicense => {
                let lm = self
                    .license_manager
                    .get_or_insert_with(LicenseManager::new);
                self.license_modal
                    .open_with(lm, self.last_license_result.as_ref());
            }
            TitleBarAction::None => {}
        }

        // Bottom Status Bar (26px)
        let mut clicked_scale = None;
        egui::Panel::bottom("studio_statusbar")
            .exact_size(26.0)
            .show_separator_line(false)
            .frame(egui::Frame::NONE)
            .show(ui, |ui| {
                clicked_scale = draw_status_bar(
                    ui,
                    self.led_state,
                    &self.status_message,
                    self.ui_scale,
                );
            });
        if let Some(next_scale) = clicked_scale {
            self.ui_scale = next_scale.clamp(UI_SCALE_MIN, UI_SCALE_MAX);
            if (self.ui_scale - self.applied_ui_scale).abs() > 0.001 {
                ctx.set_zoom_factor(self.ui_scale);
                self.applied_ui_scale = self.ui_scale;
            }
        }

        // Left Pro Studio Rail (62px)
        egui::Panel::left("studio_sidebar")
            .exact_size(62.0)
            .resizable(false)
            .show_separator_line(false)
            .frame(egui::Frame::NONE)
            .show(ui, |ui| {
                match draw_sidebar(
                    ui,
                    self.active_module,
                    self.paths.version,
                    self.led_state,
                    dev_unlocked_now,
                ) {
                    SidebarClick::Switch(m) => self.active_module = m,
                    SidebarClick::OpenLicense => {
                        let lm = self
                            .license_manager
                            .get_or_insert_with(LicenseManager::new);
                        self.license_modal
                            .open_with(lm, self.last_license_result.as_ref());
                    }
                    SidebarClick::OpenAbout => self.about_open = true,
                    SidebarClick::None => {}
                }
            });

        // Main Workspace
        let mut toast: Option<String> = None;
        let mut locales_saved = false;
        let is_licensed = self.licensed || self.dev_unlocked.load(Ordering::Relaxed);

        match (self.paths.version, self.active_module) {
            (_, ActiveModule::Docs) => {
                self.docs_view.ui(ui, &mut toast);
            }
            (StudioVersion::RfoModern, ActiveModule::ParserStudio) => {
                self.modern_view.ui_for_module(
                    ui,
                    ModernSurface::Tables,
                    is_licensed,
                    &mut self.settings,
                    &mut toast,
                );
            }
            (StudioVersion::RfoModern, ActiveModule::SpriteStudio) => {
                self.modern_view.ui_for_module(
                    ui,
                    ModernSurface::Atlas,
                    is_licensed,
                    &mut self.settings,
                    &mut toast,
                );
            }
            (StudioVersion::RfoModern, ActiveModule::Pipeline) => {
                self.modern_view.ui_for_module(
                    ui,
                    ModernSurface::Pipeline,
                    is_licensed,
                    &mut self.settings,
                    &mut toast,
                );
            }
            (_, ActiveModule::ParserStudio | ActiveModule::Pipeline) => {
                self.parser_view.ui(
                    ui,
                    is_licensed,
                    &self.paths,
                    &mut self.settings,
                    &mut locales_saved,
                    &mut toast,
                );
                if let Some((spr_path, img_idx, cell_idx)) = self.parser_view.take_sprite_jump() {
                    self.active_module = ActiveModule::SpriteStudio;
                    self.sprite_view.open_and_select_slot(
                        &spr_path,
                        0,
                        img_idx,
                        cell_idx,
                        &mut self.alert,
                        &mut toast,
                    );
                }
            }
            (_, ActiveModule::SpriteStudio) => {
                self.sprite_view.ui(
                    ui,
                    is_licensed,
                    &self.paths,
                    &mut self.settings,
                    &mut locales_saved,
                    &mut toast,
                    &mut self.alert,
                    &mut self.dxt1_modal,
                );
            }
        }

        if let Some(msg) = toast {
            self.status_message = msg;
        }
        if locales_saved {
            self.alert = Some(AlertState {
                title: "Success".into(),
                message: "Preferences and locale selection saved successfully.".into(),
                kind: AlertKind::Success,
            });
        }

        // Outer window border
        let outer = ctx.content_rect();
        ctx.layer_painter(egui::LayerId::new(
            egui::Order::Foreground,
            egui::Id::unique("outer_window_border"),
        ))
        .rect_stroke(
            outer,
            CornerRadius::ZERO,
            Stroke::new(emblems::hairline(&ctx).max(0.75), theme::BORDER_LIGHT),
            egui::StrokeKind::Inside,
        );

        // Modals (draw top-priority alert first so its Enter/Esc consume keys cleanly)
        draw_alert_modal(&ctx, &mut self.alert);

        if let Some(lm) = &self.license_manager {
            match draw_license_modal(&ctx, &mut self.license_modal, lm, self.led_state) {
                LicenseModalEvent::Activated(res) => {
                    self.apply_verify_result(res, false);
                }
                LicenseModalEvent::Deactivated => {
                    self.last_license_result = None;
                    if !self.dev_unlocked.load(Ordering::Relaxed) {
                        self.licensed = false;
                        self.led_state = LicenseLedState::Unlicensed;
                        self.status_message = "License deactivated.".into();
                    }
                }
                LicenseModalEvent::None => {}
            }
        }

        if let Some(true) = draw_dev_access_modal(
            &ctx,
            &mut self.dev_modal_open,
            &mut self.dev_code_input,
            &mut self.dev_code_err,
        ) {
            self.dev_unlocked.store(true, Ordering::Relaxed);
            self.licensed = true;
            self.led_state = LicenseLedState::Granted;
            self.status_message = "Developer Authorization Granted.".into();
            self.alert = Some(AlertState {
                title: "Success".into(),
                message: "Developer Authorization Granted.".into(),
                kind: AlertKind::Success,
            });
        }

        draw_about_modal(&ctx, &mut self.about_open, self.logo_tex.as_ref());

        if let Dxt1ModalDecision::Continue {
            dont_show_again,
            paths,
        } = draw_dxt1_confirm_modal(&ctx, &mut self.dxt1_modal)
        {
            if dont_show_again {
                self.settings.skip_dxt1_warning = true;
                let _ = self.settings.save();
            }
            let mut sub_toast = None;
            self.sprite_view
                .apply_replace_paths(&paths, &mut self.alert, &mut sub_toast);
            if let Some(msg) = sub_toast {
                self.status_message = msg;
            }
        }

        self.frame_count = self.frame_count.saturating_add(1);
        if let Ok(shot_path) = std::env::var("SYNAPTIX_AUTOTEST_SCREENSHOT") {
            let target_tbl = std::env::var("SYNAPTIX_AUTOTEST_PARSER_TABLE").ok();
            let loc_modal = std::env::var("SYNAPTIX_AUTOTEST_LOCALIZE_MODAL").as_deref() == Ok("1");
            let audit_mode = std::env::var("SYNAPTIX_AUTOTEST_AUDIT").as_deref() == Ok("1");
            let importer_mode = std::env::var("SYNAPTIX_AUTOTEST_IMPORTER").as_deref() == Ok("1");
            if audit_mode && !self.autotest_audit_triggered && self.parser_view.is_workspace_loaded() {
                self.autotest_audit_triggered = true;
                self.parser_view.trigger_autotest_audit();
            }
            let ready = if importer_mode {
                if self.parser_view.is_importer_ready() {
                    self.autotest_ready_frames = self.autotest_ready_frames.saturating_add(1);
                }
                self.autotest_ready_frames >= 6
                    || self.autotest_start.elapsed() >= std::time::Duration::from_secs(90)
            } else if audit_mode {
                if self.parser_view.is_audit_ready() {
                    self.autotest_ready_frames = self.autotest_ready_frames.saturating_add(1);
                }
                self.autotest_ready_frames >= 4
                    || self.autotest_start.elapsed() >= std::time::Duration::from_secs(90)
            } else if let Some(ref tbl) = target_tbl {
                if self.parser_view.is_table_loaded(Some(tbl)) {
                    self.autotest_ready_frames = self.autotest_ready_frames.saturating_add(1);
                }
                self.autotest_ready_frames >= 4
                    || self.autotest_start.elapsed() >= std::time::Duration::from_secs(90)
            } else if loc_modal {
                if self.parser_view.is_workspace_loaded() {
                    self.autotest_ready_frames = self.autotest_ready_frames.saturating_add(1);
                }
                self.autotest_ready_frames >= 4
                    || self.autotest_start.elapsed() >= std::time::Duration::from_secs(90)
            } else {
                self.frame_count >= 4
            };
            if !ready {
                ctx.request_repaint();
            } else {
                ctx.request_screenshot(move |img| {
                    let w = img.width() as u32;
                    let h = img.height() as u32;
                    let raw: Vec<u8> = img.pixels.iter().flat_map(|c| c.to_array()).collect();
                    if let Some(buf) = image::RgbaImage::from_raw(w, h, raw) {
                        let _ = buf.save(&shot_path);
                    }
                    std::process::exit(0);
                });
            }
        }
    }
}

/// Queries the primary monitor's usable work area (`rcWork`, excluding taskbar/docked bars)
/// and system DPI so the frameless window always launches dead-center and never overlaps the taskbar.
fn compute_centered_work_area_geometry() -> ([f32; 2], Option<[f32; 2]>, [f32; 2]) {
    const TARGET_W: f32 = 1440.0;
    const TARGET_H: f32 = 860.0;
    const BASE_MIN_W: f32 = 960.0;
    const BASE_MIN_H: f32 = 580.0;

    #[cfg(windows)]
    {
        #[repr(C)]
        #[derive(Default)]
        struct WinRect {
            left: i32,
            top: i32,
            right: i32,
            bottom: i32,
        }

        const SPI_GETWORKAREA: u32 = 0x0030;

        #[link(name = "user32")]
        extern "system" {
            fn SystemParametersInfoW(
                ui_action: u32,
                ui_param: u32,
                pv_param: *mut WinRect,
                f_win_ini: u32,
            ) -> i32;
            fn GetDpiForSystem() -> u32;
        }

        let mut work = WinRect::default();
        // SAFETY: `work` is a valid, aligned Win32 RECT buffer for `SPI_GETWORKAREA`.
        let ok = unsafe { SystemParametersInfoW(SPI_GETWORKAREA, 0, &mut work, 0) };
        if ok != 0 {
            let dpi = unsafe { GetDpiForSystem() };
            let scale = if dpi >= 96 { dpi as f32 / 96.0 } else { 1.0 };
            let work_l = work.left as f32 / scale;
            let work_t = work.top as f32 / scale;
            let work_w = ((work.right - work.left) as f32 / scale).max(640.0);
            let work_h = ((work.bottom - work.top) as f32 / scale).max(480.0);

            let max_w = (work_w * 0.90).floor().max(640.0);
            let max_h = (work_h * 0.88).floor().max(480.0);
            let min_w = BASE_MIN_W.min(max_w);
            let min_h = BASE_MIN_H.min(max_h);
            let win_w = TARGET_W.min(max_w).max(min_w);
            let win_h = TARGET_H.min(max_h).max(min_h);

            let pos_x = (work_l + ((work_w - win_w) * 0.5).max(0.0)).round();
            let pos_y = (work_t + ((work_h - win_h) * 0.5).max(0.0)).round();
            return ([win_w, win_h], Some([pos_x, pos_y]), [min_w, min_h]);
        }
    }

    ([1380.0, 820.0], None, [BASE_MIN_W, BASE_MIN_H])
}

fn main() -> eframe::Result {
    let settings = AppSettings::load();
    let startup_version = match std::env::var("SYNAPTIX_AUTOTEST_VERSION")
        .ok()
        .as_deref()
        .map(str::to_ascii_lowercase)
        .as_deref()
    {
        Some("modern" | "rfo_modern" | "rfo modern" | "rfo" | "reforged faith online") => {
            StudioVersion::RfoModern
        }
        Some("4.15" | "aop415" | "aop 4.15") => StudioVersion::Aop415,
        Some("4.55" | "rf455" | "rf 4.55") => StudioVersion::Rf455,
        _ => settings.studio_version(),
    };
    let paths = WorkspacePaths::resolve_with_modern_override(
        startup_version,
        settings.last_modern_data_dir.as_deref(),
    );
    let _ = paths.ensure_directories();

    let dev_unlocked = Arc::new(AtomicBool::new(false));
    init_security_guard(Arc::clone(&dev_unlocked));

    let (init_size, init_pos, min_size) = compute_centered_work_area_geometry();
    let mut viewport = egui::ViewportBuilder::default()
        .with_decorations(false)
        .with_inner_size(init_size)
        .with_min_inner_size(min_size);
    if let Some(pos) = init_pos {
        viewport = viewport.with_position(pos);
    }
    if let Some(icon) = theme::load_app_icon_data() {
        viewport = viewport.with_icon(icon);
    }

    let options = eframe::NativeOptions {
        viewport,
        centered: init_pos.is_none(),
        multisampling: 4,
        depth_buffer: 24,
        stencil_buffer: 0,
        glow_options: eframe::egui_glow::GlowConfiguration {
            vsync: true,
            hardware_acceleration: eframe::egui_glow::HardwareAcceleration::Preferred,
            ..Default::default()
        },
        ..Default::default()
    };

    eframe::run_native(
        "Synaptix Studio",
        options,
        Box::new(move |cc| {
            Ok(Box::new(SynaptixStudioApp::new(
                cc,
                paths,
                settings,
                dev_unlocked,
            )))
        }),
    )
}
