use std::path::{Path, PathBuf};

/// Where theme packs live: `Synaptix/Launcher/themes/` (preferred release layout),
/// legacy `themes/` beside the executable, or `themes/` during `target/` dev runs.
pub fn themes_dir(exe_dir: &Path) -> PathBuf {
    let preferred = exe_dir.join("Synaptix").join("Launcher").join("themes");
    let candidates = [
        preferred.clone(),
        exe_dir.join("themes"),
        exe_dir.join("../../themes"),
        exe_dir.join("../../../themes"),
    ];
    candidates
        .iter()
        .find(|c| c.join("ether-of-heaven").is_dir())
        .cloned()
        .unwrap_or(preferred)
}

/// `Synaptix/Launcher/Launcher.ini` under the game directory (the executable's folder).
pub fn launcher_ini(exe_dir: &Path) -> PathBuf {
    exe_dir.join("Synaptix").join("Launcher").join("Launcher.ini")
}

/// `R3Engine.ini` inside the game folder (the file the engine reads at start-up).
pub fn r3_engine_ini(game_dir: &Path) -> PathBuf {
    game_dir.join("R3Engine.ini")
}

/// Where the verified remote config is cached: `%LOCALAPPDATA%\Synaptix\Launcher`.
pub fn remote_cache_dir() -> Option<PathBuf> {
    std::env::var_os("LOCALAPPDATA").map(|p| PathBuf::from(p).join("Synaptix").join("Launcher"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn prefers_synaptix_launcher_themes_over_legacy_root() {
        let t = tempfile::tempdir().unwrap();
        std::fs::create_dir_all(t.path().join("themes/ether-of-heaven")).unwrap();
        assert_eq!(themes_dir(t.path()), t.path().join("themes"));

        std::fs::create_dir_all(t.path().join("Synaptix/Launcher/themes/ether-of-heaven")).unwrap();
        assert_eq!(themes_dir(t.path()), t.path().join("Synaptix").join("Launcher").join("themes"));
    }

    #[test]
    fn falls_back_to_synaptix_launcher_themes_when_none_exist() {
        let t = tempfile::tempdir().unwrap();
        assert_eq!(themes_dir(t.path()), t.path().join("Synaptix").join("Launcher").join("themes"));
    }
}
