//! The one place that decides where launcher settings come from.
//! Shipped build: compiled-in `endpoints.json`, nothing read from the PC. Debug build: `Launcher.ini`.
use std::path::Path;

use synaptix_core::config::endpoints::Endpoints;
use synaptix_core::config::launcher_ini::LauncherSettings;
use synaptix_core::config::paths::launcher_ini;

const ENDPOINTS: &str = include_str!("../endpoints.json");

pub fn load(exe_dir: &Path) -> LauncherSettings {
    if cfg!(debug_assertions) {
        std::fs::read_to_string(launcher_ini(exe_dir)).map(|t| LauncherSettings::parse(&t)).unwrap_or_default()
    } else {
        Endpoints::parse(ENDPOINTS).settings()
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn the_shipped_endpoints_file_is_valid_json() {
        assert!(serde_json::from_str::<serde_json::Value>(super::ENDPOINTS).is_ok());
    }
}
