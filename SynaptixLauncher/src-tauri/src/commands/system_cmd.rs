use tauri::WebviewWindow;

use crate::app_state::CmdError;

#[tauri::command]
pub fn window_minimize(window: WebviewWindow) {
    let _ = window.minimize();
}

#[tauri::command]
pub fn window_close(window: WebviewWindow) {
    let _ = window.close();
}

#[tauri::command]
pub fn window_hide_to_tray(window: WebviewWindow) {
    let _ = window.hide();
}

/// Only `http`/`https` ever reach the shell (R-A9).
#[tauri::command]
pub fn open_url(url: String) -> Result<(), CmdError> {
    let lower = url.to_ascii_lowercase();
    if !(lower.starts_with("http://") || lower.starts_with("https://")) {
        return Err(CmdError { code: "link.scheme".into(), message: "only http(s) links are opened".into() });
    }
    tauri_plugin_opener::open_url(url, None::<&str>)
        .map_err(|e| CmdError { code: "link.open".into(), message: e.to_string() })
}
