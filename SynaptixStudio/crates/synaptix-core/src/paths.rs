use std::fs;
use std::path::{Path, PathBuf};

pub const SUPPORTED_LOCALES: &[&str] = &[
    "en-ph", "ru-ru", "en-id", "en-gb", "en-us", "pt-br", "ko-kr", "ja-jp", "zh-cn", "zh-tw", "th-th",
];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum StudioVersion {
    Aop415,
    Rf455,
}

impl StudioVersion {
    pub const ALL: [StudioVersion; 2] = [StudioVersion::Aop415, StudioVersion::Rf455];

    pub fn folder_name(self) -> &'static str {
        match self {
            Self::Aop415 => "4.15",
            Self::Rf455 => "4.55",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Aop415 => "AoP 4.15",
            Self::Rf455 => "RF 4.55",
        }
    }

    pub fn from_setting(s: &str) -> Self {
        if s.contains("4.55") {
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
}

impl WorkspacePaths {
    /// Resolves the `./Synaptix Studio` data root sibling to the running `.exe`
    /// (or `<repo>/dist/Synaptix Studio` when executed via `cargo run` from `target/`).
    pub fn resolve(version: StudioVersion) -> Self {
        let exe_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(Path::to_path_buf))
            .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")));

        let data_root = find_cargo_dist_data_root(&exe_dir)
            .unwrap_or_else(|| exe_dir.join("Synaptix Studio"));

        Self::from_data_root(data_root, version)
    }

    pub fn from_data_root(data_root: PathBuf, version: StudioVersion) -> Self {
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
        }
    }

    pub fn with_version(&self, version: StudioVersion) -> Self {
        Self::from_data_root(self.data_root.clone(), version)
    }

    pub fn ensure_directories(&self) -> std::io::Result<()> {
        for ver in StudioVersion::ALL {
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
