//! Graphics detail keys of `R3Engine.ini` and the Low / Default / High / Very High presets
//! (legacy `SettingsForm`). Preset detection compares the same five fields the old UI did.
use std::collections::HashMap;

use super::r3_ini::{bool_text, get_bool, get_int, set_value};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GraphicsDetail {
    pub texture: u8,
    pub light: u8,
    pub glow: u8,
    pub shadow: u8,
    pub detail_texture: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Preset {
    Low,
    Default,
    High,
    VeryHigh,
    Custom,
}

impl Preset {
    pub fn details(self) -> Option<GraphicsDetail> {
        let (texture, light, glow, shadow, detail_texture) = match self {
            Self::Low => (0, 0, 0, 0, false),
            Self::Default => (1, 1, 1, 1, true),
            Self::High => (2, 2, 2, 2, true),
            Self::VeryHigh => (3, 3, 2, 3, true),
            Self::Custom => return None,
        };
        Some(GraphicsDetail { texture, light, glow, shadow, detail_texture })
    }
}

/// Valid range per key (`TextureDetail`, `DynamicLight`, `BboShasi`, `ShadowDetail`).
fn in_range(value: i32, max: u8, fallback: u8) -> u8 {
    u8::try_from(value).ok().filter(|v| *v <= max).unwrap_or(fallback)
}

impl GraphicsDetail {
    /// Missing or out-of-range values take the legacy UI defaults.
    pub fn from_values(map: &HashMap<String, String>) -> Self {
        Self {
            texture: in_range(get_int(map, "TextureDetail", 2), 3, 2),
            light: in_range(get_int(map, "DynamicLight", 2), 3, 2),
            glow: in_range(get_int(map, "BboShasi", 1), 2, 1),
            shadow: in_range(get_int(map, "ShadowDetail", 1), 3, 1),
            detail_texture: get_bool(map, "bDetailTexture", true),
        }
    }

    pub fn preset(&self) -> Preset {
        [Preset::Low, Preset::Default, Preset::High, Preset::VeryHigh]
            .into_iter()
            .find(|p| p.details() == Some(*self))
            .unwrap_or(Preset::Custom)
    }

    pub fn write(&self, lines: &mut Vec<String>) {
        set_value(lines, "TextureDetail", &self.texture.to_string());
        set_value(lines, "DynamicLight", &self.light.to_string());
        set_value(lines, "BboShasi", &self.glow.to_string());
        set_value(lines, "ShadowDetail", &self.shadow.to_string());
        set_value(lines, "bDetailTexture", bool_text(self.detail_texture));
    }
}

/// Gamma slider step (8..=18) → ini text, e.g. 10 → `1.0`.
pub fn gamma_text(step: u8) -> String {
    format!("{:.1}", f32::from(step.clamp(8, 18)) / 10.0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::config::r3_ini::{split_lines, values};

    #[test]
    fn every_preset_round_trips() {
        for p in [Preset::Low, Preset::Default, Preset::High, Preset::VeryHigh] {
            assert_eq!(p.details().unwrap().preset(), p);
        }
        assert!(Preset::Custom.details().is_none());
    }

    #[test]
    fn mixed_values_are_custom() {
        let mut d = Preset::High.details().unwrap();
        d.shadow = 0;
        assert_eq!(d.preset(), Preset::Custom);
    }

    #[test]
    fn missing_keys_use_legacy_defaults() {
        let d = GraphicsDetail::from_values(&values(&[]));
        assert_eq!(d, GraphicsDetail { texture: 2, light: 2, glow: 1, shadow: 1, detail_texture: true });
    }

    #[test]
    fn out_of_range_falls_back() {
        let m = values(&split_lines("TextureDetail=9\nBboShasi=3\nShadowDetail=-1\n"));
        let d = GraphicsDetail::from_values(&m);
        assert_eq!((d.texture, d.glow, d.shadow), (2, 1, 1));
    }

    #[test]
    fn real_client_ini_reads_back() {
        let ini = "[RenderState]\nBboShasi=0\nDynamicLight=3\nShadowDetail=0\nTextureDetail=2\nbDetailTexture=TRUE\n";
        let d = GraphicsDetail::from_values(&values(&split_lines(ini)));
        assert_eq!(d, GraphicsDetail { texture: 2, light: 3, glow: 0, shadow: 0, detail_texture: true });
        assert_eq!(d.preset(), Preset::Custom);
    }

    #[test]
    fn write_updates_ini_lines() {
        let mut lines = split_lines("TextureDetail=0\nother=1");
        Preset::VeryHigh.details().unwrap().write(&mut lines);
        assert_eq!(lines[0], "TextureDetail=3");
        assert!(lines.contains(&"bDetailTexture=TRUE".to_owned()));
        assert!(lines.contains(&"other=1".to_owned()));
    }

    #[test]
    fn gamma_steps() {
        assert_eq!(gamma_text(10), "1.0");
        assert_eq!(gamma_text(2), "0.8");
        assert_eq!(gamma_text(99), "1.8");
    }
}
