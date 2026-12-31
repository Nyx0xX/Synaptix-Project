//! Modern HTTP/JSON client for `Synaptix-AuthServer` (`/api/v1/client/*`).
use std::net::Ipv4Addr;

use serde::{Deserialize, Serialize};

use super::responses::{LoginOk, World, WorldEndpoint};
use super::synaptix_account::{agent, post_json};

#[derive(Debug, Clone)]
pub struct SynaptixAuthError {
    pub code: String,
    pub message: String,
}

#[derive(Debug, Clone)]
pub struct HttpAuthSession {
    pub session_token: String,
    pub login: LoginOk,
    pub cash_balance: i64,
    pub billing_type: i16,
    pub is_staff: bool,
    pub worlds: Vec<World>,
    pub populations: Vec<u32>,
}

#[derive(Serialize)]
struct LoginReq<'a> {
    account_id: &'a str,
    password: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    client_hwid_hash: Option<&'a str>,
}

#[derive(Deserialize)]
struct WorldSnapshotDto {
    code: u8,
    name: String,
    #[serde(default)]
    world_type: u8,
    open: bool,
    service: bool,
    online_users: u32,
}

#[derive(Deserialize)]
struct LoginResDto {
    session_token: String,
    account_serial: u32,
    #[serde(default)]
    billing_type: i16,
    #[serde(default)]
    cash_balance: i64,
    #[serde(default)]
    is_staff: bool,
    worlds: Vec<WorldSnapshotDto>,
}

#[derive(Serialize)]
struct SelectWorldReq {
    world_code: u8,
}

#[derive(Deserialize)]
struct SelectWorldResDto {
    gate_ip: String,
    gate_port: u16,
    master_keys: [u32; 4],
}

pub fn login(
    api_url: &str,
    account_id: &str,
    password: &str,
    totp_code: Option<&str>,
    client_hwid_hash: Option<&str>,
) -> Result<HttpAuthSession, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/login");
    let clean_totp = totp_code.map(str::trim).filter(|s| !s.is_empty());
    let clean_hwid = client_hwid_hash.map(str::trim).filter(|s| !s.is_empty());
    let dto: LoginResDto = post_json(
        &url,
        None,
        &LoginReq {
            account_id,
            password,
            totp_code: clean_totp,
            client_hwid_hash: clean_hwid,
        },
        256 * 1024,
    )?;

    let mut pairs: Vec<(u8, World, u32)> = dto
        .worlds
        .into_iter()
        .map(|w| {
            let pop = w.online_users;
            (
                w.code,
                World {
                    code: w.code,
                    open: w.open && w.service,
                    name: w.name,
                    kind: w.world_type,
                },
                pop,
            )
        })
        .collect();
    pairs.sort_by_key(|(code, _, _)| *code);

    let worlds = pairs.iter().map(|(_, w, _)| w.clone()).collect();
    let populations = pairs.iter().map(|(_, _, p)| *p).collect();

    Ok(HttpAuthSession {
        session_token: dto.session_token,
        login: LoginOk {
            account_serial: dto.account_serial,
            billing_type: dto.billing_type.max(0) as u32,
            is_adult: true,
        },
        cash_balance: dto.cash_balance,
        billing_type: dto.billing_type,
        is_staff: dto.is_staff,
        worlds,
        populations,
    })
}

pub fn enter_world(
    api_url: &str,
    session_token: &str,
    world_code: u8,
) -> Result<WorldEndpoint, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/select-world");
    let dto: SelectWorldResDto = post_json(&url, Some(session_token), &SelectWorldReq { world_code }, 64 * 1024)?;

    let ip: Ipv4Addr = dto.gate_ip.parse().map_err(|_| SynaptixAuthError {
        code: "net.protocol".into(),
        message: "Invalid gate IP from Synaptix AuthServer".into(),
    })?;

    Ok(WorldEndpoint {
        ip: ip.octets(),
        port: dto.gate_port,
        master_keys: dto.master_keys,
    })
}

pub fn fetch_worlds(api_url: &str, session_token: &str) -> Result<(Vec<World>, Vec<u32>), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let raw: Vec<WorldSnapshotDto> = super::synaptix_account::get_json(&format!("{base}/api/v1/client/worlds"), session_token, 64 * 1024)?;
    let mut pairs: Vec<(u8, World, u32)> = raw
        .into_iter()
        .map(|w| (w.code, World { code: w.code, open: w.open && w.service, name: w.name, kind: w.world_type }, w.online_users))
        .collect();
    pairs.sort_by_key(|(code, _, _)| *code);
    Ok((
        pairs.iter().map(|(_, w, _)| w.clone()).collect(),
        pairs.iter().map(|(_, _, p)| *p).collect(),
    ))
}

pub fn logout(api_url: &str, session_token: &str) {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/logout");
    if super::synaptix_account::validate_request_url(&url).is_err() {
        return;
    }
    let _ = agent()
        .post(&url)
        .header("Authorization", &format!("Bearer {session_token}"))
        .send_empty();
}

#[cfg(test)]
#[path = "synaptix_auth_tests.rs"]
mod tests;
