use std::fs;
use std::path::{Path, PathBuf};

pub const SUPPORTED_LOCALES: &[&str] = &[
    "en-ph", "ru-ru", "en-id", "en-gb", "en-us", "pt-br", "ko-kr", "ja-jp", "zh-cn", "zh-tw",
    "th-th",
];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum StudioVersion {
    Aop415,
    Rf455,
    RfoModern,
}

impl StudioVersion {
    pub const ALL: [StudioVersion; 3] = [
        StudioVersion::Aop415,
        StudioVersion::Rf455,
        StudioVersion::RfoModern,
    ];

    pub const LEGACY_VERSIONS: [StudioVersion; 2] = [StudioVersion::Aop415, StudioVersion::Rf455];

    pub fn folder_name(self) -> &'static str {
        match self {
            Self::Aop415 => "4.15",
            Self::Rf455 => "4.55",
            Self::RfoModern => "SynaptixData",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Aop415 => "AoP 4.15",
            Self::Rf455 => "RF 4.55",
            Self::RfoModern => "Reforged Faith Online",
        }
    }

    pub fn display_name(self) -> &'static str {
        match self {
            Self::Aop415 => "AoP 4.15 (Legacy)",
            Self::Rf455 => "RF 4.55 (Legacy)",
            Self::RfoModern => "Reforged Faith Online",
        }
    }

    pub fn is_modern(self) -> bool {
        matches!(self, Self::RfoModern)
    }

    pub fn from_setting(s: &str) -> Self {
        let lower = s.to_ascii_lowercase();
        if lower.contains("modern")
            || lower.contains("reforged faith online")
            || lower.contains("synaptixdata")
        {
            Self::RfoModern
        } else if s.contains("4.55") {
            Self::Rf455
        } else {
            Self::Aop415
        }
    }
}

#[derive(Debug, Clone)]
pub struct WorkspacePaths {
    pub data_root: PathBuf,
    pub version: StudioVersion,
    pub base_dir: PathBuf,
    pub parser_input_dir: PathBuf,
    pub parser_output_dir: PathBuf,
    pub sprite_input_dir: PathBuf,
    pub sprite_output_dir: PathBuf,
    pub modern_data_dir: PathBuf,
}

impl WorkspacePaths {
    /// Resolves the workspace paths for `version`.
    ///
    /// - For legacy `Aop415` / `Rf455`, resolves `./Synaptix Studio` sibling to the exe
    ///   (or `<repo>/dist/Synaptix Studio` when executed via `cargo run`).
    /// - For `RfoModern`, locates monorepo root `SynaptixData/` (walking up from exe/cwd).
    pub fn resolve(version: StudioVersion) -> Self {
        Self::resolve_with_modern_override(version, None)
    }

    pub fn resolve_with_modern_override(
        version: StudioVersion,
        custom_modern_dir: Option<&str>,
    ) -> Self {
        let exe_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(Path::to_path_buf))
            .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")));

        let data_root = find_cargo_dist_data_root(&exe_dir)
            .unwrap_or_else(|| exe_dir.join("Synaptix Studio"));

        let modern_data_dir = custom_modern_dir
            .filter(|s| !s.trim().is_empty())
            .map(PathBuf::from)
            .or_else(|| find_modern_data_root(&exe_dir))
            .or_else(|| {
                std::env::current_dir()
                    .ok()
                    .and_then(|cwd| find_modern_data_root(&cwd))
            })
            .unwrap_or_else(|| exe_dir.join("SynaptixData"));

        Self::from_roots(data_root, modern_data_dir, version)
    }

    pub fn from_data_root(data_root: PathBuf, version: StudioVersion) -> Self {
        let modern_data_dir = data_root
            .parent()
            .and_then(Path::parent)
            .and_then(Path::parent)
            .map(|p| p.join("SynaptixData"))
            .unwrap_or_else(|| data_root.join("SynaptixData"));
        Self::from_roots(data_root, modern_data_dir, version)
    }

    pub fn from_roots(
        data_root: PathBuf,
        modern_data_dir: PathBuf,
        version: StudioVersion,
    ) -> Self {
        if version == StudioVersion::RfoModern {
            Self {
                data_root,
                version,
                base_dir: modern_data_dir.clone(),
                parser_input_dir: modern_data_dir.join("tables"),
                parser_output_dir: modern_data_dir.join("dist"),
                sprite_input_dir: modern_data_dir.join("masters").join("sprites"),
                sprite_output_dir: modern_data_dir.join("masters").join("sprites"),
                modern_data_dir,
            }
        } else {
            let base_dir = data_root.join(version.folder_name());
            let parser_dir = base_dir.join("Parser");
            let sprite_dir = base_dir.join("Sprite");
            Self {
                data_root,
                version,
                base_dir,
                parser_input_dir: parser_dir.join("input"),
                parser_output_dir: parser_dir.join("output"),
                sprite_input_dir: sprite_dir.join("input"),
                sprite_output_dir: sprite_dir.join("output"),
                modern_data_dir,
            }
        }
    }

    pub fn with_version(&self, version: StudioVersion) -> Self {
        Self::from_roots(
            self.data_root.clone(),
            self.modern_data_dir.clone(),
            version,
        )
    }

    pub fn with_modern_dir(&self, modern_dir: PathBuf) -> Self {
        Self::from_roots(self.data_root.clone(), modern_dir, self.version)
    }

    /// Ensures workspace directories exist for the active mode.
    ///
    /// **CRITICAL:** When in `StudioVersion::RfoModern`, NEVER creates or mutates anything
    /// inside `dist/Synaptix Studio/{4.15,4.55}/`! Only initializes `SynaptixData/` subdirs.
    pub fn ensure_directories(&self) -> std::io::Result<()> {
        if self.version == StudioVersion::RfoModern {
            fs::create_dir_all(&self.modern_data_dir)?;
            fs::create_dir_all(self.modern_data_dir.join("tables"))?;
            fs::create_dir_all(self.modern_data_dir.join("schema"))?;
            fs::create_dir_all(self.modern_data_dir.join("strings"))?;
            fs::create_dir_all(self.modern_data_dir.join("registry"))?;
            fs::create_dir_all(self.modern_data_dir.join("masters"))?;
            fs::create_dir_all(self.modern_data_dir.join("dist"))?;
            return Ok(());
        }

        for ver in StudioVersion::LEGACY_VERSIONS {
            let p = self.with_version(ver);
            fs::create_dir_all(&p.base_dir)?;
            fs::create_dir_all(&p.parser_input_dir)?;
            fs::create_dir_all(p.parser_output_dir.join("Client").join("DataTable"))?;
            fs::create_dir_all(p.parser_output_dir.join("Server").join("Map"))?;
            fs::create_dir_all(p.parser_output_dir.join("Server").join("Script"))?;

            fs::create_dir_all(&p.sprite_input_dir)?;
            fs::create_dir_all(&p.sprite_output_dir)?;
            for locale in SUPPORTED_LOCALES {
                fs::create_dir_all(p.sprite_output_dir.join(locale))?;
            }
        }
        Ok(())
    }
}

fn find_cargo_dist_data_root(exe_dir: &Path) -> Option<PathBuf> {
    let mut cur = Some(exe_dir);
    for _ in 0..=4 {
        let dir = cur?;
        if dir.join("Cargo.toml").is_file() && dir.join("dist").is_dir() {
            return Some(dir.join("dist").join("Synaptix Studio"));
        }
        cur = dir.parent();
    }
    None
}

fn find_modern_data_root(start_dir: &Path) -> Option<PathBuf> {
    let mut cur = Some(start_dir);
    for _ in 0..=6 {
        let dir = cur?;
        let candidate = dir.join("SynaptixData");
        if candidate.is_dir() {
            return Some(candidate);
        }
        // If we are inside SynaptixStudio/, check parent monorepo root.
        if dir.join("SynaptixStudio").is_dir() {
            return Some(dir.join("SynaptixData"));
        }
        cur = dir.parent();
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn studio_version_all_has_three_modes() {
        assert_eq!(StudioVersion::ALL.len(), 3);
        assert_eq!(StudioVersion::RfoModern.folder_name(), "SynaptixData");
        assert_eq!(StudioVersion::RfoModern.label(), "Reforged Faith Online");
        assert_eq!(
            StudioVersion::RfoModern.display_name(),
            "Reforged Faith Online"
        );
        assert_eq!(
            StudioVersion::from_setting("RFO Modern"),
            StudioVersion::RfoModern
        );
        assert_eq!(
            StudioVersion::from_setting("Reforged Faith Online"),
            StudioVersion::RfoModern
        );
        assert_eq!(
            StudioVersion::from_setting("Reforged Faith Online (Modern)"),
            StudioVersion::RfoModern
        );
        assert_eq!(StudioVersion::from_setting("RF 4.55"), StudioVersion::Rf455);
        assert_eq!(
            StudioVersion::from_setting("AoP 4.15"),
            StudioVersion::Aop415
        );
    }

    #[test]
    fn modern_mode_never_writes_into_legacy_dist_archives() {
        let base = std::env::temp_dir().join(format!(
            "synaptix_paths_3mode_test_{}",
            std::process::id()
        ));
        let _ = fs::remove_dir_all(&base);
        let legacy_root = base.join("dist").join("Synaptix Studio");
        let modern_root = base.join("SynaptixData");

        let paths = WorkspacePaths::from_roots(
            legacy_root.clone(),
            modern_root.clone(),
            StudioVersion::RfoModern,
        );
        assert_eq!(paths.base_dir, modern_root);
        assert!(!paths.base_dir.starts_with(&legacy_root));
        assert!(!paths.parser_output_dir.starts_with(&legacy_root));
        assert!(!paths.sprite_output_dir.starts_with(&legacy_root));

        paths.ensure_directories().expect("ensure modern dirs");
        assert!(modern_root.join("tables").is_dir());
        assert!(modern_root.join("registry").is_dir());
        assert!(modern_root.join("dist").is_dir());
        // Legacy archives directory must remain untouched (not created).
        assert!(!legacy_root.exists());

        let _ = fs::remove_dir_all(&base);
    }
}
