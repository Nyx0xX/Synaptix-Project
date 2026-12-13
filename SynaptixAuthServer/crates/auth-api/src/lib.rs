//! Axum HTTP REST + WebSocket Control API & `Synaptix Launcher` Hub.

use std::net::{IpAddr, Ipv4Addr, SocketAddr, SocketAddrV4};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::time::Duration;

use auth_config::stores::LauncherRemoteConfig;
use auth_config::worlds::WorldRegistryError;
use auth_config::WorldEntryConfig;
use auth_core::engine::{second_factor_http_error, CredentialError, HttpAuthError};
use auth_core::events::LivePushEvent;
use auth_core::AuthEngine;
use auth_crypto::constant_time_eq;
use auth_db::{AuthenticatedAccount, DbError};

mod wave3_routes;
use wave3_routes::*;

pub(crate) trait AuthErrorExt {
    fn into_http_err(self) -> Response;
}

impl AuthErrorExt for DbError {
    fn into_http_err(self) -> Response {
        match self {
            DbError::InvalidInput(m) => (
                StatusCode::BAD_REQUEST,
                Json(serde_json::json!({ "code": "account.invalid_format", "message": m })),
            )
                .into_response(),
            DbError::NotFound(m) => (
                StatusCode::NOT_FOUND,
                Json(serde_json::json!({ "code": "login.unregistered", "message": m })),
            )
                .into_response(),
            DbError::AlreadyExists(_) => (
                StatusCode::CONFLICT,
                Json(serde_json::json!({ "code": "account.exists", "message": "Account ID already exists" })),
            )
                .into_response(),
            other => internal_error_response(&other),
        }
    }
}

/// Logs the real error and returns a generic body, so database details never
/// reach a public client.
pub(crate) fn internal_error_response(e: &dyn std::fmt::Display) -> Response {
    tracing::error!("Internal error on public route: {e}");
    (
        StatusCode::INTERNAL_SERVER_ERROR,
        Json(serde_json::json!({ "code": "account.error", "message": "Internal server error" })),
    )
        .into_response()
}

pub(crate) fn json_error(status: StatusCode, code: &str, message: &str) -> Response {
    (status, Json(serde_json::json!({ "code": code, "message": message }))).into_response()
}

/// Client-facing response for a failed `AuthEngine::verify_credentials`. Unknown
/// account and wrong password share one answer (`invalid_status`).
pub(crate) fn credential_err_response(e: CredentialError, invalid_status: StatusCode) -> Response {
    match e {
        CredentialError::IpBlocked => {
            json_error(StatusCode::FORBIDDEN, "account.blocked", "IP is temporarily blocked")
        }
        CredentialError::Throttled => json_error(
            StatusCode::TOO_MANY_REQUESTS,
            "account.rate_limited",
            "Too many attempts; try again later",
        ),
        CredentialError::Invalid => {
            json_error(invalid_status, "account.wrong_password", "Wrong account or password")
        }
        CredentialError::DevIpDenied => {
            json_error(StatusCode::FORBIDDEN, "login.blocked", "Unauthorized Dev IP")
        }
        CredentialError::Blocked(reason) => json_error(StatusCode::FORBIDDEN, "login.blocked", &reason),
        CredentialError::Database => json_error(
            StatusCode::INTERNAL_SERVER_ERROR,
            "account.error",
            "Internal server error",
        ),
    }
}

/// Password + (when enabled) second-factor check used by every self-service route.
pub(crate) async fn authorize_account(
    engine: &AuthEngine,
    account_id: &str,
    password: &str,
    totp_code: Option<&str>,
    ip: Ipv4Addr,
    invalid_status: StatusCode,
) -> Result<AuthenticatedAccount, Response> {
    let acc = engine
        .verify_credentials(account_id, password, ip)
        .await
        .map_err(|e| credential_err_response(e, invalid_status))?;
    engine
        .verify_second_factor(&acc, totp_code, ip, true)
        .await
        .map_err(|e| http_auth_err_response(second_factor_http_error(e)))?;
    Ok(acc)
}
use axum::extract::ws::{Message, WebSocket};
use axum::extract::{ConnectInfo, Path as AxumPath, Query, Request, State, WebSocketUpgrade};
use axum::http::{header, HeaderMap, HeaderValue, Method, StatusCode};
use axum::middleware::{self, Next};
use axum::response::{IntoResponse, Response};
use axum::routing::{delete, get, post, put};
use axum::{Extension, Json, Router};
use ipnet::IpNet;
use serde::{Deserialize, Serialize};
use tokio::sync::Notify;
use tower_http::cors::{AllowOrigin, CorsLayer};

pub fn build_router(engine: Arc<AuthEngine>) -> Router {
    build_router_with_shutdown(engine, Arc::new(Notify::new()))
}

pub fn build_router_with_shutdown(engine: Arc<AuthEngine>, shutdown: Arc<Notify>) -> Router {
    // Browsers may only call this API from the listed origins (the control panel by
    // default). Native clients such as the Launcher are not subject to CORS.
    let origins: Vec<HeaderValue> = engine
        .config
        .read()
        .security
        .cors_allowed_origins
        .iter()
        .filter_map(|o| HeaderValue::from_str(o.trim()).ok())
        .collect();
    let cors = CorsLayer::new()
        .allow_origin(AllowOrigin::list(origins))
        .allow_methods([Method::GET, Method::POST, Method::PUT, Method::DELETE, Method::OPTIONS])
        .allow_headers([header::AUTHORIZATION, header::CONTENT_TYPE]);

    let protected = Router::new()
        .route("/api/v1/overview", get(api_overview))
        .route("/api/v1/server/gate", post(api_set_gate))
        .route("/api/v1/server/shutdown", post(api_server_shutdown))
        .route("/api/v1/worlds", get(api_list_worlds).post(api_add_world))
        .route("/api/v1/worlds/:code/service", post(api_world_service))
        .route("/api/v1/worlds/:code/kick-all", post(api_world_kick_all))
        .route("/api/v1/worlds/:code/max-users", post(api_world_max_users))
        .route("/api/v1/worlds/:code/announce", post(api_world_announce))
        .route("/api/v1/worlds/broadcast", post(api_world_broadcast))
        .route("/api/v1/sessions", get(api_list_sessions))
        .route("/api/v1/sessions/:serial/kick", post(api_kick_session))
        .route("/api/v1/sessions/:serial/mute", post(api_mute_session))
        .route("/api/v1/accounts", get(api_search_accounts))
        .route("/api/v1/accounts/resolve", get(api_resolve_account))
        .route("/api/v1/accounts/player", post(api_create_player))
        .route("/api/v1/accounts/staff", post(api_create_staff))
        .route("/api/v1/accounts/:serial/password", post(api_change_password))
        .route("/api/v1/accounts/:serial/profile", post(api_admin_update_profile))
        .route("/api/v1/accounts/:serial/2fa/disable", post(api_admin_disable_2fa))
        .route("/api/v1/accounts/:serial/ban", post(api_ban_account_by_serial))
        .route("/api/v1/accounts/link-code/request", post(api_link_code_request))
        .route("/api/v1/accounts/link-code/confirm", post(api_link_code_confirm))
        .route("/api/v1/mail/outbox", get(api_mail_outbox))
        .route("/api/v1/billing/:serial", get(api_get_billing))
        .route("/api/v1/billing/:serial/wallet", post(api_adjust_wallet))
        .route("/api/v1/billing/:serial/premium", post(api_activate_premium))
        .route("/api/v1/history/sessions", get(api_history_sessions))
        .route("/api/v1/history/bans", get(api_history_bans))
        .route("/api/v1/history/push-closes", get(api_history_push_closes))
        .route("/api/v1/history/population", get(api_history_population))
        .route("/api/v1/bans", get(api_list_bans).post(api_add_ban))
        .route("/api/v1/bans/:serial", delete(api_remove_ban))
        .route("/api/v1/firewall", get(api_firewall_status))
        .route(
            "/api/v1/firewall/ban-ip",
            post(api_ban_ip).delete(api_unban_ip),
        )
        .route(
            "/api/v1/firewall/whitelist",
            post(api_add_whitelist).delete(api_remove_whitelist),
        )
        .route(
            "/api/v1/firewall/dev-cidr",
            post(api_add_dev_cidr).delete(api_remove_dev_cidr),
        )
        .route(
            "/api/v1/firewall/db-blocks",
            get(api_list_db_blocks)
                .post(api_upsert_db_block)
                .delete(api_delete_db_block),
        )
        .route("/api/v1/launcher-hub", get(api_get_launcher_hub))
        .route("/api/v1/launcher-hub/config", put(api_put_launcher_hub))
        .route("/api/v1/launcher-hub/keygen", post(api_keygen_launcher_hub))
        .route("/api/v1/logs", get(api_recent_logs))
        .route("/ws/v1/live", get(ws_live))
        .route_layer(middleware::from_fn_with_state(
            Arc::clone(&engine),
            bearer_auth_middleware,
        ));

    Router::new()
        .route("/healthz", get(healthz))
        .route("/metrics", get(prometheus_metrics))
        .route("/patches/*path", get(serve_patch_file))
        .route("/launcher/race-online.json", get(launcher_race_online))
        .route("/launcher/remote.json", get(launcher_remote_json))
        .route("/launcher/remote.json.sig", get(launcher_remote_sig))
        .route("/api/v1/client/login", post(api_client_login))
        .route("/api/v1/client/register", post(api_client_register))
        .route("/api/v1/client/change-password", post(api_client_change_password))
        .route("/api/v1/client/reset-pin", post(api_client_reset_pin))
        .route("/api/v1/client/email/send-verify", post(api_client_email_send_verify))
        .route("/api/v1/client/email/verify", post(api_client_email_verify))
        .route("/api/v1/client/email/change-request", post(api_client_email_change_request))
        .route("/api/v1/client/email/change-confirm", post(api_client_email_change_confirm))
        .route("/api/v1/client/forgot-password", post(api_client_forgot_password))
        .route("/api/v1/client/reset-password", post(api_client_reset_password))
        .route("/api/v1/client/2fa/setup", post(api_client_2fa_setup))
        .route("/api/v1/client/2fa/confirm", post(api_client_2fa_confirm))
        .route("/api/v1/client/2fa/disable", post(api_client_2fa_disable))
        .route("/api/v1/client/profile/birthday", post(api_client_set_birthday))
        .route("/api/v1/client/profile", get(api_client_profile))
        .route("/api/v1/client/worlds", get(api_client_worlds))
        .route("/api/v1/client/select-world", post(api_client_select_world))
        .route("/api/v1/client/logout", post(api_client_logout))
        .merge(protected)
        .layer(Extension(shutdown))
        .layer(cors)
        .with_state(engine)
}

#[derive(Deserialize)]
struct TokenQuery {
    token: Option<String>,
}

async fn bearer_auth_middleware(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<TokenQuery>,
    req: Request,
    next: Next,
) -> Result<Response, StatusCode> {
    let expected = engine.config.read().security.api_bearer_token.clone();
    let header_tok = req
        .headers()
        .get(header::AUTHORIZATION)
        .and_then(|v| v.to_str().ok())
        .and_then(|s| s.strip_prefix("Bearer "))
        .map(str::trim);

    // `?token=` exists only because browsers cannot set headers on a WebSocket
    // upgrade; everywhere else a token in the URL would leak into logs and history.
    let query_tok = if req.uri().path() == "/ws/v1/live" {
        q.token.as_deref()
    } else {
        None
    };
    let provided = header_tok.or(query_tok);
    match provided {
        Some(tok) if !expected.is_empty() && constant_time_eq(tok.as_bytes(), expected.as_bytes()) => {
            Ok(next.run(req).await)
        }
        _ => Err(StatusCode::UNAUTHORIZED),
    }
}

async fn healthz(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(serde_json::json!({
        "status": "ok",
        "uptime_secs": engine.started_at.elapsed().as_secs(),
        "external_login_open": engine.external_login_open.load(Ordering::Relaxed),
        "maintenance_mode": engine.maintenance_mode.load(Ordering::Relaxed),
    }))
}

async fn prometheus_metrics(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    let ov = engine.overview().await;
    let race_total = (ov.race_counts.bellato as usize)
        .saturating_add(ov.race_counts.cora as usize)
        .saturating_add(ov.race_counts.accretia as usize);
    let online_players = race_total.max(ov.in_world_sessions);
    let db_healthy = if ov.db_health.user_db_ok { 1 } else { 0 };

    let body = format!(
        "# HELP synaptix_online_players Total online players across active worlds\n\
         # TYPE synaptix_online_players gauge\n\
         synaptix_online_players {online_players}\n\
         # HELP synaptix_race_players Online players per race\n\
         # TYPE synaptix_race_players gauge\n\
         synaptix_race_players{{race=\"bellato\"}} {}\n\
         synaptix_race_players{{race=\"cora\"}} {}\n\
         synaptix_race_players{{race=\"accretia\"}} {}\n\
         # HELP synaptix_login_attempts_total Total login attempts processed\n\
         # TYPE synaptix_login_attempts_total counter\n\
         synaptix_login_attempts_total {}\n\
         # HELP synaptix_firewall_rejected_total Total TCP connections rejected by firewall\n\
         # TYPE synaptix_firewall_rejected_total counter\n\
         synaptix_firewall_rejected_total {}\n\
         # HELP synaptix_uptime_seconds AuthServer uptime in seconds\n\
         # TYPE synaptix_uptime_seconds gauge\n\
         synaptix_uptime_seconds {}\n\
         # HELP synaptix_db_healthy Database health status (1=healthy, 0=unhealthy)\n\
         # TYPE synaptix_db_healthy gauge\n\
         synaptix_db_healthy {db_healthy}\n",
        ov.race_counts.bellato,
        ov.race_counts.cora,
        ov.race_counts.accretia,
        ov.login_attempts_total,
        ov.firewall_rejected_accepts,
        ov.uptime_secs,
    );

    (
        [(
            header::CONTENT_TYPE,
            "text/plain; version=0.0.4; charset=utf-8",
        )],
        body,
    )
}

async fn serve_patch_file(AxumPath(raw_path): AxumPath<String>) -> Response {
    let trimmed = raw_path.trim_start_matches('/');
    if trimmed.is_empty()
        || trimmed.contains("..")
        || trimmed.contains('\\')
        || trimmed.contains('\0')
    {
        return StatusCode::FORBIDDEN.into_response();
    }

    let rel = Path::new(trimmed);
    for comp in rel.components() {
        if !matches!(comp, Component::Normal(_)) {
            return StatusCode::FORBIDDEN.into_response();
        }
    }

    let root = PathBuf::from("./patches");
    let Ok(canon_root) = tokio::fs::canonicalize(&root).await else {
        return StatusCode::NOT_FOUND.into_response();
    };
    let candidate = root.join(rel);
    let Ok(canon_target) = tokio::fs::canonicalize(&candidate).await else {
        return StatusCode::NOT_FOUND.into_response();
    };
    if !canon_target.starts_with(&canon_root) {
        return StatusCode::FORBIDDEN.into_response();
    }
    let len = match tokio::fs::metadata(&canon_target).await {
        Ok(meta) if meta.is_file() => meta.len(),
        _ => return StatusCode::NOT_FOUND.into_response(),
    };

    let Ok(file) = tokio::fs::File::open(&canon_target).await else {
        return StatusCode::NOT_FOUND.into_response();
    };
    // Stream from disk: patch files can be hundreds of MB.
    let body = axum::body::Body::from_stream(tokio_util::io::ReaderStream::new(file));

    let content_type = match canon_target
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .as_deref()
    {
        Some("json") => "application/json",
        Some("txt") | Some("md") | Some("log") => "text/plain; charset=utf-8",
        Some("zip") => "application/zip",
        _ => "application/octet-stream",
    };

    (
        [
            (header::CONTENT_TYPE, content_type.to_owned()),
            (header::CONTENT_LENGTH, len.to_string()),
        ],
        body,
    )
        .into_response()
}

async fn launcher_race_online(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(engine.race_counts())
}

async fn launcher_remote_json(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    let bytes = engine.launcher_hub.read().json_bytes.clone();
    ([(header::CONTENT_TYPE, "application/json")], bytes)
}

async fn launcher_remote_sig(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    let sig = engine.launcher_hub.read().sig_hex.clone();
    ([(header::CONTENT_TYPE, "text/plain; charset=utf-8")], sig)
}

async fn api_overview(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(engine.overview().await)
}

#[derive(Deserialize)]
struct SetGateReq {
    external_login_open: Option<bool>,
    maintenance_mode: Option<bool>,
}

async fn api_set_gate(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<SetGateReq>,
) -> impl IntoResponse {
    if let Some(open) = body.external_login_open {
        engine.external_login_open.store(open, Ordering::Relaxed);
        engine.events.push_audit(
            "GATE_TOGGLE",
            None,
            None,
            format!("External login gate set to {open}"),
        );
    }
    if let Some(maint) = body.maintenance_mode {
        engine.maintenance_mode.store(maint, Ordering::Relaxed);
        engine.events.push_audit(
            "MAINTENANCE_TOGGLE",
            None,
            None,
            format!("Maintenance mode set to {maint}"),
        );
    }
    engine.events.notify_state_changed("gate_toggle");
    Json(serde_json::json!({
        "external_login_open": engine.external_login_open.load(Ordering::Relaxed),
        "maintenance_mode": engine.maintenance_mode.load(Ordering::Relaxed),
    }))
}

async fn api_server_shutdown(
    State(engine): State<Arc<AuthEngine>>,
    Extension(shutdown): Extension<Arc<Notify>>,
) -> impl IntoResponse {
    engine.events.push_audit(
        "SERVER_SHUTDOWN_API",
        None,
        None,
        "Graceful server shutdown requested via Control API",
    );
    shutdown.notify_one();
    Json(serde_json::json!({
        "ok": true,
        "shutting_down": true,
    }))
}

async fn api_list_worlds(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(engine.world_snapshots())
}

#[derive(Deserialize)]
struct AddWorldReq {
    name: String,
    gate: String,
    db_name: String,
    db_ip: String,
}

async fn api_add_world(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<AddWorldReq>,
) -> Response {
    let Ok(gate) = body.gate.trim().parse::<SocketAddrV4>() else {
        return json_error(StatusCode::BAD_REQUEST, "world.invalid", "Enter a game gate in IPv4:port format");
    };
    let world = WorldEntryConfig {
        name: body.name.trim().to_owned(),
        gate: Some(gate),
        db_name: body.db_name.trim().to_owned(),
        db_ip: body.db_ip.trim().to_owned(),
        ..WorldEntryConfig::default()
    };
    match tokio::task::spawn_blocking(move || engine.add_world(world)).await {
        Ok(Ok(world)) => (StatusCode::CREATED, Json(world)).into_response(),
        Ok(Err(err)) => {
            let (status, code) = match err {
                WorldRegistryError::Conflict(_) => (StatusCode::CONFLICT, "world.conflict"),
                WorldRegistryError::Full => (StatusCode::CONFLICT, "world.list_full"),
                WorldRegistryError::Invalid(_) => (StatusCode::BAD_REQUEST, "world.invalid"),
                WorldRegistryError::NotConfigured => (StatusCode::SERVICE_UNAVAILABLE, "world.not_configured"),
                WorldRegistryError::Storage => (StatusCode::INTERNAL_SERVER_ERROR, "world.storage"),
            };
            json_error(status, code, &err.to_string())
        }
        Err(err) => internal_error_response(&err),
    }
}

#[derive(Deserialize)]
struct WorldServiceReq {
    service: bool,
}

async fn api_world_service(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(code): AxumPath<u8>,
    Json(body): Json<WorldServiceReq>,
) -> Result<impl IntoResponse, StatusCode> {
    if engine.set_world_service(code, body.service) {
        Ok(Json(serde_json::json!({ "ok": true })))
    } else {
        Err(StatusCode::NOT_FOUND)
    }
}

async fn api_world_kick_all(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(code): AxumPath<u8>,
) -> Result<impl IntoResponse, StatusCode> {
    if engine.kick_all_world(code) {
        Ok(Json(serde_json::json!({ "ok": true })))
    } else {
        Err(StatusCode::NOT_FOUND)
    }
}

#[derive(Deserialize)]
struct MaxUsersReq {
    max_users: u32,
}

async fn api_world_max_users(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(code): AxumPath<u8>,
    Json(body): Json<MaxUsersReq>,
) -> Result<impl IntoResponse, StatusCode> {
    let mut worlds = engine.worlds.write();
    let Some(w) = worlds.iter_mut().find(|w| w.code == code) else {
        return Err(StatusCode::NOT_FOUND);
    };
    w.max_users = body.max_users.clamp(1, 4032);
    Ok(Json(serde_json::json!({ "ok": true, "max_users": w.max_users })))
}

#[derive(Deserialize)]
struct WorldAnnounceReq {
    message: String,
}

async fn api_world_announce(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(code): AxumPath<u8>,
    Json(body): Json<WorldAnnounceReq>,
) -> impl IntoResponse {
    let sent_to = engine.broadcast_world_msg(Some(code), &body.message);
    Json(serde_json::json!({ "sent_to": sent_to }))
}

#[derive(Deserialize)]
struct BroadcastReq {
    world_code: Option<u8>,
    message: String,
}

async fn api_world_broadcast(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<BroadcastReq>,
) -> impl IntoResponse {
    let sent_to = engine.broadcast_world_msg(body.world_code, &body.message);
    Json(serde_json::json!({ "sent_to": sent_to }))
}

async fn api_list_sessions(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(engine.session_snapshots())
}

async fn api_kick_session(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
) -> Result<impl IntoResponse, StatusCode> {
    if engine.force_kick_serial(serial).await {
        Ok(Json(serde_json::json!({ "ok": true })))
    } else {
        Err(StatusCode::NOT_FOUND)
    }
}

#[derive(Deserialize)]
struct MuteReq {
    hours: u16,
}

async fn api_mute_session(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<MuteReq>,
) -> Result<impl IntoResponse, StatusCode> {
    let ok = engine.chat_mute_serial(serial, body.hours);
    let _ = engine
        .repo
        .ban_account(serial, i32::from(body.hours), 1, "Chat muted by GM", "AuthPanel")
        .await;
    if ok {
        Ok(Json(serde_json::json!({ "ok": true })))
    } else {
        Ok(Json(serde_json::json!({ "ok": true, "note": "Persisted in DB; user not currently in world" })))
    }
}

#[derive(Deserialize)]
struct AccountSearchQuery {
    q: Option<String>,
}

async fn api_search_accounts(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<AccountSearchQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .search_accounts(q.q.as_deref().unwrap_or(""), 100)
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

#[derive(Deserialize)]
struct CreatePlayerReq {
    account_id: String,
    password: String,
    #[serde(default)]
    email: Option<String>,
    #[serde(default = "default_true")]
    is_adult: bool,
}

fn default_true() -> bool {
    true
}

async fn api_create_player(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CreatePlayerReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let serial = engine
        .repo
        .create_player_account_ex(
            &body.account_id,
            &body.password,
            body.email.as_deref(),
            body.is_adult,
            Ipv4Addr::LOCALHOST,
        )
        .await
        .map_err(|e| (StatusCode::BAD_REQUEST, e.to_string()))?;
    engine.events.push_audit(
        "ACCOUNT_CREATE_PLAYER",
        Some(&body.account_id),
        None,
        format!("Created player account '{}' (serial={serial})", body.account_id),
    );
    Ok(Json(serde_json::json!({ "serial": serial })))
}

#[derive(Deserialize)]
struct ChangePasswordReq {
    new_password: String,
}

async fn api_change_password(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<ChangePasswordReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    engine
        .repo
        .change_password(serial, &body.new_password)
        .await
        .map_err(|e| match e {
            DbError::NotFound(_) => (StatusCode::NOT_FOUND, e.to_string()),
            DbError::InvalidInput(_) => (StatusCode::BAD_REQUEST, e.to_string()),
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    engine.invalidate_http_sessions(serial);
    engine.events.push_audit(
        "ACCOUNT_CHANGE_PASSWORD",
        None,
        None,
        format!("Password updated for serial {serial}"),
    );
    Ok(Json(serde_json::json!({ "ok": true })))
}

async fn api_get_billing(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let profile = engine
        .repo
        .get_billing_profile(serial)
        .await
        .map_err(|e| match e {
            DbError::NotFound(_) => (StatusCode::NOT_FOUND, e.to_string()),
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    let transactions = engine
        .repo
        .list_cash_transactions(serial, 50)
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(serde_json::json!({
        "profile": profile,
        "transactions": transactions,
    })))
}

#[derive(Deserialize)]
struct WalletAdjustReq {
    #[serde(default = "default_tx_type")]
    tx_type: String,
    delta: i64,
    reference_id: Option<String>,
    character_name: Option<String>,
    item_code: Option<String>,
    world_name: Option<String>,
}

fn default_tx_type() -> String {
    "TOPUP".into()
}

async fn api_adjust_wallet(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<WalletAdjustReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let balance = engine
        .repo
        .adjust_cash_balance(
            serial,
            &body.tx_type,
            body.delta,
            body.reference_id.as_deref(),
            body.character_name.as_deref(),
            body.item_code.as_deref(),
            body.world_name.as_deref(),
        )
        .await
        .map_err(|e| match e {
            DbError::NotFound(_) => (StatusCode::NOT_FOUND, e.to_string()),
            DbError::InsufficientFunds { .. } | DbError::InvalidInput(_) => {
                (StatusCode::BAD_REQUEST, e.to_string())
            }
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    engine.events.push_audit(
        "BILLING_WALLET_ADJUST",
        None,
        None,
        format!("Wallet {} delta={} -> balance={} (serial={serial})", body.tx_type, body.delta, balance),
    );
    Ok(Json(serde_json::json!({ "account_serial": serial, "cash_balance": balance })))
}

#[derive(Deserialize)]
struct ActivatePremiumReq {
    days: i32,
}

async fn api_activate_premium(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<ActivatePremiumReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let profile = engine
        .repo
        .activate_premium(serial, body.days)
        .await
        .map_err(|e| match e {
            DbError::NotFound(_) => (StatusCode::NOT_FOUND, e.to_string()),
            DbError::InvalidInput(_) => (StatusCode::BAD_REQUEST, e.to_string()),
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    engine.events.push_audit(
        "BILLING_ACTIVATE_PREMIUM",
        None,
        None,
        format!("Activated {} days premium for serial {serial}", body.days),
    );
    Ok(Json(profile))
}

fn extract_client_ipv4(
    engine: &AuthEngine,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: &HeaderMap,
) -> Ipv4Addr {
    let peer = connect
        .map(|c| match c.0.ip() {
            IpAddr::V4(v4) => v4,
            IpAddr::V6(v6) => v6.to_ipv4_mapped().unwrap_or(Ipv4Addr::LOCALHOST),
        })
        .unwrap_or(Ipv4Addr::LOCALHOST);

    let trusted_nets = engine.config.read().parsed_trusted_proxy_cidrs();
    let is_trusted = |ip: Ipv4Addr| trusted_nets.iter().any(|net| net.contains(&IpAddr::V4(ip)));

    if !is_trusted(peer) {
        return peer;
    }
    // Walk X-Forwarded-For from the right: each trusted proxy appends the address it
    // saw, so the first untrusted entry from the right is the real client. Anything
    // further left was supplied by that client and proves nothing.
    let hops: Vec<Ipv4Addr> = headers
        .get_all("x-forwarded-for")
        .iter()
        .filter_map(|v| v.to_str().ok())
        .flat_map(|v| v.split(','))
        .filter_map(|s| s.trim().parse::<Ipv4Addr>().ok())
        .collect();
    hops.iter()
        .rev()
        .copied()
        .find(|ip| !is_trusted(*ip))
        .or_else(|| hops.first().copied())
        .unwrap_or(peer)
}

fn extract_bearer_token(headers: &HeaderMap) -> Option<&str> {
    headers
        .get(header::AUTHORIZATION)
        .and_then(|v| v.to_str().ok())
        .and_then(|s| s.strip_prefix("Bearer "))
        .map(str::trim)
        .filter(|s| !s.is_empty())
}

fn http_auth_err_response(e: HttpAuthError) -> Response {
    let status = StatusCode::from_u16(e.status).unwrap_or(StatusCode::INTERNAL_SERVER_ERROR);
    (
        status,
        Json(serde_json::json!({
            "code": e.code,
            "message": e.message,
        })),
    )
        .into_response()
}

#[derive(Deserialize)]
struct ClientLoginReq {
    account_id: String,
    password: String,
    #[serde(default)]
    totp_code: Option<String>,
}

async fn api_client_login(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ClientLoginReq>,
) -> Response {
    let ip = extract_client_ipv4(&engine, connect, &headers);
    match engine
        .http_client_login(&body.account_id, &body.password, body.totp_code.as_deref(), ip)
        .await
    {
        Ok(res) => Json(res).into_response(),
        Err(e) => http_auth_err_response(e),
    }
}

#[derive(Deserialize)]
struct ClientRegisterReq {
    account_id: String,
    password: String,
    #[serde(default)]
    email: Option<String>,
    #[serde(default)]
    birth_date: Option<String>,
}

async fn api_client_register(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ClientRegisterReq>,
) -> Response {
    let ip = extract_client_ipv4(&engine, connect, &headers);
    if !engine.firewall.is_ip_allowed(ip) {
        return (
            StatusCode::FORBIDDEN,
            Json(serde_json::json!({ "code": "account.blocked", "message": "IP is temporarily blocked" })),
        )
            .into_response();
    }
    if !engine.config.read().security.allow_public_registration {
        return (
            StatusCode::FORBIDDEN,
            Json(serde_json::json!({ "code": "account.registration_disabled", "message": "Public registration is disabled" })),
        )
            .into_response();
    }
    // Registrations have their own hourly allowance per IP; they no longer share
    // (or reset) the failed-login counter.
    if !engine.firewall.try_register(ip) {
        return json_error(
            StatusCode::TOO_MANY_REQUESTS,
            "account.rate_limited",
            "Too many registrations from this address; try again later",
        );
    }
    let email_opt = body
        .email
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty());
    if email_opt.is_some_and(|e| !e.contains('@') || e.len() > 120) {
        return json_error(StatusCode::BAD_REQUEST, "email.invalid", "Invalid email address");
    }

    match engine
        .repo
        .create_player_account_v2(
            body.account_id.trim(),
            &body.password,
            email_opt,
            body.birth_date.as_deref(),
            true,
            ip,
        )
        .await
    {
        Ok(serial) => {
            if let Some(email) = email_opt {
                let otp = auth_crypto::totp::generate_otp_6digit();
                let hash = auth_crypto::totp::sha256_hex(&otp);
                if engine
                    .repo
                    .create_account_token(serial, "EMAIL_VERIFY", &hash, Some(email), 15, ip)
                    .await
                    .is_ok()
                {
                    let smtp_cfg = engine.config.read().smtp.clone();
                    engine
                        .mailer
                        .send_code_email(
                            &smtp_cfg,
                            email,
                            Some(body.account_id.trim()),
                            "EMAIL_VERIFY",
                            "Synaptix RF Online - Verify Your Email",
                            Some(&otp),
                            &format!(
                                "Welcome to Synaptix RF Online!\nYour email verification code is: {otp}\nValid for 15 minutes."
                            ),
                        )
                        .await;
                }
            }
            engine.events.push_audit(
                "CLIENT_REGISTER",
                Some(body.account_id.trim()),
                Some(ip.to_string()),
                format!("Public registration created '{}' (serial={serial})", body.account_id.trim()),
            );
            (
                StatusCode::CREATED,
                Json(serde_json::json!({
                    "serial": serial,
                    "account_id": body.account_id.trim(),
                })),
            )
                .into_response()
        }
        Err(DbError::AlreadyExists(_)) => (
            StatusCode::CONFLICT,
            Json(serde_json::json!({ "code": "account.exists", "message": "Account ID already exists" })),
        )
            .into_response(),
        Err(DbError::InvalidInput(msg)) => (
            StatusCode::BAD_REQUEST,
            Json(serde_json::json!({ "code": "account.invalid_format", "message": msg })),
        )
            .into_response(),
        Err(e) => internal_error_response(&e),
    }
}

#[derive(Deserialize)]
struct ClientChangePasswordReq {
    account_id: String,
    old_password: String,
    new_password: String,
    #[serde(default)]
    totp_code: Option<String>,
}

async fn api_client_change_password(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ClientChangePasswordReq>,
) -> Response {
    let ip = extract_client_ipv4(&engine, connect, &headers);
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.old_password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::BAD_REQUEST,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    match engine
        .repo
        .change_password(acc.account_serial, &body.new_password)
        .await
    {
        Ok(()) => {
            engine.invalidate_http_sessions(acc.account_serial);
            engine.events.push_audit(
                "CLIENT_CHANGE_PASSWORD",
                Some(&acc.account_id),
                Some(ip.to_string()),
                format!(
                    "Self-service password changed for '{}' (serial={})",
                    acc.account_id, acc.account_serial
                ),
            );
            Json(serde_json::json!({ "ok": true, "serial": acc.account_serial })).into_response()
        }
        Err(e) => e.into_http_err(),
    }
}

#[derive(Deserialize)]
struct ClientResetPinReq {
    account_id: String,
    password: String,
    #[serde(default)]
    totp_code: Option<String>,
}

async fn api_client_reset_pin(
    State(engine): State<Arc<AuthEngine>>,
    connect: Option<ConnectInfo<SocketAddr>>,
    headers: HeaderMap,
    Json(body): Json<ClientResetPinReq>,
) -> Response {
    let ip = extract_client_ipv4(&engine, connect, &headers);
    let acc = match authorize_account(
        &engine,
        &body.account_id,
        &body.password,
        body.totp_code.as_deref(),
        ip,
        StatusCode::BAD_REQUEST,
    )
    .await
    {
        Ok(a) => a,
        Err(resp) => return resp,
    };
    match engine.repo.reset_uilock(acc.account_serial).await {
        Ok(()) => {
            engine.events.push_audit(
                "CLIENT_RESET_PIN",
                Some(&acc.account_id),
                Some(ip.to_string()),
                format!(
                    "Self-service Fireguard PIN reset for '{}' (serial={})",
                    acc.account_id, acc.account_serial
                ),
            );
            Json(serde_json::json!({ "ok": true, "serial": acc.account_serial })).into_response()
        }
        Err(e) => e.into_http_err(),
    }
}

async fn api_client_profile(
    State(engine): State<Arc<AuthEngine>>,
    headers: HeaderMap,
) -> Response {
    let Some(tok) = extract_bearer_token(&headers) else {
        return (
            StatusCode::UNAUTHORIZED,
            Json(serde_json::json!({ "code": "login.required", "message": "Missing session token" })),
        )
            .into_response();
    };
    let (serial, account_id) = match engine.http_session_account(tok) {
        Ok(v) => v,
        Err(e) => return http_auth_err_response(e),
    };
    match engine.repo.get_billing_profile(serial).await {
        Ok(profile) => {
            // Exact account-ID lookup, and only this session's own row is ever returned.
            let resolved = engine
                .repo
                .find_account_by_id(&account_id)
                .await
                .ok()
                .flatten()
                .filter(|r| r.serial == serial);
            Json(serde_json::json!({
                "account_serial": serial,
                "account_id": account_id,
                "email": resolved.as_ref().and_then(|r| r.email.clone()),
                "email_verified": resolved.as_ref().is_some_and(|r| r.email_verified),
                "birth_date": resolved.as_ref().and_then(|r| r.birth_date.clone()),
                "totp_enabled": resolved.as_ref().is_some_and(|r| r.totp_enabled),
                "billing_type": profile.billing_type,
                "cash_balance": profile.cash_balance,
                "premium_end_at": profile.premium_end_at,
                "votes": profile.votes,
            }))
            .into_response()
        }
        Err(e) => internal_error_response(&e),
    }
}

async fn api_client_worlds(
    State(engine): State<Arc<AuthEngine>>,
    headers: HeaderMap,
) -> Response {
    let Some(tok) = extract_bearer_token(&headers) else {
        return (
            StatusCode::UNAUTHORIZED,
            Json(serde_json::json!({ "code": "login.required", "message": "Missing session token" })),
        )
            .into_response();
    };
    match engine.http_client_worlds(tok) {
        Ok(w) => Json(w).into_response(),
        Err(e) => http_auth_err_response(e),
    }
}

#[derive(Deserialize)]
struct ClientSelectWorldReq {
    world_code: u8,
}

async fn api_client_select_world(
    State(engine): State<Arc<AuthEngine>>,
    headers: HeaderMap,
    Json(body): Json<ClientSelectWorldReq>,
) -> Response {
    let Some(tok) = extract_bearer_token(&headers) else {
        return (
            StatusCode::UNAUTHORIZED,
            Json(serde_json::json!({ "code": "login.required", "message": "Missing session token" })),
        )
            .into_response();
    };
    match engine.http_client_select_world(tok, body.world_code).await {
        Ok(res) => Json(res).into_response(),
        Err(e) => http_auth_err_response(e),
    }
}

async fn api_client_logout(
    State(engine): State<Arc<AuthEngine>>,
    headers: HeaderMap,
) -> impl IntoResponse {
    if let Some(tok) = extract_bearer_token(&headers) {
        engine.http_client_logout(tok).await;
    }
    Json(serde_json::json!({ "ok": true }))
}

#[derive(Deserialize)]
struct CreateStaffReq {
    account_id: String,
    password: String,
    #[serde(default = "default_grade")]
    grade: u8,
    #[serde(default)]
    sub_grade: u8,
    #[serde(default = "default_depart")]
    depart: String,
    #[serde(default = "default_real_name")]
    real_name: String,
}

fn default_grade() -> u8 {
    4
}
fn default_depart() -> String {
    "GM".into()
}
fn default_real_name() -> String {
    "Staff".into()
}

async fn api_create_staff(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CreateStaffReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let serial = engine
        .repo
        .create_staff_account(
            &body.account_id,
            &body.password,
            body.grade,
            body.sub_grade,
            &body.depart,
            &body.real_name,
        )
        .await
        .map_err(|e| (StatusCode::BAD_REQUEST, e.to_string()))?;
    engine.events.push_audit(
        "ACCOUNT_CREATE_STAFF",
        Some(&body.account_id),
        None,
        format!("Created staff account '{}' (serial={serial}, grade={})", body.account_id, body.grade),
    );
    Ok(Json(serde_json::json!({ "serial": serial })))
}

async fn api_list_bans(
    State(engine): State<Arc<AuthEngine>>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let bans = engine
        .repo
        .list_bans()
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(bans))
}

#[derive(Deserialize)]
struct BanReq {
    account_serial: u32,
    period_hours: i32,
    #[serde(default)]
    kind: u8,
    reason: String,
    #[serde(default = "default_writer")]
    writer: String,
    #[serde(default = "default_true")]
    kick_if_online: bool,
}

fn default_writer() -> String {
    "AuthPanel".into()
}

#[derive(Deserialize)]
struct AccountBanReq {
    period_hours: i32,
    #[serde(default)]
    kind: u8,
    #[serde(default)]
    reason: String,
    #[serde(default = "default_writer")]
    writer: String,
}

async fn api_ban_account_by_serial(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
    Json(body): Json<AccountBanReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    engine
        .repo
        .ban_account(serial, body.period_hours, body.kind, &body.reason, &body.writer)
        .await
        .map_err(|e| (StatusCode::BAD_REQUEST, e.to_string()))?;
    let kicked = if body.kind != 1 {
        engine.force_kick_serial(serial).await
    } else {
        false
    };
    engine.events.push_audit(
        "ACCOUNT_BANNED",
        None,
        None,
        format!(
            "Banned serial {serial} (kind={}, period={}h, kicked={kicked}, reason={})",
            body.kind, body.period_hours, body.reason
        ),
    );
    Ok(Json(serde_json::json!({ "ok": true, "kicked": kicked })))
}

async fn api_add_ban(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<BanReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    engine
        .repo
        .ban_account(
            body.account_serial,
            body.period_hours,
            body.kind,
            &body.reason,
            &body.writer,
        )
        .await
        .map_err(|e| (StatusCode::BAD_REQUEST, e.to_string()))?;
    if body.kick_if_online && body.kind != 1 {
        engine.force_kick_serial(body.account_serial).await;
    }
    engine.events.push_audit(
        "ACCOUNT_BANNED",
        None,
        None,
        format!(
            "Banned serial {} (kind={}, period={}h, reason={})",
            body.account_serial, body.kind, body.period_hours, body.reason
        ),
    );
    Ok(Json(serde_json::json!({ "ok": true })))
}

async fn api_remove_ban(
    State(engine): State<Arc<AuthEngine>>,
    AxumPath(serial): AxumPath<u32>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    engine
        .repo
        .unban_account(serial)
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    engine.events.push_audit(
        "ACCOUNT_UNBAN",
        None,
        None,
        format!("Unbanned serial {serial}"),
    );
    Ok(Json(serde_json::json!({ "ok": true })))
}

async fn api_firewall_status(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    Json(engine.firewall_snapshot())
}

#[derive(Deserialize)]
struct IpReq {
    ip: String,
}

async fn api_ban_ip(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<IpReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let ip: Ipv4Addr = body
        .ip
        .trim()
        .parse()
        .map_err(|_| (StatusCode::BAD_REQUEST, "Invalid IPv4".into()))?;
    engine.firewall.ban_ip(ip);
    engine.events.push_audit("FIREWALL_BAN_IP", None, Some(ip.to_string()), format!("Blocked IP {ip}"));
    Ok(Json(engine.firewall_snapshot()))
}

async fn api_unban_ip(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<IpReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let ip: Ipv4Addr = body
        .ip
        .trim()
        .parse()
        .map_err(|_| (StatusCode::BAD_REQUEST, "Invalid IPv4".into()))?;
    engine.firewall.unban_ip(ip);
    engine.events.push_audit("FIREWALL_UNBAN_IP", None, Some(ip.to_string()), format!("Unblocked IP {ip}"));
    Ok(Json(engine.firewall_snapshot()))
}

#[derive(Deserialize)]
struct CidrReq {
    cidr: String,
}

fn parse_cidr_input(s: &str) -> Result<IpNet, (StatusCode, String)> {
    let t = s.trim();
    if let Ok(net) = t.parse::<IpNet>() {
        return Ok(net);
    }
    if let Ok(ip) = t.parse::<Ipv4Addr>() {
        return Ok(IpNet::from(std::net::IpAddr::V4(ip)));
    }
    Err((StatusCode::BAD_REQUEST, "Invalid IP or CIDR".into()))
}

async fn api_add_whitelist(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CidrReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let cidr = parse_cidr_input(&body.cidr)?;
    engine.firewall.add_whitelist_cidr(cidr);
    Ok(Json(engine.firewall_snapshot()))
}

async fn api_remove_whitelist(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CidrReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let cidr = parse_cidr_input(&body.cidr)?;
    engine.firewall.remove_whitelist_cidr(cidr);
    Ok(Json(engine.firewall_snapshot()))
}

async fn api_add_dev_cidr(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CidrReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let cidr = parse_cidr_input(&body.cidr)?;
    engine.firewall.add_dev_cidr(cidr);
    Ok(Json(engine.firewall_snapshot()))
}

async fn api_remove_dev_cidr(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<CidrReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let cidr = parse_cidr_input(&body.cidr)?;
    engine.firewall.remove_dev_cidr(cidr);
    Ok(Json(engine.firewall_snapshot()))
}

#[derive(Deserialize)]
struct UpsertDbBlockReq {
    ip_cidr: String,
    #[serde(default)]
    reason: String,
    #[serde(default)]
    expires_hours: Option<i32>,
}

#[derive(Deserialize)]
struct DeleteDbBlockReq {
    ip_cidr: Option<String>,
}

async fn api_list_db_blocks(
    State(engine): State<Arc<AuthEngine>>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .list_db_ip_blocks()
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

async fn api_upsert_db_block(
    State(engine): State<Arc<AuthEngine>>,
    Json(body): Json<UpsertDbBlockReq>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let cidr = parse_cidr_input(&body.ip_cidr)?;
    let record = engine
        .repo
        .upsert_db_ip_block(&cidr.to_string(), &body.reason, body.expires_hours)
        .await
        .map_err(|e| match e {
            DbError::InvalidInput(m) => (StatusCode::BAD_REQUEST, m),
            other => (StatusCode::INTERNAL_SERVER_ERROR, other.to_string()),
        })?;
    engine.events.push_audit(
        "FIREWALL_DB_BLOCK_UPSERT",
        None,
        Some(record.ip_cidr.clone()),
        format!("Persisted DB IP block {} ({})", record.ip_cidr, record.reason),
    );
    Ok(Json(record))
}

async fn api_delete_db_block(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<DeleteDbBlockReq>,
    body: Option<Json<DeleteDbBlockReq>>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let raw = body
        .and_then(|b| b.0.ip_cidr)
        .or(q.ip_cidr)
        .ok_or_else(|| (StatusCode::BAD_REQUEST, "ip_cidr is required".to_owned()))?;
    let cidr = parse_cidr_input(&raw)?;
    let removed = engine
        .repo
        .remove_db_ip_block(&cidr.to_string())
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    engine.events.push_audit(
        "FIREWALL_DB_BLOCK_REMOVE",
        None,
        Some(cidr.to_string()),
        format!("Removed DB IP block {cidr} (removed={removed})"),
    );
    Ok(Json(serde_json::json!({ "ok": true, "removed": removed })))
}

#[derive(Serialize)]
struct LauncherHubDto {
    config: LauncherRemoteConfig,
    public_key_hex: String,
    sig_hex: String,
}

async fn api_get_launcher_hub(State(engine): State<Arc<AuthEngine>>) -> impl IntoResponse {
    let hub = engine.launcher_hub.read();
    Json(LauncherHubDto {
        config: hub.config.clone(),
        public_key_hex: hub.public_key_hex.clone(),
        sig_hex: hub.sig_hex.clone(),
    })
}

async fn api_put_launcher_hub(
    State(engine): State<Arc<AuthEngine>>,
    Json(new_cfg): Json<LauncherRemoteConfig>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let path = engine.config.read().launcher_hub.remote_config_path.clone();
    let mut hub = engine.launcher_hub.write();
    hub.update_and_sign(new_cfg, Path::new(&path))
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    engine.events.push_audit(
        "LAUNCHER_HUB_SIGN",
        None,
        None,
        "Updated and Ed25519-signed remote.json",
    );
    Ok(Json(LauncherHubDto {
        config: hub.config.clone(),
        public_key_hex: hub.public_key_hex.clone(),
        sig_hex: hub.sig_hex.clone(),
    }))
}

async fn api_keygen_launcher_hub(
    State(engine): State<Arc<AuthEngine>>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let (cfg_path, key_path) = {
        let cfg = engine.config.read();
        (
            cfg.launcher_hub.remote_config_path.clone(),
            cfg.launcher_hub.ed25519_secret_key_path.clone(),
        )
    };
    let mut hub = engine.launcher_hub.write();
    let pk = hub
        .rotate_keypair(Path::new(&cfg_path), Path::new(&key_path))
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    engine.events.push_audit(
        "LAUNCHER_HUB_KEYGEN",
        None,
        None,
        format!("Rotated Launcher Hub Ed25519 keypair (pubkey={pk})"),
    );
    Ok(Json(LauncherHubDto {
        config: hub.config.clone(),
        public_key_hex: pk,
        sig_hex: hub.sig_hex.clone(),
    }))
}

#[derive(Deserialize)]
struct HistoryQuery {
    q: Option<String>,
    limit: Option<usize>,
}

async fn api_resolve_account(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<AccountSearchQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let target = q.q.as_deref().unwrap_or("").trim();
    if target.is_empty() {
        return Err((StatusCode::BAD_REQUEST, "Query parameter 'q' is required".into()));
    }
    let found = engine
        .repo
        .resolve_account(target)
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    match found {
        Some(acc) => Ok(Json(acc)),
        None => Err((StatusCode::NOT_FOUND, format!("Account '{target}' not found"))),
    }
}

async fn api_history_sessions(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<HistoryQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .list_session_logs(q.q.as_deref().unwrap_or(""), q.limit.unwrap_or(100))
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

async fn api_history_bans(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<HistoryQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .list_ban_history(q.q.as_deref().unwrap_or(""), q.limit.unwrap_or(100))
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

async fn api_history_push_closes(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<HistoryQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .list_push_close_logs(q.limit.unwrap_or(100))
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

async fn api_history_population(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<HistoryQuery>,
) -> Result<impl IntoResponse, (StatusCode, String)> {
    let rows = engine
        .repo
        .list_population_logs(q.limit.unwrap_or(100))
        .await
        .map_err(|e| (StatusCode::INTERNAL_SERVER_ERROR, e.to_string()))?;
    Ok(Json(rows))
}

#[derive(Deserialize)]
struct LogsQuery {
    limit: Option<usize>,
}

async fn api_recent_logs(
    State(engine): State<Arc<AuthEngine>>,
    Query(q): Query<LogsQuery>,
) -> impl IntoResponse {
    Json(engine.recent_logs(q.limit.unwrap_or(200).min(1000)))
}

async fn ws_live(
    State(engine): State<Arc<AuthEngine>>,
    ws: WebSocketUpgrade,
) -> impl IntoResponse {
    ws.on_upgrade(move |socket| handle_ws_live(engine, socket))
}

async fn handle_ws_live(engine: Arc<AuthEngine>, mut socket: WebSocket) {
    let mut rx = engine.events.subscribe();
    let mut ticker = tokio::time::interval(Duration::from_secs(1));

    loop {
        tokio::select! {
            _ = ticker.tick() => {
                let payload = serde_json::json!({
                    "type": "Snapshot",
                    "data": {
                        "overview": engine.overview().await,
                        "worlds": engine.world_snapshots(),
                        "sessions": engine.session_snapshots(),
                        "firewall": engine.firewall_snapshot(),
                    }
                });
                if let Ok(txt) = serde_json::to_string(&payload) {
                    if socket.send(Message::Text(txt)).await.is_err() {
                        break;
                    }
                }
            }
            ev = rx.recv() => {
                match ev {
                    Ok(LivePushEvent::Log(l)) => {
                        if let Ok(txt) = serde_json::to_string(&serde_json::json!({ "type": "Log", "data": l })) {
                            if socket.send(Message::Text(txt)).await.is_err() {
                                break;
                            }
                        }
                    }
                    Ok(LivePushEvent::Audit(a)) => {
                        if let Ok(txt) = serde_json::to_string(&serde_json::json!({ "type": "Audit", "data": a })) {
                            if socket.send(Message::Text(txt)).await.is_err() {
                                break;
                            }
                        }
                    }
                    Ok(LivePushEvent::StateChanged { .. }) => {}
                    Err(tokio::sync::broadcast::error::RecvError::Lagged(_)) => {}
                    Err(tokio::sync::broadcast::error::RecvError::Closed) => break,
                }
            }
            msg = socket.recv() => {
                match msg {
                    Some(Ok(Message::Close(_))) | None => break,
                    _ => {}
                }
            }
        }
    }
}
