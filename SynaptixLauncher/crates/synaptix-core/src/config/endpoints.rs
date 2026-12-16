//! Where the launcher talks to, fixed when the launcher is built (`src-tauri/endpoints.json`).
//! A shipped build never reads these from a file on the player's PC: a planted or edited
//! `Launcher.ini` could otherwise send the login to someone else's server or make the elevated
//! launcher start a game from another folder. Debug builds still read `Launcher.ini` for development.
use serde::Deserialize;

use super::launcher_ini::{Gate, LauncherSettings};

#[derive(Debug, Clone, PartialEq, Eq, Deserialize)]
#[serde(default)]
pub struct Endpoints {
    pub login_ip: String,
    pub login_port: u16,
    pub world_override: bool,
    pub world_ip: String,
    pub world_port: u16,
    pub nation: String,
    pub remote_url: String,
    pub patch_url: String,
    pub patch_required: bool,
    #[serde(default)]
    pub license_customer_id: Option<String>,
}

impl Default for Endpoints {
    fn default() -> Self {
        Self {
            login_ip: "127.0.0.1".into(),
            login_port: 10001,
            world_override: false,
            world_ip: "127.0.0.1".into(),
            world_port: 0,
            nation: "PH".into(),
            remote_url: String::new(),
            patch_url: String::new(),
            patch_required: false,
            license_customer_id: None,
        }
    }
}

impl Endpoints {
    /// An unreadable document gives the defaults (loopback), never a half-read mix.
    pub fn parse(json: &str) -> Self {
        serde_json::from_str(json).unwrap_or_default()
    }

    /// Resolves the effective license customer ID: compile-time `SYNAPTIX_LICENSE_CUSTOMER_ID`
    /// (when non-empty) overrides `self.license_customer_id`.
    pub fn resolved_license_customer_id(&self) -> Option<String> {
        crate::license::resolve_customer_id(self.license_customer_id.as_deref())
    }

    /// Settings for a shipped build: addresses from here, game folder = the launcher's own folder.
    pub fn settings(&self) -> LauncherSettings {
        let some = |s: &str| (!s.trim().is_empty()).then(|| s.trim().to_owned());
        LauncherSettings {
            login_ip: self.login_ip.clone(),
            login_port: self.login_port,
            override_world: self.world_override,
            world_ip: self.world_ip.clone(),
            world_port: self.world_port,
            nation: self.nation.clone(),
            remote_url: some(&self.remote_url),
            patch_url: some(&self.patch_url),
            patch_required: self.patch_required,
            gates: vec![Gate { name: "Main Gateway".into(), ip: self.login_ip.clone(), port: self.login_port }],
            ..LauncherSettings::default()
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn document_values_are_used_and_missing_ones_default() {
        let e = Endpoints::parse(r#"{"login_ip":"10.0.0.5","login_port":10002,"remote_url":" https://x.example/r.json "}"#);
        let s = e.settings();
        assert_eq!((s.login_ip.as_str(), s.login_port, s.nation.as_str()), ("10.0.0.5", 10002, "PH"));
        assert_eq!(s.remote_url.as_deref(), Some("https://x.example/r.json"));
        assert_eq!((s.patch_url, s.game_dir.as_str(), s.theme), (None, "", None));
        assert_eq!(s.gates[0].ip, "10.0.0.5");
    }

    #[test]
    fn a_broken_document_means_loopback_defaults() {
        assert_eq!(Endpoints::parse("{ nope"), Endpoints::default());
    }
}
