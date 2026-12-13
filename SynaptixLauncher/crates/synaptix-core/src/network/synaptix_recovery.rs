//! Password recovery & email verification HTTP/JSON client for `Synaptix-AuthServer`.
use serde::Serialize;

use super::synaptix_account::post_json_bytes;
use super::synaptix_auth::SynaptixAuthError;

#[derive(Serialize)]
struct ForgotPasswordReq<'a> {
    identifier: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    birth_date: Option<&'a str>,
}

#[derive(Serialize)]
struct ResetPasswordReq<'a> {
    account_id: &'a str,
    code: &'a str,
    new_password: &'a str,
}

#[derive(Serialize)]
struct VerifyEmailReq<'a> {
    account_id: &'a str,
    code: &'a str,
}

pub fn forgot_password(
    api_url: &str,
    identifier: &str,
    birth_date: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/forgot-password");
    let clean_birth = birth_date.map(str::trim).filter(|s| !s.is_empty());
    post_json_bytes(
        &url,
        None,
        &ForgotPasswordReq {
            identifier: identifier.trim(),
            birth_date: clean_birth,
        },
        64 * 1024,
    )?;
    Ok(())
}

pub fn reset_password(
    api_url: &str,
    account_id: &str,
    code: &str,
    new_password: &str,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/reset-password");
    post_json_bytes(
        &url,
        None,
        &ResetPasswordReq {
            account_id: account_id.trim(),
            code: code.trim(),
            new_password,
        },
        64 * 1024,
    )?;
    Ok(())
}

pub fn verify_email(
    api_url: &str,
    account_id: &str,
    code: &str,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/email/verify");
    post_json_bytes(
        &url,
        None,
        &VerifyEmailReq {
            account_id: account_id.trim(),
            code: code.trim(),
        },
        64 * 1024,
    )?;
    Ok(())
}
