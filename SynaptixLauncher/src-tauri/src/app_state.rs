use std::collections::HashSet;
use std::path::PathBuf;
use std::sync::atomic::AtomicBool;
use std::sync::Mutex;

use serde::Serialize;
use synaptix_core::auth::secure_storage::{self, CredentialStore};
use synaptix_core::auth::validator::CredentialError;
use synaptix_core::config::launcher_ini::LauncherSettings;
use synaptix_core::config::remote::RemoteConfig;
use synaptix_core::error::ThemeError;
use synaptix_core::license::LicenseGateStatus;
use synaptix_core::network::online_count::FactionCounts;
use synaptix_core::network::{result_codes, NetError};
use synaptix_core::theme::manifest::WindowSpec;
use synaptix_core::theme::LoadedTheme;
use tauri::{LogicalSize, WebviewWindow};

use crate::net_session::NetSession;

const DEFAULT_THEME: &str = "ether-of-heaven";

pub struct AppState {
    pub themes_dir: PathBuf,
    pub exe_dir: PathBuf,
    /// Live LoginServer connection after a successful login.
    pub net: Mutex<Option<NetSession>>,
    /// Remembered login (Windows Credential Manager).
    pub store: Box<dyn CredentialStore>,
    /// Last verified remote config (defaults until one verifies).
    pub remote: Mutex<RemoteConfig>,
    pub factions: Mutex<FactionCounts>,
    /// Cached SynaptixLicense v1 customer gate verdict.
    pub license: Mutex<Option<LicenseGateStatus>>,
    pub patch_cancel: AtomicBool,
    pub patching: AtomicBool,
    active: Mutex<String>,
    /// Ids that passed validation; the `theme` protocol serves nothing else.
    served: Mutex<HashSet<String>>,
}

impl AppState {
    pub fn new(themes_dir: PathBuf, exe_dir: PathBuf) -> Self {
        Self { themes_dir, exe_dir, net: Mutex::default(), store: secure_storage::default_store(), remote: Mutex::default(), factions: Mutex::default(), license: Mutex::default(), patch_cancel: AtomicBool::new(false), patching: AtomicBool::new(false), active: Mutex::new(DEFAULT_THEME.into()), served: Mutex::default() }
    }

    /// Folder holding `RF_Online.bin`: `GameDir=` from `Launcher.ini`, else the launcher's own folder.
    pub fn game_dir(&self, cfg: &LauncherSettings) -> PathBuf {
        if cfg.game_dir.trim().is_empty() { self.exe_dir.clone() } else { PathBuf::from(cfg.game_dir.trim()) }
    }

    pub fn active_theme(&self) -> String {
        self.active.lock().expect("active theme lock").clone()
    }

    pub fn set_active(&self, id: &str) {
        *self.active.lock().expect("active theme lock") = id.to_owned();
    }

    pub fn register(&self, theme: &LoadedTheme) {
        if !theme.bundled {
            self.served.lock().expect("served lock").insert(theme.manifest.id.clone());
        }
    }

    pub fn is_served(&self, id: &str) -> bool {
        self.served.lock().expect("served lock").contains(id)
    }
}

/// Window size comes from the theme pack (R-T9); the window stays hidden until this runs.
pub fn apply_window(window: &WebviewWindow, spec: &WindowSpec) {
    let _ = window.set_resizable(spec.resizable);
    let _ = window.set_min_size(Some(LogicalSize::new(
        f64::from(spec.min_width.unwrap_or(spec.width)),
        f64::from(spec.min_height.unwrap_or(spec.height)),
    )));
    let _ = window.set_size(LogicalSize::new(f64::from(spec.width), f64::from(spec.height)));
    let _ = window.center();
    let _ = window.show();
}

/// Typed command failure: `code` indexes `copy.json` on the UI side.
#[derive(Debug, Serialize)]
pub struct CmdError {
    pub code: String,
    pub message: String,
}

impl From<ThemeError> for CmdError {
    fn from(e: ThemeError) -> Self {
        Self { code: e.code().to_owned(), message: e.to_string() }
    }
}

impl From<NetError> for CmdError {
    fn from(e: NetError) -> Self {
        match e {
            NetError::Rejected(code) => {
                let (key, message) = result_codes::describe(code);
                Self { code: key.to_owned(), message }
            }
            other => Self { code: other.code().to_owned(), message: other.to_string() },
        }
    }
}

impl From<CredentialError> for CmdError {
    fn from(e: CredentialError) -> Self {
        Self { code: e.code().to_owned(), message: format!("{e:?}") }
    }
}
