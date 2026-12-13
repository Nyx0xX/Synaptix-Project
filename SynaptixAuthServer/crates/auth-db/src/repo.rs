//! `AuthRepository` async trait and domain DTOs decoupling `auth-core` / `auth-api` from SQL driver details.

use std::net::Ipv4Addr;

use async_trait::async_trait;
use serde::{Deserialize, Serialize};
use thiserror::Error;
use zeroize::Zeroizing;

#[derive(Debug, Error)]
pub enum DbError {
    #[error("PostgreSQL error: {0}")]
    Sqlx(#[from] sqlx::Error),
    #[error("Connection pool error: {0}")]
    Pool(String),
    #[error("Account already exists: {0}")]
    AlreadyExists(String),
    #[error("Account not found: {0}")]
    NotFound(String),
    #[error("Invalid input: {0}")]
    InvalidInput(String),
    #[error("Insufficient cash balance (have {current}, need {required})")]
    InsufficientFunds { current: i64, required: i64 },
    #[error("Cryptography error: {0}")]
    Crypto(String),
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DbHealth {
    pub user_db_ok: bool,
    pub billing_db_ok: bool,
    pub mode: String,
    pub last_error: Option<String>,
}

#[derive(Debug, Clone)]
pub struct AuthenticatedAccount {
    pub account_id: String,
    pub account_serial: u32,
    pub user_code: u8, // 0 = player, 1 = staff ('!')
    pub user_dgr: u8,  // 0 = normal, 1..4 = GM
    pub sub_dgr: u8,
    pub chat_lock: bool,
    pub billing_type: i16, // >= 1 for ZoneServer
    pub remain_time: i32,
    pub is_adult: bool,
    pub total_log_min: u32,
    pub login_time_str: String,
    pub uilock: u8,
    pub uilock_pw: String,
    pub uilock_failcnt: u8,
    pub uilock_hint_index: u8,
    pub uilock_hint_answer: String,
    pub uilock_find_pass_fail_cnt: u8,
    pub password_plain: Zeroizing<String>,
    pub cash_balance: i64,
    pub totp_enabled: bool,
    pub totp_secret: Option<String>,
}

#[derive(Debug, Clone)]
pub enum AuthOutcome {
    Success(AuthenticatedAccount),
    Unregistered,
    WrongPassword,
    StaffExpired,
    Banned { reason: String },
}

#[derive(Debug, Clone)]
pub enum UILockUpdateOutcome {
    Success,
    AlreadyInitialized,
    NotInitialized,
    NotFound,
    TooManyFailures,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AccountRecordSummary {
    pub serial: u32,
    pub account_id: String,
    pub email: Option<String>,
    pub email_verified: bool,
    pub birth_date: Option<String>,
    pub totp_enabled: bool,
    pub is_staff: bool,
    pub grade: u8,
    pub total_log_min: u32,
    pub last_login_ip: String,
    pub last_login_time: String,
    pub is_banned: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BanRecordSummary {
    pub account_serial: u32,
    pub account_id: Option<String>,
    pub period_hours: i32,
    pub kind: u8,
    pub reason: String,
    pub writer: String,
    pub start_date: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BillingProfile {
    pub account_serial: u32,
    pub billing_type: i16,
    pub free_premium: bool,
    pub free_cash: bool,
    pub cash_balance: i64,
    pub premium_end_at: Option<String>,
    pub votes: i32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CashTransactionSummary {
    pub id: i64,
    pub tx_type: String,
    pub amount: i64,
    pub balance_after: i64,
    pub reference_id: Option<String>,
    pub character_name: Option<String>,
    pub item_code: Option<String>,
    pub world_name: Option<String>,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ResolvedAccountProfile {
    pub serial: u32,
    pub account_id: String,
    pub email: Option<String>,
    pub email_verified: bool,
    pub birth_date: Option<String>,
    pub totp_enabled: bool,
    pub is_staff: bool,
    pub grade: u8,
    pub sub_grade: u8,
    pub total_log_min: u32,
    pub last_login_ip: String,
    pub last_login_time: String,
    pub is_banned: bool,
    pub ban_reason: Option<String>,
    pub billing: BillingProfile,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SessionLogRecord {
    pub id: i64,
    pub account_serial: u32,
    pub account_id: String,
    pub world_code: u8,
    pub billing_type: i16,
    pub char_level: u8,
    pub char_serial: u32,
    pub client_ip: String,
    pub logged_in_at: Option<String>,
    pub logged_out_at: String,
    pub duration_min: i64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BanHistoryRecord {
    pub id: i64,
    pub account_serial: u32,
    pub account_id: Option<String>,
    pub period_hours: i32,
    pub kind: u8,
    pub reason: String,
    pub writer: String,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PushCloseLogRecord {
    pub id: i64,
    pub account_serial: u32,
    pub account_id: String,
    pub push_ip: String,
    pub close_ip: String,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PopulationLogRecord {
    pub id: i64,
    pub recorded_at: String,
    pub world_name: String,
    pub avg_users: i32,
    pub max_users: i32,
    pub bellato: i32,
    pub cora: i32,
    pub accretia: i32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DbIpBlockRecord {
    pub id: i64,
    pub ip_cidr: String,
    pub reason: String,
    pub expires_at: Option<String>,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LegacyAccountImport {
    pub serial: u32,
    pub account_id: String,
    pub password_plain: String,
    #[serde(default)]
    pub email: Option<String>,
    #[serde(default)]
    pub is_staff: bool,
    #[serde(default)]
    pub grade: u8,
    #[serde(default)]
    pub sub_grade: u8,
    #[serde(default)]
    pub depart: String,
    #[serde(default)]
    pub real_name: String,
    #[serde(default = "default_true")]
    pub is_adult: bool,
    #[serde(default)]
    pub staff_expires_at: Option<String>,
    #[serde(default = "default_billing_type")]
    pub billing_type: i16,
    #[serde(default)]
    pub free_premium: bool,
    #[serde(default)]
    pub free_cash: bool,
    #[serde(default)]
    pub cash_balance: i64,
    #[serde(default)]
    pub premium_end_at: Option<String>,
}

fn default_true() -> bool {
    true
}

/// Minimum length for a newly set password (existing shorter passwords keep working).
pub const MIN_PASSWORD_LEN: usize = 6;
/// Wrong codes tolerated per emailed one-time token before it is invalidated.
pub const MAX_TOKEN_ATTEMPTS: i16 = 5;

/// Validates a password that is being set (registration, change, reset).
pub fn validate_new_password(s: &str) -> Result<(), DbError> {
    if s.len() < MIN_PASSWORD_LEN || s.len() > 64 || !s.bytes().all(|b| (0x20..0x7F).contains(&b)) {
        return Err(DbError::InvalidInput(format!(
            "Password must be {MIN_PASSWORD_LEN}..64 printable ASCII chars"
        )));
    }
    Ok(())
}

fn default_billing_type() -> i16 {
    1
}

#[async_trait]
pub trait AuthRepository: Send + Sync {
    async fn health(&self) -> DbHealth;

    async fn authenticate(
        &self,
        account_id: &str,
        password: &str,
        client_ip: Ipv4Addr,
    ) -> Result<AuthOutcome, DbError>;

    async fn is_db_ip_blocked(&self, ip: Ipv4Addr) -> Result<bool, DbError>;

    async fn set_user_online_state(&self, account_serial: u32, online: bool) -> Result<(), DbError>;

    async fn log_logout(
        &self,
        account_serial: u32,
        account_id: &str,
        login_time: &str,
        ip: Ipv4Addr,
        world_code: u8,
        billing_type: i16,
        level: u8,
        char_serial: u32,
    ) -> Result<(), DbError>;

    async fn log_push_close(
        &self,
        account_serial: u32,
        account_id: &str,
        push_ip: Ipv4Addr,
        close_ip: Ipv4Addr,
    ) -> Result<(), DbError>;

    async fn log_world_state(&self, world_code: u8, online: bool) -> Result<(), DbError>;

    async fn log_population(
        &self,
        avg_users: u32,
        max_users: u32,
        bellato: u32,
        cora: u32,
        accretia: u32,
        world_name: &str,
    ) -> Result<(), DbError>;

    async fn uilock_init(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError>;

    async fn uilock_update(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError>;

    async fn uilock_refresh(
        &self,
        account_serial: u32,
        fail_cnt: u8,
        find_pass_fail_cnt: u8,
    ) -> Result<UILockUpdateOutcome, DbError>;

    async fn ban_account(
        &self,
        account_serial: u32,
        period_hours: i32,
        kind: u8,
        reason: &str,
        writer: &str,
    ) -> Result<(), DbError>;

    async fn unban_account(&self, account_serial: u32) -> Result<(), DbError>;

    async fn list_bans(&self) -> Result<Vec<BanRecordSummary>, DbError>;

    async fn search_accounts(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<AccountRecordSummary>, DbError>;

    async fn create_player_account(
        &self,
        account_id: &str,
        password: &str,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError>;

    async fn create_player_account_ex(
        &self,
        account_id: &str,
        password: &str,
        email: Option<&str>,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError>;

    async fn create_staff_account(
        &self,
        account_id: &str,
        password: &str,
        grade: u8,
        sub_grade: u8,
        depart: &str,
        real_name: &str,
    ) -> Result<u32, DbError>;

    async fn change_password(&self, account_serial: u32, new_password: &str) -> Result<(), DbError>;

    async fn get_billing_profile(&self, account_serial: u32) -> Result<BillingProfile, DbError>;

    async fn list_cash_transactions(
        &self,
        account_serial: u32,
        limit: usize,
    ) -> Result<Vec<CashTransactionSummary>, DbError>;

    async fn adjust_cash_balance(
        &self,
        account_serial: u32,
        tx_type: &str,
        delta: i64,
        reference_id: Option<&str>,
        character_name: Option<&str>,
        item_code: Option<&str>,
        world_name: Option<&str>,
    ) -> Result<i64, DbError>;

    async fn activate_premium(
        &self,
        account_serial: u32,
        days: i32,
    ) -> Result<BillingProfile, DbError>;

    /// Operator lookup by account ID, then serial, then email (in that priority).
    async fn resolve_account(&self, target: &str) -> Result<Option<ResolvedAccountProfile>, DbError>;

    /// Exact (case-insensitive) account-ID lookup for player-facing flows; never
    /// matches by serial or email.
    async fn find_account_by_id(
        &self,
        account_id: &str,
    ) -> Result<Option<ResolvedAccountProfile>, DbError>;

    /// True when another account (other than `except_serial`) already uses `email`.
    async fn email_in_use(&self, email: &str, except_serial: Option<u32>) -> Result<bool, DbError>;

    /// Clears the in-game UILock PIN for an already-authenticated account.
    async fn reset_uilock(&self, account_serial: u32) -> Result<(), DbError>;

    async fn change_password_verified(
        &self,
        account_id: &str,
        old_password: &str,
        new_password: &str,
    ) -> Result<u32, DbError>;

    async fn list_session_logs(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<SessionLogRecord>, DbError>;

    async fn list_ban_history(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<BanHistoryRecord>, DbError>;

    async fn list_push_close_logs(&self, limit: usize) -> Result<Vec<PushCloseLogRecord>, DbError>;

    async fn list_population_logs(&self, limit: usize) -> Result<Vec<PopulationLogRecord>, DbError>;

    async fn record_population_snapshot(
        &self,
        world_name: &str,
        bellato: u32,
        cora: u32,
        accretia: u32,
    ) -> Result<(), DbError>;

    async fn list_db_ip_blocks(&self) -> Result<Vec<DbIpBlockRecord>, DbError>;

    async fn upsert_db_ip_block(
        &self,
        ip_cidr: &str,
        reason: &str,
        expires_hours: Option<i32>,
    ) -> Result<DbIpBlockRecord, DbError>;

    async fn remove_db_ip_block(&self, ip_cidr: &str) -> Result<bool, DbError>;

    async fn reset_uilock_verified(
        &self,
        account_id: &str,
        password: &str,
        client_ip: Ipv4Addr,
    ) -> Result<u32, DbError>;

    async fn create_player_account_v2(
        &self,
        account_id: &str,
        password: &str,
        email: Option<&str>,
        birth_date: Option<&str>,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError>;

    async fn create_account_token(
        &self,
        account_serial: u32,
        purpose: &str,
        token_hash: &str,
        target_email: Option<&str>,
        ttl_mins: i64,
        client_ip: Ipv4Addr,
    ) -> Result<(), DbError>;

    /// Checks `token_hash` against the newest live token for `(account, purpose)`.
    /// A wrong code counts as an attempt; after [`MAX_TOKEN_ATTEMPTS`] the token is
    /// invalidated. Returns `Some(target_email)` only on a match.
    async fn consume_account_token(
        &self,
        account_serial: u32,
        purpose: &str,
        token_hash: &str,
    ) -> Result<Option<Option<String>>, DbError>;

    /// Marks any unconsumed tokens for `(account_serial, purpose)` as consumed/revoked.
    async fn revoke_account_tokens(&self, account_serial: u32, purpose: &str) -> Result<(), DbError>;

    async fn mark_email_verified(&self, account_serial: u32) -> Result<(), DbError>;

    async fn update_email_verified(
        &self,
        account_serial: u32,
        new_email: &str,
    ) -> Result<(), DbError>;

    async fn set_birth_date(&self, account_serial: u32, birth_date: &str) -> Result<(), DbError>;

    async fn admin_update_profile(
        &self,
        account_serial: u32,
        email: Option<&str>,
        email_verified: Option<bool>,
        birth_date: Option<&str>,
    ) -> Result<(), DbError>;

    async fn set_totp_pending(&self, account_serial: u32, secret_b32: &str) -> Result<(), DbError>;

    async fn enable_totp(
        &self,
        account_serial: u32,
        secret_b32: &str,
        backup_code_hashes: &[String],
    ) -> Result<(), DbError>;

    async fn disable_totp(&self, account_serial: u32) -> Result<(), DbError>;

    async fn consume_backup_code(
        &self,
        account_serial: u32,
        code_hash: &str,
    ) -> Result<bool, DbError>;

    async fn get_totp_state(
        &self,
        account_serial: u32,
    ) -> Result<(bool, Option<String>, Option<String>), DbError>;

    /// Atomically records `step` as the last accepted TOTP 30-second step if and only if
    /// no equal or newer step has been recorded yet. Returns `true` if accepted.
    async fn record_totp_step_if_newer(&self, account_serial: u32, step: u64) -> Result<bool, DbError>;
}
