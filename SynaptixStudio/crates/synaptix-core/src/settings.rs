use crate::paths::{StudioVersion, SUPPORTED_LOCALES};
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;

fn default_parser_locale() -> String {
    "en-ph".to_string()
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct AppSettings {
    pub selected_locales: Vec<String>,
    pub selected_version: String,
    pub encrypt_edf: bool,
    pub skip_dxt1_warning: bool,
    pub last_sprite_dir: Option<String>,
    #[serde(default)]
    pub last_sprite_dir_455: Option<String>,
    #[serde(default)]
    pub last_parser_dir: Option<String>,
    #[serde(default)]
    pub last_parser_dir_455: Option<String>,
    #[serde(default)]
    pub last_modern_data_dir: Option<String>,
    #[serde(default)]
    pub last_modern_sprite_dir: Option<String>,
    #[serde(default = "default_parser_locale")]
    pub parser_locale: String,
}

impl Default for AppSettings {
    fn default() -> Self {
        Self {
            selected_locales: vec!["en-ph".to_string()],
            selected_version: StudioVersion::Rf455.label().to_string(),
            encrypt_edf: true,
            skip_dxt1_warning: false,
            last_sprite_dir: None,
            last_sprite_dir_455: None,
            last_parser_dir: None,
            last_parser_dir_455: None,
            last_modern_data_dir: None,
            last_modern_sprite_dir: None,
            parser_locale: default_parser_locale(),
        }
    }
}

impl AppSettings {
    pub fn appdata_dir() -> PathBuf {
        let base = std::env::var_os("APPDATA")
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("USERPROFILE").map(PathBuf::from))
            .unwrap_or_else(|| PathBuf::from("."));
        base.join("SynaptixStudio")
    }

    pub fn settings_path() -> PathBuf {
        Self::appdata_dir().join("settings.json")
    }

    pub fn load() -> Self {
        let path = Self::settings_path();
        if let Ok(raw) = fs::read_to_string(&path) {
            if let Ok(mut parsed) = serde_json::from_str::<Self>(&raw) {
                parsed.sanitize();
                return parsed;
            }
        }
        Self::default()
    }

    pub fn save(&mut self) -> std::io::Result<()> {
        self.sanitize();
        let path = Self::settings_path();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        let json = serde_json::to_string_pretty(self).map_err(std::io::Error::other)?;
        fs::write(path, json)
    }

    pub fn studio_version(&self) -> StudioVersion {
        StudioVersion::from_setting(&self.selected_version)
    }

    pub fn set_studio_version(&mut self, v: StudioVersion) {
        self.selected_version = v.label().to_string();
    }

    pub fn last_parser_dir_for(&self, v: StudioVersion) -> Option<&str> {
        match v {
            StudioVersion::Aop415 => self.last_parser_dir.as_deref(),
            StudioVersion::Rf455 => self.last_parser_dir_455.as_deref(),
            StudioVersion::RfoModern => self.last_modern_data_dir.as_deref(),
        }
    }

    pub fn set_last_parser_dir_for(&mut self, v: StudioVersion, dir: String) {
        match v {
            StudioVersion::Aop415 => self.last_parser_dir = Some(dir),
            StudioVersion::Rf455 => self.last_parser_dir_455 = Some(dir),
            StudioVersion::RfoModern => self.last_modern_data_dir = Some(dir),
        }
    }

    pub fn last_sprite_dir_for(&self, v: StudioVersion) -> Option<&str> {
        match v {
            StudioVersion::Aop415 => self.last_sprite_dir.as_deref(),
            StudioVersion::Rf455 => self.last_sprite_dir_455.as_deref(),
            StudioVersion::RfoModern => self.last_modern_sprite_dir.as_deref(),
        }
    }

    pub fn set_last_sprite_dir_for(&mut self, v: StudioVersion, dir: String) {
        match v {
            StudioVersion::Aop415 => self.last_sprite_dir = Some(dir),
            StudioVersion::Rf455 => self.last_sprite_dir_455 = Some(dir),
            StudioVersion::RfoModern => self.last_modern_sprite_dir = Some(dir),
        }
    }

    pub fn sanitize(&mut self) {
        self.selected_locales
            .retain(|l| SUPPORTED_LOCALES.contains(&l.as_str()));
        if self.selected_locales.is_empty() {
            self.selected_locales.push("en-ph".to_string());
        }
        if !matches!(
            self.selected_version.as_str(),
            "GU 2.2.3.2"
                | "AoP 4.15"
                | "Synaptix AoP 4.15"
                | "RF 4.55"
                | "RFO Modern"
                | "Reforged Faith Online"
                | "Reforged Faith Online (Modern)"
        ) {
            self.selected_version = StudioVersion::Aop415.label().to_string();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn legacy_settings_deserialize_and_modern_round_trips() {
        // Legacy JSON missing the new modern dir fields.
        let legacy_json = r#"{
            "selected_locales": ["en-ph"],
            "selected_version": "AoP 4.15",
            "encrypt_edf": true,
            "skip_dxt1_warning": false,
            "last_parser_dir": "D:\\Legacy\\4.15"
        }"#;
        let mut parsed: AppSettings =
            serde_json::from_str(legacy_json).expect("legacy settings deserialize");
        parsed.sanitize();
        assert_eq!(parsed.studio_version(), StudioVersion::Aop415);
        assert_eq!(parsed.last_modern_data_dir, None);
        assert_eq!(parsed.last_modern_sprite_dir, None);

        // Switch to RFO Modern and round-trip.
        parsed.set_studio_version(StudioVersion::RfoModern);
        parsed.set_last_parser_dir_for(
            StudioVersion::RfoModern,
            r"D:\Coding Zone\Synaptix_Project\SynaptixData".to_string(),
        );
        parsed.set_last_sprite_dir_for(
            StudioVersion::RfoModern,
            r"D:\Coding Zone\Synaptix_Project\SynaptixData\masters\sprites".to_string(),
        );
        parsed.sanitize();
        assert_eq!(parsed.studio_version(), StudioVersion::RfoModern);
        assert_eq!(parsed.selected_version, "Reforged Faith Online");

        let serialized = serde_json::to_string(&parsed).expect("serialize");
        let mut roundtrip: AppSettings =
            serde_json::from_str(&serialized).expect("deserialize roundtrip");
        roundtrip.sanitize();
        assert_eq!(roundtrip.studio_version(), StudioVersion::RfoModern);
        assert_eq!(
            roundtrip.last_parser_dir_for(StudioVersion::RfoModern),
            Some(r"D:\Coding Zone\Synaptix_Project\SynaptixData")
        );
        assert_eq!(
            roundtrip.last_sprite_dir_for(StudioVersion::RfoModern),
            Some(r"D:\Coding Zone\Synaptix_Project\SynaptixData\masters\sprites")
        );
        // Legacy parser dir remains intact.
        assert_eq!(
            roundtrip.last_parser_dir_for(StudioVersion::Aop415),
            Some(r"D:\Legacy\4.15")
        );
    }

    #[test]
    fn sanitize_accepts_all_modern_aliases() {
        for alias in [
            "RFO Modern",
            "Reforged Faith Online",
            "Reforged Faith Online (Modern)",
        ] {
            let mut s = AppSettings {
                selected_version: alias.to_string(),
                ..AppSettings::default()
            };
            s.sanitize();
            assert_eq!(s.selected_version, alias);
            assert_eq!(s.studio_version(), StudioVersion::RfoModern);
        }
    }
}
