//! Milestone 8 (`M8`) PostgreSQL 17 persistence for Chip War state, Patriarch elections & tax,
//! and Nuclear Bomb launch cooldowns.
//!
//! All DDL statements are idempotent (`CREATE TABLE IF NOT EXISTS`). Zero blocking calls on
//! `CMainThread::OnRun`; executed strictly on the async `WorldRepository` DQS worker pool.

#![forbid(unsafe_code)]

use sqlx::{PgPool, Row};

use crate::DbError;

/// Idempotent PostgreSQL 17 DDL for M8 Chip War, Patriarch, Tax, and Nuclear state.
pub const M8_SCHEMA_DDL: &[&str] = &[
    r#"
    CREATE TABLE IF NOT EXISTS world_chipwar_state (
        world_id        SMALLINT PRIMARY KEY,
        war_sequence    BIGINT   NOT NULL DEFAULT 1,
        scene_code      SMALLINT NOT NULL DEFAULT 0,
        master_race     SMALLINT NOT NULL DEFAULT 255,
        loser_race      SMALLINT NOT NULL DEFAULT 255,
        destroyer_serial BIGINT  NOT NULL DEFAULT 0,
        destroyer_name  TEXT     NOT NULL DEFAULT '',
        stone_hp_0      BIGINT   NOT NULL DEFAULT 5000000,
        stone_hp_1      BIGINT   NOT NULL DEFAULT 5000000,
        stone_hp_2      BIGINT   NOT NULL DEFAULT 5000000,
        keeper_hp       BIGINT   NOT NULL DEFAULT 0,
        updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
    )
    "#,
    r#"
    CREATE TABLE IF NOT EXISTS world_patriarch_council (
        race_code       SMALLINT NOT NULL,
        rank_slot       SMALLINT NOT NULL,
        char_serial     BIGINT   NOT NULL DEFAULT 0,
        char_name       TEXT     NOT NULL DEFAULT '',
        guild_name      TEXT     NOT NULL DEFAULT '',
        win_count       INTEGER  NOT NULL DEFAULT 0,
        term_start_unix BIGINT   NOT NULL DEFAULT 0,
        updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
        PRIMARY KEY (race_code, rank_slot)
    )
    "#,
    r#"
    CREATE TABLE IF NOT EXISTS world_patriarch_votes (
        election_cycle  INTEGER  NOT NULL,
        race_code       SMALLINT NOT NULL,
        voter_serial    BIGINT   NOT NULL,
        candidate_name  TEXT     NOT NULL,
        voted_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
        PRIMARY KEY (election_cycle, race_code, voter_serial)
    )
    "#,
    r#"
    CREATE TABLE IF NOT EXISTS world_patriarch_tax (
        race_code       SMALLINT PRIMARY KEY,
        current_tax_pct SMALLINT NOT NULL DEFAULT 5,
        next_tax_pct    SMALLINT NOT NULL DEFAULT 5,
        treasury_dalant BIGINT   NOT NULL DEFAULT 0,
        updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
    )
    "#,
    r#"
    CREATE TABLE IF NOT EXISTS world_nuclear_cooldowns (
        race_code          SMALLINT PRIMARY KEY,
        last_launcher_name TEXT     NOT NULL DEFAULT '',
        last_launch_unix   BIGINT   NOT NULL DEFAULT 0,
        ready_after_unix   BIGINT   NOT NULL DEFAULT 0,
        updated_at         TIMESTAMPTZ NOT NULL DEFAULT NOW()
    )
    "#,
];

/// Persisted snapshot of `CHolyStoneSystem` state for crash-safe world restarts.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedChipWarState {
    pub world_id: u8,
    pub war_sequence: u64,
    pub scene_code: u8,
    pub master_race: u8,
    pub loser_race: u8,
    pub destroyer_serial: u32,
    pub destroyer_name: String,
    pub stone_hp: [u32; 3],
    pub keeper_hp: u32,
}

impl Default for PersistedChipWarState {
    fn default() -> Self {
        Self {
            world_id: 0,
            war_sequence: 1,
            scene_code: 0,
            master_race: 0xFF,
            loser_race: 0xFF,
            destroyer_serial: 0,
            destroyer_name: String::new(),
            stone_hp: [5_000_000; 3],
            keeper_hp: 0,
        }
    }
}

/// Persisted per-race Patriarch tax & treasury state.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PersistedPatriarchTax {
    pub race_code: u8,
    pub current_tax_pct: u8,
    pub next_tax_pct: u8,
    pub treasury_dalant: u64,
}

/// Bootstraps all M8 tables idempotently on PostgreSQL 17.
pub async fn ensure_m8_schema(pool: &PgPool) -> Result<(), DbError> {
    for ddl in M8_SCHEMA_DDL {
        sqlx::query(ddl).execute(pool).await?;
    }
    Ok(())
}

/// Loads persisted Chip War state for `world_id` if present.
pub async fn pg_load_chipwar_state(
    pool: &PgPool,
    world_id: u8,
) -> Result<Option<PersistedChipWarState>, DbError> {
    let row = sqlx::query(
        r#"
        SELECT world_id, war_sequence, scene_code, master_race, loser_race,
               destroyer_serial, destroyer_name, stone_hp_0, stone_hp_1, stone_hp_2, keeper_hp
        FROM world_chipwar_state
        WHERE world_id = $1
        "#,
    )
    .bind(i16::from(world_id))
    .fetch_optional(pool)
    .await?;

    let Some(r) = row else {
        return Ok(None);
    };
    Ok(Some(PersistedChipWarState {
        world_id: r.try_get::<i16, _>("world_id")?.clamp(0, i16::from(u8::MAX)) as u8,
        war_sequence: r.try_get::<i64, _>("war_sequence")?.max(0) as u64,
        scene_code: r.try_get::<i16, _>("scene_code")?.clamp(0, i16::from(u8::MAX)) as u8,
        master_race: r.try_get::<i16, _>("master_race")?.clamp(0, i16::from(u8::MAX)) as u8,
        loser_race: r.try_get::<i16, _>("loser_race")?.clamp(0, i16::from(u8::MAX)) as u8,
        destroyer_serial: r
            .try_get::<i64, _>("destroyer_serial")?
            .clamp(0, i64::from(u32::MAX)) as u32,
        destroyer_name: r.try_get::<String, _>("destroyer_name")?,
        stone_hp: [
            r.try_get::<i64, _>("stone_hp_0")?.clamp(0, i64::from(u32::MAX)) as u32,
            r.try_get::<i64, _>("stone_hp_1")?.clamp(0, i64::from(u32::MAX)) as u32,
            r.try_get::<i64, _>("stone_hp_2")?.clamp(0, i64::from(u32::MAX)) as u32,
        ],
        keeper_hp: r.try_get::<i64, _>("keeper_hp")?.clamp(0, i64::from(u32::MAX)) as u32,
    }))
}

/// Atomically upserts Chip War state for `world_id`.
pub async fn pg_save_chipwar_state(
    pool: &PgPool,
    st: &PersistedChipWarState,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_chipwar_state (
            world_id, war_sequence, scene_code, master_race, loser_race,
            destroyer_serial, destroyer_name, stone_hp_0, stone_hp_1, stone_hp_2, keeper_hp, updated_at
        ) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,NOW())
        ON CONFLICT (world_id) DO UPDATE SET
            war_sequence = EXCLUDED.war_sequence,
            scene_code = EXCLUDED.scene_code,
            master_race = EXCLUDED.master_race,
            loser_race = EXCLUDED.loser_race,
            destroyer_serial = EXCLUDED.destroyer_serial,
            destroyer_name = EXCLUDED.destroyer_name,
            stone_hp_0 = EXCLUDED.stone_hp_0,
            stone_hp_1 = EXCLUDED.stone_hp_1,
            stone_hp_2 = EXCLUDED.stone_hp_2,
            keeper_hp = EXCLUDED.keeper_hp,
            updated_at = NOW()
        "#,
    )
    .bind(i16::from(st.world_id))
    .bind(i64::try_from(st.war_sequence).unwrap_or(i64::MAX))
    .bind(i16::from(st.scene_code))
    .bind(i16::from(st.master_race))
    .bind(i16::from(st.loser_race))
    .bind(i64::from(st.destroyer_serial))
    .bind(&st.destroyer_name)
    .bind(i64::from(st.stone_hp[0]))
    .bind(i64::from(st.stone_hp[1]))
    .bind(i64::from(st.stone_hp[2]))
    .bind(i64::from(st.keeper_hp))
    .execute(pool)
    .await?;
    Ok(())
}

/// Atomically upserts per-race Patriarch tax rate & treasury.
pub async fn pg_save_patriarch_tax(
    pool: &PgPool,
    tax: &PersistedPatriarchTax,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_patriarch_tax (
            race_code, current_tax_pct, next_tax_pct, treasury_dalant, updated_at
        ) VALUES ($1,$2,$3,$4,NOW())
        ON CONFLICT (race_code) DO UPDATE SET
            current_tax_pct = EXCLUDED.current_tax_pct,
            next_tax_pct = EXCLUDED.next_tax_pct,
            treasury_dalant = EXCLUDED.treasury_dalant,
            updated_at = NOW()
        "#,
    )
    .bind(i16::from(tax.race_code))
    .bind(i16::from(tax.current_tax_pct))
    .bind(i16::from(tax.next_tax_pct))
    .bind(i64::try_from(tax.treasury_dalant).unwrap_or(i64::MAX))
    .execute(pool)
    .await?;
    Ok(())
}

/// Records a Nuclear Bomb launch & cooldown timestamp for `race_code`.
pub async fn pg_record_nuclear_launch(
    pool: &PgPool,
    race_code: u8,
    launcher_name: &str,
    launch_unix: u64,
    ready_after_unix: u64,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_nuclear_cooldowns (
            race_code, last_launcher_name, last_launch_unix, ready_after_unix, updated_at
        ) VALUES ($1,$2,$3,$4,NOW())
        ON CONFLICT (race_code) DO UPDATE SET
            last_launcher_name = EXCLUDED.last_launcher_name,
            last_launch_unix = EXCLUDED.last_launch_unix,
            ready_after_unix = EXCLUDED.ready_after_unix,
            updated_at = NOW()
        "#,
    )
    .bind(i16::from(race_code))
    .bind(launcher_name)
    .bind(i64::try_from(launch_unix).unwrap_or(i64::MAX))
    .bind(i64::try_from(ready_after_unix).unwrap_or(i64::MAX))
    .execute(pool)
    .await?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m8_schema_ddl_is_idempotent_and_covers_all_war_tables() {
        assert_eq!(M8_SCHEMA_DDL.len(), 5);
        for ddl in M8_SCHEMA_DDL {
            assert!(
                ddl.contains("CREATE TABLE IF NOT EXISTS"),
                "M8 DDL must be idempotent: {ddl}"
            );
        }
        let joined = M8_SCHEMA_DDL.join("\n");
        for tbl in [
            "world_chipwar_state",
            "world_patriarch_council",
            "world_patriarch_votes",
            "world_patriarch_tax",
            "world_nuclear_cooldowns",
        ] {
            assert!(joined.contains(tbl), "missing table {tbl}");
        }
    }

    #[test]
    fn persisted_chipwar_state_default_invariants() {
        let st = PersistedChipWarState::default();
        assert_eq!(st.master_race, 0xFF);
        assert_eq!(st.stone_hp, [5_000_000; 3]);
        assert_eq!(st.keeper_hp, 0);
    }
}
