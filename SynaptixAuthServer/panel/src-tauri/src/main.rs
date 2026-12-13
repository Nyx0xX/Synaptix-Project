#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod supervisor;

use std::sync::Arc;

use supervisor::{
    BackupResult, DaemonSupervisor, LauncherUpdatePublishResult, PanelBootstrap, PatchPublishResult,
    WorldBackupResult,
};
use tauri::State;

type Sup<'a> = State<'a, Arc<DaemonSupervisor>>;

/// Runs a supervisor call on a blocking worker thread. These calls spawn processes,
/// wait on ports and hash files, which would freeze the window on the main thread.
async fn off_main<T, F>(sup: &Sup<'_>, f: F) -> Result<T, String>
where
    T: Send + 'static,
    F: FnOnce(&DaemonSupervisor) -> Result<T, String> + Send + 'static,
{
    let sup = Arc::clone(sup.inner());
    tauri::async_runtime::spawn_blocking(move || f(&sup))
        .await
        .map_err(|e| format!("Background task failed: {e}"))?
}

#[tauri::command]
async fn get_panel_bootstrap(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| Ok(s.discover())).await
}

#[tauri::command]
async fn start_daemon(sup: Sup<'_>, mock_db: bool) -> Result<PanelBootstrap, String> {
    off_main(&sup, move |s| s.start(mock_db)).await
}

#[tauri::command]
async fn stop_daemon(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.stop()).await
}

#[tauri::command]
async fn restart_daemon(sup: Sup<'_>, mock_db: bool) -> Result<PanelBootstrap, String> {
    off_main(&sup, move |s| {
        let _ = s.stop();
        s.start(mock_db)
    })
    .await
}

#[tauri::command]
async fn start_postgres(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.start_postgres()).await
}

#[tauri::command]
async fn stop_postgres(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.stop_postgres()).await
}

#[tauri::command]
async fn start_discord_bot(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.start_discord_bot()).await
}

#[tauri::command]
async fn stop_discord_bot(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.stop_discord_bot()).await
}

#[tauri::command]
async fn start_all_stack(sup: Sup<'_>, mock_db: bool) -> Result<PanelBootstrap, String> {
    off_main(&sup, move |s| s.start_all_stack(mock_db)).await
}

#[tauri::command]
async fn stop_all_stack(sup: Sup<'_>) -> Result<PanelBootstrap, String> {
    off_main(&sup, |s| s.stop_all_stack()).await
}

#[tauri::command]
async fn backup_database(sup: Sup<'_>) -> Result<BackupResult, String> {
    off_main(&sup, |s| s.backup_database()).await
}

#[tauri::command]
async fn backup_world_database(sup: Sup<'_>) -> Result<WorldBackupResult, String> {
    off_main(&sup, |s| s.backup_world_database()).await
}

#[tauri::command]
async fn publish_client_patch(
    sup: Sup<'_>,
    source_dir: String,
    version: String,
) -> Result<PatchPublishResult, String> {
    off_main(&sup, move |s| s.publish_client_patch(&source_dir, &version)).await
}

#[tauri::command]
async fn publish_launcher_update(
    sup: Sup<'_>,
    exe_path: String,
    version: String,
    public_base_url: String,
) -> Result<LauncherUpdatePublishResult, String> {
    off_main(&sup, move |s| {
        s.publish_launcher_update(&exe_path, &version, &public_base_url)
    })
    .await
}

fn main() {
    tauri::Builder::default()
        .manage(Arc::new(DaemonSupervisor::default()))
        .invoke_handler(tauri::generate_handler![
            get_panel_bootstrap,
            start_daemon,
            stop_daemon,
            restart_daemon,
            start_postgres,
            stop_postgres,
            start_discord_bot,
            stop_discord_bot,
            start_all_stack,
            stop_all_stack,
            backup_database,
            backup_world_database,
            publish_client_patch,
            publish_launcher_update
        ])
        .run(tauri::generate_context!())
        .expect("error while running SynaptixAuthPanel");
}
