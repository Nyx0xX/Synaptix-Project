//! Applies a launcher update offered by the verified remote config: download and check the new
//! exe, swap it in by renaming, start it and exit. The new copy is started with `--updated` so it
//! waits for this process to release the single-instance lock (see `single_instance`).
use std::process::Command;

use synaptix_core::config::remote::RemoteConfig;
use synaptix_core::self_update::{download, new_path, swap, wanted};
use tauri::AppHandle;

pub const UPDATED_FLAG: &str = "--updated";

pub fn apply_if_offered(app: &AppHandle, cfg: &RemoteConfig) {
    let Some(offer) = &cfg.launcher_update else { return };
    let current = env!("CARGO_PKG_VERSION");
    if !wanted(current, offer) {
        return;
    }
    let Ok(exe) = std::env::current_exe() else { return };
    let new = new_path(&exe);
    log::info!("[Update] launcher {current} -> {}: downloading", offer.version);
    if let Err(e) = download(offer, &new) {
        log::warn!("[Update] not installed: {e}");
        let _ = std::fs::remove_file(&new);
        return;
    }
    if let Err(e) = swap(&exe, &new) {
        log::warn!("[Update] could not replace the launcher: {e}");
        let _ = std::fs::remove_file(&new);
        return;
    }
    log::info!("[Update] installed {}, restarting", offer.version);
    // The path now holds the new exe; this elevated process hands its rights to the child.
    match Command::new(&exe).arg(UPDATED_FLAG).current_dir(exe.parent().unwrap_or(std::path::Path::new("."))).spawn() {
        Ok(_) => app.exit(0),
        Err(e) => log::warn!("[Update] installed but the restart failed: {e}"),
    }
}
