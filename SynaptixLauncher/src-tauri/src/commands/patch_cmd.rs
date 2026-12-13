//! Starts, repairs, closes locked game processes, and cancels the patch run (`patch://progress`).
use std::sync::atomic::Ordering;

use synaptix_core::config::auth_mode::{self, AuthMode};
use synaptix_core::doctor;
use synaptix_core::patcher::progress::{Phase, Progress};
use synaptix_core::patcher::sync::{sync, SyncConfig};
use synaptix_core::patcher::PatchError;
use tauri::{AppHandle, Emitter, Manager, State};

use super::auth_cmd::settings;
use crate::app_state::AppState;
use crate::remote;

fn emit(app: &AppHandle, progress: Progress) {
    let _ = app.emit("patch://progress", progress);
}

fn game_is_running(game_dir: &std::path::Path) -> bool {
    #[cfg(windows)]
    return !crate::game_proc::running(game_dir).is_empty();
    #[cfg(not(windows))]
    {
        let _ = game_dir;
        false
    }
}

fn failure(e: &PatchError, game_dir: &std::path::Path, required: bool) -> Progress {
    match e {
        PatchError::Http(_) => Progress::problem(Phase::Offline, e.code(), required),
        PatchError::Cancelled => Progress::problem(Phase::Failed, e.code(), false),
        PatchError::Io(_) if game_is_running(game_dir) => Progress::problem(Phase::Failed, "patch.gameRunning", false),
        PatchError::Io(_) => Progress::problem(Phase::Failed, e.code(), false),
        _ => Progress::problem(Phase::Failed, e.code(), true),
    }
}

fn resolve_patch_url(state: &AppState) -> Option<String> {
    let cfg = settings(state);
    if let Some(url) = state.remote.lock().expect("remote lock").patch_url.clone() {
        return Some(url);
    }
    let auth_cfg = auth_mode::load(&state.exe_dir);
    if auth_cfg.mode == AuthMode::SynaptixAuth {
        return Some(format!("{}/patches", auth_cfg.api_url.trim_end_matches('/')));
    }
    cfg.patch_url
}

fn run(app: &AppHandle, clean_parts: bool) {
    let state = app.state::<AppState>();
    let cfg = settings(&state);
    let url = resolve_patch_url(&state);
    let (Some(base_url), Some(key)) = (url, remote::public_key()) else {
        log::info!("[Patch] not configured (needs a patch URL and a public key)");
        emit(app, Progress::problem(Phase::Offline, "patch.notConfigured", false));
        return;
    };
    let game_dir = state.game_dir(&cfg);
    if clean_parts {
        if game_is_running(&game_dir) {
            emit(app, Progress::problem(Phase::Failed, "patch.gameRunning", false));
            return;
        }
        doctor::clean_part_files(&game_dir);
    }
    let sync_cfg = SyncConfig { base_url, game_dir: game_dir.clone(), public_key_hex: key.to_owned() };
    match sync(&sync_cfg, &state.patch_cancel, &|p| emit(app, p)) {
        Ok(outcome) => log::info!("[Patch] finished: {outcome:?}"),
        Err(e) => {
            log::warn!("[Patch] {e}");
            emit(app, failure(&e, &game_dir, cfg.patch_required));
        }
    }
}

fn spawn_patch(app: AppHandle, state: &AppState, clean_parts: bool, close_game_first: bool) {
    if state.patching.swap(true, Ordering::SeqCst) {
        return;
    }
    state.patch_cancel.store(false, Ordering::SeqCst);
    std::thread::spawn(move || {
        if close_game_first {
            let st = app.state::<AppState>();
            let game_dir = st.game_dir(&settings(&st));
            #[cfg(windows)]
            crate::game_proc::close_all(&game_dir);
            let _ = game_dir;
        }
        run(&app, clean_parts);
        app.state::<AppState>().patching.store(false, Ordering::SeqCst);
    });
}

#[tauri::command]
pub fn start_patch(app: AppHandle, state: State<'_, AppState>) {
    spawn_patch(app, &state, false, false);
}

#[tauri::command]
pub fn repair_client(app: AppHandle, state: State<'_, AppState>) {
    spawn_patch(app, &state, true, false);
}

#[tauri::command]
pub fn close_game_and_retry_patch(app: AppHandle, state: State<'_, AppState>) {
    spawn_patch(app, &state, true, true);
}

#[tauri::command]
pub fn cancel_patch(state: State<'_, AppState>) {
    state.patch_cancel.store(true, Ordering::SeqCst);
}
