#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod commands;
mod config;
mod models;
mod repo;
mod vault;

use std::sync::Arc;

use commands::LicenseManagerService;

fn main() {
    tauri::Builder::default()
        .manage(Arc::new(LicenseManagerService::default()))
        .invoke_handler(tauri::generate_handler![
            commands::get_app_state,
            commands::save_config,
            commands::generate_master_key,
            commands::init_license_repo,
            commands::create_studio_license,
            commands::update_studio_license,
            commands::upsert_customer_license,
            commands::delete_customer_license,
            commands::preview_publish,
            commands::dry_run_verify,
            commands::sign_and_publish,
            commands::discard_staged_changes,
            commands::setup_git_repository
        ])
        .run(tauri::generate_context!())
        .expect("error while running SynaptixLicenseManager");
}
