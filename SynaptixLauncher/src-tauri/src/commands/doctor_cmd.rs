//! Client Doctor diagnostics, safe log cleaner, and folder opener commands.
use synaptix_core::config::auth_mode::{self, AuthMode};
use synaptix_core::config::remote_fetch::fetch_status_text;
use synaptix_core::doctor::{self, CleanReport, DoctorReport};
use synaptix_core::network::ping::{tcp_ping, PING_TIMEOUT};
use tauri::State;

use super::auth_cmd::settings;
use crate::app_state::{AppState, CmdError};

#[tauri::command]
pub async fn run_client_doctor(state: State<'_, AppState>) -> Result<DoctorReport, CmdError> {
    let cfg = settings(&state);
    let game_dir = state.game_dir(&cfg);
    let auth_cfg = auth_mode::load(&state.exe_dir);
    tauri::async_runtime::spawn_blocking(move || {
        doctor::diagnose(&game_dir, || match auth_cfg.mode {
            AuthMode::SynaptixAuth => {
                let url = format!("{}/healthz", auth_cfg.api_url.trim_end_matches('/'));
                fetch_status_text(&url).is_some()
            }
            AuthMode::Native => cfg.login_addr().and_then(|a| tcp_ping(a, PING_TIMEOUT)).is_some(),
        })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })
}

#[tauri::command]
pub fn clean_client_logs(state: State<'_, AppState>) -> Result<CleanReport, CmdError> {
    let game_dir = state.game_dir(&settings(&state));
    Ok(doctor::clean_clutter(&game_dir))
}

#[tauri::command]
pub fn open_game_folder(state: State<'_, AppState>, subfolder: Option<String>) -> Result<(), CmdError> {
    let base = state.game_dir(&settings(&state));
    let target = match subfolder.as_deref() {
        Some("ScreenShots") => {
            let ss = base.join("ScreenShots");
            let _ = std::fs::create_dir_all(&ss);
            ss
        }
        _ => base,
    };
    tauri_plugin_opener::open_path(target, None::<&str>)
        .map_err(|e| CmdError { code: "link.open".into(), message: e.to_string() })
}
