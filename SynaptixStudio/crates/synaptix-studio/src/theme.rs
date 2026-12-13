#![allow(dead_code)]

use eframe::egui::{
    self, Color32, ColorImage, CornerRadius, FontData, FontDefinitions, FontFamily, FontId, Frame,
    IconData, Margin, Shadow, Stroke, TextStyle, TextureHandle, TextureOptions, Visuals,
};
use std::sync::Arc;

pub const BEVEL_TOP: Color32 = Color32::from_rgba_premultiplied(15, 15, 15, 15);
pub const BEVEL_PRIMARY_TOP: Color32 = Color32::from_rgba_premultiplied(42, 42, 42, 42);

pub const BG_SIDEBAR: Color32 = Color32::from_rgb(0x0D, 0x10, 0x15);
pub const BG_FOOTER: Color32 = Color32::from_rgb(0x0D, 0x10, 0x15);
pub const BG_TITLE_BOT: Color32 = Color32::from_rgb(0x10, 0x13, 0x1A);
pub const BG_CANVAS: Color32 = Color32::from_rgb(0x11, 0x14, 0x1C);
pub const BG_PANEL_SUB: Color32 = Color32::from_rgb(0x15, 0x19, 0x22);
pub const BG_MAIN: Color32 = Color32::from_rgb(0x18, 0x1D, 0x27);
pub const BG_ROW_ALT: Color32 = Color32::from_rgb(0x1B, 0x20, 0x2C);
pub const BG_CARD: Color32 = Color32::from_rgb(0x1F, 0x25, 0x32);
pub const BG_BTN_ALT: Color32 = Color32::from_rgb(0x24, 0x2B, 0x3A);
pub const BG_HOVER: Color32 = Color32::from_rgb(0x2C, 0x35, 0x47);
pub const BG_ACTIVE: Color32 = Color32::from_rgb(0x33, 0x3E, 0x54);

pub const BORDER: Color32 = Color32::from_rgb(0x28, 0x30, 0x41);
pub const BORDER_LIGHT: Color32 = Color32::from_rgb(0x36, 0x41, 0x58);
pub const BORDER_HOVER: Color32 = Color32::from_rgb(0x4B, 0x5A, 0x7A);

pub const ACCENT: Color32 = Color32::from_rgb(0x2E, 0xC4, 0xB6);
pub const ACCENT_HOVER: Color32 = Color32::from_rgb(0x45, 0xD6, 0xC8);
pub const ACCENT_SOLID: Color32 = Color32::from_rgb(0x1D, 0x84, 0x7C);
pub const ACCENT_TINT: Color32 = Color32::from_rgb(0x16, 0x2B, 0x2E);
pub const ACCENT_TEXT: Color32 = Color32::from_rgb(0x7E, 0xE8, 0xDE);

pub const TEXT_PRIMARY: Color32 = Color32::from_rgb(0xE6, 0xEA, 0xF2);
pub const TEXT_SECONDARY: Color32 = Color32::from_rgb(0xA6, 0xB1, 0xC6);
pub const TEXT_MUTED: Color32 = Color32::from_rgb(0x78, 0x84, 0x9E);
pub const TEXT_DIM: Color32 = Color32::from_rgb(0x52, 0x5D, 0x75);
pub const TEXT_BLUE: Color32 = Color32::from_rgb(0x82, 0xBB, 0xF8);

pub const SKY: Color32 = Color32::from_rgb(0x7A, 0xB6, 0xF5);
pub const SKY_TINT: Color32 = Color32::from_rgb(0x19, 0x27, 0x3B);
pub const VIOLET: Color32 = Color32::from_rgb(0xBA, 0x96, 0xF0);
pub const VIOLET_TINT: Color32 = Color32::from_rgb(0x26, 0x1F, 0x38);
pub const AMBER: Color32 = Color32::from_rgb(0xEE, 0xC3, 0x6E);
pub const AMBER_TINT: Color32 = Color32::from_rgb(0x2E, 0x26, 0x19);

pub const DANGER: Color32 = Color32::from_rgb(0xEB, 0x6F, 0x7C);
pub const DANGER_DARK: Color32 = Color32::from_rgb(0x36, 0x1D, 0x25);
pub const DANGER_HOVER: Color32 = Color32::from_rgb(0xC2, 0x4E, 0x5B);
pub const SUCCESS: Color32 = Color32::from_rgb(0x4E, 0xD1, 0x8B);
pub const SUCCESS_DARK: Color32 = Color32::from_rgb(0x16, 0x31, 0x26);
pub const DISCORD: Color32 = Color32::from_rgb(0x58, 0x65, 0xF2);

pub const TYPE_CODE: Color32 = Color32::from_rgb(0x63, 0xD6, 0xC8);
pub const TYPE_STRING: Color32 = Color32::from_rgb(0xF2, 0xCE, 0x8A);
pub const TYPE_INT: Color32 = Color32::from_rgb(0x82, 0xBB, 0xF8);
pub const TYPE_FLOAT: Color32 = Color32::from_rgb(0x64, 0xDC, 0x9E);
pub const TYPE_HEX: Color32 = Color32::from_rgb(0xC9, 0xA0, 0xFA);
pub const TYPE_NIBBLES: Color32 = Color32::from_rgb(0xE3, 0xA8, 0x96);
pub const TYPE_RAW: Color32 = Color32::from_rgb(0x96, 0xA0, 0xB8);
pub const TYPE_ZERO: Color32 = Color32::from_rgb(0x4B, 0x55, 0x6E);

/// Strip Windows verbatim path prefix (`\\?\` / `\\?\UNC\`) for clean UI display.
pub fn pretty_path(raw: &str) -> String {
    if let Some(rest) = raw.strip_prefix(r"\\?\UNC\") {
        format!(r"\\{rest}")
    } else if let Some(rest) = raw.strip_prefix(r"\\?\") {
        rest.to_string()
    } else {
        raw.to_string()
    }
}

/// Abbreviate a path to `...\Parent\Leaf` for compact headers while keeping full path in tooltips.
pub fn short_path(raw: &str) -> String {
    let clean = pretty_path(raw);
    let parts: Vec<&str> = clean.split(['\\', '/']).filter(|s| !s.is_empty()).collect();
    if parts.len() <= 2 {
        clean
    } else {
        format!("...\\{}\\{}", parts[parts.len() - 2], parts[parts.len() - 1])
    }
}

/// Format an integer with comma thousands separators (e.g. `10433` -> `"10,433"`).
pub fn format_count(n: usize) -> String {
    let s = n.to_string();
    let mut out = String::with_capacity(s.len() + s.len() / 3);
    for (i, ch) in s.chars().rev().enumerate() {
        if i > 0 && i % 3 == 0 {
            out.push(',');
        }
        out.push(ch);
    }
    out.chars().rev().collect()
}

static ICON_ICO_BYTES: &[u8] = include_bytes!("../assets/icon.ico");
static INTER_REGULAR: &[u8] = include_bytes!("../assets/fonts/Inter-Regular.ttf");
static INTER_BOLD: &[u8] = include_bytes!("../assets/fonts/Inter-Bold.ttf");
static JB_MONO_REGULAR: &[u8] = include_bytes!("../assets/fonts/JetBrainsMono-Regular.ttf");
static JB_MONO_BOLD: &[u8] = include_bytes!("../assets/fonts/JetBrainsMono-Bold.ttf");

pub fn load_app_icon_data() -> Option<IconData> {
    let img = image::load_from_memory_with_format(ICON_ICO_BYTES, image::ImageFormat::Ico).ok()?;
    let rgba = img.into_rgba8();
    Some(IconData {
        width: rgba.width(),
        height: rgba.height(),
        rgba: rgba.into_raw(),
    })
}

pub fn load_app_logo_texture(ctx: &egui::Context) -> Option<TextureHandle> {
    let img = image::load_from_memory_with_format(ICON_ICO_BYTES, image::ImageFormat::Ico).ok()?;
    let rgba = img.into_rgba8();
    let size = [rgba.width() as usize, rgba.height() as usize];
    let color_img = ColorImage::from_rgba_unmultiplied(size, rgba.as_raw());
    Some(ctx.load_texture("synaptix_logo", color_img, TextureOptions::LINEAR))
}

pub fn configure_fonts_and_style(ctx: &egui::Context) {
    let mut fonts = FontDefinitions::default();
    fonts.font_data.insert(
        "inter_regular".to_owned(),
        Arc::new(FontData::from_static(INTER_REGULAR)),
    );
    fonts.font_data.insert(
        "inter_bold".to_owned(),
        Arc::new(FontData::from_static(INTER_BOLD)),
    );
    fonts.font_data.insert(
        "jb_mono".to_owned(),
        Arc::new(FontData::from_static(JB_MONO_REGULAR)),
    );
    fonts.font_data.insert(
        "jb_mono_bold".to_owned(),
        Arc::new(FontData::from_static(JB_MONO_BOLD)),
    );

    if let Some(prop) = fonts.families.get_mut(&FontFamily::Proportional) {
        prop.insert(0, "inter_regular".to_owned());
        prop.insert(1, "inter_bold".to_owned());
    }
    if let Some(mono) = fonts.families.get_mut(&FontFamily::Monospace) {
        mono.insert(0, "jb_mono".to_owned());
        mono.insert(1, "jb_mono_bold".to_owned());
    }

    // Runtime Windows fallback fonts for Cyrillic (ru-ru), Thai (th-th), and Korean (ko-kr)
    let fallback_fonts: [(&str, &str); 3] = [
        ("win_tahoma", r"C:\Windows\Fonts\tahoma.ttf"),
        ("win_leelawui", r"C:\Windows\Fonts\leelawui.ttf"),
        ("win_malgun", r"C:\Windows\Fonts\malgun.ttf"),
    ];
    for (key, path) in fallback_fonts {
        if let Ok(bytes) = std::fs::read(path) {
            fonts
                .font_data
                .insert(key.to_owned(), Arc::new(FontData::from_owned(bytes)));
            if let Some(prop) = fonts.families.get_mut(&FontFamily::Proportional) {
                prop.push(key.to_owned());
            }
            if let Some(mono) = fonts.families.get_mut(&FontFamily::Monospace) {
                mono.push(key.to_owned());
            }
        }
    }
    ctx.set_fonts(fonts);

    let mut style = (*ctx.style_of(egui::Theme::Dark)).clone();
    style.text_styles.insert(TextStyle::Body, FontId::proportional(12.0));
    style.text_styles.insert(TextStyle::Button, FontId::proportional(11.5));
    style.text_styles.insert(TextStyle::Small, FontId::proportional(10.0));
    style.text_styles.insert(TextStyle::Heading, FontId::proportional(14.0));
    style.text_styles.insert(TextStyle::Monospace, FontId::monospace(11.0));

    style.spacing.item_spacing = egui::vec2(6.0, 6.0);
    style.spacing.button_padding = egui::vec2(9.0, 5.0);
    style.spacing.menu_margin = Margin::same(6);

    let mut scroll = egui::style::ScrollStyle::solid();
    scroll.floating = false;
    scroll.bar_width = 10.0;
    scroll.handle_min_length = 36.0;
    scroll.bar_inner_margin = 3.0;
    scroll.bar_outer_margin = 5.0;
    style.spacing.scroll = scroll;

    style.interaction.resize_grab_radius_side = 3.0;
    style.interaction.resize_grab_radius_corner = 6.0;

    let mut v = Visuals::dark();
    v.dark_mode = true;
    v.panel_fill = BG_MAIN;
    v.window_fill = BG_CARD;
    v.window_stroke = Stroke::new(1.0, BORDER_LIGHT);
    v.window_corner_radius = CornerRadius::same(10);
    v.window_shadow = Shadow {
        offset: [0, 8],
        blur: 24,
        spread: 0,
        color: Color32::from_black_alpha(130),
    };
    v.popup_shadow = Shadow {
        offset: [0, 6],
        blur: 16,
        spread: 0,
        color: Color32::from_black_alpha(120),
    };
    v.menu_corner_radius = CornerRadius::same(6);
    v.faint_bg_color = BG_ROW_ALT;
    v.extreme_bg_color = BG_SIDEBAR;
    v.text_edit_bg_color = Some(BG_CANVAS);
    v.code_bg_color = BG_CANVAS;
    v.override_text_color = Some(TEXT_PRIMARY);
    v.hyperlink_color = ACCENT;
    v.warn_fg_color = AMBER;
    v.error_fg_color = DANGER;

    v.selection.bg_fill = ACCENT_TINT;
    v.selection.stroke = Stroke::new(1.0, ACCENT);

    v.widgets.noninteractive.bg_fill = BG_CARD;
    v.widgets.noninteractive.weak_bg_fill = BG_CARD;
    v.widgets.noninteractive.bg_stroke = Stroke::new(1.0, BORDER);
    v.widgets.noninteractive.fg_stroke = Stroke::new(1.0, TEXT_MUTED);
    v.widgets.noninteractive.corner_radius = CornerRadius::same(5);

    v.widgets.inactive.bg_fill = BG_BTN_ALT;
    v.widgets.inactive.weak_bg_fill = BG_BTN_ALT;
    v.widgets.inactive.bg_stroke = Stroke::new(1.0, BORDER);
    v.widgets.inactive.fg_stroke = Stroke::new(1.0, TEXT_PRIMARY);
    v.widgets.inactive.corner_radius = CornerRadius::same(5);

    v.widgets.hovered.bg_fill = BG_HOVER;
    v.widgets.hovered.weak_bg_fill = BG_HOVER;
    v.widgets.hovered.bg_stroke = Stroke::new(1.0, BORDER_HOVER);
    v.widgets.hovered.fg_stroke = Stroke::new(1.0, TEXT_PRIMARY);
    v.widgets.hovered.corner_radius = CornerRadius::same(5);
    v.widgets.hovered.expansion = 0.0;

    v.widgets.active.bg_fill = BG_ACTIVE;
    v.widgets.active.weak_bg_fill = BG_ACTIVE;
    v.widgets.active.bg_stroke = Stroke::new(1.0, BORDER_HOVER);
    v.widgets.active.fg_stroke = Stroke::new(1.0, TEXT_PRIMARY);
    v.widgets.active.corner_radius = CornerRadius::same(5);

    v.widgets.open.bg_fill = BG_ACTIVE;
    v.widgets.open.weak_bg_fill = BG_ACTIVE;
    v.widgets.open.bg_stroke = Stroke::new(1.0, ACCENT);
    v.widgets.open.fg_stroke = Stroke::new(1.0, TEXT_PRIMARY);
    v.widgets.open.corner_radius = CornerRadius::same(5);

    style.visuals = v;
    ctx.set_global_style(style);
}

pub fn card_frame() -> Frame {
    Frame::new()
        .fill(BG_CARD)
        .stroke(Stroke::new(1.0, BORDER))
        .corner_radius(CornerRadius::same(6))
        .inner_margin(Margin::symmetric(12, 10))
}

pub fn modal_frame() -> Frame {
    Frame::new()
        .fill(BG_CARD)
        .stroke(Stroke::new(1.0, BORDER_LIGHT))
        .corner_radius(CornerRadius::same(10))
        .shadow(Shadow {
            offset: [0, 10],
            blur: 28,
            spread: 0,
            color: Color32::from_black_alpha(150),
        })
        .inner_margin(Margin::same(20))
}
