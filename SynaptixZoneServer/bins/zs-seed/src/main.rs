//! `zs-seed` — Local development database reset & seed tool (Milestone S0, Deliverable E).
//!
//! Seeds deterministic test accounts and characters across all 3 races (Bellato, Cora, Accretia),
//! varied levels/classes, stocked inventory bags, Dalant/Gold, a Bellato guild (`DevVanguard`),
//! and a same-map Bellato party pair (`DevBellatoA` + `DevBellatoB`).
//!
//! Security contract:
//! - Passwords MUST be supplied at runtime via `--password` or `SYNAPTIX_DEV_SEED_PASSWORD`.
//! - Database URL MUST be supplied via `--database-url` or `SYNAPTIX_DATABASE_URL`.
//! - Zero hardcoded credentials; never logs passwords or password hashes.

use std::process::ExitCode;

use argon2::{
    password_hash::{PasswordHasher, SaltString},
    Argon2,
};
use clap::Parser;
use rand::rngs::OsRng;
use sqlx::postgres::PgPoolOptions;
use zs_db::{
    m4_persistence::M4_WORLD_SCHEMA_SQL, m9_social_economy::M9_SCHEMA_DDL,
    WORLD_SCHEMA_BOOTSTRAP_SQL,
};

#[derive(Debug, Parser)]
#[command(
    name = "zs-seed",
    about = "Reset and seed local dev accounts/characters/guild for SynaptixZoneServer"
)]
struct Cli {
    /// PostgreSQL 17 connection URL (or set SYNAPTIX_DATABASE_URL).
    #[arg(long)]
    database_url: Option<String>,

    /// Runtime password for all seeded dev_* accounts (or set SYNAPTIX_DEV_SEED_PASSWORD).
    #[arg(long)]
    password: Option<String>,

    /// Remove existing dev_* accounts, their characters/items, and DevVanguard guild before seeding.
    #[arg(long, default_value_t = false)]
    reset: bool,
}

struct SeedAccount {
    serial: i64,
    account_id: &'static str,
    is_staff: bool,
    grade: i16,
    cash_balance: i64,
}

struct SeedCharacter {
    serial: i64,
    account_serial: i64,
    account_id: &'static str,
    slot_index: i16,
    char_name: &'static str,
    race_sex_code: i16,
    class_code: &'static str,
    level: i16,
    dalant: i64,
    gold: i64,
    map_index: i16,
    pos: [f32; 3],
}

const SEED_ACCOUNTS: &[SeedAccount] = &[
    SeedAccount {
        serial: 900_001,
        account_id: "dev_bellato",
        is_staff: false,
        grade: 0,
        cash_balance: 50_000,
    },
    SeedAccount {
        serial: 900_002,
        account_id: "dev_cora",
        is_staff: false,
        grade: 0,
        cash_balance: 50_000,
    },
    SeedAccount {
        serial: 900_003,
        account_id: "dev_accretia",
        is_staff: false,
        grade: 0,
        cash_balance: 50_000,
    },
    SeedAccount {
        serial: 900_004,
        account_id: "dev_party2",
        is_staff: false,
        grade: 0,
        cash_balance: 50_000,
    },
    SeedAccount {
        serial: 2_000_009_001,
        account_id: "dev_gm",
        is_staff: true,
        grade: 4,
        cash_balance: 500_000,
    },
];

const SEED_CHARACTERS: &[SeedCharacter] = &[
    // Bellato Warrior (slot 0, Guild Master of DevVanguard + Party Pair A)
    SeedCharacter {
        serial: 910_001,
        account_serial: 900_001,
        account_id: "dev_bellato",
        slot_index: 0,
        char_name: "DevBellatoA",
        race_sex_code: 0,
        class_code: "BWB0",
        level: 45,
        dalant: 25_000_000,
        gold: 500_000,
        map_index: 0,
        pos: [0.0, 0.0, 0.0],
    },
    // Bellato Ranger alt (slot 1 on same account)
    SeedCharacter {
        serial: 910_002,
        account_serial: 900_001,
        account_id: "dev_bellato",
        slot_index: 1,
        char_name: "DevBellatoAlt",
        race_sex_code: 1,
        class_code: "BRB0",
        level: 20,
        dalant: 2_000_000,
        gold: 50_000,
        map_index: 0,
        pos: [15.0, 0.0, 15.0],
    },
    // Bellato Party Pair B + DevVanguard member (separate account for dual-bot party tests)
    SeedCharacter {
        serial: 910_003,
        account_serial: 900_004,
        account_id: "dev_party2",
        slot_index: 0,
        char_name: "DevBellatoB",
        race_sex_code: 1,
        class_code: "BFB0",
        level: 40,
        dalant: 10_000_000,
        gold: 250_000,
        map_index: 0,
        pos: [10.0, 0.0, 10.0],
    },
    // Cora Spiritualist (map 1)
    SeedCharacter {
        serial: 910_004,
        account_serial: 900_002,
        account_id: "dev_cora",
        slot_index: 0,
        char_name: "DevCoraA",
        race_sex_code: 2,
        class_code: "CWB0",
        level: 35,
        dalant: 15_000_000,
        gold: 300_000,
        map_index: 1,
        pos: [0.0, 0.0, 0.0],
    },
    // Accretia Warrior (map 2)
    SeedCharacter {
        serial: 910_005,
        account_serial: 900_003,
        account_id: "dev_accretia",
        slot_index: 0,
        char_name: "DevAccretiaA",
        race_sex_code: 4,
        class_code: "AWB0",
        level: 50,
        dalant: 30_000_000,
        gold: 750_000,
        map_index: 2,
        pos: [0.0, 0.0, 0.0],
    },
    // GM Character (Bellato HQ, map 0)
    SeedCharacter {
        serial: 910_006,
        account_serial: 2_000_009_001,
        account_id: "dev_gm",
        slot_index: 0,
        char_name: "DevGM",
        race_sex_code: 0,
        class_code: "BWB0",
        level: 65,
        dalant: 100_000_000,
        gold: 5_000_000,
        map_index: 0,
        pos: [5.0, 0.0, 5.0],
    },
];

const DEV_GUILD_SERIAL: i64 = 920_001;
const DEV_GUILD_NAME: &str = "DevVanguard";

fn resolve_arg_or_env(arg: Option<String>, env_key: &str) -> Result<String, String> {
    if let Some(v) = arg {
        let trimmed = v.trim();
        if !trimmed.is_empty() {
            return Ok(trimmed.to_string());
        }
    }
    match std::env::var(env_key) {
        Ok(v) if !v.trim().is_empty() => Ok(v.trim().to_string()),
        _ => Err(format!(
            "missing required value: pass CLI flag or set {env_key} in environment"
        )),
    }
}

fn hash_password_argon2(password: &str) -> Result<String, String> {
    if password.len() < 4 {
        return Err("seed password must be at least 4 characters".to_string());
    }
    let salt = SaltString::generate(&mut OsRng);
    Argon2::default()
        .hash_password(password.as_bytes(), &salt)
        .map(|h| h.to_string())
        .map_err(|e| format!("argon2 hash failed: {e}"))
}

#[tokio::main]
async fn main() -> ExitCode {
    tracing_subscriber::fmt()
        .with_target(false)
        .compact()
        .init();

    let cli = Cli::parse();
    let db_url = match resolve_arg_or_env(cli.database_url, "SYNAPTIX_DATABASE_URL") {
        Ok(u) => u,
        Err(e) => {
            tracing::error!("{e}");
            return ExitCode::FAILURE;
        }
    };
    let password = match resolve_arg_or_env(cli.password, "SYNAPTIX_DEV_SEED_PASSWORD") {
        Ok(p) => p,
        Err(e) => {
            tracing::error!("{e}");
            return ExitCode::FAILURE;
        }
    };
    let password_hash = match hash_password_argon2(&password) {
        Ok(h) => h,
        Err(e) => {
            tracing::error!("{e}");
            return ExitCode::FAILURE;
        }
    };

    let pool = match PgPoolOptions::new().max_connections(4).connect(&db_url).await {
        Ok(p) => p,
        Err(e) => {
            tracing::error!(error = %e, "Failed to connect to PostgreSQL");
            return ExitCode::FAILURE;
        }
    };

    // Ensure world_* schemas exist idempotently.
    for ddl in [WORLD_SCHEMA_BOOTSTRAP_SQL, M4_WORLD_SCHEMA_SQL, M9_SCHEMA_DDL] {
        if let Err(e) = sqlx::raw_sql(ddl).execute(&pool).await {
            tracing::error!(error = %e, "Failed to apply world schema DDL");
            return ExitCode::FAILURE;
        }
    }

    if cli.reset {
        tracing::info!("Resetting existing dev_* seed rows...");
        let reset_stmts = [
            "DELETE FROM world_guild_members WHERE guild_serial = 920001",
            "DELETE FROM world_guilds WHERE guild_serial = 920001 OR guild_name = 'DevVanguard'",
            "DELETE FROM world_characters WHERE account_id LIKE 'dev_%'",
            "DELETE FROM account_billing WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id LIKE 'dev_%')",
            "DELETE FROM accounts WHERE account_id LIKE 'dev_%'",
        ];
        for stmt in reset_stmts {
            if let Err(e) = sqlx::query(stmt).execute(&pool).await {
                tracing::error!(error = %e, stmt, "Reset query failed");
                return ExitCode::FAILURE;
            }
        }
    }

    // 1. Seed accounts + account_billing (upsert by account_id).
    for acc in SEED_ACCOUNTS {
        let res = sqlx::query(
            r#"
            INSERT INTO accounts (serial, account_id, password_hash, is_staff, grade)
            VALUES ($1, $2, $3, $4, $5)
            ON CONFLICT (account_id) DO UPDATE
                SET password_hash = EXCLUDED.password_hash,
                    is_staff = EXCLUDED.is_staff,
                    grade = EXCLUDED.grade
            "#,
        )
        .bind(acc.serial)
        .bind(acc.account_id)
        .bind(&password_hash)
        .bind(acc.is_staff)
        .bind(acc.grade)
        .execute(&pool)
        .await;
        if let Err(e) = res {
            tracing::error!(account_id = acc.account_id, error = %e, "Failed to seed account");
            return ExitCode::FAILURE;
        }

        let bill_res = sqlx::query(
            r#"
            INSERT INTO account_billing (account_serial, billing_type, cash_balance)
            VALUES ($1, 1, $2)
            ON CONFLICT (account_serial) DO UPDATE
                SET billing_type = 1,
                    cash_balance = EXCLUDED.cash_balance
            "#,
        )
        .bind(acc.serial)
        .bind(acc.cash_balance)
        .execute(&pool)
        .await;
        if let Err(e) = bill_res {
            tracing::error!(account_id = acc.account_id, error = %e, "Failed to seed account_billing");
            return ExitCode::FAILURE;
        }
    }

    // 2. Seed characters + stocked bag items (3 starter stacks per character).
    for ch in SEED_CHARACTERS {
        let res = sqlx::query(
            r#"
            INSERT INTO world_characters (
                serial, account_serial, account_id, slot_index, char_name,
                race_sex_code, class_code, level, dalant, gold,
                map_index, pos_x, pos_y, pos_z, hp, fp, sp, bag_num, is_deleted
            )
            VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, 1500, 800, 600, 3, FALSE)
            ON CONFLICT (serial) DO UPDATE
                SET level = EXCLUDED.level,
                    dalant = EXCLUDED.dalant,
                    gold = EXCLUDED.gold,
                    map_index = EXCLUDED.map_index,
                    pos_x = EXCLUDED.pos_x,
                    pos_y = EXCLUDED.pos_y,
                    pos_z = EXCLUDED.pos_z,
                    bag_num = 3,
                    is_deleted = FALSE,
                    updated_at = NOW()
            "#,
        )
        .bind(ch.serial)
        .bind(ch.account_serial)
        .bind(ch.account_id)
        .bind(ch.slot_index)
        .bind(ch.char_name)
        .bind(ch.race_sex_code)
        .bind(ch.class_code)
        .bind(ch.level)
        .bind(ch.dalant)
        .bind(ch.gold)
        .bind(ch.map_index)
        .bind(ch.pos[0])
        .bind(ch.pos[1])
        .bind(ch.pos[2])
        .execute(&pool)
        .await;
        if let Err(e) = res {
            tracing::error!(char_name = ch.char_name, error = %e, "Failed to seed character");
            return ExitCode::FAILURE;
        }

        // Seed 3 stocked bag slots (storage_code = 0: HP/FP/SP potion table_code = 13)
        for slot_i in 0..3i16 {
            let item_serial = (ch.serial as i32).saturating_mul(10) + i32::from(slot_i);
            let item_res = sqlx::query(
                r#"
                INSERT INTO world_character_items (
                    char_serial, storage_code, slot_index, item_serial,
                    table_code, item_index, dur_point, upt_info, client_index
                )
                VALUES ($1, 0, $2, $3, 13, $4, 50, 268435455, $2)
                ON CONFLICT (char_serial, storage_code, slot_index) DO UPDATE
                    SET dur_point = EXCLUDED.dur_point
                "#,
            )
            .bind(ch.serial)
            .bind(slot_i)
            .bind(item_serial)
            .bind(i32::from(slot_i))
            .execute(&pool)
            .await;
            if let Err(e) = item_res {
                tracing::error!(char_name = ch.char_name, slot = slot_i, error = %e, "Failed to seed bag item");
                return ExitCode::FAILURE;
            }
        }
    }

    // 3. Seed 1 Bellato guild (`DevVanguard`) with Master `DevBellatoA` + Member `DevBellatoB`.
    let guild_res = sqlx::query(
        r#"
        INSERT INTO world_guilds (
            guild_serial, guild_name, race_code, grade, master_serial, bank_dalant, bank_gold
        )
        VALUES ($1, $2, 0, 2, 910001, 5000000, 100000)
        ON CONFLICT (guild_serial) DO UPDATE
            SET guild_name = EXCLUDED.guild_name,
                master_serial = EXCLUDED.master_serial,
                updated_at = NOW()
        "#,
    )
    .bind(DEV_GUILD_SERIAL)
    .bind(DEV_GUILD_NAME)
    .execute(&pool)
    .await;
    if let Err(e) = guild_res {
        tracing::error!(error = %e, "Failed to seed DevVanguard guild");
        return ExitCode::FAILURE;
    }

    for (char_serial, char_name, member_grade) in [
        (910_001i64, "DevBellatoA", 2i16),
        (910_003i64, "DevBellatoB", 0i16),
    ] {
        let mem_res = sqlx::query(
            r#"
            INSERT INTO world_guild_members (guild_serial, char_serial, char_name, member_grade)
            VALUES ($1, $2, $3, $4)
            ON CONFLICT (char_serial) DO UPDATE
                SET guild_serial = EXCLUDED.guild_serial,
                    member_grade = EXCLUDED.member_grade
            "#,
        )
        .bind(DEV_GUILD_SERIAL)
        .bind(char_serial)
        .bind(char_name)
        .bind(member_grade)
        .execute(&pool)
        .await;
        if let Err(e) = mem_res {
            tracing::error!(char_name, error = %e, "Failed to seed guild member");
            return ExitCode::FAILURE;
        }
    }

    tracing::info!(
        accounts = SEED_ACCOUNTS.len(),
        characters = SEED_CHARACTERS.len(),
        guild = DEV_GUILD_NAME,
        "Seeded local dev database successfully (party pair: dev_bellato/DevBellatoA + dev_party2/DevBellatoB)"
    );
    ExitCode::SUCCESS
}
