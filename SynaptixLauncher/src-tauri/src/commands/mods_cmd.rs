//! QoL client mods commands (`Synaptix/` toggles).
use synaptix_core::config::mod_flags::{self, ModFlags};
use tauri::State;

use super::auth_cmd::settings;
use crate::app_state::{AppState, CmdError};

#[tauri::command]
pub fn load_mod_flags(state: State<'_, AppState>) -> ModFlags {
    let game_dir = state.game_dir(&settings(&state));
    mod_flags::load(&game_dir)
}

#[tauri::command]
pub fn save_mod_flags(state: State<'_, AppState>, flags: ModFlags) -> Result<ModFlags, CmdError> {
    let game_dir = state.game_dir(&settings(&state));
    mod_flags::save(&game_dir, flags).map_err(|e| CmdError {
        code: "settings.writeFailed".into(),
        message: e.to_string(),
    })?;
    Ok(mod_flags::load(&game_dir))
}
