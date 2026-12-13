use synaptix_core::auth::validator;
use synaptix_core::config::auth_mode;
use synaptix_core::network::{synaptix_account, synaptix_recovery};
use tauri::State;

use crate::app_state::{AppState, CmdError};

#[tauri::command]
pub async fn register_synaptix_account(
    state: State<'_, AppState>,
    account: String,
    password: String,
    email: Option<String>,
    birth_date: Option<String>,
) -> Result<(), CmdError> {
    validator::validate_for_synaptix_auth(&account, &password)?;
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_account::register_account(
            &api_url,
            &account,
            &password,
            email.as_deref(),
            birth_date.as_deref(),
        )
        .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn change_synaptix_password(
    state: State<'_, AppState>,
    account: String,
    old_password: String,
    new_password: String,
    totp_code: Option<String>,
) -> Result<(), CmdError> {
    validator::validate_for_synaptix_auth(&account, &old_password)?;
    validator::validate_for_synaptix_auth(&account, &new_password)?;
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_account::change_password(&api_url, &account, &old_password, &new_password, totp_code.as_deref())
            .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn reset_synaptix_pin(
    state: State<'_, AppState>,
    account: String,
    password: String,
    totp_code: Option<String>,
) -> Result<(), CmdError> {
    validator::validate_for_synaptix_auth(&account, &password)?;
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_account::reset_game_pin(&api_url, &account, &password, totp_code.as_deref())
            .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn forgot_synaptix_password(
    state: State<'_, AppState>,
    identifier: String,
    birth_date: Option<String>,
) -> Result<(), CmdError> {
    if identifier.trim().is_empty() {
        return Err(CmdError { code: "account.invalid_format".into(), message: "Identifier is required".into() });
    }
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_recovery::forgot_password(&api_url, &identifier, birth_date.as_deref())
            .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn reset_synaptix_password(
    state: State<'_, AppState>,
    account: String,
    code: String,
    new_password: String,
) -> Result<(), CmdError> {
    validator::validate_for_synaptix_auth(&account, &new_password)?;
    if code.trim().is_empty() {
        return Err(CmdError { code: "account.invalid_format".into(), message: "Code is required".into() });
    }
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_recovery::reset_password(&api_url, &account, &code, &new_password)
            .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn verify_synaptix_email(
    state: State<'_, AppState>,
    account: String,
    code: String,
) -> Result<(), CmdError> {
    if account.trim().is_empty() || code.trim().is_empty() {
        return Err(CmdError { code: "account.invalid_format".into(), message: "Account and code are required".into() });
    }
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_recovery::verify_email(&api_url, &account, &code)
            .map_err(|e| CmdError { code: e.code, message: e.message })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}
