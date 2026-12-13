//! Deterministic in-memory `AuthRepository` for `--mock-db` dev mode and automated integration tests.

use std::collections::HashMap;
use std::net::{IpAddr, Ipv4Addr};

use async_trait::async_trait;
use auth_crypto::constant_time_eq;
use chrono::{DateTime, Duration, Utc};
use ipnet::IpNet;
use parking_lot::RwLock;
use zeroize::Zeroizing;

use crate::repo::{
    AccountRecordSummary, AuthOutcome, AuthRepository, AuthenticatedAccount, BanHistoryRecord,
    BanRecordSummary, BillingProfile, CashTransactionSummary, DbError, DbHealth, DbIpBlockRecord,
    validate_new_password, PopulationLogRecord, PushCloseLogRecord, ResolvedAccountProfile,
    SessionLogRecord, UILockUpdateOutcome, MAX_TOKEN_ATTEMPTS,
};

#[derive(Debug, Clone)]
struct MockUser {
    serial: u32,
    id: String,
    password: String,
    is_staff: bool,
    grade: u8,
    sub_grade: u8,
    billing_type: i16,
    free_premium: bool,
    free_cash: bool,
    cash_balance: i64,
    premium_end_at: Option<String>,
    is_adult: bool,
    uilock: u8,
    uilock_pw: String,
    uilock_failcnt: u8,
    uilock_hint_index: u8,
    uilock_hint_answer: String,
    uilock_find_pass_fail_cnt: u8,
    last_login_ip: String,
    last_login_time: String,
    email: Option<String>,
    email_verified: bool,
    birth_date: Option<String>,
    totp_enabled: bool,
    totp_secret: Option<String>,
    totp_pending_secret: Option<String>,
    totp_last_step: Option<u64>,
}

#[derive(Debug, Clone)]
struct MockToken {
    account_serial: u32,
    purpose: String,
    token_hash: String,
    target_email: Option<String>,
    expires_at: DateTime<Utc>,
    consumed: bool,
    attempts: i16,
}

fn mock_profile(u: &MockUser, ban: Option<&MockBan>) -> ResolvedAccountProfile {
    ResolvedAccountProfile {
        serial: u.serial,
        account_id: u.id.clone(),
        email: u.email.clone(),
        email_verified: u.email_verified,
        birth_date: u.birth_date.clone(),
        totp_enabled: u.totp_enabled,
        is_staff: u.is_staff,
        grade: u.grade,
        sub_grade: u.sub_grade,
        total_log_min: 0,
        last_login_ip: u.last_login_ip.clone(),
        last_login_time: u.last_login_time.clone(),
        is_banned: ban.is_some(),
        ban_reason: ban.map(|b| b.reason.clone()),
        billing: BillingProfile {
            account_serial: u.serial,
            billing_type: u.billing_type,
            free_premium: u.free_premium,
            free_cash: u.free_cash,
            cash_balance: u.cash_balance,
            premium_end_at: u.premium_end_at.clone(),
            votes: 0,
        },
    }
}

#[derive(Debug, Clone)]
struct MockBan {
    period_hours: i32,
    kind: u8, // 0 = account ban, 1 = chat lock
    reason: String,
    writer: String,
    start_date: String,
}

#[derive(Debug, Clone)]
struct MockDbIpBlock {
    id: i64,
    network: IpNet,
    reason: String,
    expires_at: Option<DateTime<Utc>>,
    created_at: String,
}

pub struct InMemoryAuthRepository {
    next_serial: RwLock<u32>,
    next_tx_id: RwLock<i64>,
    next_block_id: RwLock<i64>,
    next_pop_id: RwLock<i64>,
    users: RwLock<HashMap<String, MockUser>>,
    bans: RwLock<HashMap<u32, MockBan>>,
    blocked_ips: RwLock<Vec<Ipv4Addr>>,
    db_ip_blocks: RwLock<Vec<MockDbIpBlock>>,
    transactions: RwLock<Vec<(u32, CashTransactionSummary)>>,
    population_logs: RwLock<Vec<PopulationLogRecord>>,
    tokens: RwLock<Vec<MockToken>>,
    backup_codes: RwLock<HashMap<u32, Vec<(String, bool)>>>,
}

impl Default for InMemoryAuthRepository {
    fn default() -> Self {
        Self::new_with_dev_seed()
    }
}

impl InMemoryAuthRepository {
    pub fn new_with_dev_seed() -> Self {
        let mut users = HashMap::new();
        users.insert(
            "test1".into(),
            MockUser {
                serial: 1001,
                id: "test1".into(),
                password: "test1".into(),
                is_staff: false,
                grade: 0,
                sub_grade: 0,
                billing_type: 2,
                free_premium: true,
                free_cash: false,
                cash_balance: 5000,
                premium_end_at: None,
                is_adult: true,
                uilock: 0,
                uilock_pw: String::new(),
                uilock_failcnt: 0,
                uilock_hint_index: 0,
                uilock_hint_answer: String::new(),
                uilock_find_pass_fail_cnt: 0,
                last_login_ip: "127.0.0.1".into(),
                last_login_time: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
                email: None,
                email_verified: false,
                birth_date: None,
                totp_enabled: false,
                totp_secret: None,
                totp_pending_secret: None,
                totp_last_step: None,
            },
        );
        users.insert(
            "test2".into(),
            MockUser {
                serial: 1002,
                id: "test2".into(),
                password: "test2".into(),
                is_staff: false,
                grade: 0,
                sub_grade: 0,
                billing_type: 1,
                free_premium: false,
                free_cash: false,
                cash_balance: 0,
                premium_end_at: None,
                is_adult: true,
                uilock: 0,
                uilock_pw: String::new(),
                uilock_failcnt: 0,
                uilock_hint_index: 0,
                uilock_hint_answer: String::new(),
                uilock_find_pass_fail_cnt: 0,
                last_login_ip: "127.0.0.1".into(),
                last_login_time: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
                email: None,
                email_verified: false,
                birth_date: None,
                totp_enabled: false,
                totp_secret: None,
                totp_pending_secret: None,
                totp_last_step: None,
            },
        );
        users.insert(
            "!gm".into(),
            MockUser {
                serial: 2_000_000_001,
                id: "!gm".into(),
                password: "gmpw".into(),
                is_staff: true,
                grade: 4,
                sub_grade: 1,
                billing_type: 2,
                free_premium: true,
                free_cash: true,
                cash_balance: 9_999_999,
                premium_end_at: None,
                is_adult: true,
                uilock: 0,
                uilock_pw: String::new(),
                uilock_failcnt: 0,
                uilock_hint_index: 0,
                uilock_hint_answer: String::new(),
                uilock_find_pass_fail_cnt: 0,
                last_login_ip: "127.0.0.1".into(),
                last_login_time: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
                email: None,
                email_verified: false,
                birth_date: None,
                totp_enabled: false,
                totp_secret: None,
                totp_pending_secret: None,
                totp_last_step: None,
            },
        );

        Self {
            next_serial: RwLock::new(1003),
            next_tx_id: RwLock::new(1),
            next_block_id: RwLock::new(1),
            next_pop_id: RwLock::new(1),
            users: RwLock::new(users),
            bans: RwLock::new(HashMap::new()),
            blocked_ips: RwLock::new(Vec::new()),
            db_ip_blocks: RwLock::new(Vec::new()),
            transactions: RwLock::new(Vec::new()),
            population_logs: RwLock::new(Vec::new()),
            tokens: RwLock::new(Vec::new()),
            backup_codes: RwLock::new(HashMap::new()),
        }
    }
}

#[async_trait]
impl AuthRepository for InMemoryAuthRepository {
    async fn health(&self) -> DbHealth {
        DbHealth {
            user_db_ok: true,
            billing_db_ok: true,
            mode: "in-memory-mock".into(),
            last_error: None,
        }
    }

    async fn authenticate(
        &self,
        account_id: &str,
        password: &str,
        client_ip: Ipv4Addr,
    ) -> Result<AuthOutcome, DbError> {
        let key = account_id.to_ascii_lowercase();
        let mut users = self.users.write();
        let Some(u) = users.get_mut(&key) else {
            return Ok(AuthOutcome::Unregistered);
        };
        if !constant_time_eq(u.password.as_bytes(), password.as_bytes()) {
            return Ok(AuthOutcome::WrongPassword);
        }

        let mut chat_lock = false;
        if let Some(ban) = self.bans.read().get(&u.serial) {
            if ban.kind == 0 {
                return Ok(AuthOutcome::Banned {
                    reason: ban.reason.clone(),
                });
            }
            chat_lock = true;
        }

        let now = Utc::now().format("%Y-%m-%d %H:%M:%S").to_string();
        u.last_login_ip = client_ip.to_string();
        u.last_login_time = now.clone();

        Ok(AuthOutcome::Success(AuthenticatedAccount {
            account_id: u.id.clone(),
            account_serial: u.serial,
            user_code: if u.is_staff { 1 } else { 0 },
            user_dgr: u.grade,
            sub_dgr: u.sub_grade,
            chat_lock,
            billing_type: u.billing_type.max(1),
            remain_time: 255,
            is_adult: u.is_adult,
            total_log_min: 0,
            login_time_str: now,
            uilock: u.uilock,
            uilock_pw: u.uilock_pw.clone(),
            uilock_failcnt: u.uilock_failcnt,
            uilock_hint_index: u.uilock_hint_index,
            uilock_hint_answer: u.uilock_hint_answer.clone(),
            uilock_find_pass_fail_cnt: u.uilock_find_pass_fail_cnt,
            password_plain: Zeroizing::new(u.password.clone()),
            cash_balance: u.cash_balance,
            totp_enabled: u.totp_enabled,
            totp_secret: u.totp_secret.clone(),
        }))
    }

    async fn is_db_ip_blocked(&self, ip: Ipv4Addr) -> Result<bool, DbError> {
        if self.blocked_ips.read().contains(&ip) {
            return Ok(true);
        }
        let now = Utc::now();
        let addr = IpAddr::V4(ip);
        let hit = self.db_ip_blocks.read().iter().any(|b| {
            b.expires_at.map_or(true, |exp| exp > now) && b.network.contains(&addr)
        });
        Ok(hit)
    }

    async fn set_user_online_state(&self, _account_serial: u32, _online: bool) -> Result<(), DbError> {
        Ok(())
    }

    async fn log_logout(
        &self,
        _account_serial: u32,
        _account_id: &str,
        _login_time: &str,
        _ip: Ipv4Addr,
        _world_code: u8,
        _billing_type: i16,
        _level: u8,
        _char_serial: u32,
    ) -> Result<(), DbError> {
        Ok(())
    }

    async fn log_push_close(
        &self,
        _account_serial: u32,
        _account_id: &str,
        _push_ip: Ipv4Addr,
        _close_ip: Ipv4Addr,
    ) -> Result<(), DbError> {
        Ok(())
    }

    async fn log_world_state(&self, _world_code: u8, _online: bool) -> Result<(), DbError> {
        Ok(())
    }

    async fn log_population(
        &self,
        _avg_users: u32,
        _max_users: u32,
        _bellato: u32,
        _cora: u32,
        _accretia: u32,
        _world_name: &str,
    ) -> Result<(), DbError> {
        Ok(())
    }

    async fn uilock_init(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if u.uilock != 0 {
            return Ok(UILockUpdateOutcome::AlreadyInitialized);
        }
        u.uilock = 1;
        u.uilock_pw = pw.to_owned();
        u.uilock_hint_index = hint_index;
        u.uilock_hint_answer = hint_answer.to_owned();
        u.uilock_failcnt = 0;
        Ok(UILockUpdateOutcome::Success)
    }

    async fn uilock_update(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if u.uilock == 0 {
            return Ok(UILockUpdateOutcome::NotInitialized);
        }
        u.uilock_pw = pw.to_owned();
        u.uilock_hint_index = hint_index;
        u.uilock_hint_answer = hint_answer.to_owned();
        u.uilock_failcnt = 0;
        Ok(UILockUpdateOutcome::Success)
    }

    async fn uilock_refresh(
        &self,
        account_serial: u32,
        fail_cnt: u8,
        find_pass_fail_cnt: u8,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if u.uilock == 0 {
            return Ok(UILockUpdateOutcome::NotInitialized);
        }
        if u.uilock_failcnt >= 5 || u.uilock_find_pass_fail_cnt >= 5 {
            return Ok(UILockUpdateOutcome::TooManyFailures);
        }
        u.uilock_failcnt = fail_cnt;
        u.uilock_find_pass_fail_cnt = find_pass_fail_cnt;
        Ok(UILockUpdateOutcome::Success)
    }

    async fn ban_account(
        &self,
        account_serial: u32,
        period_hours: i32,
        kind: u8,
        reason: &str,
        writer: &str,
    ) -> Result<(), DbError> {
        self.bans.write().insert(
            account_serial,
            MockBan {
                period_hours,
                kind,
                reason: reason.to_owned(),
                writer: writer.to_owned(),
                start_date: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
            },
        );
        Ok(())
    }

    async fn unban_account(&self, account_serial: u32) -> Result<(), DbError> {
        self.bans.write().remove(&account_serial);
        Ok(())
    }

    async fn list_bans(&self) -> Result<Vec<BanRecordSummary>, DbError> {
        let users = self.users.read();
        let bans = self.bans.read();
        Ok(bans
            .iter()
            .map(|(&serial, b)| {
                let acc_id = users.values().find(|u| u.serial == serial).map(|u| u.id.clone());
                BanRecordSummary {
                    account_serial: serial,
                    account_id: acc_id,
                    period_hours: b.period_hours,
                    kind: b.kind,
                    reason: b.reason.clone(),
                    writer: b.writer.clone(),
                    start_date: b.start_date.clone(),
                }
            })
            .collect())
    }

    async fn search_accounts(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<AccountRecordSummary>, DbError> {
        let q = query.trim().to_ascii_lowercase();
        let bans = self.bans.read();
        let users = self.users.read();
        Ok(users
            .values()
            .filter(|u| q.is_empty() || u.id.to_ascii_lowercase().contains(&q) || u.serial.to_string().contains(&q))
            .take(limit)
            .map(|u| AccountRecordSummary {
                serial: u.serial,
                account_id: u.id.clone(),
                email: u.email.clone(),
                email_verified: u.email_verified,
                birth_date: u.birth_date.clone(),
                totp_enabled: u.totp_enabled,
                is_staff: u.is_staff,
                grade: u.grade,
                total_log_min: 0,
                last_login_ip: u.last_login_ip.clone(),
                last_login_time: u.last_login_time.clone(),
                is_banned: bans.contains_key(&u.serial),
            })
            .collect())
    }

    async fn create_player_account(
        &self,
        account_id: &str,
        password: &str,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        self.create_player_account_ex(account_id, password, None, is_adult, create_ip).await
    }

    async fn create_player_account_ex(
        &self,
        account_id: &str,
        password: &str,
        email: Option<&str>,
        is_adult: bool,
        _create_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        if account_id.is_empty()
            || account_id.len() > 12
            || !account_id.bytes().all(|b| b.is_ascii_alphanumeric())
        {
            return Err(DbError::InvalidInput(
                "Account ID must be 1..12 alphanumeric ASCII chars".into(),
            ));
        }
        validate_new_password(password)?;
        let email = email.map(str::trim).filter(|e| !e.is_empty());
        let key = account_id.to_ascii_lowercase();
        let mut users = self.users.write();
        if users.contains_key(&key) {
            return Err(DbError::AlreadyExists(account_id.to_owned()));
        }
        if let Some(em) = email {
            if users
                .values()
                .any(|u| u.email.as_deref().is_some_and(|e| e.eq_ignore_ascii_case(em)))
            {
                return Err(DbError::InvalidInput("Email is already in use".into()));
            }
        }
        let mut next = self.next_serial.write();
        let serial = *next;
        *next += 1;
        users.insert(
            key,
            MockUser {
                serial,
                id: account_id.to_owned(),
                password: password.to_owned(),
                is_staff: false,
                grade: 0,
                sub_grade: 0,
                billing_type: 1,
                free_premium: false,
                free_cash: false,
                cash_balance: 0,
                premium_end_at: None,
                is_adult,
                uilock: 0,
                uilock_pw: String::new(),
                uilock_failcnt: 0,
                uilock_hint_index: 0,
                uilock_hint_answer: String::new(),
                uilock_find_pass_fail_cnt: 0,
                last_login_ip: "0.0.0.0".into(),
                last_login_time: String::new(),
                email: email.map(str::to_owned),
                email_verified: false,
                birth_date: None,
                totp_enabled: false,
                totp_secret: None,
                totp_pending_secret: None,
                totp_last_step: None,
            },
        );
        Ok(serial)
    }

    async fn create_staff_account(
        &self,
        account_id: &str,
        password: &str,
        grade: u8,
        sub_grade: u8,
        _depart: &str,
        _real_name: &str,
    ) -> Result<u32, DbError> {
        let id = if account_id.starts_with('!') {
            account_id.to_owned()
        } else {
            format!("!{account_id}")
        };
        validate_new_password(password)?;
        let key = id.to_ascii_lowercase();
        let mut users = self.users.write();
        if users.contains_key(&key) {
            return Err(DbError::AlreadyExists(id));
        }
        let mut next = self.next_serial.write();
        let serial = 2_000_000_000 + *next;
        *next += 1;
        users.insert(
            key,
            MockUser {
                serial,
                id,
                password: password.to_owned(),
                is_staff: true,
                grade,
                sub_grade,
                billing_type: 2,
                free_premium: true,
                free_cash: true,
                cash_balance: 9_999_999,
                premium_end_at: None,
                is_adult: true,
                uilock: 0,
                uilock_pw: String::new(),
                uilock_failcnt: 0,
                uilock_hint_index: 0,
                uilock_hint_answer: String::new(),
                uilock_find_pass_fail_cnt: 0,
                last_login_ip: "0.0.0.0".into(),
                last_login_time: String::new(),
                email: None,
                email_verified: false,
                birth_date: None,
                totp_enabled: false,
                totp_secret: None,
                totp_pending_secret: None,
                totp_last_step: None,
            },
        );
        Ok(serial)
    }

    async fn change_password(&self, account_serial: u32, new_password: &str) -> Result<(), DbError> {
        validate_new_password(new_password)?;
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        u.password = new_password.to_owned();
        Ok(())
    }

    async fn get_billing_profile(&self, account_serial: u32) -> Result<BillingProfile, DbError> {
        let users = self.users.read();
        let Some(u) = users.values().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        Ok(BillingProfile {
            account_serial: u.serial,
            billing_type: u.billing_type,
            free_premium: u.free_premium,
            free_cash: u.free_cash,
            cash_balance: u.cash_balance,
            premium_end_at: u.premium_end_at.clone(),
            votes: 0,
        })
    }

    async fn list_cash_transactions(
        &self,
        account_serial: u32,
        limit: usize,
    ) -> Result<Vec<CashTransactionSummary>, DbError> {
        let txs = self.transactions.read();
        Ok(txs
            .iter()
            .rev()
            .filter(|(s, _)| *s == account_serial)
            .take(limit)
            .map(|(_, t)| t.clone())
            .collect())
    }

    async fn adjust_cash_balance(
        &self,
        account_serial: u32,
        tx_type: &str,
        delta: i64,
        reference_id: Option<&str>,
        character_name: Option<&str>,
        item_code: Option<&str>,
        world_name: Option<&str>,
    ) -> Result<i64, DbError> {
        if let Some(r) = reference_id {
            let txs = self.transactions.read();
            if let Some((_, existing)) = txs.iter().find(|(_, t)| t.reference_id.as_deref() == Some(r)) {
                return Ok(existing.balance_after);
            }
        }
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        if u.free_cash && delta < 0 {
            return Ok(u.cash_balance);
        }
        let next_bal = u.cash_balance.checked_add(delta).ok_or_else(|| DbError::InvalidInput("Cash overflow".into()))?;
        if next_bal < 0 {
            return Err(DbError::InsufficientFunds {
                current: u.cash_balance,
                required: delta.unsigned_abs() as i64,
            });
        }
        u.cash_balance = next_bal;
        let mut nid = self.next_tx_id.write();
        let id = *nid;
        *nid += 1;
        self.transactions.write().push((
            account_serial,
            CashTransactionSummary {
                id,
                tx_type: tx_type.to_owned(),
                amount: delta,
                balance_after: next_bal,
                reference_id: reference_id.map(str::to_owned),
                character_name: character_name.map(str::to_owned),
                item_code: item_code.map(str::to_owned),
                world_name: world_name.map(str::to_owned),
                created_at: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
            },
        ));
        Ok(next_bal)
    }

    async fn activate_premium(
        &self,
        account_serial: u32,
        days: i32,
    ) -> Result<BillingProfile, DbError> {
        if days <= 0 {
            return Err(DbError::InvalidInput("days must be > 0".into()));
        }
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        u.billing_type = 2;
        u.premium_end_at = Some((Utc::now() + Duration::days(i64::from(days))).format("%Y-%m-%d %H:%M:%S").to_string());
        Ok(BillingProfile {
            account_serial: u.serial,
            billing_type: u.billing_type,
            free_premium: u.free_premium,
            free_cash: u.free_cash,
            cash_balance: u.cash_balance,
            premium_end_at: u.premium_end_at.clone(),
            votes: 0,
        })
    }

    async fn resolve_account(&self, target: &str) -> Result<Option<ResolvedAccountProfile>, DbError> {
        let t = target.trim();
        if t.is_empty() {
            return Ok(None);
        }
        let parsed_serial = t.parse::<u32>().ok();
        let users = self.users.read();
        let bans = self.bans.read();
        // Same priority as the PostgreSQL repository: account ID, then serial, then email.
        let found = users
            .values()
            .find(|u| u.id.eq_ignore_ascii_case(t))
            .or_else(|| users.values().find(|u| parsed_serial == Some(u.serial)))
            .or_else(|| {
                users
                    .values()
                    .find(|u| u.email.as_deref().is_some_and(|e| e.eq_ignore_ascii_case(t)))
            });
        Ok(found.map(|u| mock_profile(u, bans.get(&u.serial))))
    }

    async fn find_account_by_id(
        &self,
        account_id: &str,
    ) -> Result<Option<ResolvedAccountProfile>, DbError> {
        let users = self.users.read();
        let bans = self.bans.read();
        Ok(users
            .get(&account_id.trim().to_ascii_lowercase())
            .map(|u| mock_profile(u, bans.get(&u.serial))))
    }

    async fn email_in_use(&self, email: &str, except_serial: Option<u32>) -> Result<bool, DbError> {
        let t = email.trim();
        Ok(self.users.read().values().any(|u| {
            Some(u.serial) != except_serial
                && u.email.as_deref().is_some_and(|e| e.eq_ignore_ascii_case(t))
        }))
    }

    async fn reset_uilock(&self, account_serial: u32) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.uilock = 0;
            u.uilock_pw.clear();
            u.uilock_failcnt = 0;
            u.uilock_hint_index = 0;
            u.uilock_hint_answer.clear();
            u.uilock_find_pass_fail_cnt = 0;
        }
        Ok(())
    }

    async fn change_password_verified(
        &self,
        account_id: &str,
        old_password: &str,
        new_password: &str,
    ) -> Result<u32, DbError> {
        validate_new_password(new_password)?;
        let key = account_id.trim().to_ascii_lowercase();
        let mut users = self.users.write();
        let Some(u) = users.get_mut(&key) else {
            return Err(DbError::NotFound(account_id.to_owned()));
        };
        if !constant_time_eq(u.password.as_bytes(), old_password.as_bytes()) {
            return Err(DbError::InvalidInput("Current password is incorrect".into()));
        }
        u.password = new_password.to_owned();
        Ok(u.serial)
    }

    async fn list_session_logs(
        &self,
        _query: &str,
        _limit: usize,
    ) -> Result<Vec<SessionLogRecord>, DbError> {
        Ok(Vec::new())
    }

    async fn list_ban_history(
        &self,
        _query: &str,
        _limit: usize,
    ) -> Result<Vec<BanHistoryRecord>, DbError> {
        Ok(Vec::new())
    }

    async fn list_push_close_logs(&self, _limit: usize) -> Result<Vec<PushCloseLogRecord>, DbError> {
        Ok(Vec::new())
    }

    async fn list_population_logs(&self, limit: usize) -> Result<Vec<PopulationLogRecord>, DbError> {
        let logs = self.population_logs.read();
        Ok(logs.iter().rev().take(limit.clamp(1, 200)).cloned().collect())
    }

    async fn record_population_snapshot(
        &self,
        world_name: &str,
        bellato: u32,
        cora: u32,
        accretia: u32,
    ) -> Result<(), DbError> {
        let mut nid = self.next_pop_id.write();
        let id = *nid;
        *nid += 1;
        let total = bellato.saturating_add(cora).saturating_add(accretia) as i32;
        self.population_logs.write().push(PopulationLogRecord {
            id,
            recorded_at: Utc::now().format("%Y-%m-%d %H:%M:%S").to_string(),
            world_name: world_name.to_owned(),
            avg_users: total,
            max_users: total,
            bellato: bellato as i32,
            cora: cora as i32,
            accretia: accretia as i32,
        });
        Ok(())
    }

    async fn list_db_ip_blocks(&self) -> Result<Vec<DbIpBlockRecord>, DbError> {
        let now = Utc::now();
        let blocks = self.db_ip_blocks.read();
        Ok(blocks
            .iter()
            .rev()
            .filter(|b| b.expires_at.map_or(true, |exp| exp > now))
            .map(|b| DbIpBlockRecord {
                id: b.id,
                ip_cidr: b.network.to_string(),
                reason: b.reason.clone(),
                expires_at: b
                    .expires_at
                    .map(|e| e.format("%Y-%m-%d %H:%M:%S").to_string()),
                created_at: b.created_at.clone(),
            })
            .collect())
    }

    async fn upsert_db_ip_block(
        &self,
        ip_cidr: &str,
        reason: &str,
        expires_hours: Option<i32>,
    ) -> Result<DbIpBlockRecord, DbError> {
        let net: IpNet = ip_cidr
            .trim()
            .parse::<IpNet>()
            .or_else(|_| ip_cidr.trim().parse::<IpAddr>().map(IpNet::from))
            .map_err(|_| DbError::InvalidInput("Invalid IP or CIDR".into()))?;
        let expires_at = expires_hours
            .filter(|&h| h > 0)
            .map(|h| Utc::now() + Duration::hours(i64::from(h)));

        let mut blocks = self.db_ip_blocks.write();
        if let Some(existing) = blocks.iter_mut().find(|b| b.network == net) {
            existing.reason = reason.trim().to_owned();
            existing.expires_at = expires_at;
            return Ok(DbIpBlockRecord {
                id: existing.id,
                ip_cidr: existing.network.to_string(),
                reason: existing.reason.clone(),
                expires_at: existing
                    .expires_at
                    .map(|e| e.format("%Y-%m-%d %H:%M:%S").to_string()),
                created_at: existing.created_at.clone(),
            });
        }

        let mut nid = self.next_block_id.write();
        let id = *nid;
        *nid += 1;
        let created_at = Utc::now().format("%Y-%m-%d %H:%M:%S").to_string();
        let block = MockDbIpBlock {
            id,
            network: net,
            reason: reason.trim().to_owned(),
            expires_at,
            created_at: created_at.clone(),
        };
        let dto = DbIpBlockRecord {
            id: block.id,
            ip_cidr: block.network.to_string(),
            reason: block.reason.clone(),
            expires_at: block
                .expires_at
                .map(|e| e.format("%Y-%m-%d %H:%M:%S").to_string()),
            created_at,
        };
        blocks.push(block);
        Ok(dto)
    }

    async fn remove_db_ip_block(&self, ip_cidr: &str) -> Result<bool, DbError> {
        let net: IpNet = ip_cidr
            .trim()
            .parse::<IpNet>()
            .or_else(|_| ip_cidr.trim().parse::<IpAddr>().map(IpNet::from))
            .map_err(|_| DbError::InvalidInput("Invalid IP or CIDR".into()))?;
        let mut blocks = self.db_ip_blocks.write();
        let before = blocks.len();
        blocks.retain(|b| b.network != net);
        Ok(blocks.len() < before)
    }

    async fn reset_uilock_verified(
        &self,
        account_id: &str,
        password: &str,
        _client_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        let key = account_id.trim().to_ascii_lowercase();
        let mut users = self.users.write();
        let Some(u) = users.get_mut(&key) else {
            return Err(DbError::NotFound(account_id.to_owned()));
        };
        if !constant_time_eq(u.password.as_bytes(), password.as_bytes()) {
            return Err(DbError::InvalidInput("Current password is incorrect".into()));
        }
        u.uilock = 0;
        u.uilock_pw.clear();
        u.uilock_failcnt = 0;
        u.uilock_hint_index = 0;
        u.uilock_hint_answer.clear();
        u.uilock_find_pass_fail_cnt = 0;
        Ok(u.serial)
    }

    async fn create_player_account_v2(
        &self,
        account_id: &str,
        password: &str,
        email: Option<&str>,
        birth_date: Option<&str>,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        let bday = birth_date
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(|s| {
                chrono::NaiveDate::parse_from_str(s, "%Y-%m-%d")
                    .map_err(|_| DbError::InvalidInput("birth_date must be YYYY-MM-DD".into()))
                    .map(|d| d.format("%Y-%m-%d").to_string())
            })
            .transpose()?;
        let serial = self
            .create_player_account_ex(account_id, password, email, is_adult, create_ip)
            .await?;
        if let Some(d) = bday {
            if let Some(u) = self.users.write().values_mut().find(|u| u.serial == serial) {
                u.birth_date = Some(d);
            }
        }
        Ok(serial)
    }

    async fn create_account_token(
        &self,
        account_serial: u32,
        purpose: &str,
        token_hash: &str,
        target_email: Option<&str>,
        ttl_mins: i64,
        _client_ip: Ipv4Addr,
    ) -> Result<(), DbError> {
        let mut tokens = self.tokens.write();
        for t in tokens.iter_mut() {
            if t.account_serial == account_serial && t.purpose == purpose && !t.consumed {
                t.consumed = true;
            }
        }
        tokens.push(MockToken {
            account_serial,
            purpose: purpose.to_owned(),
            token_hash: token_hash.to_owned(),
            target_email: target_email.map(str::to_owned),
            expires_at: Utc::now() + Duration::minutes(ttl_mins.max(1)),
            consumed: false,
            attempts: 0,
        });
        Ok(())
    }

    async fn consume_account_token(
        &self,
        account_serial: u32,
        purpose: &str,
        token_hash: &str,
    ) -> Result<Option<Option<String>>, DbError> {
        let now = Utc::now();
        let mut tokens = self.tokens.write();
        let Some(t) = tokens.iter_mut().rev().find(|t| {
            t.account_serial == account_serial
                && t.purpose == purpose
                && !t.consumed
                && t.expires_at > now
        }) else {
            return Ok(None);
        };
        if t.attempts < MAX_TOKEN_ATTEMPTS
            && constant_time_eq(t.token_hash.as_bytes(), token_hash.as_bytes())
        {
            t.consumed = true;
            return Ok(Some(t.target_email.clone()));
        }
        t.attempts += 1;
        if t.attempts >= MAX_TOKEN_ATTEMPTS {
            t.consumed = true;
        }
        Ok(None)
    }

    async fn revoke_account_tokens(&self, account_serial: u32, purpose: &str) -> Result<(), DbError> {
        let mut tokens = self.tokens.write();
        for t in tokens.iter_mut() {
            if t.account_serial == account_serial && t.purpose == purpose && !t.consumed {
                t.consumed = true;
            }
        }
        Ok(())
    }

    async fn mark_email_verified(&self, account_serial: u32) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.email_verified = true;
        }
        Ok(())
    }

    async fn update_email_verified(
        &self,
        account_serial: u32,
        new_email: &str,
    ) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.email = Some(new_email.trim().to_owned());
            u.email_verified = true;
        }
        Ok(())
    }

    async fn set_birth_date(&self, account_serial: u32, birth_date: &str) -> Result<(), DbError> {
        let d = chrono::NaiveDate::parse_from_str(birth_date.trim(), "%Y-%m-%d")
            .map_err(|_| DbError::InvalidInput("birth_date must be YYYY-MM-DD".into()))?;
        let today = Utc::now().date_naive();
        let is_adult = today.years_since(d).unwrap_or(0) >= 18;
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.birth_date = Some(d.format("%Y-%m-%d").to_string());
            u.is_adult = is_adult;
        }
        Ok(())
    }

    async fn admin_update_profile(
        &self,
        account_serial: u32,
        email: Option<&str>,
        email_verified: Option<bool>,
        birth_date: Option<&str>,
    ) -> Result<(), DbError> {
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        if let Some(em) = email {
            let t = em.trim();
            u.email = if t.is_empty() { None } else { Some(t.to_owned()) };
        }
        if let Some(ver) = email_verified {
            u.email_verified = ver;
        }
        if let Some(b) = birth_date {
            let t = b.trim();
            if t.is_empty() {
                u.birth_date = None;
            } else {
                let d = chrono::NaiveDate::parse_from_str(t, "%Y-%m-%d")
                    .map_err(|_| DbError::InvalidInput("birth_date must be YYYY-MM-DD".into()))?;
                u.birth_date = Some(d.format("%Y-%m-%d").to_string());
            }
        }
        Ok(())
    }

    async fn set_totp_pending(&self, account_serial: u32, secret_b32: &str) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.totp_pending_secret = Some(secret_b32.to_owned());
        }
        Ok(())
    }

    async fn enable_totp(
        &self,
        account_serial: u32,
        secret_b32: &str,
        backup_code_hashes: &[String],
    ) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.totp_secret = Some(secret_b32.to_owned());
            u.totp_pending_secret = None;
            u.totp_enabled = true;
            u.totp_last_step = None;
        }
        self.backup_codes.write().insert(
            account_serial,
            backup_code_hashes.iter().map(|h| (h.clone(), false)).collect(),
        );
        Ok(())
    }

    async fn disable_totp(&self, account_serial: u32) -> Result<(), DbError> {
        if let Some(u) = self.users.write().values_mut().find(|u| u.serial == account_serial) {
            u.totp_secret = None;
            u.totp_pending_secret = None;
            u.totp_enabled = false;
            u.totp_last_step = None;
        }
        self.backup_codes.write().remove(&account_serial);
        Ok(())
    }

    async fn consume_backup_code(
        &self,
        account_serial: u32,
        code_hash: &str,
    ) -> Result<bool, DbError> {
        let mut map = self.backup_codes.write();
        let Some(list) = map.get_mut(&account_serial) else {
            return Ok(false);
        };
        if let Some(entry) = list.iter_mut().find(|(h, used)| !*used && h == code_hash) {
            entry.1 = true;
            return Ok(true);
        }
        Ok(false)
    }

    async fn get_totp_state(
        &self,
        account_serial: u32,
    ) -> Result<(bool, Option<String>, Option<String>), DbError> {
        let users = self.users.read();
        let Some(u) = users.values().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        Ok((u.totp_enabled, u.totp_secret.clone(), u.totp_pending_secret.clone()))
    }

    async fn record_totp_step_if_newer(&self, account_serial: u32, step: u64) -> Result<bool, DbError> {
        let mut users = self.users.write();
        let Some(u) = users.values_mut().find(|u| u.serial == account_serial) else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        if u.totp_last_step.is_some_and(|last| last >= step) {
            return Ok(false);
        }
        u.totp_last_step = Some(step);
        Ok(true)
    }
}
