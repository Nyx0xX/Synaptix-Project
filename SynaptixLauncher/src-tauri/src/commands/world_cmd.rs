use serde::Serialize;
use synaptix_core::network::{client, synaptix_auth, NetError};
use tauri::State;

use crate::app_state::{AppState, CmdError};
use crate::net_session::AuthTransport;

#[derive(Serialize)]
pub struct WorldDto {
    /// List position: the LoginServer addresses worlds by it.
    pub id: u32,
    pub name: String,
    pub status: &'static str,
    pub population: u32,
}

fn not_signed_in() -> CmdError {
    CmdError { code: "login.required".into(), message: "sign in first".into() }
}

#[tauri::command]
pub async fn list_worlds(state: State<'_, AppState>) -> Result<Vec<WorldDto>, CmdError> {
    let http_ctx = {
        let guard = state.net.lock().expect("net lock");
        let session = guard.as_ref().ok_or_else(not_signed_in)?;
        match &session.transport {
            AuthTransport::SynaptixHttp { api_url, token } => Some((api_url.clone(), token.clone())),
            AuthTransport::Native(_) => None,
        }
    };
    if let Some((api_url, token)) = http_ctx {
        if let Ok((worlds, pops)) = tauri::async_runtime::spawn_blocking(move || synaptix_auth::fetch_worlds(&api_url, &token))
            .await
            .unwrap_or(Err(synaptix_auth::SynaptixAuthError { code: "".into(), message: "".into() }))
        {
            let mut guard = state.net.lock().expect("net lock");
            if let Some(s) = guard.as_mut() {
                s.worlds = worlds;
                s.populations = pops;
            }
        }
    }
    let guard = state.net.lock().expect("net lock");
    let session = guard.as_ref().ok_or_else(not_signed_in)?;
    Ok(session
        .worlds
        .iter()
        .enumerate()
        .map(|(i, w)| WorldDto {
            id: u32::from(w.code),
            name: w.name.clone(),
            status: if w.open { "online" } else { "offline" },
            population: session.populations.get(i).copied().unwrap_or(0),
        })
        .collect())
}

/// Asks the LoginServer or Synaptix AuthServer for the game gate of world `id`.
#[tauri::command]
pub async fn enter_world(state: State<'_, AppState>, world_id: u32) -> Result<(), CmdError> {
    let index = u8::try_from(world_id).map_err(|_| CmdError { code: "world.index".into(), message: "bad world index".into() })?;
    let mut session = state.net.lock().expect("net lock").take().ok_or_else(not_signed_in)?;
    match &mut session.transport {
        AuthTransport::Native(_) => {
            let (mut session, result) = tauri::async_runtime::spawn_blocking(move || {
                let AuthTransport::Native(ref mut stream) = session.transport else { unreachable!() };
                let r = client::enter_world(stream, index);
                (session, r)
            })
            .await
            .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?;
            match result {
                Ok(endpoint) => {
                    log::info!("[Auth] world {index} selected");
                    log::debug!("[Auth] gate {:?}:{}", endpoint.ip, endpoint.port);
                    session.endpoint = Some(endpoint);
                    *state.net.lock().expect("net lock") = Some(session);
                    Ok(())
                }
                Err(e @ (NetError::Io(_) | NetError::Closed(_))) => Err(e.into()),
                Err(e) => {
                    *state.net.lock().expect("net lock") = Some(session);
                    Err(e.into())
                }
            }
        }
        AuthTransport::SynaptixHttp { api_url, token } => {
            let url = api_url.clone();
            let tok = token.clone();
            let result = tauri::async_runtime::spawn_blocking(move || {
                synaptix_auth::enter_world(&url, &tok, index)
            })
            .await
            .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?;
            match result {
                Ok(endpoint) => {
                    log::info!("[Auth] world {index} selected via SynaptixAuth");
                    log::debug!("[Auth] gate {:?}:{}", endpoint.ip, endpoint.port);
                    session.endpoint = Some(endpoint);
                    *state.net.lock().expect("net lock") = Some(session);
                    Ok(())
                }
                Err(e) => {
                    *state.net.lock().expect("net lock") = Some(session);
                    Err(CmdError { code: e.code, message: e.message })
                }
            }
        }
    }
}
