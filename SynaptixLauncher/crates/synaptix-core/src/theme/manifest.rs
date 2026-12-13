use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

pub const SCHEMA_VERSION: u32 = 1;

/// `theme.json`, schema 1. Unknown fields are rejected so a typo cannot silently
/// disable a safety-relevant entry.
#[derive(Debug, Clone, Deserialize, Serialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct ThemeManifest {
    pub schema: u32,
    pub id: String,
    pub episode: u32,
    pub name: String,
    pub shell: String,
    pub window: WindowSpec,
    pub stylesheets: Vec<String>,
    #[serde(default)]
    pub fonts: Vec<FontSpec>,
    #[serde(default)]
    pub assets: BTreeMap<String, String>,
    pub copy: String,
    #[serde(default)]
    pub features: Features,
}

#[derive(Debug, Clone, Deserialize, Serialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct WindowSpec {
    pub width: u32,
    pub height: u32,
    #[serde(default)]
    pub min_width: Option<u32>,
    #[serde(default)]
    pub min_height: Option<u32>,
    #[serde(default)]
    pub resizable: bool,
}

#[derive(Debug, Clone, Deserialize, Serialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct FontSpec {
    pub family: String,
    pub file: String,
    pub weight: String,
    #[serde(default = "normal")]
    pub style: String,
}

fn normal() -> String {
    "normal".into()
}

#[derive(Debug, Clone, Default, Deserialize, Serialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct Features {
    #[serde(default)]
    pub particles: bool,
    #[serde(default)]
    pub shimmer: bool,
    #[serde(default)]
    pub video: bool,
}

impl ThemeManifest {
    /// Every pack-relative path the manifest refers to, with the role used in messages.
    pub fn referenced_paths(&self) -> Vec<(&'static str, &str)> {
        let mut out: Vec<(&'static str, &str)> = Vec::new();
        out.extend(self.stylesheets.iter().map(|p| ("stylesheet", p.as_str())));
        out.extend(self.fonts.iter().map(|f| ("font", f.file.as_str())));
        out.extend(self.assets.values().map(|p| ("asset", p.as_str())));
        out.push(("copy", self.copy.as_str()));
        out
    }
}
