//! Security Hub HTTP/JSON client: profile, TOTP 2FA setup/confirm/disable, email & birthday.
use serde::{Deserialize, Serialize};

use super::synaptix_account::{get_json, post_json, post_json_bytes};
use super::synaptix_auth::SynaptixAuthError;

#[derive(Debug, Clone, Deserialize, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ClientProfileDto {
    #[serde(alias = "account_serial")]
    pub account_serial: u32,
    #[serde(alias = "account_id")]
    pub account_id: String,
    pub email: Option<String>,
    #[serde(alias = "email_verified")]
    pub email_verified: bool,
    #[serde(alias = "birth_date")]
    pub birth_date: Option<String>,
    #[serde(alias = "totp_enabled")]
    pub totp_enabled: bool,
    #[serde(alias = "billing_type")]
    pub billing_type: i16,
    #[serde(alias = "cash_balance")]
    pub cash_balance: i64,
}

#[derive(Debug, Clone, Deserialize)]
pub struct TotpSetupDto {
    pub secret: String,
    pub otpauth_uri: String,
}

#[derive(Deserialize)]
struct TotpConfirmRes {
    backup_codes: Vec<String>,
}

#[derive(Deserialize)]
struct EmailChangeRes {
    email: String,
}

#[derive(Deserialize)]
struct BirthdayRes {
    birth_date: String,
}

#[derive(Serialize)]
struct AuthBody<'a> {
    account_id: &'a str,
    password: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
}

#[derive(Serialize)]
struct TotpCodeBody<'a> {
    account_id: &'a str,
    password: &'a str,
    code: &'a str,
}

#[derive(Serialize)]
struct ChangeEmailReqBody<'a> {
    account_id: &'a str,
    password: &'a str,
    new_email: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
}

#[derive(Serialize)]
struct ConfirmCodeBody<'a> {
    account_id: &'a str,
    code: &'a str,
}

#[derive(Serialize)]
struct BirthdayBody<'a> {
    account_id: &'a str,
    password: &'a str,
    birth_date: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    totp_code: Option<&'a str>,
}

fn clean(opt: Option<&str>) -> Option<&str> {
    opt.map(str::trim).filter(|s| !s.is_empty())
}

pub fn get_profile(api_url: &str, session_token: &str) -> Result<ClientProfileDto, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    get_json(&format!("{base}/api/v1/client/profile"), session_token, 64 * 1024)
}

pub fn totp_setup(api_url: &str, account_id: &str, password: &str, totp_code: Option<&str>) -> Result<TotpSetupDto, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = AuthBody { account_id: account_id.trim(), password, totp_code: clean(totp_code) };
    post_json(&format!("{base}/api/v1/client/2fa/setup"), None, &body, 64 * 1024)
}

pub fn totp_confirm(api_url: &str, account_id: &str, password: &str, code: &str) -> Result<Vec<String>, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = TotpCodeBody { account_id: account_id.trim(), password, code: code.trim() };
    let res: TotpConfirmRes = post_json(&format!("{base}/api/v1/client/2fa/confirm"), None, &body, 64 * 1024)?;
    Ok(res.backup_codes)
}

pub fn totp_disable(api_url: &str, account_id: &str, password: &str, code: &str) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = TotpCodeBody { account_id: account_id.trim(), password, code: code.trim() };
    post_json_bytes(&format!("{base}/api/v1/client/2fa/disable"), None, &body, 64 * 1024)?;
    Ok(())
}

pub fn send_email_verify(api_url: &str, account_id: &str, password: &str, totp_code: Option<&str>) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = AuthBody { account_id: account_id.trim(), password, totp_code: clean(totp_code) };
    post_json_bytes(&format!("{base}/api/v1/client/email/send-verify"), None, &body, 64 * 1024)?;
    Ok(())
}

pub fn change_email_request(
    api_url: &str,
    account_id: &str,
    password: &str,
    new_email: &str,
    totp_code: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = ChangeEmailReqBody {
        account_id: account_id.trim(),
        password,
        new_email: new_email.trim(),
        totp_code: clean(totp_code),
    };
    post_json_bytes(&format!("{base}/api/v1/client/email/change-request"), None, &body, 64 * 1024)?;
    Ok(())
}

pub fn change_email_confirm(api_url: &str, account_id: &str, code: &str) -> Result<String, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = ConfirmCodeBody { account_id: account_id.trim(), code: code.trim() };
    let res: EmailChangeRes = post_json(&format!("{base}/api/v1/client/email/change-confirm"), None, &body, 64 * 1024)?;
    Ok(res.email)
}

pub fn set_birthday(
    api_url: &str,
    account_id: &str,
    password: &str,
    birth_date: &str,
    totp_code: Option<&str>,
) -> Result<String, SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let body = BirthdayBody {
        account_id: account_id.trim(),
        password,
        birth_date: birth_date.trim(),
        totp_code: clean(totp_code),
    };
    let res: BirthdayRes = post_json(&format!("{base}/api/v1/client/profile/birthday"), None, &body, 64 * 1024)?;
    Ok(res.birth_date)
}

#[cfg(test)]
#[path = "synaptix_security_tests.rs"]
mod tests;
