//! Applies a launcher update offered by the verified remote config: stage download in
//! admin-only `%ProgramData%\SynaptixLauncher\staging`, verify handle + SHA-256, swap in,
//! re-verify the installed exe on an open handle, start it and exit.
use std::path::Path;
use std::process::Command;

use serde::Serialize;
use synaptix_core::config::remote::RemoteConfig;
use synaptix_core::self_update::{
    cleanup, install_verified, stage_download, staging_dir, verify_handle, wanted,
};
use tauri::{AppHandle, Emitter};

pub const UPDATED_FLAG: &str = "--updated";

#[derive(Clone, Serialize)]
struct SelfUpdateEvent<'a> {
    phase: &'a str,
    version: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    message: Option<String>,
}

fn emit_status(app: &AppHandle, phase: &str, version: &str, message: Option<String>) {
    let _ = app.emit("launcher://updating", SelfUpdateEvent { phase, version, message });
}

pub fn apply_if_offered(app: &AppHandle, cfg: &RemoteConfig) {
    let Some(offer) = &cfg.launcher_update else { return };
    let current = env!("CARGO_PKG_VERSION");
    if !wanted(current, offer) {
        return;
    }
    let Ok(exe) = std::env::current_exe() else { return };
    let staging = staging_dir();
    log::info!("[Update] launcher {current} -> {}: staging download", offer.version);
    emit_status(app, "downloading", &offer.version, None);
    let staged = match stage_download(offer, &staging) {
        Ok(p) => p,
        Err(e) => {
            log::warn!("[Update] not staged: {e}");
            emit_status(app, "failed", &offer.version, Some(e.to_string()));
            return;
        }
    };
    emit_status(app, "installing", &offer.version, None);
    if let Err(e) = install_verified(&exe, &staged, &staging, offer) {
        log::warn!("[Update] could not replace the launcher: {e}");
        let _ = std::fs::remove_file(&staged);
        cleanup(&exe);
        emit_status(app, "failed", &offer.version, Some(e.to_string()));
        return;
    }
    let _ = std::fs::remove_file(&staged);
    let exe_dir = exe.parent().unwrap_or(Path::new("."));
    let _verified_guard = match verify_handle(&exe, exe_dir, offer.size, &offer.sha256) {
        Ok(h) => h,
        Err(e) => {
            log::warn!("[Update] post-swap handle verification failed: {e}");
            emit_status(app, "failed", &offer.version, Some(e.to_string()));
            return;
        }
    };
    log::info!("[Update] installed {}, restarting", offer.version);
    emit_status(app, "restarting", &offer.version, None);
    match Command::new(&exe).arg(UPDATED_FLAG).current_dir(exe_dir).spawn() {
        Ok(_) => app.exit(0),
        Err(e) => {
            log::warn!("[Update] installed but the restart failed: {e}");
            emit_status(app, "failed", &offer.version, Some(e.to_string()));
        }
    }
}
