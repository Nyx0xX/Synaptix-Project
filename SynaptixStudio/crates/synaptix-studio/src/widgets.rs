use crate::theme::{
    self, ACCENT, ACCENT_HOVER, ACCENT_SOLID, ACCENT_TEXT, ACCENT_TINT, AMBER, AMBER_TINT,
    BEVEL_PRIMARY_TOP, BEVEL_TOP, BG_ACTIVE, BG_BTN_ALT, BG_CANVAS, BG_CARD, BG_FOOTER, BG_HOVER,
    BG_PANEL_SUB, BG_SIDEBAR, BG_TITLE_BOT, BORDER, BORDER_HOVER, BORDER_LIGHT, DANGER,
    DANGER_DARK, DANGER_HOVER, SKY, SUCCESS, TEXT_DIM, TEXT_MUTED, TEXT_PRIMARY, TEXT_SECONDARY,
};
use eframe::egui::{
    self, pos2, vec2, Align, Align2, Color32, CornerRadius, CursorIcon, FontId, Id, Layout,
    Modal, Pos2, Rect, ResizeDirection, Response, RichText, Sense, Shape, Stroke, StrokeKind,
    TextureHandle, Ui, ViewportCommand,
};
use std::f32::consts::TAU;
use std::sync::mpsc;
use synaptix_core::{
    LicenseManager, StudioVerifyResult, StudioVersion, VerifyOutcome, SUPPORTED_LOCALES,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ActiveModule {
    Docs,
    ParserStudio,
    SpriteStudio,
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
    if p.y <= rect.top() + 34.0 && p.x >= rect.right() - 138.0 {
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

pub fn draw_title_bar(
    ui: &mut Ui,
    logo: Option<&TextureHandle>,
    active_version: StudioVersion,
) -> Option<StudioVersion> {
    let mut switched_to = None;
    let rect = ui.max_rect();
    ui.painter()
        .rect_filled(rect, CornerRadius::ZERO, BG_TITLE_BOT);
    // Crisp 1px Carbon bottom hairline (zero rainbow underline)
    ui.painter().line_segment(
        [
            pos2(rect.left(), rect.bottom() - 0.5),
            pos2(rect.right(), rect.bottom() - 0.5),
        ],
        Stroke::new(1.0, BORDER),
    );

    let is_maximized = ui.ctx().input(|i| i.viewport().maximized.unwrap_or(false));
    let btn_w = 45.0;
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

    // 2. Refined Brand Mark
    let cy = rect.center().y;
    let mut x = rect.left() + 14.0;
    if let Some(tex) = logo {
        let badge_rect = Rect::from_center_size(pos2(x + 10.0, cy), vec2(20.0, 20.0));
        ui.painter()
            .rect_filled(badge_rect, CornerRadius::same(5), BG_PANEL_SUB);
        ui.painter().rect_stroke(
            badge_rect,
            CornerRadius::same(5),
            Stroke::new(1.0, BORDER),
            StrokeKind::Inside,
        );
        let icon_rect = Rect::from_center_size(badge_rect.center(), vec2(14.0, 14.0));
        ui.painter().image(
            tex.id(),
            icon_rect,
            Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
            Color32::WHITE,
        );
        x += 27.0;
    }

    let syn_galley = ui.painter().layout_no_wrap(
        "SYNAPTIX".to_string(),
        FontId::proportional(11.5),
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
        FontId::proportional(10.0),
        ACCENT_TEXT,
    );
    let std_w = std_galley.size().x;
    ui.painter().galley(
        pos2(x, cy - std_galley.size().y * 0.5 + 0.3),
        std_galley,
        ACCENT_TEXT,
    );
    x += std_w + 12.0;

    // Subtle machined divider between brand mark and profile switcher
    ui.painter().line_segment(
        [pos2(x, cy - 7.0), pos2(x, cy + 7.0)],
        Stroke::new(1.0, BORDER),
    );
    x += 12.0;

    // 3. Recessed Machined Switcher: [ AoP 4.15 | RF 4.55 ] with status dot
    let well_h = 22.0;
    let well_y = cy - well_h * 0.5;
    let seg_w = 66.0;
    let pad = 2.0;
    let well_rect = Rect::from_min_size(pos2(x, well_y), vec2(seg_w * 2.0 + pad * 2.0, well_h));
    ui.painter()
        .rect_filled(well_rect, CornerRadius::same(5), BG_SIDEBAR);
    ui.painter().rect_stroke(
        well_rect,
        CornerRadius::same(5),
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );

    for (idx, ver) in StudioVersion::ALL.iter().enumerate() {
        let seg_rect = Rect::from_min_size(
            pos2(well_rect.left() + pad + idx as f32 * seg_w, well_y + pad),
            vec2(seg_w, well_h - pad * 2.0),
        );
        let active = active_version == *ver;
        let id_str = if *ver == StudioVersion::Aop415 {
            "titlebar_ver_415"
        } else {
            "titlebar_ver_455"
        };
        let seg_id = Id::unique(id_str);
        let resp = ui.interact(seg_rect, seg_id, Sense::click());
        if resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        let hover_t = ui.ctx().animate_bool_with_time(seg_id, resp.hovered(), 0.12);
        let (dot_col, active_tint, active_fg) = match ver {
            StudioVersion::Aop415 => (ACCENT, ACCENT_TINT, ACCENT_TEXT),
            StudioVersion::Rf455 => (AMBER, AMBER_TINT, AMBER),
        };

        if active {
            let thumb_bg = lerp_color(BG_CARD, active_tint, 0.55);
            ui.painter()
                .rect_filled(seg_rect, CornerRadius::same(4), thumb_bg);
            ui.painter().rect_stroke(
                seg_rect,
                CornerRadius::same(4),
                Stroke::new(1.0, dot_col.gamma_multiply(0.55)),
                StrokeKind::Inside,
            );
            paint_bevel_top(ui.painter(), seg_rect, 4.0, BEVEL_TOP);
        } else if hover_t > 0.001 {
            let hover_bg = lerp_color(Color32::TRANSPARENT, BG_BTN_ALT, hover_t);
            ui.painter()
                .rect_filled(seg_rect, CornerRadius::same(4), hover_bg);
        }

        let fg = if active {
            active_fg
        } else {
            lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t)
        };
        let galley = ui
            .painter()
            .layout_no_wrap(ver.label().to_string(), FontId::proportional(10.0), fg);
        let dot_r = 2.3;
        let gap = 5.0;
        let content_w = dot_r * 2.0 + gap + galley.size().x;
        let start_x = seg_rect.center().x - content_w * 0.5;
        let dot_pos = pos2(start_x + dot_r, seg_rect.center().y);

        if active {
            ui.painter()
                .circle_filled(dot_pos, dot_r + 1.8, dot_col.gamma_multiply(0.22));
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

        let tip = if active {
            format!(
                "Active workspace profile: {} (./Synaptix Studio/{})",
                ver.label(),
                ver.folder_name()
            )
        } else {
            format!(
                "Switch global workspace profile to {} (./Synaptix Studio/{})",
                ver.label(),
                ver.folder_name()
            )
        };
        let resp = resp.on_hover_text(tip);
        if resp.clicked() && !active {
            switched_to = Some(*ver);
        }
    }

    // 4. Titlebar drag & double-click zone (starts after version switcher pill)
    let edge_inset = if is_maximized { 0.0 } else { 5.0 };
    let drag_left = (well_rect.right() + 10.0).max(rect.left() + edge_inset);
    let drag_rect = Rect::from_min_max(
        pos2(drag_left, rect.top() + edge_inset),
        pos2(rect.right() - controls_width, rect.bottom()),
    );
    let drag_resp = ui.interact(
        drag_rect,
        Id::unique("titlebar_drag"),
        Sense::click_and_drag(),
    );
    if drag_resp.double_clicked() {
        ui.ctx()
            .send_viewport_cmd(ViewportCommand::Maximized(!is_maximized));
    } else if drag_resp.drag_started_by(egui::PointerButton::Primary) {
        ui.ctx().send_viewport_cmd(ViewportCommand::StartDrag);
    }

    switched_to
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

fn paint_bevel_top(p: &egui::Painter, rect: Rect, inset_x: f32, color: Color32) {
    if color == Color32::TRANSPARENT || rect.width() <= inset_x * 2.0 + 1.0 {
        return;
    }
    p.line_segment(
        [
            pos2(rect.left() + inset_x, rect.top() + 1.0),
            pos2(rect.right() - inset_x, rect.top() + 1.0),
        ],
        Stroke::new(1.0, color),
    );
}

/// Trigonometric multi-segment circular arc helper returning the endpoint position.
/// Angles are in degrees (`0` = +X right, `+90` = +Y down, clockwise).
fn paint_arc(
    p: &egui::Painter,
    center: Pos2,
    radius: f32,
    start_deg: f32,
    sweep_deg: f32,
    segments: usize,
    stroke: Stroke,
) -> Pos2 {
    let segs = segments.max(6);
    let mut pts = Vec::with_capacity(segs + 1);
    for i in 0..=segs {
        let deg = start_deg + sweep_deg * (i as f32 / segs as f32);
        let rad = deg.to_radians();
        pts.push(pos2(center.x + radius * rad.cos(), center.y + radius * rad.sin()));
    }
    let end = *pts.last().unwrap_or(&center);
    p.line(pts, stroke);
    end
}

/// Paints a crisp 2-wing open arrowhead whose tip is at `tip` pointing along `dir_deg`.
fn paint_arrow_wings(
    p: &egui::Painter,
    tip: Pos2,
    dir_deg: f32,
    wing_len: f32,
    spread_deg: f32,
    stroke: Stroke,
) {
    for sign in [-1.0_f32, 1.0_f32] {
        let back_rad = (dir_deg + 180.0 + sign * spread_deg).to_radians();
        p.line_segment(
            [
                tip,
                pos2(
                    tip.x + wing_len * back_rad.cos(),
                    tip.y + wing_len * back_rad.sin(),
                ),
            ],
            stroke,
        );
    }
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

/// Paints a crisp 1.35px-1.5px geometric vector icon centered at `center` within `size`.
#[allow(dead_code)]
pub fn paint_icon(
    p: &egui::Painter,
    center: Pos2,
    size: f32,
    icon: StudioIcon,
    color: Color32,
) {
    let s = size * 0.5;
    let sw = (size * 0.1).clamp(1.35, 1.5);
    let st = Stroke::new(sw, color);
    let c = center;

    match icon {
        StudioIcon::FolderOpen => {
            p.line_segment([pos2(c.x - s * 0.85, c.y - s * 0.55), pos2(c.x - s * 0.85, c.y + s * 0.6)], st);
            p.line_segment([pos2(c.x - s * 0.85, c.y - s * 0.55), pos2(c.x - s * 0.25, c.y - s * 0.55)], st);
            p.line_segment([pos2(c.x - s * 0.25, c.y - s * 0.55), pos2(c.x - s * 0.05, c.y - s * 0.3)], st);
            p.line_segment([pos2(c.x - s * 0.05, c.y - s * 0.3), pos2(c.x + s * 0.7, c.y - s * 0.3)], st);
            p.line_segment([pos2(c.x + s * 0.7, c.y - s * 0.3), pos2(c.x + s * 0.7, c.y - s * 0.05)], st);
            p.line_segment([pos2(c.x - s * 0.85, c.y + s * 0.6), pos2(c.x + s * 0.65, c.y + s * 0.6)], st);
            p.line_segment([pos2(c.x - s * 0.85, c.y + s * 0.6), pos2(c.x - s * 0.55, c.y - s * 0.02)], st);
            p.line_segment([pos2(c.x - s * 0.55, c.y - s * 0.02), pos2(c.x + s * 0.9, c.y - s * 0.02)], st);
            p.line_segment([pos2(c.x + s * 0.9, c.y - s * 0.02), pos2(c.x + s * 0.65, c.y + s * 0.6)], st);
        }
        StudioIcon::FileOpen => {
            p.line_segment([pos2(c.x - s * 0.65, c.y - s * 0.8), pos2(c.x + s * 0.2, c.y - s * 0.8)], st);
            p.line_segment([pos2(c.x + s * 0.2, c.y - s * 0.8), pos2(c.x + s * 0.65, c.y - s * 0.35)], st);
            p.line_segment([pos2(c.x + s * 0.65, c.y - s * 0.35), pos2(c.x + s * 0.65, c.y + s * 0.8)], st);
            p.line_segment([pos2(c.x + s * 0.65, c.y + s * 0.8), pos2(c.x - s * 0.65, c.y + s * 0.8)], st);
            p.line_segment([pos2(c.x - s * 0.65, c.y + s * 0.8), pos2(c.x - s * 0.65, c.y - s * 0.8)], st);
            p.line_segment([pos2(c.x + s * 0.2, c.y - s * 0.8), pos2(c.x + s * 0.2, c.y - s * 0.35)], st);
            p.line_segment([pos2(c.x + s * 0.2, c.y - s * 0.35), pos2(c.x + s * 0.65, c.y - s * 0.35)], st);
            p.line_segment([pos2(c.x - s * 0.3, c.y + s * 0.25), pos2(c.x + s * 0.3, c.y + s * 0.25)], st);
        }
        StudioIcon::Save => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.5, s * 1.5)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.rect_stroke(
                Rect::from_min_size(pos2(c.x - s * 0.38, c.y - s * 0.75), vec2(s * 0.76, s * 0.5)),
                CornerRadius::ZERO,
                st,
                StrokeKind::Middle,
            );
            p.rect_stroke(
                Rect::from_min_size(pos2(c.x - s * 0.45, c.y + s * 0.2), vec2(s * 0.9, s * 0.55)),
                CornerRadius::ZERO,
                st,
                StrokeKind::Middle,
            );
        }
        StudioIcon::Undo => {
            let tip = pos2(c.x - s * 0.66, c.y - s * 0.22);
            p.line_segment([tip, pos2(c.x + s * 0.20, c.y - s * 0.22)], st);
            paint_arrow_wings(p, tip, 180.0, s * 0.44, 42.0, st);
            paint_arc(p, pos2(c.x + s * 0.20, c.y + s * 0.20), s * 0.42, -90.0, 180.0, 16, st);
            p.line_segment([pos2(c.x + s * 0.20, c.y + s * 0.62), pos2(c.x - s * 0.32, c.y + s * 0.62)], st);
        }
        StudioIcon::Redo => {
            let tip = pos2(c.x + s * 0.66, c.y - s * 0.22);
            p.line_segment([tip, pos2(c.x - s * 0.20, c.y - s * 0.22)], st);
            paint_arrow_wings(p, tip, 0.0, s * 0.44, 42.0, st);
            paint_arc(p, pos2(c.x - s * 0.20, c.y + s * 0.20), s * 0.42, -90.0, -180.0, 16, st);
            p.line_segment([pos2(c.x - s * 0.20, c.y + s * 0.62), pos2(c.x + s * 0.32, c.y + s * 0.62)], st);
        }
        StudioIcon::Spreadsheet => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.55, s * 1.4)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.77, c.y - s * 0.22), pos2(c.x + s * 0.77, c.y - s * 0.22)], st);
            p.line_segment([pos2(c.x - s * 0.77, c.y + s * 0.25), pos2(c.x + s * 0.77, c.y + s * 0.25)], st);
            p.line_segment([pos2(c.x - s * 0.15, c.y - s * 0.7), pos2(c.x - s * 0.15, c.y + s * 0.7)], st);
        }
        StudioIcon::Link => {
            paint_arc(p, pos2(c.x - s * 0.30, c.y), s * 0.38, 90.0, 180.0, 14, st);
            p.line_segment([pos2(c.x - s * 0.30, c.y - s * 0.38), pos2(c.x + s * 0.06, c.y - s * 0.38)], st);
            p.line_segment([pos2(c.x - s * 0.30, c.y + s * 0.38), pos2(c.x + s * 0.06, c.y + s * 0.38)], st);
            paint_arc(p, pos2(c.x + s * 0.30, c.y), s * 0.38, -90.0, 180.0, 14, st);
            p.line_segment([pos2(c.x - s * 0.06, c.y - s * 0.38), pos2(c.x + s * 0.30, c.y - s * 0.38)], st);
            p.line_segment([pos2(c.x - s * 0.06, c.y + s * 0.38), pos2(c.x + s * 0.30, c.y + s * 0.38)], st);
            p.line_segment([pos2(c.x - s * 0.24, c.y), pos2(c.x + s * 0.24, c.y)], st);
        }
        StudioIcon::Sync => {
            let r = s * 0.68;
            let tp = paint_arc(p, c, r, -155.0, 130.0, 16, st);
            paint_arrow_wings(p, tp, 65.0, s * 0.38, 42.0, st);
            let bp = paint_arc(p, c, r, 25.0, 130.0, 16, st);
            paint_arrow_wings(p, bp, 245.0, s * 0.38, 42.0, st);
        }
        StudioIcon::ShieldCheck => {
            let pts = vec![
                pos2(c.x, c.y - s * 0.82),
                pos2(c.x + s * 0.68, c.y - s * 0.52),
                pos2(c.x + s * 0.62, c.y + s * 0.12),
                pos2(c.x, c.y + s * 0.82),
                pos2(c.x - s * 0.62, c.y + s * 0.12),
                pos2(c.x - s * 0.68, c.y - s * 0.52),
                pos2(c.x, c.y - s * 0.82),
            ];
            p.line(pts, st);
            p.line_segment([pos2(c.x - s * 0.28, c.y + s * 0.02), pos2(c.x - s * 0.06, c.y + s * 0.26)], st);
            p.line_segment([pos2(c.x - s * 0.06, c.y + s * 0.26), pos2(c.x + s * 0.32, c.y - s * 0.22)], st);
        }
        StudioIcon::Search => {
            let lens = pos2(c.x - s * 0.14, c.y - s * 0.14);
            let lr = s * 0.52;
            paint_arc(p, lens, lr, 0.0, 360.0, 22, st);
            p.line_segment(
                [
                    pos2(lens.x + lr * 0.71, lens.y + lr * 0.71),
                    pos2(c.x + s * 0.74, c.y + s * 0.74),
                ],
                st,
            );
        }
        StudioIcon::Globe => {
            let r = s * 0.75;
            paint_arc(p, c, r, 0.0, 360.0, 24, st);
            p.line_segment([pos2(c.x - r, c.y), pos2(c.x + r, c.y)], st);
            // Smooth spherical longitude meridians from pole to pole
            paint_arc(p, pos2(c.x - r * 0.92, c.y), r * 1.36, -47.0, 94.0, 14, st);
            paint_arc(p, pos2(c.x + r * 0.92, c.y), r * 1.36, 133.0, 94.0, 14, st);
        }
        StudioIcon::Download => {
            p.line_segment([pos2(c.x, c.y - s * 0.72), pos2(c.x, c.y + s * 0.25)], st);
            p.line_segment([pos2(c.x - s * 0.35, c.y - s * 0.08), pos2(c.x, c.y + s * 0.25)], st);
            p.line_segment([pos2(c.x + s * 0.35, c.y - s * 0.08), pos2(c.x, c.y + s * 0.25)], st);
            p.line_segment([pos2(c.x - s * 0.68, c.y + s * 0.35), pos2(c.x - s * 0.68, c.y + s * 0.68)], st);
            p.line_segment([pos2(c.x - s * 0.68, c.y + s * 0.68), pos2(c.x + s * 0.68, c.y + s * 0.68)], st);
            p.line_segment([pos2(c.x + s * 0.68, c.y + s * 0.68), pos2(c.x + s * 0.68, c.y + s * 0.35)], st);
        }
        StudioIcon::Command => {
            let d = s * 0.30;
            p.rect_stroke(Rect::from_center_size(c, vec2(d * 2.0, d * 2.0)), CornerRadius::ZERO, st, StrokeKind::Middle);
            for (sx, sy, a0) in [
                (-1.0_f32, -1.0_f32, 90.0_f32),
                (1.0, -1.0, 180.0),
                (1.0, 1.0, 270.0),
                (-1.0, 1.0, 0.0),
            ] {
                paint_arc(
                    p,
                    pos2(c.x + sx * d * 1.5, c.y + sy * d * 1.5),
                    d * 0.62,
                    a0,
                    270.0,
                    12,
                    st,
                );
            }
        }
        StudioIcon::Inspector => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.55, s * 1.35)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x + s * 0.18, c.y - s * 0.67), pos2(c.x + s * 0.18, c.y + s * 0.67)], st);
            p.line_segment([pos2(c.x - s * 0.48, c.y - s * 0.2), pos2(c.x - s * 0.08, c.y - s * 0.2)], st);
            p.line_segment([pos2(c.x - s * 0.48, c.y + s * 0.2), pos2(c.x - s * 0.08, c.y + s * 0.2)], st);
        }
        StudioIcon::Copy => {
            p.rect_stroke(
                Rect::from_min_size(pos2(c.x - s * 0.25, c.y - s * 0.4), vec2(s * 0.9, s * 1.1)),
                CornerRadius::same(1),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.6, c.y + s * 0.38), pos2(c.x - s * 0.6, c.y - s * 0.72)], st);
            p.line_segment([pos2(c.x - s * 0.6, c.y - s * 0.72), pos2(c.x + s * 0.3, c.y - s * 0.72)], st);
        }
        StudioIcon::Paste => {
            p.rect_stroke(
                Rect::from_center_size(pos2(c.x, c.y + s * 0.1), vec2(s * 1.25, s * 1.35)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.rect_stroke(
                Rect::from_center_size(pos2(c.x, c.y - s * 0.58), vec2(s * 0.6, s * 0.32)),
                CornerRadius::same(1),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.3, c.y + s * 0.05), pos2(c.x + s * 0.3, c.y + s * 0.05)], st);
            p.line_segment([pos2(c.x - s * 0.3, c.y + s * 0.38), pos2(c.x + s * 0.3, c.y + s * 0.38)], st);
        }
        StudioIcon::Plus => {
            p.line_segment([pos2(c.x - s * 0.62, c.y), pos2(c.x + s * 0.62, c.y)], st);
            p.line_segment([pos2(c.x, c.y - s * 0.62), pos2(c.x, c.y + s * 0.62)], st);
        }
        StudioIcon::Duplicate => {
            p.rect_stroke(
                Rect::from_min_size(pos2(c.x - s * 0.68, c.y - s * 0.68), vec2(s * 0.95, s * 0.95)),
                CornerRadius::same(1),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.25, c.y + s * 0.68), pos2(c.x + s * 0.68, c.y + s * 0.68)], st);
            p.line_segment([pos2(c.x + s * 0.68, c.y + s * 0.68), pos2(c.x + s * 0.68, c.y - s * 0.25)], st);
        }
        StudioIcon::Trash => {
            p.line_segment([pos2(c.x - s * 0.65, c.y - s * 0.45), pos2(c.x + s * 0.65, c.y - s * 0.45)], st);
            p.line_segment([pos2(c.x - s * 0.25, c.y - s * 0.72), pos2(c.x + s * 0.25, c.y - s * 0.72)], st);
            p.rect_stroke(
                Rect::from_min_max(pos2(c.x - s * 0.5, c.y - s * 0.32), pos2(c.x + s * 0.5, c.y + s * 0.72)),
                CornerRadius::same(1),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.18, c.y - s * 0.08), pos2(c.x - s * 0.18, c.y + s * 0.46)], st);
            p.line_segment([pos2(c.x + s * 0.18, c.y - s * 0.08), pos2(c.x + s * 0.18, c.y + s * 0.46)], st);
        }
        StudioIcon::ExpandAll => {
            p.line(
                vec![pos2(c.x - s * 0.48, c.y - s * 0.24), pos2(c.x, c.y - s * 0.72), pos2(c.x + s * 0.48, c.y - s * 0.24)],
                st,
            );
            p.line(
                vec![pos2(c.x - s * 0.48, c.y + s * 0.24), pos2(c.x, c.y + s * 0.72), pos2(c.x + s * 0.48, c.y + s * 0.24)],
                st,
            );
        }
        StudioIcon::CollapseAll => {
            p.line_segment([pos2(c.x - s * 0.64, c.y), pos2(c.x + s * 0.64, c.y)], st);
            p.line(
                vec![pos2(c.x - s * 0.44, c.y - s * 0.78), pos2(c.x, c.y - s * 0.32), pos2(c.x + s * 0.44, c.y - s * 0.78)],
                st,
            );
            p.line(
                vec![pos2(c.x - s * 0.44, c.y + s * 0.78), pos2(c.x, c.y + s * 0.32), pos2(c.x + s * 0.44, c.y + s * 0.78)],
                st,
            );
        }
        StudioIcon::Cube => {
            let top = pos2(c.x, c.y - s * 0.78);
            let rt = pos2(c.x + s * 0.68, c.y - s * 0.36);
            let rb = pos2(c.x + s * 0.68, c.y + s * 0.38);
            let bot = pos2(c.x, c.y + s * 0.78);
            let lb = pos2(c.x - s * 0.68, c.y + s * 0.38);
            let lt = pos2(c.x - s * 0.68, c.y - s * 0.36);
            p.line(vec![top, rt, rb, bot, lb, lt, top], st);
            p.line_segment([lt, c], st);
            p.line_segment([rt, c], st);
            p.line_segment([c, bot], st);
        }
        StudioIcon::Users => {
            let h1 = pos2(c.x - s * 0.18, c.y - s * 0.30);
            paint_arc(p, h1, s * 0.28, 0.0, 360.0, 16, st);
            paint_arc(p, pos2(h1.x, c.y + s * 0.64), s * 0.52, -168.0, 156.0, 14, st);
            let h2 = pos2(c.x + s * 0.42, c.y - s * 0.24);
            paint_arc(p, h2, s * 0.21, -110.0, 240.0, 12, st);
            paint_arc(p, pos2(h2.x, c.y + s * 0.60), s * 0.40, -105.0, 92.0, 10, st);
        }
        StudioIcon::Spark => {
            let pts = vec![
                pos2(c.x, c.y - s * 0.8),
                pos2(c.x + s * 0.22, c.y - s * 0.22),
                pos2(c.x + s * 0.8, c.y),
                pos2(c.x + s * 0.22, c.y + s * 0.22),
                pos2(c.x, c.y + s * 0.8),
                pos2(c.x - s * 0.22, c.y + s * 0.22),
                pos2(c.x - s * 0.8, c.y),
                pos2(c.x - s * 0.22, c.y - s * 0.22),
                pos2(c.x, c.y - s * 0.8),
            ];
            p.line(pts, st);
        }
        StudioIcon::Scroll => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.15, s * 1.4)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.3, c.y - s * 0.25), pos2(c.x + s * 0.3, c.y - s * 0.25)], st);
            p.line_segment([pos2(c.x - s * 0.3, c.y + s * 0.08), pos2(c.x + s * 0.3, c.y + s * 0.08)], st);
            p.line_segment([pos2(c.x - s * 0.3, c.y + s * 0.4), pos2(c.x + s * 0.12, c.y + s * 0.4)], st);
        }
        StudioIcon::Store => {
            p.line(
                vec![
                    pos2(c.x - s * 0.78, c.y - s * 0.18),
                    pos2(c.x - s * 0.58, c.y - s * 0.65),
                    pos2(c.x + s * 0.58, c.y - s * 0.65),
                    pos2(c.x + s * 0.78, c.y - s * 0.18),
                    pos2(c.x - s * 0.78, c.y - s * 0.18),
                ],
                st,
            );
            p.rect_stroke(
                Rect::from_min_max(pos2(c.x - s * 0.6, c.y - s * 0.18), pos2(c.x + s * 0.6, c.y + s * 0.68)),
                CornerRadius::ZERO,
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.16, c.y + s * 0.68), pos2(c.x - s * 0.16, c.y + s * 0.2)], st);
            p.line_segment([pos2(c.x - s * 0.16, c.y + s * 0.2), pos2(c.x + s * 0.16, c.y + s * 0.2)], st);
            p.line_segment([pos2(c.x + s * 0.16, c.y + s * 0.2), pos2(c.x + s * 0.16, c.y + s * 0.68)], st);
        }
        StudioIcon::MapPin => {
            paint_arc(p, pos2(c.x, c.y - s * 0.22), s * 0.46, -210.0, 240.0, 16, st);
            p.circle_filled(pos2(c.x, c.y - s * 0.22), (sw * 0.95).max(1.3), color);
            p.line_segment([pos2(c.x - s * 0.40, c.y + s * 0.01), pos2(c.x, c.y + s * 0.76)], st);
            p.line_segment([pos2(c.x + s * 0.40, c.y + s * 0.01), pos2(c.x, c.y + s * 0.76)], st);
        }
        StudioIcon::Layers => {
            p.line(
                vec![
                    pos2(c.x, c.y - s * 0.72),
                    pos2(c.x + s * 0.72, c.y - s * 0.34),
                    pos2(c.x, c.y + s * 0.04),
                    pos2(c.x - s * 0.72, c.y - s * 0.34),
                    pos2(c.x, c.y - s * 0.72),
                ],
                st,
            );
            p.line(
                vec![pos2(c.x - s * 0.72, c.y + s * 0.05), pos2(c.x, c.y + s * 0.42), pos2(c.x + s * 0.72, c.y + s * 0.05)],
                st,
            );
            p.line(
                vec![pos2(c.x - s * 0.72, c.y + s * 0.4), pos2(c.x, c.y + s * 0.76), pos2(c.x + s * 0.72, c.y + s * 0.4)],
                st,
            );
        }
        StudioIcon::HelpCircle => {
            paint_arc(p, c, s * 0.75, 0.0, 360.0, 22, st);
            paint_arc(p, pos2(c.x, c.y - s * 0.16), s * 0.22, -165.0, 240.0, 12, st);
            p.line_segment([pos2(c.x + s * 0.05, c.y + s * 0.05), pos2(c.x, c.y + s * 0.22)], st);
            p.circle_filled(pos2(c.x, c.y + s * 0.45), (sw * 0.85).max(1.2), color);
        }
        StudioIcon::Database => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.25, s * 1.38)),
                CornerRadius::same(3),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.62, c.y - s * 0.22), pos2(c.x + s * 0.62, c.y - s * 0.22)], st);
            p.line_segment([pos2(c.x - s * 0.62, c.y + s * 0.22), pos2(c.x + s * 0.62, c.y + s * 0.22)], st);
        }
        StudioIcon::FileCode => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.28, s * 1.52)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line(
                vec![pos2(c.x - s * 0.14, c.y - s * 0.2), pos2(c.x - s * 0.38, c.y + s * 0.05), pos2(c.x - s * 0.14, c.y + s * 0.3)],
                st,
            );
            p.line(
                vec![pos2(c.x + s * 0.14, c.y - s * 0.2), pos2(c.x + s * 0.38, c.y + s * 0.05), pos2(c.x + s * 0.14, c.y + s * 0.3)],
                st,
            );
        }
        StudioIcon::Warning => {
            p.line(
                vec![
                    pos2(c.x, c.y - s * 0.72),
                    pos2(c.x + s * 0.75, c.y + s * 0.65),
                    pos2(c.x - s * 0.75, c.y + s * 0.65),
                    pos2(c.x, c.y - s * 0.72),
                ],
                st,
            );
            p.line_segment([pos2(c.x, c.y - s * 0.2), pos2(c.x, c.y + s * 0.24)], st);
            p.circle_filled(pos2(c.x, c.y + s * 0.44), (sw * 0.8).max(1.2), color);
        }
        StudioIcon::Bug => {
            p.rect_stroke(
                Rect::from_center_size(pos2(c.x, c.y + s * 0.08), vec2(s * 0.85, s * 1.05)),
                CornerRadius::same(4),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.42, c.y - s * 0.02), pos2(c.x + s * 0.42, c.y - s * 0.02)], st);
            p.line_segment([pos2(c.x, c.y - s * 0.02), pos2(c.x, c.y + s * 0.6)], st);
            p.line_segment([pos2(c.x - s * 0.24, c.y - s * 0.46), pos2(c.x - s * 0.48, c.y - s * 0.74)], st);
            p.line_segment([pos2(c.x + s * 0.24, c.y - s * 0.46), pos2(c.x + s * 0.48, c.y - s * 0.74)], st);
            p.line_segment([pos2(c.x - s * 0.44, c.y + s * 0.05), pos2(c.x - s * 0.78, c.y - s * 0.1)], st);
            p.line_segment([pos2(c.x + s * 0.44, c.y + s * 0.05), pos2(c.x + s * 0.78, c.y - s * 0.1)], st);
            p.line_segment([pos2(c.x - s * 0.44, c.y + s * 0.36), pos2(c.x - s * 0.78, c.y + s * 0.52)], st);
            p.line_segment([pos2(c.x + s * 0.44, c.y + s * 0.36), pos2(c.x + s * 0.78, c.y + s * 0.52)], st);
        }
        StudioIcon::Check => {
            p.line(
                vec![
                    pos2(c.x - s * 0.64, c.y + s * 0.04),
                    pos2(c.x - s * 0.16, c.y + s * 0.52),
                    pos2(c.x + s * 0.68, c.y - s * 0.44),
                ],
                st,
            );
        }
        StudioIcon::Close => {
            p.line_segment([pos2(c.x - s * 0.52, c.y - s * 0.52), pos2(c.x + s * 0.52, c.y + s * 0.52)], st);
            p.line_segment([pos2(c.x + s * 0.52, c.y - s * 0.52), pos2(c.x - s * 0.52, c.y + s * 0.52)], st);
        }
        StudioIcon::ChevronDown => {
            p.line(
                vec![
                    pos2(c.x - s * 0.52, c.y - s * 0.20),
                    pos2(c.x, c.y + s * 0.30),
                    pos2(c.x + s * 0.52, c.y - s * 0.20),
                ],
                st,
            );
        }
        StudioIcon::ArrowRight => {
            let tip = pos2(c.x + s * 0.66, c.y);
            p.line_segment([pos2(c.x - s * 0.66, c.y), tip], st);
            paint_arrow_wings(p, tip, 0.0, s * 0.48, 42.0, st);
        }
        StudioIcon::ExternalLink => {
            p.line(
                vec![
                    pos2(c.x + s * 0.08, c.y - s * 0.58),
                    pos2(c.x - s * 0.64, c.y - s * 0.58),
                    pos2(c.x - s * 0.64, c.y + s * 0.64),
                    pos2(c.x + s * 0.58, c.y + s * 0.64),
                    pos2(c.x + s * 0.58, c.y - s * 0.08),
                ],
                st,
            );
            let tip = pos2(c.x + s * 0.68, c.y - s * 0.68);
            p.line_segment([pos2(c.x - s * 0.12, c.y + s * 0.12), tip], st);
            p.line(
                vec![
                    pos2(c.x + s * 0.20, c.y - s * 0.68),
                    tip,
                    pos2(c.x + s * 0.68, c.y - s * 0.20),
                ],
                st,
            );
        }
        StudioIcon::AutoFit => {
            p.line_segment([pos2(c.x - s * 0.76, c.y - s * 0.62), pos2(c.x - s * 0.76, c.y + s * 0.62)], st);
            p.line_segment([pos2(c.x + s * 0.76, c.y - s * 0.62), pos2(c.x + s * 0.76, c.y + s * 0.62)], st);
            let lt = pos2(c.x - s * 0.50, c.y);
            let rt = pos2(c.x + s * 0.50, c.y);
            p.line_segment([lt, rt], st);
            paint_arrow_wings(p, lt, 180.0, s * 0.34, 42.0, st);
            paint_arrow_wings(p, rt, 0.0, s * 0.34, 42.0, st);
        }
        StudioIcon::Reset => {
            let r = s * 0.66;
            let tip = paint_arc(p, c, r, 145.0, -285.0, 20, st);
            paint_arrow_wings(p, tip, -230.0, s * 0.42, 42.0, st);
        }
        StudioIcon::DensityComfy => {
            for dy in [-0.54_f32, 0.0, 0.54] {
                p.line_segment(
                    [pos2(c.x - s * 0.68, c.y + s * dy), pos2(c.x + s * 0.68, c.y + s * dy)],
                    st,
                );
            }
        }
        StudioIcon::DensityCompact => {
            for dy in [-0.63_f32, -0.21, 0.21, 0.63] {
                p.line_segment(
                    [pos2(c.x - s * 0.68, c.y + s * dy), pos2(c.x + s * 0.68, c.y + s * dy)],
                    st,
                );
            }
        }
        StudioIcon::Upload => {
            let tip = pos2(c.x, c.y - s * 0.70);
            p.line_segment([pos2(c.x, c.y + s * 0.30), tip], st);
            paint_arrow_wings(p, tip, -90.0, s * 0.44, 42.0, st);
            p.line(
                vec![
                    pos2(c.x - s * 0.68, c.y + s * 0.35),
                    pos2(c.x - s * 0.68, c.y + s * 0.68),
                    pos2(c.x + s * 0.68, c.y + s * 0.68),
                    pos2(c.x + s * 0.68, c.y + s * 0.35),
                ],
                st,
            );
        }
        StudioIcon::Replace => {
            let rt = pos2(c.x + s * 0.66, c.y - s * 0.30);
            p.line_segment([pos2(c.x - s * 0.64, c.y - s * 0.30), rt], st);
            paint_arrow_wings(p, rt, 0.0, s * 0.38, 42.0, st);
            let lt = pos2(c.x - s * 0.66, c.y + s * 0.30);
            p.line_segment([pos2(c.x + s * 0.64, c.y + s * 0.30), lt], st);
            paint_arrow_wings(p, lt, 180.0, s * 0.38, 42.0, st);
        }
        StudioIcon::SpriteGrid => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.48, s * 1.48)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x, c.y - s * 0.74), pos2(c.x, c.y + s * 0.74)], st);
            p.line_segment([pos2(c.x - s * 0.74, c.y), pos2(c.x + s * 0.74, c.y)], st);
        }
        StudioIcon::ContactSheet => {
            p.rect_stroke(
                Rect::from_center_size(c, vec2(s * 1.62, s * 1.28)),
                CornerRadius::same(2),
                st,
                StrokeKind::Middle,
            );
            p.line_segment([pos2(c.x - s * 0.27, c.y - s * 0.64), pos2(c.x - s * 0.27, c.y + s * 0.64)], st);
            p.line_segment([pos2(c.x + s * 0.27, c.y - s * 0.64), pos2(c.x + s * 0.27, c.y + s * 0.64)], st);
            p.line_segment([pos2(c.x - s * 0.81, c.y), pos2(c.x + s * 0.81, c.y)], st);
        }
        StudioIcon::ExpandHeight => {
            p.line_segment([pos2(c.x - s * 0.62, c.y - s * 0.76), pos2(c.x + s * 0.62, c.y - s * 0.76)], st);
            p.line_segment([pos2(c.x - s * 0.62, c.y + s * 0.76), pos2(c.x + s * 0.62, c.y + s * 0.76)], st);
            let top = pos2(c.x, c.y - s * 0.50);
            let bot = pos2(c.x, c.y + s * 0.50);
            p.line_segment([top, bot], st);
            paint_arrow_wings(p, top, -90.0, s * 0.34, 42.0, st);
            paint_arrow_wings(p, bot, 90.0, s * 0.34, 42.0, st);
        }
        StudioIcon::FitWidth => {
            p.line(
                vec![pos2(c.x - s * 0.42, c.y - s * 0.68), pos2(c.x - s * 0.74, c.y - s * 0.68), pos2(c.x - s * 0.74, c.y + s * 0.68), pos2(c.x - s * 0.42, c.y + s * 0.68)],
                st,
            );
            p.line(
                vec![pos2(c.x + s * 0.42, c.y - s * 0.68), pos2(c.x + s * 0.74, c.y - s * 0.68), pos2(c.x + s * 0.74, c.y + s * 0.68), pos2(c.x + s * 0.42, c.y + s * 0.68)],
                st,
            );
            let lt = pos2(c.x - s * 0.46, c.y);
            let rt = pos2(c.x + s * 0.46, c.y);
            p.line_segment([lt, rt], st);
            paint_arrow_wings(p, lt, 180.0, s * 0.30, 42.0, st);
            paint_arrow_wings(p, rt, 0.0, s * 0.30, 42.0, st);
        }
        StudioIcon::CropBound => {
            let r = s * 0.72;
            let k = s * 0.34;
            p.line(vec![pos2(c.x - r, c.y - r + k), pos2(c.x - r, c.y - r), pos2(c.x - r + k, c.y - r)], st);
            p.line(vec![pos2(c.x + r - k, c.y - r), pos2(c.x + r, c.y - r), pos2(c.x + r, c.y - r + k)], st);
            p.line(vec![pos2(c.x - r, c.y + r - k), pos2(c.x - r, c.y + r), pos2(c.x - r + k, c.y + r)], st);
            p.line(vec![pos2(c.x + r - k, c.y + r), pos2(c.x + r, c.y + r), pos2(c.x + r, c.y + r - k)], st);
            p.circle_filled(c, (sw * 0.85).max(1.2), color);
        }
        StudioIcon::Settings => {
            paint_arc(p, c, s * 0.28, 0.0, 360.0, 16, st);
            paint_arc(p, c, s * 0.56, 0.0, 360.0, 20, st);
            for i in 0..6 {
                let rad = (i as f32 * 60.0).to_radians();
                p.line_segment(
                    [
                        pos2(c.x + s * 0.56 * rad.cos(), c.y + s * 0.56 * rad.sin()),
                        pos2(c.x + s * 0.82 * rad.cos(), c.y + s * 0.82 * rad.sin()),
                    ],
                    st,
                );
            }
        }
        StudioIcon::Refresh => {
            let r = s * 0.66;
            let tip = paint_arc(p, c, r, 35.0, 285.0, 20, st);
            paint_arrow_wings(p, tip, 50.0, s * 0.42, 42.0, st);
        }
        StudioIcon::Key => {
            let bow = pos2(c.x - s * 0.34, c.y);
            paint_arc(p, bow, s * 0.38, 0.0, 360.0, 18, st);
            p.circle_filled(pos2(bow.x - s * 0.08, bow.y), (sw * 0.75).max(1.0), color);
            p.line_segment([pos2(bow.x + s * 0.38, c.y), pos2(c.x + s * 0.76, c.y)], st);
            p.line_segment([pos2(c.x + s * 0.42, c.y), pos2(c.x + s * 0.42, c.y + s * 0.34)], st);
            p.line_segment([pos2(c.x + s * 0.70, c.y), pos2(c.x + s * 0.70, c.y + s * 0.26)], st);
        }
        StudioIcon::Info => {
            paint_arc(p, c, s * 0.75, 0.0, 360.0, 22, st);
            p.circle_filled(pos2(c.x, c.y - s * 0.34), (sw * 0.85).max(1.2), color);
            p.line_segment([pos2(c.x, c.y - s * 0.06), pos2(c.x, c.y + s * 0.44)], st);
        }
    }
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
            ACCENT_SOLID,
            lerp_color(ACCENT_SOLID, ACCENT, 0.42),
            lerp_color(ACCENT_SOLID, BG_CANVAS, 0.22),
            ACCENT.gamma_multiply(0.85),
            ACCENT_HOVER,
            Color32::WHITE,
            Color32::WHITE,
            BEVEL_PRIMARY_TOP,
        ),
        ButtonVariant::Active => (
            ACCENT_TINT,
            lerp_color(ACCENT_TINT, BG_HOVER, 0.38),
            ACCENT_TINT,
            ACCENT.gamma_multiply(0.85),
            ACCENT_HOVER,
            ACCENT_TEXT,
            Color32::WHITE,
            BEVEL_TOP,
        ),
        ButtonVariant::AccentSubtle => (
            lerp_color(BG_BTN_ALT, ACCENT_TINT, 0.65),
            lerp_color(ACCENT_TINT, ACCENT_SOLID, 0.30),
            ACCENT_TINT,
            lerp_color(BORDER, ACCENT, 0.45),
            ACCENT,
            ACCENT_TEXT,
            Color32::WHITE,
            BEVEL_TOP,
        ),
        ButtonVariant::Ghost => (
            Color32::TRANSPARENT,
            BG_HOVER,
            BG_ACTIVE,
            Color32::TRANSPARENT,
            BORDER,
            TEXT_SECONDARY,
            TEXT_PRIMARY,
            lerp_color(Color32::TRANSPARENT, BEVEL_TOP, hover_t),
        ),
        ButtonVariant::Danger => (
            DANGER_DARK,
            DANGER_HOVER,
            lerp_color(DANGER_DARK, DANGER_HOVER, 0.45),
            DANGER.gamma_multiply(0.50),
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
    let galley = if label.is_empty() {
        None
    } else {
        Some(ui.painter().layout_no_wrap(
            label.to_string(),
            FontId::proportional(font_size),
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
        .animate_bool_with_time(resp.id.with("hov"), hovered, 0.12);
    let press_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("prs"), pressed, 0.12);
    let y_off = press_t * 0.5;
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);

    let radius = CornerRadius::same(5);
    let p = ui.painter();
    if eff_bg != Color32::TRANSPARENT {
        p.rect_filled(rect, radius, eff_bg);
    }
    if eff_bd != Color32::TRANSPARENT {
        p.rect_stroke(rect, radius, Stroke::new(1.0, eff_bd), StrokeKind::Inside);
    }
    paint_bevel_top(p, rect, 4.0, eff_bevel);

    let cy = rect.center().y + y_off;
    let mut x = rect.center().x - inner_w * 0.5;
    if let Some(ic) = icon {
        paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, ic, eff_fg);
        x += icon_sz + gap;
    }
    if let Some(g) = galley {
        p.galley(pos2(x, cy - g.size().y * 0.5), g, eff_fg);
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
    studio_btn_impl(ui, icon, label, variant, enabled, 25.0, 11.0, 7.5, 12.5, 4.5)
}

#[allow(dead_code)]
pub fn studio_compact_btn(
    ui: &mut Ui,
    icon: Option<StudioIcon>,
    label: &str,
    variant: ButtonVariant,
    enabled: bool,
) -> Response {
    studio_btn_impl(ui, icon, label, variant, enabled, 22.0, 10.5, 6.5, 11.5, 4.0)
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

    let r_px = if size <= 22.0 { 4 } else { 5 };
    let radius = CornerRadius::same(r_px);
    let p = ui.painter();
    if eff_bg != Color32::TRANSPARENT {
        p.rect_filled(rect, radius, eff_bg);
    }
    if eff_bd != Color32::TRANSPARENT {
        p.rect_stroke(rect, radius, Stroke::new(1.0, eff_bd), StrokeKind::Inside);
    }
    paint_bevel_top(p, rect, 3.5, eff_bevel);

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
    let font_id = FontId::proportional(10.8);
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_string(), font_id, TEXT_PRIMARY);
    let pad_x = 7.5;
    let icon_sz = 12.0;
    let gap = 4.5;
    let dot_extra = if dot_color.is_some() { 5.5 + 5.0 } else { 0.0 };
    let w = pad_x * 2.0 + icon_sz + gap + galley.size().x + dot_extra;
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

    let radius = CornerRadius::same(5);
    let p = ui.painter();
    p.rect_filled(rect, radius, eff_bg);
    p.rect_stroke(rect, radius, Stroke::new(1.0, eff_bd), StrokeKind::Inside);
    paint_bevel_top(p, rect, 4.0, bevel);

    let cy = rect.center().y + y_off;
    let mut x = rect.left() + pad_x;
    paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, icon, icon_fg);
    x += icon_sz + gap;
    let tw = galley.size().x;
    let th = galley.size().y;
    p.galley(pos2(x, cy - th * 0.5), galley, text_fg);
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
    let font_id = FontId::proportional(11.0);
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_string(), font_id, TEXT_PRIMARY);
    let pad_x = 7.5;
    let icon_sz = 12.5;
    let gap = 4.5;
    let chev_gap = 4.0;
    let chev_sz = 9.5;
    let w = pad_x * 2.0 + icon_sz + gap + galley.size().x + chev_gap + chev_sz;
    let h = 25.0;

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
        ButtonVariant::Secondary
    };
    let (eff_bg, eff_bd, eff_fg, eff_bevel) = variant_palette(variant, enabled, hover_t, press_t);
    let chev_fg = if is_open {
        ACCENT_TEXT
    } else if !enabled {
        TEXT_DIM
    } else {
        lerp_color(TEXT_MUTED, TEXT_PRIMARY, hover_t)
    };

    let radius = CornerRadius::same(5);
    let p = ui.painter();
    p.rect_filled(rect, radius, eff_bg);
    p.rect_stroke(rect, radius, Stroke::new(1.0, eff_bd), StrokeKind::Inside);
    paint_bevel_top(p, rect, 4.0, eff_bevel);

    let cy = rect.center().y + y_off;
    let mut x = rect.left() + pad_x;
    paint_icon(p, pos2(x + icon_sz * 0.5, cy), icon_sz, icon, eff_fg);
    x += icon_sz + gap;
    let tw = galley.size().x;
    let th = galley.size().y;
    p.galley(pos2(x, cy - th * 0.5), galley, eff_fg);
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
    let h = height.max(10.0);
    let (rect, _) = ui.allocate_exact_size(vec2(3.0, h), Sense::hover());
    let cx = rect.center().x;
    ui.painter().line_segment(
        [pos2(cx, rect.top()), pos2(cx, rect.bottom())],
        Stroke::new(1.0, BORDER_LIGHT.gamma_multiply(0.65)),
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
    p.rect_filled(rect, CornerRadius::same(5), eff_bg);
    if eff_bd != Color32::TRANSPARENT {
        p.rect_stroke(
            rect,
            CornerRadius::same(5),
            Stroke::new(1.0, eff_bd),
            StrokeKind::Inside,
        );
    }
    paint_bevel_top(p, rect, 4.0, bevel);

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
        p.rect_filled(rect, CornerRadius::same(4), eff_bg);
        p.rect_stroke(
            rect,
            CornerRadius::same(4),
            Stroke::new(1.0, eff_bd),
            StrokeKind::Inside,
        );
        paint_bevel_top(
            p,
            rect,
            3.5,
            lerp_color(Color32::TRANSPARENT, BEVEL_TOP, hover_t * (1.0 - press_t)),
        );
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

pub fn draw_sidebar(ui: &mut Ui, active: ActiveModule) -> SidebarClick {
    let mut action = SidebarClick::None;
    let panel_rect = ui.max_rect();
    ui.painter()
        .rect_filled(panel_rect, CornerRadius::ZERO, BG_SIDEBAR);
    ui.painter().line_segment(
        [
            pos2(panel_rect.right() - 0.5, panel_rect.top()),
            pos2(panel_rect.right() - 0.5, panel_rect.bottom()),
        ],
        Stroke::new(1.0, BORDER),
    );

    ui.vertical_centered(|ui| {
        ui.add_space(10.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Docs,
            "Docs",
            active == ActiveModule::Docs,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::Docs);
        }
        ui.add_space(4.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Parser,
            "ParserStudio",
            active == ActiveModule::ParserStudio,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::ParserStudio);
        }
        ui.add_space(4.0);
        if sidebar_icon_btn(
            ui,
            SidebarIconKind::Sprite,
            "SpriteStudio",
            active == ActiveModule::SpriteStudio,
        )
        .clicked()
        {
            action = SidebarClick::Switch(ActiveModule::SpriteStudio);
        }

        let bottom_reserve = 104.0;
        let rem = (ui.available_height() - bottom_reserve).max(0.0);
        ui.add_space(rem);

        let (sep_rect, _) = ui.allocate_exact_size(vec2(24.0, 1.0), Sense::hover());
        ui.painter()
            .rect_filled(sep_rect, CornerRadius::ZERO, BORDER);
        ui.add_space(6.0);

        if sidebar_icon_btn(ui, SidebarIconKind::License, "License", false).clicked() {
            action = SidebarClick::OpenLicense;
        }
        ui.add_space(4.0);
        if sidebar_icon_btn(ui, SidebarIconKind::About, "About", false).clicked() {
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
    License,
    About,
}

fn sidebar_icon_btn(ui: &mut Ui, kind: SidebarIconKind, tooltip: &str, active: bool) -> Response {
    let (rect, resp) = ui.allocate_exact_size(vec2(50.0, 44.0), Sense::click());
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    let btn_rect = Rect::from_min_size(pos2(rect.left() + 8.0, rect.top() + 5.0), vec2(34.0, 34.0));
    let hover_t = ui
        .ctx()
        .animate_bool_with_time(resp.id.with("hov"), resp.hovered(), 0.12);
    let press_t = ui.ctx().animate_bool_with_time(
        resp.id.with("prs"),
        resp.is_pointer_button_down_on(),
        0.12,
    );
    let y_off = press_t * 0.5;

    let p = ui.painter();
    if active {
        p.rect_filled(btn_rect, CornerRadius::same(7), ACCENT_TINT);
        p.rect_stroke(
            btn_rect,
            CornerRadius::same(7),
            Stroke::new(1.0, ACCENT.gamma_multiply(0.55)),
            StrokeKind::Inside,
        );
        paint_bevel_top(p, btn_rect, 4.5, BEVEL_TOP);
        let pill = Rect::from_min_size(pos2(rect.left(), rect.top() + 13.0), vec2(2.5, 18.0));
        p.rect_filled(pill, CornerRadius::same(1), ACCENT);
    } else if hover_t > 0.001 {
        let bg = lerp_color(Color32::TRANSPARENT, BG_HOVER, hover_t);
        let bd = lerp_color(Color32::TRANSPARENT, BORDER, hover_t);
        p.rect_filled(btn_rect, CornerRadius::same(7), bg);
        p.rect_stroke(
            btn_rect,
            CornerRadius::same(7),
            Stroke::new(1.0, bd),
            StrokeKind::Inside,
        );
        paint_bevel_top(
            p,
            btn_rect,
            4.5,
            lerp_color(Color32::TRANSPARENT, BEVEL_TOP, hover_t),
        );
    }

    let color = if active {
        ACCENT_TEXT
    } else {
        lerp_color(TEXT_DIM, TEXT_PRIMARY, hover_t)
    };
    let c = pos2(btn_rect.center().x, btn_rect.center().y + y_off);
    let stroke = Stroke::new(1.45, color);

    match kind {
        SidebarIconKind::Parser => {
            // Precision structured data table with schema header & key column
            let outer = Rect::from_center_size(c, vec2(16.5, 15.5));
            p.rect_stroke(outer, CornerRadius::same(2), stroke, StrokeKind::Middle);
            let hy = outer.top() + 4.4;
            p.line_segment([pos2(outer.left(), hy), pos2(outer.right(), hy)], stroke);
            let kx = outer.left() + 5.2;
            p.line_segment([pos2(kx, hy), pos2(kx, outer.bottom())], stroke);
            for ry in [hy + 3.6, hy + 7.2] {
                p.line_segment(
                    [pos2(kx + 2.4, ry), pos2(outer.right() - 2.4, ry)],
                    Stroke::new(1.3, color.gamma_multiply(0.85)),
                );
            }
            p.circle_filled(pos2(outer.left() + 2.6, outer.top() + 2.2), 1.1, color);
        }
        SidebarIconKind::Sprite => {
            // Precision atlas frame with 2x2 grid & outer corner reticle ticks
            let inner = Rect::from_center_size(c, vec2(13.0, 13.0));
            p.rect_stroke(inner, CornerRadius::same(2), stroke, StrokeKind::Middle);
            p.line_segment([pos2(c.x, inner.top()), pos2(c.x, inner.bottom())], stroke);
            p.line_segment([pos2(inner.left(), c.y), pos2(inner.right(), c.y)], stroke);
            p.rect_filled(
                Rect::from_min_max(
                    pos2(inner.left() + 1.6, inner.top() + 1.6),
                    pos2(c.x - 1.2, c.y - 1.2),
                ),
                CornerRadius::ZERO,
                color.gamma_multiply(0.35),
            );
            let r = 8.8;
            let k = 2.6;
            let ret_st = Stroke::new(1.25, color.gamma_multiply(0.85));
            p.line(vec![pos2(c.x - r, c.y - r + k), pos2(c.x - r, c.y - r), pos2(c.x - r + k, c.y - r)], ret_st);
            p.line(vec![pos2(c.x + r - k, c.y - r), pos2(c.x + r, c.y - r), pos2(c.x + r, c.y - r + k)], ret_st);
            p.line(vec![pos2(c.x - r, c.y + r - k), pos2(c.x - r, c.y + r), pos2(c.x - r + k, c.y + r)], ret_st);
            p.line(vec![pos2(c.x + r - k, c.y + r), pos2(c.x + r, c.y + r), pos2(c.x + r, c.y + r - k)], ret_st);
        }
        SidebarIconKind::Docs => {
            paint_icon(p, c, 17.5, StudioIcon::FileCode, color);
        }
        SidebarIconKind::License => {
            paint_icon(p, c, 17.5, StudioIcon::Key, color);
        }
        SidebarIconKind::About => {
            paint_icon(p, c, 17.5, StudioIcon::Info, color);
        }
    }

    resp.on_hover_text(tooltip)
}

pub fn draw_status_bar(ui: &mut Ui, led: LicenseLedState, status_msg: &str) {
    let rect = ui.max_rect();
    let is_maximized = ui.ctx().input(|i| i.viewport().maximized.unwrap_or(false));
    {
        let p = ui.painter();
        p.rect_filled(rect, CornerRadius::ZERO, BG_FOOTER);
        p.line_segment(
            [
                pos2(rect.left(), rect.top() + 0.5),
                pos2(rect.right(), rect.top() + 0.5),
            ],
            Stroke::new(1.0, BORDER),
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
        FontId::proportional(9.5),
        badge_col,
    );
    let pill_w = 10.0 + 6.0 + 6.0 + badge_galley.size().x + 9.0;
    let pill_rect = Rect::from_min_size(pos2(rect.left() + 10.0, cy - 9.5), vec2(pill_w, 19.0));
    ui.painter()
        .rect_filled(pill_rect, CornerRadius::same(5), BG_PANEL_SUB);
    ui.painter().rect_stroke(
        pill_rect,
        CornerRadius::same(5),
        Stroke::new(1.0, badge_col.gamma_multiply(0.38)),
        StrokeKind::Inside,
    );
    paint_bevel_top(ui.painter(), pill_rect, 4.0, BEVEL_TOP);

    let dot_pos = pos2(pill_rect.left() + 11.0, cy);
    ui.painter()
        .circle_filled(dot_pos, 4.5, badge_col.gamma_multiply(0.22));
    ui.painter().circle_filled(dot_pos, 2.6, badge_col);
    ui.painter().galley(
        pos2(pill_rect.left() + 20.0, cy - badge_galley.size().y * 0.5),
        badge_galley,
        badge_col,
    );

    let clean_status = theme::pretty_path(status_msg);
    ui.painter().text(
        pos2(pill_rect.right() + 10.0, cy),
        Align2::LEFT_CENTER,
        &clean_status,
        FontId::proportional(10.5),
        TEXT_SECONDARY,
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
            Stroke::new(1.2, grip_col),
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
    let radius = CornerRadius::same(5);
    p.rect_filled(rect, radius, eff_bg);
    p.rect_stroke(rect, radius, Stroke::new(1.0, eff_bd), StrokeKind::Inside);
    paint_bevel_top(p, rect, 4.0, eff_bevel);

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
            ctx.request_repaint();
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
                        let (st_col, st_txt) = match led {
                            LicenseLedState::Granted => (SUCCESS, "LICENSED"),
                            LicenseLedState::Cached => (AMBER, "OFFLINE GRACE"),
                            LicenseLedState::Checking => (AMBER, "VERIFYING"),
                            LicenseLedState::Expired => (DANGER, "EXPIRED"),
                            LicenseLedState::Unlicensed => (DANGER, "UNLICENSED"),
                        };
                        let (dot_r, _) = ui.allocate_exact_size(vec2(8.0, 12.0), Sense::hover());
                        ui.painter().circle_filled(dot_r.center(), 3.0, st_col);
                        ui.label(RichText::new(st_txt).color(st_col).size(11.0).strong());
                    });
                    ui.add_space(5.0);

                    let canonical_hwid = lm.canonical_hwid();
                    let copied_recently = state
                        .hwid_copied_at
                        .is_some_and(|t| t.elapsed() < std::time::Duration::from_secs(2));
                    if copied_recently {
                        ctx.request_repaint_after(std::time::Duration::from_millis(200));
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

pub fn draw_about_modal(ctx: &egui::Context, open: &mut bool, logo: Option<&TextureHandle>) {
    if !*open {
        return;
    }
    ctx.request_repaint();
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
                // Machined Carbon emblem card with subtle ACCENT / SKY orbital pulse
                let (box_rect, _) = ui.allocate_exact_size(vec2(82.0, 82.0), Sense::hover());
                let t = ui.input(|i| i.time) as f32;
                let p = ui.painter();
                p.rect_filled(box_rect, CornerRadius::same(12), BG_PANEL_SUB);
                p.rect_stroke(
                    box_rect,
                    CornerRadius::same(12),
                    Stroke::new(1.0, BORDER),
                    StrokeKind::Inside,
                );
                paint_bevel_top(p, box_rect, 6.0, BEVEL_TOP);

                let center = box_rect.center();
                let radius = 34.5;
                p.circle_stroke(center, radius, Stroke::new(1.0, BORDER_LIGHT.gamma_multiply(0.55)));
                let segs = 32;
                for s_idx in 0..segs {
                    let frac = s_idx as f32 / segs as f32;
                    let a0 = t * 1.6 + frac * TAU;
                    let a1 = a0 + TAU / segs as f32;
                    let wave = (frac * TAU - t * 1.8).cos() * 0.5 + 0.5;
                    let base = lerp_color(ACCENT, SKY, (frac * TAU).sin() * 0.5 + 0.5);
                    let col = base.gamma_multiply(0.18 + 0.72 * wave * wave);
                    p.line_segment(
                        [
                            pos2(center.x + radius * a0.cos(), center.y + radius * a0.sin()),
                            pos2(center.x + radius * a1.cos(), center.y + radius * a1.sin()),
                        ],
                        Stroke::new(2.0, col),
                    );
                }
                if let Some(tex) = logo {
                    let icon_rect = Rect::from_center_size(center, vec2(48.0, 48.0));
                    p.image(
                        tex.id(),
                        icon_rect,
                        Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
                        Color32::WHITE,
                    );
                }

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
