use std::net::{Ipv4Addr, SocketAddr};
use std::sync::Arc;

use axum::extract::{ConnectInfo, Path as AxumPath, Query, State};
use axum::http::{HeaderMap, StatusCode};
use axum::response::{IntoResponse, Response};
use axum::Json;
use serde::Deserialize;

use auth_core::AuthEngine;
use auth_crypto::totp::{
    generate_backup_codes, generate_otp_6digit, generate_totp_secret, otpauth_uri, sha256_hex,
    verify_totp_step,
};
use auth_db::repo::{validate_new_password, DbError};

use crate::{
    authorize_account, credential_err_response, extract_client_ipv4, http_auth_err_response,
    internal_error_response, json_error, AuthErrorExt,
};
use auth_core::engine::second_factor_http_error;

#[derive(Deserialize)]
pub struct SendVerifyReq {
    pub account_id: String,
    pub password: String,
    #[serde(default)]
    pub totp_code: Option<String>,
}

#[derive(Deserialize)]
pub struct VerifyCodeReq {
    pub account_id: String,
    pub code: String,
}

#[derive(Deserialize)]
pub struct ChangeEmailReq {
    pub account_id: String,
    pub password: String,
    pub new_email: String,
    #[serde(default)]
    pub totp_code: Option<String>,
}

#[derive(Deserialize)]
pub struct ForgotPasswordReq {
    pub identifier: String,
    #[serde(default)]
    pub birth_date: Option<String>,
}

#[derive(Deserialize)]
pub struct ResetPasswordReq {
    pub account_id: String,
    pub code: String,
    pub new_password: String,
}

#[derive(Deserialize)]
pub struct TotpSetupReq {
    pub account_id: String,
    pub password: String,
    /// Required when 2FA is already enabled (replacing the authenticator).
    #[serde(default)]
    pub totp_code: Option<String>,
}

#[derive(Deserialize)]
pub struct TotpCodeReq {
    pub account_id: String,
    pub password: String,
    pub code: String,
}

#[derive(Deserialize)]
pub struct SetBirthdayReq {
    pub account_id: String,
    pub password: String,
    pub birth_date: String,
    #[serde(default)]
    pub totp_code: Option<String>,
}

#[derive(Deserialize)]
pub struct AdminUpdateProfileReq {
    #[serde(default)]
    pub email: Option<String>,
    #[serde(default)]
    pub email_verified: Option<bool>,
    #[serde(default)]
    pub birth_date: Option<String>,
}

#[derive(Deserialize)]
pub struct OutboxQuery {
    pub limit: Option<usize>,
}

#[derive(Deserialize)]
pub struct LinkCodeRequestReq {
    pub account_id: String,
}

#[derive(Deserialize)]
pub struct LinkCodeConfirmReq {
    pub account_id: String,
    pub code: String,
}

fn unix_secs_now() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn ip_blocked_resp() -> Response {
    json_error(StatusCode::FORBIDDEN, "account.blocked", "IP is temporarily blocked")
}

fn rate_limited_resp() -> Response {
    json_error(
        StatusCode::TOO_MANY_REQUESTS,
        "account.rate_limited",
        "Too many attempts; try again later",
    )
}

fn invalid_token_resp() -> Response {
    json_error(StatusCode::BAD_REQUEST, "token.invalid", "Invalid or expired code")
}

fn email_looks_valid(email: &str) -> bool {
    !email.is_empty() && email.contains('@') && email.len() <= 120
}

/// Consumes an emailed one-time code for `account_id`. An unknown account, a wrong
/// code and an expired code all look the same to the caller, and each wrong guess
/// counts against the IP, the account, and the token's own attempt cap.
async fn consume_emailed_code(
    engine: &AuthEngine,
    account_id: &str,
    purpose: &str,
    code: &str,
    ip: Option<Ipv4Addr>,
) -> Result<(auth_db::repo::ResolvedAccountProfile, Option<String>), Response> {
    // ip is None for trusted internal callers (the Discord bot via the admin API):
    // their wrong guesses count against the account and the token, never against loopback.
    let note_failure = |account_id: &str| match ip {
        Some(ip) => engine.note_auth_failure(account_id, ip),
        None => engine.firewall.on_account_fail(account_id),
    };
    if ip.is_some_and(|ip| !engine.firewall.is_ip_allowed(ip)) {
        return Err(ip_blocked_resp());
    }
    let account_id = account_id.trim();
    if engine.firewall.is_account_throttled(account_id) {
        return Err(rate_limited_resp());
    }
    let profile = match engine.repo.find_account_by_id(account_id).await {
        Ok(Some(p)) => p,
        Ok(None) => {
            note_failure(account_id);
            return Err(invalid_token_resp());
        }
        Err(e) => return Err(e.into_http_err()),
    };
    let hash = sha256_hex(code.trim());
    match engine
        .repo
        .consume_account_token(profile.serial, purpose, &hash)
        .await
    {
        Ok(Some(target)) => Ok((profile, target)),
        Ok(None) => {
            note_failure(account_id);
            Err(invalid_token_resp())
        }
        Err(e) => Err(e.into_http_err()),
    }
}

pub async fn api_client_email_send_verify(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<SendVerifyReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::UNAUTHORIZED,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    if !engine.firewall.try_recovery_request(ip) {
        return rate_limited_resp();
    }
    let profile = match engine.repo.find_account_by_id(&acc.account_id).await {
        Ok(Some(p)) if p.serial == acc.account_serial => p,
        Ok(_) => return StatusCode::NOT_FOUND.into_response(),
        Err(e) => return e.into_http_err(),
    };
    let Some(email) = profile.email.filter(|e| !e.trim().is_empty()) else {
        return json_error(
            StatusCode::BAD_REQUEST,
            "email.missing",
            "Account has no email configured",
        );
    };
    let otp = generate_otp_6digit();
    let hash = sha256_hex(&otp);
    if let Err(e) = engine
        .repo
        .create_account_token(acc.account_serial, "EMAIL_VERIFY", &hash, Some(&email), 15, ip)
        .await
    {
        return e.into_http_err();
    }
    let smtp_cfg = engine.config.read().smtp.clone();
    if let Err(e) = engine
        .mailer
        .send_code_email(
            &smtp_cfg,
            &email,
            Some(&acc.account_id),
            "EMAIL_VERIFY",
            "Synaptix RF Online - Verify Your Email",
            Some(&otp),
            &format!("Your email verification code is: {otp}\nValid for 15 minutes."),
        )
        .await
    {
        tracing::warn!("EMAIL_VERIFY delivery failed for '{}': {e}", acc.account_id);
        let _ = engine.repo.revoke_account_tokens(acc.account_serial, "EMAIL_VERIFY").await;
        return json_error(
            StatusCode::BAD_GATEWAY,
            "email.delivery_failed",
            "Failed to send verification email",
        );
    }
    Json(serde_json::json!({ "ok": true })).into_response()
}

pub async fn api_client_email_verify(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<VerifyCodeReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let (profile, _) =
        match consume_emailed_code(&engine, &body.account_id, "EMAIL_VERIFY", &body.code, Some(ip)).await {
            Ok(v) => v,
            Err(resp) => return resp,
        };
    if let Err(e) = engine.repo.mark_email_verified(profile.serial).await {
        return e.into_http_err();
    }
    engine.events.push_audit(
        "CLIENT_EMAIL_VERIFIED",
        Some(&profile.account_id),
        Some(ip.to_string()),
        format!("Email verified for '{}'", profile.account_id),
    );
    Json(serde_json::json!({ "ok": true, "email_verified": true })).into_response()
}

pub async fn api_client_email_change_request(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ChangeEmailReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let new_email = body.new_email.trim();
    if !email_looks_valid(new_email) {
        return json_error(StatusCode::BAD_REQUEST, "email.invalid", "Invalid email address");
    }
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::UNAUTHORIZED,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    if !engine.firewall.try_recovery_request(ip) {
        return rate_limited_resp();
    }
    match engine
        .repo
        .email_in_use(new_email, Some(acc.account_serial))
        .await
    {
        Ok(false) => {}
        Ok(true) => {
            return json_error(StatusCode::CONFLICT, "email.in_use", "Email is already in use")
        }
        Err(e) => return e.into_http_err(),
    }
    let otp = generate_otp_6digit();
    let hash = sha256_hex(&otp);
    if let Err(e) = engine
        .repo
        .create_account_token(acc.account_serial, "EMAIL_CHANGE", &hash, Some(new_email), 15, ip)
        .await
    {
        return e.into_http_err();
    }
    let smtp_cfg = engine.config.read().smtp.clone();
    if let Err(e) = engine
        .mailer
        .send_code_email(
            &smtp_cfg,
            new_email,
            Some(&acc.account_id),
            "EMAIL_CHANGE",
            "Synaptix RF Online - Confirm New Email",
            Some(&otp),
            &format!("Your email change confirmation code is: {otp}\nValid for 15 minutes."),
        )
        .await
    {
        tracing::warn!("EMAIL_CHANGE delivery failed for '{}': {e}", acc.account_id);
        let _ = engine.repo.revoke_account_tokens(acc.account_serial, "EMAIL_CHANGE").await;
        return json_error(
            StatusCode::BAD_GATEWAY,
            "email.delivery_failed",
            "Failed to send confirmation email",
        );
    }
    Json(serde_json::json!({ "ok": true })).into_response()
}

pub async fn api_client_email_change_confirm(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<VerifyCodeReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let (profile, target) =
        match consume_emailed_code(&engine, &body.account_id, "EMAIL_CHANGE", &body.code, Some(ip)).await {
            Ok(v) => v,
            Err(resp) => return resp,
        };
    let Some(target_email) = target else {
        return invalid_token_resp();
    };
    match engine
        .repo
        .email_in_use(&target_email, Some(profile.serial))
        .await
    {
        Ok(false) => {}
        Ok(true) => {
            return json_error(StatusCode::CONFLICT, "email.in_use", "Email is already in use")
        }
        Err(e) => return e.into_http_err(),
    }
    if let Err(e) = engine
        .repo
        .update_email_verified(profile.serial, &target_email)
        .await
    {
        return e.into_http_err();
    }
    engine.events.push_audit(
        "CLIENT_EMAIL_CHANGED",
        Some(&profile.account_id),
        Some(ip.to_string()),
        format!("Email updated & verified for '{}'", profile.account_id),
    );
    Json(serde_json::json!({ "ok": true, "email": target_email, "email_verified": true }))
        .into_response()
}

pub async fn api_client_forgot_password(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ForgotPasswordReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    if !engine.firewall.is_ip_allowed(ip) {
        return ip_blocked_resp();
    }
    // Recovery requests have their own hourly allowance; they no longer count as
    // failed logins, so asking for a reset can't lock the address out of the game.
    if !engine.firewall.try_recovery_request(ip) {
        return rate_limited_resp();
    }
    let ident = body.identifier.trim();
    if !ident.is_empty() {
        // An identifier containing '@' is an email; anything else is an account ID.
        // A bare number is never treated as a serial here.
        let found = if ident.contains('@') {
            engine
                .repo
                .resolve_account(ident)
                .await
                .ok()
                .flatten()
                .filter(|p| p.email.as_deref().is_some_and(|e| e.eq_ignore_ascii_case(ident)))
        } else {
            engine.repo.find_account_by_id(ident).await.ok().flatten()
        };
        if let Some(profile) = found {
            let bday_ok = match (&profile.birth_date, &body.birth_date) {
                (Some(expected), Some(given)) if !given.trim().is_empty() => {
                    expected == given.trim()
                }
                (_, Some(given)) if !given.trim().is_empty() => false,
                _ => true,
            };
            if bday_ok && !profile.is_staff {
                if let Some(email) = profile.email.as_deref().filter(|e| !e.trim().is_empty()) {
                    let otp = generate_otp_6digit();
                    let hash = sha256_hex(&otp);
                    if engine
                        .repo
                        .create_account_token(
                            profile.serial,
                            "PASSWORD_RESET",
                            &hash,
                            Some(email),
                            15,
                            ip,
                        )
                        .await
                        .is_ok()
                    {
                        let smtp_cfg = engine.config.read().smtp.clone();
                        if let Err(e) = engine
                            .mailer
                            .send_code_email(
                                &smtp_cfg,
                                email,
                                Some(&profile.account_id),
                                "PASSWORD_RESET",
                                "Synaptix RF Online - Password Reset Code",
                                Some(&otp),
                                &format!(
                                    "Your password reset code for '{}' is: {otp}\nValid for 15 minutes.",
                                    profile.account_id
                                ),
                            )
                            .await
                        {
                            tracing::warn!("PASSWORD_RESET delivery failed for '{}': {e}", profile.account_id);
                            let _ = engine.repo.revoke_account_tokens(profile.serial, "PASSWORD_RESET").await;
                        }
                    }
                }
            }
        }
    }
    // Always return generic 200 OK to prevent account/email enumeration
    Json(serde_json::json!({
        "ok": true,
        "message": "If the account and email exist, a reset code has been dispatched."
    }))
    .into_response()
}

pub async fn api_client_reset_password(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ResetPasswordReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    // Validate before consuming: a rejected password must not burn the code.
    if let Err(e) = validate_new_password(&body.new_password) {
        return e.into_http_err();
    }
    let (profile, _) =
        match consume_emailed_code(&engine, &body.account_id, "PASSWORD_RESET", &body.code, Some(ip)).await {
            Ok(v) => v,
            Err(resp) => return resp,
        };
    if let Err(e) = engine
        .repo
        .change_password(profile.serial, &body.new_password)
        .await
    {
        return e.into_http_err();
    }
    engine.invalidate_http_sessions(profile.serial);
    engine.firewall.on_account_success(&profile.account_id);
    engine.events.push_audit(
        "CLIENT_PASSWORD_RESET",
        Some(&profile.account_id),
        Some(ip.to_string()),
        format!("Password reset via OTP for '{}'", profile.account_id),
    );
    Json(serde_json::json!({ "ok": true })).into_response()
}

pub async fn api_client_2fa_setup(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<TotpSetupReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    // With 2FA already on, replacing the authenticator needs the current code (or a
    // backup code); the password alone is not enough.
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::UNAUTHORIZED,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    let secret = generate_totp_secret();
    let enc_secret = match engine.encrypt_totp_secret(acc.account_serial, &secret) {
        Ok(s) => s,
        Err(e) => return internal_error_response(&e),
    };
    if let Err(e) = engine.repo.set_totp_pending(acc.account_serial, &enc_secret).await {
        return e.into_http_err();
    }
    let uri = otpauth_uri("SynaptixRF", &acc.account_id, &secret);
    Json(serde_json::json!({ "secret": secret, "otpauth_uri": uri })).into_response()
}

pub async fn api_client_2fa_confirm(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<TotpCodeReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let acc = match engine
        .verify_credentials(&body.account_id, &body.password, ip)
        .await
    {
        Ok(a) => a,
        Err(e) => return credential_err_response(e, StatusCode::UNAUTHORIZED),
    };
    // A pending secret only exists after an authorised `/2fa/setup` call.
    let Ok((_, _, Some(stored_pending))) = engine.repo.get_totp_state(acc.account_serial).await else {
        return json_error(StatusCode::BAD_REQUEST, "2fa.not_setup", "Run 2FA setup first");
    };
    let pending = match engine.decrypt_totp_secret(acc.account_serial, &stored_pending) {
        Ok(p) => p,
        Err(e) => return internal_error_response(&e),
    };
    let Some(step) = verify_totp_step(&pending, body.code.trim(), unix_secs_now(), 1) else {
        engine.note_auth_failure(&acc.account_id, ip);
        return json_error(StatusCode::BAD_REQUEST, "login.invalid_2fa", "Invalid 2FA code");
    };
    let enc_secret = match engine.encrypt_totp_secret(acc.account_serial, &pending) {
        Ok(s) => s,
        Err(e) => return internal_error_response(&e),
    };
    let codes = generate_backup_codes(8);
    let hashes: Vec<String> = codes.iter().map(|c| sha256_hex(c)).collect();
    if let Err(e) = engine
        .repo
        .enable_totp(acc.account_serial, &enc_secret, &hashes)
        .await
    {
        return e.into_http_err();
    }
    if let Err(e) = engine
        .repo
        .record_totp_step_if_newer(acc.account_serial, step)
        .await
    {
        return e.into_http_err();
    }
    engine.events.push_audit(
        "CLIENT_2FA_ENABLED",
        Some(&acc.account_id),
        Some(ip.to_string()),
        format!("TOTP 2FA enabled for '{}'", acc.account_id),
    );
    Json(serde_json::json!({ "enabled": true, "backup_codes": codes })).into_response()
}

pub async fn api_client_2fa_disable(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<TotpCodeReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let acc = match engine
        .verify_credentials(&body.account_id, &body.password, ip)
        .await
    {
        Ok(a) => a,
        Err(e) => return credential_err_response(e, StatusCode::UNAUTHORIZED),
    };
    if !acc.totp_enabled {
        return Json(serde_json::json!({ "enabled": false })).into_response();
    }
    if let Err(e) = engine
        .verify_second_factor(&acc, Some(&body.code), ip, true)
        .await
    {
        return http_auth_err_response(second_factor_http_error(e));
    }
    if let Err(e) = engine.repo.disable_totp(acc.account_serial).await {
        return e.into_http_err();
    }
    engine.events.push_audit(
        "CLIENT_2FA_DISABLED",
        Some(&acc.account_id),
        Some(ip.to_string()),
        format!("TOTP 2FA disabled for '{}'", acc.account_id),
    );
    Json(serde_json::json!({ "enabled": false })).into_response()
}

pub async fn api_client_set_birthday(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<SetBirthdayReq>,
) -> Response {
    let ip = match extract_client_ipv4(&engine, connect, &headers) {
        Ok(ip) => ip,
        Err(resp) => return resp,
    };
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::UNAUTHORIZED,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    match engine.repo.find_account_by_id(&acc.account_id).await {
        Ok(Some(profile)) if profile.serial == acc.account_serial => {
            if profile.birth_date.is_some() {
                return json_error(
                    StatusCode::CONFLICT,
                    "profile.birthday_locked",
                    "Birthday is already set",
                );
            }
        }
        Ok(_) => return StatusCode::NOT_FOUND.into_response(),
        Err(e) => return e.into_http_err(),
    }
    if let Err(e) = engine.repo.set_birth_date(acc.account_serial, &body.birth_date).await {
        return e.into_http_err();
    }
    Json(serde_json::json!({ "ok": true, "birth_date": body.birth_date.trim() })).into_response()
}

pub async fn api_admin_update_profile(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<AdminUpdateProfileReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    if let Some(em) = body.email.as_deref().map(str::trim).filter(|e| !e.is_empty()) {
        let taken = engine
            .repo
            .email_in_use(em, Some(serial))
            .await
            .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
        if taken {
            return Err((
                StatusCode::CONFLICT,
                "Email is already used by another account".into(),
            ));
        }
    }
    engine
        .repo
        .admin_update_profile(
            serial,
            body.email.as_deref(),
            body.email_verified,
            body.birth_date.as_deref(),
        )
        .await
        .map_err(|e| match e {
            DbError::NotFound(_) => (StatusCode::NOT_FOUND, e.to_string()),
            DbError::InvalidInput(_) => (StatusCode::BAD_REQUEST, e.to_string()),
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    engine.events.push_audit(
        "ADMIN_UPDATE_PROFILE",
        None,
        None,
        format!("Admin updated profile for serial {serial}"),
    );
    Ok(Json(serde_json::json!({ "ok": true })))
}

pub async fn api_admin_disable_2fa(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    engine
        .repo
        .disable_totp(serial)
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    engine.events.push_audit(
        "ADMIN_DISABLE_2FA",
        None,
        None,
        format!("Admin emergency-disabled 2FA for serial {serial}"),
    );
    Ok(Json(serde_json::json!({ "ok": true, "enabled": false })))
}

pub async fn api_mail_outbox(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<OutboxQuery>,
) -> impl IntoResponse {
    Json(engine.mailer.recent_outbox(q.limit.unwrap_or(50)))
}

/// Admin route used by the Discord bot: emails a one-time code to the account's
/// own address so that only the account owner can complete `/link`.
pub async fn api_link_code_request(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<LinkCodeRequestReq>,
) -> Response {
    let account_id = body.account_id.trim();
    let profile = match engine.repo.find_account_by_id(account_id).await {
        Ok(Some(p)) => p,
        Ok(None) => return json_error(StatusCode::NOT_FOUND, "login.unregistered", "Account not found"),
        Err(e) => return e.into_http_err(),
    };
    if profile.is_staff {
        return json_error(
            StatusCode::FORBIDDEN,
            "login.blocked",
            "Staff accounts cannot be linked this way",
        );
    }
    let Some(email) = profile.email.as_deref().filter(|e| !e.trim().is_empty()) else {
        return json_error(
            StatusCode::CONFLICT,
            "email.missing",
            "Account has no email configured",
        );
    };
    let otp = generate_otp_6digit();
    let hash = sha256_hex(&otp);
    if let Err(e) = engine
        .repo
        .create_account_token(
            profile.serial,
            "DISCORD_LINK",
            &hash,
            Some(email),
            15,
            Ipv4Addr::LOCALHOST,
        )
        .await
    {
        return e.into_http_err();
    }
    let smtp_cfg = engine.config.read().smtp.clone();
    if let Err(e) = engine
        .mailer
        .send_code_email(
            &smtp_cfg,
            email,
            Some(&profile.account_id),
            "DISCORD_LINK",
            "Synaptix RF Online - Discord Link Code",
            Some(&otp),
            &format!(
                "Your Discord link code for '{}' is: {otp}\nValid for 15 minutes.\nIf you did not request this, ignore this email.",
                profile.account_id
            ),
        )
        .await
    {
        tracing::warn!("DISCORD_LINK delivery failed for '{}': {e}", profile.account_id);
        let _ = engine.repo.revoke_account_tokens(profile.serial, "DISCORD_LINK").await;
        return json_error(
            StatusCode::BAD_GATEWAY,
            "email.delivery_failed",
            "Failed to send Discord link email",
        );
    }
    Json(serde_json::json!({ "ok": true })).into_response()
}

pub async fn api_link_code_confirm(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<LinkCodeConfirmReq>,
) -> Response {
    let (profile, _) = match consume_emailed_code(
        &engine,
        &body.account_id,
        "DISCORD_LINK",
        &body.code,
        None,
    )
    .await
    {
        Ok(v) => v,
        Err(resp) => return resp,
    };
    engine.events.push_audit(
        "DISCORD_LINK_VERIFIED",
        Some(&profile.account_id),
        None,
        format!("Discord link code verified for '{}'", profile.account_id),
    );
    Json(serde_json::json!({
        "ok": true,
        "account_id": profile.account_id,
        "serial": profile.serial,
    }))
    .into_response()
}
