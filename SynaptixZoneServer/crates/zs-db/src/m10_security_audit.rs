//! Milestone 10 (`M10`) PostgreSQL 17 Security Audit Log & Anti-Dupe Persistence (`0008_m10_security_audit.sql`).
//!
//! Provides an idempotent `world_security_audit_log` table for recording:
//! - Anti-dupe violations / rejected trade, mail, or auction lock races
//! - SpeedHack (`[102, 2..3]`) or malformed packet disconnections
//! - Unauthorized GM command attempts (`m_byUserDgr == 0`)
//! - ModSync `CTR-009` rejected session-auth tokens

#![allow(non_snake_case, non_camel_case_types)]

use sqlx::PgPool;

use crate::DbError;

/// Idempotent M10 PostgreSQL 17 DDL (`0008_m10_security_audit.sql`).
pub const M10_SECURITY_AUDIT_DDL: &str = r#"
CREATE TABLE IF NOT EXISTS world_security_audit_log (
    audit_id        BIGSERIAL PRIMARY KEY,
    event_type      VARCHAR(48) NOT NULL,
    severity        SMALLINT NOT NULL DEFAULT 1 CHECK (severity BETWEEN 0 AND 3),
    account_serial  BIGINT NOT NULL DEFAULT 0,
    char_serial     BIGINT NOT NULL DEFAULT 0,
    peer_ip         VARCHAR(45) NOT NULL DEFAULT '',
    detail_json     JSONB NOT NULL DEFAULT '{}'::jsonb,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_world_sec_audit_time
    ON world_security_audit_log (created_at DESC);

CREATE INDEX IF NOT EXISTS idx_world_sec_audit_account
    ON world_security_audit_log (account_serial, created_at DESC)
    WHERE account_serial > 0;

CREATE INDEX IF NOT EXISTS idx_world_sec_audit_type
    ON world_security_audit_log (event_type, severity);
"#;

/// Severity levels for `world_security_audit_log.severity`.
pub const AUDIT_SEVERITY_INFO: i16 = 0;
pub const AUDIT_SEVERITY_WARN: i16 = 1;
pub const AUDIT_SEVERITY_HIGH: i16 = 2;
pub const AUDIT_SEVERITY_CRITICAL: i16 = 3;

/// Structured security audit record written asynchronously via `sqlx::PgPool`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SecurityAuditEvent {
    pub event_type: String,
    pub severity: i16,
    pub account_serial: u32,
    pub char_serial: u32,
    pub peer_ip: String,
    pub detail_json: String,
}

impl SecurityAuditEvent {
    pub fn new(
        event_type: impl Into<String>,
        severity: i16,
        account_serial: u32,
        char_serial: u32,
        peer_ip: [u8; 4],
        detail_json: impl Into<String>,
    ) -> Self {
        let et: String = event_type.into().chars().take(48).collect();
        Self {
            event_type: et,
            severity: severity.clamp(AUDIT_SEVERITY_INFO, AUDIT_SEVERITY_CRITICAL),
            account_serial,
            char_serial,
            peer_ip: format!("{}.{}.{}.{}", peer_ip[0], peer_ip[1], peer_ip[2], peer_ip[3]),
            detail_json: detail_json.into(),
        }
    }
}

/// Applies the idempotent M10 security audit schema to PostgreSQL 17.
pub async fn ensure_m10_schema(pool: &PgPool) -> Result<(), DbError> {
    for stmt in M10_SECURITY_AUDIT_DDL.split(';') {
        let trimmed = stmt.trim();
        if trimmed.is_empty() {
            continue;
        }
        sqlx::query(trimmed).execute(pool).await?;
    }
    Ok(())
}

/// Inserts a single security audit record into `world_security_audit_log`.
pub async fn pg_log_security_event(
    pool: &PgPool,
    ev: &SecurityAuditEvent,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_security_audit_log
            (event_type, severity, account_serial, char_serial, peer_ip, detail_json)
        VALUES ($1, $2, $3, $4, $5, $6::jsonb)
        "#,
    )
    .bind(&ev.event_type)
    .bind(ev.severity)
    .bind(i64::from(ev.account_serial))
    .bind(i64::from(ev.char_serial))
    .bind(&ev.peer_ip)
    .bind(&ev.detail_json)
    .execute(pool)
    .await?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m10_security_audit_ddl_is_idempotent_and_indexed() {
        assert!(M10_SECURITY_AUDIT_DDL.contains("CREATE TABLE IF NOT EXISTS world_security_audit_log"));
        assert!(M10_SECURITY_AUDIT_DDL.contains("idx_world_sec_audit_time"));
        assert!(M10_SECURITY_AUDIT_DDL.contains("idx_world_sec_audit_account"));
        assert!(M10_SECURITY_AUDIT_DDL.contains("idx_world_sec_audit_type"));
        assert!(M10_SECURITY_AUDIT_DDL.contains("CHECK (severity BETWEEN 0 AND 3)"));
    }

    #[test]
    fn security_audit_event_clamps_severity_and_formats_ipv4() {
        let ev = SecurityAuditEvent::new(
            "NON_GM_CHEAT_ATTEMPT_WITH_VERY_LONG_EVENT_TYPE_IDENTIFIER_TRUNCATED",
            99,
            1001,
            2002,
            [10, 20, 30, 40],
            r#"{"cmd":"%lv 65"}"#,
        );
        assert!(ev.event_type.len() <= 48);
        assert_eq!(ev.severity, AUDIT_SEVERITY_CRITICAL);
        assert_eq!(ev.peer_ip, "10.20.30.40");
        assert_eq!(ev.account_serial, 1001);
        assert_eq!(ev.char_serial, 2002);
    }
}
