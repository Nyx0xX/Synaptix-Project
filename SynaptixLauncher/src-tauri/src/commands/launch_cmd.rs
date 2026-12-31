use std::net::Ipv4Addr;

use synaptix_core::config::auth_mode;
use synaptix_core::config::launcher_ini::{resolve_ipv4, ClientEngine};
use synaptix_core::network::packets;
use synaptix_core::process::bins::{self, ClientBin};
use synaptix_core::process::default_set::{self, LaunchData};
use synaptix_core::process::nextgen_handoff::{self, NextGenHandoff, DEFAULT_HANDOFF_TTL_SEC, HANDOFF_SCHEMA, HANDOFF_VERSION};
use synaptix_core::process::{files, laa_patch};
use tauri::State;

use super::auth_cmd::settings;
use crate::app_state::{AppState, CmdError};
use crate::launch;

fn fail(code: &str, message: String) -> CmdError {
    CmdError { code: code.into(), message }
}

#[tauri::command]
pub fn list_client_bins(state: State<'_, AppState>) -> Vec<ClientBin> {
    let game_dir = state.game_dir(&settings(&state));
    bins::discover_bins(&game_dir)
}

#[tauri::command]
pub async fn launch_game(state: State<'_, AppState>, bin_name: Option<String>) -> Result<(), CmdError> {
    super::license_cmd::enforce_launch_gate(&state).await?;
    let cfg = settings(&state);
    let auth_cfg = auth_mode::load(&state.exe_dir);
    let engine = if auth_cfg.client_engine == ClientEngine::NextGenX64 || cfg.client_engine == ClientEngine::NextGenX64 {
        ClientEngine::NextGenX64
    } else {
        ClientEngine::Classic
    };
    let game_dir = state.game_dir(&cfg);
    let (account, serial, endpoint) = {
        let guard = state.net.lock().expect("net lock");
        let s = guard.as_ref().ok_or_else(|| fail("login.required", "sign in first".into()))?;
        let endpoint = s.endpoint.clone().ok_or_else(|| fail("world.notEntered", "choose a world first".into()))?;
        (s.account.clone(), s.login.account_serial, endpoint)
    };
    let (ip, port) = if cfg.override_world {
        let ip = resolve_ipv4(&cfg.world_ip)
            .ok_or_else(|| fail("net.config", format!("WorldIP '{}' could not be resolved to an IPv4 address", cfg.world_ip)))?;
        (ip, cfg.world_port)
    } else {
        (Ipv4Addr::from(endpoint.ip), endpoint.port)
    };
    let blob = default_set::build(&LaunchData {
        ip,
        port,
        username: &account,
        account_serial: serial,
        master_keys: endpoint.master_keys,
        client_version: packets::DEFAULT_VERSION,
        nation: default_set::nation_code(&cfg.nation),
    });
    let explicit_bin = bin_name.as_deref().map(str::trim).filter(|s| !s.is_empty()).map(str::to_owned);
    let preferred_bin = auth_cfg.preferred_bin.clone();

    tauri::async_runtime::spawn_blocking(move || -> Result<(), CmdError> {
        let map = |e: launch::LaunchError| {
            log::warn!("[Launch] failed: {}", e.code());
            fail(e.code(), e.to_string())
        };
        if engine == ClientEngine::NextGenX64 && explicit_bin.is_none() {
            launch::preflight_nextgen(&game_dir).map_err(map)?;
            if let Ok(renderer) = synaptix_core::config::renderer_settings::load_or_migrate(&game_dir) {
                let _ = crate::settings_source::sync_from_r3_settings(&game_dir, &renderer);
            }
            let handoff = NextGenHandoff {
                schema: HANDOFF_SCHEMA.to_owned(),
                version: HANDOFF_VERSION,
                issued_unix_sec: nextgen_handoff::now_unix_sec(),
                ttl_sec: DEFAULT_HANDOFF_TTL_SEC,
                launch_nonce_hex: nextgen_handoff::generate_nonce_hex()
                    .map_err(|code| fail(code, "Failed to generate launch nonce".into()))?,
                zone_ip: ip.to_string(),
                zone_port: port,
                username: account,
                account_serial: serial,
                master_keys: endpoint.master_keys,
                world_id: 0,
                premium: true,
                adult: false,
                nation: default_set::nation_index(&cfg.nation),
            };
            return launch::start_nextgen_with_handoff(&game_dir, &handoff).map_err(map);
        }
        let target_name = if let Some(name) = explicit_bin {
            name
        } else {
            let found = bins::discover_bins(&game_dir);
            if found.is_empty() {
                return Err(fail("launch.missingFile", "No client .bin executable found".into()));
            } else if found.len() == 1 {
                found[0].name.clone()
            } else if let Some(pref) = preferred_bin.filter(|p| found.iter().any(|b| b.name.eq_ignore_ascii_case(p))) {
                pref
            } else {
                return Err(fail("launch.chooseBin", "Multiple .bin executables found".into()));
            }
        };
        let (exe_path, machine) = bins::resolve_bin(&game_dir, &target_name)
            .map_err(|code| fail(code, format!("Invalid client binary: {target_name}")))?;
        log::info!("[Launch] starting {} (machine=0x{machine:04X})", target_name);
        launch::preflight_bin(&game_dir, &exe_path, machine).map_err(map)?;
        if machine == laa_patch::MACHINE_X86 {
            let renderer = synaptix_core::config::renderer_settings::load_or_migrate(&game_dir).map_err(|e| fail("settings.notFound", e.to_string()))?;
            crate::settings_source::sync_from_r3_settings(&game_dir, &renderer).map_err(|e| fail("settings.writeFailed", e.to_string()))?;
            files::write_private(&files::default_set_path(&game_dir), &blob).map_err(|e| fail("launch.writeFailed", e.to_string()))?;
            laa_patch::ensure_laa(&exe_path).map_err(|e| map(e.into()))?;
        } else {
            if let Ok(renderer) = synaptix_core::config::renderer_settings::load_or_migrate(&game_dir) {
                let _ = crate::settings_source::sync_from_r3_settings(&game_dir, &renderer);
            }
            files::write_private(&files::default_set_path(&game_dir), &blob).map_err(|e| fail("launch.writeFailed", e.to_string()))?;
        }
        launch::start_bin(&game_dir, &exe_path, machine).map_err(map)
    })
    .await
    .map_err(|e| fail("net.task", e.to_string()))?
}
