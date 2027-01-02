use crate::emblems;
use crate::theme::{
    self, ACCENT, ACCENT_HOVER, ACCENT_SOLID, ACCENT_TEXT, ACCENT_TINT, AMBER, AMBER_TINT,
    BEVEL_PRIMARY_TOP, BEVEL_TOP, BG_ACTIVE, BG_BTN_ALT, BG_CANVAS, BG_CARD, BG_FOOTER_BOT,
    BG_FOOTER_TOP, BG_HOVER, BG_MAIN, BG_PANEL_SUB, BG_SIDEBAR, BG_SIDEBAR_BOT, BG_SIDEBAR_TOP,
    BG_TITLE_BOT, BG_TITLE_TOP, BORDER, BORDER_HOVER, BORDER_LIGHT, DANGER, DANGER_DARK,
    DANGER_HOVER, ON_ACCENT, SHADOW_LINE, SUCCESS, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY,
    TEXT_SECONDARY,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Id, Layout,
    Modal, Pos2, Rect, ResizeDirection, Response, RichText, Sense, Shape, Stroke, StrokeKind,
    TextureHandle, Ui, ViewportCommand,
};
use std::sync::mpsc;
use synaptix_core::{
    LicenseManager, StudioVerifyResult, StudioVersion, VerifyOutcome, SUPPORTED_LOCALES,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ActiveModule {
    Docs,
    ParserStudio,
    SpriteStudio,
    Pipeline,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LicenseLedState {
    Checking,
    Granted,
    Cached,
    Unlicensed,
    Expired,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AlertKind {
    Success,
    Warning,
    Error,
}

#[derive(Debug, Clone)]
pub struct AlertState {
    pub title: String,
    pub message: String,
    pub kind: AlertKind,
}

#[derive(Debug, Clone)]
pub struct Dxt1ConfirmModal {
    pub dont_show_again: bool,
    pub pending_paths: Vec<std::path::PathBuf>,
}

#[allow(dead_code)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ButtonVariant {
    Secondary,
    Primary,
    Active,
    AccentSubtle,
    Ghost,
    Danger,
}

/// Renders invisible 8-direction window border resize handles for the frameless viewport.
pub fn handle_window_resize_edges(ctx: &egui::Context) {
    if ctx.input(|i| i.viewport().maximized.unwrap_or(false)) || ctx.egui_is_using_pointer() {
        return;
    }
    let rect = ctx.content_rect();
    let pointer = ctx.input(|i| i.pointer.hover_pos());
    let Some(p) = pointer else { return };

    // Never intercept clicks or hover over the top-right window caption buttons (Minimize/Maximize/Close)
    if p.y <= rect.top() + 42.0 && p.x >= rect.right() - 142.0 {
        return;
    }

    let edge = 3.0;
    let corner = 9.0;
    let in_nw = p.x <= rect.left() + corner && p.y <= rect.top() + corner;
    let in_ne = p.x >= rect.right() - corner && p.y <= rect.top() + corner;
    let in_sw = p.x <= rect.left() + corner && p.y >= rect.bottom() - corner;
    let in_se = p.x >= rect.right() - corner && p.y >= rect.bottom() - corner;

    let left = p.x <= rect.left() + edge;
    let right = p.x >= rect.right() - edge;
    let top = p.y <= rect.top() + edge;
    let bottom = p.y >= rect.bottom() - edge;

    let dir = if in_nw {
        Some((ResizeDirection::NorthWest, CursorIcon::ResizeNwSe))
    } else if in_ne {
        Some((ResizeDirection::NorthEast, CursorIcon::ResizeNeSw))
    } else if in_sw {
        Some((ResizeDirection::SouthWest, CursorIcon::ResizeNeSw))
    } else if in_se {
        Some((ResizeDirection::SouthEast, CursorIcon::ResizeNwSe))
    } else {
        match (left, right, top, bottom) {
            (true, _, _, _) => Some((ResizeDirection::West, CursorIcon::ResizeHorizontal)),
            (_, true, _, _) => Some((ResizeDirection::East, CursorIcon::ResizeHorizontal)),
            (_, _, true, _) => Some((ResizeDirection::North, CursorIcon::ResizeVertical)),
            (_, _, _, true) => Some((ResizeDirection::South, CursorIcon::ResizeVertical)),
            _ => None,
        }
    };

    if let Some((resize_dir, cursor)) = dir {
        ctx.set_cursor_icon(cursor);
        if ctx.input(|i| i.pointer.primary_pressed()) {
            ctx.send_viewport_cmd(ViewportCommand::BeginResize(resize_dir));
        }
    }
}

#[derive(Clone, Copy)]
enum CaptionKind {
    Minimize,
    Maximize,
    Restore,
    Close,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TitleBarAction {
    None,
    SwitchVersion(StudioVersion),
    OpenCommandPalette,
    OpenLicense,
}

pub fn draw_title_bar(
    ui: &mut Ui,
    _logo: Option<&TextureHandle>,
    active_version: StudioVersion,
    led: LicenseLedState,
    dev_unlocked: bool,
) -> TitleBarAction {
    let mut action = TitleBarAction::None;
    let rect = ui.max_rect();
    let hl = emblems::hairline(ui.ctx());
    emblems::paint_vertical_gradient(ui.painter(), rect, BG_TITLE_TOP, BG_TITLE_BOT);
    // Crisp 1px top specular highlight & bottom architectural shadow + hairline
    ui.painter().line_segment(
        [
            pos2(rect.left(), rect.top() + hl * 0.5),
            pos2(rect.right(), rect.top() + hl * 0.5),
        ],
        Stroke::new(hl, BEVEL_TOP),
    );
    ui.painter().line_segment(
        [
            pos2(rect.left(), rect.bottom() - 1.5),
            pos2(rect.right(), rect.bottom() - 1.5),
        ],
        Stroke::new(hl, SHADOW_LINE),
    );
    ui.painter().line_segment(
        [
            pos2(rect.left(), rect.bottom() - hl * 0.5),
            pos2(rect.right(), rect.bottom() - hl * 0.5),
        ],
        Stroke::new(hl.max(0.75), BORDER),
    );

    let is_maximized = ui.ctx().input(|i| i.viewport().maximized.unwrap_or(false));
    let btn_w = 46.0;
    let controls_width = btn_w * 3.0;

    // 1. Caption buttons anchored flush to top-right
    let close_rect = Rect::from_min_max(
        pos2(rect.right() - btn_w, rect.top()),
        pos2(rect.right(), rect.bottom() - 1.0),
    );
    let max_rect = Rect::from_min_max(
        pos2(rect.right() - btn_w * 2.0, rect.top()),
        pos2(rect.right() - btn_w, rect.bottom() - 1.0),
    );
    let min_rect = Rect::from_min_max(
        pos2(rect.right() - btn_w * 3.0, rect.top()),
        pos2(rect.right() - btn_w * 2.0, rect.bottom() - 1.0),
    );

    if paint_caption_btn(
        ui,
        min_rect,
        "titlebar_min_btn",
        CaptionKind::Minimize,
        "Minimize",
    )
    .clicked()
    {
        ui.ctx().send_viewport_cmd(ViewportCommand::Minimized(true));
    }
    let max_kind = if is_maximized {
        CaptionKind::Restore
    } else {
        CaptionKind::Maximize
    };
    let max_tip = if is_maximized { "Restore" } else { "Maximize" };
    if paint_caption_btn(ui, max_rect, "titlebar_max_btn", max_kind, max_tip).clicked() {
        ui.ctx()
            .send_viewport_cmd(ViewportCommand::Maximized(!is_maximized));
    }
    if paint_caption_btn(
        ui,
        close_rect,
        "titlebar_close_btn",
        CaptionKind::Close,
        "Close",
    )
    .clicked()
    {
        ui.ctx().send_viewport_cmd(ViewportCommand::Close);
    }

    // 2. Left zone: Canonical Synaptix Hex Seal + Bold Brand Title + Version Switcher
    let cy = rect.center().y;
    let mut x = rect.left() + 14.0;
    emblems::paint_synaptix_hex_seal(ui, pos2(x + 10.5, cy), 10.5, ACCENT, false);
    x += 28.0;

    let syn_galley = ui.painter().layout_no_wrap(
        "SYNAPTIX".to_string(),
        theme::font_bold(12.0),
        TEXT_PRIMARY,
    );
    let syn_w = syn_galley.size().x;
    ui.painter().galley(
        pos2(x, cy - syn_galley.size().y * 0.5),
        syn_galley,
        TEXT_PRIMARY,
    );
    x += syn_w + 5.0;

    let std_galley = ui.painter().layout_no_wrap(
        "STUDIO".to_string(),
        theme::font_bold(10.5),
        ACCENT_TEXT,
    );
    let std_w = std_galley.size().x;
    ui.painter().galley(
        pos2(x, cy - std_galley.size().y * 0.5 + 0.4),
        std_galley,
        ACCENT_TEXT,
    );
    x += std_w + 14.0;

    // Subtle machined divider between brand mark and profile switcher
    ui.painter().line_segment(
        [pos2(x, cy - 8.0), pos2(x, cy + 8.0)],
        Stroke::new(hl.max(0.75), BORDER_LIGHT.gamma_multiply(0.7)),
    );
    x += 14.0;

    // 3. Recessed Machined Switcher: [ AoP 4.15 | RF 4.55 | Reforged Faith Online ]
    let well_h = 26.0;
    let well_y = cy - well_h * 0.5;
    let seg_widths: [f32; 3] = [70.0, 68.0, 146.0];
    let total_seg_w: f32 = seg_widths.iter().sum();
    let pad = 2.0;
    let well_rect = Rect::from_min_size(pos2(x, well_y), vec2(total_seg_w + pad * 2.0, well_h));
    emblems::paint_metallic_panel(
        ui.painter(),
        well_rect,
        BG_SIDEBAR_BOT,
        BG_SIDEBAR,
        BORDER,
        Color32::TRANSPARENT,
        5.0,
    );

    let mut seg_x = well_rect.left() + pad;
    for (idx, ver) in StudioVersion::ALL.iter().enumerate() {
        let seg_w = seg_widths[idx];
        let seg_rect = Rect::from_min_size(
            pos2(seg_x, well_y + pad),
            vec2(seg_w, well_h - pad * 2.0),
        );
        seg_x += seg_w;
        let active = active_version == *ver;
        let id_str = match ver {
            StudioVersion::Aop415 => "titlebar_ver_415",
            StudioVersion::Rf455 => "titlebar_ver_455",
            StudioVersion::RfoModern => "titlebar_ver_rfo_modern",
        };
        let seg_id = Id::unique(id_str);
        let resp = ui.interact(seg_rect, seg_id, Sense::click());
        if resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let hover_t = ui.ctx().animate_bool_with_time(seg_id, resp.hovered(), 0.14);
        let (dot_col, active_tint, active_fg) = match ver {
            StudioVersion::Aop415 => (ACCENT, ACCENT_TINT, ACCENT_TEXT),
            StudioVersion::Rf455 => (AMBER, AMBER_TINT, AMBER),
            StudioVersion::RfoModern => (SUCCESS, crate::theme::SUCCESS_DARK, SUCCESS),
        };

        if active {
            let thumb_base = lerp_color(BG_CARD, active_tint, 0.55);
            emblems::paint_metallic_panel(
                ui.painter(),
                seg_rect,
                shift_luma(thumb_base, 8),
                shift_luma(thumb_base, -5),
                dot_col.gamma_multiply(0.55),
                BEVEL_TOP,
                4.0,
            );
        } else if hover_t > 0.001 {
            let hover_bg = lerp_color(Color32::TRANSPARENT, BG_HOVER, hover_t * 0.75);
            ui.painter()
                .rect_filled(seg_rect, CornerRadius::same(4), hover_bg);
        }

        let fg = if active {
            active_fg
        } else {
            lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t)
        };
        let font = if active {
            theme::font_bold(10.5)
        } else {
            FontId::proportional(10.5)
        };
        let galley = ui.painter().layout_no_wrap(ver.label().to_string(), font, fg);
        let dot_r = 2.4;
        let gap = 5.0;
        let content_w = dot_r * 2.0 + gap + galley.size().x;
        let start_x = seg_rect.center().x - content_w * 0.5;
        let dot_pos = pos2(start_x + dot_r, seg_rect.center().y);

        if active {
            ui.painter().circle_filled(dot_pos, dot_r, dot_col);
        } else {
            ui.painter().circle_filled(
                dot_pos,
                2.0,
                lerp_color(TEXT_DIM, dot_col.gamma_multiply(0.75), hover_t),
            );
        }

        ui.painter().galley(
            pos2(
                start_x + dot_r * 2.0 + gap,
                seg_rect.center().y - galley.size().y * 0.5,
            ),
            galley,
            fg,
        );

        let folder_hint = if *ver == StudioVersion::RfoModern {
            "SynaptixData/".to_string()
        } else {
            format!("./Synaptix Studio/{}", ver.folder_name())
        };
        let tip = if active {
            format!("Active workspace profile: {} ({folder_hint})", ver.display_name())
        } else {
            format!(
                "Switch global workspace profile to {} ({folder_hint})",
                ver.display_name()
            )
        };
        let resp = resp.on_hover_text(tip);
        if resp.clicked() && !active {
            action = TitleBarAction::SwitchVersion(*ver);
        }
    }

    // 4. Right zone (left of window controls): Compact Clickable License Status Pill
    let (lic_col, lic_lbl) = if dev_unlocked {
        (ACCENT, "DEV ACCESS")
    } else {
        match led {
            LicenseLedState::Granted => (SUCCESS, "LICENSED"),
            LicenseLedState::Cached => (AMBER, "OFFLINE GRACE"),
            LicenseLedState::Checking => (AMBER, "VERIFYING"),
            LicenseLedState::Expired => (DANGER, "EXPIRED"),
            LicenseLedState::Unlicensed => (DANGER, "UNLICENSED"),
        }
    };
    let lic_galley = ui.painter().layout_no_wrap(
        lic_lbl.to_string(),
        theme::font_mono_bold(9.5),
        lic_col,
    );
    let lic_is_checking = !dev_unlocked && matches!(led, LicenseLedState::Checking);
    let lic_pill_w = 22.0 + lic_galley.size().x + 10.0;
    let lic_pill_h = 24.0;
    let lic_pill_right = rect.right() - controls_width - 12.0;
    let lic_pill_rect = Rect::from_min_size(
        pos2(lic_pill_right - lic_pill_w, cy - lic_pill_h * 0.5),
        vec2(lic_pill_w, lic_pill_h),
    );
    let lic_id = Id::unique("titlebar_license_pill");
    let lic_resp = ui
        .interact(lic_pill_rect, lic_id, Sense::click())
        .on_hover_text("Open SynaptixLicense Status & Device HWID");
    if lic_resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let lic_hov = ui
        .ctx()
        .animate_bool_with_time(lic_id.with("hov"), lic_resp.hovered(), 0.14);
    let lic_bg_top = lerp_color(BG_PANEL_SUB, BG_HOVER, lic_hov * 0.65);
    let lic_bg_bot = lerp_color(BG_SIDEBAR, BG_CARD, lic_hov * 0.55);
    let lic_bd = lerp_color(lic_col.gamma_multiply(0.32), lic_col.gamma_multiply(0.70), lic_hov);
    emblems::paint_metallic_panel(
        ui.painter(),
        lic_pill_rect,
        lic_bg_top,
        lic_bg_bot,
        lic_bd,
        BEVEL_TOP,
        4.5,
    );
    let lic_dot_pos = pos2(lic_pill_rect.left() + 11.5, cy);
    if lic_is_checking {
        emblems::paint_ether_crest(ui, lic_dot_pos, 5.5, lic_col, true, true);
    } else {
        ui.painter()
            .circle_filled(lic_dot_pos, 4.2, lic_col.gamma_multiply(0.22));
        ui.painter().circle_filled(lic_dot_pos, 2.4, lic_col);
    }
    ui.painter().galley(
        pos2(lic_pill_rect.left() + 21.0, cy - lic_galley.size().y * 0.5),
        lic_galley,
        lic_col,
    );
    if lic_resp.clicked() {
        action = TitleBarAction::OpenLicense;
    }

    // 5. Center zone: Recessed Command Palette Launcher Pill (Ctrl+K)
    let avail_left = well_rect.right() + 18.0;
    let avail_right = lic_pill_rect.left() - 18.0;
    let mut cmd_rect_opt: Option<Rect> = None;
    if avail_right - avail_left >= 220.0 {
        let cmd_w = (avail_right - avail_left).min(340.0);
        let cmd_h = 26.0;
        let ideal_cx = rect.center().x.clamp(
            avail_left + cmd_w * 0.5,
            avail_right - cmd_w * 0.5,
        );
        let cmd_rect = Rect::from_center_size(pos2(ideal_cx, cy), vec2(cmd_w, cmd_h));
        let cmd_id = Id::unique("titlebar_cmd_palette");
        let cmd_resp = ui
            .interact(cmd_rect, cmd_id, Sense::click())
            .on_hover_text("Open Command Palette & Quick Jump (Ctrl+K)");
        if cmd_resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let cmd_hov = ui
            .ctx()
            .animate_bool_with_time(cmd_id.with("hov"), cmd_resp.hovered(), 0.14);
        let cmd_top = lerp_color(BG_SIDEBAR_BOT, BG_PANEL_SUB, cmd_hov * 0.8);
        let cmd_bot = lerp_color(BG_SIDEBAR, BG_MAIN, cmd_hov * 0.55);
        let cmd_bd = lerp_color(BORDER, BORDER_HOVER, cmd_hov);
        emblems::paint_metallic_panel(
            ui.painter(),
            cmd_rect,
            cmd_top,
            cmd_bot,
            cmd_bd,
            Color32::TRANSPARENT,
            5.0,
        );
        let search_col = lerp_color(TEXT_MUTED, ACCENT_TEXT, cmd_hov);
        paint_icon(
            ui.painter(),
            pos2(cmd_rect.left() + 14.0, cy),
            12.5,
            StudioIcon::Search,
            search_col,
        );
        let placeholder_col = lerp_color(TEXT_MUTED, TEXT_SECONDARY, cmd_hov);
        let ph_galley = ui.painter().layout_no_wrap(
            "Search tables, files, commands...".to_string(),
            FontId::proportional(11.0),
            placeholder_col,
        );
        ui.painter().galley(
            pos2(cmd_rect.left() + 28.0, cy - ph_galley.size().y * 0.5),
            ph_galley,
            placeholder_col,
        );
        // Subtle recessed Ctrl+K keycap on the right of the pill
        let kbd_galley = ui.painter().layout_no_wrap(
            "Ctrl+K".to_string(),
            FontId::monospace(9.5),
            TEXT_MUTED,
        );
        let kbd_w = kbd_galley.size().x + 10.0;
        let kbd_rect = Rect::from_min_size(
            pos2(cmd_rect.right() - kbd_w - 5.0, cy - 8.5),
            vec2(kbd_w, 17.0),
        );
        ui.painter()
            .rect_filled(kbd_rect, CornerRadius::same(3), BG_CARD);
        ui.painter().rect_stroke(
            kbd_rect,
            CornerRadius::same(3),
            Stroke::new(hl.max(0.75), BORDER),
            StrokeKind::Inside,
        );
        ui.painter().galley(
            pos2(
                kbd_rect.center().x - kbd_galley.size().x * 0.5,
                cy - kbd_galley.size().y * 0.5,
            ),
            kbd_galley,
            TEXT_MUTED,
        );
        if cmd_resp.clicked() {
            action = TitleBarAction::OpenCommandPalette;
        }
        cmd_rect_opt = Some(cmd_rect);
    }

    // 6. Titlebar drag & double-click maximize zones (all empty spans outside interactive pills)
    let edge_inset = if is_maximized { 0.0 } else { 5.0 };
    let drag_spans: Vec<(f32, f32)> = if let Some(cmd_r) = cmd_rect_opt {
        vec![
            (well_rect.right() + 6.0, cmd_r.left() - 6.0),
            (cmd_r.right() + 6.0, lic_pill_rect.left() - 6.0),
        ]
    } else {
        vec![(well_rect.right() + 6.0, lic_pill_rect.left() - 6.0)]
    };
    for (idx, (dl, dr)) in drag_spans.into_iter().enumerate() {
        let dl = dl.max(rect.left() + edge_inset);
        if dr - dl < 8.0 {
            continue;
        }
        let drag_rect = Rect::from_min_max(pos2(dl, rect.top() + edge_inset), pos2(dr, rect.bottom()));
        let drag_resp = ui.interact(
            drag_rect,
            Id::unique("titlebar_drag").with(idx),
            Sense::click_and_drag(),
        );
        if drag_resp.double_clicked() {
            ui.ctx()
                .send_viewport_cmd(ViewportCommand::Maximized(!is_maximized));
        } else if drag_resp.drag_started_by(egui::PointerButton::Primary) {
            ui.ctx().send_viewport_cmd(ViewportCommand::StartDrag);
        }
    }

    action
}

fn paint_caption_btn(
    ui: &mut Ui,
    rect: Rect,
    id_str: &'static str,
    kind: CaptionKind,
    tooltip: &str,
) -> Response {
    let id = Id::unique(id_str);
    let resp = ui.interact(rect, id, Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui.ctx().animate_bool_with_time(id.with("hov"), resp.hovered(), 0.12);
    let is_close = matches!(kind, CaptionKind::Close);
    let target_bg = if is_close { DANGER_HOVER } else { BG_HOVER };
    let bg = if resp.is_pointer_button_down_on() {
        if is_close {
            DANGER
        } else {
            BG_ACTIVE
        }
    } else {
        lerp_color(Color32::TRANSPARENT, target_bg, hover_t)
    };
    let target_fg = if is_close { Color32::WHITE } else { TEXT_PRIMARY };
    let fg = lerp_color(TEXT_MUTED, target_fg, hover_t);

    let p = ui.painter();
    if bg != Color32::TRANSPARENT {
        p.rect_filled(rect, CornerRadius::ZERO, bg);
    }
    let c = rect.center();
    let stroke = Stroke::new(1.3, fg);

    match kind {
        CaptionKind::Minimize => {
            p.line_segment([pos2(c.x - 5.0, c.y + 0.5), pos2(c.x + 5.0, c.y + 0.5)], stroke);
        }
        CaptionKind::Maximize => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(9.5, 9.5)),
                CornerRadius::ZERO,
                stroke,
                StrokeKind::Middle,
            );
        }
        CaptionKind::Restore => {
            let front = Rect::from_center_size(pos2(c.x - 1.2, c.y + 1.2), vec2(7.5, 7.5));
            p.rect_stroke(front, CornerRadius::ZERO, stroke, StrokeKind::Middle);
            let bx0 = front.left() + 2.2;
            let by0 = front.top() - 2.4;
            let bx1 = front.right() + 2.4;
            let by1 = front.bottom() - 2.2;
            p.line_segment([pos2(bx0, front.top()), pos2(bx0, by0)], stroke);
            p.line_segment([pos2(bx0, by0), pos2(bx1, by0)], stroke);
            p.line_segment([pos2(bx1, by0), pos2(bx1, by1)], stroke);
            p.line_segment([pos2(front.right(), by1), pos2(bx1, by1)], stroke);
        }
        CaptionKind::Close => {
            let r = 4.5;
            p.line_segment([pos2(c.x - r, c.y - r), pos2(c.x + r, c.y + r)], stroke);
            p.line_segment([pos2(c.x + r, c.y - r), pos2(c.x - r, c.y + r)], stroke);
        }
    }

    resp.on_hover_text(tooltip)
}

fn lerp_color(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    let inv = 1.0 - t;
    Color32::from_rgba_premultiplied(
        (a.r() as f32 * inv + b.r() as f32 * t).round() as u8,
        (a.g() as f32 * inv + b.g() as f32 * t).round() as u8,
        (a.b() as f32 * inv + b.b() as f32 * t).round() as u8,
        (a.a() as f32 * inv + b.a() as f32 * t).round() as u8,
    )
}

fn shift_luma(c: Color32, delta: i16) -> Color32 {
    if c.a() == 0 {
        return c;
    }
    let adj = |v: u8| -> u8 { (v as i16 + delta).clamp(0, 255) as u8 };
    Color32::from_rgba_premultiplied(adj(c.r()), adj(c.g()), adj(c.b()), c.a())
}

fn paint_button_surface(
    p: &egui::Painter,
    rect: Rect,
    bg: Color32,
    border: Color32,
    bevel: Color32,
    radius: f32,
    press_t: f32,
) {
    if bg == Color32::TRANSPARENT {
        if border != Color32::TRANSPARENT {
            let r_u8 = radius.round().clamp(0.0, 255.0) as u8;
            p.rect_stroke(
                rect,
                CornerRadius::same(r_u8),
                Stroke::new(1.0, border),
                StrokeKind::Inside,
            );
        }
        return;
    }
    let top_delta = ((1.0 - press_t * 1.45) * 8.0).round() as i16;
    let bot_delta = ((press_t * 0.85 - 1.0) * 6.0).round() as i16;
    let top = shift_luma(bg, top_delta);
    let bot = shift_luma(bg, bot_delta);
    emblems::paint_metallic_panel(p, rect, top, bot, border, bevel, radius);
}

#[allow(dead_code)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum StudioIcon {
    FolderOpen,
    FileOpen,
    Save,
    Undo,
    Redo,
    Spreadsheet,
    Link,
    Sync,
    ShieldCheck,
    Search,
    Globe,
    Download,
    Command,
    Inspector,
    Copy,
    Paste,
    Plus,
    Duplicate,
    Trash,
    ExpandAll,
    CollapseAll,
    Cube,
    Users,
    Spark,
    Scroll,
    Store,
    MapPin,
    Layers,
    HelpCircle,
    Database,
    FileCode,
    Warning,
    Bug,
    Check,
    Close,
    ChevronDown,
    ArrowRight,
    ExternalLink,
    AutoFit,
    Reset,
    DensityComfy,
    DensityCompact,
    Upload,
    Replace,
    SpriteGrid,
    ContactSheet,
    ExpandHeight,
    FitWidth,
    CropBound,
    Settings,
    Refresh,
    Key,
    Info,
}

/// Maps each `StudioIcon` to its verified Unicode codepoint in bundled `assets/fonts/lucide.ttf`.
const fn lucide_glyph(icon: StudioIcon) -> &'static str {
    match icon {
        StudioIcon::FolderOpen => "\u{e247}",     // folder-open
        StudioIcon::FileOpen => "\u{e0c5}",       // file-input
        StudioIcon::Save => "\u{e14d}",           // save
        StudioIcon::Undo => "\u{e2a1}",           // undo-2
        StudioIcon::Redo => "\u{e2a0}",           // redo-2
        StudioIcon::Spreadsheet => "\u{e2f9}",    // table-2
        StudioIcon::Link => "\u{e103}",           // link-2
        StudioIcon::Sync => "\u{e145}",           // refresh-cw
        StudioIcon::ShieldCheck => "\u{e1ff}",    // shield-check
        StudioIcon::Search => "\u{e151}",         // search
        StudioIcon::Globe => "\u{e0e8}",          // globe
        StudioIcon::Download => "\u{e0b2}",       // download
        StudioIcon::Command => "\u{e09a}",        // command
        StudioIcon::Inspector => "\u{e431}",      // panel-right
        StudioIcon::Copy => "\u{e09e}",           // copy
        StudioIcon::Paste => "\u{e3e8}",          // clipboard-paste
        StudioIcon::Plus => "\u{e13d}",           // plus
        StudioIcon::Duplicate => "\u{e3fd}",      // copy-plus
        StudioIcon::Trash => "\u{e18e}",          // trash-2
        StudioIcon::ExpandAll => "\u{e211}",      // chevrons-up-down
        StudioIcon::CollapseAll => "\u{e228}",    // chevrons-down-up
        StudioIcon::Cube => "\u{e061}",           // box
        StudioIcon::Users => "\u{e1a4}",          // users
        StudioIcon::Spark => "\u{e412}",          // sparkles
        StudioIcon::Scroll => "\u{e45f}",         // scroll-text
        StudioIcon::Store => "\u{e3e4}",          // store
        StudioIcon::MapPin => "\u{e111}",         // map-pin
        StudioIcon::Layers => "\u{e529}",         // layers
        StudioIcon::HelpCircle => "\u{e082}",     // circle-help
        StudioIcon::Database => "\u{e0ad}",       // database
        StudioIcon::FileCode => "\u{e45e}",       // file-code-2
        StudioIcon::Warning => "\u{e193}",        // triangle-alert
        StudioIcon::Bug => "\u{e20c}",            // bug
        StudioIcon::Check => "\u{e06c}",          // check
        StudioIcon::Close => "\u{e1b2}",          // x
        StudioIcon::ChevronDown => "\u{e06d}",    // chevron-down
        StudioIcon::ArrowRight => "\u{e049}",     // arrow-right
        StudioIcon::ExternalLink => "\u{e0b9}",   // external-link
        StudioIcon::AutoFit => "\u{e1c6}",        // move-horizontal
        StudioIcon::Reset => "\u{e148}",          // rotate-ccw
        StudioIcon::DensityComfy => "\u{e58a}",   // rows-3
        StudioIcon::DensityCompact => "\u{e58b}", // rows-4
        StudioIcon::Upload => "\u{e19e}",         // upload
        StudioIcon::Replace => "\u{e24a}",        // arrow-left-right
        StudioIcon::SpriteGrid => "\u{e4ff}",     // grid-2x2
        StudioIcon::ContactSheet => "\u{e1c1}",   // layout-dashboard
        StudioIcon::ExpandHeight => "\u{e1c7}",   // move-vertical
        StudioIcon::FitWidth => "\u{e113}",       // maximize-2
        StudioIcon::CropBound => "\u{e0ab}",      // crop
        StudioIcon::Settings => "\u{e154}",       // settings
        StudioIcon::Refresh => "\u{e149}",        // rotate-cw
        StudioIcon::Key => "\u{e4a3}",            // key-round
        StudioIcon::Info => "\u{e0f9}",           // info
    }
}

/// Paints a razor-sharp 4K HiDPI Lucide vector icon glyph optically centered at `center`.
#[allow(dead_code)]
pub fn paint_icon(
    p: &egui::Painter,
    center: Pos2,
    size: f32,
    icon: StudioIcon,
    color: Color32,
) {
    let glyph = lucide_glyph(icon);
    let optical_sz = (size * 1.06).max(9.0);
    p.text(
        pos2(center.x.round(), (center.y + 0.25).round()),
        Align2::CENTER_CENTER,
        glyph,
        theme::font_icon(optical_sz),
        color,
    );
}

fn variant_palette(
    variant: ButtonVariant,
    enabled: bool,
    hover_t: f32,
    press_t: f32,
) -> (Color32, Color32, Color32, Color32) {
    if !enabled {
        return match variant {
            ButtonVariant::Ghost => (
                Color32::TRANSPARENT,
                Color32::TRANSPARENT,
                TEXT_DIM.gamma_multiply(0.70),
                Color32::TRANSPARENT,
            ),
            _ => (
                BG_PANEL_SUB,
                BORDER.gamma_multiply(0.55),
                TEXT_DIM.gamma_multiply(0.75),
                Color32::TRANSPARENT,
            ),
        };
    }

    let (rest_bg, hov_bg, prs_bg, rest_bd, hov_bd, rest_fg, hov_fg, bevel) = match variant {
        ButtonVariant::Secondary => (
            BG_BTN_ALT,
            BG_HOVER,
            BG_ACTIVE,
            BORDER,
            BORDER_HOVER,
            lerp_color(TEXT_SECONDARY, TEXT_PRIMARY, 0.55),
            TEXT_PRIMARY,
            BEVEL_TOP,
        ),
        ButtonVariant::Primary => (
            ACCENT,
            ACCENT_HOVER,
            ACCENT_SOLID,
            ACCENT_HOVER.gamma_multiply(0.85),
            ACCENT_TEXT,
            ON_ACCENT,
            ON_ACCENT,
            BEVEL_PRIMARY_TOP,
        ),
        ButtonVariant::Active => (
            ACCENT_TINT,
            lerp_color(ACCENT_TINT, BG_HOVER, 0.35),
            ACCENT_TINT,
            ACCENT.gamma_multiply(0.65),
            ACCENT_HOVER,
            ACCENT_TEXT,
            TEXT_PRIMARY,
            BEVEL_TOP,
        ),
        ButtonVariant::AccentSubtle => (
            lerp_color(BG_PANEL_SUB, ACCENT_TINT, 0.65),
            lerp_color(ACCENT_TINT, ACCENT_SOLID, 0.28),
            ACCENT_TINT,
            lerp_color(BORDER, ACCENT, 0.40),
            ACCENT,
            ACCENT_TEXT,
            TEXT_PRIMARY,
            BEVEL_TOP,
        ),
        ButtonVariant::Ghost => (
            Color32::TRANSPARENT,
            BG_HOVER,
            BG_ACTIVE,
            Color32::TRANSPARENT,
            BORDER.gamma_multiply(0.85),
            TEXT_SECONDARY,
            TEXT_PRIMARY,
            lerp_color(Color32::TRANSPARENT, BEVEL_TOP, hover_t),
        ),
        ButtonVariant::Danger => (
            DANGER_DARK,
            DANGER_HOVER,
            lerp_color(DANGER_DARK, DANGER_HOVER, 0.45),
            DANGER.gamma_multiply(0.45),
            DANGER,
            DANGER,
            Color32::WHITE,
            BEVEL_TOP,
        ),
    };

    let bg_hov = lerp_color(rest_bg, hov_bg, hover_t);
    let eff_bg = lerp_color(bg_hov, prs_bg, press_t);
    let eff_bd = lerp_color(rest_bd, hov_bd, hover_t);
    let eff_fg = lerp_color(rest_fg, hov_fg, hover_t);
    let eff_bevel = lerp_color(bevel, Color32::TRANSPARENT, press_t);
    (eff_bg, eff_bd, eff_fg, eff_bevel)
}

#[allow(clippy::too_many_arguments)]
fn studio_btn_impl(
    ui: &mut Ui,
    icon: Option<StudioIcon>,
    label: &str,
    variant: ButtonVariant,
    enabled: bool,
    height: f32,
    font_size: f32,
    pad_x: f32,
    icon_sz: f32,
    gap: f32,
) -> Response {
    let font_id = if matches!(variant, ButtonVariant::Primary) {
        theme::font_bold(font_size)
    } else {
        FontId::proportional(font_size)
    };
    let galley = if label.is_empty() {
        None
    } else {
        Some(ui.painter().layout_no_wrap(
            label.to_string(),
            font_id,
            TEXT_PRIMARY,
        ))
    };
    let text_w = galley.as_ref().map_or(0.0, |g| g.size().x);
    let inner_w = match (icon.is_some(), text_w > 0.0) {
        (true, true) => icon_sz + gap + text_w,
        (true, false) => icon_sz,
        (false, true) => text_w,
        (false, false) => 0.0,
    };
    let w = (pad_x * 2.0 + inner_w).max(height);
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, height), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.14);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.10);
    let y_off = press_t * 0.5;
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);

    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, eff_bevel, 4.5, press_t);

    let cy = rect.center().y + y_off;
    let mut x = rect.center().x - inner_w * 0.5;
    if let Some(ic) = icon {
        paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, ic, eff_fg);
        x += icon_sz + gap;
    }
    if let Some(g) = galley {
        p.galley_with_override_text_color(pos2(x, cy - g.size().y * 0.5), g, eff_fg);
    }

    resp
}

#[allow(dead_code)]
pub fn studio_btn(
    ui: &mut Ui,
    icon: Option<StudioIcon>,
    label: &str,
    variant: ButtonVariant,
    enabled: bool,
) -> Response {
    studio_btn_impl(ui, icon, label, variant, enabled, 27.0, 11.5, 9.5, 13.5, 6.0)
}

#[allow(dead_code)]
pub fn studio_compact_btn(
    ui: &mut Ui,
    icon: Option<StudioIcon>,
    label: &str,
    variant: ButtonVariant,
    enabled: bool,
) -> Response {
    studio_btn_impl(ui, icon, label, variant, enabled, 23.0, 10.8, 7.5, 12.0, 5.0)
}

#[allow(dead_code)]
pub fn studio_icon_btn(
    ui: &mut Ui,
    icon: StudioIcon,
    tooltip: &str,
    active: bool,
    framed: bool,
    enabled: bool,
    size: f32,
) -> Response {
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(size, size), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;

    let variant = if active {
        ButtonVariant::Active
    } else if framed {
        ButtonVariant::Secondary
    } else {
        ButtonVariant::Ghost
    };
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);

    let r_px = if size <= 22.0 { 4.0 } else { 4.5 };
    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, eff_bevel, r_px, press_t);

    let icon_sz = (size * 0.54).clamp(11.0, 15.5);
    paint_icon(
        p,
        pos2(rect.center().x, rect.center().y + y_off),
        icon_sz,
        icon,
        eff_fg,
    );

    if tooltip.is_empty() {
        resp
    } else {
        resp.on_hover_text(tooltip)
    }
}

#[allow(dead_code)]
pub fn studio_status_chip(
    ui: &mut Ui,
    icon: StudioIcon,
    label: &str,
    dot_color: Option<Color32>,
    enabled: bool,
) -> Response {
    let font_id = FontId::proportional(11.0);
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_string(), font_id, TEXT_PRIMARY);
    let pad_x = 8.5;
    let icon_sz = 13.0;
    let gap = 5.5;
    let dot_extra = if dot_color.is_some() { 6.0 + 5.0 } else { 0.0 };
    let w = pad_x * 2.0 + icon_sz + gap + galley.size().x + dot_extra;
    let h = 27.0;

    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;

    let (eff_bg, eff_bd, text_fg, icon_fg, bevel) = if !enabled {
        (
            BG_PANEL_SUB,
            BORDER.gamma_multiply(0.55),
            TEXT_DIM,
            TEXT_DIM,
            Color32::TRANSPARENT,
        )
    } else {
        let rest_bg = lerp_color(BG_PANEL_SUB, BG_CARD, 0.55);
        let bg = lerp_color(lerp_color(rest_bg, BG_HOVER, hover_t), BG_ACTIVE, press_t);
        let bd = lerp_color(BORDER, BORDER_HOVER, hover_t);
        let tfg = lerp_color(TEXT_SECONDARY, TEXT_PRIMARY, 0.65 + 0.35 * hover_t);
        let ifg = lerp_color(TEXT_MUTED, ACCENT_TEXT, hover_t * 0.75 + 0.15);
        (
            bg,
            bd,
            tfg,
            ifg,
            lerp_color(BEVEL_TOP, Color32::TRANSPARENT, press_t),
        )
    };

    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, bevel, 4.5, press_t);

    let cy = rect.center().y + y_off;
    let mut x = rect.left() + pad_x;
    paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, icon, icon_fg);
    x += icon_sz + gap;
    let tw = galley.size().x;
    let th = galley.size().y;
    p.galley_with_override_text_color(pos2(x, cy - th * 0.5), galley, text_fg);
    x += tw;

    if let Some(dot) = dot_color {
        let eff_dot = if enabled { dot } else { dot.gamma_multiply(0.45) };
        let dc = pos2(x + 5.5 + 2.5, cy);
        if enabled && eff_dot != TEXT_DIM {
            p.circle_filled(dc, 4.6, eff_dot.gamma_multiply(0.22));
        }
        p.circle_filled(dc, 2.5, eff_dot);
    }

    resp
}

#[allow(dead_code)]
pub fn studio_menu_btn<R>(
    ui: &mut Ui,
    icon: StudioIcon,
    label: &str,
    enabled: bool,
    add_contents: impl FnOnce(&mut Ui) -> R,
) -> Response {
    let font_id = FontId::proportional(11.5);
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_string(), font_id, TEXT_PRIMARY);
    let pad_x = 9.0;
    let icon_sz = 13.5;
    let gap = 5.5;
    let chev_gap = 4.5;
    let chev_sz = 10.5;
    let w = pad_x * 2.0 + icon_sz + gap + galley.size().x + chev_gap + chev_sz;
    let h = 27.0;

    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), sense);
    let popup_id = egui::Popup::default_response_id(&resp);
    let is_open = enabled && egui::Popup::is_id_open(ui.ctx(), popup_id);

    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;

    let variant = if is_open {
        ButtonVariant::Active
    } else {
        ButtonVariant::Ghost
    };
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);
    let chev_fg = if is_open {
        ACCENT_TEXT
    } else if !enabled {
        TEXT_DIM
    } else {
        lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t)
    };

    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, eff_bevel, 4.5, press_t);

    let cy = rect.center().y + y_off;
    let mut x = rect.left() + pad_x;
    paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, icon, eff_fg);
    x += icon_sz + gap;
    let tw = galley.size().x;
    let th = galley.size().y;
    p.galley_with_override_text_color(pos2(x, cy - th * 0.5), galley, eff_fg);
    x += tw + chev_gap;
    paint_icon(
        p,
        pos2(x + chev_sz * 0.5, cy + 0.5),
        chev_sz,
        StudioIcon::ChevronDown,
        chev_fg,
    );

    if enabled {
        let _ = egui::Popup::menu(&resp).gap(4.0).show(|ui| {
            ui.spacing_mut().button_padding = vec2(8.0, 4.0);
            ui.spacing_mut().item_spacing.y = 2.0;
            ui.set_min_width(176.0);
            add_contents(ui)
        });
    }

    resp
}

#[allow(dead_code)]
pub fn toolbar_divider(ui: &mut Ui, height: f32) {
    let h = height.max(12.0);
    let (rect, _) = ui.allocate_exact_size(vec2(9.0, h), Sense::hover());
    let cx = rect.center().x.round();
    let hl = emblems::hairline(ui.ctx());
    ui.painter().line_segment(
        [pos2(cx, rect.top() + 1.0), pos2(cx, rect.bottom() - 1.0)],
        Stroke::new(hl.max(0.75), BORDER_LIGHT.gamma_multiply(0.55)),
    );
}

/// Paints a crisp rotating chevron (`>` at `open_t = 0.0` to `v` at `open_t = 1.0`).
#[allow(dead_code)]
pub fn paint_animated_chevron(p: &egui::Painter, center: Pos2, open_t: f32, color: Color32) {
    let angle = open_t.clamp(0.0, 1.0) * std::f32::consts::FRAC_PI_2;
    let (sin_a, cos_a) = angle.sin_cos();
    let rot = |dx: f32, dy: f32| -> Pos2 {
        pos2(
            center.x + dx * cos_a - dy * sin_a,
            center.y + dx * sin_a + dy * cos_a,
        )
    };
    let pts = vec![rot(-1.7, -3.2), rot(1.9, 0.0), rot(-1.7, 3.2)];
    p.line(pts, Stroke::new(1.4, color));
}

#[allow(dead_code)]
pub fn icon_chip_btn(
    ui: &mut Ui,
    icon: StudioIcon,
    label: &str,
    fg: Color32,
    bg: Color32,
    border: Color32,
    enabled: bool,
) -> Response {
    let font_id = FontId::proportional(11.0);
    let galley = ui.painter().layout_no_wrap(label.to_string(), font_id, fg);
    let icon_sz = 12.5;
    let pad_x = 7.5;
    let gap = 4.5;
    let w = pad_x * 2.0 + icon_sz + gap + galley.size().x;
    let h = 25.0;
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;

    let (eff_bg, eff_bd, eff_fg, bevel) = if !enabled {
        (
            bg.gamma_multiply(0.55),
            border.gamma_multiply(0.55),
            fg.gamma_multiply(0.42),
            Color32::TRANSPARENT,
        )
    } else {
        let is_primary = bg == ACCENT_SOLID;
        let hover_bg = if is_primary { ACCENT_HOVER } else { BG_HOVER };
        let hover_bd = if border == Color32::TRANSPARENT {
            Color32::TRANSPARENT
        } else {
            BORDER_HOVER
        };
        let hover_fg = if fg == ACCENT { ACCENT_HOVER } else { TEXT_PRIMARY };
        let base_bevel = if is_primary { BEVEL_PRIMARY_TOP } else { BEVEL_TOP };
        (
            lerp_color(lerp_color(bg, hover_bg, hover_t), BG_ACTIVE, press_t * 0.5),
            lerp_color(border, hover_bd, hover_t),
            lerp_color(fg, hover_fg, hover_t),
            lerp_color(base_bevel, Color32::TRANSPARENT, press_t),
        )
    };

    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, bevel, 4.5, press_t);

    let cy = rect.center().y + y_off;
    let icon_center = pos2(rect.left() + pad_x + icon_sz * 0.5, cy);
    paint_icon(p, icon_center, icon_sz, icon, eff_fg);
    let text_pos = pos2(
        rect.left() + pad_x + icon_sz + gap,
        cy - galley.size().y * 0.5,
    );
    p.galley(text_pos, galley, eff_fg);

    resp
}

#[allow(dead_code)]
pub fn icon_only_btn(
    ui: &mut Ui,
    icon: StudioIcon,
    tooltip: &str,
    fg: Color32,
    size: f32,
) -> Response {
    let (rect, resp) = ui.allocate_exact_size(vec2(size, size), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), resp.hovered(), 0.12);
    let press_t = ui.ctx().animate_bool_with_time(
        resp.id.with("prs"),
        resp.is_pointer_button_down_on(),
        0.12,
    );
    let y_off = press_t * 0.5;
    let eff_bg = lerp_color(
        lerp_color(Color32::TRANSPARENT, BG_HOVER, hover_t),
        BG_ACTIVE,
        press_t,
    );
    let eff_bd = lerp_color(Color32::TRANSPARENT, BORDER, hover_t);
    let hover_fg = if fg == ACCENT { ACCENT_HOVER } else { TEXT_PRIMARY };
    let eff_fg = lerp_color(fg, hover_fg, hover_t);

    let p = ui.painter();
    if hover_t > 0.001 {
        let bevel = lerp_color(Color32::TRANSPARENT, BEVEL_TOP, hover_t * (1.0 - press_t));
        paint_button_surface(p, rect, eff_bg, eff_bd, bevel, 4.0, press_t);
    }
    paint_icon(
        p,
        pos2(rect.center().x, rect.center().y + y_off),
        (size * 0.56).clamp(11.0, 16.0),
        icon,
        eff_fg,
    );
    resp.on_hover_text(tooltip)
}

/// Paints a crisp vector disclosure triangle (down when expanded, right when collapsed).
#[allow(dead_code)]
pub fn paint_disclosure_triangle(
    p: &egui::Painter,
    center: Pos2,
    expanded: bool,
    color: Color32,
) {
    let pts = if expanded {
        vec![
            pos2(center.x - 3.8, center.y - 1.8),
            pos2(center.x + 3.8, center.y - 1.8),
            pos2(center.x, center.y + 2.8),
        ]
    } else {
        vec![
            pos2(center.x - 1.8, center.y - 3.8),
            pos2(center.x + 2.8, center.y),
            pos2(center.x - 1.8, center.y + 3.8),
        ]
    };
    p.add(Shape::convex_polygon(pts, color, Stroke::NONE));
}

/// Paints a crisp vector checkmark inside a checkbox or badge.
#[allow(dead_code)]
pub fn paint_checkmark(p: &egui::Painter, center: Pos2, color: Color32) {
    let stroke = Stroke::new(1.7, color);
    p.line_segment(
        [
            pos2(center.x - 3.2, center.y + 0.2),
            pos2(center.x - 0.8, center.y + 2.6),
        ],
        stroke,
    );
    p.line_segment(
        [
            pos2(center.x - 0.8, center.y + 2.6),
            pos2(center.x + 3.4, center.y - 2.4),
        ],
        stroke,
    );
}

/// Renders a hoverable 22x22 vector 'X' close button for modals.
pub fn modal_close_btn(ui: &mut Ui, _id_str: &'static str) -> Response {
    let (rect, resp) = ui.allocate_exact_size(vec2(22.0, 22.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), resp.hovered(), 0.12);
    if hover_t > 0.001 {
        let bg = lerp_color(Color32::TRANSPARENT, DANGER_DARK, hover_t);
        let bd = lerp_color(Color32::TRANSPARENT, DANGER.gamma_multiply(0.55), hover_t);
        ui.painter().rect_filled(rect, CornerRadius::same(5), bg);
        ui.painter().rect_stroke(
            rect,
            CornerRadius::same(5),
            Stroke::new(1.0, bd),
            StrokeKind::Inside,
        );
    }
    let col = lerp_color(TEXT_MUTED, DANGER, hover_t);
    paint_icon(ui.painter(), rect.center(), 11.5, StudioIcon::Close, col);
    resp
}

pub enum SidebarClick {
    None,
    Switch(ActiveModule),
    OpenLicense,
    OpenAbout,
}

pub fn draw_sidebar(
    ui: &mut Ui,
    active: ActiveModule,
    active_version: StudioVersion,
    led: LicenseLedState,
    dev_unlocked: bool,
) -> SidebarClick {
    let mut action = SidebarClick::None;
    let panel_rect = ui.max_rect();
    let hl = emblems::hairline(ui.ctx());
    emblems::paint_vertical_gradient(ui.painter(), panel_rect, BG_SIDEBAR_TOP, BG_SIDEBAR_BOT);
    ui.painter().line_segment(
        [
            pos2(panel_rect.right() - hl * 0.5, panel_rect.top()),
            pos2(panel_rect.right() - hl * 0.5, panel_rect.bottom()),
        ],
        Stroke::new(hl.max(0.75), BORDER),
    );

    let (lic_dot, lic_tip) = if dev_unlocked {
        (ACCENT, "License — Developer Access Active")
    } else {
        match led {
            LicenseLedState::Granted => (SUCCESS, "License — Granted"),
            LicenseLedState::Cached => (AMBER, "License — Offline Grace"),
            LicenseLedState::Checking => (AMBER, "License — Verifying..."),
            LicenseLedState::Expired => (DANGER, "License — Expired"),
            LicenseLedState::Unlicensed => (DANGER, "License — Unlicensed"),
        }
    };

    let is_rfo = active_version == StudioVersion::RfoModern;
    let parser_tip = if is_rfo {
        "Parser — Canonical JSONL Tables & Strings (SynaptixData)"
    } else {
        "ParserStudio — EDF / DAT Workbench"
    };
    let sprite_tip = if is_rfo {
        "Sprite — Lossless PNG / WebP Atlas Studio (SynaptixData)"
    } else {
        "SpriteStudio — SPR / DDS / 3D Stage"
    };

    ui.vertical_centered(|ui| {
        ui.add_space(12.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Docs,
            "Docs",
            "Docs — Reforged Faith Online & Studio Reference",
            active == ActiveModule::Docs,
            None,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::Docs);
        }
        ui.add_space(6.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Parser,
            "Parser",
            parser_tip,
            active == ActiveModule::ParserStudio,
            None,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::ParserStudio);
        }
        ui.add_space(6.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Sprite,
            "Sprite",
            sprite_tip,
            active == ActiveModule::SpriteStudio,
            None,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::SpriteStudio);
        }
        if is_rfo {
            ui.add_space(6.0);
            if sidebar_icon_btn(
                ui,
                SidebarIconKind::Build,
                "Build",
                "Build — Validation, Compile (dist/) & Legacy Import",
                active == ActiveModule::Pipeline,
                None,
            )
            .clicked()
            {
                action = SidebarClick::Switch(ActiveModule::Pipeline);
            }
        }

        let bottom_reserve = 112.0;
        let rem = (ui.available_height() - bottom_reserve).max(0.0);
        ui.add_space(rem);

        let (sep_rect, _) = ui.allocate_exact_size(vec2(32.0, 1.0), Sense::hover());
        ui.painter()
            .rect_filled(sep_rect, CornerRadius::ZERO, BORDER);
        ui.add_space(8.0);

        if sidebar_icon_btn(
            ui,
            SidebarIconKind::License,
            "",
            lic_tip,
            false,
            Some(lic_dot),
        )
        .clicked()
        {
            action = SidebarClick::OpenLicense;
        }
        ui.add_space(4.0);
        if sidebar_icon_btn(ui, SidebarIconKind::About, "", "About Synaptix Studio", false, None)
            .clicked()
        {
            action = SidebarClick::OpenAbout;
        }
    });

    action
}

#[derive(Clone, Copy)]
enum SidebarIconKind {
    Docs,
    Parser,
    Sprite,
    Build,
    License,
    About,
}

fn sidebar_icon_btn(
    ui: &mut Ui,
    kind: SidebarIconKind,
    micro_label: &str,
    tooltip: &str,
    active: bool,
    status_pip: Option<Color32>,
) -> Response {
    let is_module = !micro_label.is_empty();
    let tile_h = if is_module { 50.0 } else { 38.0 };
    let (rect, resp) = ui.allocate_exact_size(vec2(62.0, tile_h), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let btn_rect = if is_module {
        Rect::from_center_size(rect.center(), vec2(48.0, 46.0))
    } else {
        Rect::from_center_size(rect.center(), vec2(38.0, 34.0))
    };
    let active_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("act"), active, 0.16);
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), resp.hovered(), 0.14);
    let press_t = ui.ctx().animate_bool_with_time(
        resp.id.with("prs"),
        resp.is_pointer_button_down_on(),
        0.10,
    );
    let y_off = press_t * 0.5;

    let p = ui.painter();
    let vis_t = active_t.max(hover_t);
    if vis_t > 0.001 {
        let base_bg = lerp_color(
            lerp_color(Color32::TRANSPARENT, BG_HOVER.gamma_multiply(0.75), hover_t),
            ACCENT_TINT,
            active_t,
        );
        let base_bd = lerp_color(
            lerp_color(Color32::TRANSPARENT, BORDER_LIGHT.gamma_multiply(0.70), hover_t),
            ACCENT.gamma_multiply(0.50),
            active_t,
        );
        let bevel = lerp_color(Color32::TRANSPARENT, BEVEL_TOP, vis_t * (1.0 - press_t));
        paint_button_surface(p, btn_rect, base_bg, base_bd, bevel, 6.0, press_t);
    }

    // Crisp 2.5px surgical teal left active rail indicator
    if active_t > 0.01 {
        let rail_h = 24.0 * active_t;
        let rail_y = rect.center().y - rail_h * 0.5;
        let rail = Rect::from_min_size(pos2(rect.left(), rail_y), vec2(2.5, rail_h));
        p.rect_filled(rail, CornerRadius::same(1), ACCENT.gamma_multiply(active_t));
    }

    let rest_col = lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t);
    let color = lerp_color(rest_col, ACCENT_TEXT, active_t);
    let icon_cy = if is_module {
        btn_rect.top() + 17.5 + y_off
    } else {
        btn_rect.center().y + y_off
    };
    let c = pos2(btn_rect.center().x, icon_cy);
    let duotone_fill = lerp_color(
        color.gamma_multiply(0.10),
        ACCENT.gamma_multiply(0.26),
        active_t,
    );
    let stroke = Stroke::new(1.5, color);

    match kind {
        SidebarIconKind::Docs => {
            // Custom 2-layer duotone studio manual / blueprint icon
            let page = Rect::from_center_size(c, vec2(15.0, 17.5));
            p.rect_filled(page, CornerRadius::same(2), duotone_fill);
            p.rect_stroke(page, CornerRadius::same(2), stroke, StrokeKind::Middle);
            let spine_x = page.left() + 3.6;
            p.line_segment(
                [pos2(spine_x, page.top() + 0.5), pos2(spine_x, page.bottom() - 0.5)],
                Stroke::new(1.2, color.gamma_multiply(0.75)),
            );
            for (i, ry) in [page.top() + 5.2, page.top() + 9.0, page.top() + 12.6]
                .into_iter()
                .enumerate()
            {
                let rx1 = if i == 2 {
                    page.right() - 4.2
                } else {
                    page.right() - 2.6
                };
                p.line_segment(
                    [pos2(spine_x + 2.4, ry), pos2(rx1, ry)],
                    Stroke::new(1.3, color.gamma_multiply(0.9)),
                );
            }
        }
        SidebarIconKind::Parser => {
            // Custom 2-layer duotone structured binary database table icon
            let outer = Rect::from_center_size(c, vec2(17.5, 16.0));
            let hy = outer.top() + 5.0;
            let header_rect =
                Rect::from_min_max(outer.min, pos2(outer.right(), hy));
            p.rect_filled(header_rect, CornerRadius::same(2), duotone_fill);
            p.rect_stroke(outer, CornerRadius::same(2), stroke, StrokeKind::Middle);
            p.line_segment([pos2(outer.left(), hy), pos2(outer.right(), hy)], stroke);
            let kx = outer.left() + 5.6;
            p.line_segment(
                [pos2(kx, hy), pos2(kx, outer.bottom())],
                Stroke::new(1.25, color.gamma_multiply(0.8)),
            );
            for ry in [hy + 3.8, hy + 7.6] {
                p.line_segment(
                    [pos2(kx + 2.5, ry), pos2(outer.right() - 2.5, ry)],
                    Stroke::new(1.3, color.gamma_multiply(0.9)),
                );
            }
            p.circle_filled(pos2(outer.left() + 2.8, outer.top() + 2.5), 1.15, color);
        }
        SidebarIconKind::Sprite => {
            // Custom 2-layer duotone 2x2 atlas + optical corner reticle icon
            let inner = Rect::from_center_size(c, vec2(13.5, 13.5));
            p.rect_filled(
                Rect::from_min_max(
                    pos2(inner.left() + 1.2, inner.top() + 1.2),
                    pos2(c.x - 0.6, c.y - 0.6),
                ),
                CornerRadius::ZERO,
                lerp_color(color.gamma_multiply(0.24), ACCENT.gamma_multiply(0.55), active_t),
            );
            p.rect_filled(
                Rect::from_min_max(
                    pos2(c.x + 0.6, c.y + 0.6),
                    pos2(inner.right() - 1.2, inner.bottom() - 1.2),
                ),
                CornerRadius::ZERO,
                duotone_fill,
            );
            p.rect_stroke(inner, CornerRadius::same(2), stroke, StrokeKind::Middle);
            p.line_segment([pos2(c.x, inner.top()), pos2(c.x, inner.bottom())], stroke);
            p.line_segment([pos2(inner.left(), c.y), pos2(inner.right(), c.y)], stroke);
            let r = 9.4;
            let k = 2.8;
            let ret_st = Stroke::new(1.25, color.gamma_multiply(0.8));
            p.line(vec![pos2(c.x - r, c.y - r + k), pos2(c.x - r, c.y - r), pos2(c.x - r + k, c.y - r)], ret_st);
            p.line(vec![pos2(c.x + r - k, c.y - r), pos2(c.x + r, c.y - r), pos2(c.x + r, c.y - r + k)], ret_st);
            p.line(vec![pos2(c.x - r, c.y + r - k), pos2(c.x - r, c.y + r), pos2(c.x - r + k, c.y + r)], ret_st);
            p.line(vec![pos2(c.x + r - k, c.y + r), pos2(c.x + r, c.y + r), pos2(c.x + r, c.y + r - k)], ret_st);
        }
        SidebarIconKind::Build => {
            // Custom 2-layer duotone stacked package / pipeline layers icon
            let top = vec![
                pos2(c.x, c.y - 7.8),
                pos2(c.x + 8.5, c.y - 3.4),
                pos2(c.x, c.y + 1.0),
                pos2(c.x - 8.5, c.y - 3.4),
            ];
            p.add(Shape::convex_polygon(
                top.clone(),
                lerp_color(color.gamma_multiply(0.18), ACCENT.gamma_multiply(0.38), active_t),
                Stroke::NONE,
            ));
            p.add(Shape::closed_line(top, stroke));
            let mid_st = Stroke::new(1.4, color.gamma_multiply(0.9));
            p.line(
                vec![
                    pos2(c.x - 8.5, c.y + 0.6),
                    pos2(c.x, c.y + 5.0),
                    pos2(c.x + 8.5, c.y + 0.6),
                ],
                mid_st,
            );
            p.line(
                vec![
                    pos2(c.x - 8.5, c.y + 4.4),
                    pos2(c.x, c.y + 8.8),
                    pos2(c.x + 8.5, c.y + 4.4),
                ],
                Stroke::new(1.3, color.gamma_multiply(0.75)),
            );
        }
        SidebarIconKind::License => {
            paint_icon(p, c, 16.5, StudioIcon::Key, color);
        }
        SidebarIconKind::About => {
            paint_icon(p, c, 16.5, StudioIcon::Info, color);
        }
    }

    if is_module {
        let lbl_font = if active {
            theme::font_bold(9.5)
        } else {
            FontId::proportional(9.5)
        };
        let lbl_col = lerp_color(
            lerp_color(TEXT_MUTED, TEXT_SECONDARY, hover_t),
            ACCENT_TEXT,
            active_t,
        );
        p.text(
            pos2(btn_rect.center().x, btn_rect.bottom() - 8.5 + y_off),
            Align2::CENTER_CENTER,
            micro_label,
            lbl_font,
            lbl_col,
        );
    }

    if let Some(pip_col) = status_pip {
        let pip_pos = pos2(btn_rect.right() - 6.0, btn_rect.bottom() - 6.0);
        p.circle_filled(pip_pos, 3.8, BG_SIDEBAR_BOT);
        p.circle_filled(pip_pos, 2.5, pip_col);
    }

    resp.on_hover_text(tooltip)
}

pub fn draw_status_bar(
    ui: &mut Ui,
    led: LicenseLedState,
    status_msg: &str,
    ui_scale: f32,
) -> Option<f32> {
    let mut new_scale = None;
    let rect = ui.max_rect();
    let hl = emblems::hairline(ui.ctx());
    let is_maximized = ui.ctx().input(|i| i.viewport().maximized.unwrap_or(false));
    {
        let p = ui.painter();
        emblems::paint_vertical_gradient(p, rect, BG_FOOTER_TOP, BG_FOOTER_BOT);
        p.line_segment(
            [
                pos2(rect.left(), rect.top() + hl * 0.5),
                pos2(rect.right(), rect.top() + hl * 0.5),
            ],
            Stroke::new(hl.max(0.75), BORDER),
        );
        p.line_segment(
            [
                pos2(rect.left(), rect.top() + 1.5),
                pos2(rect.right(), rect.top() + 1.5),
            ],
            Stroke::new(hl, BEVEL_TOP),
        );
    }

    let (badge_col, badge_text) = match led {
        LicenseLedState::Granted => (ACCENT, "GRANTED"),
        LicenseLedState::Cached => (AMBER, "OFFLINE GRACE"),
        LicenseLedState::Checking => (AMBER, "VERIFYING"),
        LicenseLedState::Expired => (DANGER, "EXPIRED"),
        LicenseLedState::Unlicensed => (DANGER, "UNLICENSED"),
    };

    let cy = rect.center().y;
    let badge_galley = ui.painter().layout_no_wrap(
        badge_text.to_string(),
        theme::font_mono_bold(9.5),
        badge_col,
    );
    let is_checking = matches!(led, LicenseLedState::Checking);
    let lead_w = if is_checking { 23.0 } else { 20.0 };
    let pill_w = lead_w + badge_galley.size().x + 9.0;
    let pill_rect = Rect::from_min_size(pos2(rect.left() + 10.0, cy - 9.5), vec2(pill_w, 19.0));
    emblems::paint_metallic_panel(
        ui.painter(),
        pill_rect,
        BG_MAIN,
        BG_PANEL_SUB,
        badge_col.gamma_multiply(0.38),
        BEVEL_TOP,
        4.0,
    );

    let dot_pos = pos2(pill_rect.left() + 11.0, cy);
    if is_checking {
        emblems::paint_ether_crest(ui, dot_pos, 5.8, badge_col, true, true);
    } else {
        ui.painter().circle_filled(dot_pos, 2.6, badge_col);
    }
    ui.painter().galley(
        pos2(pill_rect.left() + lead_w, cy - badge_galley.size().y * 0.5),
        badge_galley,
        badge_col,
    );

    // Bottom-right window resize grip (18px)
    let grip_rect = Rect::from_min_max(
        pos2(rect.right() - 20.0, rect.top() + 2.0),
        pos2(rect.right() - 2.0, rect.bottom() - 2.0),
    );
    let grip_hovered = if !is_maximized {
        let grip_resp = ui.interact(
            grip_rect,
            Id::unique("statusbar_resize_grip"),
            Sense::click_and_drag(),
        );
        if grip_resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::ResizeNwSe);
        }
        if grip_resp.is_pointer_button_down_on() {
            ui.ctx()
                .send_viewport_cmd(ViewportCommand::BeginResize(ResizeDirection::SouthEast));
        }
        grip_resp.hovered()
    } else {
        false
    };

    let grip_col = if grip_hovered { ACCENT } else { TEXT_DIM };
    let gx = rect.right() - 5.0;
    let gy = rect.bottom() - 5.0;
    for d in [3.0, 6.5, 10.0] {
        ui.painter().line_segment(
            [pos2(gx - d, gy), pos2(gx, gy - d)],
            Stroke::new(1.15, grip_col),
        );
    }

    let mut rx = rect.right() - 28.0;
    let ver_g = ui
        .painter()
        .layout_no_wrap("v3.0".to_string(), FontId::monospace(9.5), TEXT_DIM);
    rx -= ver_g.size().x;
    ui.painter()
        .galley(pos2(rx, cy - ver_g.size().y * 0.5), ver_g, TEXT_DIM);
    rx -= 6.0;

    let std_g = ui.painter().layout_no_wrap(
        "STUDIO".to_string(),
        FontId::proportional(9.5),
        TEXT_MUTED,
    );
    rx -= std_g.size().x;
    ui.painter()
        .galley(pos2(rx, cy - std_g.size().y * 0.5), std_g, TEXT_MUTED);
    rx -= 5.0;

    let syn_g = ui.painter().layout_no_wrap(
        "SYNAPTIX".to_string(),
        FontId::proportional(10.5),
        ACCENT_TEXT,
    );
    rx -= syn_g.size().x;
    ui.painter()
        .galley(pos2(rx, cy - syn_g.size().y * 0.5), syn_g, ACCENT_TEXT);
    rx -= 10.0;

    // Hairline divider before UI zoom control
    ui.painter().line_segment(
        [pos2(rx, cy - 6.0), pos2(rx, cy + 6.0)],
        Stroke::new(hl.max(0.75), BORDER),
    );
    rx -= 10.0;

    // Compact clickable tabular monospace UI Zoom indicator (click cycles, right-click resets to 100%)
    let zoom_pct = (ui_scale * 100.0).round() as u32;
    let zoom_label = format!("{zoom_pct}%");
    let zoom_w = 44.0;
    let zoom_rect = Rect::from_min_size(pos2(rx - zoom_w, cy - 9.0), vec2(zoom_w, 18.0));
    let zoom_id = Id::unique("statusbar_ui_zoom");
    let zoom_resp = ui.interact(zoom_rect, zoom_id, Sense::click());
    if zoom_resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let zoom_hov = ui
        .ctx()
        .animate_bool_with_time(zoom_id.with("hov"), zoom_resp.hovered(), 0.14);
    let is_custom_scale = (ui_scale - 1.0).abs() > 0.005;
    if zoom_hov > 0.001 || is_custom_scale {
        let z_bg = if is_custom_scale {
            lerp_color(ACCENT_TINT, BG_HOVER, zoom_hov * 0.45)
        } else {
            lerp_color(Color32::TRANSPARENT, BG_BTN_ALT, zoom_hov)
        };
        let z_bd = if is_custom_scale {
            ACCENT.gamma_multiply(0.45 + 0.30 * zoom_hov)
        } else {
            lerp_color(Color32::TRANSPARENT, BORDER_LIGHT, zoom_hov)
        };
        emblems::paint_metallic_panel(
            ui.painter(),
            zoom_rect,
            shift_luma(z_bg, 6),
            shift_luma(z_bg, -4),
            z_bd,
            lerp_color(Color32::TRANSPARENT, BEVEL_TOP, zoom_hov.max(if is_custom_scale { 0.7 } else { 0.0 })),
            4.0,
        );
    }
    let zoom_fg = if is_custom_scale {
        ACCENT_TEXT
    } else {
        lerp_color(TEXT_MUTED, TEXT_PRIMARY, zoom_hov)
    };
    let zoom_galley = ui
        .painter()
        .layout_no_wrap(zoom_label, FontId::monospace(9.5), zoom_fg);
    ui.painter().galley(
        pos2(
            zoom_rect.center().x - zoom_galley.size().x * 0.5,
            zoom_rect.center().y - zoom_galley.size().y * 0.5,
        ),
        zoom_galley,
        zoom_fg,
    );
    let zoom_resp = zoom_resp.on_hover_text(format!(
        "UI Scale: {zoom_pct}% — Click to cycle, right-click to reset (Ctrl +/- / Ctrl 0)"
    ));
    if zoom_resp.secondary_clicked() {
        new_scale = Some(1.0);
    } else if zoom_resp.clicked() {
        const PRESETS: [f32; 5] = [0.90, 1.00, 1.10, 1.25, 1.40];
        let next = PRESETS
            .iter()
            .copied()
            .find(|&p| p > ui_scale + 0.02)
            .unwrap_or(PRESETS[0]);
        new_scale = Some(next);
    }
    rx = zoom_rect.left() - 10.0;

    // Clipped status message so long paths never collide with right-hand controls
    let status_left = pill_rect.right() + 10.0;
    if rx > status_left + 16.0 {
        let clip = Rect::from_min_max(pos2(status_left, rect.top()), pos2(rx, rect.bottom()));
        let clean_status = theme::pretty_path(status_msg);
        ui.painter().with_clip_rect(clip).text(
            pos2(status_left, cy),
            Align2::LEFT_CENTER,
            &clean_status,
            FontId::proportional(10.5),
            TEXT_SECONDARY,
        );
    }

    new_scale
}

/// Shared horizontal locale selector bar with Save button. Returns `(selection_changed, save_clicked)`.
pub fn draw_locale_bar(ui: &mut Ui, selected: &mut Vec<String>) -> (bool, bool) {
    let mut changed = false;
    let mut saved = false;

    egui::Frame::new()
        .fill(BG_PANEL_SUB)
        .stroke(Stroke::new(1.0, BORDER))
        .inner_margin(egui::Margin::symmetric(14, 6))
        .show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = 10.0;
                let (ic_r, _) = ui.allocate_exact_size(vec2(14.0, 14.0), Sense::hover());
                paint_icon(ui.painter(), ic_r.center(), 13.0, StudioIcon::Globe, ACCENT_TEXT);
                ui.label(
                    RichText::new("LOCALE")
                        .color(TEXT_MUTED)
                        .size(10.0)
                        .strong(),
                );

                for &loc in SUPPORTED_LOCALES {
                    let mut checked = selected.iter().any(|s| s == loc);
                    let was_checked = checked;
                    let label = loc.to_ascii_uppercase();
                    if ui
                        .checkbox(
                            &mut checked,
                            RichText::new(label)
                                .size(10.5)
                                .color(if was_checked { ACCENT_TEXT } else { TEXT_SECONDARY }),
                        )
                        .changed()
                    {
                        if checked && !selected.iter().any(|s| s == loc) {
                            selected.push(loc.to_string());
                        } else if !checked {
                            selected.retain(|s| s != loc);
                        }
                        changed = true;
                    }
                }

                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    let btn = studio_compact_btn(
                        ui,
                        Some(StudioIcon::Save),
                        "Save Locales",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .on_hover_text("Save Locale Settings");
                    if btn.clicked() {
                        saved = true;
                    }
                });
            });
        });

    (changed, saved)
}

#[allow(dead_code)]
#[derive(Clone, Copy)]
pub enum SmallBtnIcon {
    Refresh,
    Config(bool),
    Save,
}

#[allow(dead_code)]
pub fn small_square_icon_btn(ui: &mut Ui, icon: SmallBtnIcon, tooltip: &str) -> Response {
    let (active, mapped) = match icon {
        SmallBtnIcon::Refresh => (false, StudioIcon::Refresh),
        SmallBtnIcon::Config(open) => (open, StudioIcon::Settings),
        SmallBtnIcon::Save => (false, StudioIcon::Save),
    };
    studio_icon_btn(ui, mapped, tooltip, active, true, true, 22.0)
}

#[allow(dead_code)]
#[derive(Clone, Copy)]
pub enum ToolBtnKind {
    Open,
    SaveAs,
    ExportPng,
    Replace,
    ExportIcon,
    Original,
    Fit,
    ShowIndex,
}

#[allow(dead_code)]
pub fn tool_icon_btn(
    ui: &mut Ui,
    kind: ToolBtnKind,
    tooltip: &str,
    size: f32,
    checked: bool,
    enabled: bool,
) -> Response {
    let sense = if enabled { Sense::click() } else { Sense::hover() };
    let (rect, resp) = ui.allocate_exact_size(vec2(size, size), sense);
    let hovered = enabled && resp.hovered();
    let pressed = enabled && resp.is_pointer_button_down_on();
    if hovered {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;

    let variant = if checked {
        ButtonVariant::Active
    } else {
        ButtonVariant::Secondary
    };
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);

    let p = ui.painter();
    paint_button_surface(p, rect, eff_bg, eff_bd, eff_bevel, 4.5, press_t);

    let c = pos2(rect.center().x, rect.center().y + y_off);
    let icon_sz = (size * 0.52).clamp(12.0, 15.5);
    match kind {
        ToolBtnKind::Original => {
            p.text(
                c,
                Align2::CENTER_CENTER,
                "1:1",
                FontId::monospace(9.5),
                eff_fg,
            );
        }
        ToolBtnKind::ShowIndex => {
            p.text(
                c,
                Align2::CENTER_CENTER,
                "#",
                FontId::monospace(11.5),
                eff_fg,
            );
        }
        ToolBtnKind::Fit => paint_icon(p, c, icon_sz, StudioIcon::FitWidth, eff_fg),
        ToolBtnKind::Open => paint_icon(p, c, icon_sz, StudioIcon::FolderOpen, eff_fg),
        ToolBtnKind::SaveAs => paint_icon(p, c, icon_sz, StudioIcon::Save, eff_fg),
        ToolBtnKind::ExportPng => paint_icon(p, c, icon_sz, StudioIcon::Upload, eff_fg),
        ToolBtnKind::Replace => paint_icon(p, c, icon_sz, StudioIcon::Replace, eff_fg),
        ToolBtnKind::ExportIcon => paint_icon(p, c, icon_sz, StudioIcon::Download, eff_fg),
    }

    resp.on_hover_text(tooltip)
}

pub struct LicenseModalState {
    pub open: bool,
    pub key_input: String,
    pub status_message: String,
    pub status_color: Color32,
    pub activating: bool,
    pub pending_rx: Option<mpsc::Receiver<(String, StudioVerifyResult)>>,
    pub confirm_deactivate: bool,
    pub hwid_copied_at: Option<std::time::Instant>,
}

impl Default for LicenseModalState {
    fn default() -> Self {
        Self {
            open: false,
            key_input: String::new(),
            status_message: String::new(),
            status_color: TEXT_MUTED,
            activating: false,
            pending_rx: None,
            confirm_deactivate: false,
            hwid_copied_at: None,
        }
    }
}

impl LicenseModalState {
    pub fn open_with(
        &mut self,
        lm: &LicenseManager,
        last_result: Option<&StudioVerifyResult>,
    ) {
        self.open = true;
        self.confirm_deactivate = false;
        self.hwid_copied_at = None;
        self.key_input = lm.get_local_key().unwrap_or_default();
        if let Some(res) = last_result {
            self.status_message = res.message.clone();
            self.status_color = match res.outcome {
                VerifyOutcome::Valid => SUCCESS,
                VerifyOutcome::ValidCached => AMBER,
                _ => DANGER,
            };
        } else {
            self.status_message.clear();
            self.status_color = TEXT_MUTED;
        }
    }
}

#[allow(clippy::large_enum_variant)]
pub enum LicenseModalEvent {
    None,
    Activated(StudioVerifyResult),
    Deactivated,
}

pub fn draw_license_modal(
    ctx: &egui::Context,
    state: &mut LicenseModalState,
    lm: &LicenseManager,
    led: LicenseLedState,
) -> LicenseModalEvent {
    let mut evt = LicenseModalEvent::None;

    if let Some(rx) = &state.pending_rx {
        if let Ok((key, res)) = rx.try_recv() {
            state.activating = false;
            state.pending_rx = None;
            if res.is_allowed() {
                let _ = lm.save_local_key(&key);
                state.key_input = key;
                state.status_message = res.message.clone();
                state.status_color = match res.outcome {
                    VerifyOutcome::Valid => SUCCESS,
                    VerifyOutcome::ValidCached => AMBER,
                    _ => ACCENT,
                };
                state.open = false;
                evt = LicenseModalEvent::Activated(res);
            } else {
                state.status_message = res.message.clone();
                state.status_color = DANGER;
            }
        } else {
            emblems::request_anim_repaint(ctx, 33);
        }
    }

    if !state.open {
        return evt;
    }

    let is_active_license = matches!(led, LicenseLedState::Granted | LicenseLedState::Cached);
    let has_local = lm.get_local_key().is_some();
    let enter_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
    let esc_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Escape));

    let modal_resp = Modal::new(Id::unique("license_modal"))
        .backdrop_color(Color32::from_black_alpha(155))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(480.0);
            ui.horizontal(|ui| {
                let (ic_r, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                paint_icon(ui.painter(), ic_r.center(), 15.5, StudioIcon::Key, ACCENT);
                ui.label(RichText::new("SYNAPTIX").color(TEXT_PRIMARY).size(13.5).strong());
                ui.label(RichText::new("LICENSE").color(ACCENT_TEXT).size(11.0).strong());
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if modal_close_btn(ui, "lic_modal_close").clicked() {
                        state.open = false;
                    }
                });
            });
            ui.add_space(10.0);

            egui::Frame::new()
                .fill(BG_PANEL_SUB)
                .stroke(Stroke::new(1.0, BORDER))
                .corner_radius(CornerRadius::same(6))
                .inner_margin(egui::Margin::symmetric(12, 9))
                .show(ui, |ui| {
                    ui.set_width(ui.available_width());
                    ui.horizontal(|ui| {
                        ui.label(RichText::new("Status:").color(TEXT_MUTED).size(11.0));
                        let (st_col, st_txt, spinning) = if state.activating {
                            (AMBER, "VERIFYING", true)
                        } else {
                            match led {
                                LicenseLedState::Granted => (SUCCESS, "LICENSED", false),
                                LicenseLedState::Cached => (AMBER, "OFFLINE GRACE", false),
                                LicenseLedState::Checking => (AMBER, "VERIFYING", true),
                                LicenseLedState::Expired => (DANGER, "EXPIRED", false),
                                LicenseLedState::Unlicensed => (DANGER, "UNLICENSED", false),
                            }
                        };
                        let (dot_r, _) = ui.allocate_exact_size(
                            vec2(if spinning { 13.0 } else { 8.0 }, 12.0),
                            Sense::hover(),
                        );
                        if spinning {
                            emblems::paint_ether_crest(ui, dot_r.center(), 5.5, st_col, true, true);
                        } else {
                            ui.painter().circle_filled(dot_r.center(), 3.0, st_col);
                        }
                        ui.label(RichText::new(st_txt).color(st_col).size(11.0).strong());
                    });
                    ui.add_space(5.0);

                    let canonical_hwid = lm.canonical_hwid();
                    let copied_recently = state
                        .hwid_copied_at
                        .is_some_and(|t| t.elapsed() < std::time::Duration::from_secs(2));
                    if copied_recently {
                        emblems::request_anim_repaint(ctx, 200);
                    }
                    ui.horizontal(|ui| {
                        ui.label(RichText::new("Device HWID:").color(TEXT_MUTED).size(11.0));
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            let copy_lbl = if copied_recently {
                                "Copied!"
                            } else {
                                "Copy HWID"
                            };
                            let copy_icon = if copied_recently {
                                StudioIcon::Check
                            } else {
                                StudioIcon::Copy
                            };
                            let copy_variant = if copied_recently {
                                ButtonVariant::AccentSubtle
                            } else {
                                ButtonVariant::Secondary
                            };
                            if studio_compact_btn(
                                ui,
                                Some(copy_icon),
                                copy_lbl,
                                copy_variant,
                                true,
                            )
                            .on_hover_text("Copy canonical machine HWID to clipboard")
                            .clicked()
                            {
                                ui.ctx().copy_text(canonical_hwid.to_string());
                                state.hwid_copied_at = Some(std::time::Instant::now());
                            }
                        });
                    });
                    ui.add_space(3.0);
                    egui::Frame::new()
                        .fill(BG_CANVAS)
                        .stroke(Stroke::new(1.0, BORDER))
                        .corner_radius(CornerRadius::same(4))
                        .inner_margin(egui::Margin::symmetric(8, 5))
                        .show(ui, |ui| {
                            ui.set_width(ui.available_width());
                            ui.add(
                                egui::Label::new(
                                    RichText::new(canonical_hwid)
                                        .color(ACCENT_TEXT)
                                        .font(FontId::monospace(10.5)),
                                )
                                .selectable(true)
                                .wrap(),
                            );
                        });
                });

            ui.add_space(10.0);
            ui.label(
                RichText::new("Enter your Studio license key:")
                    .color(TEXT_SECONDARY)
                    .size(11.0),
            );
            ui.add_space(4.0);

            ui.add_enabled(
                !is_active_license && !state.activating,
                egui::TextEdit::singleline(&mut state.key_input)
                    .id(Id::unique("lic_key_input"))
                    .hint_text("SYN-XXXX-XXXX-XXXX-XXXX")
                    .desired_width(ui.available_width())
                    .font(FontId::monospace(13.0)),
            );

            ui.add_space(14.0);
            if is_active_license {
                if !state.confirm_deactivate {
                    ui.horizontal(|ui| {
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            if studio_btn(
                                ui,
                                Some(StudioIcon::Close),
                                "Deactivate License on This Device",
                                ButtonVariant::Danger,
                                true,
                            )
                            .clicked()
                            {
                                state.confirm_deactivate = true;
                            }
                        });
                    });
                } else {
                    ui.label(
                        RichText::new(
                            "Confirm deactivation? You will need a valid key to unlock again.",
                        )
                        .color(AMBER)
                        .size(11.0),
                    );
                    ui.add_space(6.0);
                    ui.horizontal(|ui| {
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            let confirm_clicked = studio_btn(
                                ui,
                                Some(StudioIcon::Trash),
                                "Confirm Deactivate",
                                ButtonVariant::Danger,
                                true,
                            )
                            .clicked();
                            let cancel_clicked = studio_btn(
                                ui,
                                Some(StudioIcon::Close),
                                "Cancel",
                                ButtonVariant::Secondary,
                                true,
                            )
                            .clicked();
                            if confirm_clicked || enter_pressed {
                                let _ = lm.delete_local_key();
                                state.confirm_deactivate = false;
                                state.key_input.clear();
                                state.status_message =
                                    "License deactivated. Please enter a new key.".into();
                                state.status_color = AMBER;
                                evt = LicenseModalEvent::Deactivated;
                            } else if cancel_clicked || esc_pressed {
                                state.confirm_deactivate = false;
                            }
                        });
                    });
                }
            } else {
                let lbl = if state.activating {
                    "Verifying..."
                } else {
                    "Activate License"
                };
                ui.horizontal(|ui| {
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        let act_clicked = studio_btn(
                            ui,
                            Some(StudioIcon::Check),
                            lbl,
                            ButtonVariant::Primary,
                            !state.activating,
                        )
                        .clicked();
                        if has_local
                            && !state.activating
                            && studio_btn(
                                ui,
                                Some(StudioIcon::Trash),
                                "Clear Saved Key",
                                ButtonVariant::Secondary,
                                true,
                            )
                            .clicked()
                        {
                            let _ = lm.delete_local_key();
                            state.key_input.clear();
                            state.status_message =
                                "Saved license key cleared. Please enter a new key.".into();
                            state.status_color = AMBER;
                            evt = LicenseModalEvent::Deactivated;
                        }
                        if !state.activating && (act_clicked || enter_pressed) {
                            let key = state.key_input.trim().to_ascii_uppercase();
                            if !key.is_empty() {
                                state.key_input = key.clone();
                                let (tx, rx) = mpsc::channel();
                                state.activating = true;
                                state.pending_rx = Some(rx);
                                state.status_message = "Verifying license...".into();
                                state.status_color = TEXT_MUTED;
                                let lm_clone = lm.clone();
                                let ctx_clone = ctx.clone();
                                std::thread::spawn(move || {
                                    let res = lm_clone.verify_license(&key);
                                    let _ = tx.send((key, res));
                                    ctx_clone.request_repaint();
                                });
                            } else {
                                state.status_message = "Please enter your license key.".into();
                                state.status_color = DANGER;
                            }
                        }
                    });
                });
            }

            if !state.status_message.is_empty() {
                ui.add_space(6.0);
                ui.add(
                    egui::Label::new(
                        RichText::new(&state.status_message)
                            .color(state.status_color)
                            .size(11.0),
                    )
                    .wrap(),
                );
            }
        });

    if esc_pressed || modal_resp.should_close() {
        if state.confirm_deactivate {
            state.confirm_deactivate = false;
        } else {
            state.open = false;
        }
    }

    evt
}

pub fn draw_dev_access_modal(
    ctx: &egui::Context,
    open: &mut bool,
    input: &mut String,
    err_msg: &mut String,
) -> Option<bool> {
    if !*open {
        return None;
    }
    let mut unlocked = None;
    let enter_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
    let esc_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Escape));

    let modal_resp = Modal::new(Id::unique("dev_access_modal"))
        .backdrop_color(Color32::from_black_alpha(155))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(380.0);
            ui.horizontal(|ui| {
                let (ic_r, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                paint_icon(ui.painter(), ic_r.center(), 15.0, StudioIcon::Key, ACCENT);
                ui.label(RichText::new("SYNAPTIX").color(TEXT_PRIMARY).size(13.0).strong());
                ui.label(RichText::new("DEVELOPER ACCESS").color(ACCENT_TEXT).size(10.5).strong());
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if modal_close_btn(ui, "dev_modal_close").clicked() {
                        *open = false;
                        input.clear();
                        err_msg.clear();
                    }
                });
            });
            ui.add_space(12.0);
            ui.label(
                RichText::new("Enter Secret Dev Code:")
                    .color(TEXT_SECONDARY)
                    .size(11.0),
            );
            ui.add_space(4.0);
            let resp = ui.add(
                egui::TextEdit::singleline(input)
                    .id(Id::unique("dev_secret_input"))
                    .password(true)
                    .desired_width(ui.available_width()),
            );
            if !resp.has_focus() {
                resp.request_focus();
            }

            if !err_msg.is_empty() {
                ui.add_space(4.0);
                ui.label(RichText::new(&*err_msg).color(DANGER).size(11.0));
            }

            ui.add_space(14.0);
            ui.horizontal(|ui| {
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    let submit_btn = studio_btn(
                        ui,
                        Some(StudioIcon::Check),
                        "Submit",
                        ButtonVariant::Primary,
                        true,
                    );
                    if submit_btn.clicked() || enter_pressed {
                        if LicenseManager::verify_dev_code(input) {
                            unlocked = Some(true);
                            *open = false;
                            input.clear();
                            err_msg.clear();
                        } else {
                            *err_msg = "Invalid developer code.".into();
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
                        || esc_pressed
                    {
                        *open = false;
                        input.clear();
                        err_msg.clear();
                    }
                });
            });
        });

    if (esc_pressed || modal_resp.should_close()) && *open {
        *open = false;
        input.clear();
        err_msg.clear();
    }
    unlocked
}

pub fn draw_about_modal(ctx: &egui::Context, open: &mut bool, _logo: Option<&TextureHandle>) {
    if !*open {
        return;
    }
    let close_key = ctx.input_mut(|i| {
        i.consume_key(egui::Modifiers::NONE, egui::Key::Escape)
            || i.consume_key(egui::Modifiers::NONE, egui::Key::Enter)
    });
    let modal_resp = Modal::new(Id::unique("about_modal"))
        .backdrop_color(Color32::from_black_alpha(155))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(435.0);
            ui.horizontal(|ui| {
                let (ic_r, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                paint_icon(ui.painter(), ic_r.center(), 15.5, StudioIcon::Info, ACCENT);
                ui.label(RichText::new("SYNAPTIX").color(TEXT_PRIMARY).size(14.5).strong());
                ui.label(RichText::new("STUDIO").color(ACCENT_TEXT).size(11.5).strong());
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if modal_close_btn(ui, "about_modal_close").clicked() {
                        *open = false;
                    }
                });
            });
            ui.add_space(14.0);

            ui.horizontal(|ui| {
                // Machined obsidian emblem frame hosting the canonical Synaptix Hex Seal
                let (box_rect, _) = ui.allocate_exact_size(vec2(84.0, 84.0), Sense::hover());
                emblems::paint_metallic_panel(
                    ui.painter(),
                    box_rect,
                    BG_MAIN,
                    BG_SIDEBAR_BOT,
                    BORDER_LIGHT,
                    BEVEL_TOP,
                    6.0,
                );
                emblems::paint_synaptix_hex_seal(ui, box_rect.center(), 22.5, ACCENT, true);

                ui.add_space(16.0);
                ui.vertical(|ui| {
                    ui.label(
                        RichText::new("Version 3.0 · Carbon Precision")
                            .color(ACCENT_TEXT)
                            .size(11.0)
                            .strong(),
                    );
                    ui.add_space(6.0);
                    ui.label(
                        RichText::new("A unified native development studio for RF Online.\n\nModules:\n • Docs (RF Online & Studio Reference)\n • ParserStudio (XLSX <-> BIN / EDF)\n • SpriteStudio (Universal SPR / DDS / BMP)")
                            .color(TEXT_SECONDARY)
                            .size(11.5),
                    );
                });
            });

            ui.add_space(18.0);
            ui.horizontal(|ui| {
                ui.label(RichText::new("Developed by ").color(TEXT_MUTED).size(11.0));
                ui.label(RichText::new("Nyx").color(ACCENT_TEXT).size(11.0).strong());
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if studio_btn(
                        ui,
                        Some(StudioIcon::ExternalLink),
                        "Join Discord",
                        ButtonVariant::AccentSubtle,
                        true,
                    )
                    .clicked()
                    {
                        ui.ctx()
                            .open_url(egui::OpenUrl::new_tab("https://discord.com/invite/gQM3JyNbcU"));
                    }
                });
            });
        });

    if close_key || modal_resp.should_close() {
        *open = false;
    }
}

pub fn draw_alert_modal(ctx: &egui::Context, alert: &mut Option<AlertState>) {
    let Some(data) = alert.clone() else { return };
    let mut close = ctx.input_mut(|i| {
        i.consume_key(egui::Modifiers::NONE, egui::Key::Enter)
            || i.consume_key(egui::Modifiers::NONE, egui::Key::Escape)
    });

    let modal_resp = Modal::new(Id::unique("alert_modal"))
        .backdrop_color(Color32::from_black_alpha(150))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(385.0);
            let (badge_col, badge_bg, badge_icon) = match data.kind {
                AlertKind::Success => (SUCCESS, ACCENT_TINT, StudioIcon::Check),
                AlertKind::Warning => (AMBER, AMBER_TINT, StudioIcon::Warning),
                AlertKind::Error => (DANGER, DANGER_DARK, StudioIcon::Close),
            };
            ui.horizontal(|ui| {
                let (icon_r, _) = ui.allocate_exact_size(vec2(26.0, 26.0), Sense::hover());
                ui.painter()
                    .rect_filled(icon_r, CornerRadius::same(6), badge_bg);
                ui.painter().rect_stroke(
                    icon_r,
                    CornerRadius::same(6),
                    Stroke::new(1.0, badge_col.gamma_multiply(0.55)),
                    StrokeKind::Inside,
                );
                paint_icon(ui.painter(), icon_r.center(), 14.0, badge_icon, badge_col);
                ui.add_space(6.0);
                ui.label(
                    RichText::new(&data.title)
                        .color(TEXT_PRIMARY)
                        .size(13.5)
                        .strong(),
                );
            });
            ui.add_space(10.0);
            ui.label(RichText::new(&data.message).color(TEXT_SECONDARY).size(11.5));
            ui.add_space(14.0);
            ui.horizontal(|ui| {
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Check),
                        "OK",
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                    {
                        close = true;
                    }
                });
            });
        });

    if close || modal_resp.should_close() {
        *alert = None;
    }
}

pub enum Dxt1ModalDecision {
    None,
    Cancel,
    Continue {
        dont_show_again: bool,
        paths: Vec<std::path::PathBuf>,
    },
}

pub fn draw_dxt1_confirm_modal(
    ctx: &egui::Context,
    modal: &mut Option<Dxt1ConfirmModal>,
) -> Dxt1ModalDecision {
    let Some(state) = modal.as_mut() else {
        return Dxt1ModalDecision::None;
    };
    let mut decision = Dxt1ModalDecision::None;
    let enter_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
    let esc_pressed = ctx.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Escape));

    let modal_resp = Modal::new(Id::unique("dxt1_warn_modal"))
        .backdrop_color(Color32::from_black_alpha(155))
        .frame(theme::modal_frame())
        .show(ctx, |ui| {
            ui.set_width(405.0);
            ui.horizontal(|ui| {
                let (ic_r, _) = ui.allocate_exact_size(vec2(22.0, 22.0), Sense::hover());
                paint_icon(ui.painter(), ic_r.center(), 16.0, StudioIcon::Warning, AMBER);
                ui.label(
                    RichText::new("Transparency Warning")
                        .color(AMBER)
                        .size(13.5)
                        .strong(),
                );
            });
            ui.add_space(8.0);
            ui.label(
                RichText::new(
                    "This sprite uses DXT1 format (1-bit alpha transparency).\n\nSemi-transparent gradients in your PNG may appear jagged.\n\nDo you want to continue?",
                )
                .color(TEXT_SECONDARY)
                .size(11.5),
            );
            ui.add_space(10.0);
            ui.checkbox(&mut state.dont_show_again, "Do not show this warning again");
            ui.add_space(14.0);
            ui.horizontal(|ui| {
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if studio_btn(
                        ui,
                        Some(StudioIcon::ArrowRight),
                        "Continue",
                        ButtonVariant::Primary,
                        true,
                    )
                    .clicked()
                        || enter_pressed
                    {
                        decision = Dxt1ModalDecision::Continue {
                            dont_show_again: state.dont_show_again,
                            paths: state.pending_paths.clone(),
                        };
                    }
                    if studio_btn(
                        ui,
                        Some(StudioIcon::Close),
                        "Cancel",
                        ButtonVariant::Secondary,
                        true,
                    )
                    .clicked()
                        || esc_pressed
                    {
                        decision = Dxt1ModalDecision::Cancel;
                    }
                });
            });
        });

    if matches!(decision, Dxt1ModalDecision::None) && (esc_pressed || modal_resp.should_close()) {
        decision = Dxt1ModalDecision::Cancel;
    }

    if !matches!(decision, Dxt1ModalDecision::None) {
        *modal = None;
    }
    decision
}
