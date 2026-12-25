//! Milestone 9 (`M9`) PostgreSQL 17 persistence for Guilds, Guild Members, Unmanned Trader
//! (Auction House) listings, Post / Mail escrow, and Character Quests.

#![allow(non_snake_case, non_camel_case_types)]

use sqlx::PgPool;

use crate::DbError;

/// Idempotent PostgreSQL 17 DDL for all M9 social, economy, and quest tables.
pub const M9_SCHEMA_DDL: &str = r#"
CREATE TABLE IF NOT EXISTS world_guilds (
    guild_serial      BIGINT PRIMARY KEY,
    guild_name        VARCHAR(17) NOT NULL UNIQUE,
    race_code         SMALLINT NOT NULL CHECK (race_code BETWEEN 0 AND 2),
    grade             SMALLINT NOT NULL DEFAULT 1,
    master_serial     BIGINT NOT NULL,
    emblem_back       INTEGER NOT NULL DEFAULT 0,
    emblem_mark       INTEGER NOT NULL DEFAULT 0,
    bank_dalant       BIGINT NOT NULL DEFAULT 0 CHECK (bank_dalant >= 0),
    bank_gold         BIGINT NOT NULL DEFAULT 0 CHECK (bank_gold >= 0),
    battle_wins       INTEGER NOT NULL DEFAULT 0,
    battle_losses     INTEGER NOT NULL DEFAULT 0,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    updated_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS world_guild_members (
    guild_serial      BIGINT NOT NULL REFERENCES world_guilds(guild_serial) ON DELETE CASCADE,
    char_serial       BIGINT PRIMARY KEY,
    char_name         VARCHAR(17) NOT NULL,
    member_grade      SMALLINT NOT NULL DEFAULT 0,
    joined_at         TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS world_auction_listings (
    regist_serial     BIGINT PRIMARY KEY,
    seller_serial     BIGINT NOT NULL,
    seller_name       VARCHAR(17) NOT NULL,
    race_code         SMALLINT NOT NULL CHECK (race_code BETWEEN 0 AND 2),
    item_table_code   SMALLINT NOT NULL,
    item_index        INTEGER NOT NULL,
    item_amount       INTEGER NOT NULL CHECK (item_amount > 0),
    item_upgrade_lv   BIGINT NOT NULL DEFAULT 0,
    price_dalant      BIGINT NOT NULL CHECK (price_dalant > 0),
    tax_rate          SMALLINT NOT NULL DEFAULT 5,
    status            SMALLINT NOT NULL DEFAULT 0,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    expires_at        TIMESTAMPTZ NOT NULL DEFAULT NOW() + INTERVAL '7 days'
);

CREATE INDEX IF NOT EXISTS idx_world_auction_active
    ON world_auction_listings (race_code, item_table_code, status);

CREATE TABLE IF NOT EXISTS world_post_mail (
    post_serial       BIGINT PRIMARY KEY,
    sender_serial     BIGINT NOT NULL,
    sender_name       VARCHAR(17) NOT NULL,
    receiver_serial   BIGINT NOT NULL,
    receiver_name     VARCHAR(17) NOT NULL,
    title             VARCHAR(21) NOT NULL,
    content           VARCHAR(201) NOT NULL,
    escrow_table_code SMALLINT,
    escrow_item_index INTEGER,
    escrow_item_dur   BIGINT NOT NULL DEFAULT 0,
    escrow_item_lv    BIGINT NOT NULL DEFAULT 0,
    escrow_dalant     BIGINT NOT NULL DEFAULT 0 CHECK (escrow_dalant >= 0),
    escrow_gold       BIGINT NOT NULL DEFAULT 0 CHECK (escrow_gold >= 0),
    state             SMALLINT NOT NULL DEFAULT 0,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_world_post_receiver
    ON world_post_mail (receiver_serial, state);

CREATE TABLE IF NOT EXISTS world_character_quests (
    char_serial       BIGINT NOT NULL,
    db_slot           SMALLINT NOT NULL CHECK (db_slot BETWEEN 0 AND 29),
    quest_index       INTEGER NOT NULL,
    act_counts        INTEGER[] NOT NULL DEFAULT ARRAY[0,0,0]::INTEGER[],
    is_completed      BOOLEAN NOT NULL DEFAULT FALSE,
    updated_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (char_serial, db_slot)
);
"#;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedGuild {
    pub guild_serial: u32,
    pub guild_name: String,
    pub race_code: u8,
    pub grade: u8,
    pub master_serial: u32,
    pub bank_dalant: u64,
    pub bank_gold: u64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedAuctionListing {
    pub regist_serial: u32,
    pub seller_serial: u32,
    pub seller_name: String,
    pub race_code: u8,
    pub item_table_code: u8,
    pub item_index: u16,
    pub item_amount: u32,
    pub item_upgrade_lv: u32,
    pub price_dalant: u32,
    pub tax_rate: u8,
    pub status: u8,
}

/// Applies all idempotent M9 DDL statements on startup.
pub async fn ensure_m9_schema(pool: &PgPool) -> Result<(), DbError> {
    for stmt in M9_SCHEMA_DDL.split(';') {
        let trimmed = stmt.trim();
        if !trimmed.is_empty() {
            sqlx::query(trimmed).execute(pool).await?;
        }
    }
    Ok(())
}

/// Upserts a guild record into `world_guilds`.
pub async fn pg_save_guild(pool: &PgPool, g: &PersistedGuild) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_guilds
            (guild_serial, guild_name, race_code, grade, master_serial, bank_dalant, bank_gold)
        VALUES ($1, $2, $3, $4, $5, $6, $7)
        ON CONFLICT (guild_serial) DO UPDATE SET
            grade = EXCLUDED.grade,
            master_serial = EXCLUDED.master_serial,
            bank_dalant = EXCLUDED.bank_dalant,
            bank_gold = EXCLUDED.bank_gold,
            updated_at = NOW()
        "#,
    )
    .bind(i64::from(g.guild_serial))
    .bind(&g.guild_name)
    .bind(i16::from(g.race_code))
    .bind(i16::from(g.grade))
    .bind(i64::from(g.master_serial))
    .bind(i64::try_from(g.bank_dalant).unwrap_or(i64::MAX))
    .bind(i64::try_from(g.bank_gold).unwrap_or(i64::MAX))
    .execute(pool)
    .await?;
    Ok(())
}

/// Upserts an Unmanned Trader (Auction House) listing.
pub async fn pg_save_auction_listing(
    pool: &PgPool,
    l: &PersistedAuctionListing,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_auction_listings
            (regist_serial, seller_serial, seller_name, race_code, item_table_code,
             item_index, item_amount, item_upgrade_lv, price_dalant, tax_rate, status)
        VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11)
        ON CONFLICT (regist_serial) DO UPDATE SET
            price_dalant = EXCLUDED.price_dalant,
            status = EXCLUDED.status
        "#,
    )
    .bind(i64::from(l.regist_serial))
    .bind(i64::from(l.seller_serial))
    .bind(&l.seller_name)
    .bind(i16::from(l.race_code))
    .bind(i16::from(l.item_table_code))
    .bind(i32::from(l.item_index))
    .bind(i32::try_from(l.item_amount).unwrap_or(i32::MAX))
    .bind(i64::from(l.item_upgrade_lv))
    .bind(i64::from(l.price_dalant))
    .bind(i16::from(l.tax_rate))
    .bind(i16::from(l.status))
    .execute(pool)
    .await?;
    Ok(())
}

/// Upserts a character quest progress slot in `world_character_quests`.
pub async fn pg_save_character_quest(
    pool: &PgPool,
    char_serial: u32,
    db_slot: u8,
    quest_index: u32,
    act_counts: &[i32; 3],
    is_completed: bool,
) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_character_quests
            (char_serial, db_slot, quest_index, act_counts, is_completed)
        VALUES ($1, $2, $3, $4, $5)
        ON CONFLICT (char_serial, db_slot) DO UPDATE SET
            quest_index = EXCLUDED.quest_index,
            act_counts = EXCLUDED.act_counts,
            is_completed = EXCLUDED.is_completed,
            updated_at = NOW()
        "#,
    )
    .bind(i64::from(char_serial))
    .bind(i16::from(db_slot))
    .bind(i32::try_from(quest_index).unwrap_or(i32::MAX))
    .bind(&act_counts[..])
    .bind(is_completed)
    .execute(pool)
    .await?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m9_schema_ddl_is_idempotent_and_covers_all_social_economy_tables() {
        for table in [
            "world_guilds",
            "world_guild_members",
            "world_auction_listings",
            "world_post_mail",
            "world_character_quests",
        ] {
            assert!(
                M9_SCHEMA_DDL.contains(&format!("CREATE TABLE IF NOT EXISTS {table}")),
                "missing idempotent table {table}"
            );
        }
        assert!(M9_SCHEMA_DDL.contains("CHECK (bank_dalant >= 0)"));
        assert!(M9_SCHEMA_DDL.contains("CHECK (escrow_dalant >= 0)"));
        assert!(M9_SCHEMA_DDL.contains("CHECK (price_dalant > 0)"));
    }

    #[test]
    fn m9_persisted_structs_preserve_invariants() {
        let g = PersistedGuild {
            guild_serial: 100,
            guild_name: "NovusVanguard".to_string(),
            race_code: 0,
            grade: 1,
            master_serial: 7,
            bank_dalant: 500_000,
            bank_gold: 250,
        };
        assert_eq!(g.guild_name, "NovusVanguard");
        assert!(g.race_code <= 2);
    }
}
