//! M7 Unified PostgreSQL 17 (`sqlx`) persistence for:
//! - Bellato MAU unit key slots (`world_character_units`, 4 slots per character)
//! - Cora Animus progression & vital state (`world_character_animus`, 4 slots per character)
//!
//! Guards Towers (`CGuardTower`) and Traps (`CTrap`) are ephemeral world entities and are
//! intentionally not persisted across server restarts.

#![allow(non_snake_case, non_camel_case_types)]

use sqlx::{PgPool, Row};
use zs_protocol::summon_wire::{MAX_UNIT_PARTS, MAX_UNIT_SPARE_PACKS, _UNIT_DB_BASE_LIST};

use crate::DbError;

/// Idempotent M7 PostgreSQL 17 DDL (`world_character_units`, `world_character_animus`).
pub const M7_SUMMONS_SCHEMA_SQL: &str = r#"
CREATE TABLE IF NOT EXISTS world_character_units (
    char_serial     BIGINT NOT NULL REFERENCES world_characters(serial) ON DELETE CASCADE,
    slot_index      SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 3),
    frame_code      SMALLINT NOT NULL DEFAULT 255,
    gauge_hp        BIGINT NOT NULL DEFAULT 0 CHECK (gauge_hp >= 0),
    parts           SMALLINT[] NOT NULL DEFAULT ARRAY[255,255,255,255,255,255]::SMALLINT[],
    bullets         BIGINT[] NOT NULL DEFAULT ARRAY[0,0]::BIGINT[],
    spares          BIGINT[] NOT NULL DEFAULT ARRAY[0,0,0,0,0,0,0,0]::BIGINT[],
    pulling_fee     INTEGER NOT NULL DEFAULT 0,
    cut_time        BIGINT NOT NULL DEFAULT 0,
    booster         INTEGER NOT NULL DEFAULT 0,
    is_destroyed    BOOLEAN NOT NULL DEFAULT FALSE,
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (char_serial, slot_index)
);

CREATE TABLE IF NOT EXISTS world_character_animus (
    char_serial     BIGINT NOT NULL REFERENCES world_characters(serial) ON DELETE CASCADE,
    slot_index      SMALLINT NOT NULL CHECK (slot_index BETWEEN 0 AND 3),
    item_index      SMALLINT NOT NULL DEFAULT -1,
    exp             BIGINT NOT NULL DEFAULT 0 CHECK (exp >= 0),
    hp              BIGINT NOT NULL DEFAULT 0 CHECK (hp >= 0),
    fp              BIGINT NOT NULL DEFAULT 0 CHECK (fp >= 0),
    cs_method       SMALLINT NOT NULL DEFAULT 0,
    expire_t        BIGINT NOT NULL DEFAULT 0,
    updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (char_serial, slot_index)
);
"#;

/// Idempotently creates M7 persistence tables (`world_character_units`, `world_character_animus`).
pub async fn ensure_m7_schema(pool: &PgPool) -> Result<(), DbError> {
    sqlx::raw_sql(M7_SUMMONS_SCHEMA_SQL).execute(pool).await?;
    Ok(())
}

/// Persisted Bellato MAU slot (`_UNIT_DB_BASE::_LIST` + `is_destroyed` flag).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedUnitSlot {
    pub slot_index: u8,
    pub frame_code: u8,
    pub gauge_hp: u32,
    pub parts: [u8; MAX_UNIT_PARTS],
    pub bullets: [u32; 2],
    pub spares: [u32; MAX_UNIT_SPARE_PACKS],
    pub pulling_fee: i32,
    pub cut_time: u32,
    pub booster: u16,
    pub is_destroyed: bool,
}

impl Default for PersistedUnitSlot {
    fn default() -> Self {
        Self {
            slot_index: 0,
            frame_code: 0xFF,
            gauge_hp: 0,
            parts: [0xFF; MAX_UNIT_PARTS],
            bullets: [0; 2],
            spares: [0; MAX_UNIT_SPARE_PACKS],
            pulling_fee: 0,
            cut_time: 0,
            booster: 0,
            is_destroyed: false,
        }
    }
}

impl PersistedUnitSlot {
    pub fn to_wire_entry(&self) -> _UNIT_DB_BASE_LIST {
        _UNIT_DB_BASE_LIST {
            bySlotIndex: self.slot_index,
            byFrame: if self.is_destroyed { 0xFF } else { self.frame_code },
            dwGauge: self.gauge_hp,
            byPart: self.parts,
            dwBullet: self.bullets,
            dwSpare: self.spares,
            nPullingFee: self.pulling_fee,
            dwCutTime: self.cut_time,
            wBooster: self.booster,
        }
    }
}

/// Persisted Cora Animus slot (`_ANIMUS_DB_BASE::_LIST`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct PersistedAnimusSlot {
    pub slot_index: u8,
    pub item_index: i8,
    pub exp: u64,
    pub hp: u32,
    pub fp: u32,
    pub cs_method: u8,
    pub expire_t: u32,
}

/// Loads all persisted Bellato MAU unit slots for `char_serial`.
pub async fn pg_load_character_units(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Vec<PersistedUnitSlot>, DbError> {
    let rows = sqlx::query(
        r#"
        SELECT slot_index, frame_code, gauge_hp, parts, bullets, spares,
               pulling_fee, cut_time, booster, is_destroyed
        FROM world_character_units
        WHERE char_serial = $1
        ORDER BY slot_index ASC
        "#,
    )
    .bind(i64::from(char_serial))
    .fetch_all(pool)
    .await?;

    let mut out = Vec::with_capacity(rows.len());
    for r in rows {
        let parts_vec: Vec<i16> = r.try_get("parts")?;
        let mut parts = [0xFFu8; MAX_UNIT_PARTS];
        for (dst, src) in parts.iter_mut().zip(parts_vec.iter()) {
            *dst = (*src & 0xFF) as u8;
        }
        let bullets_vec: Vec<i64> = r.try_get("bullets")?;
        let mut bullets = [0u32; 2];
        for (dst, src) in bullets.iter_mut().zip(bullets_vec.iter()) {
            *dst = (*src).clamp(0, i64::from(u32::MAX)) as u32;
        }
        let spares_vec: Vec<i64> = r.try_get("spares")?;
        let mut spares = [0u32; MAX_UNIT_SPARE_PACKS];
        for (dst, src) in spares.iter_mut().zip(spares_vec.iter()) {
            *dst = (*src).clamp(0, i64::from(u32::MAX)) as u32;
        }
        out.push(PersistedUnitSlot {
            slot_index: r.try_get::<i16, _>("slot_index")?.clamp(0, 3) as u8,
            frame_code: r.try_get::<i16, _>("frame_code")?.clamp(0, i16::from(u8::MAX)) as u8,
            gauge_hp: r.try_get::<i64, _>("gauge_hp")?.clamp(0, i64::from(u32::MAX)) as u32,
            parts,
            bullets,
            spares,
            pulling_fee: r.try_get::<i32, _>("pulling_fee")?,
            cut_time: r.try_get::<i64, _>("cut_time")?.clamp(0, i64::from(u32::MAX)) as u32,
            booster: r.try_get::<i32, _>("booster")?.clamp(0, i32::from(u16::MAX)) as u16,
            is_destroyed: r.try_get::<bool, _>("is_destroyed")?,
        });
    }
    Ok(out)
}

/// Atomically upserts/replaces persisted Bellato MAU unit slots for `char_serial`.
pub async fn pg_save_character_units(
    pool: &PgPool,
    char_serial: u32,
    units: &[PersistedUnitSlot],
) -> Result<(), DbError> {
    let mut tx = pool.begin().await?;
    sqlx::query("DELETE FROM world_character_units WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut *tx)
        .await?;

    for u in units {
        let parts: Vec<i16> = u.parts.iter().map(|&b| i16::from(b)).collect();
        let bullets: Vec<i64> = u.bullets.iter().map(|&v| i64::from(v)).collect();
        let spares: Vec<i64> = u.spares.iter().map(|&v| i64::from(v)).collect();
        sqlx::query(
            r#"
            INSERT INTO world_character_units (
                char_serial, slot_index, frame_code, gauge_hp, parts, bullets, spares,
                pulling_fee, cut_time, booster, is_destroyed, updated_at
            ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,NOW())
            "#,
        )
        .bind(i64::from(char_serial))
        .bind(i16::from(u.slot_index))
        .bind(i16::from(u.frame_code))
        .bind(i64::from(u.gauge_hp))
        .bind(parts)
        .bind(bullets)
        .bind(spares)
        .bind(u.pulling_fee)
        .bind(i64::from(u.cut_time))
        .bind(i32::from(u.booster))
        .bind(u.is_destroyed)
        .execute(&mut *tx)
        .await?;
    }
    tx.commit().await?;
    Ok(())
}

/// Loads all persisted Cora Animus slots for `char_serial`.
pub async fn pg_load_character_animus(
    pool: &PgPool,
    char_serial: u32,
) -> Result<Vec<PersistedAnimusSlot>, DbError> {
    let rows = sqlx::query(
        r#"
        SELECT slot_index, item_index, exp, hp, fp, cs_method, expire_t
        FROM world_character_animus
        WHERE char_serial = $1
        ORDER BY slot_index ASC
        "#,
    )
    .bind(i64::from(char_serial))
    .fetch_all(pool)
    .await?;

    let mut out = Vec::with_capacity(rows.len());
    for r in rows {
        out.push(PersistedAnimusSlot {
            slot_index: r.try_get::<i16, _>("slot_index")?.clamp(0, 3) as u8,
            item_index: r.try_get::<i16, _>("item_index")?.clamp(i16::from(i8::MIN), i16::from(i8::MAX)) as i8,
            exp: r.try_get::<i64, _>("exp")?.max(0) as u64,
            hp: r.try_get::<i64, _>("hp")?.clamp(0, i64::from(u32::MAX)) as u32,
            fp: r.try_get::<i64, _>("fp")?.clamp(0, i64::from(u32::MAX)) as u32,
            cs_method: r.try_get::<i16, _>("cs_method")?.clamp(0, i16::from(u8::MAX)) as u8,
            expire_t: r.try_get::<i64, _>("expire_t")?.clamp(0, i64::from(u32::MAX)) as u32,
        });
    }
    Ok(out)
}

/// Atomically upserts/replaces persisted Cora Animus slots for `char_serial`.
pub async fn pg_save_character_animus(
    pool: &PgPool,
    char_serial: u32,
    animus: &[PersistedAnimusSlot],
) -> Result<(), DbError> {
    let mut tx = pool.begin().await?;
    sqlx::query("DELETE FROM world_character_animus WHERE char_serial = $1")
        .bind(i64::from(char_serial))
        .execute(&mut *tx)
        .await?;

    for a in animus {
        sqlx::query(
            r#"
            INSERT INTO world_character_animus (
                char_serial, slot_index, item_index, exp, hp, fp, cs_method, expire_t, updated_at
            ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,NOW())
            "#,
        )
        .bind(i64::from(char_serial))
        .bind(i16::from(a.slot_index))
        .bind(i16::from(a.item_index))
        .bind(i64::try_from(a.exp).unwrap_or(i64::MAX))
        .bind(i64::from(a.hp))
        .bind(i64::from(a.fp))
        .bind(i16::from(a.cs_method))
        .bind(i64::from(a.expire_t))
        .execute(&mut *tx)
        .await?;
    }
    tx.commit().await?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m7_schema_ddl_is_idempotent_and_well_formed() {
        assert!(M7_SUMMONS_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_character_units"));
        assert!(M7_SUMMONS_SCHEMA_SQL.contains("CREATE TABLE IF NOT EXISTS world_character_animus"));
        assert!(M7_SUMMONS_SCHEMA_SQL.contains("is_destroyed"));
    }

    #[test]
    fn persisted_unit_slot_maps_to_62b_wire_entry() {
        let slot = PersistedUnitSlot {
            slot_index: 2,
            frame_code: 1,
            gauge_hp: 55_000,
            parts: [0, 1, 2, 3, 4, 5],
            bullets: [400, 100],
            spares: [50, 0, 0, 0, 0, 0, 0, 0],
            pulling_fee: 500,
            cut_time: 120,
            booster: 900,
            is_destroyed: false,
        };
        let wire = slot.to_wire_entry();
        assert_eq!(wire.bySlotIndex, 2);
        assert_eq!(wire.byFrame, 1);
        assert_eq!(wire.dwGauge, 55_000);
        assert_eq!(wire.to_bytes().len(), _UNIT_DB_BASE_LIST::SIZE);

        let destroyed = PersistedUnitSlot {
            is_destroyed: true,
            ..slot
        };
        assert_eq!(destroyed.to_wire_entry().byFrame, 0xFF);
    }
}
