//! Security Hub Tauri commands: profile, TOTP 2FA QR setup/confirm/disable, email & birthday.
use serde::Serialize;
use synaptix_core::auth::qr_svg;
use synaptix_core::config::auth_mode;
use synaptix_core::network::synaptix_security::{self, ClientProfileDto};
use tauri::State;

use crate::app_state::{AppState, CmdError};
use crate::net_session::AuthTransport;

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct TotpSetupReply {
    pub secret: String,
    pub otpauth_uri: String,
    pub qr_svg: String,
}

fn map_err(e: synaptix_core::network::synaptix_auth::SynaptixAuthError) -> CmdError {
    CmdError { code: e.code, message: e.message }
}

#[tauri::command]
pub async fn get_synaptix_profile(state: State<'_, AppState>) -> Result<ClientProfileDto, CmdError> {
    let (api_url, token) = {
        let guard = state.net.lock().expect("net lock");
        let s = guard.as_ref().ok_or_else(|| CmdError { code: "login.required".into(), message: "sign in first".into() })?;
        match &s.transport {
            AuthTransport::SynaptixHttp { api_url, token } => (api_url.clone(), token.clone()),
            AuthTransport::Native(_) => {
                return Err(CmdError { code: "auth.mode".into(), message: "SynaptixAuth mode required".into() });
            }
        }
    };
    tauri::async_runtime::spawn_blocking(move || synaptix_security::get_profile(&api_url, &token).map_err(map_err))
        .await
        .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn setup_synaptix_2fa(
    state: State<'_, AppState>,
    account: String,
    password: String,
    totp_code: Option<String>,
) -> Result<TotpSetupReply, CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        let dto = synaptix_security::totp_setup(&api_url, &account, &password, totp_code.as_deref()).map_err(map_err)?;
        let qr = qr_svg::render_svg(&dto.otpauth_uri).unwrap_or_default();
        Ok(TotpSetupReply {
            secret: dto.secret,
            otpauth_uri: dto.otpauth_uri,
            qr_svg: qr,
        })
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn confirm_synaptix_2fa(
    state: State<'_, AppState>,
    account: String,
    password: String,
    code: String,
) -> Result<Vec<String>, CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || synaptix_security::totp_confirm(&api_url, &account, &password, &code).map_err(map_err))
        .await
        .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn disable_synaptix_2fa(
    state: State<'_, AppState>,
    account: String,
    password: String,
    code: String,
) -> Result<(), CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || synaptix_security::totp_disable(&api_url, &account, &password, &code).map_err(map_err))
        .await
        .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn send_synaptix_email_verify(
    state: State<'_, AppState>,
    account: String,
    password: String,
    totp_code: Option<String>,
) -> Result<(), CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_security::send_email_verify(&api_url, &account, &password, totp_code.as_deref()).map_err(map_err)
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn request_synaptix_email_change(
    state: State<'_, AppState>,
    account: String,
    password: String,
    new_email: String,
    totp_code: Option<String>,
) -> Result<(), CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_security::change_email_request(&api_url, &account, &password, &new_email, totp_code.as_deref()).map_err(map_err)
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn confirm_synaptix_email_change(
    state: State<'_, AppState>,
    account: String,
    code: String,
) -> Result<String, CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || synaptix_security::change_email_confirm(&api_url, &account, &code).map_err(map_err))
        .await
        .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}

#[tauri::command]
pub async fn set_synaptix_birthday(
    state: State<'_, AppState>,
    account: String,
    password: String,
    birth_date: String,
    totp_code: Option<String>,
) -> Result<String, CmdError> {
    let api_url = auth_mode::load(&state.exe_dir).api_url;
    tauri::async_runtime::spawn_blocking(move || {
        synaptix_security::set_birthday(&api_url, &account, &password, &birth_date, totp_code.as_deref()).map_err(map_err)
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?
}
