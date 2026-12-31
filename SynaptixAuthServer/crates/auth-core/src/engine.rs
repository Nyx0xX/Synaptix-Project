//! Unified zero-hop session & world state manager (`AuthEngine`).

use std::collections::HashMap;
use std::net::{IpAddr, Ipv4Addr, SocketAddrV4};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use auth_config::stores::SignedLauncherHub;
use auth_config::worlds::{append_world_toml, validate_worlds, WorldRegistryError};
use auth_config::{AuthServerConfig, WorldEntryConfig};
use auth_crypto::account_key::AccountKeyMaterial;
use auth_crypto::code_key::{calc_code_key, generate_master_key};
use auth_crypto::ecies::ecies_encrypt;
use auth_db::repo::AuthenticatedAccount;
use auth_db::{AuthOutcome, AuthRepository, DbHealth};
use auth_proto::frame::RfFrame;
use auth_proto::login_wire::{
    encode_login_result, encode_manage_auth_info, encode_manage_auth_result,
    encode_push_close_result, encode_select_world_result, encode_server_notify,
    login_ret, LoginResultPayload, WorldListItem,
};
use auth_proto::zone_wire::{
    encode_chat_lock_command, encode_force_close_command, encode_trans_account_inform,
    encode_world_exit_inform, encode_world_msg_inform, encode_world_service_inform,
    TransAccountInform,
};
use auth_proto::{ClId, GlbId, WinSystemTime};
use parking_lot::{Mutex, RwLock};
use rand::RngCore;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use tokio::sync::{mpsc, oneshot, Notify};
use zeroize::Zeroizing;

use crate::events::{EventBus, LogEntry};
use crate::firewall::{FirewallSnapshot, TrafficGuard};
use crate::license::{AuthLicenseState, LicenseSnapshot};

#[derive(Debug, Clone)]
pub struct HttpClientSession {
    pub token: String,
    pub account_serial: u32,
    pub account_id: String,
    pub client_ip: IpAddr,
    pub created_at: Instant,
    pub last_used: Instant,
    pub handed_off: bool,
}

fn wire_ipv4_octets(ip: IpAddr) -> [u8; 4] {
    match crate::firewall::ip_to_ipv4_strict(ip) {
        Some(v4) => v4.octets(),
        None => [0, 0, 0, 0],
    }
}

/// Masks a SHA-256 client HWID hash so raw identifiers never appear in logs or UI.
pub fn mask_client_hwid(hash: &str) -> String {
    let tail = hash.get(hash.len().saturating_sub(6)..).unwrap_or(hash);
    format!("************{tail}")
}

/// Validates and lowercases an optional 64-character hex client HWID hash.
/// Empty or missing values map to `Ok(None)`; malformed non-empty values map to `Err(())`.
fn normalize_client_hwid_hash(raw: Option<&str>) -> Result<Option<String>, ()> {
    let Some(val) = raw.map(str::trim).filter(|s| !s.is_empty()) else {
        return Ok(None);
    };
    if val.len() == 64 && val.bytes().all(|b| b.is_ascii_hexdigit()) {
        Ok(Some(val.to_ascii_lowercase()))
    } else {
        Err(())
    }
}

/// Counts active sessions across all phases bound to `hwid_hash`, excluding `exclude_serial`.
fn count_active_windows_for_hwid(
    sessions: &HashMap<u32, AccountSession>,
    hwid_hash: &str,
    exclude_serial: u32,
) -> usize {
    sessions
        .values()
        .filter(|s| {
            s.account_serial != exclude_serial && s.client_hwid_hash.as_deref() == Some(hwid_hash)
        })
        .count()
}

/// Why a credential check was refused. `Invalid` deliberately covers both an
/// unknown account and a wrong password.
#[derive(Debug, Clone)]
pub enum CredentialError {
    IpBlocked,
    Throttled,
    Invalid,
    DevIpDenied,
    Blocked(String),
    Database,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SecondFactorError {
    Required,
    Invalid,
    Reused,
}

/// Idle time after which a Lobby session and its HTTP token are dropped.
pub const LOBBY_IDLE_SECS: u64 = 600;

/// Maps a second-factor failure to the client-facing error (shared by every HTTP route).
pub fn second_factor_http_error(e: SecondFactorError) -> HttpAuthError {
    let (code, message) = match e {
        SecondFactorError::Required => ("login.2fa_required", "2FA code required"),
        SecondFactorError::Invalid => ("login.invalid_2fa", "Invalid 2FA or backup code"),
        SecondFactorError::Reused => (
            "login.2fa_reused",
            "This 2FA code was already used; wait for the next code",
        ),
    };
    HttpAuthError {
        status: 401,
        code: code.into(),
        message: message.into(),
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HttpLoginResult {
    pub session_token: String,
    pub account_id: String,
    pub account_serial: u32,
    pub is_staff: bool,
    pub billing_type: i16,
    pub cash_balance: i64,
    pub worlds: Vec<WorldSnapshot>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HttpSelectWorldResult {
    pub gate_ip: String,
    pub gate_port: u16,
    pub master_keys: [u32; 4],
    pub account_serial: u32,
}

#[derive(Debug, Clone)]
pub struct HttpAuthError {
    pub status: u16,
    pub code: String,
    pub message: String,
}

#[derive(Debug, Clone)]
pub enum SessionPhase {
    Lobby {
        login_conn_id: u64,
    },
    HandoverToWorld {
        world_code: u8,
        login_conn_id: Option<u64>,
        master_key: [u32; 4],
        selected_at: Instant,
        zone_acked: bool,
    },
    InWorld {
        world_code: u8,
        zone_clid: ClId,
        entered_at: Instant,
        char_name: Option<String>,
        avator_serial: u32,
        level: u8,
    },
    ClosingForPush {
        world_code: Option<u8>,
        started_at: Instant,
        pusher_ip: IpAddr,
        waiter: Option<Arc<Mutex<Option<oneshot::Sender<u8>>>>>,
    },
}

#[derive(Debug, Clone)]
pub struct AccountSession {
    pub gid_global: GlbId,
    pub account_id: String,
    pub account_serial: u32,
    pub client_ip: IpAddr,
    pub client_hwid_hash: Option<String>,
    pub user_code: u8,
    pub user_dgr: u8,
    pub sub_dgr: u8,
    pub chat_lock: bool,
    pub billing_type: i16,
    pub remain_time: i32,
    pub is_adult: bool,
    pub login_time_str: String,
    pub password_plain: Zeroizing<String>,
    pub uilock: u8,
    pub uilock_pw: Zeroizing<String>,
    pub uilock_failcnt: u8,
    pub uilock_hint_index: u8,
    pub uilock_hint_answer: Zeroizing<String>,
    pub uilock_find_pass_fail_cnt: u8,
    pub connected_at: Instant,
    pub last_activity: Instant,
    pub phase: SessionPhase,
}

#[derive(Debug, Clone)]
pub struct WorldSlot {
    pub code: u8,
    pub name: String,
    pub db_ip: String,
    pub db_name: String,
    pub world_type: u8,
    pub configured_max_users: u32,
    pub max_users: u32,
    pub open: bool,
    pub service: bool,
    pub run_mode: u8,
    pub configured_gate: Option<SocketAddrV4>,
    pub gate: Option<SocketAddrV4>,
    pub bellato_users: u32,
    pub cora_users: u32,
    pub accretia_users: u32,
    pub last_ping: Option<Instant>,
    pub conn_id: Option<u64>,
    pub closer: Option<Arc<Notify>>,
    pub tx: Option<mpsc::Sender<RfFrame>>,
}

impl WorldSlot {
    pub fn from_config_with_cap(world: &WorldEntryConfig, license_cap: u32) -> Self {
        let configured_max_users = crate::zone_listener::clamp_zone_max_users(world.max_users);
        let max_users =
            crate::zone_listener::clamp_zone_max_users_with_cap(configured_max_users, license_cap);
        Self {
            code: world.code,
            name: world.name.clone(),
            db_ip: world.db_ip.clone(),
            db_name: world.db_name.clone(),
            world_type: world.world_type,
            configured_max_users,
            max_users,
            open: false,
            service: false,
            run_mode: 0,
            configured_gate: world.gate,
            gate: None,
            bellato_users: 0,
            cora_users: 0,
            accretia_users: 0,
            last_ping: None,
            conn_id: None,
            closer: None,
            tx: None,
        }
    }
}

impl From<&WorldEntryConfig> for WorldSlot {
    fn from(world: &WorldEntryConfig) -> Self {
        Self::from_config_with_cap(world, auth_config::MAX_WORLD_USERS)
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WorldSnapshot {
    pub code: u8,
    pub name: String,
    pub db_ip: String,
    pub db_name: String,
    pub world_type: u8,
    pub open: bool,
    pub service: bool,
    pub gate_ip: String,
    pub gate_port: u16,
    pub online_users: u32,
    pub max_users: u32,
    pub bellato: u32,
    pub cora: u32,
    pub accretia: u32,
    pub last_ping_ms_ago: Option<u64>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SessionSnapshot {
    pub gid_index: u32,
    pub gid_serial: u32,
    pub account_id: String,
    pub account_serial: u32,
    pub phase: String,
    pub world_code: Option<u8>,
    pub char_name: Option<String>,
    pub level: u8,
    pub client_ip: String,
    pub masked_hwid: Option<String>,
    pub user_dgr: u8,
    pub billing_type: i16,
    pub chat_lock: bool,
    pub connected_secs: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RaceCounts {
    pub bellato: u32,
    pub cora: u32,
    pub accretia: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct EngineOverview {
    pub uptime_secs: u64,
    pub external_login_open: bool,
    pub maintenance_mode: bool,
    pub total_sessions: usize,
    pub lobby_sessions: usize,
    pub handover_sessions: usize,
    pub in_world_sessions: usize,
    pub connected_worlds: usize,
    pub total_worlds: usize,
    pub race_counts: RaceCounts,
    pub db_health: DbHealth,
    pub firewall_rejected_accepts: u64,
    pub firewall_malformed_drops: u64,
    pub firewall_dev_blocks: u64,
    pub login_attempts_total: u64,
}

pub struct AuthEngine {
    pub config: RwLock<AuthServerConfig>,
    config_path: Option<PathBuf>,
    pub repo: Arc<dyn AuthRepository>,
    pub firewall: Arc<TrafficGuard>,
    pub key_material: AccountKeyMaterial,
    pub launcher_hub: RwLock<SignedLauncherHub>,
    pub events: Arc<EventBus>,
    pub mailer: Arc<crate::mailer::Mailer>,
    pub license: Arc<AuthLicenseState>,

    pub started_at: Instant,
    pub external_login_open: AtomicBool,
    pub maintenance_mode: AtomicBool,
    pub login_attempts_total: AtomicU64,

    next_conn_id: AtomicU64,
    next_gid_index: AtomicU32,
    next_gid_serial: AtomicU32,

    pub sessions_by_serial: RwLock<HashMap<u32, AccountSession>>,
    pub http_sessions: RwLock<HashMap<String, HttpClientSession>>,
    pub login_senders: RwLock<HashMap<u64, mpsc::Sender<RfFrame>>>,
    login_closers: RwLock<HashMap<u64, Arc<Notify>>>,
    pub worlds: RwLock<Vec<WorldSlot>>,
    pending_trans: Mutex<HashMap<u32, oneshot::Sender<u8>>>,
    totp_key: [u8; 32],
    db_health_cache: Mutex<Option<(Instant, DbHealth)>>,
}

impl AuthEngine {
    pub fn new(cfg: AuthServerConfig, repo: Arc<dyn AuthRepository>) -> Arc<Self> {
        Self::with_config_path_and_license(cfg, repo, None, AuthLicenseState::dev_allowed())
    }

    pub fn with_config_path(
        cfg: AuthServerConfig,
        repo: Arc<dyn AuthRepository>,
        config_path: Option<PathBuf>,
    ) -> Arc<Self> {
        Self::with_config_path_and_license(cfg, repo, config_path, AuthLicenseState::dev_allowed())
    }

    pub fn with_config_path_and_license(
        mut cfg: AuthServerConfig,
        repo: Arc<dyn AuthRepository>,
        config_path: Option<PathBuf>,
        license_state: AuthLicenseState,
    ) -> Arc<Self> {
        cfg.ensure_api_token();
        cfg.ensure_totp_key();
        let totp_key = cfg
            .resolve_totp_key()
            .unwrap_or_else(|e| panic!("Cannot start: invalid TOTP encryption key: {e}"));
        let firewall = TrafficGuard::new(&cfg.security, &[]);
        let key_material = if cfg.server.account_key_path.trim().is_empty() {
            AccountKeyMaterial::embedded_fallback()
        } else {
            AccountKeyMaterial::from_file(Path::new(&cfg.server.account_key_path)).unwrap_or_else(
                |e| {
                    tracing::warn!(
                        "Could not load {}: {e}; using verified embedded secp256k1 key material",
                        cfg.server.account_key_path
                    );
                    AccountKeyMaterial::embedded_fallback()
                },
            )
        };

        let launcher_hub = SignedLauncherHub::load_or_init(
            Path::new(&cfg.launcher_hub.remote_config_path),
            Path::new(&cfg.launcher_hub.ed25519_secret_key_path),
        )
        .unwrap_or_else(|e| panic!("Cannot start: Launcher Hub failed to initialize: {e}"));
        for w in &launcher_hub.load_warnings {
            tracing::error!("{w}");
        }

        let initial_snap = license_state.snapshot();
        let initial_cap = if initial_snap.allowed {
            initial_snap
                .effective_max_users
                .clamp(1, auth_config::MAX_WORLD_USERS)
        } else {
            1
        };

        let worlds: Vec<WorldSlot> = cfg
            .worlds
            .iter()
            .map(|w| WorldSlot::from_config_with_cap(w, initial_cap))
            .collect();

        let events = Arc::new(EventBus::new(
            &cfg.security.audit_log_path,
            1000,
            cfg.security.audit_log_max_bytes,
        ));
        let ext_open = cfg.server.external_login_open;
        let maint = cfg.server.maintenance_mode;

        let engine = Arc::new(Self {
            config: RwLock::new(cfg),
            config_path,
            repo,
            firewall,
            key_material,
            launcher_hub: RwLock::new(launcher_hub),
            events,
            mailer: Arc::new(crate::mailer::Mailer::new()),
            license: Arc::new(license_state),
            started_at: Instant::now(),
            external_login_open: AtomicBool::new(ext_open),
            maintenance_mode: AtomicBool::new(maint),
            login_attempts_total: AtomicU64::new(0),
            next_conn_id: AtomicU64::new(1),
            next_gid_index: AtomicU32::new(1),
            next_gid_serial: AtomicU32::new(1),
            sessions_by_serial: RwLock::new(HashMap::new()),
            http_sessions: RwLock::new(HashMap::new()),
            login_senders: RwLock::new(HashMap::new()),
            login_closers: RwLock::new(HashMap::new()),
            worlds: RwLock::new(worlds),
            pending_trans: Mutex::new(HashMap::new()),
            totp_key,
            db_health_cache: Mutex::new(None),
        });
        engine
            .events
            .push_log("INFO", "ENGINE", "Synaptix-AuthServer core initialized");
        engine
    }

    /// Returns the current runtime license snapshot.
    pub fn license_snapshot(&self) -> LicenseSnapshot {
        self.license.snapshot()
    }

    /// Returns the active world `max_users` upper bound (`1..=min(2532, license.max_users)`).
    pub fn world_max_users_cap(&self) -> u32 {
        let snap = self.license.snapshot();
        if snap.allowed {
            snap.effective_max_users
                .clamp(1, auth_config::MAX_WORLD_USERS)
        } else {
            1
        }
    }

    /// Applies an updated [`LicenseSnapshot`] (e.g. from the 6-hour background refresh),
    /// re-clamps all world `max_users` caps, and logs/audits any state transition using ONLY `masked_hwid`.
    pub fn apply_license_snapshot(&self, next: LicenseSnapshot) {
        let prev = self.license.update(next.clone());
        let cap = if next.allowed {
            next.effective_max_users
                .clamp(1, auth_config::MAX_WORLD_USERS)
        } else {
            1
        };

        {
            let mut worlds = self.worlds.write();
            for w in worlds.iter_mut() {
                w.max_users =
                    crate::zone_listener::clamp_zone_max_users_with_cap(w.configured_max_users, cap);
            }
        }

        if prev.allowed != next.allowed || prev.outcome != next.outcome {
            if next.allowed {
                tracing::info!(
                    prev_outcome = %prev.outcome,
                    outcome = %next.outcome,
                    effective_max_users = next.effective_max_users,
                    grace_cached = next.grace_cached,
                    masked_hwid = %next.masked_hwid,
                    "License status transitioned to allowed"
                );
            } else {
                tracing::error!(
                    prev_outcome = %prev.outcome,
                    outcome = %next.outcome,
                    masked_hwid = %next.masked_hwid,
                    "License status transitioned to BLOCKED — rejecting new client logins: {}",
                    next.message
                );
            }
            self.events.push_audit(
                "LICENSE_STATUS_CHANGE",
                None,
                None,
                format!(
                    "License transitioned {} -> {} (allowed={}, max_users={}, hwid={}): {}",
                    prev.outcome,
                    next.outcome,
                    next.allowed,
                    next.effective_max_users,
                    next.masked_hwid,
                    next.message
                ),
            );
        } else if next.allowed && next.expiry_warning {
            tracing::warn!(
                days_remaining = ?next.days_remaining,
                expires_at = next.expires_at,
                masked_hwid = %next.masked_hwid,
                "License expires soon; renewal recommended"
            );
        } else if prev.effective_max_users != next.effective_max_users {
            tracing::info!(
                prev_max_users = prev.effective_max_users,
                effective_max_users = next.effective_max_users,
                masked_hwid = %next.masked_hwid,
                "License effective_max_users updated; world capacities re-clamped"
            );
        }

        self.events.notify_state_changed("license_refresh");
    }

    pub fn next_login_conn_id(&self) -> u64 {
        self.next_conn_id.fetch_add(1, Ordering::Relaxed)
    }

    pub fn register_login_sender(&self, conn_id: u64, tx: mpsc::Sender<RfFrame>) {
        self.login_senders.write().insert(conn_id, tx);
    }

    pub fn try_send_login(&self, conn_id: u64, frame: RfFrame) -> bool {
        let tx = self.login_senders.read().get(&conn_id).cloned();
        let Some(tx) = tx else {
            return false;
        };
        match tx.try_send(frame) {
            Ok(()) => true,
            Err(_) => {
                tracing::warn!("Disconnecting slow/closed login connection {conn_id}");
                self.login_senders.write().remove(&conn_id);
                self.close_login_conn(conn_id);
                false
            }
        }
    }

    pub fn try_send_world(&self, world_code: u8, frame: RfFrame) -> bool {
        let (tx, closer) = {
            let worlds = self.worlds.read();
            match worlds.iter().find(|w| w.code == world_code) {
                Some(w) => (w.tx.clone(), w.closer.clone()),
                None => (None, None),
            }
        };
        let Some(tx) = tx else {
            return false;
        };
        match tx.try_send(frame) {
            Ok(()) => true,
            Err(mpsc::error::TrySendError::Full(_)) => {
                tracing::warn!("Disconnecting slow ZoneServer for world {world_code}");
                if let Some(c) = closer {
                    c.notify_waiters();
                }
                false
            }
            Err(mpsc::error::TrySendError::Closed(_)) => false,
        }
    }

    pub fn unregister_login_sender(&self, conn_id: u64) {
        self.login_senders.write().remove(&conn_id);
        self.login_closers.write().remove(&conn_id);
    }

    /// Returns the handle a login connection waits on to learn it must close.
    pub fn register_login_closer(&self, conn_id: u64) -> Arc<Notify> {
        let n = Arc::new(Notify::new());
        self.login_closers.write().insert(conn_id, Arc::clone(&n));
        n
    }

    /// Asks the login connection `conn_id` to close its socket.
    pub fn close_login_conn(&self, conn_id: u64) {
        if let Some(n) = self.login_closers.read().get(&conn_id) {
            n.notify_one();
        }
    }

    /// Marks a session as active so the idle reaper leaves it alone.
    pub fn touch_session(&self, account_serial: u32) {
        if let Some(s) = self.sessions_by_serial.write().get_mut(&account_serial) {
            s.last_activity = Instant::now();
        }
    }

    /// Password check shared by every non-login flow that takes `account_id` +
    /// `password`: IP ban, Dev-IP guard for staff, per-account throttle, and
    /// failure accounting all happen here so no route can skip them.
    pub async fn verify_credentials(
        &self,
        account_id: &str,
        password: &str,
        client_ip: IpAddr,
    ) -> Result<AuthenticatedAccount, CredentialError> {
        if !self.firewall.is_ip_allowed(client_ip) {
            return Err(CredentialError::IpBlocked);
        }
        let account_id = account_id.trim();
        if account_id.is_empty() || account_id.len() > 12 || password.is_empty() || password.len() > 64 {
            self.note_auth_failure(account_id, client_ip);
            return Err(CredentialError::Invalid);
        }
        if account_id.starts_with('!') && !self.firewall.is_dev_ip_allowed(client_ip) {
            self.events.push_audit(
                "DEV_IP_GUARD_BLOCK",
                Some(account_id),
                Some(client_ip.to_string()),
                format!("Unauthorized IP {client_ip} attempted a credential check for staff account '{account_id}'"),
            );
            return Err(CredentialError::DevIpDenied);
        }
        if self.firewall.is_account_throttled(account_id) {
            return Err(CredentialError::Throttled);
        }
        match self.repo.authenticate(account_id, password, client_ip).await {
            Ok(AuthOutcome::Success(acc)) => {
                if acc.user_code == 1 && !self.firewall.is_dev_ip_allowed(client_ip) {
                    self.events.push_audit(
                        "DEV_IP_GUARD_BLOCK",
                        Some(&acc.account_id),
                        Some(client_ip.to_string()),
                        format!("Unauthorized IP {client_ip} passed the password check for staff account '{}'", acc.account_id),
                    );
                    return Err(CredentialError::DevIpDenied);
                }
                if !acc.totp_enabled {
                    self.firewall.on_account_success(&acc.account_id);
                }
                Ok(acc)
            }
            Ok(AuthOutcome::Unregistered) | Ok(AuthOutcome::WrongPassword) => {
                self.note_auth_failure(account_id, client_ip);
                Err(CredentialError::Invalid)
            }
            Ok(AuthOutcome::StaffExpired) => Err(CredentialError::Blocked("Staff account expired".into())),
            Ok(AuthOutcome::Banned { reason }) => Err(CredentialError::Blocked(reason)),
            Err(e) => {
                tracing::error!("Credential check DB error for '{account_id}': {e}");
                Err(CredentialError::Database)
            }
        }
    }

    /// Records a failed credential or second-factor check against both the IP and
    /// the account, and audits the temp ban when the IP limit trips.
    pub fn note_auth_failure(&self, account_id: &str, client_ip: IpAddr) {
        self.firewall.on_account_fail(account_id);
        if self.firewall.on_login_fail(client_ip) {
            self.events.push_audit(
                "BRUTE_FORCE_BAN",
                Some(account_id),
                Some(client_ip.to_string()),
                format!("Temp-banned {client_ip} after repeated failed credential checks"),
            );
        }
    }

    pub fn encrypt_totp_secret(
        &self,
        account_serial: u32,
        plaintext_b32: &str,
    ) -> Result<String, auth_crypto::CryptoError> {
        auth_crypto::totp::encrypt_totp_secret(&self.totp_key, account_serial, plaintext_b32)
    }

    pub fn decrypt_totp_secret(
        &self,
        account_serial: u32,
        stored: &str,
    ) -> Result<String, auth_crypto::CryptoError> {
        auth_crypto::totp::decrypt_totp_secret(&self.totp_key, account_serial, stored)
    }

    /// Second-factor check for an account that already passed `verify_credentials`.
    /// Accounts without 2FA pass. A TOTP code is accepted once; `allow_backup`
    /// additionally accepts (and consumes) a one-time backup code.
    pub async fn verify_second_factor(
        &self,
        acc: &AuthenticatedAccount,
        code: Option<&str>,
        client_ip: IpAddr,
        allow_backup: bool,
    ) -> Result<(), SecondFactorError> {
        if !acc.totp_enabled {
            return Ok(());
        }
        let code = code.map(str::trim).unwrap_or("");
        if code.is_empty() {
            return Err(SecondFactorError::Required);
        }
        let now_secs = chrono::Utc::now().timestamp().max(0) as u64;
        let decrypted_secret = acc
            .totp_secret
            .as_deref()
            .and_then(|s| self.decrypt_totp_secret(acc.account_serial, s).ok());
        let step = decrypted_secret
            .as_deref()
            .and_then(|sec| auth_crypto::totp::verify_totp_step(sec, code, now_secs, 1));
        if let Some(step) = step {
            match self
                .repo
                .record_totp_step_if_newer(acc.account_serial, step)
                .await
            {
                Ok(true) => {
                    self.firewall.on_account_success(&acc.account_id);
                    return Ok(());
                }
                Ok(false) => return Err(SecondFactorError::Reused),
                Err(_) => return Err(SecondFactorError::Invalid),
            }
        }
        if allow_backup {
            let hash = auth_crypto::totp::sha256_hex(&code.to_ascii_uppercase());
            if self
                .repo
                .consume_backup_code(acc.account_serial, &hash)
                .await
                .unwrap_or(false)
            {
                self.firewall.on_account_success(&acc.account_id);
                return Ok(());
            }
        }
        self.note_auth_failure(&acc.account_id, client_ip);
        Err(SecondFactorError::Invalid)
    }

    /// Drops every HTTP client session of `account_serial` (password change, reset, ban).
    pub fn invalidate_http_sessions(&self, account_serial: u32) {
        self.http_sessions
            .write()
            .retain(|_, s| s.account_serial != account_serial);
    }

    /// `repo.health()` cached for a few seconds, for callers that poll every second.
    pub async fn cached_db_health(&self) -> DbHealth {
        if let Some((at, h)) = self.db_health_cache.lock().as_ref() {
            if at.elapsed() < Duration::from_secs(5) {
                return h.clone();
            }
        }
        let h = self.repo.health().await;
        *self.db_health_cache.lock() = Some((Instant::now(), h.clone()));
        h
    }

    fn alloc_gid(&self) -> GlbId {
        GlbId {
            index: self.next_gid_index.fetch_add(1, Ordering::Relaxed),
            serial: self.next_gid_serial.fetch_add(1, Ordering::Relaxed),
        }
    }

    /// Handles `[21, 3]` account login with Dual-Source DB auth, Dev IP Guard,
    /// Maintenance Gate, and Same-IP / Cross-IP overlap detection.
    pub async fn handle_login(
        &self,
        conn_id: u64,
        client_ip: IpAddr,
        account_id: &str,
        password: &str,
    ) -> (RfFrame, Option<(String, u32)>) {
        self.login_attempts_total.fetch_add(1, Ordering::Relaxed);
        let ip_str = client_ip.to_string();

        let lic = self.license.snapshot();
        if !lic.allowed {
            self.events.push_audit(
                "LOGIN_DENIED_LICENSE",
                Some(account_id),
                Some(ip_str),
                format!(
                    "Rejected TCP login for '{account_id}': license inactive (outcome={}, hwid={})",
                    lic.outcome, lic.masked_hwid
                ),
            );
            // CRITICAL NO-GO: NEVER emit login_ret = 6 on error (Launcher/Client treat 0|6 as SUCCESS).
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: format!("Server license inactive ({})", lic.outcome),
                }),
                None,
            );
        }

        if !self.external_login_open.load(Ordering::Relaxed) && !account_id.starts_with('!') {
            self.events.push_audit(
                "LOGIN_DENIED_GATE_CLOSED",
                Some(account_id),
                Some(ip_str),
                "External gate is closed",
            );
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Server gate is closed".into(),
                }),
                None,
            );
        }

        if account_id.is_empty()
            || account_id.len() > 12
            || password.is_empty()
            || password.len() > 12
            || account_id.contains('\'')
        {
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::WRONG_ACCOUNT_FORMAT,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: String::new(),
                }),
                None,
            );
        }

        // Dev-Account ('!') IP Whitelist Guard
        if account_id.starts_with('!') && !self.firewall.is_dev_ip_allowed(client_ip) {
            self.events.push_audit(
                "DEV_IP_GUARD_BLOCK",
                Some(account_id),
                Some(ip_str),
                format!("Unauthorized IP {client_ip} attempted dev/GM login '{account_id}'"),
            );
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Unauthorized Dev IP".into(),
                }),
                None,
            );
        }

        // Maintenance mode: block regular players, allow whitelisted Staff/GM ('!')
        if self.maintenance_mode.load(Ordering::Relaxed) && !account_id.starts_with('!') {
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Server under maintenance".into(),
                }),
                None,
            );
        }

        if self.config.read().security.check_db_block_ip {
            if let Ok(true) = self.repo.is_db_ip_blocked(client_ip).await {
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::BLOCKED_OR_DENIED,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: "IP blocked".into(),
                    }),
                    None,
                );
            }
        }

        if self.firewall.is_account_throttled(account_id) {
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Too many attempts".into(),
                }),
                None,
            );
        }

        let auth_res = match self.repo.authenticate(account_id, password, client_ip).await {
            Ok(r) => r,
            Err(e) => {
                self.events
                    .push_log("ERROR", "DB", format!("Auth query failed for {account_id}: {e}"));
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::DATABASE_ERROR,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: String::new(),
                    }),
                    None,
                );
            }
        };

        let acc: AuthenticatedAccount = match auth_res {
            AuthOutcome::Success(a) => a,
            AuthOutcome::Unregistered | AuthOutcome::StaffExpired => {
                self.note_auth_failure(account_id, client_ip);
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::UNREGISTERED,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: String::new(),
                    }),
                    None,
                );
            }
            AuthOutcome::WrongPassword => {
                self.note_auth_failure(account_id, client_ip);
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::WRONG_PASSWORD,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: String::new(),
                    }),
                    None,
                );
            }
            AuthOutcome::Banned { reason } => {
                self.events.push_audit(
                    "BANNED_LOGIN_ATTEMPT",
                    Some(account_id),
                    Some(ip_str),
                    format!("Rejected banned account '{account_id}': {reason}"),
                );
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::BLOCKED_OR_DENIED,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: reason,
                    }),
                    None,
                );
            }
        };

        // Staff accounts are IP-guarded even when their ID lacks the '!' prefix.
        if acc.user_code == 1 && !self.firewall.is_dev_ip_allowed(client_ip) {
            self.events.push_audit(
                "DEV_IP_GUARD_BLOCK",
                Some(&acc.account_id),
                Some(ip_str),
                format!("Unauthorized IP {client_ip} attempted staff login '{}'", acc.account_id),
            );
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Unauthorized Dev IP".into(),
                }),
                None,
            );
        }

        // The [21, 3] login packet has no field for a TOTP code, so an account with
        // 2FA enabled cannot be verified here; it must sign in through the Launcher.
        if acc.totp_enabled {
            self.events.push_audit(
                "TCP_LOGIN_2FA_REFUSED",
                Some(&acc.account_id),
                Some(ip_str),
                format!("Refused direct TCP login for 2FA account '{}'", acc.account_id),
            );
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Use Launcher (2FA)".into(),
                }),
                None,
            );
        }

        // The legacy [21, 3] packet has no field for client HWID; enforce when required.
        let wl = self.firewall.window_limit();
        let is_staff_account = acc.account_id.starts_with('!') || acc.user_code == 1;
        if wl.max_windows_per_hwid > 0
            && wl.require_client_hwid
            && !(is_staff_account && wl.dev_hwid_exempt)
        {
            self.events.push_audit(
                "LOGIN_DENIED_HWID_REQUIRED",
                Some(&acc.account_id),
                Some(ip_str),
                format!(
                    "Refused direct TCP login for '{}': client HWID required",
                    acc.account_id
                ),
            );
            return (
                encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::BLOCKED_OR_DENIED,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: "Use Launcher (HWID required)".into(),
                }),
                None,
            );
        }

        self.firewall.on_account_success(&acc.account_id);

        // Check duplicate / overlap session
        enum SameIpOverlap {
            None,
            Immediate(AccountSession),
            WaitZone {
                world_code: u8,
                zone_clid: ClId,
                rx: oneshot::Receiver<u8>,
            },
            AlreadyClosing,
        }

        let same_ip_overlap = {
            let mut sessions = self.sessions_by_serial.write();
            if let Some(existing) = sessions.get_mut(&acc.account_serial) {
                if existing.client_ip == client_ip {
                    match &existing.phase {
                        SessionPhase::InWorld {
                            world_code,
                            zone_clid,
                            ..
                        } => {
                            let wc = *world_code;
                            let clid = *zone_clid;
                            let (tx, rx) = oneshot::channel();
                            existing.phase = SessionPhase::ClosingForPush {
                                world_code: Some(wc),
                                started_at: Instant::now(),
                                pusher_ip: client_ip,
                                waiter: Some(Arc::new(Mutex::new(Some(tx)))),
                            };
                            SameIpOverlap::WaitZone {
                                world_code: wc,
                                zone_clid: clid,
                                rx,
                            }
                        }
                        SessionPhase::ClosingForPush { .. } => SameIpOverlap::AlreadyClosing,
                        SessionPhase::Lobby { .. } | SessionPhase::HandoverToWorld { .. } => {
                            let removed = sessions.remove(&acc.account_serial).unwrap();
                            SameIpOverlap::Immediate(removed)
                        }
                    }
                } else {
                    self.events.push_audit(
                        "LOGIN_OVERLAP",
                        Some(&acc.account_id),
                        Some(ip_str),
                        format!(
                            "Overlap detected for '{}' (existing IP {}, new IP {})",
                            acc.account_id, existing.client_ip, client_ip
                        ),
                    );
                    return (
                        encode_login_result(&LoginResultPayload {
                            ret_code: login_ret::ALREADY_LOGGED_IN,
                            account_serial: acc.account_serial,
                            changed_pass: 0,
                            billing_type: acc.billing_type.max(1) as u32,
                            is_adult: acc.is_adult,
                            block_reason: String::new(),
                        }),
                        Some((acc.account_id, acc.account_serial)),
                    );
                }
            } else {
                SameIpOverlap::None
            }
        };

        match same_ip_overlap {
            SameIpOverlap::None => {}
            SameIpOverlap::AlreadyClosing => {
                return (
                    encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::ALREADY_LOGGED_IN,
                        account_serial: acc.account_serial,
                        changed_pass: 0,
                        billing_type: acc.billing_type.max(1) as u32,
                        is_adult: acc.is_adult,
                        block_reason: String::new(),
                    }),
                    None,
                );
            }
            SameIpOverlap::Immediate(old) => {
                self.force_disconnect_session_sync(&old, client_ip);
            }
            SameIpOverlap::WaitZone {
                world_code,
                zone_clid,
                rx,
            } => {
                let sent = self.try_send_world(
                    world_code,
                    encode_force_close_command(
                        zone_clid,
                        false,
                        1,
                        wire_ipv4_octets(client_ip),
                    ),
                );
                if sent {
                    match tokio::time::timeout(Duration::from_secs(5), rx).await {
                        Ok(Ok(_)) => {
                            tracing::debug!(
                                "Same-IP reconnect for '{}' (serial={}) completed ZoneServer logout on world {}",
                                acc.account_id,
                                acc.account_serial,
                                world_code
                            );
                        }
                        _ => {
                            tracing::warn!(
                                "Same-IP reconnect for '{}' (serial={}) timed out waiting for ZoneServer logout on world {}",
                                acc.account_id,
                                acc.account_serial,
                                world_code
                            );
                            self.sessions_by_serial.write().remove(&acc.account_serial);
                            let _ = self
                                .repo
                                .set_user_online_state(acc.account_serial, false)
                                .await;
                        }
                    }
                } else {
                    self.sessions_by_serial.write().remove(&acc.account_serial);
                    let _ = self
                        .repo
                        .set_user_online_state(acc.account_serial, false)
                        .await;
                }
            }
        }

        let gid = self.alloc_gid();
        let serial = acc.account_serial;
        let billing_type = acc.billing_type.max(1) as u32;
        let is_adult = acc.is_adult;

        let is_staff = acc.user_code == 1;
        let acc_id_for_audit = acc.account_id.clone();

        let session = AccountSession {
            gid_global: gid,
            account_id: acc.account_id.clone(),
            account_serial: serial,
            client_ip,
            client_hwid_hash: None,
            user_code: acc.user_code,
            user_dgr: acc.user_dgr,
            sub_dgr: acc.sub_dgr,
            chat_lock: acc.chat_lock,
            billing_type: acc.billing_type.max(1),
            remain_time: acc.remain_time.max(1),
            is_adult,
            login_time_str: acc.login_time_str,
            password_plain: acc.password_plain,
            uilock: acc.uilock,
            uilock_pw: Zeroizing::new(acc.uilock_pw),
            uilock_failcnt: acc.uilock_failcnt,
            uilock_hint_index: acc.uilock_hint_index,
            uilock_hint_answer: Zeroizing::new(acc.uilock_hint_answer),
            uilock_find_pass_fail_cnt: acc.uilock_find_pass_fail_cnt,
            connected_at: Instant::now(),
            last_activity: Instant::now(),
            phase: SessionPhase::Lobby {
                login_conn_id: conn_id,
            },
        };

        self.sessions_by_serial.write().insert(serial, session);
        self.events.push_audit(
            "LOGIN_OK",
            Some(&acc_id_for_audit),
            Some(ip_str.clone()),
            format!("Authenticated '{}' (serial={serial})", acc_id_for_audit),
        );
        if is_staff {
            self.events.push_audit(
                "STAFF_LOGIN",
                Some(&acc_id_for_audit),
                Some(ip_str),
                format!("Staff/GM account '{}' (serial={serial}) logged in via TCP", acc_id_for_audit),
            );
        }
        self.events.notify_state_changed("login");

        (
            encode_login_result(&LoginResultPayload {
                ret_code: login_ret::SUCCESS,
                account_serial: serial,
                changed_pass: 0,
                billing_type,
                is_adult,
                block_reason: String::new(),
            }),
            None,
        )
    }

    fn force_disconnect_session_sync(&self, sess: &AccountSession, push_ip: IpAddr) {
        match &sess.phase {
            SessionPhase::Lobby { login_conn_id } => {
                self.try_send_login(*login_conn_id, encode_server_notify(5));
            }
            SessionPhase::HandoverToWorld { login_conn_id, .. } => {
                if let Some(cid) = login_conn_id {
                    self.try_send_login(*cid, encode_server_notify(5));
                }
            }
            SessionPhase::InWorld {
                world_code,
                zone_clid,
                ..
            } => {
                self.try_send_world(
                    *world_code,
                    encode_force_close_command(
                        *zone_clid,
                        false,
                        1,
                        wire_ipv4_octets(push_ip),
                    ),
                );
            }
            SessionPhase::ClosingForPush { .. } => {}
        }
    }

    /// Handles `[21, 9]` `PushCloseRequest` across both Login Lobby and active `ZoneServer`.
    pub async fn handle_push_close(
        &self,
        pusher_ip: IpAddr,
        account_id: &str,
        password: &str,
        account_serial: u32,
    ) -> RfFrame {
        // Same rule as [21, 3]: a 2FA account cannot prove its second factor on this port.
        match self.verify_credentials(account_id, password, pusher_ip).await {
            Ok(a) if a.account_serial == account_serial && !a.totp_enabled => {}
            _ => return encode_push_close_result(27),
        }

        enum Action {
            DoneImmediate(AccountSession),
            WaitZone {
                world_code: u8,
                zone_clid: ClId,
                rx: oneshot::Receiver<u8>,
                old_ip: IpAddr,
            },
            AlreadyPushing,
            NotFound,
        }

        let action = {
            let mut sessions = self.sessions_by_serial.write();
            if let Some(existing) = sessions.get_mut(&account_serial) {
                match &existing.phase {
                    SessionPhase::ClosingForPush { .. } => Action::AlreadyPushing,
                    SessionPhase::Lobby { .. } | SessionPhase::HandoverToWorld { .. } => {
                        let removed = sessions.remove(&account_serial).unwrap();
                        Action::DoneImmediate(removed)
                    }
                    SessionPhase::InWorld {
                        world_code,
                        zone_clid,
                        ..
                    } => {
                        let (tx, rx) = oneshot::channel();
                        let wc = *world_code;
                        let clid = *zone_clid;
                        let old_ip = existing.client_ip;
                        existing.phase = SessionPhase::ClosingForPush {
                            world_code: Some(wc),
                            started_at: Instant::now(),
                            pusher_ip,
                            waiter: Some(Arc::new(Mutex::new(Some(tx)))),
                        };
                        Action::WaitZone {
                            world_code: wc,
                            zone_clid: clid,
                            rx,
                            old_ip,
                        }
                    }
                }
            } else {
                Action::NotFound
            }
        };

        match action {
            Action::NotFound => encode_push_close_result(0),
            Action::AlreadyPushing => encode_push_close_result(200),
            Action::DoneImmediate(old) => {
                self.force_disconnect_session_sync(&old, pusher_ip);
                let _ = self
                    .repo
                    .log_push_close(account_serial, account_id, pusher_ip, old.client_ip)
                    .await;
                self.events.push_audit(
                    "PUSH_CLOSE",
                    Some(account_id),
                    Some(pusher_ip.to_string()),
                    format!("Pushed lobby session for '{account_id}'"),
                );
                encode_push_close_result(0)
            }
            Action::WaitZone {
                world_code,
                zone_clid,
                rx,
                old_ip,
            } => {
                self.try_send_world(
                    world_code,
                    encode_force_close_command(
                        zone_clid,
                        false,
                        1,
                        wire_ipv4_octets(pusher_ip),
                    ),
                );
                let _ = tokio::time::timeout(Duration::from_secs(15), rx).await;
                self.sessions_by_serial.write().remove(&account_serial);
                let _ = self.repo.set_user_online_state(account_serial, false).await;
                let _ = self
                    .repo
                    .log_push_close(account_serial, account_id, pusher_ip, old_ip)
                    .await;
                self.events.push_audit(
                    "PUSH_CLOSE_ZONE",
                    Some(account_id),
                    Some(pusher_ip.to_string()),
                    format!("Pushed in-world session on world {world_code} for '{account_id}'"),
                );
                self.events.notify_state_changed("push_close");
                encode_push_close_result(0)
            }
        }
    }

    pub fn build_world_list(&self) -> Vec<WorldListItem> {
        self.worlds
            .read()
            .iter()
            .map(|w| WorldListItem {
                open: w.open && w.service,
                name: w.name.clone(),
                world_type: w.world_type,
            })
            .collect()
    }

    /// Handles `[21, 7]` `SelectWorldRequest`: generates CSPRNG `master_key`, sends `[1, 8]`
    /// (`TransAccountInform` with `calc_code_key(master_key)`) to `ZoneServer`, awaits `[1, 9]`,
    /// and returns `[21, 8]` with RAW `master_key`.
    pub async fn handle_select_world(
        &self,
        account_serial: u32,
        world_index: u16,
    ) -> (RfFrame, bool) {
        let world_code = match u8::try_from(world_index) {
            Ok(c) => c,
            Err(_) => return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false),
        };

        let world_info = {
            let worlds = self.worlds.read();
            worlds.iter().find(|w| w.code == world_code).cloned()
        };

        let Some(world) = world_info else {
            return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false);
        };
        if !world.open || !world.service {
            return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false);
        }
        let Some(gate) = world.gate else {
            return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false);
        };
        let Some(zone_tx) = world.tx else {
            return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false);
        };

        let master_key = generate_master_key();
        let transformed_key = calc_code_key(&master_key);

        let inform = {
            let mut sessions = self.sessions_by_serial.write();
            let in_world_count = sessions
                .values()
                .filter(|s| {
                    matches!(
                        s.phase,
                        SessionPhase::InWorld { world_code: wc, .. } if wc == world_code
                    )
                })
                .count() as u32;
            let Some(sess) = sessions.get_mut(&account_serial) else {
                return (encode_select_world_result(3, [0; 4], 0, [0; 4]), false);
            };
            sess.last_activity = Instant::now();
            if world.world_type == 3 && !sess.is_adult {
                return (encode_select_world_result(72, [0; 4], 0, [0; 4]), false);
            }
            let cur_online = world
                .bellato_users
                .saturating_add(world.cora_users)
                .saturating_add(world.accretia_users)
                .max(in_world_count);
            if sess.user_code == 0 && cur_online >= world.max_users {
                return (encode_select_world_result(8, [0; 4], 0, [0; 4]), false);
            }

            let login_conn_id = match sess.phase {
                SessionPhase::Lobby { login_conn_id } => Some(login_conn_id),
                SessionPhase::HandoverToWorld { login_conn_id, .. } => login_conn_id,
                _ => return (encode_select_world_result(32, [0; 4], 0, [0; 4]), false),
            };
            sess.phase = SessionPhase::HandoverToWorld {
                world_code,
                login_conn_id,
                master_key,
                selected_at: Instant::now(),
                zone_acked: false,
            };

            TransAccountInform {
                gid_global: sess.gid_global,
                dw_key: transformed_key,
                client_ip: wire_ipv4_octets(sess.client_ip),
                account_serial: sess.account_serial,
                account_id: sess.account_id.clone(),
                jpn_usn: String::new(),
                account_old_id: String::new(),
                user_dgr: sess.user_dgr,
                sub_dgr: sess.sub_dgr,
                chat_lock: sess.chat_lock,
                billing_type: sess.billing_type.max(1),
                cms: String::new(),
                remain_time: sess.remain_time.max(1),
                end_date: WinSystemTime::default(),
                uilock: sess.uilock,
                uilock_failcnt: sess.uilock_failcnt,
                uilock_pw: (*sess.uilock_pw).clone(),
                account_pw: (*sess.password_plain).clone(),
                uilock_hint_index: sess.uilock_hint_index,
                uilock_hint_answer: (*sess.uilock_hint_answer).clone(),
                uilock_find_pass_fail_cnt: sess.uilock_find_pass_fail_cnt,
                move_char_serials: [0; 3],
                tournament_char_serials: [0; 3],
                is_pc_bang: false,
                n_trans: 0,
                age_limit: sess.is_adult,
                bill_login: true,
                payment_type: 1,
            }
        };

        let (tx, rx) = oneshot::channel();
        self.pending_trans.lock().insert(inform.gid_global.index, tx);

        if zone_tx.try_send(encode_trans_account_inform(&inform)).is_err() {
            self.pending_trans.lock().remove(&inform.gid_global.index);
            return (encode_select_world_result(29, [0; 4], 0, [0; 4]), false);
        }

        let ack_ret = match tokio::time::timeout(Duration::from_secs(5), rx).await {
            Ok(Ok(code)) => code,
            _ => {
                self.pending_trans.lock().remove(&inform.gid_global.index);
                29
            }
        };

        if ack_ret != 0 {
            let mut sessions = self.sessions_by_serial.write();
            if let Some(sess) = sessions.get_mut(&account_serial) {
                if let SessionPhase::HandoverToWorld {
                    login_conn_id: Some(cid),
                    ..
                } = sess.phase
                {
                    sess.phase = SessionPhase::Lobby { login_conn_id: cid };
                }
            }
            return (encode_select_world_result(ack_ret, [0; 4], 0, [0; 4]), false);
        }

        {
            let mut sessions = self.sessions_by_serial.write();
            if let Some(sess) = sessions.get_mut(&account_serial) {
                if let SessionPhase::HandoverToWorld { zone_acked, .. } = &mut sess.phase {
                    *zone_acked = true;
                }
            }
        }
        let _ = self.repo.set_user_online_state(account_serial, true).await;
        self.events.notify_state_changed("select_world");

        (
            encode_select_world_result(0, gate.ip().octets(), gate.port(), master_key),
            true,
        )
    }

    /// Modern HTTP/JSON client login for `Synaptix Launcher` (supports 1..64 char passwords + TOTP 2FA).
    pub async fn http_client_login(
        &self,
        account_id: &str,
        password: &str,
        totp_code: Option<&str>,
        client_hwid_hash: Option<&str>,
        client_ip: IpAddr,
    ) -> Result<HttpLoginResult, HttpAuthError> {
        let _permit = self.firewall.try_acquire(client_ip).map_err(|reason| HttpAuthError {
            status: 429,
            code: "login.blocked".into(),
            message: format!("Connection rejected: {reason}"),
        })?;

        self.login_attempts_total.fetch_add(1, Ordering::Relaxed);
        let ip_str = client_ip.to_string();

        let lic = self.license.snapshot();
        if !lic.allowed {
            self.events.push_audit(
                "HTTP_LOGIN_DENIED_LICENSE",
                Some(account_id),
                Some(ip_str),
                format!(
                    "Rejected HTTP login for '{account_id}': license inactive (outcome={}, hwid={})",
                    lic.outcome, lic.masked_hwid
                ),
            );
            return Err(HttpAuthError {
                status: 503,
                code: "license.inactive".into(),
                message: lic.message,
            });
        }

        if !self.external_login_open.load(Ordering::Relaxed) && !account_id.starts_with('!') {
            return Err(HttpAuthError {
                status: 403,
                code: "login.blocked".into(),
                message: "Server gate is closed".into(),
            });
        }

        if account_id.is_empty()
            || account_id.len() > 12
            || password.is_empty()
            || password.len() > 64
            || account_id.contains('\'')
        {
            return Err(HttpAuthError {
                status: 400,
                code: "login.wrongAccount".into(),
                message: "Invalid account or password format".into(),
            });
        }

        let normalized_hwid =
            normalize_client_hwid_hash(client_hwid_hash).map_err(|_| HttpAuthError {
                status: 400,
                code: "login.hwidRequired".into(),
                message: "Invalid client HWID hash format".into(),
            })?;

        if account_id.starts_with('!') && !self.firewall.is_dev_ip_allowed(client_ip) {
            self.events.push_audit(
                "DEV_IP_GUARD_BLOCK",
                Some(account_id),
                Some(ip_str),
                format!("Unauthorized IP {client_ip} attempted HTTP dev/GM login '{account_id}'"),
            );
            return Err(HttpAuthError {
                status: 403,
                code: "login.devIpDenied".into(),
                message: "Unauthorized Dev IP".into(),
            });
        }

        if self.maintenance_mode.load(Ordering::Relaxed) && !account_id.starts_with('!') {
            return Err(HttpAuthError {
                status: 503,
                code: "login.blocked".into(),
                message: "Server under maintenance".into(),
            });
        }

        if self.config.read().security.check_db_block_ip {
            if let Ok(true) = self.repo.is_db_ip_blocked(client_ip).await {
                return Err(HttpAuthError {
                    status: 403,
                    code: "login.blocked".into(),
                    message: "IP blocked".into(),
                });
            }
        }

        if self.firewall.is_account_throttled(account_id) {
            return Err(HttpAuthError {
                status: 429,
                code: "login.rate_limited".into(),
                message: "Too many failed attempts for this account; try again later".into(),
            });
        }

        let acc = match self.repo.authenticate(account_id, password, client_ip).await {
            Ok(AuthOutcome::Success(a)) => a,
            Ok(AuthOutcome::Unregistered) => {
                self.note_auth_failure(account_id, client_ip);
                return Err(HttpAuthError {
                    status: 401,
                    code: "login.unregistered".into(),
                    message: "Account not registered".into(),
                });
            }
            Ok(AuthOutcome::WrongPassword) => {
                self.note_auth_failure(account_id, client_ip);
                return Err(HttpAuthError {
                    status: 401,
                    code: "login.wrongPassword".into(),
                    message: "Wrong password".into(),
                });
            }
            Ok(AuthOutcome::StaffExpired) => {
                return Err(HttpAuthError {
                    status: 403,
                    code: "login.blocked".into(),
                    message: "Staff account expired".into(),
                });
            }
            Ok(AuthOutcome::Banned { reason }) => {
                return Err(HttpAuthError {
                    status: 403,
                    code: "login.blocked".into(),
                    message: reason,
                });
            }
            Err(e) => {
                tracing::error!("HTTP authenticate DB error: {e}");
                return Err(HttpAuthError {
                    status: 500,
                    code: "login.database".into(),
                    message: "Database error".into(),
                });
            }
        };

        // Staff accounts are IP-guarded even when their ID lacks the '!' prefix.
        if acc.user_code == 1 && !self.firewall.is_dev_ip_allowed(client_ip) {
            self.events.push_audit(
                "DEV_IP_GUARD_BLOCK",
                Some(&acc.account_id),
                Some(ip_str),
                format!("Unauthorized IP {client_ip} attempted HTTP staff login '{}'", acc.account_id),
            );
            return Err(HttpAuthError {
                status: 403,
                code: "login.devIpDenied".into(),
                message: "Unauthorized Dev IP".into(),
            });
        }

        match self.verify_second_factor(&acc, totp_code, client_ip, true).await {
            Ok(()) => {}
            Err(e) => return Err(second_factor_http_error(e)),
        }
        self.firewall.on_account_success(&acc.account_id);

        let wl = self.firewall.window_limit();
        let is_staff_account = acc.account_id.starts_with('!') || acc.user_code == 1;
        let is_hwid_exempt = is_staff_account && wl.dev_hwid_exempt;
        if wl.max_windows_per_hwid > 0
            && !is_hwid_exempt
            && normalized_hwid.is_none()
            && wl.require_client_hwid
        {
            self.events.push_audit(
                "LOGIN_DENIED_HWID_REQUIRED",
                Some(&acc.account_id),
                Some(ip_str),
                format!(
                    "Refused HTTP login for '{}': client HWID required",
                    acc.account_id
                ),
            );
            return Err(HttpAuthError {
                status: 403,
                code: "login.hwidRequired".into(),
                message: "Client HWID is required. Please update your launcher.".into(),
            });
        }

        // Handle same-IP / cross-IP overlap identically to TCP login.
        enum HttpOverlap {
            None,
            Immediate(AccountSession),
            WaitZone {
                world_code: u8,
                zone_clid: ClId,
                rx: oneshot::Receiver<u8>,
            },
            AlreadyClosing,
        }

        let (overlap, window_blocked) = {
            let mut sessions = self.sessions_by_serial.write();
            let mut blocked = None;
            if wl.max_windows_per_hwid > 0 && !is_hwid_exempt {
                if let Some(ref h) = normalized_hwid {
                    let active_other =
                        count_active_windows_for_hwid(&sessions, h, acc.account_serial);
                    if active_other >= wl.max_windows_per_hwid {
                        blocked = Some((
                            active_other,
                            wl.max_windows_per_hwid,
                            mask_client_hwid(h),
                        ));
                    }
                }
            }
            if blocked.is_some() {
                (HttpOverlap::None, blocked)
            } else if let Some(existing) = sessions.get_mut(&acc.account_serial) {
                if existing.client_ip == client_ip {
                    match &existing.phase {
                        SessionPhase::InWorld {
                            world_code,
                            zone_clid,
                            ..
                        } => {
                            let wc = *world_code;
                            let clid = *zone_clid;
                            let (tx, rx) = oneshot::channel();
                            existing.phase = SessionPhase::ClosingForPush {
                                world_code: Some(wc),
                                started_at: Instant::now(),
                                pusher_ip: client_ip,
                                waiter: Some(Arc::new(Mutex::new(Some(tx)))),
                            };
                            (
                                HttpOverlap::WaitZone {
                                    world_code: wc,
                                    zone_clid: clid,
                                    rx,
                                },
                                None,
                            )
                        }
                        SessionPhase::ClosingForPush { .. } => (HttpOverlap::AlreadyClosing, None),
                        SessionPhase::Lobby { .. } | SessionPhase::HandoverToWorld { .. } => (
                            HttpOverlap::Immediate(sessions.remove(&acc.account_serial).unwrap()),
                            None,
                        ),
                    }
                } else {
                    return Err(HttpAuthError {
                        status: 409,
                        code: "login.alreadyIn".into(),
                        message: "Account already signed in from another IP".into(),
                    });
                }
            } else {
                (HttpOverlap::None, None)
            }
        };

        if let Some((active_other, limit, masked)) = window_blocked {
            self.events.push_audit(
                "WINDOW_LIMIT_BLOCKED",
                Some(&acc.account_id),
                Some(ip_str),
                format!(
                    "Blocked '{}' (hwid={masked}): {active_other}/{limit} active window(s) on this PC",
                    acc.account_id
                ),
            );
            return Err(HttpAuthError {
                status: 429,
                code: "login.maxWindowsReached".into(),
                message: format!("Maximum simultaneous game windows ({limit}) reached on this PC"),
            });
        }

        match overlap {
            HttpOverlap::None => {}
            HttpOverlap::AlreadyClosing => {
                return Err(HttpAuthError {
                    status: 409,
                    code: "login.alreadyIn".into(),
                    message: "Account logout in progress; try again shortly".into(),
                });
            }
            HttpOverlap::Immediate(old) => {
                self.force_disconnect_session_sync(&old, client_ip);
            }
            HttpOverlap::WaitZone {
                world_code,
                zone_clid,
                rx,
            } => {
                let sent = self.try_send_world(
                    world_code,
                    encode_force_close_command(
                        zone_clid,
                        false,
                        1,
                        wire_ipv4_octets(client_ip),
                    ),
                );
                if sent {
                    if tokio::time::timeout(Duration::from_secs(5), rx).await.is_err() {
                        self.sessions_by_serial.write().remove(&acc.account_serial);
                        let _ = self.repo.set_user_online_state(acc.account_serial, false).await;
                    }
                } else {
                    self.sessions_by_serial.write().remove(&acc.account_serial);
                    let _ = self.repo.set_user_online_state(acc.account_serial, false).await;
                }
            }
        }

        // Invalidate any prior HTTP session tokens for the same account.
        self.http_sessions
            .write()
            .retain(|_, hs| hs.account_serial != acc.account_serial);

        let mut raw_tok = [0u8; 32];
        rand::rngs::OsRng.fill_bytes(&mut raw_tok);
        let token = hex::encode(raw_tok);

        let conn_id = self.next_login_conn_id();
        let gid = self.alloc_gid();
        let serial = acc.account_serial;
        let is_staff = acc.user_code == 1;
        let billing_type = acc.billing_type.max(1);
        let cash_balance = acc.cash_balance;

        let session = AccountSession {
            gid_global: gid,
            account_id: acc.account_id.clone(),
            account_serial: serial,
            client_ip,
            client_hwid_hash: normalized_hwid.clone(),
            user_code: acc.user_code,
            user_dgr: acc.user_dgr,
            sub_dgr: acc.sub_dgr,
            chat_lock: acc.chat_lock,
            billing_type,
            remain_time: acc.remain_time.max(1),
            is_adult: acc.is_adult,
            login_time_str: acc.login_time_str,
            password_plain: acc.password_plain,
            uilock: acc.uilock,
            uilock_pw: Zeroizing::new(acc.uilock_pw),
            uilock_failcnt: acc.uilock_failcnt,
            uilock_hint_index: acc.uilock_hint_index,
            uilock_hint_answer: Zeroizing::new(acc.uilock_hint_answer),
            uilock_find_pass_fail_cnt: acc.uilock_find_pass_fail_cnt,
            connected_at: Instant::now(),
            last_activity: Instant::now(),
            phase: SessionPhase::Lobby {
                login_conn_id: conn_id,
            },
        };

        // Re-check window limit atomically right before insert (guards against WaitZone races).
        let wl_now = self.firewall.window_limit();
        let insert_blocked = {
            let mut sessions = self.sessions_by_serial.write();
            if wl_now.max_windows_per_hwid > 0 && !(is_staff_account && wl_now.dev_hwid_exempt) {
                if let Some(ref h) = normalized_hwid {
                    let active_other = count_active_windows_for_hwid(&sessions, h, serial);
                    if active_other >= wl_now.max_windows_per_hwid {
                        Some((
                            active_other,
                            wl_now.max_windows_per_hwid,
                            mask_client_hwid(h),
                        ))
                    } else {
                        sessions.insert(serial, session);
                        None
                    }
                } else {
                    sessions.insert(serial, session);
                    None
                }
            } else {
                sessions.insert(serial, session);
                None
            }
        };
        if let Some((active_other, limit, masked)) = insert_blocked {
            self.events.push_audit(
                "WINDOW_LIMIT_BLOCKED",
                Some(&acc.account_id),
                Some(ip_str),
                format!(
                    "Blocked '{}' (hwid={masked}): {active_other}/{limit} active window(s) on this PC",
                    acc.account_id
                ),
            );
            return Err(HttpAuthError {
                status: 429,
                code: "login.maxWindowsReached".into(),
                message: format!("Maximum simultaneous game windows ({limit}) reached on this PC"),
            });
        }
        self.http_sessions.write().insert(
            token.clone(),
            HttpClientSession {
                token: token.clone(),
                account_serial: serial,
                account_id: acc.account_id.clone(),
                client_ip,
                created_at: Instant::now(),
                last_used: Instant::now(),
                handed_off: false,
            },
        );
        if is_staff {
            self.events.push_audit(
                "STAFF_LOGIN",
                Some(&acc.account_id),
                Some(client_ip.to_string()),
                format!("Staff/GM account '{}' (serial={serial}) logged in via HTTP", acc.account_id),
            );
        }

        self.events.push_audit(
            "HTTP_LOGIN_OK",
            Some(&acc.account_id),
            Some(ip_str),
            format!("Authenticated '{}' via HTTP API (serial={serial})", acc.account_id),
        );
        self.events.notify_state_changed("login");

        Ok(HttpLoginResult {
            session_token: token,
            account_id: acc.account_id,
            account_serial: serial,
            is_staff,
            billing_type,
            cash_balance,
            worlds: self.world_snapshots(),
        })
    }

    /// Resolves an HTTP session token to `(account_serial, account_id)` and counts
    /// the call as activity for both the token and its Lobby session.
    pub fn http_session_account(&self, token: &str) -> Result<(u32, String), HttpAuthError> {
        let found = {
            let mut guard = self.http_sessions.write();
            guard.get_mut(token).map(|hs| {
                hs.last_used = Instant::now();
                (hs.account_serial, hs.account_id.clone())
            })
        };
        let Some((serial, account_id)) = found else {
            return Err(HttpAuthError {
                status: 401,
                code: "login.required".into(),
                message: "Invalid or expired session token".into(),
            });
        };
        self.touch_session(serial);
        Ok((serial, account_id))
    }

    /// Returns live world snapshots for an authenticated HTTP client session.
    pub fn http_client_worlds(&self, token: &str) -> Result<Vec<WorldSnapshot>, HttpAuthError> {
        self.http_session_account(token)?;
        Ok(self.world_snapshots())
    }

    /// Performs world selection + `[1, 8] TransAccountInform` handover for an HTTP client session.
    pub async fn http_client_select_world(
        &self,
        token: &str,
        world_code: u8,
    ) -> Result<HttpSelectWorldResult, HttpAuthError> {
        let (serial, _) = self.http_session_account(token)?;

        let (frame, ok) = self.handle_select_world(serial, u16::from(world_code)).await;
        if !ok {
            let ret_code = frame.payload.first().copied().unwrap_or(29);
            if ret_code == 3 {
                // The Lobby session behind this token is gone (reaped or kicked).
                self.http_sessions.write().remove(token);
                return Err(HttpAuthError {
                    status: 401,
                    code: "login.required".into(),
                    message: "Session expired; please sign in again".into(),
                });
            }
            let msg = match ret_code {
                8 => "World is full",
                72 => "Adult-only world",
                _ => "World is offline or unavailable",
            };
            return Err(HttpAuthError {
                status: 409,
                code: "world.index".into(),
                message: msg.into(),
            });
        }

        if let Some(hs) = self.http_sessions.write().get_mut(token) {
            hs.handed_off = true;
        }

        let p = &frame.payload;
        if p.len() < 24 {
            return Err(HttpAuthError {
                status: 500,
                code: "net.protocol".into(),
                message: "Unexpected internal select-world payload".into(),
            });
        }
        let gate_ip = Ipv4Addr::new(p[1], p[2], p[3], p[4]).to_string();
        let gate_port = u16::from_le_bytes([p[5], p[6]]);
        // Offsets mirror `encode_select_world_result`: ret@0, ip@1..5, port@5..7, keys@7..23.
        let master_keys = [
            u32::from_le_bytes(p[7..11].try_into().unwrap()),
            u32::from_le_bytes(p[11..15].try_into().unwrap()),
            u32::from_le_bytes(p[15..19].try_into().unwrap()),
            u32::from_le_bytes(p[19..23].try_into().unwrap()),
        ];

        Ok(HttpSelectWorldResult {
            gate_ip,
            gate_port,
            master_keys,
            account_serial: serial,
        })
    }

    /// Logs out an HTTP client session, cleaning up any un-handed-off Lobby session.
    pub async fn http_client_logout(&self, token: &str) {
        let removed = self.http_sessions.write().remove(token);
        if let Some(hs) = removed {
            if !hs.handed_off {
                {
                    let mut sessions = self.sessions_by_serial.write();
                    if let Some(s) = sessions.get(&hs.account_serial) {
                        if matches!(s.phase, SessionPhase::Lobby { .. }) {
                            sessions.remove(&hs.account_serial);
                        }
                    }
                }
                let _ = self.repo.set_user_online_state(hs.account_serial, false).await;
                self.events.notify_state_changed("http_logout");
            }
        }
    }

    pub fn on_trans_account_report(&self, gid: GlbId, ret_code: u8) {
        if let Some(tx) = self.pending_trans.lock().remove(&gid.index) {
            let _ = tx.send(ret_code);
        }
    }

    /// Handles `[1, 10]` `EnterWorldRequest` from `ZoneServer`.
    pub fn on_enter_world(&self, world_code: u8, gid: GlbId, id_local: ClId) -> u8 {
        let mut sessions = self.sessions_by_serial.write();
        let Some(sess) = sessions
            .values_mut()
            .find(|s| s.gid_global.index == gid.index && s.gid_global.serial == gid.serial)
        else {
            return 4;
        };

        match sess.phase {
            SessionPhase::HandoverToWorld {
                world_code: target, ..
            } if target == world_code => {
                sess.phase = SessionPhase::InWorld {
                    world_code,
                    zone_clid: id_local,
                    entered_at: Instant::now(),
                    char_name: None,
                    avator_serial: 0,
                    level: 0,
                };
                self.events.notify_state_changed("enter_world");
                0
            }
            SessionPhase::ClosingForPush { .. } => 33,
            _ => 33,
        }
    }

    pub fn on_select_avator_report(&self, gid: GlbId, char_name: String, avator_serial: u32, level: u8) {
        let mut sessions = self.sessions_by_serial.write();
        if let Some(sess) = sessions.values_mut().find(|s| s.gid_global.index == gid.index) {
            if let SessionPhase::InWorld {
                char_name: cn,
                avator_serial: cs,
                level: lv,
                ..
            } = &mut sess.phase
            {
                *cn = Some(char_name);
                *cs = avator_serial;
                *lv = level;
            }
        }
    }

    /// Handles `[1, 5]` `LogoutAccountRequest` from `ZoneServer` or Login lobby disconnect.
    pub async fn on_logout_by_gid(&self, gid: GlbId) {
        let removed = {
            let mut sessions = self.sessions_by_serial.write();
            let key = sessions
                .values()
                .find(|s| s.gid_global.index == gid.index && s.gid_global.serial == gid.serial)
                .map(|s| s.account_serial);
            key.and_then(|k| sessions.remove(&k))
        };

        if let Some(sess) = removed {
            self.finish_logout_session(sess).await;
        }
    }

    /// True when the session identified by `gid` is handing over to, inside, or
    /// being pushed out of `world_code`. A ZoneServer may only act on such sessions.
    pub fn gid_belongs_to_world(&self, world_code: u8, gid: GlbId) -> bool {
        self.sessions_by_serial
            .read()
            .values()
            .find(|s| s.gid_global.index == gid.index && s.gid_global.serial == gid.serial)
            .is_some_and(|s| match &s.phase {
                SessionPhase::HandoverToWorld { world_code: wc, .. }
                | SessionPhase::InWorld { world_code: wc, .. } => *wc == world_code,
                SessionPhase::ClosingForPush { world_code: wc, .. } => *wc == Some(world_code),
                SessionPhase::Lobby { .. } => false,
            })
    }

    /// World that the account currently hands over to or plays in, if any.
    pub fn serial_world(&self, account_serial: u32) -> Option<u8> {
        self.sessions_by_serial
            .read()
            .get(&account_serial)
            .and_then(|s| match &s.phase {
                SessionPhase::HandoverToWorld { world_code, .. }
                | SessionPhase::InWorld { world_code, .. } => Some(*world_code),
                SessionPhase::ClosingForPush { world_code, .. } => *world_code,
                SessionPhase::Lobby { .. } => None,
            })
    }

    pub async fn on_login_socket_closed(&self, conn_id: u64, account_serial: Option<u32>, handed_off: bool) {
        self.unregister_login_sender(conn_id);
        if handed_off {
            return;
        }
        if let Some(serial) = account_serial {
            let removed = {
                let mut sessions = self.sessions_by_serial.write();
                match sessions.get(&serial) {
                    Some(s) if matches!(s.phase, SessionPhase::Lobby { login_conn_id } if login_conn_id == conn_id) => {
                        sessions.remove(&serial)
                    }
                    _ => None,
                }
            };
            if let Some(sess) = removed {
                self.finish_logout_session(sess).await;
            }
        }
    }

    async fn finish_logout_session(&self, sess: AccountSession) {
        if let SessionPhase::ClosingForPush {
            waiter: Some(w), ..
        } = &sess.phase
        {
            if let Some(tx) = w.lock().take() {
                let _ = tx.send(0);
            }
        }
        let (world_code, level, char_serial) = match &sess.phase {
            SessionPhase::InWorld {
                world_code,
                level,
                avator_serial,
                ..
            } => (*world_code, *level, *avator_serial),
            SessionPhase::HandoverToWorld { world_code, .. } => (*world_code, 0, 0),
            SessionPhase::ClosingForPush { world_code, .. } => (world_code.unwrap_or(0), 0, 0),
            SessionPhase::Lobby { .. } => (0, 0, 0),
        };
        let _ = self.repo.set_user_online_state(sess.account_serial, false).await;
        let _ = self
            .repo
            .log_logout(
                sess.account_serial,
                &sess.account_id,
                &sess.login_time_str,
                sess.client_ip,
                world_code,
                sess.billing_type,
                level,
                char_serial,
            )
            .await;
        self.events.notify_state_changed("logout");
    }

    /// Generates an ECIES-encrypted 64B challenge (`[21, 19]`) for Manage Auth.
    pub fn start_manage_auth(&self) -> (RfFrame, [u8; 32]) {
        let mut challenge = [0u8; 64];
        rand::rngs::OsRng.fill_bytes(&mut challenge);
        let digest: [u8; 32] = Sha256::digest(challenge).into();
        let ct = ecies_encrypt(&self.key_material.public_key, &challenge)
            .expect("ECIES encrypt must succeed");
        let arr: [u8; 149] = ct.try_into().expect("ECIES(64B) is 149 bytes");
        (encode_manage_auth_info(&arr), digest)
    }

    pub fn verify_manage_auth(&self, expected: &[u8; 32], got: &[u8; 32]) -> RfFrame {
        if auth_crypto::constant_time_eq(expected, got) {
            encode_manage_auth_result(0)
        } else {
            encode_manage_auth_result(1)
        }
    }

    pub fn world_sender(&self, world_code: u8) -> Option<mpsc::Sender<RfFrame>> {
        self.worlds
            .read()
            .iter()
            .find(|w| w.code == world_code)
            .and_then(|w| w.tx.clone())
    }

    /// Called on a blocking worker. Publish only after the append is saved.
    pub fn add_world(&self, mut entry: WorldEntryConfig) -> Result<WorldEntryConfig, WorldRegistryError> {
        use WorldRegistryError::*;
        let path = self.config_path.as_deref().ok_or(NotConfigured)?;
        let license_cap = self.world_max_users_cap();
        let mut worlds = self.worlds.write();
        let mut cfg = self.config.write();
        entry.code = u8::try_from(cfg.worlds.len()).map_err(|_| Full)?;
        entry.max_users =
            crate::zone_listener::clamp_zone_max_users_with_cap(entry.max_users, license_cap);
        let gate = entry.gate.ok_or(Invalid("A game gate is required"))?;
        if worlds.iter().any(|w| w.configured_gate.or(w.gate) == Some(gate)) {
            return Err(Conflict("A world with this game gate already exists"));
        }
        let mut next = cfg.worlds.clone();
        next.push(entry.clone());
        validate_worlds(&next)?;
        append_world_toml(path, &cfg.worlds, &entry)?;
        cfg.worlds = next;
        worlds.push(WorldSlot::from_config_with_cap(&entry, license_cap));
        drop(cfg);
        drop(worlds);
        self.events.push_audit(
            "WORLD_ADDED", None, None,
            format!("World {} ('{}') configured with game gate {gate}", entry.code, entry.name),
        );
        self.events.notify_state_changed("world_added");
        Ok(entry)
    }

    pub fn set_world_service(&self, world_code: u8, service: bool) -> bool {
        let tx = {
            let mut worlds = self.worlds.write();
            let Some(w) = worlds.iter_mut().find(|w| w.code == world_code) else {
                return false;
            };
            if service && (!w.open || w.gate.is_none()) {
                return false;
            }
            w.service = service;
            w.tx.clone()
        };
        if let Some(tx) = tx {
            let _ = tx.try_send(encode_world_service_inform(service));
        }
        self.events.push_audit(
            "WORLD_SERVICE",
            None,
            None,
            format!("World {world_code} service set to {service}"),
        );
        self.events.notify_state_changed("world_service");
        true
    }

    pub fn kick_all_world(&self, world_code: u8) -> bool {
        if self.try_send_world(world_code, encode_world_exit_inform()) {
            self.events.push_audit(
                "WORLD_KICK_ALL",
                None,
                None,
                format!("Sent WorldExitInform [50,3] to world {world_code}"),
            );
            return true;
        }
        false
    }

    pub fn broadcast_world_msg(&self, world_code: Option<u8>, message: &str) -> usize {
        let frame = encode_world_msg_inform(message);
        let senders: Vec<(u8, mpsc::Sender<RfFrame>, Option<Arc<Notify>>)> = {
            let worlds = self.worlds.read();
            worlds
                .iter()
                .filter(|w| w.open && world_code.map_or(true, |c| w.code == c))
                .filter_map(|w| w.tx.clone().map(|tx| (w.code, tx, w.closer.clone())))
                .collect()
        };
        let mut count = 0usize;
        for (wc, tx, closer) in senders {
            match tx.try_send(frame.clone()) {
                Ok(()) => count += 1,
                Err(mpsc::error::TrySendError::Full(_)) => {
                    tracing::warn!("Disconnecting slow ZoneServer for world {wc}");
                    if let Some(c) = closer {
                        c.notify_waiters();
                    }
                }
                Err(mpsc::error::TrySendError::Closed(_)) => {}
            }
        }
        self.events.push_audit(
            "WORLD_BROADCAST",
            None,
            None,
            format!("Broadcast to {count} world(s): {message}"),
        );
        count
    }

    pub async fn force_kick_serial(&self, account_serial: u32) -> bool {
        let http_removed = {
            let mut hs = self.http_sessions.write();
            let before = hs.len();
            hs.retain(|_, s| s.account_serial != account_serial);
            hs.len() < before
        };
        let sess = self.sessions_by_serial.write().remove(&account_serial);
        let Some(sess) = sess else {
            if http_removed {
                let _ = self.repo.set_user_online_state(account_serial, false).await;
                self.events.push_audit(
                    "ADMIN_FORCE_KICK",
                    None,
                    None,
                    format!("Operator force-kicked HTTP session for serial {account_serial}"),
                );
                return true;
            }
            return false;
        };
        self.force_disconnect_session_sync(&sess, IpAddr::V4(Ipv4Addr::LOCALHOST));
        self.finish_logout_session(sess).await;
        self.events.push_audit(
            "ADMIN_FORCE_KICK",
            None,
            None,
            format!("Operator force-kicked serial {account_serial}"),
        );
        true
    }

    pub fn chat_mute_serial(&self, account_serial: u32, hours: u16) -> bool {
        let sessions = self.sessions_by_serial.read();
        let Some(sess) = sessions.get(&account_serial) else {
            return false;
        };
        if let SessionPhase::InWorld {
            world_code,
            zone_clid,
            ..
        } = sess.phase
        {
            if self.try_send_world(world_code, encode_chat_lock_command(zone_clid, hours)) {
                self.events.push_audit(
                    "ADMIN_CHAT_MUTE",
                    Some(&sess.account_id),
                    None,
                    format!("Chat-muted '{}' for {hours}h", sess.account_id),
                );
                return true;
            }
        }
        false
    }

    pub fn race_counts(&self) -> RaceCounts {
        let worlds = self.worlds.read();
        let mut bellato = 0u32;
        let mut cora = 0u32;
        let mut accretia = 0u32;
        for w in worlds.iter().filter(|w| w.open) {
            bellato = bellato.saturating_add(w.bellato_users);
            cora = cora.saturating_add(w.cora_users);
            accretia = accretia.saturating_add(w.accretia_users);
        }
        RaceCounts {
            bellato,
            cora,
            accretia,
        }
    }

    pub fn world_snapshots(&self) -> Vec<WorldSnapshot> {
        let now = Instant::now();
        let sessions = self.sessions_by_serial.read();
        self.worlds
            .read()
            .iter()
            .map(|w| {
                let sess_count = sessions
                    .values()
                    .filter(|s| matches!(s.phase, SessionPhase::InWorld { world_code, .. } if world_code == w.code))
                    .count() as u32;
                let race_sum = w
                    .bellato_users
                    .saturating_add(w.cora_users)
                    .saturating_add(w.accretia_users);
                let gate = w.configured_gate.or(w.gate);
                WorldSnapshot {
                    code: w.code,
                    name: w.name.clone(),
                    db_ip: w.db_ip.clone(),
                    db_name: w.db_name.clone(),
                    world_type: w.world_type,
                    open: w.open,
                    service: w.service,
                    gate_ip: gate.map_or_else(|| Ipv4Addr::UNSPECIFIED.to_string(), |g| g.ip().to_string()),
                    gate_port: gate.map_or(0, |g| g.port()),
                    online_users: race_sum.max(sess_count),
                    max_users: w.max_users,
                    bellato: w.bellato_users,
                    cora: w.cora_users,
                    accretia: w.accretia_users,
                    last_ping_ms_ago: w.last_ping.map(|t| now.duration_since(t).as_millis() as u64),
                }
            })
            .collect()
    }

    pub fn session_snapshots(&self) -> Vec<SessionSnapshot> {
        let now = Instant::now();
        self.sessions_by_serial
            .read()
            .values()
            .map(|s| {
                let (phase, world_code, char_name, level) = match &s.phase {
                    SessionPhase::Lobby { .. } => ("Lobby".to_owned(), None, None, 0),
                    SessionPhase::HandoverToWorld { world_code, .. } => {
                        ("Handover".to_owned(), Some(*world_code), None, 0)
                    }
                    SessionPhase::InWorld {
                        world_code,
                        char_name,
                        level,
                        ..
                    } => ("InWorld".to_owned(), Some(*world_code), char_name.clone(), *level),
                    SessionPhase::ClosingForPush { world_code, .. } => {
                        ("ClosingForPush".to_owned(), *world_code, None, 0)
                    }
                };
                SessionSnapshot {
                    gid_index: s.gid_global.index,
                    gid_serial: s.gid_global.serial,
                    account_id: s.account_id.clone(),
                    account_serial: s.account_serial,
                    phase,
                    world_code,
                    char_name,
                    level,
                    client_ip: s.client_ip.to_string(),
                    masked_hwid: s.client_hwid_hash.as_deref().map(mask_client_hwid),
                    user_dgr: s.user_dgr,
                    billing_type: s.billing_type,
                    chat_lock: s.chat_lock,
                    connected_secs: now.duration_since(s.connected_at).as_secs(),
                }
            })
            .collect()
    }

    pub async fn overview(&self) -> EngineOverview {
        let db_health = self.cached_db_health().await;
        let sessions = self.sessions_by_serial.read();
        let mut lobby = 0;
        let mut handover = 0;
        let mut in_world = 0;
        for s in sessions.values() {
            match s.phase {
                SessionPhase::Lobby { .. } => lobby += 1,
                SessionPhase::HandoverToWorld { .. } => handover += 1,
                SessionPhase::InWorld { .. } => in_world += 1,
                SessionPhase::ClosingForPush { .. } => {}
            }
        }
        let worlds = self.worlds.read();
        let connected_worlds = worlds.iter().filter(|w| w.open).count();

        EngineOverview {
            uptime_secs: self.started_at.elapsed().as_secs(),
            external_login_open: self.external_login_open.load(Ordering::Relaxed),
            maintenance_mode: self.maintenance_mode.load(Ordering::Relaxed),
            total_sessions: sessions.len(),
            lobby_sessions: lobby,
            handover_sessions: handover,
            in_world_sessions: in_world,
            connected_worlds,
            total_worlds: worlds.len(),
            race_counts: self.race_counts(),
            db_health,
            firewall_rejected_accepts: self.firewall.total_rejected_accepts.load(Ordering::Relaxed),
            firewall_malformed_drops: self.firewall.total_malformed_drops.load(Ordering::Relaxed),
            firewall_dev_blocks: self.firewall.total_dev_guard_blocks.load(Ordering::Relaxed),
            login_attempts_total: self.login_attempts_total.load(Ordering::Relaxed),
        }
    }

    pub fn firewall_snapshot(&self) -> FirewallSnapshot {
        self.firewall.snapshot()
    }

    pub fn recent_logs(&self, limit: usize) -> Vec<LogEntry> {
        self.events.recent_logs(limit)
    }

    /// Graceful shutdown cleanup: closes external login gate, notifies all active
    /// login lobby senders with `[21, 11]`, and flushes `tbl_usercurrentstate`
    /// (`state = 0`) for every active session.
    pub async fn shutdown_cleanup(&self) {
        self.external_login_open.store(false, Ordering::Relaxed);

        let senders: Vec<mpsc::Sender<RfFrame>> = {
            let mut map = self.login_senders.write();
            map.drain().map(|(_, tx)| tx).collect()
        };
        let notified_lobby = senders.len();
        for tx in senders {
            let _ = tx.try_send(encode_server_notify(5));
        }

        let active_serials: Vec<u32> = {
            let mut sessions = self.sessions_by_serial.write();
            sessions.drain().map(|(serial, _)| serial).collect()
        };
        let flushed_sessions = active_serials.len();
        for serial in active_serials {
            let _ = self.repo.set_user_online_state(serial, false).await;
        }

        tracing::info!(
            "Synaptix-AuthServer shutdown cleanup complete (flushed {flushed_sessions} session(s), notified {notified_lobby} lobby connection(s))"
        );
        self.events.push_log(
            "INFO",
            "ENGINE",
            format!(
                "Graceful shutdown complete: flushed {flushed_sessions} session(s), notified {notified_lobby} lobby connection(s)"
            ),
        );
        self.events.push_audit(
            "SERVER_SHUTDOWN",
            None,
            None,
            format!(
                "Graceful shutdown flushed {flushed_sessions} active session(s) and notified {notified_lobby} lobby sender(s)"
            ),
        );
    }
}
