//! PostgreSQL 17 persistence of everything that does not belong to one character: guilds, the
//! auction house, the mailboxes and the state of the world. Also the quests of a character.
//!
//! The simulation keeps the living copy. It loads all of it once at the start
//! ([`WorldRepository::load_world`]) and sends the rows that changed, together with the characters
//! that took part, to [`WorldRepository::save_world`]. That is one transaction, so an item cannot be
//! in a mail and in the bag after a crash.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};
use sqlx::{PgPool, Postgres, Row, Transaction};

use crate::{pg_save_character_tx, CharacterRecord, DbError, WorldRepository};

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

ALTER TABLE world_guilds ALTER COLUMN master_serial SET DEFAULT 0;
ALTER TABLE world_guilds ADD COLUMN IF NOT EXISTS battle_draws INTEGER NOT NULL DEFAULT 0;
ALTER TABLE world_guilds ADD COLUMN IF NOT EXISTS weekly_point DOUBLE PRECISION NOT NULL DEFAULT 0;
ALTER TABLE world_guilds ADD COLUMN IF NOT EXISTS can_elect BOOLEAN NOT NULL DEFAULT FALSE;
ALTER TABLE world_guilds ADD COLUMN IF NOT EXISTS money_history TEXT NOT NULL DEFAULT '[]';

ALTER TABLE world_guild_members ADD COLUMN IF NOT EXISTS char_level SMALLINT NOT NULL DEFAULT 1;
ALTER TABLE world_guild_members ADD COLUMN IF NOT EXISTS pvp_point BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_guild_members ADD COLUMN IF NOT EXISTS pvp_grade SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_guild_members ADD COLUMN IF NOT EXISTS guild_rank SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_guild_members ADD COLUMN IF NOT EXISTS last_conn_unix BIGINT NOT NULL DEFAULT 0;

ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS bag_place SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS item_dur BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS item_until BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS item_level SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS tax_dalant BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS start_unix BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS sell_hours SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS seller_dalant BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS buyer_serial BIGINT NOT NULL DEFAULT 0;
ALTER TABLE world_auction_listings ADD COLUMN IF NOT EXISTS buyer_name VARCHAR(17) NOT NULL DEFAULT '';

ALTER TABLE world_post_mail ADD COLUMN IF NOT EXISTS mail_number SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_post_mail ADD COLUMN IF NOT EXISTS escrow_cs_method SMALLINT NOT NULL DEFAULT 0;
ALTER TABLE world_post_mail ADD COLUMN IF NOT EXISTS escrow_item_until BIGINT NOT NULL DEFAULT 0;

ALTER TABLE world_character_quests ADD COLUMN IF NOT EXISTS quest_type SMALLINT NOT NULL DEFAULT 1;
ALTER TABLE world_character_quests ADD COLUMN IF NOT EXISTS pass_sec BIGINT NOT NULL DEFAULT 0;

CREATE TABLE IF NOT EXISTS world_character_quest_history (
    char_serial       BIGINT NOT NULL,
    place             SMALLINT NOT NULL CHECK (place BETWEEN 0 AND 69),
    quest_code        VARCHAR(8) NOT NULL,
    quest_level       SMALLINT NOT NULL DEFAULT 0,
    closed_until      BIGINT NOT NULL DEFAULT 0,
    PRIMARY KEY (char_serial, place)
);

CREATE TABLE IF NOT EXISTS world_character_quest_started (
    char_serial       BIGINT NOT NULL,
    quest_code        VARCHAR(8) NOT NULL,
    PRIMARY KEY (char_serial, quest_code)
);

CREATE TABLE IF NOT EXISTS world_state (
    state_key         VARCHAR(32) PRIMARY KEY,
    state_json        TEXT NOT NULL,
    updated_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
"#;

/// The old quests were invented (`quest_index` 0..), so their rows mean nothing now. They have no
/// row in `world_state`; this runs once.
const DROP_OLD_QUESTS: &str = "WITH first AS (INSERT INTO world_state (state_key, state_json) \
     VALUES ('quest_rows_v2', '{}') ON CONFLICT DO NOTHING RETURNING 1) \
     DELETE FROM world_character_quests WHERE EXISTS (SELECT 1 FROM first)";

/// One running quest (`_QUEST_DB_BASE::_LIST`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedQuest {
    pub db_slot: u8,
    pub quest_type: u8,
    pub quest_index: u16,
    pub act_counts: [u16; 3],
    pub pass_sec: u32,
}

/// A finished quest of an NPC (`_QUEST_DB_BASE::_NPC_QUEST_HISTORY`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedQuestDone {
    pub place: u8,
    pub code: String,
    pub level: u8,
    pub until: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct PersistedQuestLog {
    pub running: Vec<PersistedQuest>,
    pub done: Vec<PersistedQuestDone>,
    /// Quests without repetition that were started at some time.
    pub started: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedGuildMember {
    pub char_serial: u32,
    pub char_name: String,
    pub class_in_guild: u8,
    pub level: u8,
    pub pvp_point: u32,
    pub pvp_grade: u8,
    pub rank: u8,
    pub last_conn_unix: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedGuild {
    pub guild_serial: u32,
    pub guild_name: String,
    pub race_code: u8,
    pub grade: u8,
    pub emblem_back: u32,
    pub emblem_mark: u32,
    pub bank_dalant: u64,
    pub bank_gold: u64,
    /// Won, draw, lost.
    pub battles: [u32; 3],
    /// Bits of the `f64`, so that rows can be compared.
    pub weekly_point: u64,
    pub can_elect: bool,
    pub members: Vec<PersistedGuildMember>,
    /// The money lines as JSON.
    pub money_history: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedAuctionListing {
    pub regist_serial: u32,
    pub seller_serial: u32,
    pub seller_name: String,
    pub race_code: u8,
    pub bag_place: u8,
    pub item_table_code: u8,
    pub item_index: u16,
    pub item_dur: u64,
    pub item_upgrade_lv: u32,
    pub item_until: u32,
    pub item_level: u8,
    pub price_dalant: u32,
    pub tax_dalant: u32,
    pub start_unix: u32,
    pub sell_hours: u8,
    pub seller_dalant: u32,
    pub buyer_serial: u32,
    pub buyer_name: String,
    pub status: u8,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedMailItem {
    pub table_code: u8,
    pub item_index: u16,
    pub dur: u64,
    pub lv: u32,
    pub cs_method: u8,
    pub until: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PersistedMail {
    pub receiver_serial: u32,
    /// Place in the mailbox, `0..50`.
    pub place: u8,
    pub number: u8,
    pub sender_serial: u32,
    pub sender_name: String,
    pub title: String,
    pub content: String,
    pub item: Option<PersistedMailItem>,
    pub gold: u32,
    pub state: u8,
}

/// Small values that belong to the whole world, stored as JSON.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedWorldState {
    pub next_guild_serial: u32,
    pub next_auction_serial: u32,
    /// Honour guilds of each race: guild and tax rate; then the ones that follow.
    pub honor: [Vec<(u32, u8)>; 3],
    pub next_honor: [Option<Vec<(u32, u8)>>; 3],
    pub guild_rooms: Vec<PersistedGuildRoom>,
    pub guild_battles: Vec<PersistedGuildBattle>,
    /// Total, remaining, transfer count.
    pub ore: Option<(u32, u32, u8, u32)>,
    pub holy: Option<PersistedHoly>,
    pub patriarch: PersistedPatriarch,
    /// Begin of the limited sale of the cash shop, and what is left: table, item, number.
    pub cash_limited: (i64, Vec<(u8, u16, u16)>),
    pub economy: Option<PersistedEconomy>,
    pub golden_box: Option<PersistedGoldenBox>,
    pub settlement: PersistedSettlement,
    /// Limited goods of the NPC stores: store, time of the next refill, and what is left.
    pub store_limits: Vec<(u32, i64, Vec<i32>)>,
    pub greetings: PersistedGreetings,
    pub boss_record: PersistedBossRecord,
}

/// Greetings at login: name and text of the operator, of each race leader, and of the guilds.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedGreetings {
    pub gm: (String, String),
    pub race: [(String, String); 3],
    pub guild: Vec<(u32, String)>,
}

impl Default for PersistedGreetings {
    /// `db_LoadGreetingMsg` (`.c:187296`).
    fn default() -> Self {
        let pair = |a: &str, b: &str| (a.to_string(), b.to_string());
        Self {
            gm: pair("GM", "Welcome to RF World "),
            race: std::array::from_fn(|_| pair("RaceBoss", "There is no Message ")),
            guild: Vec::new(),
        }
    }
}

/// Chip wars since the last election, wins of each race, and `(leader, wars, wins)` of all time.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedBossRecord {
    pub total: u8,
    pub wins: [u8; 3],
    pub history: Vec<(u32, u32, u32)>,
}

/// Trade of the running day and the rates that follow from the last one.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedEconomy {
    pub day: i32,
    pub tax: [u32; 3],
    pub ore_rate: [f32; 3],
    pub pay_rate: [f32; 3],
    pub guides: Vec<[u16; 3]>,
    pub dalant: [f64; 3],
    pub gold: [f64; 3],
    pub mined: [[f64; 3]; 3],
    pub cut: [[f64; 3]; 3],
}

/// The mining machines of the settlement owners, two for each race.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedSettlement {
    pub machines: Vec<PersistedAutoMine>,
    /// PvP points of each guild in the running week, as the bits of an `f64`.
    pub week_kills: Vec<(u32, u64)>,
}

#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedAutoMine {
    pub guild: u32,
    pub running: bool,
    pub ore: u8,
    pub gauge: i32,
    /// Place, row and amount of each ore.
    pub places: Vec<(u8, u16, u32)>,
}

/// Counts of the golden box event that began at `begin`.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedGoldenBox {
    pub begin: i64,
    pub starter: u32,
    pub left: Vec<u16>,
    pub goods: Vec<Vec<(u16, u32)>>,
    pub leader_box: bool,
}

#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedGuildRoom {
    pub guild: u32,
    pub race: u8,
    pub room_type: u8,
    pub layer: u16,
    pub until: u32,
}

#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedGuildBattle {
    pub day: i32,
    pub hour: u8,
    pub map: u8,
    pub number: u32,
    pub guilds: [u32; 2],
    pub start_unix: i64,
}

/// The war for the holy stones (`HolyState.ini` of the original).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedHoly {
    pub scene: u8,
    pub war_number: u8,
    /// Seconds from the moment of saving to each check time.
    pub check_left_sec: [i64; 7],
    pub term_ms: [u64; 2],
    /// Day, hour and number of the last war.
    pub war_key: (i32, u8, u8),
    /// 255 is no race.
    pub master_race: u8,
    pub destroy_stone_race: u8,
    pub keeper_destroy_race: u8,
    pub destroyer_serial: u32,
    pub destroyer_name: String,
    pub destroyer_guild: u32,
    pub runner: u8,
    pub start_stone_hp: u32,
    pub stone_hp: [u32; 3],
    pub keeper_hp: u32,
    pub buffs_shown: bool,
    pub result_now: [u8; 3],
    pub result_last: [u8; 3],
    pub streak: [u8; 3],
}

impl Default for PersistedHoly {
    fn default() -> Self {
        Self {
            scene: 0,
            war_number: 1,
            check_left_sec: [0; 7],
            term_ms: [0; 2],
            war_key: (0, 0, 0),
            master_race: 0xFF,
            destroy_stone_race: 0xFF,
            keeper_destroy_race: 0xFF,
            destroyer_serial: 0,
            destroyer_name: String::new(),
            destroyer_guild: 0,
            runner: 3,
            start_stone_hp: 0,
            stone_hp: [0; 3],
            keeper_hp: 0,
            buffs_shown: false,
            result_now: [0xFF; 3],
            result_last: [0xFF; 3],
            streak: [0; 3],
        }
    }
}

/// Election, council, tax and sentences of the three races.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedPatriarch {
    pub step: u8,
    pub election: u32,
    /// Election that the council in office comes from.
    pub council_election: u32,
    /// Per race, 9 seats.
    pub council: [Vec<Option<PersistedCouncillor>>; 3],
    pub candidates: Vec<PersistedCandidate>,
    /// Per race: votes, abstentions, votes of high grades.
    pub votes: [(u32, u32, u32); 3],
    /// Characters that voted in this election.
    pub voted: Vec<u32>,
    /// Per race: tax now, and the one from tomorrow.
    pub tax: [(u8, Option<u8>); 3],
    /// Character, kind, election, minute of the start.
    pub sentences: Vec<(u32, u8, u32, u32)>,
    /// Character, number of refunds of the registration fee.
    pub refunds: Vec<(u32, u32)>,
    /// Character, elections won.
    pub wins: Vec<(u32, u32)>,
    /// Commission: patriarch, day number, Dalant.
    pub commissions: Vec<(u32, i32, u32)>,
    /// Local day of the last change of day.
    pub day: i32,
}

#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedCouncillor {
    pub serial: u32,
    pub name: String,
    pub level: u8,
    pub pvp_point: f64,
}

#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedCandidate {
    pub race: u8,
    pub serial: u32,
    pub name: String,
    pub guild_name: String,
    pub level: u8,
    pub grade: u8,
    pub pvp_point: f64,
    pub win_count: u32,
    pub on_paper: bool,
    pub score: u32,
    /// Seat won, or `None`.
    pub seat: Option<u8>,
}

/// What a character keeps besides the columns of `world_characters`, stored as JSON.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedCharExtra {
    pub pvp_point: f64,
    pub pvp_grade: u8,
    pub pvp_cash: f64,
    pub action_points: [u32; 3],
    /// The character was in the world before.
    pub started: bool,
    /// The storage bag of the own mining machine was bought.
    pub automine_bag: bool,
    /// Points of the play time limit, up to 100.
    pub fatigue: u32,
    pub pvp_day: Option<PersistedPvpDay>,
    /// Cut ore that is not in the bag yet: resource row and amount.
    pub cut_ore: Vec<(u16, u8)>,
    pub hero_result: Option<PersistedHeroResult>,
    /// Day, hour and number of the war of each ticket.
    pub mental_ticket: Option<(i32, u8, u8)>,
    pub mining_ticket: Option<(i32, u8, u8)>,
    /// PvP points lost in the running war.
    pub pvp_leak: f64,
    /// Minutes played since the election with this number.
    pub play_time: (u32, u32),
    /// Unix time in ms from which each kind of potion can be used again; 0 when ready.
    pub potion_ready: Vec<u64>,
    /// End of the 30 days with two potion effects.
    pub ext_potion_until: u32,
    /// War whose effect was ended with a potion.
    pub race_buff_cleared: Option<(i32, u8, u8)>,
    pub units: Vec<PersistedMauUnit>,
    /// Seconds until a detector can be used again; they do not pass while offline.
    pub radar_wait: u32,
    /// The ten war cries of a race leader.
    pub cry_msg: Vec<String>,
    /// Delays that still run: `(effect code, index, ms)`; they do not pass while offline.
    pub skill_delays: Vec<(u8, u16, u32)>,
    /// The same for a whole mastery: `(effect code, mastery, ms)`.
    pub mastery_delays: Vec<(u8, u8, u32)>,
}

/// `_UNIT_DB_BASE::_LIST`: one MAU of a Bellato pilot.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedMauUnit {
    pub slot: u8,
    pub frame: u8,
    pub key_serial: u16,
    /// Now and full.
    pub gauge: (u32, u32),
    pub parts: Vec<u8>,
    pub bullets: [u32; 2],
    pub spare: Vec<u32>,
    pub pulling_fee: i32,
    pub cut_time: u32,
    pub booster: u16,
    pub destroyed: bool,
}

/// `_PVPPOINT_LIMIT_DB_BASE` and `_PVP_ORDER_VIEW_DB_BASE`.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedPvpDay {
    pub day: i32,
    pub limit: f64,
    pub used: f64,
    pub kills: u32,
    pub deaths: u32,
    pub today_point: f64,
    pub temp_cash: f64,
    pub killers: Vec<u32>,
    pub war_reward: bool,
}

/// The result of a Hero NPC recipe that waits for the player.
#[derive(Debug, Clone, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct PersistedHeroResult {
    pub dialog: u8,
    pub dalant: u32,
    pub check_key: u32,
    pub select_count: u8,
    /// Place in the recipe, table, index, durability, sockets.
    pub items: Vec<(u8, u8, u16, u32, u32)>,
    pub effect: (u32, u32),
}

/// One stored thing of the world.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum WorldKey {
    State,
    Guild(u32),
    Auction(u32),
    /// Receiver and place in the box.
    Mail(u32, u8),
}

#[derive(Debug, Clone, PartialEq)]
pub enum WorldRow {
    State(Box<PersistedWorldState>),
    Guild(PersistedGuild),
    Auction(Box<PersistedAuctionListing>),
    Mail(Box<PersistedMail>),
}

pub type WorldRows = BTreeMap<WorldKey, WorldRow>;
/// New rows, and `None` for rows that are gone.
pub type WorldChanges = BTreeMap<WorldKey, Option<WorldRow>>;

/// A character that a mail can be sent to.
#[derive(Debug, Clone, PartialEq)]
pub struct CharacterName {
    pub serial: u32,
    pub name: String,
    pub race_sex_code: u8,
    pub account_serial: u32,
    pub level: u8,
    pub pvp_point: f64,
}

/// Applies all idempotent M9 DDL statements on startup.
pub async fn ensure_m9_schema(pool: &PgPool) -> Result<(), DbError> {
    for stmt in M9_SCHEMA_DDL.split(';') {
        let trimmed = stmt.trim();
        if !trimmed.is_empty() {
            sqlx::query(trimmed).execute(pool).await?;
        }
    }
    sqlx::query(DROP_OLD_QUESTS).execute(pool).await?;
    Ok(())
}

type Tx<'a, 'c> = &'a mut Transaction<'c, Postgres>;

fn big(value: u64) -> i64 {
    i64::try_from(value).unwrap_or(i64::MAX)
}

/// Numbers from `BIGINT` and smaller columns, cut to the range of `T`.
trait Get {
    fn num<T: TryFrom<i64> + Default>(&self, column: &str) -> T;
    fn small<T: TryFrom<i64> + Default>(&self, column: &str) -> T;
    fn int(&self, column: &str) -> i32;
    fn text(&self, column: &str) -> String;
}

impl Get for sqlx::postgres::PgRow {
    fn num<T: TryFrom<i64> + Default>(&self, column: &str) -> T {
        self.try_get::<i64, _>(column).ok().and_then(|v| T::try_from(v).ok()).unwrap_or_default()
    }
    fn small<T: TryFrom<i64> + Default>(&self, column: &str) -> T {
        let value = self.try_get::<i16, _>(column).ok().map(i64::from);
        value.and_then(|v| T::try_from(v).ok()).unwrap_or_default()
    }
    fn int(&self, column: &str) -> i32 {
        self.try_get::<i32, _>(column).unwrap_or(0)
    }
    fn text(&self, column: &str) -> String {
        self.try_get::<String, _>(column).unwrap_or_default()
    }
}

/// Loads the quests of a character.
pub async fn pg_load_character_quests(
    pool: &PgPool,
    char_serial: u32,
) -> Result<PersistedQuestLog, DbError> {
    let serial = i64::from(char_serial);
    let running = sqlx::query(
        "SELECT db_slot, quest_type, quest_index, act_counts, pass_sec \
         FROM world_character_quests WHERE char_serial = $1 ORDER BY db_slot",
    )
    .bind(serial)
    .fetch_all(pool)
    .await?;
    let done = sqlx::query(
        "SELECT place, quest_code, quest_level, closed_until \
         FROM world_character_quest_history WHERE char_serial = $1 ORDER BY place",
    )
    .bind(serial)
    .fetch_all(pool)
    .await?;
    let started = sqlx::query(
        "SELECT quest_code FROM world_character_quest_started WHERE char_serial = $1 \
         ORDER BY quest_code",
    )
    .bind(serial)
    .fetch_all(pool)
    .await?;
    let quest = |r: &sqlx::postgres::PgRow| {
        let counts = r.try_get::<Vec<i32>, _>("act_counts").unwrap_or_default();
        let count = |i: usize| counts.get(i).and_then(|c| u16::try_from(*c).ok());
        PersistedQuest {
            db_slot: r.small("db_slot"),
            quest_type: r.small("quest_type"),
            quest_index: u16::try_from(r.int("quest_index")).unwrap_or(u16::MAX),
            act_counts: std::array::from_fn(|i| count(i).unwrap_or(u16::MAX)),
            pass_sec: r.num("pass_sec"),
        }
    };
    let old = |r: &sqlx::postgres::PgRow| PersistedQuestDone {
        place: r.small("place"),
        code: r.text("quest_code"),
        level: r.small("quest_level"),
        until: r.num("closed_until"),
    };
    Ok(PersistedQuestLog {
        running: running.iter().map(quest).collect(),
        done: done.iter().map(old).collect(),
        started: started.iter().map(|r| r.text("quest_code")).collect(),
    })
}

/// Replaces the quests of a character inside an open transaction.
pub async fn pg_save_character_quests_tx(
    tx: Tx<'_, '_>,
    char_serial: u32,
    log: &PersistedQuestLog,
) -> Result<(), DbError> {
    let serial = i64::from(char_serial);
    for delete in [
        "DELETE FROM world_character_quests WHERE char_serial = $1",
        "DELETE FROM world_character_quest_history WHERE char_serial = $1",
    ] {
        sqlx::query(delete).bind(serial).execute(&mut **tx).await?;
    }
    for q in &log.running {
        sqlx::query(
            "INSERT INTO world_character_quests \
             (char_serial, db_slot, quest_type, quest_index, act_counts, pass_sec, is_completed) \
             VALUES ($1, $2, $3, $4, $5, $6, $7)",
        )
        .bind(serial)
        .bind(i16::from(q.db_slot))
        .bind(i16::from(q.quest_type))
        .bind(i32::from(q.quest_index))
        .bind(q.act_counts.map(i32::from).to_vec())
        .bind(i64::from(q.pass_sec))
        .bind(q.pass_sec == u32::MAX)
        .execute(&mut **tx)
        .await?;
    }
    for d in &log.done {
        sqlx::query(
            "INSERT INTO world_character_quest_history \
             (char_serial, place, quest_code, quest_level, closed_until) VALUES ($1, $2, $3, $4, $5)",
        )
        .bind(serial)
        .bind(i16::from(d.place))
        .bind(&d.code)
        .bind(i16::from(d.level))
        .bind(i64::from(d.until))
        .execute(&mut **tx)
        .await?;
    }
    for code in &log.started {
        sqlx::query(
            "INSERT INTO world_character_quest_started (char_serial, quest_code) VALUES ($1, $2) \
             ON CONFLICT DO NOTHING",
        )
        .bind(serial)
        .bind(code)
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

async fn save_guild(tx: Tx<'_, '_>, g: &PersistedGuild) -> Result<(), DbError> {
    let master = g.members.iter().find(|m| m.class_in_guild == 2).map_or(0, |m| m.char_serial);
    sqlx::query(
        r#"
        INSERT INTO world_guilds
            (guild_serial, guild_name, race_code, grade, master_serial, emblem_back, emblem_mark,
             bank_dalant, bank_gold, battle_wins, battle_draws, battle_losses, weekly_point,
             can_elect, money_history)
        VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15)
        ON CONFLICT (guild_serial) DO UPDATE SET
            guild_name = EXCLUDED.guild_name,
            grade = EXCLUDED.grade,
            master_serial = EXCLUDED.master_serial,
            emblem_back = EXCLUDED.emblem_back,
            emblem_mark = EXCLUDED.emblem_mark,
            bank_dalant = EXCLUDED.bank_dalant,
            bank_gold = EXCLUDED.bank_gold,
            battle_wins = EXCLUDED.battle_wins,
            battle_draws = EXCLUDED.battle_draws,
            battle_losses = EXCLUDED.battle_losses,
            weekly_point = EXCLUDED.weekly_point,
            can_elect = EXCLUDED.can_elect,
            money_history = EXCLUDED.money_history,
            updated_at = NOW()
        "#,
    )
    .bind(i64::from(g.guild_serial))
    .bind(&g.guild_name)
    .bind(i16::from(g.race_code))
    .bind(i16::from(g.grade))
    .bind(i64::from(master))
    // The same 32 bits; the columns are signed.
    .bind(g.emblem_back as i32)
    .bind(g.emblem_mark as i32)
    .bind(big(g.bank_dalant))
    .bind(big(g.bank_gold))
    .bind(g.battles[0] as i32)
    .bind(g.battles[1] as i32)
    .bind(g.battles[2] as i32)
    .bind(f64::from_bits(g.weekly_point))
    .bind(g.can_elect)
    .bind(&g.money_history)
    .execute(&mut **tx)
    .await?;
    let serials: Vec<i64> = g.members.iter().map(|m| i64::from(m.char_serial)).collect();
    sqlx::query("DELETE FROM world_guild_members WHERE guild_serial = $1 AND char_serial <> ALL($2)")
        .bind(i64::from(g.guild_serial))
        .bind(serials)
        .execute(&mut **tx)
        .await?;
    for m in &g.members {
        sqlx::query(
            r#"
            INSERT INTO world_guild_members
                (guild_serial, char_serial, char_name, member_grade, char_level, pvp_point,
                 pvp_grade, guild_rank, last_conn_unix)
            VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9)
            ON CONFLICT (char_serial) DO UPDATE SET
                guild_serial = EXCLUDED.guild_serial,
                char_name = EXCLUDED.char_name,
                member_grade = EXCLUDED.member_grade,
                char_level = EXCLUDED.char_level,
                pvp_point = EXCLUDED.pvp_point,
                pvp_grade = EXCLUDED.pvp_grade,
                guild_rank = EXCLUDED.guild_rank,
                last_conn_unix = EXCLUDED.last_conn_unix
            "#,
        )
        .bind(i64::from(g.guild_serial))
        .bind(i64::from(m.char_serial))
        .bind(&m.char_name)
        .bind(i16::from(m.class_in_guild))
        .bind(i16::from(m.level))
        .bind(i64::from(m.pvp_point))
        .bind(i16::from(m.pvp_grade))
        .bind(i16::from(m.rank))
        .bind(i64::from(m.last_conn_unix))
        .execute(&mut **tx)
        .await?;
    }
    Ok(())
}

async fn save_listing(tx: Tx<'_, '_>, l: &PersistedAuctionListing) -> Result<(), DbError> {
    sqlx::query(
        r#"
        INSERT INTO world_auction_listings
            (regist_serial, seller_serial, seller_name, race_code, bag_place, item_table_code,
             item_index, item_amount, item_dur, item_upgrade_lv, item_until, item_level,
             price_dalant, tax_dalant, start_unix, sell_hours, seller_dalant, buyer_serial,
             buyer_name, status)
        VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15, $16, $17, $18,
                $19, $20)
        ON CONFLICT (regist_serial) DO UPDATE SET
            bag_place = EXCLUDED.bag_place,
            price_dalant = EXCLUDED.price_dalant,
            tax_dalant = EXCLUDED.tax_dalant,
            start_unix = EXCLUDED.start_unix,
            sell_hours = EXCLUDED.sell_hours,
            seller_dalant = EXCLUDED.seller_dalant,
            buyer_serial = EXCLUDED.buyer_serial,
            buyer_name = EXCLUDED.buyer_name,
            status = EXCLUDED.status
        "#,
    )
    .bind(i64::from(l.regist_serial))
    .bind(i64::from(l.seller_serial))
    .bind(&l.seller_name)
    .bind(i16::from(l.race_code))
    .bind(i16::from(l.bag_place))
    .bind(i16::from(l.item_table_code))
    .bind(i32::from(l.item_index))
    // Only for people who read the table: at least 1. `item_dur` holds the real value.
    .bind(i32::try_from(l.item_dur).unwrap_or(1).max(1))
    .bind(l.item_dur as i64)
    .bind(i64::from(l.item_upgrade_lv))
    .bind(i64::from(l.item_until))
    .bind(i16::from(l.item_level))
    .bind(i64::from(l.price_dalant.max(1)))
    .bind(i64::from(l.tax_dalant))
    .bind(i64::from(l.start_unix))
    .bind(i16::from(l.sell_hours))
    .bind(i64::from(l.seller_dalant))
    .bind(i64::from(l.buyer_serial))
    .bind(&l.buyer_name)
    .bind(i16::from(l.status))
    .execute(&mut **tx)
    .await?;
    Ok(())
}

/// The key of a mail row: 50 places for each receiver.
fn mail_serial(receiver: u32, place: u8) -> i64 {
    i64::from(receiver) * 50 + i64::from(place)
}

async fn save_mail(tx: Tx<'_, '_>, m: &PersistedMail) -> Result<(), DbError> {
    let item = m.item.as_ref();
    sqlx::query(
        r#"
        INSERT INTO world_post_mail
            (post_serial, sender_serial, sender_name, receiver_serial, receiver_name, title,
             content, escrow_table_code, escrow_item_index, escrow_item_dur, escrow_item_lv,
             escrow_cs_method, escrow_item_until, escrow_gold, state, mail_number)
        VALUES ($1, $2, $3, $4, '', $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15)
        ON CONFLICT (post_serial) DO UPDATE SET
            sender_serial = EXCLUDED.sender_serial,
            sender_name = EXCLUDED.sender_name,
            title = EXCLUDED.title,
            content = EXCLUDED.content,
            escrow_table_code = EXCLUDED.escrow_table_code,
            escrow_item_index = EXCLUDED.escrow_item_index,
            escrow_item_dur = EXCLUDED.escrow_item_dur,
            escrow_item_lv = EXCLUDED.escrow_item_lv,
            escrow_cs_method = EXCLUDED.escrow_cs_method,
            escrow_item_until = EXCLUDED.escrow_item_until,
            escrow_gold = EXCLUDED.escrow_gold,
            state = EXCLUDED.state,
            mail_number = EXCLUDED.mail_number
        "#,
    )
    .bind(mail_serial(m.receiver_serial, m.place))
    .bind(i64::from(m.sender_serial))
    .bind(&m.sender_name)
    .bind(i64::from(m.receiver_serial))
    .bind(&m.title)
    .bind(&m.content)
    .bind(item.map(|i| i16::from(i.table_code)))
    .bind(item.map(|i| i32::from(i.item_index)))
    .bind(item.map_or(0, |i| i.dur as i64))
    .bind(item.map_or(0, |i| i64::from(i.lv)))
    .bind(item.map_or(0, |i| i16::from(i.cs_method)))
    .bind(item.map_or(0, |i| i64::from(i.until)))
    .bind(i64::from(m.gold))
    .bind(i16::from(m.state))
    .bind(i16::from(m.number))
    .execute(&mut **tx)
    .await?;
    Ok(())
}

async fn save_row(tx: Tx<'_, '_>, row: &WorldRow) -> Result<(), DbError> {
    match row {
        WorldRow::Guild(g) => save_guild(tx, g).await,
        WorldRow::Auction(l) => save_listing(tx, l).await,
        WorldRow::Mail(m) => save_mail(tx, m).await,
        WorldRow::State(state) => {
            sqlx::query(
                "INSERT INTO world_state (state_key, state_json) VALUES ('world', $1) \
                 ON CONFLICT (state_key) DO UPDATE SET \
                 state_json = EXCLUDED.state_json, updated_at = NOW()",
            )
            .bind(serde_json::to_string(state)?)
            .execute(&mut **tx)
            .await?;
            Ok(())
        }
    }
}

async fn delete_row(tx: Tx<'_, '_>, key: WorldKey) -> Result<(), DbError> {
    let (sql, serial) = match key {
        WorldKey::State => return Ok(()),
        WorldKey::Guild(g) => ("DELETE FROM world_guilds WHERE guild_serial = $1", i64::from(g)),
        WorldKey::Auction(l) => {
            ("DELETE FROM world_auction_listings WHERE regist_serial = $1", i64::from(l))
        }
        WorldKey::Mail(receiver, place) => {
            ("DELETE FROM world_post_mail WHERE post_serial = $1", mail_serial(receiver, place))
        }
    };
    sqlx::query(sql).bind(serial).execute(&mut **tx).await?;
    Ok(())
}

impl WorldRepository {
    /// Everything the world needs at the start, and the names of all characters.
    pub async fn load_world(&self) -> Result<(WorldRows, Vec<CharacterName>), DbError> {
        let pool = self.pool();
        let mut rows = WorldRows::new();
        let state = sqlx::query("SELECT state_json FROM world_state WHERE state_key = 'world'")
            .fetch_optional(pool)
            .await?;
        if let Some(r) = state {
            let state = serde_json::from_str(&r.text("state_json"))?;
            rows.insert(WorldKey::State, WorldRow::State(Box::new(state)));
        }

        let mut members: BTreeMap<u32, Vec<PersistedGuildMember>> = BTreeMap::new();
        let all = sqlx::query("SELECT * FROM world_guild_members ORDER BY joined_at, char_serial")
            .fetch_all(pool)
            .await?;
        for r in all {
            members.entry(r.num("guild_serial")).or_default().push(PersistedGuildMember {
                char_serial: r.num("char_serial"),
                char_name: r.text("char_name"),
                class_in_guild: r.small("member_grade"),
                level: r.small("char_level"),
                pvp_point: r.num("pvp_point"),
                pvp_grade: r.small("pvp_grade"),
                rank: r.small("guild_rank"),
                last_conn_unix: r.num("last_conn_unix"),
            });
        }
        for r in sqlx::query("SELECT * FROM world_guilds").fetch_all(pool).await? {
            let guild_serial = r.num("guild_serial");
            let guild = PersistedGuild {
                guild_serial,
                guild_name: r.text("guild_name"),
                race_code: r.small("race_code"),
                grade: r.small("grade"),
                emblem_back: r.int("emblem_back") as u32,
                emblem_mark: r.int("emblem_mark") as u32,
                bank_dalant: r.num("bank_dalant"),
                bank_gold: r.num("bank_gold"),
                battles: ["battle_wins", "battle_draws", "battle_losses"].map(|c| r.int(c) as u32),
                weekly_point: r.try_get::<f64, _>("weekly_point").unwrap_or(0.0).to_bits(),
                can_elect: r.try_get("can_elect").unwrap_or(false),
                members: members.remove(&guild_serial).unwrap_or_default(),
                money_history: r.text("money_history"),
            };
            rows.insert(WorldKey::Guild(guild_serial), WorldRow::Guild(guild));
        }

        for r in sqlx::query("SELECT * FROM world_auction_listings").fetch_all(pool).await? {
            let listing = PersistedAuctionListing {
                regist_serial: r.num("regist_serial"),
                seller_serial: r.num("seller_serial"),
                seller_name: r.text("seller_name"),
                race_code: r.small("race_code"),
                bag_place: r.small("bag_place"),
                item_table_code: r.small("item_table_code"),
                item_index: r.int("item_index") as u16,
                item_dur: r.try_get::<i64, _>("item_dur").unwrap_or(0) as u64,
                item_upgrade_lv: r.num("item_upgrade_lv"),
                item_until: r.num("item_until"),
                item_level: r.small("item_level"),
                price_dalant: r.num("price_dalant"),
                tax_dalant: r.num("tax_dalant"),
                start_unix: r.num("start_unix"),
                sell_hours: r.small("sell_hours"),
                seller_dalant: r.num("seller_dalant"),
                buyer_serial: r.num("buyer_serial"),
                buyer_name: r.text("buyer_name"),
                status: r.small("status"),
            };
            let key = WorldKey::Auction(listing.regist_serial);
            rows.insert(key, WorldRow::Auction(Box::new(listing)));
        }

        for r in sqlx::query("SELECT * FROM world_post_mail").fetch_all(pool).await? {
            let post = r.try_get::<i64, _>("post_serial").unwrap_or(0);
            let item = r.try_get::<Option<i16>, _>("escrow_table_code").ok().flatten();
            let mail = PersistedMail {
                receiver_serial: r.num("receiver_serial"),
                place: post.rem_euclid(50) as u8,
                number: r.small("mail_number"),
                sender_serial: r.num("sender_serial"),
                sender_name: r.text("sender_name"),
                title: r.text("title"),
                content: r.text("content"),
                item: item.map(|table| PersistedMailItem {
                    table_code: table as u8,
                    item_index: r.int("escrow_item_index") as u16,
                    dur: r.try_get::<i64, _>("escrow_item_dur").unwrap_or(0) as u64,
                    lv: r.num("escrow_item_lv"),
                    cs_method: r.small("escrow_cs_method"),
                    until: r.num("escrow_item_until"),
                }),
                gold: r.num("escrow_gold"),
                state: r.small("state"),
            };
            let key = WorldKey::Mail(mail.receiver_serial, mail.place);
            rows.insert(key, WorldRow::Mail(Box::new(mail)));
        }

        let names = sqlx::query(
            "SELECT serial, char_name, race_sex_code, account_serial, level, \
             COALESCE((extra_json::jsonb ->> 'pvp_point')::double precision, 0) AS pvp_point \
             FROM world_characters WHERE is_deleted = FALSE",
        )
        .fetch_all(pool)
        .await?
        .iter()
        .map(|r| CharacterName {
            serial: r.num("serial"),
            name: r.text("char_name"),
            race_sex_code: r.small("race_sex_code"),
            account_serial: r.num("account_serial"),
            level: r.small("level"),
            pvp_point: r.try_get("pvp_point").unwrap_or(0.0),
        })
        .collect();
        Ok((rows, names))
    }

    /// Saves changed world rows and characters in one transaction. Deletions come first: a new
    /// guild may take the name of a dissolved one.
    /// Everything at once; when that fails, piece by piece, so that one bad character does not keep
    /// all others out of the database.
    pub(crate) async fn save_world_or_parts(
        &self,
        changes: &WorldChanges,
        characters: &[CharacterRecord],
    ) -> Result<(), DbError> {
        let Err(e) = self.save_world(changes, characters).await else { return Ok(()) };
        tracing::error!(rows = changes.len(), characters = characters.len(), "save failed: {e}");
        if characters.is_empty() {
            return Err(e);
        }
        self.save_world(changes, &[]).await?;
        for rec in characters {
            if let Err(e) = self.save_world(&WorldChanges::new(), std::slice::from_ref(rec)).await {
                tracing::error!(char_serial = rec.serial, "character not saved: {e}");
            }
        }
        Ok(())
    }

    pub async fn save_world(
        &self,
        changes: &WorldChanges,
        characters: &[CharacterRecord],
    ) -> Result<(), DbError> {
        let mut tx = self.pool().begin().await?;
        for (key, _) in changes.iter().filter(|(_, row)| row.is_none()) {
            delete_row(&mut tx, *key).await?;
        }
        for row in changes.values().flatten() {
            save_row(&mut tx, row).await?;
        }
        for rec in characters {
            pg_save_character_tx(&mut tx, rec).await?;
        }
        tx.commit().await?;
        Ok(())
    }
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
            "world_character_quest_history",
            "world_character_quest_started",
            "world_state",
        ] {
            assert!(
                M9_SCHEMA_DDL.contains(&format!("CREATE TABLE IF NOT EXISTS {table}")),
                "missing idempotent table {table}"
            );
        }
        for line in M9_SCHEMA_DDL.lines().filter(|l| l.contains("ADD COLUMN")) {
            assert!(line.contains("ADD COLUMN IF NOT EXISTS"), "{line}");
        }
        assert!(M9_SCHEMA_DDL.contains("CHECK (bank_dalant >= 0)"));
        assert!(M9_SCHEMA_DDL.contains("CHECK (price_dalant > 0)"));
    }

    #[test]
    fn state_json_survives_new_fields_and_keeps_its_values() {
        let old: PersistedWorldState = serde_json::from_str("{\"next_guild_serial\":7}").unwrap();
        assert_eq!(old.next_guild_serial, 7);
        let state = PersistedWorldState {
            honor: [vec![(3, 5)], Vec::new(), Vec::new()],
            ore: Some((5940, 4158, 0, 0)),
            ..old
        };
        let text = serde_json::to_string(&state).unwrap();
        assert_eq!(serde_json::from_str::<PersistedWorldState>(&text).unwrap(), state);
        assert_eq!(mail_serial(u32::MAX, 49).rem_euclid(50), 49);
    }
}
