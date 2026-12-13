//! Graphics and audio settings backed by protected Renderer.dat.
use serde::Serialize;
use synaptix_core::config::auth_mode::{self, AuthModeSettings};
use synaptix_core::config::hardware::{self, Adapter};
use synaptix_core::config::renderer_settings;
use synaptix_core::config::r3_schema::Preset;
use synaptix_core::config::r3_settings::{Detail, R3Settings, SettingsError};
use tauri::State;

use super::auth_cmd::settings;
use crate::app_state::{AppState, CmdError};

#[derive(Serialize)]
struct Resolution {
    width: u32,
    height: u32,
}

#[derive(Serialize)]
struct PresetDto {
    id: &'static str,
    detail: Detail,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SettingsData {
    /// False when there is no installed client to configure.
    found: bool,
    has_nextgen_x64: bool,
    settings: R3Settings,
    resolutions: Vec<Resolution>,
    adapters: Vec<Adapter>,
    presets: Vec<PresetDto>,
}

impl From<SettingsError> for CmdError {
    fn from(e: SettingsError) -> Self {
        Self { code: e.code().into(), message: e.to_string() }
    }
}

fn presets() -> Vec<PresetDto> {
    [("low", Preset::Low), ("default", Preset::Default), ("high", Preset::High), ("veryHigh", Preset::VeryHigh)]
        .into_iter()
        .filter_map(|(id, p)| {
            let d = p.details()?;
            Some(PresetDto { id, detail: Detail { texture: d.texture, light: d.light, glow: d.glow, shadow: d.shadow, detail_texture: d.detail_texture } })
        })
        .collect()
}

#[tauri::command]
pub async fn load_settings(state: State<'_, AppState>) -> Result<SettingsData, CmdError> {
    let game = state.game_dir(&settings(&state));
    tauri::async_runtime::spawn_blocking(move || {
        let has_bins = !synaptix_core::process::bins::discover_bins(&game).is_empty();
        let has_nextgen_x64 = crate::launch::has_nextgen_x64(&game);
        let found = has_bins || has_nextgen_x64;
        let settings = if found { renderer_settings::load_or_migrate(&game).map_err(|e| CmdError { code: "settings.notFound".into(), message: e.to_string() })? } else { R3Settings::from_text("") };
        Ok(SettingsData {
            found,
            has_nextgen_x64,
            settings,
            resolutions: hardware::resolutions().into_iter().map(|(width, height)| Resolution { width, height }).collect(),
            adapters: hardware::adapters(),
            presets: presets(),
        })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub fn save_settings(state: State<'_, AppState>, settings_in: R3Settings) -> Result<(), CmdError> {
    let game = state.game_dir(&settings(&state));
    let has_client = !synaptix_core::process::bins::discover_bins(&game).is_empty() || crate::launch::has_nextgen_x64(&game);
    if !has_client { return Err(CmdError { code: "settings.notFound".into(), message: "Client not installed".into() }); }
    settings_in.validate()?;
    renderer_settings::save(&game, &settings_in).map_err(|e| {
        log::warn!("[Settings] cannot write renderer configuration: {e}");
        CmdError { code: "settings.writeFailed".into(), message: e.to_string() }
    })?;
    log::info!("[Settings] saved");
    Ok(())
}

#[tauri::command]
pub fn load_auth_settings(state: State<'_, AppState>) -> AuthModeSettings {
    auth_mode::load(&state.exe_dir)
}

#[tauri::command]
pub fn save_auth_settings(state: State<'_, AppState>, auth_in: AuthModeSettings) -> Result<AuthModeSettings, CmdError> {
    let norm = auth_in.normalized();
    norm.validate().map_err(|code| CmdError {
        code: code.into(),
        message: "Invalid Synaptix AuthServer URL".into(),
    })?;
    auth_mode::save(&state.exe_dir, &norm).map_err(|e| CmdError {
        code: "settings.writeFailed".into(),
        message: e.to_string(),
    })?;
    log::info!("[Settings] auth mode saved: {:?}", norm.mode);
    Ok(norm)
}
