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
        let json = serde_json::to_string_pretty(self)
            .map_err(|e| std::io::Error::new(std::io::ErrorKind::Other, e))?;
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
        }
    }

    pub fn set_last_parser_dir_for(&mut self, v: StudioVersion, dir: String) {
        match v {
            StudioVersion::Aop415 => self.last_parser_dir = Some(dir),
            StudioVersion::Rf455 => self.last_parser_dir_455 = Some(dir),
        }
    }

    pub fn last_sprite_dir_for(&self, v: StudioVersion) -> Option<&str> {
        match v {
            StudioVersion::Aop415 => self.last_sprite_dir.as_deref(),
            StudioVersion::Rf455 => self.last_sprite_dir_455.as_deref(),
        }
    }

    pub fn set_last_sprite_dir_for(&mut self, v: StudioVersion, dir: String) {
        match v {
            StudioVersion::Aop415 => self.last_sprite_dir = Some(dir),
            StudioVersion::Rf455 => self.last_sprite_dir_455 = Some(dir),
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
            "GU 2.2.3.2" | "AoP 4.15" | "Synaptix AoP 4.15" | "RF 4.55"
        ) {
            self.selected_version = StudioVersion::Aop415.label().to_string();
        }
    }
}
