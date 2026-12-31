use serde::Serialize;
use synaptix_core::auth::credentials::Secret;
use synaptix_core::auth::validator::{self, CredentialError};
use synaptix_core::auth::vault::{self, SavedAccountsIndex};
use synaptix_core::config::auth_mode::{self, AuthMode};
use synaptix_core::config::launcher_ini::LauncherSettings;
use synaptix_core::network::{client, packets, synaptix_auth, NetError};
use tauri::State;

use crate::app_state::{AppState, CmdError};
use crate::net_session::{AuthTransport, NetSession};

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct LoginReply {
    pub name: String,
    pub auth_mode: String,
    pub cash_balance: i64,
    pub billing_type: i16,
    pub is_staff: bool,
}

pub(crate) fn settings(state: &AppState) -> LauncherSettings {
    crate::settings_source::load(&state.exe_dir)
}

#[tauri::command]
pub fn saved_account(state: State<'_, AppState>) -> Option<String> {
    vault::list(&state.exe_dir, &*state.store).active
}

#[tauri::command]
pub fn list_saved_accounts(state: State<'_, AppState>) -> SavedAccountsIndex {
    vault::list(&state.exe_dir, &*state.store)
}

#[tauri::command]
pub fn remove_saved_account(state: State<'_, AppState>, account: String) -> Result<SavedAccountsIndex, CmdError> {
    vault::forget(&state.exe_dir, &*state.store, &account)
        .map_err(|e| CmdError { code: "auth.vault".into(), message: e.to_string() })
}

fn resolve_password(state: &AppState, account: &str, typed: String) -> Result<Secret, CmdError> {
    if !typed.is_empty() {
        return Ok(Secret::new(typed));
    }
    match vault::resolve_secret(&state.exe_dir, &*state.store, account) {
        Ok(Some(secret)) => Ok(secret),
        _ => Err(CredentialError::PasswordEmpty.into()),
    }
}

#[tauri::command]
pub async fn login(
    state: State<'_, AppState>,
    account: String,
    password: String,
    remember: bool,
    totp_code: Option<String>,
) -> Result<LoginReply, CmdError> {
    let password = resolve_password(&state, &account, password)?;
    let mode_cfg = auth_mode::load(&state.exe_dir);
    let (session, auth_mode, cash_balance, billing_type, is_staff) = match mode_cfg.mode {
        AuthMode::Native => {
            validator::validate(&account, password.expose())?;
            let addr = settings(&state)
                .login_addr()
                .ok_or_else(|| CmdError { code: "net.config".into(), message: "LoginIP in Launcher.ini is not an IP address".into() })?;
            let user = account.clone();
            let pw = password.expose().to_owned();
            let s = tauri::async_runtime::spawn_blocking(move || -> Result<NetSession, NetError> {
                let mut stream = client::connect(addr)?;
                let s = client::login_flow(&mut stream, &user, &pw, packets::DEFAULT_VERSION)?;
                let pops = vec![0; s.worlds.len()];
                Ok(NetSession {
                    transport: AuthTransport::Native(stream),
                    account: user,
                    login: s.login,
                    worlds: s.worlds,
                    populations: pops,
                    endpoint: None,
                })
            })
            .await
            .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })??;
            (s, "native".to_owned(), 0, 0, false)
        }
        AuthMode::SynaptixAuth => {
            validator::validate_for_synaptix_auth(&account, password.expose())?;
            let api_url = mode_cfg.api_url.clone();
            let user = account.clone();
            let pw = password.expose().to_owned();
            let (s, cash_balance, billing_type, is_staff) =
                tauri::async_runtime::spawn_blocking(move || -> Result<(NetSession, i64, i16, bool), CmdError> {
                    let hwid = synaptix_core::auth::client_hwid::client_hwid_hash();
                    let s = synaptix_auth::login(
                        &api_url,
                        &user,
                        &pw,
                        totp_code.as_deref(),
                        hwid.as_deref(),
                    )
                    .map_err(|e| CmdError { code: e.code, message: e.message })?;
                    let net = NetSession {
                        transport: AuthTransport::SynaptixHttp { api_url, token: s.session_token },
                        account: user,
                        login: s.login,
                        worlds: s.worlds,
                        populations: s.populations,
                        endpoint: None,
                    };
                    Ok((net, s.cash_balance, s.billing_type, s.is_staff))
                })
                .await
                .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })??;
            (s, "synaptixAuth".to_owned(), cash_balance, billing_type, is_staff)
        }
    };
    let stored = if remember {
        vault::remember(&state.exe_dir, &*state.store, &account, &password).map(|_| ())
    } else {
        vault::forget(&state.exe_dir, &*state.store, &account).map(|_| ())
    };
    if let Err(e) = stored {
        log::warn!("[Auth] could not update the saved login: {e}");
    }
    log::info!("[Auth] signed in ({:?}); {} world(s)", mode_cfg.mode, session.worlds.len());
    *state.net.lock().expect("net lock") = Some(session);
    Ok(LoginReply { name: account, auth_mode, cash_balance, billing_type, is_staff })
}

#[tauri::command]
pub fn logout(state: State<'_, AppState>) {
    let old = state.net.lock().expect("net lock").take();
    if let Some(NetSession { transport: AuthTransport::SynaptixHttp { api_url, token }, .. }) = old {
        std::thread::spawn(move || synaptix_auth::logout(&api_url, &token));
    }
}
