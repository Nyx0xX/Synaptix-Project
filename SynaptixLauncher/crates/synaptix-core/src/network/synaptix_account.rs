//! Modern HTTP/JSON account self-service client for `Synaptix-AuthServer` (`/api/v1/client/*`).
use std::time::Duration;

use serde::de::DeserializeOwned;
use serde::{Deserialize, Serialize};

use crate::config::auth_mode::is_valid_api_url;

use super::synaptix_auth::SynaptixAuthError;

const TIMEOUT: Duration = Duration::from_secs(8);

#[derive(Deserialize)]
struct ApiErrorDto {
    code: Option<String>,
    message: Option<String>,
}

#[derive(Serialize)]
struct RegisterReq<'a> {
    account_id: &'a str,
    password: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    email: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    birth_date: Option<&'a str>,
}

#[derive(Serialize)]
struct ChangePasswordReq<'a> {
    account_id: &'a str,
    old_password: &'a str,
    new_password: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
}

#[derive(Serialize)]
struct ResetPinReq<'a> {
    account_id: &'a str,
    password: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
}

pub(crate) fn agent() -> ureq::Agent {
    ureq::Agent::config_builder()
        .ip_family(ureq::config::IpFamily::Ipv4Only)
        .timeout_global(Some(TIMEOUT))
        .max_redirects(0)
        .http_status_as_error(false)
        .build()
        .into()
}

pub(crate) fn validate_request_url(url: &str) -> Result<(), SynaptixAuthError> {
    if is_valid_api_url(url) {
        Ok(())
    } else {
        Err(SynaptixAuthError { code: "auth.invalidUrl".into(), message: "HTTPS URL required".into() })
    }
}

pub(crate) fn parse_api_error(body: &[u8], status: u16) -> SynaptixAuthError {
    if let Ok(err) = serde_json::from_slice::<ApiErrorDto>(body) {
        return SynaptixAuthError {
            code: err.code.unwrap_or_else(|| "login.unknown".into()),
            message: err.message.unwrap_or_else(|| format!("HTTP {status}")),
        };
    }
    SynaptixAuthError { code: "login.unknown".into(), message: format!("HTTP {status}") }
}

pub(crate) fn post_json_bytes<T: Serialize>(
    url: &str,
    bearer: Option<&str>,
    body_val: &T,
    limit: u64,
) -> Result<Vec<u8>, SynaptixAuthError> {
    validate_request_url(url)?;
    let payload = serde_json::to_vec(body_val).map_err(|e| SynaptixAuthError {
        code: "net.protocol".into(),
        message: e.to_string(),
    })?;
    let req = agent().post(url).header("Content-Type", "application/json");
    let req = match bearer {
        Some(tok) => req.header("Authorization", &format!("Bearer {tok}")),
        None => req,
    };
    let mut resp = req.send(&payload[..]).map_err(|e| SynaptixAuthError { code: "net.io".into(), message: e.to_string() })?;
    let status = resp.status().as_u16();
    let body = resp
        .body_mut()
        .with_config()
        .limit(limit)
        .read_to_vec()
        .map_err(|e| SynaptixAuthError { code: "net.protocol".into(), message: e.to_string() })?;
    if !(200..300).contains(&status) {
        return Err(parse_api_error(&body, status));
    }
    Ok(body)
}

pub(crate) fn post_json<T: Serialize, R: DeserializeOwned>(
    url: &str,
    bearer: Option<&str>,
    body_val: &T,
    limit: u64,
) -> Result<R, SynaptixAuthError> {
    let body = post_json_bytes(url, bearer, body_val, limit)?;
    serde_json::from_slice(&body).map_err(|e| SynaptixAuthError { code: "net.protocol".into(), message: e.to_string() })
}

pub(crate) fn get_json<R: DeserializeOwned>(url: &str, bearer: &str, limit: u64) -> Result<R, SynaptixAuthError> {
    validate_request_url(url)?;
    let mut resp = agent()
        .get(url)
        .header("Authorization", &format!("Bearer {bearer}"))
        .call()
        .map_err(|e| SynaptixAuthError { code: "net.io".into(), message: e.to_string() })?;
    let status = resp.status().as_u16();
    let body = resp
        .body_mut()
        .with_config()
        .limit(limit)
        .read_to_vec()
        .map_err(|e| SynaptixAuthError { code: "net.protocol".into(), message: e.to_string() })?;
    if !(200..300).contains(&status) {
        return Err(parse_api_error(&body, status));
    }
    serde_json::from_slice(&body).map_err(|e| SynaptixAuthError { code: "net.protocol".into(), message: e.to_string() })
}

pub fn register_account(
    api_url: &str,
    account_id: &str,
    password: &str,
    email: Option<&str>,
    birth_date: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let clean_email = email.map(str::trim).filter(|s| !s.is_empty());
    let clean_birth = birth_date.map(str::trim).filter(|s| !s.is_empty());
    post_json_bytes(
        &format!("{base}/api/v1/client/register"),
        None,
        &RegisterReq { account_id, password, email: clean_email, birth_date: clean_birth },
        64 * 1024,
    )?;
    Ok(())
}

pub fn change_password(
    api_url: &str,
    account_id: &str,
    old_password: &str,
    new_password: &str,
    totp_code: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let clean_totp = totp_code.map(str::trim).filter(|s| !s.is_empty());
    post_json_bytes(
        &format!("{base}/api/v1/client/change-password"),
        None,
        &ChangePasswordReq { account_id, old_password, new_password, totp_code: clean_totp },
        64 * 1024,
    )?;
    Ok(())
}

pub fn reset_game_pin(
    api_url: &str,
    account_id: &str,
    password: &str,
    totp_code: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let clean_totp = totp_code.map(str::trim).filter(|s| !s.is_empty());
    post_json_bytes(
        &format!("{base}/api/v1/client/reset-pin"),
        None,
        &ResetPinReq { account_id, password, totp_code: clean_totp },
        64 * 1024,
    )?;
    Ok(())
}

#[cfg(test)]
#[path = "synaptix_account_tests.rs"]
mod tests;
