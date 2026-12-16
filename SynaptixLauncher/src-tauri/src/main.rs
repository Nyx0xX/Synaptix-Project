#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app_state;
mod commands;
#[cfg(windows)]
mod game_proc;
#[cfg(windows)]
mod launch;
mod logging;
mod net_session;
mod remote;
mod self_update;
mod settings_source;
mod single_instance;
mod theme_protocol;
mod tray;
#[cfg(windows)]
mod webview2;

use app_state::AppState;
use commands::{
    account_cmd, auth_cmd, doctor_cmd, launch_cmd, license_cmd, mods_cmd, patch_cmd, remote_cmd,
    security_cmd, settings_cmd, status_cmd, system_cmd, theme_cmd, world_cmd,
};
use synaptix_core::config::paths::themes_dir;

/// Theme precedence: `Launcher.ini` `Theme=`, then the cached signed remote config, then the default.
fn initial_state(exe_dir: &std::path::Path) -> AppState {
    let ini = settings_source::load(exe_dir);
    let cached = remote::load_cached();
    let state = AppState::new(themes_dir(exe_dir), exe_dir.to_path_buf());
    if let Some(id) = ini.theme.clone().or_else(|| cached.as_ref().and_then(|c| c.theme.clone())) {
        state.set_active(&id);
    }
    if let Some(cfg) = cached {
        *state.remote.lock().expect("remote lock") = cfg;
    }
    state
}

fn main() {
    let exe_dir = std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(std::path::Path::to_path_buf))
        .unwrap_or_default();

    #[cfg(windows)]
    if !webview2::installed() {
        webview2::explain_missing();
        return;
    }

    #[cfg(windows)]
    // After an update the old process is still closing: wait for it instead of treating it as a second copy.
    let wait = if std::env::args().any(|a| a == self_update::UPDATED_FLAG) { 50 } else { 0 };
    if !single_instance::acquire_waiting(r"Local\Synaptix.Launcher.Main", wait) {
        single_instance::focus_running("Reforged Faith Online");
        return;
    }

    synaptix_core::self_update::cleanup(&exe_dir.join("SynaptixLauncher.exe"));
    synaptix_core::patcher::replace::cleanup_old_files(&exe_dir);
    logging::init(&exe_dir.join("Synaptix").join("Launcher").join("launcher.log"));
    log::info!("[Launcher] started v{}", env!("CARGO_PKG_VERSION"));
    log::debug!("[Launcher] exe dir {}", exe_dir.display());

    tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .manage(initial_state(&exe_dir))
        .setup(|app| {
            tray::init(app.handle());
            status_cmd::start_gate_loop(app.handle().clone());
            remote::start(app.handle().clone());
            Ok(())
        })
        .register_uri_scheme_protocol("theme", theme_protocol::handle)
        .invoke_handler(tauri::generate_handler![
            theme_cmd::list_themes,
            theme_cmd::get_theme,
            theme_cmd::set_theme,
            auth_cmd::login,
            auth_cmd::logout,
            auth_cmd::saved_account,
            auth_cmd::list_saved_accounts,
            auth_cmd::remove_saved_account,
            account_cmd::register_synaptix_account,
            account_cmd::change_synaptix_password,
            account_cmd::reset_synaptix_pin,
            account_cmd::forgot_synaptix_password,
            account_cmd::reset_synaptix_password,
            account_cmd::verify_synaptix_email,
            security_cmd::get_synaptix_profile,
            security_cmd::setup_synaptix_2fa,
            security_cmd::confirm_synaptix_2fa,
            security_cmd::disable_synaptix_2fa,
            security_cmd::send_synaptix_email_verify,
            security_cmd::request_synaptix_email_change,
            security_cmd::confirm_synaptix_email_change,
            security_cmd::set_synaptix_birthday,
            world_cmd::list_worlds,
            world_cmd::enter_world,
            launch_cmd::list_client_bins,
            launch_cmd::launch_game,
            license_cmd::check_license,
            status_cmd::list_gates,
            settings_cmd::load_settings,
            settings_cmd::save_settings,
            settings_cmd::load_auth_settings,
            settings_cmd::save_auth_settings,
            mods_cmd::load_mod_flags,
            mods_cmd::save_mod_flags,
            doctor_cmd::run_client_doctor,
            doctor_cmd::clean_client_logs,
            doctor_cmd::open_game_folder,
            patch_cmd::start_patch,
            patch_cmd::repair_client,
            patch_cmd::close_game_and_retry_patch,
            patch_cmd::cancel_patch,
            remote_cmd::get_factions,
            remote_cmd::get_news,
            remote_cmd::get_links,
            system_cmd::window_minimize,
            system_cmd::window_close,
            system_cmd::window_hide_to_tray,
            system_cmd::open_url,
        ])
        .run(tauri::generate_context!())
        .expect("failed to run the launcher");
}
