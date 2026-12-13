use synaptix_core::theme::{self, LoadedTheme, ThemeSummary};
use tauri::{State, WebviewWindow};

use crate::app_state::{apply_window, AppState, CmdError};

#[tauri::command]
pub fn list_themes(state: State<AppState>) -> Vec<ThemeSummary> {
    theme::discover(&state.themes_dir)
}

/// Startup path: never fails; an invalid or missing pack yields the bundled default.
#[tauri::command]
pub fn get_theme(id: Option<String>, lang: Option<String>, state: State<AppState>, window: WebviewWindow) -> LoadedTheme {
    let id = id.unwrap_or_else(|| state.active_theme());
    let loaded = theme::load_or_default_localized(&state.themes_dir, &id, lang.as_deref());
    state.register(&loaded);
    apply_window(&window, &loaded.manifest.window);
    loaded
}

/// Runtime switch: an invalid pack is reported to the UI and the current theme stays.
#[tauri::command]
pub fn set_theme(id: String, lang: Option<String>, state: State<AppState>, window: WebviewWindow) -> Result<LoadedTheme, CmdError> {
    let loaded = theme::load_localized(&state.themes_dir, &id, lang.as_deref())
        .inspect_err(|e| log::warn!("[Theme] '{id}' rejected: {e}"))?;
    state.register(&loaded);
    state.set_active(&id);
    apply_window(&window, &loaded.manifest.window);
    Ok(loaded)
}
