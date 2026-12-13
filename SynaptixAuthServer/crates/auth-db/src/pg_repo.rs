//! Pure-Rust PostgreSQL (`sqlx`) implementation of `AuthRepository`.

use std::net::Ipv4Addr;
use std::time::Duration;

use async_trait::async_trait;
use auth_config::DatabaseSection;
use auth_crypto::password::{hash_password, verify_password};
use chrono::{DateTime, Utc};
use sqlx::postgres::{PgConnectOptions, PgPoolOptions, PgSslMode};
use sqlx::{PgPool, Row};
use zeroize::Zeroizing;

use crate::repo::{
    AccountRecordSummary, AuthOutcome, AuthRepository, AuthenticatedAccount, BanHistoryRecord,
    BanRecordSummary, BillingProfile, CashTransactionSummary, DbError, DbHealth, DbIpBlockRecord,
    validate_new_password, LegacyAccountImport, PopulationLogRecord, PushCloseLogRecord,
    ResolvedAccountProfile, SessionLogRecord, UILockUpdateOutcome, MAX_TOKEN_ATTEMPTS,
};

const MIGRATIONS: [(i32, &str); 6] = [
    (1, include_str!("../migrations/0001_synaptix_auth.sql")),
    (2, include_str!("../migrations/0002_security_hardening.sql")),
    (3, include_str!("../migrations/0003_ip_blocklist_expires.sql")),
    (4, include_str!("../migrations/0004_account_identity_2fa.sql")),
    (5, include_str!("../migrations/0005_token_attempts_email_unique.sql")),
    (6, include_str!("../migrations/0006_security_hardening_v2.sql")),
];

const PROFILE_SELECT: &str = "SELECT
                a.serial,
                a.account_id,
                a.email,
                (a.email_verified_at IS NOT NULL) AS email_verified,
                TO_CHAR(a.birth_date, 'YYYY-MM-DD') AS birth_date,
                a.totp_enabled,
                a.is_staff,
                a.grade,
                a.sub_grade,
                a.total_log_min,
                COALESCE(HOST(a.last_login_ip), '0.0.0.0') AS last_ip,
                COALESCE(TO_CHAR(a.last_login_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS'), '') AS last_login,
                (bn.account_serial IS NOT NULL) AS is_banned,
                bn.reason AS ban_reason,
                COALESCE(b.billing_type, 1::smallint) AS billing_type,
                COALESCE(b.free_premium, FALSE) AS free_premium,
                COALESCE(b.free_cash, FALSE) AS free_cash,
                COALESCE(b.cash_balance, 0::bigint) AS cash_balance,
                TO_CHAR(b.premium_end_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS premium_end_at,
                COALESCE(b.votes, 0::int) AS votes
             FROM accounts a
             LEFT JOIN account_billing b ON b.account_serial = a.serial
             LEFT JOIN account_bans bn ON bn.account_serial = a.serial";

fn map_profile(r: &sqlx::postgres::PgRow) -> ResolvedAccountProfile {
    let serial = r.get::<i64, _>("serial") as u32;
    ResolvedAccountProfile {
        serial,
        account_id: r.get("account_id"),
        email: r.get("email"),
        email_verified: r.get("email_verified"),
        birth_date: r.get("birth_date"),
        totp_enabled: r.get("totp_enabled"),
        is_staff: r.get("is_staff"),
        grade: r.get::<i16, _>("grade").clamp(0, 255) as u8,
        sub_grade: r.get::<i16, _>("sub_grade").clamp(0, 255) as u8,
        total_log_min: r.get::<i32, _>("total_log_min").max(0) as u32,
        last_login_ip: r.get("last_ip"),
        last_login_time: r.get("last_login"),
        is_banned: r.get("is_banned"),
        ban_reason: r.get("ban_reason"),
        billing: BillingProfile {
            account_serial: serial,
            billing_type: r.get("billing_type"),
            free_premium: r.get("free_premium"),
            free_cash: r.get("free_cash"),
            cash_balance: r.get("cash_balance"),
            premium_end_at: r.get("premium_end_at"),
            votes: r.get("votes"),
        },
    }
}

/// Argon2id is CPU- and memory-heavy; keep it off the async worker threads.
async fn hash_blocking(password: &str) -> Result<String, DbError> {
    let pw = Zeroizing::new(password.to_owned());
    tokio::task::spawn_blocking(move || hash_password(&pw))
        .await
        .map_err(|e| DbError::Crypto(e.to_string()))?
        .map_err(|e| DbError::Crypto(e.to_string()))
}

async fn verify_blocking(password: &str, phc_hash: &str) -> bool {
    let pw = Zeroizing::new(password.to_owned());
    let hash = phc_hash.to_owned();
    tokio::task::spawn_blocking(move || verify_password(&pw, &hash))
        .await
        .unwrap_or(false)
}

async fn dummy_verify_blocking(password: &str) {
    let pw = Zeroizing::new(password.to_owned());
    let _ = tokio::task::spawn_blocking(move || auth_crypto::password::dummy_verify(&pw)).await;
}

pub struct PgAuthRepository {
    pool: PgPool,
}

impl PgAuthRepository {
    pub async fn connect(cfg: &DatabaseSection) -> Result<Self, DbError> {
        let ssl_mode = match cfg.ssl_mode.trim().to_ascii_lowercase().as_str() {
            "disable" => PgSslMode::Disable,
            "allow" => PgSslMode::Allow,
            "require" => PgSslMode::Require,
            _ => PgSslMode::Prefer,
        };

        let opts = PgConnectOptions::new()
            .host(&cfg.host)
            .port(cfg.port)
            .database(&cfg.database)
            .username(&cfg.username)
            .password(&cfg.password)
            .ssl_mode(ssl_mode);

        let pool = PgPoolOptions::new()
            .max_connections(cfg.pool_max_size.max(2))
            .acquire_timeout(Duration::from_secs(10))
            .connect_with(opts)
            .await?;

        if cfg.auto_migrate {
            sqlx::raw_sql(
                "CREATE TABLE IF NOT EXISTS schema_migrations (
                    version INT PRIMARY KEY,
                    applied_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
                 )",
            )
            .execute(&pool)
            .await?;
            for (version, sql) in MIGRATIONS {
                let applied = sqlx::query_scalar::<_, i32>(
                    "SELECT 1 FROM schema_migrations WHERE version = $1",
                )
                .bind(version)
                .fetch_optional(&pool)
                .await?
                .is_some();
                if applied {
                    continue;
                }
                sqlx::raw_sql(sql).execute(&pool).await?;
                sqlx::query("INSERT INTO schema_migrations (version) VALUES ($1) ON CONFLICT DO NOTHING")
                    .bind(version)
                    .execute(&pool)
                    .await?;
                tracing::info!("Applied database migration {version:04}");
            }
        }

        Ok(Self { pool })
    }

    pub fn pool(&self) -> &PgPool {
        &self.pool
    }

    /// Imports or updates a legacy account preserving its original `serial` and hashing its password with Argon2id.
    pub async fn import_legacy_account(&self, item: &LegacyAccountImport) -> Result<(), DbError> {
        let pw_hash = hash_blocking(&item.password_plain).await?;
        let serial_i64 = i64::from(item.serial);

        let mut tx = self.pool.begin().await?;

        sqlx::query(
            "INSERT INTO accounts (
                serial, account_id, password_hash, email, is_staff, grade, sub_grade,
                depart, real_name, is_adult, staff_expires_at
             ) VALUES (
                $1, $2, $3, $4, $5, $6, $7,
                $8, $9, $10, $11::timestamptz
             )
             ON CONFLICT (serial) DO UPDATE SET
                account_id = EXCLUDED.account_id,
                password_hash = EXCLUDED.password_hash,
                email = EXCLUDED.email,
                is_staff = EXCLUDED.is_staff,
                grade = EXCLUDED.grade,
                sub_grade = EXCLUDED.sub_grade,
                depart = EXCLUDED.depart,
                real_name = EXCLUDED.real_name,
                is_adult = EXCLUDED.is_adult,
                staff_expires_at = COALESCE(EXCLUDED.staff_expires_at, accounts.staff_expires_at)",
        )
        .bind(serial_i64)
        .bind(&item.account_id)
        .bind(&pw_hash)
        .bind(&item.email)
        .bind(item.is_staff)
        .bind(i16::from(item.grade))
        .bind(i16::from(item.sub_grade))
        .bind(&item.depart)
        .bind(&item.real_name)
        .bind(item.is_adult)
        .bind(&item.staff_expires_at)
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO account_billing (
                account_serial, billing_type, premium_end_at, free_premium, free_cash, cash_balance
             ) VALUES ($1, $2, $3::timestamptz, $4, $5, $6)
             ON CONFLICT (account_serial) DO UPDATE SET
                billing_type = EXCLUDED.billing_type,
                premium_end_at = COALESCE(EXCLUDED.premium_end_at, account_billing.premium_end_at),
                free_premium = EXCLUDED.free_premium,
                free_cash = EXCLUDED.free_cash,
                cash_balance = EXCLUDED.cash_balance,
                updated_at = NOW()",
        )
        .bind(serial_i64)
        .bind(item.billing_type.max(1))
        .bind(&item.premium_end_at)
        .bind(item.free_premium)
        .bind(item.free_cash)
        .bind(item.cash_balance.max(0))
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO account_uilock (account_serial) VALUES ($1) ON CONFLICT (account_serial) DO NOTHING",
        )
        .bind(serial_i64)
        .execute(&mut *tx)
        .await?;

        tx.commit().await?;
        Ok(())
    }

    /// Synchronizes `player_serial_seq` and `staff_serial_seq` after bulk legacy imports.
    pub async fn sync_sequences(&self) -> Result<(), DbError> {
        sqlx::query(
            "SELECT setval('player_serial_seq', GREATEST(COALESCE((SELECT MAX(serial) FROM accounts WHERE serial < 2000000000), 0), 1), COALESCE((SELECT MAX(serial) FROM accounts WHERE serial < 2000000000), 0) > 0)",
        )
        .execute(&self.pool)
        .await?;

        sqlx::query(
            "SELECT setval('staff_serial_seq', GREATEST(COALESCE((SELECT MAX(serial) FROM accounts WHERE serial >= 2000000000), 1999999999), 2000000000), COALESCE((SELECT MAX(serial) FROM accounts WHERE serial >= 2000000000), 0) >= 2000000000)",
        )
        .execute(&self.pool)
        .await?;

        Ok(())
    }
}

fn valid_account_id(s: &str) -> bool {
    !s.is_empty() && s.len() <= 12 && s.bytes().all(|b| b.is_ascii_alphanumeric())
}


#[async_trait]
impl AuthRepository for PgAuthRepository {
    async fn health(&self) -> DbHealth {
        match sqlx::query_scalar::<_, i32>("SELECT 1")
            .fetch_one(&self.pool)
            .await
        {
            Ok(_) => DbHealth {
                user_db_ok: true,
                billing_db_ok: true,
                mode: "postgresql".into(),
                last_error: None,
            },
            Err(e) => DbHealth {
                user_db_ok: false,
                billing_db_ok: false,
                mode: "postgresql".into(),
                last_error: Some(e.to_string()),
            },
        }
    }

    async fn authenticate(
        &self,
        account_id: &str,
        password: &str,
        client_ip: Ipv4Addr,
    ) -> Result<AuthOutcome, DbError> {
        let row = sqlx::query(
            "SELECT
                a.serial,
                a.account_id,
                a.password_hash,
                a.is_staff,
                a.grade,
                a.sub_grade,
                a.is_adult,
                a.staff_expires_at,
                a.total_log_min,
                a.totp_enabled,
                a.totp_secret,
                COALESCE(b.billing_type, 1::smallint) AS billing_type,
                b.premium_end_at,
                COALESCE(b.free_premium, FALSE) AS free_premium,
                COALESCE(b.cash_balance, 0::bigint) AS cash_balance,
                COALESCE(u.enabled, FALSE) AS uilock_enabled,
                COALESCE(u.uilock_pw, '') AS uilock_pw,
                COALESCE(u.fail_cnt, 0::smallint) AS uilock_fail_cnt,
                COALESCE(u.hint_index, 0::smallint) AS uilock_hint_index,
                COALESCE(u.hint_answer, '') AS uilock_hint_answer,
                COALESCE(u.find_pass_fail_cnt, 0::smallint) AS uilock_find_pass_fail_cnt
             FROM accounts a
             LEFT JOIN account_billing b ON b.account_serial = a.serial
             LEFT JOIN account_uilock u ON u.account_serial = a.serial
             WHERE LOWER(a.account_id) = LOWER($1)",
        )
        .bind(account_id)
        .fetch_optional(&self.pool)
        .await?;

        let Some(row) = row else {
            dummy_verify_blocking(password).await;
            return Ok(AuthOutcome::Unregistered);
        };

        let serial_i64: i64 = row.get("serial");
        let serial = serial_i64 as u32;
        let db_account_id: String = row.get("account_id");
        let password_hash: String = row.get("password_hash");
        let is_staff: bool = row.get("is_staff");
        let grade: i16 = row.get("grade");
        let sub_grade: i16 = row.get("sub_grade");
        let is_adult: bool = row.get("is_adult");
        let staff_expires_at: Option<DateTime<Utc>> = row.get("staff_expires_at");
        let total_log_min: i32 = row.get("total_log_min");

        if !verify_blocking(password, &password_hash).await {
            let _ = sqlx::query(
                "UPDATE accounts SET login_failure_cnt = LEAST(login_failure_cnt + 1, 32767) WHERE serial = $1",
            )
            .bind(serial_i64)
            .execute(&self.pool)
            .await;
            return Ok(AuthOutcome::WrongPassword);
        }

        if is_staff {
            if let Some(exp) = staff_expires_at {
                if exp <= Utc::now() {
                    return Ok(AuthOutcome::StaffExpired);
                }
            }
            if grade <= 0 {
                return Ok(AuthOutcome::Unregistered);
            }
        }

        let mut chat_lock = false;
        if let Some(ban_row) = sqlx::query(
            "SELECT period_hours, kind, reason, started_at FROM account_bans WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .fetch_optional(&self.pool)
        .await?
        {
            let period_hours: i32 = ban_row.get("period_hours");
            let kind: i16 = ban_row.get("kind");
            let reason: String = ban_row.get("reason");
            let started_at: DateTime<Utc> = ban_row.get("started_at");
            let expired = period_hours != 999
                && period_hours >= 0
                && (started_at + chrono::Duration::hours(i64::from(period_hours))) <= Utc::now();

            if expired {
                let _ = sqlx::query("DELETE FROM account_bans WHERE account_serial = $1")
                    .bind(serial_i64)
                    .execute(&self.pool)
                    .await;
            } else if kind == 0 {
                return Ok(AuthOutcome::Banned {
                    reason: if reason.is_empty() {
                        "Blocked Account".into()
                    } else {
                        reason
                    },
                });
            } else {
                chat_lock = true;
            }
        }

        let db_billing_type: i16 = row.get("billing_type");
        let free_premium: bool = row.get("free_premium");
        let premium_end_at: Option<DateTime<Utc>> = row.get("premium_end_at");
        let cash_balance: i64 = row.get("cash_balance");

        let effective_billing = if is_staff || free_premium {
            2
        } else if let Some(end_at) = premium_end_at {
            if end_at > Utc::now() {
                2
            } else {
                if db_billing_type == 2 {
                    let _ = sqlx::query(
                        "UPDATE account_billing SET billing_type = 1, updated_at = NOW() WHERE account_serial = $1",
                    )
                    .bind(serial_i64)
                    .execute(&self.pool)
                    .await;
                }
                1
            }
        } else {
            db_billing_type.max(1)
        };

        let ip_str = client_ip.to_string();
        // Explicit UTC offset: this string is later cast with `::timestamptz`, which
        // would otherwise be read in the database session's time zone.
        let now_str = Utc::now().format("%Y-%m-%d %H:%M:%S+00").to_string();
        let _ = sqlx::query(
            "UPDATE accounts SET last_login_ip = CAST($2 AS INET), last_login_at = NOW(), login_failure_cnt = 0 WHERE serial = $1",
        )
        .bind(serial_i64)
        .bind(&ip_str)
        .execute(&self.pool)
        .await;

        let uilock_enabled: bool = row.get("uilock_enabled");
        let uilock_pw: String = row.get("uilock_pw");
        let uilock_fail_cnt: i16 = row.get("uilock_fail_cnt");
        let uilock_hint_index: i16 = row.get("uilock_hint_index");
        let uilock_hint_answer: String = row.get("uilock_hint_answer");
        let uilock_find_pass_fail_cnt: i16 = row.get("uilock_find_pass_fail_cnt");

        Ok(AuthOutcome::Success(AuthenticatedAccount {
            account_id: db_account_id,
            account_serial: serial,
            user_code: if is_staff { 1 } else { 0 },
            user_dgr: grade.clamp(0, 255) as u8,
            sub_dgr: sub_grade.clamp(0, 255) as u8,
            chat_lock,
            billing_type: effective_billing,
            remain_time: 255,
            is_adult,
            total_log_min: total_log_min.max(0) as u32,
            login_time_str: now_str,
            uilock: u8::from(uilock_enabled),
            uilock_pw,
            uilock_failcnt: uilock_fail_cnt.clamp(0, 255) as u8,
            uilock_hint_index: uilock_hint_index.clamp(0, 255) as u8,
            uilock_hint_answer,
            uilock_find_pass_fail_cnt: uilock_find_pass_fail_cnt.clamp(0, 255) as u8,
            password_plain: Zeroizing::new(password.to_owned()),
            cash_balance,
            totp_enabled: row.get("totp_enabled"),
            totp_secret: row.get("totp_secret"),
        }))
    }

    async fn is_db_ip_blocked(&self, ip: Ipv4Addr) -> Result<bool, DbError> {
        let ip_str = ip.to_string();
        let hit = sqlx::query_scalar::<_, i32>(
            "SELECT 1 FROM ip_blocklist
             WHERE network >>= CAST($1 AS INET)
               AND (expires_at IS NULL OR expires_at > NOW())
             LIMIT 1",
        )
        .bind(&ip_str)
        .fetch_optional(&self.pool)
        .await?;
        Ok(hit.is_some())
    }

    async fn set_user_online_state(&self, account_serial: u32, online: bool) -> Result<(), DbError> {
        let state: i16 = i16::from(online);
        sqlx::query("UPDATE accounts SET online_state = $2 WHERE serial = $1")
            .bind(i64::from(account_serial))
            .bind(state)
            .execute(&self.pool)
            .await?;
        Ok(())
    }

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
    ) -> Result<(), DbError> {
        let serial_i64 = i64::from(account_serial);
        let ip_str = ip.to_string();
        let login_opt = if login_time.trim().is_empty() {
            None
        } else {
            Some(login_time)
        };

        let _ = sqlx::query(
            "UPDATE accounts
             SET last_logoff_at = NOW(),
                 online_state = 0,
                 total_log_min = total_log_min + CASE
                     WHEN $2::timestamptz IS NOT NULL THEN GREATEST(0, FLOOR(EXTRACT(EPOCH FROM (NOW() - $2::timestamptz)) / 60))::int
                     ELSE 0
                 END
             WHERE serial = $1",
        )
        .bind(serial_i64)
        .bind(login_opt)
        .execute(&self.pool)
        .await;

        let _ = sqlx::query(
            "INSERT INTO session_logs (
                account_serial, account_id, world_code, billing_type, char_level, char_serial, client_ip, logged_in_at
             ) VALUES (
                $1, $2, $3, $4, $5, $6, CAST($7 AS INET), $8::timestamptz
             )",
        )
        .bind(serial_i64)
        .bind(account_id)
        .bind(i16::from(world_code))
        .bind(billing_type)
        .bind(i16::from(level))
        .bind(i64::from(char_serial))
        .bind(&ip_str)
        .bind(login_opt)
        .execute(&self.pool)
        .await;

        Ok(())
    }

    async fn log_push_close(
        &self,
        account_serial: u32,
        account_id: &str,
        push_ip: Ipv4Addr,
        close_ip: Ipv4Addr,
    ) -> Result<(), DbError> {
        let _ = sqlx::query(
            "INSERT INTO push_close_logs (account_serial, account_id, push_ip, close_ip)
             VALUES ($1, $2, CAST($3 AS INET), CAST($4 AS INET))",
        )
        .bind(i64::from(account_serial))
        .bind(account_id)
        .bind(push_ip.to_string())
        .bind(close_ip.to_string())
        .execute(&self.pool)
        .await;
        Ok(())
    }

    async fn log_world_state(&self, world_code: u8, online: bool) -> Result<(), DbError> {
        let _ = sqlx::query(
            "INSERT INTO world_servers (code, name, is_online, last_update)
             VALUES ($1, $2, $3, NOW())
             ON CONFLICT (code) DO UPDATE SET is_online = EXCLUDED.is_online, last_update = NOW()",
        )
        .bind(i16::from(world_code))
        .bind(format!("World {world_code}"))
        .bind(online)
        .execute(&self.pool)
        .await;
        Ok(())
    }

    async fn log_population(
        &self,
        avg_users: u32,
        max_users: u32,
        bellato: u32,
        cora: u32,
        accretia: u32,
        world_name: &str,
    ) -> Result<(), DbError> {
        let _ = sqlx::query(
            "INSERT INTO population_logs (world_name, avg_users, max_users, bellato, cora, accretia)
             VALUES ($1, $2, $3, $4, $5, $6)",
        )
        .bind(world_name)
        .bind(avg_users as i32)
        .bind(max_users as i32)
        .bind(bellato as i32)
        .bind(cora as i32)
        .bind(accretia as i32)
        .execute(&self.pool)
        .await;
        Ok(())
    }

    async fn uilock_init(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;
        let row = sqlx::query("SELECT enabled FROM account_uilock WHERE account_serial = $1 FOR UPDATE")
            .bind(serial_i64)
            .fetch_optional(&mut *tx)
            .await?;
        let Some(row) = row else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if row.get::<bool, _>("enabled") {
            return Ok(UILockUpdateOutcome::AlreadyInitialized);
        }
        sqlx::query(
            "UPDATE account_uilock
             SET enabled = TRUE, uilock_pw = $2, fail_cnt = 0, hint_index = $3, hint_answer = $4, updated_at = NOW()
             WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .bind(pw)
        .bind(i16::from(hint_index))
        .bind(hint_answer)
        .execute(&mut *tx)
        .await?;
        tx.commit().await?;
        Ok(UILockUpdateOutcome::Success)
    }

    async fn uilock_update(
        &self,
        account_serial: u32,
        pw: &str,
        hint_index: u8,
        hint_answer: &str,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;
        let row = sqlx::query("SELECT enabled FROM account_uilock WHERE account_serial = $1 FOR UPDATE")
            .bind(serial_i64)
            .fetch_optional(&mut *tx)
            .await?;
        let Some(row) = row else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if !row.get::<bool, _>("enabled") {
            return Ok(UILockUpdateOutcome::NotInitialized);
        }
        sqlx::query(
            "UPDATE account_uilock
             SET uilock_pw = $2, fail_cnt = 0, hint_index = $3, hint_answer = $4, updated_at = NOW()
             WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .bind(pw)
        .bind(i16::from(hint_index))
        .bind(hint_answer)
        .execute(&mut *tx)
        .await?;
        tx.commit().await?;
        Ok(UILockUpdateOutcome::Success)
    }

    async fn uilock_refresh(
        &self,
        account_serial: u32,
        fail_cnt: u8,
        find_pass_fail_cnt: u8,
    ) -> Result<UILockUpdateOutcome, DbError> {
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;
        let row = sqlx::query(
            "SELECT enabled, fail_cnt, find_pass_fail_cnt FROM account_uilock WHERE account_serial = $1 FOR UPDATE",
        )
        .bind(serial_i64)
        .fetch_optional(&mut *tx)
        .await?;
        let Some(row) = row else {
            return Ok(UILockUpdateOutcome::NotFound);
        };
        if !row.get::<bool, _>("enabled") {
            return Ok(UILockUpdateOutcome::NotInitialized);
        }
        if row.get::<i16, _>("fail_cnt") >= 5 || row.get::<i16, _>("find_pass_fail_cnt") >= 5 {
            return Ok(UILockUpdateOutcome::TooManyFailures);
        }
        sqlx::query(
            "UPDATE account_uilock SET fail_cnt = $2, find_pass_fail_cnt = $3, updated_at = NOW() WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .bind(i16::from(fail_cnt))
        .bind(i16::from(find_pass_fail_cnt))
        .execute(&mut *tx)
        .await?;
        tx.commit().await?;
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
        let serial_i64 = i64::from(account_serial);
        let kind_i16 = i16::from(kind);
        let mut tx = self.pool.begin().await?;
        sqlx::query(
            "INSERT INTO account_bans (account_serial, started_at, period_hours, kind, reason, writer)
             VALUES ($1, NOW(), $2, $3, $4, $5)
             ON CONFLICT (account_serial) DO UPDATE SET
                started_at = NOW(),
                period_hours = EXCLUDED.period_hours,
                kind = EXCLUDED.kind,
                reason = EXCLUDED.reason,
                writer = EXCLUDED.writer",
        )
        .bind(serial_i64)
        .bind(period_hours)
        .bind(kind_i16)
        .bind(reason)
        .bind(writer)
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO account_ban_history (account_serial, period_hours, kind, reason, writer)
             VALUES ($1, $2, $3, $4, $5)",
        )
        .bind(serial_i64)
        .bind(period_hours)
        .bind(kind_i16)
        .bind(reason)
        .bind(writer)
        .execute(&mut *tx)
        .await?;

        tx.commit().await?;
        Ok(())
    }

    async fn unban_account(&self, account_serial: u32) -> Result<(), DbError> {
        sqlx::query("DELETE FROM account_bans WHERE account_serial = $1")
            .bind(i64::from(account_serial))
            .execute(&self.pool)
            .await?;
        Ok(())
    }

    async fn list_bans(&self) -> Result<Vec<BanRecordSummary>, DbError> {
        let rows = sqlx::query(
            "SELECT
                b.account_serial,
                a.account_id,
                b.period_hours,
                b.kind,
                b.reason,
                b.writer,
                TO_CHAR(b.started_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS start_date
             FROM account_bans b
             LEFT JOIN accounts a ON a.serial = b.account_serial
             ORDER BY b.started_at DESC
             LIMIT 100",
        )
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| BanRecordSummary {
                account_serial: r.get::<i64, _>("account_serial") as u32,
                account_id: r.get("account_id"),
                period_hours: r.get("period_hours"),
                kind: r.get::<i16, _>("kind").clamp(0, 255) as u8,
                reason: r.get("reason"),
                writer: r.get("writer"),
                start_date: r.get("start_date"),
            })
            .collect())
    }

    async fn search_accounts(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<AccountRecordSummary>, DbError> {
        let like = format!("%{}%", query.trim());
        let lim = (limit.clamp(1, 200)) as i64;
        let rows = sqlx::query(
            "SELECT
                a.serial,
                a.account_id,
                a.email,
                (a.email_verified_at IS NOT NULL) AS email_verified,
                TO_CHAR(a.birth_date, 'YYYY-MM-DD') AS birth_date,
                a.totp_enabled,
                a.is_staff,
                a.grade,
                a.total_log_min,
                COALESCE(HOST(a.last_login_ip), '0.0.0.0') AS last_ip,
                COALESCE(TO_CHAR(a.last_login_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS'), '') AS last_login,
                (b.account_serial IS NOT NULL) AS is_banned
             FROM accounts a
             LEFT JOIN account_bans b ON b.account_serial = a.serial
             WHERE a.account_id ILIKE $1 OR CAST(a.serial AS TEXT) LIKE $1
             ORDER BY a.is_staff DESC, a.serial DESC
             LIMIT $2",
        )
        .bind(&like)
        .bind(lim)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| AccountRecordSummary {
                serial: r.get::<i64, _>("serial") as u32,
                account_id: r.get("account_id"),
                email: r.get("email"),
                email_verified: r.get("email_verified"),
                birth_date: r.get("birth_date"),
                totp_enabled: r.get("totp_enabled"),
                is_staff: r.get("is_staff"),
                grade: r.get::<i16, _>("grade").clamp(0, 255) as u8,
                total_log_min: r.get::<i32, _>("total_log_min").max(0) as u32,
                last_login_ip: r.get("last_ip"),
                last_login_time: r.get("last_login"),
                is_banned: r.get("is_banned"),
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
        self.create_player_account_ex(account_id, password, None, is_adult, create_ip)
            .await
    }

    async fn create_player_account_ex(
        &self,
        account_id: &str,
        password: &str,
        email: Option<&str>,
        is_adult: bool,
        create_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        if !valid_account_id(account_id) {
            return Err(DbError::InvalidInput(
                "Account ID must be 1..12 alphanumeric ASCII chars".into(),
            ));
        }
        validate_new_password(password)?;
        let email = email.map(str::trim).filter(|e| !e.is_empty());
        if let Some(em) = email {
            if self.email_in_use(em, None).await? {
                return Err(DbError::InvalidInput("Email is already in use".into()));
            }
        }
        let pw_hash = hash_blocking(password).await?;

        let mut tx = self.pool.begin().await?;
        let exists = sqlx::query_scalar::<_, i32>(
            "SELECT 1 FROM accounts WHERE LOWER(account_id) = LOWER($1) LIMIT 1",
        )
        .bind(account_id)
        .fetch_optional(&mut *tx)
        .await?
        .is_some();
        if exists {
            return Err(DbError::AlreadyExists(account_id.to_owned()));
        }

        let serial_i64: i64 = sqlx::query_scalar("SELECT nextval('player_serial_seq')")
            .fetch_one(&mut *tx)
            .await?;

        sqlx::query(
            "INSERT INTO accounts (serial, account_id, password_hash, email, is_staff, is_adult, create_ip)
             VALUES ($1, $2, $3, $4, FALSE, $5, CAST($6 AS INET))",
        )
        .bind(serial_i64)
        .bind(account_id)
        .bind(&pw_hash)
        .bind(email)
        .bind(is_adult)
        .bind(create_ip.to_string())
        .execute(&mut *tx)
        .await?;

        sqlx::query("INSERT INTO account_billing (account_serial, billing_type) VALUES ($1, 1)")
            .bind(serial_i64)
            .execute(&mut *tx)
            .await?;

        sqlx::query("INSERT INTO account_uilock (account_serial) VALUES ($1)")
            .bind(serial_i64)
            .execute(&mut *tx)
            .await?;

        tx.commit().await?;
        Ok(serial_i64 as u32)
    }

    async fn create_staff_account(
        &self,
        account_id: &str,
        password: &str,
        grade: u8,
        sub_grade: u8,
        depart: &str,
        real_name: &str,
    ) -> Result<u32, DbError> {
        let id = if account_id.starts_with('!') {
            account_id.to_owned()
        } else {
            format!("!{account_id}")
        };
        if id.len() > 12 {
            return Err(DbError::InvalidInput(
                "Staff ID (with '!') must be <= 12 chars".into(),
            ));
        }
        validate_new_password(password)?;
        let pw_hash = hash_blocking(password).await?;

        let mut tx = self.pool.begin().await?;
        let exists = sqlx::query_scalar::<_, i32>(
            "SELECT 1 FROM accounts WHERE LOWER(account_id) = LOWER($1) LIMIT 1",
        )
        .bind(&id)
        .fetch_optional(&mut *tx)
        .await?
        .is_some();
        if exists {
            return Err(DbError::AlreadyExists(id));
        }

        let serial_i64: i64 = sqlx::query_scalar("SELECT nextval('staff_serial_seq')")
            .fetch_one(&mut *tx)
            .await?;

        sqlx::query(
            "INSERT INTO accounts (serial, account_id, password_hash, is_staff, grade, sub_grade, depart, real_name, is_adult, staff_expires_at)
             VALUES ($1, $2, $3, TRUE, $4, $5, $6, $7, TRUE, NOW() + INTERVAL '5 years')",
        )
        .bind(serial_i64)
        .bind(&id)
        .bind(&pw_hash)
        .bind(i16::from(grade.max(1)))
        .bind(i16::from(sub_grade))
        .bind(depart)
        .bind(real_name)
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO account_billing (account_serial, billing_type, free_premium, free_cash)
             VALUES ($1, 2, TRUE, TRUE)",
        )
        .bind(serial_i64)
        .execute(&mut *tx)
        .await?;

        sqlx::query("INSERT INTO account_uilock (account_serial) VALUES ($1)")
            .bind(serial_i64)
            .execute(&mut *tx)
            .await?;

        tx.commit().await?;
        Ok(serial_i64 as u32)
    }

    async fn change_password(&self, account_serial: u32, new_password: &str) -> Result<(), DbError> {
        validate_new_password(new_password)?;
        let pw_hash = hash_blocking(new_password).await?;
        let res = sqlx::query("UPDATE accounts SET password_hash = $2 WHERE serial = $1")
            .bind(i64::from(account_serial))
            .bind(&pw_hash)
            .execute(&self.pool)
            .await?;
        if res.rows_affected() == 0 {
            return Err(DbError::NotFound(account_serial.to_string()));
        }
        Ok(())
    }

    async fn get_billing_profile(&self, account_serial: u32) -> Result<BillingProfile, DbError> {
        let row = sqlx::query(
            "SELECT
                account_serial,
                billing_type,
                free_premium,
                free_cash,
                cash_balance,
                TO_CHAR(premium_end_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS premium_end_at,
                votes
             FROM account_billing
             WHERE account_serial = $1",
        )
        .bind(i64::from(account_serial))
        .fetch_optional(&self.pool)
        .await?;

        let Some(r) = row else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };

        Ok(BillingProfile {
            account_serial: r.get::<i64, _>("account_serial") as u32,
            billing_type: r.get("billing_type"),
            free_premium: r.get("free_premium"),
            free_cash: r.get("free_cash"),
            cash_balance: r.get("cash_balance"),
            premium_end_at: r.get("premium_end_at"),
            votes: r.get("votes"),
        })
    }

    async fn list_cash_transactions(
        &self,
        account_serial: u32,
        limit: usize,
    ) -> Result<Vec<CashTransactionSummary>, DbError> {
        let rows = sqlx::query(
            "SELECT
                id,
                tx_type,
                amount,
                balance_after,
                reference_id,
                character_name,
                item_code,
                world_name,
                TO_CHAR(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS created_at
             FROM cash_transactions
             WHERE account_serial = $1
             ORDER BY id DESC
             LIMIT $2",
        )
        .bind(i64::from(account_serial))
        .bind((limit.clamp(1, 200)) as i64)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| CashTransactionSummary {
                id: r.get("id"),
                tx_type: r.get("tx_type"),
                amount: r.get("amount"),
                balance_after: r.get("balance_after"),
                reference_id: r.get("reference_id"),
                character_name: r.get("character_name"),
                item_code: r.get("item_code"),
                world_name: r.get("world_name"),
                created_at: r.get("created_at"),
            })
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
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;

        if let Some(ref_id) = reference_id {
            if let Some(existing_bal) = sqlx::query_scalar::<_, i64>(
                "SELECT balance_after FROM cash_transactions WHERE reference_id = $1 LIMIT 1",
            )
            .bind(ref_id)
            .fetch_optional(&mut *tx)
            .await?
            {
                tx.commit().await?;
                return Ok(existing_bal);
            }
        }

        let row = sqlx::query(
            "SELECT cash_balance, free_cash FROM account_billing WHERE account_serial = $1 FOR UPDATE",
        )
        .bind(serial_i64)
        .fetch_optional(&mut *tx)
        .await?;

        let Some(row) = row else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };

        let current: i64 = row.get("cash_balance");
        let free_cash: bool = row.get("free_cash");

        if free_cash && delta < 0 {
            tx.commit().await?;
            return Ok(current);
        }

        let next_bal = current
            .checked_add(delta)
            .ok_or_else(|| DbError::InvalidInput("Cash balance overflow".into()))?;
        if next_bal < 0 {
            return Err(DbError::InsufficientFunds {
                current,
                required: delta.unsigned_abs() as i64,
            });
        }

        sqlx::query(
            "UPDATE account_billing SET cash_balance = $2, updated_at = NOW() WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .bind(next_bal)
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO cash_transactions (
                account_serial, tx_type, amount, balance_after, reference_id, character_name, item_code, world_name
             ) VALUES ($1, $2, $3, $4, $5, $6, $7, $8)",
        )
        .bind(serial_i64)
        .bind(tx_type)
        .bind(delta)
        .bind(next_bal)
        .bind(reference_id)
        .bind(character_name)
        .bind(item_code)
        .bind(world_name)
        .execute(&mut *tx)
        .await?;

        tx.commit().await?;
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
        let serial_i64 = i64::from(account_serial);
        let res = sqlx::query(
            "UPDATE account_billing
             SET billing_type = 2,
                 premium_start_at = COALESCE(premium_start_at, NOW()),
                 premium_end_at = GREATEST(COALESCE(premium_end_at, NOW()), NOW()) + ($2::text || ' days')::interval,
                 updated_at = NOW()
             WHERE account_serial = $1",
        )
        .bind(serial_i64)
        .bind(days)
        .execute(&self.pool)
        .await?;

        if res.rows_affected() == 0 {
            return Err(DbError::NotFound(account_serial.to_string()));
        }

        self.get_billing_profile(account_serial).await
    }

    async fn resolve_account(&self, target: &str) -> Result<Option<ResolvedAccountProfile>, DbError> {
        let trimmed = target.trim();
        if trimmed.is_empty() {
            return Ok(None);
        }
        let parsed_serial = trimmed.parse::<i64>().ok();
        // An exact account-ID match always wins over a serial or email match, so an
        // account whose ID is all digits can never shadow (or be shadowed by) a serial.
        let sql = format!(
            "{PROFILE_SELECT}
             WHERE ($1::bigint IS NOT NULL AND a.serial = $1)
                OR LOWER(a.account_id) = LOWER($2)
                OR (a.email IS NOT NULL AND LOWER(a.email) = LOWER($2))
             ORDER BY (LOWER(a.account_id) = LOWER($2)) DESC,
                      ($1::bigint IS NOT NULL AND a.serial = $1) DESC,
                      a.serial ASC
             LIMIT 1"
        );
        let row = sqlx::query(&sql)
            .bind(parsed_serial)
            .bind(trimmed)
            .fetch_optional(&self.pool)
            .await?;
        Ok(row.as_ref().map(map_profile))
    }

    async fn find_account_by_id(
        &self,
        account_id: &str,
    ) -> Result<Option<ResolvedAccountProfile>, DbError> {
        let trimmed = account_id.trim();
        if trimmed.is_empty() {
            return Ok(None);
        }
        let sql = format!("{PROFILE_SELECT} WHERE LOWER(a.account_id) = LOWER($1) LIMIT 1");
        let row = sqlx::query(&sql)
            .bind(trimmed)
            .fetch_optional(&self.pool)
            .await?;
        Ok(row.as_ref().map(map_profile))
    }

    async fn email_in_use(&self, email: &str, except_serial: Option<u32>) -> Result<bool, DbError> {
        let hit = sqlx::query_scalar::<_, i32>(
            "SELECT 1 FROM accounts
             WHERE email IS NOT NULL AND LOWER(email) = LOWER($1)
               AND ($2::bigint IS NULL OR serial <> $2)
             LIMIT 1",
        )
        .bind(email.trim())
        .bind(except_serial.map(i64::from))
        .fetch_optional(&self.pool)
        .await?;
        Ok(hit.is_some())
    }

    async fn reset_uilock(&self, account_serial: u32) -> Result<(), DbError> {
        sqlx::query(
            "INSERT INTO account_uilock (
                account_serial, enabled, uilock_pw, fail_cnt, hint_index, hint_answer, find_pass_fail_cnt, updated_at
             ) VALUES ($1, FALSE, '', 0, 0, '', 0, NOW())
             ON CONFLICT (account_serial) DO UPDATE SET
                enabled = FALSE,
                uilock_pw = '',
                fail_cnt = 0,
                hint_index = 0,
                hint_answer = '',
                find_pass_fail_cnt = 0,
                updated_at = NOW()",
        )
        .bind(i64::from(account_serial))
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    async fn change_password_verified(
        &self,
        account_id: &str,
        old_password: &str,
        new_password: &str,
    ) -> Result<u32, DbError> {
        validate_new_password(new_password)?;
        let row = sqlx::query(
            "SELECT serial, password_hash FROM accounts WHERE LOWER(account_id) = LOWER($1) LIMIT 1",
        )
        .bind(account_id.trim())
        .fetch_optional(&self.pool)
        .await?;

        let Some(r) = row else {
            return Err(DbError::NotFound(account_id.to_owned()));
        };
        let serial_i64: i64 = r.get("serial");
        let current_hash: String = r.get("password_hash");
        if !verify_blocking(old_password, &current_hash).await {
            return Err(DbError::InvalidInput("Current password is incorrect".into()));
        }
        let next_hash = hash_blocking(new_password).await?;
        sqlx::query("UPDATE accounts SET password_hash = $2 WHERE serial = $1")
            .bind(serial_i64)
            .bind(&next_hash)
            .execute(&self.pool)
            .await?;
        Ok(serial_i64 as u32)
    }

    async fn list_session_logs(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<SessionLogRecord>, DbError> {
        let like = format!("%{}%", query.trim());
        let lim = limit.clamp(1, 200) as i64;
        let rows = sqlx::query(
            "SELECT
                id,
                account_serial,
                account_id,
                world_code,
                billing_type,
                char_level,
                char_serial,
                HOST(client_ip) AS client_ip,
                TO_CHAR(logged_in_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS logged_in_at,
                TO_CHAR(logged_out_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS logged_out_at,
                CASE
                    WHEN logged_in_at IS NOT NULL THEN GREATEST(0, FLOOR(EXTRACT(EPOCH FROM (logged_out_at - logged_in_at)) / 60))::bigint
                    ELSE 0::bigint
                END AS duration_min
             FROM session_logs
             WHERE $1 = '%%' OR account_id ILIKE $1 OR CAST(account_serial AS TEXT) LIKE $1 OR HOST(client_ip) LIKE $1
             ORDER BY id DESC
             LIMIT $2",
        )
        .bind(&like)
        .bind(lim)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| SessionLogRecord {
                id: r.get("id"),
                account_serial: r.get::<i64, _>("account_serial") as u32,
                account_id: r.get("account_id"),
                world_code: r.get::<i16, _>("world_code").clamp(0, 255) as u8,
                billing_type: r.get("billing_type"),
                char_level: r.get::<i16, _>("char_level").clamp(0, 255) as u8,
                char_serial: r.get::<i64, _>("char_serial") as u32,
                client_ip: r.get("client_ip"),
                logged_in_at: r.get("logged_in_at"),
                logged_out_at: r.get("logged_out_at"),
                duration_min: r.get("duration_min"),
            })
            .collect())
    }

    async fn list_ban_history(
        &self,
        query: &str,
        limit: usize,
    ) -> Result<Vec<BanHistoryRecord>, DbError> {
        let like = format!("%{}%", query.trim());
        let lim = limit.clamp(1, 200) as i64;
        let rows = sqlx::query(
            "SELECT
                h.id,
                h.account_serial,
                a.account_id,
                h.period_hours,
                h.kind,
                h.reason,
                h.writer,
                TO_CHAR(h.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS created_at
             FROM account_ban_history h
             LEFT JOIN accounts a ON a.serial = h.account_serial
             WHERE $1 = '%%' OR a.account_id ILIKE $1 OR CAST(h.account_serial AS TEXT) LIKE $1 OR h.reason ILIKE $1
             ORDER BY h.id DESC
             LIMIT $2",
        )
        .bind(&like)
        .bind(lim)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| BanHistoryRecord {
                id: r.get("id"),
                account_serial: r.get::<i64, _>("account_serial") as u32,
                account_id: r.get("account_id"),
                period_hours: r.get("period_hours"),
                kind: r.get::<i16, _>("kind").clamp(0, 255) as u8,
                reason: r.get("reason"),
                writer: r.get("writer"),
                created_at: r.get("created_at"),
            })
            .collect())
    }

    async fn list_push_close_logs(&self, limit: usize) -> Result<Vec<PushCloseLogRecord>, DbError> {
        let lim = limit.clamp(1, 200) as i64;
        let rows = sqlx::query(
            "SELECT
                id,
                account_serial,
                account_id,
                HOST(push_ip) AS push_ip,
                HOST(close_ip) AS close_ip,
                TO_CHAR(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS created_at
             FROM push_close_logs
             ORDER BY id DESC
             LIMIT $1",
        )
        .bind(lim)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| PushCloseLogRecord {
                id: r.get("id"),
                account_serial: r.get::<i64, _>("account_serial") as u32,
                account_id: r.get("account_id"),
                push_ip: r.get("push_ip"),
                close_ip: r.get("close_ip"),
                created_at: r.get("created_at"),
            })
            .collect())
    }

    async fn list_population_logs(&self, limit: usize) -> Result<Vec<PopulationLogRecord>, DbError> {
        let lim = limit.clamp(1, 200) as i64;
        let rows = sqlx::query(
            "SELECT
                id,
                TO_CHAR(recorded_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS recorded_at,
                world_name,
                avg_users,
                max_users,
                bellato,
                cora,
                accretia
             FROM population_logs
             ORDER BY id DESC
             LIMIT $1",
        )
        .bind(lim)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| PopulationLogRecord {
                id: r.get("id"),
                recorded_at: r.get("recorded_at"),
                world_name: r.get("world_name"),
                avg_users: r.get("avg_users"),
                max_users: r.get("max_users"),
                bellato: r.get("bellato"),
                cora: r.get("cora"),
                accretia: r.get("accretia"),
            })
            .collect())
    }

    async fn record_population_snapshot(
        &self,
        world_name: &str,
        bellato: u32,
        cora: u32,
        accretia: u32,
    ) -> Result<(), DbError> {
        let total = bellato.saturating_add(cora).saturating_add(accretia);
        sqlx::query(
            "INSERT INTO population_logs (world_name, avg_users, max_users, bellato, cora, accretia)
             VALUES ($1, $2, $3, $4, $5, $6)",
        )
        .bind(world_name)
        .bind(total as i32)
        .bind(total as i32)
        .bind(bellato as i32)
        .bind(cora as i32)
        .bind(accretia as i32)
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    async fn list_db_ip_blocks(&self) -> Result<Vec<DbIpBlockRecord>, DbError> {
        let rows = sqlx::query(
            "SELECT
                id,
                TEXT(network) AS ip_cidr,
                reason,
                TO_CHAR(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS expires_at,
                TO_CHAR(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS created_at
             FROM ip_blocklist
             WHERE expires_at IS NULL OR expires_at > NOW()
             ORDER BY id DESC",
        )
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .into_iter()
            .map(|r| DbIpBlockRecord {
                id: r.get("id"),
                ip_cidr: r.get("ip_cidr"),
                reason: r.get("reason"),
                expires_at: r.get("expires_at"),
                created_at: r.get("created_at"),
            })
            .collect())
    }

    async fn upsert_db_ip_block(
        &self,
        ip_cidr: &str,
        reason: &str,
        expires_hours: Option<i32>,
    ) -> Result<DbIpBlockRecord, DbError> {
        let net: ipnet::IpNet = ip_cidr
            .trim()
            .parse::<ipnet::IpNet>()
            .or_else(|_| {
                ip_cidr
                    .trim()
                    .parse::<std::net::IpAddr>()
                    .map(ipnet::IpNet::from)
            })
            .map_err(|_| DbError::InvalidInput("Invalid IP or CIDR".into()))?;
        let cidr_str = net.to_string();

        let row = sqlx::query(
            "INSERT INTO ip_blocklist (network, reason, expires_at)
             VALUES (
                CAST($1 AS CIDR),
                $2,
                CASE
                    WHEN $3::int IS NULL OR $3::int <= 0 THEN NULL
                    ELSE NOW() + ($3::int * INTERVAL '1 hour')
                END
             )
             ON CONFLICT (network) DO UPDATE SET
                reason = EXCLUDED.reason,
                expires_at = EXCLUDED.expires_at
             RETURNING
                id,
                TEXT(network) AS ip_cidr,
                reason,
                TO_CHAR(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS expires_at,
                TO_CHAR(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI:SS') AS created_at",
        )
        .bind(&cidr_str)
        .bind(reason.trim())
        .bind(expires_hours)
        .fetch_one(&self.pool)
        .await?;

        Ok(DbIpBlockRecord {
            id: row.get("id"),
            ip_cidr: row.get("ip_cidr"),
            reason: row.get("reason"),
            expires_at: row.get("expires_at"),
            created_at: row.get("created_at"),
        })
    }

    async fn remove_db_ip_block(&self, ip_cidr: &str) -> Result<bool, DbError> {
        let net: ipnet::IpNet = ip_cidr
            .trim()
            .parse::<ipnet::IpNet>()
            .or_else(|_| {
                ip_cidr
                    .trim()
                    .parse::<std::net::IpAddr>()
                    .map(ipnet::IpNet::from)
            })
            .map_err(|_| DbError::InvalidInput("Invalid IP or CIDR".into()))?;
        let cidr_str = net.to_string();

        let res = sqlx::query("DELETE FROM ip_blocklist WHERE network = CAST($1 AS CIDR)")
            .bind(&cidr_str)
            .execute(&self.pool)
            .await?;
        Ok(res.rows_affected() > 0)
    }

    async fn reset_uilock_verified(
        &self,
        account_id: &str,
        password: &str,
        _client_ip: Ipv4Addr,
    ) -> Result<u32, DbError> {
        let row = sqlx::query(
            "SELECT serial, password_hash FROM accounts WHERE LOWER(account_id) = LOWER($1) LIMIT 1",
        )
        .bind(account_id.trim())
        .fetch_optional(&self.pool)
        .await?;

        let Some(r) = row else {
            return Err(DbError::NotFound(account_id.to_owned()));
        };
        let serial_i64: i64 = r.get("serial");
        let current_hash: String = r.get("password_hash");
        if !verify_blocking(password, &current_hash).await {
            return Err(DbError::InvalidInput("Current password is incorrect".into()));
        }

        self.reset_uilock(serial_i64 as u32).await?;
        Ok(serial_i64 as u32)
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
        let parsed_bday = if let Some(b) = birth_date.map(str::trim).filter(|s| !s.is_empty()) {
            let d = chrono::NaiveDate::parse_from_str(b, "%Y-%m-%d")
                .map_err(|_| DbError::InvalidInput("birth_date must be YYYY-MM-DD".into()))?;
            Some(d)
        } else {
            None
        };
        let effective_adult = if let Some(d) = parsed_bday {
            let today = Utc::now().date_naive();
            today.years_since(d).unwrap_or(0) >= 18
        } else {
            is_adult
        };

        let serial = self
            .create_player_account_ex(account_id, password, email, effective_adult, create_ip)
            .await?;

        if let Some(d) = parsed_bday {
            sqlx::query("UPDATE accounts SET birth_date = $2 WHERE serial = $1")
                .bind(i64::from(serial))
                .bind(d)
                .execute(&self.pool)
                .await?;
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
        client_ip: Ipv4Addr,
    ) -> Result<(), DbError> {
        let serial_i64 = i64::from(account_serial);
        let ip_str = client_ip.to_string();
        let mut tx = self.pool.begin().await?;
        sqlx::query(
            "SELECT id FROM account_tokens
             WHERE account_serial = $1 AND purpose = $2 AND consumed_at IS NULL
             FOR UPDATE",
        )
        .bind(serial_i64)
        .bind(purpose)
        .fetch_all(&mut *tx)
        .await?;

        sqlx::query(
            "UPDATE account_tokens SET consumed_at = NOW()
             WHERE account_serial = $1 AND purpose = $2 AND consumed_at IS NULL",
        )
        .bind(serial_i64)
        .bind(purpose)
        .execute(&mut *tx)
        .await?;

        sqlx::query(
            "INSERT INTO account_tokens (
                account_serial, purpose, token_hash, target_email, expires_at, created_ip
             ) VALUES (
                $1, $2, $3, $4, NOW() + make_interval(mins => $5), CAST($6 AS INET)
             )",
        )
        .bind(serial_i64)
        .bind(purpose)
        .bind(token_hash)
        .bind(target_email)
        .bind(ttl_mins.max(1) as i32)
        .bind(&ip_str)
        .execute(&mut *tx)
        .await?;
        tx.commit().await?;
        Ok(())
    }

    async fn consume_account_token(
        &self,
        account_serial: u32,
        purpose: &str,
        token_hash: &str,
    ) -> Result<Option<Option<String>>, DbError> {
        let mut tx = self.pool.begin().await?;
        let row = sqlx::query(
            "SELECT id, token_hash, target_email, attempts FROM account_tokens
             WHERE account_serial = $1
               AND purpose = $2
               AND consumed_at IS NULL
               AND expires_at > NOW()
             ORDER BY id DESC
             LIMIT 1
             FOR UPDATE",
        )
        .bind(i64::from(account_serial))
        .bind(purpose)
        .fetch_optional(&mut *tx)
        .await?;

        let Some(row) = row else {
            return Ok(None);
        };
        let id: i64 = row.get("id");
        let stored_hash: String = row.get("token_hash");
        let attempts: i16 = row.get("attempts");
        let matched = attempts < MAX_TOKEN_ATTEMPTS
            && auth_crypto::constant_time_eq(stored_hash.as_bytes(), token_hash.as_bytes());

        if matched {
            sqlx::query("UPDATE account_tokens SET consumed_at = NOW() WHERE id = $1")
                .bind(id)
                .execute(&mut *tx)
                .await?;
            tx.commit().await?;
            return Ok(Some(row.get::<Option<String>, _>("target_email")));
        }

        // Wrong code: count it, and burn the token once the cap is reached.
        sqlx::query(
            "UPDATE account_tokens
             SET attempts = attempts + 1,
                 consumed_at = CASE WHEN attempts + 1 >= $2 THEN NOW() ELSE consumed_at END
             WHERE id = $1",
        )
        .bind(id)
        .bind(MAX_TOKEN_ATTEMPTS)
        .execute(&mut *tx)
        .await?;
        tx.commit().await?;
        Ok(None)
    }

    async fn revoke_account_tokens(&self, account_serial: u32, purpose: &str) -> Result<(), DbError> {
        sqlx::query(
            "UPDATE account_tokens SET consumed_at = NOW()
             WHERE account_serial = $1 AND purpose = $2 AND consumed_at IS NULL",
        )
        .bind(i64::from(account_serial))
        .bind(purpose)
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    async fn mark_email_verified(&self, account_serial: u32) -> Result<(), DbError> {
        sqlx::query(
            "UPDATE accounts SET email_verified_at = COALESCE(email_verified_at, NOW()) WHERE serial = $1",
        )
        .bind(i64::from(account_serial))
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    async fn update_email_verified(
        &self,
        account_serial: u32,
        new_email: &str,
    ) -> Result<(), DbError> {
        sqlx::query(
            "UPDATE accounts SET email = $2, email_verified_at = NOW() WHERE serial = $1",
        )
        .bind(i64::from(account_serial))
        .bind(new_email.trim())
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    async fn set_birth_date(&self, account_serial: u32, birth_date: &str) -> Result<(), DbError> {
        let d = chrono::NaiveDate::parse_from_str(birth_date.trim(), "%Y-%m-%d")
            .map_err(|_| DbError::InvalidInput("birth_date must be YYYY-MM-DD".into()))?;
        let today = Utc::now().date_naive();
        let is_adult = today.years_since(d).unwrap_or(0) >= 18;
        sqlx::query("UPDATE accounts SET birth_date = $2, is_adult = $3 WHERE serial = $1")
            .bind(i64::from(account_serial))
            .bind(d)
            .bind(is_adult)
            .execute(&self.pool)
            .await?;
        Ok(())
    }

    async fn admin_update_profile(
        &self,
        account_serial: u32,
        email: Option<&str>,
        email_verified: Option<bool>,
        birth_date: Option<&str>,
    ) -> Result<(), DbError> {
        let serial_i64 = i64::from(account_serial);
        if let Some(em) = email {
            let trimmed = em.trim();
            let opt = if trimmed.is_empty() { None } else { Some(trimmed) };
            sqlx::query("UPDATE accounts SET email = $2 WHERE serial = $1")
                .bind(serial_i64)
                .bind(opt)
                .execute(&self.pool)
                .await?;
        }
        if let Some(ver) = email_verified {
            if ver {
                sqlx::query(
                    "UPDATE accounts SET email_verified_at = COALESCE(email_verified_at, NOW()) WHERE serial = $1",
                )
                .bind(serial_i64)
                .execute(&self.pool)
                .await?;
            } else {
                sqlx::query("UPDATE accounts SET email_verified_at = NULL WHERE serial = $1")
                    .bind(serial_i64)
                    .execute(&self.pool)
                    .await?;
            }
        }
        if let Some(b) = birth_date {
            let trimmed = b.trim();
            if trimmed.is_empty() {
                sqlx::query("UPDATE accounts SET birth_date = NULL WHERE serial = $1")
                    .bind(serial_i64)
                    .execute(&self.pool)
                    .await?;
            } else {
                self.set_birth_date(account_serial, trimmed).await?;
            }
        }
        Ok(())
    }

    async fn set_totp_pending(&self, account_serial: u32, secret_b32: &str) -> Result<(), DbError> {
        sqlx::query("UPDATE accounts SET totp_pending_secret = $2 WHERE serial = $1")
            .bind(i64::from(account_serial))
            .bind(secret_b32)
            .execute(&self.pool)
            .await?;
        Ok(())
    }

    async fn enable_totp(
        &self,
        account_serial: u32,
        secret_b32: &str,
        backup_code_hashes: &[String],
    ) -> Result<(), DbError> {
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;
        sqlx::query(
            "UPDATE accounts
             SET totp_secret = $2, totp_pending_secret = NULL, totp_enabled = TRUE, totp_last_step = NULL
             WHERE serial = $1",
        )
        .bind(serial_i64)
        .bind(secret_b32)
        .execute(&mut *tx)
        .await?;

        sqlx::query("DELETE FROM account_2fa_backup_codes WHERE account_serial = $1")
            .bind(serial_i64)
            .execute(&mut *tx)
            .await?;

        for h in backup_code_hashes {
            sqlx::query(
                "INSERT INTO account_2fa_backup_codes (account_serial, code_hash) VALUES ($1, $2)",
            )
            .bind(serial_i64)
            .bind(h)
            .execute(&mut *tx)
            .await?;
        }
        tx.commit().await?;
        Ok(())
    }

    async fn disable_totp(&self, account_serial: u32) -> Result<(), DbError> {
        let serial_i64 = i64::from(account_serial);
        let mut tx = self.pool.begin().await?;
        sqlx::query(
            "UPDATE accounts
             SET totp_secret = NULL, totp_pending_secret = NULL, totp_enabled = FALSE, totp_last_step = NULL
             WHERE serial = $1",
        )
        .bind(serial_i64)
        .execute(&mut *tx)
        .await?;
        sqlx::query("DELETE FROM account_2fa_backup_codes WHERE account_serial = $1")
            .bind(serial_i64)
            .execute(&mut *tx)
            .await?;
        tx.commit().await?;
        Ok(())
    }

    async fn consume_backup_code(
        &self,
        account_serial: u32,
        code_hash: &str,
    ) -> Result<bool, DbError> {
        let res = sqlx::query(
            "UPDATE account_2fa_backup_codes
             SET used_at = NOW()
             WHERE id = (
                 SELECT id FROM account_2fa_backup_codes
                 WHERE account_serial = $1 AND code_hash = $2 AND used_at IS NULL
                 LIMIT 1
                 FOR UPDATE
             )",
        )
        .bind(i64::from(account_serial))
        .bind(code_hash)
        .execute(&self.pool)
        .await?;
        Ok(res.rows_affected() > 0)
    }

    async fn get_totp_state(
        &self,
        account_serial: u32,
    ) -> Result<(bool, Option<String>, Option<String>), DbError> {
        let row = sqlx::query(
            "SELECT totp_enabled, totp_secret, totp_pending_secret FROM accounts WHERE serial = $1",
        )
        .bind(i64::from(account_serial))
        .fetch_optional(&self.pool)
        .await?;
        let Some(r) = row else {
            return Err(DbError::NotFound(account_serial.to_string()));
        };
        Ok((
            r.get("totp_enabled"),
            r.get("totp_secret"),
            r.get("totp_pending_secret"),
        ))
    }

    async fn record_totp_step_if_newer(&self, account_serial: u32, step: u64) -> Result<bool, DbError> {
        let step_i64 = i64::try_from(step).map_err(|_| DbError::InvalidInput("TOTP step overflow".into()))?;
        let res = sqlx::query(
            "UPDATE accounts
             SET totp_last_step = $2
             WHERE serial = $1 AND (totp_last_step IS NULL OR totp_last_step < $2)",
        )
        .bind(i64::from(account_serial))
        .bind(step_i64)
        .execute(&self.pool)
        .await?;
        Ok(res.rows_affected() > 0)
    }
}
