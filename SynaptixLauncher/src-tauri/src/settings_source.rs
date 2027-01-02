//! Launcher settings source plus HD/QHD/4K display preset & INI sync writer.
//! Shipped build: compiled-in `endpoints.json`, nothing read from the PC. Debug build: `Launcher.ini`.
use std::io::{self, Read};
use std::path::Path;

use serde::{Deserialize, Serialize};
use synaptix_core::config::endpoints::Endpoints;
use synaptix_core::config::launcher_ini::LauncherSettings;
use synaptix_core::config::paths::{launcher_ini, r3_engine_ini};
use synaptix_core::config::r3_ini::{get_bool, get_int, join_lines, set_section_value, split_lines, values};
use synaptix_core::config::r3_settings::{DisplayMode, R3Settings};
use synaptix_core::config::renderer_settings;
use synaptix_core::process::{files, safe_fs};

const ENDPOINTS: &str = include_str!(concat!(env!("OUT_DIR"), "/endpoints.json"));

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum WindowMode {
    Windowed,
    Borderless,
    ExclusiveFullscreen,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct DisplayPreset {
    pub width: u32,
    pub height: u32,
    pub mode: WindowMode,
    pub vsync: bool,
}

pub const SUPPORTED_PRESETS: &[(u32, u32, &str)] = &[
    (1280, 720, "HD (720p)"),
    (1920, 1080, "Full HD (1080p)"),
    (2560, 1440, "QHD (1440p)"),
    (3440, 1440, "UWQHD (21:9)"),
    (3840, 2160, "4K UHD (2160p)"),
];

pub fn load(exe_dir: &Path) -> LauncherSettings {
    if cfg!(debug_assertions) {
        std::fs::read_to_string(launcher_ini(exe_dir))
            .map(|t| LauncherSettings::parse(&t))
            .unwrap_or_default()
    } else {
        Endpoints::parse(ENDPOINTS).settings()
    }
}

pub fn license_customer_id() -> Option<String> {
    Endpoints::parse(ENDPOINTS).resolved_license_customer_id()
}

pub fn preset_label(width: u32, height: u32) -> Option<&'static str> {
    SUPPORTED_PRESETS.iter().find(|&&(w, h, _)| w == width && h == height).map(|&(_, _, label)| label)
}

/// Validates resolution bounds (supports 720p through 4K 3840x2160 without legacy 1024/1280 clamping).
pub fn sanitize_preset(mut p: DisplayPreset) -> DisplayPreset {
    p.width = p.width.clamp(1024, 3840);
    p.height = p.height.clamp(720, 2160);
    p
}

fn read_safe_text(path: &Path) -> io::Result<Option<String>> {
    match safe_fs::open_read_no_reparse(path) {
        Ok(mut f) => {
            let mut text = String::new();
            f.read_to_string(&mut text)?;
            Ok(Some(text))
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(e),
    }
}

#[allow(dead_code)]
pub fn preset_from_r3_settings(settings: &R3Settings, desktop: Option<(u32, u32)>) -> DisplayPreset {
    let (width, height) = if settings.display_mode == DisplayMode::Borderless {
        desktop.unwrap_or((settings.width, settings.height))
    } else {
        (settings.width, settings.height)
    };
    let mode = match settings.display_mode {
        DisplayMode::Windowed => WindowMode::Windowed,
        DisplayMode::Borderless => WindowMode::Borderless,
        DisplayMode::Fullscreen => WindowMode::ExclusiveFullscreen,
    };
    sanitize_preset(DisplayPreset { width, height, mode, vsync: settings.vsync })
}

/// Atomically updates `R3Engine.ini` (`ScreenXSize`, `ScreenYSize`, `bFullScreen`) with reparse-point checks.
#[allow(dead_code)]
pub fn write_r3engine_display_config(game_dir: &Path, preset: DisplayPreset) -> io::Result<()> {
    safe_fs::reject_reparse_point(game_dir)?;
    let p = sanitize_preset(preset);
    let ini_path = r3_engine_ini(game_dir);
    let existing = read_safe_text(&ini_path)?.unwrap_or_default();
    let mut lines = split_lines(&existing);
    if !lines.iter().any(|l| l.trim().eq_ignore_ascii_case("[RenderState]")) {
        lines.retain(|l| {
            !l.split_once('=').is_some_and(|(k, _)| {
                let k = k.trim();
                k.eq_ignore_ascii_case("ScreenXSize")
                    || k.eq_ignore_ascii_case("ScreenYSize")
                    || k.eq_ignore_ascii_case("bFullScreen")
            })
        });
    }
    let fs_flag = match p.mode {
        WindowMode::ExclusiveFullscreen => "TRUE",
        WindowMode::Windowed | WindowMode::Borderless => "FALSE",
    };
    set_section_value(&mut lines, "RenderState", "ScreenXSize", &p.width.to_string());
    set_section_value(&mut lines, "RenderState", "ScreenYSize", &p.height.to_string());
    set_section_value(&mut lines, "RenderState", "bFullScreen", fs_flag);
    files::write_atomic(&ini_path, join_lines(&lines).as_bytes())
}

#[allow(dead_code)]
pub fn read_display_config(game_dir: &Path) -> io::Result<Option<DisplayPreset>> {
    safe_fs::reject_reparse_point(game_dir)?;
    let Some(r3) = read_safe_text(&r3_engine_ini(game_dir))? else {
        return Ok(None);
    };
    let r3_map = values(&split_lines(&r3));
    let width = u32::try_from(get_int(&r3_map, "ScreenXSize", 1366)).unwrap_or(1366);
    let height = u32::try_from(get_int(&r3_map, "ScreenYSize", 768)).unwrap_or(768);
    let mode = if get_bool(&r3_map, "bFullScreen", false) {
        WindowMode::ExclusiveFullscreen
    } else {
        WindowMode::Windowed
    };
    Ok(Some(sanitize_preset(DisplayPreset { width, height, mode, vsync: false })))
}

pub fn sync_from_r3_settings(game_dir: &Path, settings: &R3Settings) -> io::Result<()> {
    renderer_settings::project_legacy(game_dir, settings)
}

#[cfg(test)]
#[path = "settings_source_tests.rs"]
mod tests;
