//! The `R3Engine.ini` values the settings panel edits, read and written without disturbing
//! any other line (R-A7). Everything coming from the UI is validated: the file is parsed by
//! the game, so a value with a line break or odd characters must never reach it.
use serde::{Deserialize, Serialize};

use super::r3_ini::{bool_text, get_bool, get_int, join_lines, set_value, split_lines, values};
use super::r3_schema::{gamma_text, GraphicsDetail};

pub const MIN_SIZE: (u32, u32) = (640, 480);
pub const MAX_SIZE: (u32, u32) = (7680, 4320);
pub const RENDER_SCALE_RANGE: std::ops::RangeInclusive<f32> = 0.5..=2.0;
pub const UI_SCALE_RANGE: std::ops::RangeInclusive<f32> = 0.75..=2.0;

fn default_scale() -> f32 { 1.0 }

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum DisplayMode { Windowed, Borderless, Fullscreen }

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Detail {
    pub texture: u8,
    pub light: u8,
    pub glow: u8,
    pub shadow: u8,
    pub detail_texture: bool,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct R3Settings {
    pub width: u32,
    pub height: u32,
    pub display_mode: DisplayMode,
    pub detail: Detail,
    /// 8..=18 → gamma 0.8..=1.8.
    pub gamma_step: u8,
    /// Raw ini form: spaces written as `%` (`AMD%Radeon(TM)%Graphics`). Empty = leave unchanged.
    pub adapter: String,
    pub sound: bool,
    pub music: bool,
    pub mouse_accel: bool,
    #[serde(default)]
    pub vsync: bool,
    #[serde(default = "default_scale")]
    pub render_scale: f32,
    #[serde(default = "default_scale")]
    pub ui_scale: f32,
}

#[derive(Debug, thiserror::Error, PartialEq, Eq)]
pub enum SettingsError {
    #[error("resolution is out of range")]
    Resolution,
    #[error("adapter name contains characters that are not allowed")]
    Adapter,
    #[error("a graphics value is out of range")]
    Detail,
}

impl SettingsError {
    pub fn code(&self) -> &'static str {
        match self {
            Self::Resolution => "settings.resolution",
            Self::Adapter => "settings.adapter",
            Self::Detail => "settings.detail",
        }
    }
}

fn adapter_ok(s: &str) -> bool {
    s.len() <= 128 && s.chars().all(|c| c.is_ascii_alphanumeric() || "%()-._+".contains(c))
}

impl R3Settings {
    /// Missing keys take the legacy UI defaults.
    pub fn from_text(text: &str) -> Self {
        let map = values(&split_lines(text));
        let d = GraphicsDetail::from_values(&map);
        let gamma = map.get("Gamma").and_then(|g| g.parse::<f32>().ok()).unwrap_or(1.0);
        Self {
            width: u32::try_from(get_int(&map, "ScreenXSize", 1366)).unwrap_or(1366),
            height: u32::try_from(get_int(&map, "ScreenYSize", 768)).unwrap_or(768),
            display_mode: if get_bool(&map, "bFullScreen", false) { DisplayMode::Fullscreen } else { DisplayMode::Windowed },
            detail: Detail { texture: d.texture, light: d.light, glow: d.glow, shadow: d.shadow, detail_texture: d.detail_texture },
            gamma_step: (gamma * 10.0).round().clamp(8.0, 18.0) as u8,
            adapter: map.get("Adapter").cloned().unwrap_or_default(),
            sound: get_bool(&map, "Sound", true),
            music: get_bool(&map, "music", true),
            mouse_accel: get_bool(&map, "bMouseAccelation", true),
            vsync: get_bool(&map, "VSync", false),
            render_scale: 1.0,
            ui_scale: 1.0,
        }
    }

    pub fn validate(&self) -> Result<(), SettingsError> {
        if !(MIN_SIZE.0..=MAX_SIZE.0).contains(&self.width) || !(MIN_SIZE.1..=MAX_SIZE.1).contains(&self.height) {
            return Err(SettingsError::Resolution);
        }
        if !adapter_ok(&self.adapter) {
            return Err(SettingsError::Adapter);
        }
        let d = &self.detail;
        if d.texture > 3 || d.light > 3 || d.glow > 2 || d.shadow > 3 || !(8..=18).contains(&self.gamma_step)
            || !self.render_scale.is_finite() || !RENDER_SCALE_RANGE.contains(&self.render_scale)
            || !self.ui_scale.is_finite() || !UI_SCALE_RANGE.contains(&self.ui_scale)
        {
            return Err(SettingsError::Detail);
        }
        Ok(())
    }

    /// Returns `text` with only the edited keys changed (CRLF line endings, like the legacy tool).
    pub fn apply(&self, text: &str) -> Result<String, SettingsError> {
        self.validate()?;
        let mut lines = split_lines(text);
        set_value(&mut lines, "ScreenXSize", &self.width.to_string());
        set_value(&mut lines, "ScreenYSize", &self.height.to_string());
        set_value(&mut lines, "bFullScreen", bool_text(self.display_mode == DisplayMode::Fullscreen));
        let d = &self.detail;
        GraphicsDetail { texture: d.texture, light: d.light, glow: d.glow, shadow: d.shadow, detail_texture: d.detail_texture }.write(&mut lines);
        set_value(&mut lines, "Gamma", &gamma_text(self.gamma_step));
        if !self.adapter.is_empty() {
            set_value(&mut lines, "Adapter", &self.adapter);
        }
        set_value(&mut lines, "Sound", bool_text(self.sound));
        set_value(&mut lines, "music", bool_text(self.music));
        set_value(&mut lines, "bMouseAccelation", bool_text(self.mouse_accel));
        Ok(join_lines(&lines))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const REAL: &str = "[RenderState]\nScreenXSize=1366\nScreenYSize=768\nGamma=1.0\nAdapter=AMD%Radeon(TM)%Graphics\nTextureDetail=2\nbFullScreen=FALSE\nbMouseAccelation=TRUE\n[Sound]\nMusicVol=0.5\nSound=TRUE\nmusic=TRUE\n;keep me\n";

    #[test]
    fn reads_the_real_file_layout() {
        let s = R3Settings::from_text(REAL);
        assert_eq!((s.width, s.height, s.display_mode, s.gamma_step), (1366, 768, DisplayMode::Windowed, 10));
        assert_eq!(s.adapter, "AMD%Radeon(TM)%Graphics");
        assert!(s.sound && s.music && s.mouse_accel);
    }

    #[test]
    fn unrelated_lines_and_volume_survive_an_edit() {
        let mut s = R3Settings::from_text(REAL);
        s.width = 1920;
        s.height = 1080;
        s.display_mode = DisplayMode::Fullscreen;
        s.music = false;
        let out = s.apply(REAL).unwrap();
        assert!(out.contains("ScreenXSize=1920\r\n") && out.contains("bFullScreen=TRUE\r\n") && out.contains("music=FALSE\r\n"));
        assert!(out.contains("MusicVol=0.5\r\n") && out.contains(";keep me\r\n") && out.contains("[Sound]\r\n"));
        assert_eq!(R3Settings::from_text(&out), s);
    }

    #[test]
    fn hostile_values_are_refused() {
        let mut s = R3Settings::from_text(REAL);
        s.adapter = "X\r\nScreenXSize=1".into();
        assert_eq!(s.apply(REAL), Err(SettingsError::Adapter));
        s.adapter.clear();
        s.width = 100;
        assert_eq!(s.apply(REAL), Err(SettingsError::Resolution));
        s.width = 1920;
        s.detail.texture = 9;
        assert_eq!(s.apply(REAL), Err(SettingsError::Detail));
    }

    #[test]
    fn empty_adapter_keeps_the_existing_one() {
        let mut s = R3Settings::from_text(REAL);
        s.adapter.clear();
        assert!(s.apply(REAL).unwrap().contains("Adapter=AMD%Radeon(TM)%Graphics"));
    }

    #[test]
    fn missing_file_gives_defaults_and_creates_keys() {
        let s = R3Settings::from_text("");
        assert_eq!((s.width, s.height, s.gamma_step, s.render_scale, s.ui_scale), (1366, 768, 10, 1.0, 1.0));
        assert!(!s.vsync);
        assert!(s.apply("").unwrap().contains("ScreenXSize=1366"));
    }

    #[test]
    fn allows_4k_resolution_and_validates_scales() {
        let mut s = R3Settings::from_text("");
        s.width = 3840; s.height = 2160; s.display_mode = DisplayMode::Borderless;
        s.render_scale = 1.5; s.ui_scale = 1.75;
        assert!(s.validate().is_ok());
        let parsed: R3Settings = serde_json::from_str(&serde_json::to_string(&s).unwrap()).unwrap();
        assert_eq!(parsed, s);
        for bad in [(0.49, 1.0), (2.01, 1.0), (f32::NAN, 1.0), (1.0, 0.74), (1.0, 2.01)] {
            s.render_scale = bad.0; s.ui_scale = bad.1;
            assert_eq!(s.validate(), Err(SettingsError::Detail));
        }
    }
}
