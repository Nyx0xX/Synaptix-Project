//! Unified PostgreSQL 17 (`sqlx`) persistence engine for `SynaptixZoneServer`.
//!
//! Replaces native blocking ODBC `CRFWorldDatabase` (`339` methods) and `CMainThread::DQSThread`
//! (`0x140183220`) with an async `sqlx::PgPool` worker plane that shares the ACID
//! `account_billing.cash_balance` + `cash_transactions` ledger with `SynaptixAuthServer` and
//! persists M2 `world_characters` lobby/field state without ever blocking `CMainThread::OnRun`.

#![allow(non_snake_case, non_camel_case_types)]

pub mod m10_security_audit;
pub mod m4_persistence;
pub mod m7_summons;
pub mod m8_war;
pub mod m9_social_economy;

use std::collections::HashMap;
use std::sync::{Arc, Mutex};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use sqlx::postgres::{PgPool, PgPoolOptions};
use sqlx::Row;
use thiserror::Error;
use tokio::sync::watch;
use zs_protocol::gate_wire::_REGED_AVATOR_DB;
use zs_protocol::{_CLID, _EQUIPKEY};

pub use m10_security_audit::{
    ensure_m10_schema, pg_log_security_event, SecurityAuditEvent, AUDIT_SEVERITY_CRITICAL,
    AUDIT_SEVERITY_HIGH, AUDIT_SEVERITY_INFO, AUDIT_SEVERITY_WARN, M10_SECURITY_AUDIT_DDL,
};
pub use m4_persistence::{
    ensure_m4_schema, pg_debit_cash_coins_acid, pg_refund_cash_coins, pg_load_account_trunk, pg_load_character_items,
    pg_save_account_trunk, pg_save_account_trunk_tx, pg_save_character_items,
    pg_save_character_items_tx, pg_load_character_mount, pg_save_character_mount_tx,
    MOUNT_SLOT_INDEX, M4_WORLD_SCHEMA_SQL, PersistedItemRow, PersistedTrunkRecord,
};
pub use m7_summons::{
    ensure_m7_schema, pg_load_character_animus, pg_load_character_units, pg_save_character_animus,
    pg_save_character_units, M7_SUMMONS_SCHEMA_SQL, PersistedAnimusSlot, PersistedUnitSlot,
};
pub use m8_war::{
    ensure_m8_schema, pg_load_chipwar_state, pg_record_nuclear_launch, pg_save_chipwar_state,
    pg_save_patriarch_tax, M8_SCHEMA_DDL, PersistedChipWarState, PersistedPatriarchTax,
};
pub use m9_social_economy::*;

/// Native: `GetItemUpgedLv` @ `0x140018C90` (counts active Talic socket nibbles `0..7` until `0xF`).
#[inline]
pub fn count_upgraded_talic_nibbles(dw_lv_bit: u32) -> u8 {
    if dw_lv_bit == 0 {
        return 0;
    }
    let mut lv = 0u8;
    for g in 0..7u32 {
        if ((dw_lv_bit >> (4 * g)) & 0x0F) == 0x0F {
            break;
        }
        lv += 1;
    }
    lv
}

/// Native `CRFWorldDatabase` / `CMainThread::db_*` return codes:
/// - `0`: success
/// - `24`: database error (`RET_CODE_DB_QUERY_ERR`, `.c:181251`)
/// - `25`: duplicate character name (`RET_CODE_ALREADY_REGED_AVATOR_NAME`, `.c:181324`)
pub const DB_RET_OK: u8 = 0;
pub const DB_RET_QUERY_ERR: u8 = 24;
pub const DB_RET_DUPLICATE_NAME: u8 = 25;

/// Number of hotbar/linkboard slots persisted in `world_characters.link_board_raw` (`50 * 2B = 100B`).
pub const LINK_BOARD_SLOTS: usize = 50;
pub const LINK_BOARD_RAW_LEN: usize = LINK_BOARD_SLOTS * 2;
/// Exact payload length of native `_player_macro_result_zocl` / `_player_macro_update_request_clzo` (`954B`).
pub const MACRO_RAW_LEN: usize = 954;
/// Number of 32-bit words persisted in `world_characters.window_info_raw` (`14 * 4B = 56B`).
pub const WINDOW_INFO_WORDS: usize = 14;
pub const WINDOW_INFO_RAW_LEN: usize = WINDOW_INFO_WORDS * 4;

/// Encodes `[u16; 50]` hotbar/linkboard slots into a compact 100-byte little-endian `BYTEA` blob.
pub fn encode_link_board_raw(slots: &[u16; LINK_BOARD_SLOTS]) -> Vec<u8> {
    let mut out = Vec::with_capacity(LINK_BOARD_RAW_LEN);
    for &slot in slots {
        out.extend_from_slice(&slot.to_le_bytes());
    }
    out
}

/// Decodes `world_characters.link_board_raw` (`BYTEA`) into `[u16; 50]`, defaulting to `u16::MAX`
/// (`0xFFFF`, empty slot) when `NULL` or truncated.
pub fn decode_link_board_raw(raw: Option<&[u8]>) -> [u16; LINK_BOARD_SLOTS] {
    let mut out = [u16::MAX; LINK_BOARD_SLOTS];
    if let Some(bytes) = raw {
        for (i, chunk) in bytes.chunks_exact(2).take(LINK_BOARD_SLOTS).enumerate() {
            out[i] = u16::from_le_bytes([chunk[0], chunk[1]]);
        }
    }
    out
}

/// Encodes `[u32; 14]` window settings into a 56-byte little-endian `BYTEA` blob.
pub fn encode_window_info_raw(words: &[u32; WINDOW_INFO_WORDS]) -> Vec<u8> {
    let mut out = Vec::with_capacity(WINDOW_INFO_RAW_LEN);
    for &w in words {
        out.extend_from_slice(&w.to_le_bytes());
    }
    out
}

/// Decodes `world_characters.window_info_raw` (`BYTEA`) into `[u32; 14]`, defaulting to `0`.
pub fn decode_window_info_raw(raw: Option<&[u8]>) -> [u32; WINDOW_INFO_WORDS] {
    let mut out = [0u32; WINDOW_INFO_WORDS];
    if let Some(bytes) = raw {
        for (i, chunk) in bytes.chunks_exact(4).take(WINDOW_INFO_WORDS).enumerate() {
            out[i] = u32::from_le_bytes([chunk[0], chunk[1], chunk[2], chunk[3]]);
        }
    }
    out
}

/// Idempotent M1/M2 PostgreSQL 17 `world_*` schema DDL co-located with `SynaptixAuthServer`.
pub const WORLD_SCHEMA_BOOTSTRAP_SQL: &str = r#"
CREATE SEQUENCE IF NOT EXISTS world_char_serial_seq START WITH 1 INCREMENT BY 1;
CREATE SEQUENCE IF NOT EXISTS world_item_serial_seq START WITH 1 INCREMENT BY 1;

CREATE TABLE IF NOT EXISTS world_characters (
    serial          BIGINT PRIMARY KEY DEFAULT nextval('world_char_serial_seq'),
    account_serial  BIGINT NOT NULL,
    account_id      VARCHAR(32) NOT NULL,
    slot_index      SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 2),
    char_name       VARCHAR(17) NOT NULL,
    race_sex_code   SMALLINT NOT NULL CHECK (race_sex_code BETWEEN 0 AND 4),
    class_code      VARCHAR(5) NOT NULL,
    level           SMALLINT NOT NULL DEFAULT 1,
    dalant          BIGINT NOT NULL DEFAULT 0 CHECK (dalant >= 0),
    gold            BIGINT NOT NULL DEFAULT 0 CHECK (gold >= 0),
    base_shape      BIGINT NOT NULL DEFAULT 0,
    map_index       SMALLINT NOT NULL DEFAULT 0,
    pos_x           REAL NOT NULL DEFAULT 0.0,
    pos_y           REAL NOT NULL DEFAULT 0.0,
    pos_z           REAL NOT NULL DEFAULT 0.0,
    hp              BIGINT NOT NULL DEFAULT 100,
    fp              BIGINT NOT NULL DEFAULT 100,
    sp              BIGINT NOT NULL DEFAULT 100,
    dp              BIGINT NOT NULL DEFAULT 0,
    exp             DOUBLE PRECISION NOT NULL DEFAULT 0.0,
    bag_num         SMALLINT NOT NULL DEFAULT 1,
    equip_keys      SMALLINT[] NOT NULL DEFAULT ARRAY[-1,-1,-1,-1,-1,-1,-1,-1]::SMALLINT[],
    equip_upt       BIGINT[] NOT NULL DEFAULT ARRAY[0,0,0,0,0,0,0,0]::BIGINT[],
    stat_cum        BIGINT[] NOT NULL DEFAULT ARRAY[]::BIGINT[],
    macro_raw       BYTEA,
    link_board_raw  BYTEA,
    link_lock       SMALLINT NOT NULL DEFAULT 0,
    window_info_raw BYTEA,
    block_flags     SMALLINT NOT NULL DEFAULT 0,
    is_deleted      BOOLEAN NOT NULL DEFAULT FALSE,
    last_conn_unix  BIGINT NOT NULL DEFAULT 0,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS exp DOUBLE PRECISION NOT NULL DEFAULT 0.0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS bag_num SMALLINT NOT NULL DEFAULT 1;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS equip_keys SMALLINT[] NOT NULL DEFAULT ARRAY[-1,-1,-1,-1,-1,-1,-1,-1]::SMALLINT[];
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS equip_upt BIGINT[] NOT NULL DEFAULT ARRAY[0,0,0,0,0,0,0,0]::BIGINT[];
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS stat_cum BIGINT[] NOT NULL DEFAULT ARRAY[]::BIGINT[];
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS macro_raw BYTEA;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS link_board_raw BYTEA;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS link_lock SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS window_info_raw BYTEA;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS block_flags SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS loss_exp DOUBLE PRECISION NOT NULL DEFAULT 0.0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS class_history INTEGER[] NOT NULL DEFAULT ARRAY[]::INTEGER[];
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS last_class_grade SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS class_init_count BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS max_level SMALLINT NOT NULL DEFAULT 50;
ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS extra_json TEXT NOT NULL DEFAULT '{}';
ALTER TABLE world_characters DROP CONSTRAINT IF EXISTS world_characters_char_name_key;

DROP INDEX IF EXISTS idx_world_chars_account;
CREATE UNIQUE INDEX IF NOT EXISTS idx_world_chars_account
    ON world_characters (account_serial, slot_index)
    WHERE is_deleted = FALSE;

DROP INDEX IF EXISTS idx_world_chars_name_lower;
CREATE UNIQUE INDEX IF NOT EXISTS idx_world_chars_name_lower
    ON world_characters (LOWER(char_name))
    WHERE is_deleted = FALSE;

CREATE TABLE IF NOT EXISTS world_character_sfcont (
    char_serial    BIGINT NOT NULL REFERENCES world_characters(serial) ON DELETE CASCADE,
    cont_code      SMALLINT NOT NULL CHECK (cont_code BETWEEN 0 AND 1),
    slot_index     SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 7),
    effect_code    SMALLINT NOT NULL,
    effect_index   INTEGER NOT NULL,
    lv             SMALLINT NOT NULL DEFAULT 1,
    rem_sec        INTEGER NOT NULL DEFAULT 0 CHECK (rem_sec >= 0),
    eff_serial     BIGINT NOT NULL DEFAULT 0,
    caster_serial  BIGINT NOT NULL DEFAULT 0,
    caster_name    VARCHAR(17) NOT NULL DEFAULT '',
    updated_at     TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (char_serial, cont_code, slot_index)
);

CREATE TABLE IF NOT EXISTS world_character_buddies (
    char_serial    BIGINT NOT NULL REFERENCES world_characters(serial) ON DELETE CASCADE,
    buddy_serial   BIGINT NOT NULL,
    buddy_name     VARCHAR(17) NOT NULL DEFAULT '',
    updated_at     TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (char_serial, buddy_serial)
);
"#;

#[derive(Debug, Error)]
pub enum DbError {
    #[error("PostgreSQL database error: {0}")]
    Sqlx(#[from] sqlx::Error),
    #[error("stored JSON is damaged: {0}")]
    Json(#[from] serde_json::Error),
    #[error("character {0} has no row to save")]
    NoCharacter(u32),
    #[error("invalid CashCoin debit amount {0} (must be > 0)")]
    InvalidCashDebitAmount(i64),
    #[error("insufficient CashCoin balance on account serial {account_serial}: required {required}, available {available}")]
    InsufficientCashBalance {
        account_serial: u32,
        required: i64,
        available: i64,
    },
    #[error("billing record missing for account serial {0}")]
    BillingAccountNotFound(u32),
}

#[derive(Debug, Clone)]
pub struct DbPoolConfig {
    pub url: String,
    pub max_connections: u32,
    pub min_connections: u32,
    pub connect_timeout: Duration,
}

impl Default for DbPoolConfig {
    fn default() -> Self {
        Self {
            url: "postgres://synaptix_user:CHANGE_ME_IN_LOCAL_TOML@127.0.0.1:5432/synaptix_auth"
                .to_string(),
            max_connections: 24,
            min_connections: 4,
            connect_timeout: Duration::from_secs(10),
        }
    }
}

/// Persisted active `SFCont` timed buff/debuff entry (`world_character_sfcont`, Milestone S2).
#[derive(Debug, Clone, PartialEq)]
pub struct PersistedSfContRow {
    pub cont_code: u8,
    pub slot_index: u8,
    pub effect_code: u8,
    pub effect_index: u16,
    pub lv: u8,
    pub rem_sec: u16,
    pub eff_serial: u32,
    pub caster_serial: u32,
    pub caster_name: String,
}

/// Every character starts with this level limit (native `.c:128004`).
pub const DEFAULT_MAX_LEVEL: u8 = 50;

/// Complete persisted character snapshot loaded on `[1, 14]` (`db_Load_Avator` @ `0x140141910`)
/// and saved on `[1, 6]` / disconnect (`Exit_Account_Request` @ `0x1400C9460`).
#[derive(Debug, Clone, PartialEq)]
pub struct CharacterRecord {
    pub serial: u32,
    pub account_serial: u32,
    pub account_id: String,
    pub slot_index: u8,
    pub char_name: String,
    pub race_sex_code: u8,
    pub class_code: String,
    pub level: u8,
    pub dalant: u32,
    pub gold: u32,
    pub base_shape: u32,
    pub map_index: u16,
    pub pos: [f32; 3],
    pub hp: u32,
    pub fp: u32,
    pub sp: u32,
    pub dp: u32,
    pub exp: f64,
    /// EXP lost at the last deaths that a recovery item can give back.
    pub loss_exp: f64,
    /// `Class.dat` indexes of the earlier classes, oldest first (`0xFFFF` = none).
    pub class_history: [u16; 3],
    pub last_class_grade: u8,
    /// How often the class was reset (`m_dwClassInitCnt`).
    pub class_init_count: u32,
    /// Highest level this character may reach (`m_byMaxLevel`); quests raise it.
    pub max_level: u8,
    pub bag_num: u8,
    pub equip_keys: [i16; 8],
    pub equip_upt: [u32; 8],
    pub stat_cum: [u32; 80],
    pub macro_raw: Option<Vec<u8>>,
    pub link_board: [u16; LINK_BOARD_SLOTS],
    pub link_lock: u8,
    pub window_info: [u32; WINDOW_INFO_WORDS],
    pub block_flags: u8,
    pub buddies: Vec<(u32, String)>,
    pub items: Vec<PersistedItemRow>,
    /// The worn mount (`world_character_mounts`).
    pub mount: Option<PersistedItemRow>,
    pub trunk: Option<PersistedTrunkRecord>,
    pub sf_cont: Vec<PersistedSfContRow>,
    pub quests: PersistedQuestLog,
    pub extra: PersistedCharExtra,
    pub last_conn_unix: u32,
}

impl CharacterRecord {
    /// Converts a persisted `world_characters` row into native 69-byte `_REGED_AVATOR_DB`
    /// (`CUserDB::Reged_Char_Complete` @ `0x1400C9A70`, `.c:124703-124735`).
    pub fn to_reged_avator_db(&self) -> _REGED_AVATOR_DB {
        let mut m_EquipKey = [_EQUIPKEY::EMPTY; 8];
        let mut m_byEquipLv = [0u8; 8];
        for i in 0..8 {
            m_EquipKey[i].zItemIndex = self.equip_keys[i];
            if self.equip_keys[i] >= 0 {
                m_byEquipLv[i] = count_upgraded_talic_nibbles(self.equip_upt[i]);
            }
        }
        let (dalant, gold) = if self.level == 0 {
            (0, 0)
        } else {
            (self.dalant.min(2_000_000_000), self.gold.min(500_000))
        };
        _REGED_AVATOR_DB {
            m_wszAvatorName: self.char_name.clone(),
            m_dwRecordNum: self.serial,
            m_byRaceSexCode: self.race_sex_code,
            m_bySlotIndex: self.slot_index,
            m_szClassCode: self.class_code.clone(),
            m_byLevel: self.level.max(1),
            m_dwDalant: dalant,
            m_dwGold: gold,
            m_dwBaseShape: self.base_shape,
            m_EquipKey,
            m_byEquipLv,
            m_dwLastConnTime: self.last_conn_unix,
        }
    }
}

#[inline]
pub fn current_unix_u32() -> u32 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs().min(u64::from(u32::MAX)) as u32)
        .unwrap_or(0)
}

/// Validates a `CashCoin` debit against current balance before committing an ACID ledger mutation.
pub fn validate_cash_debit(
    account_serial: u32,
    available: i64,
    cost: i64,
) -> Result<i64, DbError> {
    if cost <= 0 {
        return Err(DbError::InvalidCashDebitAmount(cost));
    }
    if available < cost {
        return Err(DbError::InsufficientCashBalance {
            account_serial,
            required: cost,
            available,
        });
    }
    Ok(available - cost)
}

/// Loads all active `SFCont` timed buffs/debuffs for `char_serial` from `world_character_sfcont`.
pub async fn pg_load_character_sfcont(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Vec<PersistedSfContRow>, DbError> {
    let rows = sqlx::query(
        "SELECT cont_code, slot_index, effect_code, effect_index, lv, rem_sec, \
         eff_serial, caster_serial, caster_name \
         FROM world_character_sfcont \
         WHERE char_serial = $1 AND rem_sec > 0 \
         ORDER BY cont_code ASC, slot_index ASC",
    )
    .bind(i64::from(char_serial))
    .fetch_all(pool)
    .await?;

    let mut out = Vec::with_capacity(rows.len());
    for r in rows {
        out.push(PersistedSfContRow {
            cont_code: r.try_get::<i16, _>("cont_code").unwrap_or(0).clamp(0, 1) as u8,
            slot_index: r.try_get::<i16, _>("slot_index").unwrap_or(0).clamp(0, 7) as u8,
            effect_code: r.try_get::<i16, _>("effect_code").unwrap_or(0).clamp(0, 255) as u8,
            effect_index: r
                .try_get::<i32, _>("effect_index")
                .unwrap_or(0)
                .clamp(0, i32::from(u16::MAX)) as u16,
            lv: r.try_get::<i16, _>("lv").unwrap_or(1).clamp(1, 7) as u8,
            rem_sec: r
                .try_get::<i32, _>("rem_sec")
                .unwrap_or(0)
                .clamp(0, i32::from(u16::MAX)) as u16,
            eff_serial: r
                .try_get::<i64, _>("eff_serial")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            caster_serial: r
                .try_get::<i64, _>("caster_serial")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            caster_name: r.try_get::<String, _>("caster_name").unwrap_or_default(),
        });
    }
    Ok(out)
}

/// Atomically replaces all active `SFCont` timed buffs/debuffs for `char_serial` inside an open transaction.
pub async fn pg_save_character_sfcont_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    char_serial: u32,
    rows: &[PersistedSfContRow],
) -> Result<(), DbError> {
    sqlx::query("DELETE FROM world_character_sfcont WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut **tx)
        .await?;

    for row in rows {
        if row.rem_sec == 0 {
            continue;
        }
        sqlx::query(
            "INSERT INTO world_character_sfcont \
             (char_serial, cont_code, slot_index, effect_code, effect_index, lv, rem_sec, \
              eff_serial, caster_serial, caster_name) \
             VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10)",
        )
        .bind(i64::from(char_serial))
        .bind(i16::from(row.cont_code.min(1)))
        .bind(i16::from(row.slot_index.min(7)))
        .bind(i16::from(row.effect_code))
        .bind(i32::from(row.effect_index))
        .bind(i16::from(row.lv.max(1)))
        .bind(i32::from(row.rem_sec))
        .bind(i64::from(row.eff_serial))
        .bind(i64::from(row.caster_serial))
        .bind(&row.caster_name)
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

/// Loads persisted buddy list `(buddy_serial, buddy_name)` for `char_serial`.
pub async fn pg_load_character_buddies(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Vec<(u32, String)>, DbError> {
    let rows = sqlx::query(
        "SELECT buddy_serial, buddy_name FROM world_character_buddies \
         WHERE char_serial = $1 ORDER BY buddy_serial ASC",
    )
    .bind(i64::from(char_serial))
    .fetch_all(pool)
    .await?;
    let mut out = Vec::with_capacity(rows.len());
    for r in rows {
        let serial = r
            .try_get::<i64, _>("buddy_serial")
            .unwrap_or(0)
            .clamp(0, i64::from(u32::MAX)) as u32;
        let name = r.try_get::<String, _>("buddy_name").unwrap_or_default();
        if serial != 0 {
            out.push((serial, name));
        }
    }
    Ok(out)
}

/// Atomically replaces all buddies for `char_serial` within an open transaction.
pub async fn pg_save_character_buddies_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    char_serial: u32,
    buddies: &[(u32, String)],
) -> Result<(), DbError> {
    sqlx::query("DELETE FROM world_character_buddies WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut **tx)
        .await?;
    for (buddy_serial, buddy_name) in buddies {
        sqlx::query(
            "INSERT INTO world_character_buddies (char_serial, buddy_serial, buddy_name) \
             VALUES ($1, $2, $3) ON CONFLICT (char_serial, buddy_serial) DO UPDATE SET \
             buddy_name = EXCLUDED.buddy_name, updated_at = NOW()",
        )
        .bind(i64::from(char_serial))
        .bind(i64::from(*buddy_serial))
        .bind(buddy_name)
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

/// Saves a whole character inside an open transaction.
pub async fn pg_save_character_tx(
    tx: &mut sqlx::Transaction<'_, sqlx::Postgres>,
    rec: &CharacterRecord,
) -> Result<(), DbError> {
    let eq_keys: Vec<i16> = rec.equip_keys.to_vec();
    let eq_upt: Vec<i64> = rec.equip_upt.iter().map(|&u| i64::from(u)).collect();
    let stat_cum: Vec<i64> = rec.stat_cum.iter().map(|&s| i64::from(s)).collect();
    let class_history: Vec<i32> = rec.class_history.iter().map(|&i| i32::from(i)).collect();
    let macro_raw: Option<&[u8]> = rec
        .macro_raw
        .as_deref()
        .filter(|b| b.len() == MACRO_RAW_LEN);
    let link_board_raw = encode_link_board_raw(&rec.link_board);
    let window_info_raw = encode_window_info_raw(&rec.window_info);
    let now_unix = current_unix_u32();


    let res = sqlx::query(
        "UPDATE world_characters SET \
         class_code = $1, base_shape = $2, level = $3, dalant = $4, gold = $5, map_index = $6, \
         pos_x = $7, pos_y = $8, pos_z = $9, hp = $10, fp = $11, sp = $12, dp = $13, \
         exp = $14, bag_num = $15, equip_keys = $16, equip_upt = $17, stat_cum = $18, \
         macro_raw = $19, link_board_raw = $20, link_lock = $21, \
         window_info_raw = $22, block_flags = $23, \
         last_conn_unix = $24, loss_exp = $25, class_history = $26, \
         last_class_grade = $27, class_init_count = $28, max_level = $29, extra_json = $30, \
         updated_at = NOW() \
         WHERE serial = $31 AND account_serial = $32 AND is_deleted = FALSE",
    )
    .bind(&rec.class_code)
    .bind(i64::from(rec.base_shape))
    .bind(i16::from(rec.level.max(1)))
    .bind(i64::from(rec.dalant))
    .bind(i64::from(rec.gold))
    .bind(i16::try_from(rec.map_index).unwrap_or(0))
    .bind(rec.pos[0])
    .bind(rec.pos[1])
    .bind(rec.pos[2])
    .bind(i64::from(rec.hp))
    .bind(i64::from(rec.fp))
    .bind(i64::from(rec.sp))
    .bind(i64::from(rec.dp))
    .bind(rec.exp)
    .bind(i16::from(rec.bag_num.max(1)))
    .bind(eq_keys)
    .bind(eq_upt)
    .bind(stat_cum)
    .bind(macro_raw)
    .bind(link_board_raw)
    .bind(i16::from(rec.link_lock))
    .bind(window_info_raw)
    .bind(i16::from(rec.block_flags))
    .bind(i64::from(now_unix))
    .bind(rec.loss_exp)
    .bind(class_history)
    .bind(i16::from(rec.last_class_grade))
    .bind(i64::from(rec.class_init_count))
    .bind(i16::from(rec.max_level))
    .bind(serde_json::to_string(&rec.extra)?)
    .bind(i64::from(rec.serial))
    .bind(i64::from(rec.account_serial))
    .execute(&mut **tx)
    .await?;
    if res.rows_affected() != 1 {
        return Err(DbError::NoCharacter(rec.serial));
    }
    pg_save_character_items_tx(tx, rec.serial, &rec.items).await?;
    pg_save_character_mount_tx(tx, rec.serial, rec.mount.as_ref()).await?;
    if let Some(ref trunk) = rec.trunk {
        pg_save_account_trunk_tx(tx, trunk).await?;
    }
    pg_save_character_sfcont_tx(tx, rec.serial, &rec.sf_cont).await?;
    pg_save_character_quests_tx(tx, rec.serial, &rec.quests).await?;
    pg_save_character_buddies_tx(tx, rec.serial, &rec.buddies).await
}

/// Async requests pushed from `CMainThread::OnRun` (`PushDQSData` @ `0x140189680` replacement)
/// to the `tokio` PostgreSQL 17 worker pool without blocking the simulation tick thread.
#[derive(Debug, Clone)]
pub enum DqsRequest {
    /// Native: `CMainThread::db_Reged_Avator` @ `0x140141060` (`.c:181212-181305`)
    LoadRegedAvators {
        id_world: _CLID,
        account_serial: u32,
        account_id: String,
    },
    /// Native: `CMainThread::db_Insert_Avator` @ `0x1401416C0` (`.c:181306-181354`)
    InsertAvator {
        id_world: _CLID,
        account_serial: u32,
        account_id: String,
        slot_index: u8,
        char_name: String,
        race_sex_code: u8,
        class_code: String,
        base_shape: u32,
        start_map_index: u16,
        start_pos: [f32; 3],
    },
    /// Native: `CMainThread::db_Delete_Avator` @ `0x1401418B0` (`.c:181355-181376`)
    DeleteAvator {
        id_world: _CLID,
        account_serial: u32,
        slot_index: u8,
        avator_serial: u32,
    },
    /// Native: query 0x92 of the rename potion (`.c:167290`)
    RenameAvator {
        id_world: _CLID,
        account_serial: u32,
        avator_serial: u32,
        name: String,
    },
    /// Native: `CMainThread::db_Load_Avator` @ `0x140141910` (`.c:181377-181968`)
    LoadAvator {
        id_world: _CLID,
        account_serial: u32,
        slot_index: u8,
        avator_serial: u32,
    },
    /// Native: `CUserDB::Exit_Account_Request` (`0x1400C9460`) & `CUserDB::Lobby_Char_Request` (`0x1400CB5D0`)
    SaveAvatorLogout {
        id_world: _CLID,
        account_serial: u32,
        return_to_lobby: bool,
        record: Box<CharacterRecord>,
    },
    /// Query live `account_billing.cash_balance` from shared `SynaptixAuthServer` PostgreSQL schema.
    QueryCashBalance {
        id_world: _CLID,
        account_serial: u32,
    },
    /// ACID PostgreSQL 17 `CashCoin` debit for `CashItemRemoteStore::BuyByCash` (`0x14026B410`).
    PurchaseCashItems {
        id_world: _CLID,
        account_serial: u32,
        char_serial: u32,
        request_id: u64,
        total_cash_cost: i64,
        order_ref: String,
    },
    /// Gives cash back when the bought items could not be delivered (`_all_rollback`, `.c:320537`).
    /// Answered with [`DqsCompletion::CashBalanceResult`].
    RefundCashItems {
        id_world: _CLID,
        account_serial: u32,
        char_serial: u32,
        amount: i64,
        order_ref: String,
    },
    /// Async load of shared account bank trunk (`world_account_trunk` + `world_account_trunk_items`).
    LoadAccountTrunk {
        id_world: _CLID,
        account_serial: u32,
    },
    /// Async atomic save of shared account bank trunk (`world_account_trunk` + `world_account_trunk_items`).
    SaveAccountTrunk {
        id_world: _CLID,
        account_serial: u32,
        trunk: Box<PersistedTrunkRecord>,
    },
    /// First request of the server: guilds, auction house, mailboxes, world state.
    LoadWorld,
    /// Changed world rows and the characters that took part, all or nothing.
    SaveWorld {
        changes: WorldChanges,
        characters: Vec<CharacterRecord>,
    },
}

/// Async completions drained at the top of `CMainThread::OnRun` (`DQSCompleteProcess` @ `0x140186A80`).
#[derive(Debug, Clone)]
pub enum DqsCompletion {
    /// Native: `CMainThread::Reged_Avator_Complete` @ `0x1401880A0` -> `CUserDB::Reged_Char_Complete` @ `0x1400C9A70`
    RegedAvatorsLoaded {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        characters: Vec<_REGED_AVATOR_DB>,
    },
    /// Native: `CUserDB::Insert_Char_Complete` @ `0x1400CA3A0`
    AvatorInserted {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        character: Option<_REGED_AVATOR_DB>,
    },
    /// Native: `CUserDB::Delete_Char_Complete` @ `0x1400CA730`
    AvatorDeleted {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        slot_index: u8,
    },
    AvatorRenamed {
        id_world: _CLID,
        avator_serial: u32,
        name: String,
        ret_code: u8,
    },
    /// Native: `CUserDB::Select_Char_Complete` @ `0x1400CABD0`
    AvatorLoaded {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        slot_index: u8,
        character: Option<Box<CharacterRecord>>,
    },
    /// Native: `CUserDB::Exit_Account_Complete` (`0x1400C97A0`) & `CUserDB::Lobby_Char_Complete` (`0x1400CB920`)
    AvatorLogoutSaved {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        return_to_lobby: bool,
    },
    CashBalanceResult {
        id_world: _CLID,
        account_serial: u32,
        cash_balance: i64,
    },
    CashPurchaseCompleted {
        id_world: _CLID,
        account_serial: u32,
        request_id: u64,
        result: Result<i64, String>,
    },
    AccountTrunkLoaded {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
        trunk: Option<Box<PersistedTrunkRecord>>,
    },
    AccountTrunkSaved {
        id_world: _CLID,
        account_serial: u32,
        ret_code: u8,
    },
    /// `None` when the database could not be read.
    WorldLoaded(Option<(WorldRows, Vec<CharacterName>)>),
    WorldSaved { ok: bool },
}

/// The next request, or `None` when the worker has to stop. After the shutdown signal the queue is
/// still worked off, because the last requests of the simulation save everybody who was online.
async fn next_request(
    req_rx: &flume::Receiver<DqsRequest>,
    shutdown_rx: &mut watch::Receiver<bool>,
) -> Option<DqsRequest> {
    if !*shutdown_rx.borrow() {
        tokio::select! {
            req = req_rx.recv_async() => return req.ok(),
            _ = async { while !*shutdown_rx.borrow() && shutdown_rx.changed().await.is_ok() {} } => {}
        }
    }
    tokio::time::timeout(Duration::from_secs(2), req_rx.recv_async()).await.ok()?.ok()
}

/// Shared PostgreSQL 17 repository handle (`CMainThread::DatabaseInit` @ `0x140181B90`).
#[derive(Clone)]
pub struct WorldRepository {
    pool: PgPool,
}

/// The player only sees "Error: Character creation", so the database's reason goes to the log.
fn add_char_db_error(stage: &str, error: &sqlx::Error) -> (u8, Option<_REGED_AVATOR_DB>) {
    tracing::warn!(stage, %error, "add character: database error");
    (DB_RET_QUERY_ERR, None)
}

impl WorldRepository {
    /// Connects to PostgreSQL 17 and verifies pool liveness.
    /// Native counterpart: `CMainThread::DatabaseInit` @ `0x140181B90` (`.c:209614-209688`).
    pub async fn connect(cfg: &DbPoolConfig) -> Result<Self, DbError> {
        let pool = PgPoolOptions::new()
            .max_connections(cfg.max_connections.max(1))
            .min_connections(cfg.min_connections)
            .acquire_timeout(cfg.connect_timeout)
            .connect(&cfg.url)
            .await?;
        Ok(Self { pool })
    }

    /// Constructs a lazy pool without opening network sockets immediately (useful for dry-runs/tests).
    pub fn connect_lazy(cfg: &DbPoolConfig) -> Result<Self, DbError> {
        let pool = PgPoolOptions::new()
            .max_connections(cfg.max_connections.max(1))
            .min_connections(cfg.min_connections)
            .acquire_timeout(cfg.connect_timeout)
            .connect_lazy(&cfg.url)?;
        Ok(Self { pool })
    }

    pub fn pool(&self) -> &PgPool {
        &self.pool
    }

    /// Bootstraps M1–M4 `world_*` & `account_billing` DDL idempotently.
    pub async fn ensure_world_schema(&self) -> Result<(), DbError> {
        sqlx::raw_sql(WORLD_SCHEMA_BOOTSTRAP_SQL)
            .execute(&self.pool)
            .await?;
        self.ensure_m4_schema().await?;
        Ok(())
    }

    /// Bootstraps M4 item, account trunk, and unified billing DDL idempotently.
    pub async fn ensure_m4_schema(&self) -> Result<(), DbError> {
        ensure_m4_schema(&self.pool).await
    }

    /// Idempotent PostgreSQL 17 bootstrap for M7 `world_character_units` & `world_character_animus`.
    pub async fn ensure_m7_schema(&self) -> Result<(), DbError> {
        ensure_m7_schema(&self.pool).await
    }

    /// Idempotent PostgreSQL 17 bootstrap for M8 Chip War, Patriarch, Tax, and Nuclear tables.
    pub async fn ensure_m8_schema(&self) -> Result<(), DbError> {
        ensure_m8_schema(&self.pool).await
    }

    /// Idempotent PostgreSQL 17 bootstrap for M9 Guild, Auction House, Post, and Quest tables.
    pub async fn ensure_m9_schema(&self) -> Result<(), DbError> {
        ensure_m9_schema(&self.pool).await
    }

    /// Idempotent PostgreSQL 17 bootstrap for M10 `world_security_audit_log`.
    pub async fn ensure_m10_schema(&self) -> Result<(), DbError> {
        ensure_m10_schema(&self.pool).await
    }

    /// Reads `account_billing.cash_balance` directly from the shared `SynaptixAuthServer` table.
    pub async fn get_cash_balance(&self, account_serial: u32) -> Result<i64, DbError> {
        let row: Option<(i64,)> = sqlx::query_as(
            "SELECT cash_balance FROM account_billing WHERE account_serial = $1",
        )
        .bind(i64::from(account_serial))
        .fetch_optional(&self.pool)
        .await?;
        Ok(row.map(|(b,)| b).unwrap_or(0))
    }

    /// Executes an atomic `SELECT ... FOR UPDATE` debit on `account_billing.cash_balance`
    /// and appends an immutable `cash_transactions` audit row in one PostgreSQL 17 transaction.
    pub async fn debit_cash_coin(
        &self,
        account_serial: u32,
        cost: i64,
        reason: &str,
    ) -> Result<i64, DbError> {
        pg_debit_cash_coins_acid(&self.pool, account_serial, 0, cost, reason).await
    }

    fn decode_pg_character_row(r: &sqlx::postgres::PgRow) -> CharacterRecord {
        let eq_keys_vec: Vec<i16> = r.try_get("equip_keys").unwrap_or_default();
        let eq_upt_vec: Vec<i64> = r.try_get("equip_upt").unwrap_or_default();
        let stat_vec: Vec<i64> = r.try_get("stat_cum").unwrap_or_default();

        let mut equip_keys = [-1i16; 8];
        for (i, &k) in eq_keys_vec.iter().take(8).enumerate() {
            equip_keys[i] = k;
        }
        let mut equip_upt = [0u32; 8];
        for (i, &u) in eq_upt_vec.iter().take(8).enumerate() {
            equip_upt[i] = u.clamp(0, i64::from(u32::MAX)) as u32;
        }
        let mut stat_cum = [0u32; 80];
        for (i, &s) in stat_vec.iter().take(80).enumerate() {
            stat_cum[i] = s.clamp(0, i64::from(u32::MAX)) as u32;
        }
        let history: Vec<i32> = r.try_get("class_history").unwrap_or_default();
        let class_history = std::array::from_fn(|i| {
            history.get(i).and_then(|v| u16::try_from(*v).ok()).unwrap_or(u16::MAX)
        });
        let macro_raw = r
            .try_get::<Option<Vec<u8>>, _>("macro_raw")
            .ok()
            .flatten()
            .filter(|b| b.len() == MACRO_RAW_LEN);
        let link_board_raw = r
            .try_get::<Option<Vec<u8>>, _>("link_board_raw")
            .ok()
            .flatten();
        let link_board = decode_link_board_raw(link_board_raw.as_deref());
        let link_lock = r.try_get::<i16, _>("link_lock").unwrap_or(0).clamp(0, 255) as u8;
        let window_info_raw = r
            .try_get::<Option<Vec<u8>>, _>("window_info_raw")
            .ok()
            .flatten();
        let window_info = decode_window_info_raw(window_info_raw.as_deref());
        let block_flags = r.try_get::<i16, _>("block_flags").unwrap_or(0).clamp(0, 255) as u8;

        CharacterRecord {
            serial: r
                .try_get::<i64, _>("serial")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            account_serial: r
                .try_get::<i64, _>("account_serial")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            account_id: r.try_get::<String, _>("account_id").unwrap_or_default(),
            slot_index: r.try_get::<i16, _>("slot_index").unwrap_or(0).clamp(0, 2) as u8,
            char_name: r.try_get::<String, _>("char_name").unwrap_or_default(),
            race_sex_code: r
                .try_get::<i16, _>("race_sex_code")
                .unwrap_or(0)
                .clamp(0, 4) as u8,
            class_code: r.try_get::<String, _>("class_code").unwrap_or_default(),
            level: r.try_get::<i16, _>("level").unwrap_or(1).clamp(0, 255) as u8,
            dalant: r
                .try_get::<i64, _>("dalant")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            gold: r
                .try_get::<i64, _>("gold")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            base_shape: r
                .try_get::<i64, _>("base_shape")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            map_index: r.try_get::<i16, _>("map_index").unwrap_or(0).max(0) as u16,
            pos: [
                r.try_get::<f32, _>("pos_x").unwrap_or(0.0),
                r.try_get::<f32, _>("pos_y").unwrap_or(0.0),
                r.try_get::<f32, _>("pos_z").unwrap_or(0.0),
            ],
            hp: r
                .try_get::<i64, _>("hp")
                .unwrap_or(100)
                .clamp(0, i64::from(u32::MAX)) as u32,
            fp: r
                .try_get::<i64, _>("fp")
                .unwrap_or(100)
                .clamp(0, i64::from(u32::MAX)) as u32,
            sp: r
                .try_get::<i64, _>("sp")
                .unwrap_or(100)
                .clamp(0, i64::from(u32::MAX)) as u32,
            dp: r
                .try_get::<i64, _>("dp")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            exp: r.try_get::<f64, _>("exp").unwrap_or(0.0),
            loss_exp: r.try_get::<f64, _>("loss_exp").unwrap_or(0.0),
            class_history,
            last_class_grade: r
                .try_get::<i16, _>("last_class_grade")
                .unwrap_or(0)
                .clamp(0, 3) as u8,
            class_init_count: r
                .try_get::<i64, _>("class_init_count")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
            max_level: r
                .try_get::<i16, _>("max_level")
                .unwrap_or(i16::from(DEFAULT_MAX_LEVEL))
                .clamp(1, 255) as u8,
            bag_num: r.try_get::<i16, _>("bag_num").unwrap_or(1).clamp(1, 5) as u8,
            equip_keys,
            equip_upt,
            stat_cum,
            macro_raw,
            link_board,
            link_lock,
            window_info,
            block_flags,
            buddies: Vec::new(),
            items: Vec::new(),
            mount: None,
            trunk: None,
            sf_cont: Vec::new(),
            quests: PersistedQuestLog::default(),
            extra: r
                .try_get::<String, _>("extra_json")
                .ok()
                .and_then(|json| serde_json::from_str(&json).ok())
                .unwrap_or_default(),
            last_conn_unix: r
                .try_get::<i64, _>("last_conn_unix")
                .unwrap_or(0)
                .clamp(0, i64::from(u32::MAX)) as u32,
        }
    }

    /// Native: `CMainThread::db_Reged_Avator` @ `0x140141060` (`.c:181212-181305`).
    pub async fn load_reged_avators(
        &self,
        account_serial: u32,
    ) -> Result<Vec<_REGED_AVATOR_DB>, DbError> {
        let rows = sqlx::query(
            "SELECT serial, account_serial, account_id, slot_index, char_name, race_sex_code, \
             class_code, level, dalant, gold, base_shape, map_index, pos_x, pos_y, pos_z, \
             hp, fp, sp, dp, exp, bag_num, equip_keys, equip_upt, stat_cum, last_conn_unix \
             FROM world_characters \
             WHERE account_serial = $1 AND is_deleted = FALSE \
             ORDER BY slot_index ASC LIMIT 3",
        )
        .bind(i64::from(account_serial))
        .fetch_all(&self.pool)
        .await?;

        Ok(rows
            .iter()
            .map(|r| Self::decode_pg_character_row(r).to_reged_avator_db())
            .collect())
    }

    /// Native: `CMainThread::db_Insert_Avator` @ `0x1401416C0` (`.c:181306-181354`).
    #[allow(clippy::too_many_arguments)]
    pub async fn insert_avator(
        &self,
        account_serial: u32,
        account_id: &str,
        slot_index: u8,
        char_name: &str,
        race_sex_code: u8,
        class_code: &str,
        base_shape: u32,
        start_map_index: u16,
        start_pos: [f32; 3],
    ) -> (u8, Option<_REGED_AVATOR_DB>) {
        let mut tx = match self.pool.begin().await {
            Ok(tx) => tx,
            Err(e) => return add_char_db_error("begin", &e),
        };

        let dup_name: Result<Option<(i64,)>, _> = sqlx::query_as(
            "SELECT serial FROM world_characters WHERE LOWER(char_name) = LOWER($1) AND is_deleted = FALSE LIMIT 1",
        )
        .bind(char_name)
        .fetch_optional(&mut *tx)
        .await;
        match dup_name {
            Ok(Some(_)) => return (DB_RET_DUPLICATE_NAME, None),
            Err(e) => return add_char_db_error("name check", &e),
            Ok(None) => {}
        }

        let slot_occupied: Result<Option<(i64,)>, _> = sqlx::query_as(
            "SELECT serial FROM world_characters WHERE account_serial = $1 AND slot_index = $2 AND is_deleted = FALSE LIMIT 1",
        )
        .bind(i64::from(account_serial))
        .bind(i16::from(slot_index))
        .fetch_optional(&mut *tx)
        .await;
        match slot_occupied {
            Ok(None) => {}
            Ok(Some(_)) => return (DB_RET_QUERY_ERR, None),
            Err(e) => return add_char_db_error("slot check", &e),
        }

        let now_unix = current_unix_u32();
        let inserted: Result<(i64,), _> = sqlx::query_as(
            "INSERT INTO world_characters \
             (account_serial, account_id, slot_index, char_name, race_sex_code, class_code, \
              level, dalant, gold, base_shape, map_index, pos_x, pos_y, pos_z, hp, fp, sp, dp, last_conn_unix) \
             VALUES ($1, $2, $3, $4, $5, $6, 1, 0, 0, $7, $8, $9, $10, $11, 200, 120, 200, 0, $12) \
             RETURNING serial",
        )
        .bind(i64::from(account_serial))
        .bind(account_id)
        .bind(i16::from(slot_index))
        .bind(char_name)
        .bind(i16::from(race_sex_code))
        .bind(class_code)
        .bind(i64::from(base_shape))
        .bind(i16::try_from(start_map_index).unwrap_or(0))
        .bind(start_pos[0])
        .bind(start_pos[1])
        .bind(start_pos[2])
        .bind(i64::from(now_unix))
        .fetch_one(&mut *tx)
        .await;

        let serial_i64 = match inserted {
            Ok((serial,)) => serial,
            Err(sqlx::Error::Database(db_err))
                if db_err.code().as_deref() == Some("23505")
                    && db_err.constraint().is_some_and(|c| c.contains("name")) =>
            {
                return (DB_RET_DUPLICATE_NAME, None);
            }
            Err(e) => return add_char_db_error("insert", &e),
        };
        if let Err(e) = tx.commit().await {
            return add_char_db_error("commit", &e);
        }

        let rec = CharacterRecord {
            serial: serial_i64 as u32,
            account_serial,
            account_id: account_id.to_string(),
            slot_index,
            char_name: char_name.to_string(),
            race_sex_code,
            class_code: class_code.to_string(),
            level: 1,
            dalant: 0,
            gold: 0,
            base_shape,
            map_index: start_map_index,
            pos: start_pos,
            hp: 200,
            fp: 120,
            sp: 200,
            dp: 0,
            exp: 0.0,
                    loss_exp: 0.0,
                    class_history: [u16::MAX; 3],
                    last_class_grade: 0,
                    class_init_count: 0,
                    max_level: DEFAULT_MAX_LEVEL,
            bag_num: 1,
            equip_keys: [-1; 8],
            equip_upt: [0; 8],
            stat_cum: [0; 80],
            macro_raw: None,
            link_board: [u16::MAX; LINK_BOARD_SLOTS],
            link_lock: 0,
            window_info: [0; WINDOW_INFO_WORDS],
            block_flags: 0,
            buddies: Vec::new(),
            items: Vec::new(),
            mount: None,
            trunk: None,
            sf_cont: Vec::new(),
            quests: PersistedQuestLog::default(),
            extra: PersistedCharExtra::default(),
            last_conn_unix: now_unix,
        };
        (DB_RET_OK, Some(rec.to_reged_avator_db()))
    }

    /// Native: `CMainThread::db_Delete_Avator` @ `0x1401418B0` (soft-deletes active character row).
    pub async fn delete_avator(&self, account_serial: u32, avator_serial: u32) -> u8 {
        let res = sqlx::query(
            "UPDATE world_characters SET is_deleted = TRUE, updated_at = NOW() \
             WHERE serial = $1 AND account_serial = $2 AND is_deleted = FALSE",
        )
        .bind(i64::from(avator_serial))
        .bind(i64::from(account_serial))
        .execute(&self.pool)
        .await;

        match res {
            Ok(done) if done.rows_affected() == 1 => DB_RET_OK,
            _ => DB_RET_QUERY_ERR,
        }
    }

    /// The unique index on the lower-case name refuses a taken name.
    pub async fn rename_avator(&self, account_serial: u32, avator_serial: u32, name: &str) -> u8 {
        let res = sqlx::query(
            "UPDATE world_characters SET char_name = $3, updated_at = NOW() \
             WHERE serial = $1 AND account_serial = $2 AND is_deleted = FALSE",
        )
        .bind(i64::from(avator_serial))
        .bind(i64::from(account_serial))
        .bind(name)
        .execute(&self.pool)
        .await;
        match res {
            Ok(done) if done.rows_affected() == 1 => DB_RET_OK,
            _ => DB_RET_QUERY_ERR,
        }
    }

    /// Native: `CMainThread::db_Load_Avator` @ `0x140141910`.
    pub async fn load_avator(
        &self,
        account_serial: u32,
        avator_serial: u32,
    ) -> (u8, Option<CharacterRecord>) {
        let row = sqlx::query(
            "SELECT serial, account_serial, account_id, slot_index, char_name, race_sex_code, \
             class_code, level, dalant, gold, base_shape, map_index, pos_x, pos_y, pos_z, \
             hp, fp, sp, dp, exp, loss_exp, class_history, last_class_grade, class_init_count, max_level, \
             bag_num, equip_keys, equip_upt, stat_cum, macro_raw, link_board_raw, link_lock, window_info_raw, block_flags, last_conn_unix, extra_json \
             FROM world_characters \
             WHERE serial = $1 AND account_serial = $2 AND is_deleted = FALSE LIMIT 1",
        )
        .bind(i64::from(avator_serial))
        .bind(i64::from(account_serial))
        .fetch_optional(&self.pool)
        .await;

        match row {
            Ok(Some(r)) => {
                let mut rec = Self::decode_pg_character_row(&r);
                let Ok(items) = pg_load_character_items(&self.pool, rec.serial).await else {
                    return (DB_RET_QUERY_ERR, None);
                };
                let Ok(trunk) = pg_load_account_trunk(&self.pool, account_serial).await else {
                    return (DB_RET_QUERY_ERR, None);
                };
                let Ok(sf_cont) = pg_load_character_sfcont(&self.pool, rec.serial).await else {
                    return (DB_RET_QUERY_ERR, None);
                };
                let Ok(quests) = pg_load_character_quests(&self.pool, rec.serial).await else {
                    return (DB_RET_QUERY_ERR, None);
                };
                let Ok(mount) = pg_load_character_mount(&self.pool, rec.serial).await else {
                    return (DB_RET_QUERY_ERR, None);
                };
                rec.mount = mount;
                rec.quests = quests;
                let buddies = pg_load_character_buddies(&self.pool, rec.serial)
                    .await
                    .unwrap_or_default();
                rec.items = items;
                rec.trunk = if trunk.slot_num > 0 { Some(trunk) } else { None };
                rec.sf_cont = sf_cont;
                rec.buddies = buddies;
                (DB_RET_OK, Some(rec))
            }
            _ => (DB_RET_QUERY_ERR, None),
        }
    }

    /// Persists character state, inventory items, and account trunk atomically in a single
    /// PostgreSQL 17 transaction on logout or return-to-lobby.
    pub async fn save_avator_logout(&self, rec: &CharacterRecord) -> u8 {
        match self.save_world(&WorldChanges::new(), std::slice::from_ref(rec)).await {
            Ok(()) => DB_RET_OK,
            Err(e) => {
                tracing::error!(serial = rec.serial, "character was not saved: {e}");
                DB_RET_QUERY_ERR
            }
        }
    }

    /// Spawns the non-blocking async DQS worker plane replacing `CMainThread::DQSThread` (`0x140183220`).
    pub fn spawn_dqs_worker(
        self,
        req_rx: flume::Receiver<DqsRequest>,
        done_tx: flume::Sender<DqsCompletion>,
        mut shutdown_rx: watch::Receiver<bool>,
    ) -> tokio::task::JoinHandle<()> {
        tokio::spawn(async move {
            while let Some(req) = next_request(&req_rx, &mut shutdown_rx).await {
                match req {
                    DqsRequest::QueryCashBalance { id_world, account_serial } => {
                        let cash_balance = self.get_cash_balance(account_serial).await.unwrap_or(0);
                        let _ = done_tx.try_send(DqsCompletion::CashBalanceResult {
                            id_world,
                            account_serial,
                            cash_balance,
                        });
                    }
                    DqsRequest::LoadRegedAvators { id_world, account_serial, .. } => {
                        let (ret_code, characters) = match self.load_reged_avators(account_serial).await {
                            Ok(chars) => (DB_RET_OK, chars),
                            Err(_) => (DB_RET_QUERY_ERR, Vec::new()),
                        };
                        let _ = done_tx.try_send(DqsCompletion::RegedAvatorsLoaded {
                            id_world,
                            account_serial,
                            ret_code,
                            characters,
                        });
                    }
                    DqsRequest::InsertAvator {
                        id_world,
                        account_serial,
                        account_id,
                        slot_index,
                        char_name,
                        race_sex_code,
                        class_code,
                        base_shape,
                        start_map_index,
                        start_pos,
                    } => {
                        let (ret_code, character) = self
                            .insert_avator(
                                account_serial,
                                &account_id,
                                slot_index,
                                &char_name,
                                race_sex_code,
                                &class_code,
                                base_shape,
                                start_map_index,
                                start_pos,
                            )
                            .await;
                        let _ = done_tx.try_send(DqsCompletion::AvatorInserted {
                            id_world,
                            account_serial,
                            ret_code,
                            character,
                        });
                    }
                    DqsRequest::DeleteAvator {
                        id_world,
                        account_serial,
                        slot_index,
                        avator_serial,
                    } => {
                        let ret_code = self.delete_avator(account_serial, avator_serial).await;
                        let _ = done_tx.try_send(DqsCompletion::AvatorDeleted {
                            id_world,
                            account_serial,
                            ret_code,
                            slot_index,
                        });
                    }
                    DqsRequest::RenameAvator { id_world, account_serial, avator_serial, name } => {
                        let ret_code = self.rename_avator(account_serial, avator_serial, &name).await;
                        let _ = done_tx.try_send(DqsCompletion::AvatorRenamed {
                            id_world,
                            avator_serial,
                            name,
                            ret_code,
                        });
                    }
                    DqsRequest::LoadAvator {
                        id_world,
                        account_serial,
                        slot_index,
                        avator_serial,
                    } => {
                        let (ret_code, character) =
                            self.load_avator(account_serial, avator_serial).await;
                        let _ = done_tx.try_send(DqsCompletion::AvatorLoaded {
                            id_world,
                            account_serial,
                            ret_code,
                            slot_index,
                            character: character.map(Box::new),
                        });
                    }
                    DqsRequest::SaveAvatorLogout {
                        id_world,
                        account_serial,
                        return_to_lobby,
                        record,
                    } => {
                        let ret_code = self.save_avator_logout(&record).await;
                        let _ = done_tx.try_send(DqsCompletion::AvatorLogoutSaved {
                            id_world,
                            account_serial,
                            ret_code,
                            return_to_lobby,
                        });
                    }
                    DqsRequest::PurchaseCashItems {
                        id_world,
                        account_serial,
                        char_serial,
                        request_id,
                        total_cash_cost,
                        order_ref,
                    } => {
                        let result = pg_debit_cash_coins_acid(
                            &self.pool,
                            account_serial,
                            char_serial,
                            total_cash_cost,
                            &order_ref,
                        )
                        .await
                        .map_err(|e| e.to_string());
                        let _ = done_tx.try_send(DqsCompletion::CashPurchaseCompleted {
                            id_world,
                            account_serial,
                            request_id,
                            result,
                        });
                    }
                    DqsRequest::RefundCashItems {
                        id_world,
                        account_serial,
                        char_serial,
                        amount,
                        order_ref,
                    } => {
                        let result = pg_refund_cash_coins(
                            &self.pool,
                            account_serial,
                            char_serial,
                            amount,
                            &order_ref,
                        )
                        .await;
                        match result {
                            Ok(cash_balance) => {
                                let _ = done_tx.try_send(DqsCompletion::CashBalanceResult {
                                    id_world,
                                    account_serial,
                                    cash_balance,
                                });
                            }
                            Err(err) => tracing::error!(
                                account_serial, amount, %order_ref, %err,
                                "cash refund failed, refund this order by hand"
                            ),
                        }
                    }
                    DqsRequest::LoadAccountTrunk {
                        id_world,
                        account_serial,
                    } => {
                        let (ret_code, trunk) = match pg_load_account_trunk(&self.pool, account_serial).await {
                            Ok(t) => (DB_RET_OK, Some(Box::new(t))),
                            Err(_) => (DB_RET_QUERY_ERR, None),
                        };
                        let _ = done_tx.try_send(DqsCompletion::AccountTrunkLoaded {
                            id_world,
                            account_serial,
                            ret_code,
                            trunk,
                        });
                    }
                    DqsRequest::LoadWorld => {
                        let world = self.load_world().await;
                        if let Err(e) = &world {
                            tracing::error!("the world state could not be loaded: {e}");
                        }
                        let _ = done_tx.try_send(DqsCompletion::WorldLoaded(world.ok()));
                    }
                    DqsRequest::SaveWorld { changes, characters } => {
                        let saved = self.save_world_or_parts(&changes, &characters).await;
                        let _ = done_tx.try_send(DqsCompletion::WorldSaved { ok: saved.is_ok() });
                    }
                    DqsRequest::SaveAccountTrunk {
                        id_world,
                        account_serial,
                        trunk,
                    } => {
                        let ret_code = match pg_save_account_trunk(&self.pool, &trunk).await {
                            Ok(()) => DB_RET_OK,
                            Err(_) => DB_RET_QUERY_ERR,
                        };
                        let _ = done_tx.try_send(DqsCompletion::AccountTrunkSaved {
                            id_world,
                            account_serial,
                            ret_code,
                        });
                    }
                }
            }
        })
    }
}

#[derive(Default)]
struct InMemoryState {
    next_serial: u32,
    records: HashMap<u32, (bool, CharacterRecord)>,
    trunks: HashMap<u32, PersistedTrunkRecord>,
    cash_balances: HashMap<u32, i64>,
    world: WorldRows,
}

/// Deterministic in-memory `DqsRequest` backend enabling self-contained `:27780` + `:29000`
/// end-to-end integration tests and offline dev smoke tests when PostgreSQL 17 is not running.
#[derive(Clone, Default)]
pub struct InMemoryCharacterStore {
    inner: Arc<Mutex<InMemoryState>>,
}

impl InMemoryCharacterStore {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn set_cash_balance(&self, account_serial: u32, balance: i64) {
        if let Ok(mut st) = self.inner.lock() {
            st.cash_balances.insert(account_serial, balance.max(0));
        }
    }

    pub fn handle_request(&self, req: DqsRequest) -> DqsCompletion {
        let Ok(mut st) = self.inner.lock() else {
            return match req {
                DqsRequest::LoadRegedAvators { id_world, account_serial, .. } => {
                    DqsCompletion::RegedAvatorsLoaded {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        characters: Vec::new(),
                    }
                }
                DqsRequest::InsertAvator { id_world, account_serial, .. } => {
                    DqsCompletion::AvatorInserted {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        character: None,
                    }
                }
                DqsRequest::DeleteAvator { id_world, account_serial, slot_index, .. } => {
                    DqsCompletion::AvatorDeleted {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        slot_index,
                    }
                }
                DqsRequest::RenameAvator { id_world, avator_serial, name, .. } => {
                    DqsCompletion::AvatorRenamed {
                        id_world,
                        avator_serial,
                        name,
                        ret_code: DB_RET_QUERY_ERR,
                    }
                }
                DqsRequest::LoadAvator { id_world, account_serial, slot_index, .. } => {
                    DqsCompletion::AvatorLoaded {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        slot_index,
                        character: None,
                    }
                }
                DqsRequest::SaveAvatorLogout { id_world, account_serial, return_to_lobby, .. } => {
                    DqsCompletion::AvatorLogoutSaved {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        return_to_lobby,
                    }
                }
                DqsRequest::QueryCashBalance { id_world, account_serial }
                | DqsRequest::RefundCashItems { id_world, account_serial, .. } => {
                    DqsCompletion::CashBalanceResult {
                        id_world,
                        account_serial,
                        cash_balance: 0,
                    }
                }
                DqsRequest::PurchaseCashItems { id_world, account_serial, request_id, .. } => {
                    DqsCompletion::CashPurchaseCompleted {
                        id_world,
                        account_serial,
                        request_id,
                        result: Err("lock error".to_string()),
                    }
                }
                DqsRequest::LoadAccountTrunk { id_world, account_serial } => {
                    DqsCompletion::AccountTrunkLoaded {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        trunk: None,
                    }
                }
                DqsRequest::SaveAccountTrunk { id_world, account_serial, .. } => {
                    DqsCompletion::AccountTrunkSaved {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                    }
                }
                DqsRequest::LoadWorld => DqsCompletion::WorldLoaded(None),
                DqsRequest::SaveWorld { .. } => DqsCompletion::WorldSaved { ok: false },
            };
        };

        match req {
            DqsRequest::RenameAvator { id_world, avator_serial, name, .. } => {
                let taken = st.records.values().any(|(gone, r)| {
                    !*gone && r.serial != avator_serial && r.char_name.eq_ignore_ascii_case(&name)
                });
                let ret_code = match st.records.get_mut(&avator_serial) {
                    _ if taken => DB_RET_DUPLICATE_NAME,
                    Some((false, r)) => {
                        r.char_name.clone_from(&name);
                        DB_RET_OK
                    }
                    _ => DB_RET_QUERY_ERR,
                };
                DqsCompletion::AvatorRenamed { id_world, avator_serial, name, ret_code }
            }
            DqsRequest::PurchaseCashItems {
                id_world,
                account_serial,
                request_id,
                total_cash_cost,
                ..
            } => {
                let avail = st.cash_balances.get(&account_serial).copied().unwrap_or(0);
                let result = validate_cash_debit(account_serial, avail, total_cash_cost)
                    .inspect(|&next| {
                        st.cash_balances.insert(account_serial, next);
                    })
                    .map_err(|e| e.to_string());
                DqsCompletion::CashPurchaseCompleted {
                    id_world,
                    account_serial,
                    request_id,
                    result,
                }
            }
            DqsRequest::RefundCashItems { id_world, account_serial, amount, .. } => {
                let balance = st.cash_balances.entry(account_serial).or_default();
                *balance = balance.saturating_add(amount.max(0));
                DqsCompletion::CashBalanceResult { id_world, account_serial, cash_balance: *balance }
            }
            DqsRequest::QueryCashBalance { id_world, account_serial } => {
                let cash_balance = st.cash_balances.get(&account_serial).copied().unwrap_or(0);
                DqsCompletion::CashBalanceResult {
                    id_world,
                    account_serial,
                    cash_balance,
                }
            }
            DqsRequest::LoadRegedAvators { id_world, account_serial, .. } => {
                let mut rows: Vec<&CharacterRecord> = st
                    .records
                    .values()
                    .filter(|(deleted, r)| !*deleted && r.account_serial == account_serial)
                    .map(|(_, r)| r)
                    .collect();
                rows.sort_by_key(|r| r.slot_index);
                let characters = rows.into_iter().take(3).map(CharacterRecord::to_reged_avator_db).collect();
                DqsCompletion::RegedAvatorsLoaded {
                    id_world,
                    account_serial,
                    ret_code: DB_RET_OK,
                    characters,
                }
            }
            DqsRequest::InsertAvator {
                id_world,
                account_serial,
                account_id,
                slot_index,
                char_name,
                race_sex_code,
                class_code,
                base_shape,
                start_map_index,
                start_pos,
            } => {
                let dup_name = st
                    .records
                    .values()
                    .any(|(deleted, r)| !*deleted && r.char_name.eq_ignore_ascii_case(&char_name));
                if dup_name {
                    return DqsCompletion::AvatorInserted {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_DUPLICATE_NAME,
                        character: None,
                    };
                }
                let slot_busy = st.records.values().any(|(deleted, r)| {
                    !*deleted && r.account_serial == account_serial && r.slot_index == slot_index
                });
                if slot_busy || slot_index >= 3 {
                    return DqsCompletion::AvatorInserted {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        character: None,
                    };
                }
                st.next_serial = st.next_serial.saturating_add(1);
                let serial = st.next_serial;
                let rec = CharacterRecord {
                    serial,
                    account_serial,
                    account_id,
                    slot_index,
                    char_name,
                    race_sex_code,
                    class_code,
                    level: 1,
                    dalant: 0,
                    gold: 0,
                    base_shape,
                    map_index: start_map_index,
                    pos: start_pos,
                    hp: 200,
                    fp: 120,
                    sp: 200,
                    dp: 0,
                    exp: 0.0,
                    loss_exp: 0.0,
                    class_history: [u16::MAX; 3],
                    last_class_grade: 0,
                    class_init_count: 0,
                    max_level: DEFAULT_MAX_LEVEL,
                    bag_num: 1,
                    equip_keys: [-1; 8],
                    equip_upt: [0; 8],
                    stat_cum: [0; 80],
                    macro_raw: None,
                    link_board: [u16::MAX; LINK_BOARD_SLOTS],
                    link_lock: 0,
                    window_info: [0; WINDOW_INFO_WORDS],
                    block_flags: 0,
                    buddies: Vec::new(),
                    last_conn_unix: current_unix_u32(),
                    items: Vec::new(),
                    mount: None,
                    trunk: None,
                    sf_cont: Vec::new(),
            quests: PersistedQuestLog::default(),
            extra: PersistedCharExtra::default(),
                };
                let reged = rec.to_reged_avator_db();
                st.records.insert(serial, (false, rec));
                DqsCompletion::AvatorInserted {
                    id_world,
                    account_serial,
                    ret_code: DB_RET_OK,
                    character: Some(reged),
                }
            }
            DqsRequest::DeleteAvator {
                id_world,
                account_serial,
                slot_index,
                avator_serial,
            } => {
                let ret_code = match st.records.get_mut(&avator_serial) {
                    Some((deleted, rec)) if !*deleted && rec.account_serial == account_serial => {
                        *deleted = true;
                        DB_RET_OK
                    }
                    _ => DB_RET_QUERY_ERR,
                };
                DqsCompletion::AvatorDeleted {
                    id_world,
                    account_serial,
                    ret_code,
                    slot_index,
                }
            }
            DqsRequest::LoadAvator {
                id_world,
                account_serial,
                slot_index,
                avator_serial,
            } => {
                let shared_trunk = st.trunks.get(&account_serial).cloned();
                match st.records.get(&avator_serial) {
                    Some((deleted, rec)) if !*deleted && rec.account_serial == account_serial => {
                        let mut loaded = rec.clone();
                        if shared_trunk.is_some() {
                            loaded.trunk = shared_trunk;
                        }
                        DqsCompletion::AvatorLoaded {
                            id_world,
                            account_serial,
                            ret_code: DB_RET_OK,
                            slot_index,
                            character: Some(Box::new(loaded)),
                        }
                    }
                    _ => DqsCompletion::AvatorLoaded {
                        id_world,
                        account_serial,
                        ret_code: DB_RET_QUERY_ERR,
                        slot_index,
                        character: None,
                    },
                }
            }
            DqsRequest::SaveAvatorLogout {
                id_world,
                account_serial,
                return_to_lobby,
                mut record,
            } => {
                record.last_conn_unix = current_unix_u32();
                if let Some(ref trunk) = record.trunk {
                    st.trunks.insert(account_serial, trunk.clone());
                }
                let ret_code = match st.records.get_mut(&record.serial) {
                    Some((deleted, existing))
                        if !*deleted && existing.account_serial == account_serial =>
                    {
                        *existing = *record;
                        DB_RET_OK
                    }
                    _ => DB_RET_QUERY_ERR,
                };
                DqsCompletion::AvatorLogoutSaved {
                    id_world,
                    account_serial,
                    ret_code,
                    return_to_lobby,
                }
            }
            DqsRequest::LoadAccountTrunk {
                id_world,
                account_serial,
            } => {
                let trunk = st
                    .trunks
                    .get(&account_serial)
                    .cloned()
                    .unwrap_or_else(|| PersistedTrunkRecord {
                        account_serial,
                        ..Default::default()
                    });
                DqsCompletion::AccountTrunkLoaded {
                    id_world,
                    account_serial,
                    ret_code: DB_RET_OK,
                    trunk: Some(Box::new(trunk)),
                }
            }
            DqsRequest::LoadWorld => {
                let names = st.records.values().filter(|(deleted, _)| !deleted);
                let names = names
                    .map(|(_, rec)| CharacterName {
                        serial: rec.serial,
                        name: rec.char_name.clone(),
                        race_sex_code: rec.race_sex_code,
                        account_serial: rec.account_serial,
                        level: rec.level,
                        pvp_point: rec.extra.pvp_point,
                    })
                    .collect();
                DqsCompletion::WorldLoaded(Some((st.world.clone(), names)))
            }
            DqsRequest::SaveWorld { changes, characters } => {
                for (key, row) in changes {
                    match row {
                        Some(row) => st.world.insert(key, row),
                        None => st.world.remove(&key),
                    };
                }
                for rec in characters {
                    if let Some(trunk) = &rec.trunk {
                        st.trunks.insert(rec.account_serial, trunk.clone());
                    }
                    if let Some(cell) = st.records.get_mut(&rec.serial) {
                        cell.1 = rec;
                    }
                }
                DqsCompletion::WorldSaved { ok: true }
            }
            DqsRequest::SaveAccountTrunk {
                id_world,
                account_serial,
                trunk,
            } => {
                if trunk.slot_num > 0 {
                    st.trunks.insert(account_serial, *trunk);
                }
                DqsCompletion::AccountTrunkSaved {
                    id_world,
                    account_serial,
                    ret_code: DB_RET_OK,
                }
            }
        }
    }

    pub fn spawn_dqs_worker(
        self,
        req_rx: flume::Receiver<DqsRequest>,
        done_tx: flume::Sender<DqsCompletion>,
        mut shutdown_rx: watch::Receiver<bool>,
    ) -> tokio::task::JoinHandle<()> {
        tokio::spawn(async move {
            while let Some(req) = next_request(&req_rx, &mut shutdown_rx).await {
                let _ = done_tx.try_send(self.handle_request(req));
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn world_schema_bootstrap_sql_contains_all_mandatory_ddl_and_constraints() {
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CREATE SEQUENCE IF NOT EXISTS world_char_serial_seq"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CREATE SEQUENCE IF NOT EXISTS world_item_serial_seq"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CREATE TABLE IF NOT EXISTS world_characters"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CHECK (slot_index BETWEEN 0 AND 2)"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CHECK (dalant >= 0)"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("CHECK (gold >= 0)"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("idx_world_chars_name_lower"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("DROP CONSTRAINT IF EXISTS world_characters_char_name_key"));
        assert!(!WORLD_SCHEMA_BOOTSTRAP_SQL.contains("char_name       VARCHAR(17) NOT NULL UNIQUE"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("ON world_characters (LOWER(char_name))\n    WHERE is_deleted = FALSE;"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS macro_raw BYTEA;"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS link_board_raw BYTEA;"));
        assert!(WORLD_SCHEMA_BOOTSTRAP_SQL.contains("ALTER TABLE world_characters ADD COLUMN IF NOT EXISTS link_lock SMALLINT NOT NULL DEFAULT 0;"));
    }

    #[test]
    fn link_board_raw_and_macro_persistence_roundtrip_with_null_fallback() {
        assert_eq!(decode_link_board_raw(None), [u16::MAX; LINK_BOARD_SLOTS]);
        let mut slots = [u16::MAX; LINK_BOARD_SLOTS];
        slots[0] = 0x0102;
        slots[25] = 0x0304;
        slots[49] = 0x0506;
        let raw = encode_link_board_raw(&slots);
        assert_eq!(raw.len(), LINK_BOARD_RAW_LEN);
        assert_eq!(decode_link_board_raw(Some(&raw)), slots);

        let store = InMemoryCharacterStore::new();
        let clid = _CLID { wIndex: 0, dwSerial: 7 };
        let serial = match store.handle_request(DqsRequest::InsertAvator {
            id_world: clid,
            account_serial: 4001,
            account_id: "macrotester".to_string(),
            slot_index: 0,
            char_name: "MacroHero".to_string(),
            race_sex_code: 0,
            class_code: "BWB0".to_string(),
            base_shape: 0,
            start_map_index: 0,
            start_pos: [0.0; 3],
        }) {
            DqsCompletion::AvatorInserted { ret_code: DB_RET_OK, character: Some(av), .. } => av.m_dwRecordNum,
            other => panic!("expected AvatorInserted OK, got {other:?}"),
        };

        let mut rec = match store.handle_request(DqsRequest::LoadAvator {
            id_world: clid,
            account_serial: 4001,
            slot_index: 0,
            avator_serial: serial,
        }) {
            DqsCompletion::AvatorLoaded { ret_code: DB_RET_OK, character: Some(c), .. } => *c,
            other => panic!("expected AvatorLoaded OK, got {other:?}"),
        };
        assert_eq!(rec.macro_raw, None);
        assert_eq!(rec.link_board, [u16::MAX; LINK_BOARD_SLOTS]);
        assert_eq!(rec.link_lock, 0);

        let macro_blob = vec![0x5Au8; MACRO_RAW_LEN];
        rec.macro_raw = Some(macro_blob.clone());
        rec.link_board = slots;
        rec.link_lock = 1;
        assert!(matches!(
            store.handle_request(DqsRequest::SaveAvatorLogout {
                id_world: clid,
                account_serial: 4001,
                return_to_lobby: false,
                record: Box::new(rec),
            }),
            DqsCompletion::AvatorLogoutSaved { ret_code: DB_RET_OK, .. }
        ));

        let reloaded = match store.handle_request(DqsRequest::LoadAvator {
            id_world: clid,
            account_serial: 4001,
            slot_index: 0,
            avator_serial: serial,
        }) {
            DqsCompletion::AvatorLoaded { ret_code: DB_RET_OK, character: Some(c), .. } => *c,
            other => panic!("expected AvatorLoaded OK after save, got {other:?}"),
        };
        assert_eq!(reloaded.macro_raw, Some(macro_blob));
        assert_eq!(reloaded.link_board, slots);
        assert_eq!(reloaded.link_lock, 1);
    }

    #[test]
    fn cash_debit_validator_enforces_non_negative_acid_balance_invariants() {
        assert_eq!(validate_cash_debit(1001, 5_000, 1_250).unwrap(), 3_750);
        assert_eq!(validate_cash_debit(1001, 1_250, 1_250).unwrap(), 0);

        match validate_cash_debit(1001, 500, 1_000) {
            Err(DbError::InsufficientCashBalance {
                account_serial,
                required,
                available,
            }) => {
                assert_eq!(account_serial, 1001);
                assert_eq!(required, 1_000);
                assert_eq!(available, 500);
            }
            other => panic!("expected InsufficientCashBalance, got {other:?}"),
        }

        assert!(matches!(
            validate_cash_debit(1001, 5_000, 0),
            Err(DbError::InvalidCashDebitAmount(0))
        ));
        assert!(matches!(
            validate_cash_debit(1001, 5_000, -50),
            Err(DbError::InvalidCashDebitAmount(-50))
        ));
    }

    #[test]
    fn in_memory_character_store_supports_insert_duplicate_reject_load_save_and_soft_delete() {
        let store = InMemoryCharacterStore::new();
        let clid = _CLID {
            wIndex: 0,
            dwSerial: 1,
        };

        // 1. Insert slot 0 character
        let ins = store.handle_request(DqsRequest::InsertAvator {
            id_world: clid,
            account_serial: 1001,
            account_id: "nyx".to_string(),
            slot_index: 0,
            char_name: "ArchonNyx".to_string(),
            race_sex_code: 4,
            class_code: "AWB0".to_string(),
            base_shape: 0x0102,
            start_map_index: 12,
            start_pos: [100.0, 25.0, -300.0],
        });
        let serial = match ins {
            DqsCompletion::AvatorInserted {
                ret_code: DB_RET_OK,
                character: Some(av),
                ..
            } => av.m_dwRecordNum,
            other => panic!("expected AvatorInserted OK, got {other:?}"),
        };

        // 2. Duplicate name (case-insensitive) must return native DB_RET_DUPLICATE_NAME (25)
        let dup = store.handle_request(DqsRequest::InsertAvator {
            id_world: clid,
            account_serial: 2002,
            account_id: "other".to_string(),
            slot_index: 0,
            char_name: "archonnyx".to_string(),
            race_sex_code: 0,
            class_code: "BWB0".to_string(),
            base_shape: 0,
            start_map_index: 0,
            start_pos: [0.0; 3],
        });
        assert!(matches!(
            dup,
            DqsCompletion::AvatorInserted {
                ret_code: DB_RET_DUPLICATE_NAME,
                ..
            }
        ));

        // 3. Load full avator, mutate money & position, save logout, reload lobby
        let mut loaded = match store.handle_request(DqsRequest::LoadAvator {
            id_world: clid,
            account_serial: 1001,
            slot_index: 0,
            avator_serial: serial,
        }) {
            DqsCompletion::AvatorLoaded {
                ret_code: DB_RET_OK,
                character: Some(c),
                ..
            } => *c,
            other => panic!("expected AvatorLoaded OK, got {other:?}"),
        };
        loaded.dalant = 50_000;
        loaded.gold = 750;
        loaded.pos = [222.0, 30.0, -444.0];

        assert!(matches!(
            store.handle_request(DqsRequest::SaveAvatorLogout {
                id_world: clid,
                account_serial: 1001,
                return_to_lobby: true,
                record: Box::new(loaded),
            }),
            DqsCompletion::AvatorLogoutSaved {
                ret_code: DB_RET_OK,
                return_to_lobby: true,
                ..
            }
        ));

        match store.handle_request(DqsRequest::LoadRegedAvators {
            id_world: clid,
            account_serial: 1001,
            account_id: "nyx".to_string(),
        }) {
            DqsCompletion::RegedAvatorsLoaded {
                ret_code: DB_RET_OK,
                characters,
                ..
            } => {
                assert_eq!(characters.len(), 1);
                assert_eq!(characters[0].m_dwDalant, 50_000);
                assert_eq!(characters[0].m_dwGold, 750);
            }
            other => panic!("unexpected LoadRegedAvators: {other:?}"),
        }

        // 4. Soft-delete removes from active lobby and releases char_name for reuse
        assert!(matches!(
            store.handle_request(DqsRequest::DeleteAvator {
                id_world: clid,
                account_serial: 1001,
                slot_index: 0,
                avator_serial: serial,
            }),
            DqsCompletion::AvatorDeleted {
                ret_code: DB_RET_OK,
                slot_index: 0,
                ..
            }
        ));

        match store.handle_request(DqsRequest::LoadRegedAvators {
            id_world: clid,
            account_serial: 1001,
            account_id: "nyx".to_string(),
        }) {
            DqsCompletion::RegedAvatorsLoaded { characters, .. } => assert!(characters.is_empty()),
            other => panic!("unexpected LoadRegedAvators after delete: {other:?}"),
        }

        // 5. Deleted character name can be reused (case-insensitive) by same or another account
        let reused = store.handle_request(DqsRequest::InsertAvator {
            id_world: clid,
            account_serial: 2002,
            account_id: "other".to_string(),
            slot_index: 0,
            char_name: "archonnyx".to_string(),
            race_sex_code: 0,
            class_code: "BWB0".to_string(),
            base_shape: 0,
            start_map_index: 0,
            start_pos: [0.0; 3],
        });
        assert!(matches!(
            reused,
            DqsCompletion::AvatorInserted {
                ret_code: DB_RET_OK,
                character: Some(_),
                ..
            }
        ));
    }

    #[tokio::test]
    async fn db_pool_config_defaults_and_lazy_pool_options_construct_cleanly() {
        let cfg = DbPoolConfig::default();
        let repo = WorldRepository::connect_lazy(&cfg).unwrap();
        assert!(!repo.pool().is_closed());
    }

    #[test]
    fn in_memory_store_persists_account_trunk_and_cash_shop_acid_debits() {
        let store = InMemoryCharacterStore::new();
        let clid = _CLID {
            wIndex: 1,
            dwSerial: 9,
        };
        store.set_cash_balance(5001, 2_000);

        let trunk = PersistedTrunkRecord {
            account_serial: 5001,
            ext_slot_num: 20,
            slot_num: 40,
            password: "4321".to_string(),
            hint_index: 2,
            hint_answer: "bellato".to_string(),
            dalant: 120_000.0,
            gold: 300.0,
            items: vec![(
                PersistedItemRow {
                    storage_code: 5,
                    slot_index: 0,
                    item_serial: 99,
                    table_code: 6,
                    item_index: 12,
                    dur_point: 50,
                    upt_info: 0x0FFF_FFFF,
                    client_index: 0,
                    cs_method: 0,
                    expire_t: 0,
                    is_locked: false,
                },
                0,
            )],
        };
        assert!(matches!(
            store.handle_request(DqsRequest::SaveAccountTrunk {
                id_world: clid,
                account_serial: 5001,
                trunk: Box::new(trunk.clone()),
            }),
            DqsCompletion::AccountTrunkSaved {
                ret_code: DB_RET_OK,
                ..
            }
        ));
        match store.handle_request(DqsRequest::LoadAccountTrunk {
            id_world: clid,
            account_serial: 5001,
        }) {
            DqsCompletion::AccountTrunkLoaded {
                ret_code: DB_RET_OK,
                trunk: Some(loaded),
                ..
            } => assert_eq!(*loaded, trunk),
            other => panic!("expected AccountTrunkLoaded OK, got {other:?}"),
        }

        match store.handle_request(DqsRequest::PurchaseCashItems {
            id_world: clid,
            account_serial: 5001,
            char_serial: 1,
            request_id: 7,
            total_cash_cost: 1_500,
            order_ref: "csi-test-1".to_string(),
        }) {
            DqsCompletion::CashPurchaseCompleted {
                result: Ok(500), ..
            } => {}
            other => panic!("expected remaining 500 cash, got {other:?}"),
        }
        match store.handle_request(DqsRequest::PurchaseCashItems {
            id_world: clid,
            account_serial: 5001,
            char_serial: 1,
            request_id: 8,
            total_cash_cost: 600,
            order_ref: "csi-test-2".to_string(),
        }) {
            DqsCompletion::CashPurchaseCompleted { result: Err(_), .. } => {}
            other => panic!("expected insufficient cash error, got {other:?}"),
        }
    }
}
