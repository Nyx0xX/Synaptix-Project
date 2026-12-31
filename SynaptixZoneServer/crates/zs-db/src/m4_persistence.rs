//! M4 Unified PostgreSQL 17 (`sqlx`) persistence for:
//! - Character inventory, equipment, and embellish items (`world_character_items`)
//! - Shared account bank trunk metadata & items (`world_account_trunk`, `world_account_trunk_items`)
//! - ACID `CashCoin` debit on `account_billing.cash_balance` + `cash_transactions`
//!   (permanently eliminating legacy MSSQL `RF_BILLING` vs PostgreSQL split-brain).

#![allow(non_snake_case, non_camel_case_types)]

use sqlx::{PgPool, Row};

use crate::DbError;

pub const M4_WORLD_SCHEMA_SQL: &str = r#"
CREATE TABLE IF NOT EXISTS world_character_items (
    char_serial     BIGINT NOT NULL REFERENCES world_characters(serial) ON DELETE CASCADE,
    storage_code    SMALLINT NOT NULL CHECK (storage_code BETWEEN 0 AND 6),
    slot_index      SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 99),
    item_serial     INTEGER NOT NULL,
    table_code      SMALLINT NOT NULL,
    item_index      INTEGER NOT NULL,
    dur_point       BIGINT NOT NULL DEFAULT 1,
    upt_info        BIGINT NOT NULL DEFAULT 268435455,
    client_index    SMALLINT NOT NULL DEFAULT 0,
    cs_method       SMALLINT NOT NULL DEFAULT 0,
    expire_t        BIGINT NOT NULL DEFAULT 0,
    is_locked       BOOLEAN NOT NULL DEFAULT FALSE,
    PRIMARY KEY (char_serial, storage_code, slot_index)
);
-- The mount slot. A table of its own: an older server rewrites `world_character_items`
-- and would delete a row it does not know.
CREATE TABLE IF NOT EXISTS world_character_mounts (
    char_serial     BIGINT PRIMARY KEY REFERENCES world_characters(serial) ON DELETE CASCADE,
    table_code      SMALLINT NOT NULL CHECK (table_code = 7),
    item_index      INTEGER NOT NULL,
    dur_point       BIGINT NOT NULL DEFAULT 1,
    upt_info        BIGINT NOT NULL DEFAULT 268435455,
    cs_method       SMALLINT NOT NULL DEFAULT 0,
    expire_t        BIGINT NOT NULL DEFAULT 0,
    is_locked       BOOLEAN NOT NULL DEFAULT FALSE
);

-- Older databases allow only 0 to 4; 6 is the storage bag of the mining machine.
ALTER TABLE world_character_items
    DROP CONSTRAINT IF EXISTS world_character_items_storage_code_check;

CREATE TABLE IF NOT EXISTS world_account_trunk (
    account_serial  BIGINT PRIMARY KEY,
    slot_num        SMALLINT NOT NULL DEFAULT 0 CHECK (slot_num BETWEEN 0 AND 100),
    trunk_passwd    VARCHAR(16) NOT NULL DEFAULT '',
    hint_index      SMALLINT NOT NULL DEFAULT 0,
    hint_answer     VARCHAR(20) NOT NULL DEFAULT '',
    dalant          DOUBLE PRECISION NOT NULL DEFAULT 0.0 CHECK (dalant >= 0.0),
    gold            DOUBLE PRECISION NOT NULL DEFAULT 0.0 CHECK (gold >= 0.0),
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS world_account_trunk_items (
    account_serial  BIGINT NOT NULL REFERENCES world_account_trunk(account_serial) ON DELETE CASCADE,
    slot_index      SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 99),
    slot_race       SMALLINT NOT NULL DEFAULT 255,
    item_serial     INTEGER NOT NULL,
    table_code      SMALLINT NOT NULL,
    item_index      INTEGER NOT NULL,
    dur_point       BIGINT NOT NULL DEFAULT 1,
    upt_info        BIGINT NOT NULL DEFAULT 268435455,
    client_index    SMALLINT NOT NULL DEFAULT 0,
    cs_method       SMALLINT NOT NULL DEFAULT 0,
    expire_t        BIGINT NOT NULL DEFAULT 0,
    is_locked       BOOLEAN NOT NULL DEFAULT FALSE,
    PRIMARY KEY (account_serial, slot_index)
);

ALTER TABLE world_account_trunk ADD COLUMN IF NOT EXISTS ext_slot_num SMALLINT NOT NULL DEFAULT 0;
-- Slots 100 to 139 are the extended bank.
ALTER TABLE world_account_trunk_items
    DROP CONSTRAINT IF EXISTS world_account_trunk_items_slot_index_check;

CREATE TABLE IF NOT EXISTS account_billing (
    account_serial  BIGINT PRIMARY KEY,
    cash_balance    BIGINT NOT NULL DEFAULT 0 CHECK (cash_balance >= 0),
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS cash_transactions (
    tx_id           BIGSERIAL PRIMARY KEY,
    account_serial  BIGINT NOT NULL,
    char_serial     BIGINT NOT NULL,
    delta_cash      BIGINT NOT NULL,
    balance_after   BIGINT NOT NULL,
    order_ref       VARCHAR(128) NOT NULL,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
"#;

/// Idempotently bootstraps M4 PostgreSQL 17 tables (`world_character_items`,
/// `world_account_trunk`, `world_account_trunk_items`, `account_billing`, `cash_transactions`).
pub async fn ensure_m4_schema(pool: &PgPool) -> Result<(), DbError> {
    sqlx::raw_sql(M4_WORLD_SCHEMA_SQL).execute(pool).await?;
    Ok(())
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedItemRow {
    pub storage_code: u8,
    pub slot_index: u8,
    pub item_serial: u16,
    pub table_code: u8,
    pub item_index: u16,
    pub dur_point: u64,
    pub upt_info: u32,
    pub client_index: u8,
    pub cs_method: u8,
    pub expire_t: u32,
    pub is_locked: bool,
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct PersistedTrunkRecord {
    pub account_serial: u32,
    pub slot_num: u8,
    /// Size of the extended bank; its items have the slots from 100 up.
    pub ext_slot_num: u8,
    pub password: String,
    pub hint_index: u8,
    pub hint_answer: String,
    pub dalant: f64,
    pub gold: f64,
    pub items: Vec<(PersistedItemRow, u8)>,
}

/// Slot number of the worn mount, as SynaptixGuard's client shows it.
pub const MOUNT_SLOT_INDEX: u8 = 15;

/// The worn mount of a character. The row has no item serial: each login gives a new one.
pub async fn pg_load_character_mount(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Option<PersistedItemRow>, DbError> {
    let row = sqlx::query(
        r#"
        SELECT table_code, item_index, dur_point, upt_info, cs_method, expire_t, is_locked
        FROM world_character_mounts
        WHERE char_serial = $1
        "#,
    )
    .bind(i64::from(char_serial))
    .fetch_optional(pool)
    .await?;
    let Some(r) = row else { return Ok(None) };
    Ok(Some(PersistedItemRow {
        storage_code: 1,
        slot_index: MOUNT_SLOT_INDEX,
        item_serial: u16::MAX,
        table_code: r.try_get::<i16, _>("table_code")?.clamp(0, i16::from(u8::MAX)) as u8,
        item_index: r.try_get::<i32, _>("item_index")?.clamp(0, i32::from(u16::MAX)) as u16,
        dur_point: r.try_get::<i64, _>("dur_point")?.max(0) as u64,
        upt_info: r.try_get::<i64, _>("upt_info")?.clamp(0, i64::from(u32::MAX)) as u32,
        client_index: MOUNT_SLOT_INDEX,
        cs_method: r.try_get::<i16, _>("cs_method")?.clamp(0, i16::from(u8::MAX)) as u8,
        expire_t: r.try_get::<i64, _>("expire_t")?.clamp(0, i64::from(u32::MAX)) as u32,
        is_locked: r.try_get::<bool, _>("is_locked")?,
    }))
}

/// Replaces the worn mount within the character's save transaction.
pub async fn pg_save_character_mount_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    char_serial: u32,
    mount: Option<&PersistedItemRow>,
) -> Result<(), DbError> {
    sqlx::query("DELETE FROM world_character_mounts WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut **tx)
        .await?;
    let Some(it) = mount else { return Ok(()) };
    sqlx::query(
        r#"
        INSERT INTO world_character_mounts (
            char_serial, table_code, item_index, dur_point, upt_info, cs_method, expire_t, is_locked
        ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8)
        "#,
    )
    .bind(i64::from(char_serial))
    .bind(i16::from(it.table_code))
    .bind(i32::from(it.item_index))
    .bind(i64::try_from(it.dur_point).unwrap_or(i64::MAX))
    .bind(i64::from(it.upt_info))
    .bind(i16::from(it.cs_method))
    .bind(i64::from(it.expire_t))
    .bind(it.is_locked)
    .execute(&mut **tx)
    .await?;
    Ok(())
}

/// Loads all persisted items (`Inven=0`, `Equip=1`, `Embellish=2`) for `char_serial`.
pub async fn pg_load_character_items(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Vec<PersistedItemRow>, DbError> {
    let rows = sqlx::query(
        r#"
        SELECT storage_code, slot_index, item_serial, table_code, item_index,
               dur_point, upt_info, client_index, cs_method, expire_t, is_locked
        FROM world_character_items
        WHERE char_serial = $1
        ORDER BY storage_code ASC, slot_index ASC
        "#,
    )
    .bind(i64::from(char_serial))
    .fetch_all(pool)
    .await?;

    let mut out = Vec::with_capacity(rows.len());
    for r in rows {
        out.push(PersistedItemRow {
            storage_code: r.try_get::<i16, _>("storage_code")?.clamp(0, i16::from(u8::MAX)) as u8,
            slot_index: r.try_get::<i16, _>("slot_index")?.clamp(0, i16::from(u8::MAX)) as u8,
            item_serial: r.try_get::<i32, _>("item_serial")?.clamp(0, i32::from(u16::MAX)) as u16,
            table_code: r.try_get::<i16, _>("table_code")?.clamp(0, i16::from(u8::MAX)) as u8,
            item_index: r.try_get::<i32, _>("item_index")?.clamp(0, i32::from(u16::MAX)) as u16,
            dur_point: r.try_get::<i64, _>("dur_point")?.max(0) as u64,
            upt_info: r.try_get::<i64, _>("upt_info")?.clamp(0, i64::from(u32::MAX)) as u32,
            client_index: r.try_get::<i16, _>("client_index")?.clamp(0, i16::from(u8::MAX)) as u8,
            cs_method: r.try_get::<i16, _>("cs_method")?.clamp(0, i16::from(u8::MAX)) as u8,
            expire_t: r.try_get::<i64, _>("expire_t")?.clamp(0, i64::from(u32::MAX)) as u32,
            is_locked: r.try_get::<bool, _>("is_locked")?,
        });
    }
    Ok(out)
}

/// Replaces all persisted items for `char_serial` within an existing PostgreSQL transaction.
pub async fn pg_save_character_items_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    char_serial: u32,
    items: &[PersistedItemRow],
) -> Result<(), DbError> {
    sqlx::query("DELETE FROM world_character_items WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut **tx)
        .await?;

    for it in items {
        sqlx::query(
            r#"
            INSERT INTO world_character_items (
                char_serial, storage_code, slot_index, item_serial, table_code,
                item_index, dur_point, upt_info, client_index, cs_method, expire_t, is_locked
            ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12)
            "#,
        )
        .bind(i64::from(char_serial))
        .bind(i16::from(it.storage_code))
        .bind(i16::from(it.slot_index))
        .bind(i32::from(it.item_serial))
        .bind(i16::from(it.table_code))
        .bind(i32::from(it.item_index))
        .bind(i64::try_from(it.dur_point).unwrap_or(i64::MAX))
        .bind(i64::from(it.upt_info))
        .bind(i16::from(it.client_index))
        .bind(i16::from(it.cs_method))
        .bind(i64::from(it.expire_t))
        .bind(it.is_locked)
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

/// Atomically replaces all persisted items for `char_serial` within a single PostgreSQL transaction.
pub async fn pg_save_character_items(
    pool: &PgPool,
    char_serial: u32,
    items: &[PersistedItemRow],
) -> Result<(), DbError> {
    let mut tx = pool.begin().await?;
    pg_save_character_items_tx(&mut tx, char_serial, items).await?;
    tx.commit().await?;
    Ok(())
}

/// Loads account-shared bank trunk metadata + stored items for `account_serial`.
pub async fn pg_load_account_trunk(
    pool: &PgPool,
    account_serial: u32,
) -> Result<PersistedTrunkRecord, DbError> {
    let hdr_opt = sqlx::query(
        r#"
        SELECT slot_num, ext_slot_num, trunk_passwd, hint_index, hint_answer, dalant, gold
        FROM world_account_trunk
        WHERE account_serial = $1
        "#,
    )
    .bind(i64::from(account_serial))
    .fetch_optional(pool)
    .await?;

    let Some(hdr) = hdr_opt else {
        return Ok(PersistedTrunkRecord {
            account_serial,
            ..Default::default()
        });
    };

    let rows = sqlx::query(
        r#"
        SELECT slot_index, slot_race, item_serial, table_code, item_index,
               dur_point, upt_info, client_index, cs_method, expire_t, is_locked
        FROM world_account_trunk_items
        WHERE account_serial = $1
        ORDER BY slot_index ASC
        "#,
    )
    .bind(i64::from(account_serial))
    .fetch_all(pool)
    .await?;

    let mut items = Vec::with_capacity(rows.len());
    for r in rows {
        let slot_race = r.try_get::<i16, _>("slot_race")?.clamp(0, i16::from(u8::MAX)) as u8;
        let item = PersistedItemRow {
            storage_code: 5,
            slot_index: r.try_get::<i16, _>("slot_index")?.clamp(0, i16::from(u8::MAX)) as u8,
            item_serial: r.try_get::<i32, _>("item_serial")?.clamp(0, i32::from(u16::MAX)) as u16,
            table_code: r.try_get::<i16, _>("table_code")?.clamp(0, i16::from(u8::MAX)) as u8,
            item_index: r.try_get::<i32, _>("item_index")?.clamp(0, i32::from(u16::MAX)) as u16,
            dur_point: r.try_get::<i64, _>("dur_point")?.max(0) as u64,
            upt_info: r.try_get::<i64, _>("upt_info")?.clamp(0, i64::from(u32::MAX)) as u32,
            client_index: r.try_get::<i16, _>("client_index")?.clamp(0, i16::from(u8::MAX)) as u8,
            cs_method: r.try_get::<i16, _>("cs_method")?.clamp(0, i16::from(u8::MAX)) as u8,
            expire_t: r.try_get::<i64, _>("expire_t")?.clamp(0, i64::from(u32::MAX)) as u32,
            is_locked: r.try_get::<bool, _>("is_locked")?,
        };
        items.push((item, slot_race));
    }

    Ok(PersistedTrunkRecord {
        account_serial,
        slot_num: hdr.try_get::<i16, _>("slot_num")?.clamp(0, i16::from(u8::MAX)) as u8,
        ext_slot_num: hdr.try_get::<i16, _>("ext_slot_num")?.clamp(0, 40) as u8,
        password: hdr.try_get::<String, _>("trunk_passwd")?,
        hint_index: hdr.try_get::<i16, _>("hint_index")?.clamp(0, i16::from(u8::MAX)) as u8,
        hint_answer: hdr.try_get::<String, _>("hint_answer")?,
        dalant: hdr.try_get::<f64, _>("dalant")?,
        gold: hdr.try_get::<f64, _>("gold")?,
        items,
    })
}

/// Saves account-shared bank trunk metadata & items within an existing PostgreSQL transaction.
pub async fn pg_save_account_trunk_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    trunk: &PersistedTrunkRecord,
) -> Result<(), DbError> {
    if trunk.slot_num == 0 {
        return Ok(());
    }
    sqlx::query(
        r#"
        INSERT INTO world_account_trunk (
            account_serial, slot_num, trunk_passwd, hint_index, hint_answer, dalant, gold,
            ext_slot_num, updated_at
        ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,NOW())
        ON CONFLICT (account_serial) DO UPDATE SET
            slot_num = EXCLUDED.slot_num,
            trunk_passwd = EXCLUDED.trunk_passwd,
            hint_index = EXCLUDED.hint_index,
            hint_answer = EXCLUDED.hint_answer,
            dalant = EXCLUDED.dalant,
            gold = EXCLUDED.gold,
            ext_slot_num = EXCLUDED.ext_slot_num,
            updated_at = NOW()
        "#,
    )
    .bind(i64::from(trunk.account_serial))
    .bind(i16::from(trunk.slot_num))
    .bind(&trunk.password)
    .bind(i16::from(trunk.hint_index))
    .bind(&trunk.hint_answer)
    .bind(trunk.dalant)
    .bind(trunk.gold)
    .bind(i16::from(trunk.ext_slot_num))
    .execute(&mut **tx)
    .await?;

    sqlx::query("DELETE FROM world_account_trunk_items WHERE account_serial = $1")
        .bind(i64::from(trunk.account_serial))
        .execute(&mut **tx)
        .await?;

    for (it, slot_race) in &trunk.items {
        sqlx::query(
            r#"
            INSERT INTO world_account_trunk_items (
                account_serial, slot_index, slot_race, item_serial, table_code,
                item_index, dur_point, upt_info, client_index, cs_method, expire_t, is_locked
            ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12)
            "#,
        )
        .bind(i64::from(trunk.account_serial))
        .bind(i16::from(it.slot_index))
        .bind(i16::from(*slot_race))
        .bind(i32::from(it.item_serial))
        .bind(i16::from(it.table_code))
        .bind(i32::from(it.item_index))
        .bind(i64::try_from(it.dur_point).unwrap_or(i64::MAX))
        .bind(i64::from(it.upt_info))
        .bind(i16::from(it.client_index))
        .bind(i16::from(it.cs_method))
        .bind(i64::from(it.expire_t))
        .bind(it.is_locked)
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

/// Atomically saves account-shared bank trunk metadata & items for `account_serial`.
pub async fn pg_save_account_trunk(
    pool: &PgPool,
    trunk: &PersistedTrunkRecord,
) -> Result<(), DbError> {
    if trunk.slot_num == 0 {
        return Ok(());
    }
    let mut tx = pool.begin().await?;
    pg_save_account_trunk_tx(&mut tx, trunk).await?;
    tx.commit().await?;
    Ok(())
}

/// Executes an ACID row-locked `CashCoin` debit on `account_billing.cash_balance` and appends
/// an immutable audit row to `cash_transactions`.
pub async fn pg_debit_cash_coins_acid(
    pool: &PgPool,
    account_serial: u32,
    char_serial: u32,
    cost: i64,
    order_ref: &str,
) -> Result<i64, DbError> {
    if cost <= 0 {
        return Err(DbError::InvalidCashDebitAmount(cost));
    }
    let mut tx = pool.begin().await?;
    let row_opt = sqlx::query(
        "SELECT cash_balance FROM account_billing WHERE account_serial = $1 FOR UPDATE",
    )
    .bind(i64::from(account_serial))
    .fetch_optional(&mut *tx)
    .await?;

    let Some(row) = row_opt else {
        return Err(DbError::BillingAccountNotFound(account_serial));
    };
    let available: i64 = row.try_get("cash_balance")?;
    let new_balance = crate::validate_cash_debit(account_serial, available, cost)?;

    sqlx::query(
        "UPDATE account_billing SET cash_balance = $1, updated_at = NOW() WHERE account_serial = $2",
    )
    .bind(new_balance)
    .bind(i64::from(account_serial))
    .execute(&mut *tx)
    .await?;

    let safe_ref: String = order_ref.chars().take(64).collect();
    sqlx::query(
        r#"
        INSERT INTO cash_transactions (account_serial, char_serial, delta_cash, balance_after, order_ref)
        VALUES ($1, $2, $3, $4, $5)
        "#,
    )
    .bind(i64::from(account_serial))
    .bind(i64::from(char_serial))
    .bind(-cost)
    .bind(new_balance)
    .bind(&safe_ref)
    .execute(&mut *tx)
    .await?;

    tx.commit().await?;
    Ok(new_balance)
}

/// Books `amount` back on the account and records it, in one transaction.
pub async fn pg_refund_cash_coins(
    pool: &PgPool,
    account_serial: u32,
    char_serial: u32,
    amount: i64,
    order_ref: &str,
) -> Result<i64, DbError> {
    if amount <= 0 {
        return Err(DbError::InvalidCashDebitAmount(amount));
    }
    let mut tx = pool.begin().await?;
    let row = sqlx::query(
        "UPDATE account_billing SET cash_balance = cash_balance + $1, updated_at = NOW() \
         WHERE account_serial = $2 RETURNING cash_balance",
    )
    .bind(amount)
    .bind(i64::from(account_serial))
    .fetch_optional(&mut *tx)
    .await?
    .ok_or(DbError::BillingAccountNotFound(account_serial))?;
    let balance: i64 = row.try_get("cash_balance")?;
    let safe_ref: String = order_ref.chars().take(64).collect();
    sqlx::query(
        "INSERT INTO cash_transactions (account_serial, char_serial, delta_cash, balance_after, order_ref) \
         VALUES ($1, $2, $3, $4, $5)",
    )
    .bind(i64::from(account_serial))
    .bind(i64::from(char_serial))
    .bind(amount)
    .bind(balance)
    .bind(&safe_ref)
    .execute(&mut *tx)
    .await?;
    tx.commit().await?;
    Ok(balance)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m4_schema_sql_contains_all_tables_and_idempotent_guards() {
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_character_items"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_account_trunk"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_account_trunk_items"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS account_billing"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_character_mounts"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS cash_transactions"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CHECK (slot_num BETWEEN 0 AND 100)"));
        assert!(M4_WORLD_SCHEMA_SQL.contains("CHECK (cash_balance >= 0)"));
    }

    #[test]
    fn persisted_trunk_record_default_and_slot_mapping_are_consistent() {
        let def = PersistedTrunkRecord::default();
        assert_eq!(def.account_serial, 0);
        assert_eq!(def.slot_num, 0);
        assert!(def.items.is_empty());

        let item = PersistedItemRow {
            storage_code: 5,
            slot_index: 3,
            item_serial: 42,
            table_code: 6,
            item_index: 108,
            dur_point: 100,
            upt_info: 0x0FFF_FFFF,
            client_index: 3,
            cs_method: 0,
            expire_t: 0,
            is_locked: false,
        };
        let trunk = PersistedTrunkRecord {
            account_serial: 777,
            slot_num: 40,
            ext_slot_num: 0,
            password: "1234".to_string(),
            hint_index: 1,
            hint_answer: "novus".to_string(),
            dalant: 250_000.0,
            gold: 1_500.0,
            items: vec![(item.clone(), 2)],
        };
        assert_eq!(trunk.items.len(), 1);
        assert_eq!(trunk.items[0].0.storage_code, 5);
        assert_eq!(trunk.items[0].1, 2);
        assert_eq!(trunk.items[0].0, item);
    }
}
