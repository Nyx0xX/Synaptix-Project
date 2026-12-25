---
owner: zoneserver-rebuild
status: verified
last_verified_commit: c48bccb
last_verified_date: 2026-12-25
source_paths:
  - SynaptixZoneServer/README.md
  - SynaptixZoneServer/.gitignore
  - SynaptixZoneServer/Cargo.toml
  - SynaptixZoneServer/zoneserver.sample.toml
  - SynaptixZoneServer/docs/ARCHITECTURE.md
  - SynaptixZoneServer/docs/SYMBOL_CONCORDANCE.md
---

# ZoneServer Rebuild — Build, Contracts & Guardrails

## Toolchain & Verified Final M0–M10 Build/QA Gates (Windows PowerShell 5.1)

- **Rust toolchain (verified installed):** `rustc 1.96.0` / `cargo 1.96.0` (`x86_64-pc-windows-msvc`; CI/VPS target `x86_64-unknown-linux-gnu`).
- **M0–M10 verified gate commands & final baselines:**

```powershell
Set-Location "D:\Coding Zone\Synaptix_Project\SynaptixZoneServer"
cargo check --workspace --all-targets; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo clippy --workspace --all-targets -- -D warnings; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo test --workspace; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo build --workspace --release; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\release\synaptix-zoned.exe --config .\zoneserver.sample.toml --check-config
```

- **Formatting note:** `cargo fmt --all -- --check` traverses `../SynaptixLicense/` via path dependency and flags pre-existing whitespace diffs; use `cargo fmt -p <crate> -- --check` when checking Track 8 crates only.
- **Baseline git checkpoint (`c48bccb`, `2026-12-25`):** **`125/125` PASS** (`wall_edits.rs`, `0` legacy publisher hits, `PROTOCOL_VER_NATIVE_CLIENT_415 = 100_644`); **LIVE on `reforged-faith-id-01`** (`2026-12-26`, Ubuntu `26.04.1`, PG `17.12`, `77` maps / `66` tables / `278` stores+NPCs / `12,880` spawners, `outcome=valid_online`, `188 µs` live tick, ports `play.reforgedfaith.id:27780` Gate / `:10005` ModSync / `127.0.0.1:28180/healthz`; **Linux build note:** workspace manifest pulls sibling `../SynaptixClient/gdext/crates/synaptix-protocol` via `bins/zs-bot`). Commit-`6362527` LTO+strip `synaptix-zoned.exe` = `10,048,000` B (`9.58 MiB`, `aws-lc-rs v1.20.0`); `--check-config` live `RF_Bin` PASS (`elapsed_ms=1983`, `66` tables, `77` maps, `files=8341`); safety audit: `0` `unsafe` workspace-wide, `0` `odbc`/`tiberius`/`winapi`/`native-tls`/`openssl` in `Cargo.lock`.
- **S2 verified green across both repos (post-`c48bccb`, uncommitted):**
  - `SynaptixZoneServer`: **`132/132` PASS** (`zs-bot 2/2`, `zs-sim 48/48`, `zs-protocol 35`, `zs-db 16`, `zs-world 7`, `synaptix-zoned 6`), release build green.
  - `SynaptixClient/gdext`: **`34/34` PASS** (`RunId: 20261225_133312` intact, `0` legacy publisher hits), debug & release DLLs built cleanly.
  - Key S2 features: PG `world_character_sfcont` persistence (`zs-db/src/lib.rs:159`, active buffs re-emitted on `[3, 1]` relogin), `L2` live `_MASTERY_PARAM` weighted vitals, `MAX_PLAYER_LEVEL = 66` (`combat.rs:43`), natural combat PT/EXP/Dalant drops, death EXP loss & `[7, 26]` recovery, class change/reset (`[11, 6/24/26]`), `docs/contract/protocol.json` `1.1.0` with 6 S2 golden hex fixtures.
  - Pending start of S3: sync `STATUS_MATRIX.md` (→ `24 DONE`), `PROTOCOL.md`, `bridge.md`, and remove 1 remaining legacy publisher hit at `docs/contract/bridge.md:16`.
- **S1 baseline (post-`c48bccb`, uncommitted):** live `--export-client-data` (`main.rs:365`: `maps=77`, `stores=278`, `monsters=1999`, `npcs=278`, `portals=886`, `8` JSON tables — **dev-only; leaks `server_rates`/`exp_reward`/`att_fc_std`/`view_ext`/`att_ext`**, and unit test `export_data.rs:495` has stale path `Server/RF_Bin` vs `Server/Zoneserver/RF_Bin`); `STATUS_MATRIX.md` last synced at `17 DONE / 145 PARTIAL / 118 MISSING / 29 WONT_IMPLEMENT = 309`; `docs/contract/{protocol.json,PROTOCOL.md,bridge.md}` cross-tested by both repos.
- **S0 tooling & docs (post-`c48bccb`, uncommitted):** `bins/zs-seed`, `bins/zs-bot`, `zoneserver.dev.toml` (loopback `127.0.0.1` + public-bind mock license fail-fast guard), `scripts/dev-{start,stop}.ps1`, `docs/OPEN_QUESTIONS.md` (`OQ-01..OQ-09`), `docs/contract/portal_sequence.md`.
- **Keep `crates/zs-world/src/wall_edits.rs`** (installed by Dev Claude, `RunId: 20261225_063041`, flattens 10 Crag Mine gate wall snags in sync with `SynaptixClient`; hooks in `zs-world/src/lib.rs:10` and `zs-world/src/map_oper.rs:162`).
- **20-domain native-parity audit & brand cleanup (committed in `c48bccb`):**
  - 155 `ClientLineAnalysis` arms vs 280 native C→S routes & 646 S→C `byType[]` pairs (`0` remaining mismatches).
  - **F1 (CRITICAL):** `_force_request_clzo` / `_class_skill_request_clzo` moved from invalid `type0 = 6` to native **`(17, 1/4/7)`** (`lobby_and_spawn.rs:645-655`; regression test rejects stale `(6, 4)` at line `2470`).
  - **F2 (MEDIUM):** `gold_to_dalant_fee_pct` fixed from `5%` to native **`10%`** (`pc_ExchangeGoldForDalant` @ `0x1400B11D0`).
  - Brand cleanup: legacy publisher label removed (`0` hits outside `target/`); constant renamed to `PROTOCOL_VER_NATIVE_CLIENT_415` (`100_644`, `zs-protocol/src/lib.rs:37`).
- **Live-playtest & `zs-db` audit fixes (committed in `c48bccb`):**
  - NPC buttons: `(12, 17)` → `[12, 18]` `LimitItemNumRequest`, `(24, 10)` `RequestDialogWithNPC`, `(24, 20)` → `[24, 21]` `RequestQuestListFromNPC`, `(57, 1)` → `[57, 2]` `CashItemRemoteStore::GoodsList`, `(13, 26)` → `[13, 27]` `SetTargetObjectRequest` (`lobby_and_spawn.rs`).
  - Movement stutter: `validate_and_snap_move_pos` (`movement.rs:118`) probes `candidate_pos` first without per-stride `CanYouGoThere`, ignores idempotent `RealMovPosRequest` / redundant `Stop` without `[4, 3]` rollback, and logs real rollbacks at `info!`.
  - GM commands (`chat_and_gm.rs`): added `CPlayer::m_dbForce` (`MAX_FORCE_SLOTS = 88`, `[3, 10]`), `[3, 43]` `_stat_inform_zocl`, `%allskill`, `%allskill pt <1..=99>`, `%full force`, `%upskill`, `%upforce`, and `%100succ`.
  - Live boot verified on `RF_Bin` (`logs/synaptix-zoned.log`): `hydrated_stores=278`, `matched_store_dummies=278`, `hydrated_npcs=278`, `hydrated_spawners=12880`, `unique_maps_with_spawners=65`, `NeutralC` wakes up with `256` initial monsters.
  - PG `world_characters` persistence (`zs-db/src/lib.rs:130-146`): idempotently adds & persists `macro_raw BYTEA` (`954B`), `link_board_raw BYTEA` (`100B` = 50×`u16`), and `link_lock SMALLINT` atomically in `save_avator_logout` and loads them in `load_avator`.
  - Monster AOI: round-robin multi-dummy spawners, initial wake-up burst capped at `MAX_SPAWNS_PER_TICK = 256` (`spawner.rs:43`) on occupied maps, native 2D sector rectangle visibility, and `stream_monster_aoi_diff_for_player` (`monster.rs:456`, `movement.rs:239`) on sector transition (`[4, 11]` / `[4, 22]` / `[3, 24]`).
  - NPC / Store: `CMapOperation::LoadMaps` loads `*sd` store dummies (`_LoadStoreDummy`), `hydrate_stores_from_tables` (`store_and_trunk.rs:193`) maps real `m_fCenterPos` into `[12, 9]` (skipping unmatched stores), and `CMerchant` (`[3, 17]` / `[4, 12]` / `[3, 25]`) streams via `send_aoi_npcs_to_player` / `stream_npc_aoi_diff_for_player` (`store_and_trunk.rs:315,355`).
  - Opcodes triaged: `(4, 32)` `MoveInfoRequeset` (`trace!` no-op), `(13, 25)` `AlterWindowInfoRequest` (`56B`, `m_WindowInfo`), `(13, 28)` `ReleaseTargetObjectRequest` (`1B`).
  - `[29, 2]` `_billing_inform_zocl`: `should_emit_billing_inform` (`crates/zs-sim/src/lobby_and_spawn.rs:1751`) suppresses emission whenever `i_type <= 1` or `stEndDate` is `0-0-0` (even for `i_type == 2 | 5` with `remain_min > 0`).
  - `[13, 21]` `_mode_change_request_clzo` Peace ↔ Combat + Sit/Stand implemented (`ModeChangeRequest` / `pc_ChangeModeType` / `SenseState` → `[4, 25]` `_state_inform_zocl`, `lobby_and_spawn.rs:1026`, `movement.rs:548-664`) with full `STATE_FLAG_*` bitmask composition so `MoveTypeChangeRequeset` (`[4, 31]`) no longer overwrites Combat/Sit bits.
  - All 6 remaining `type0 = 13` IDA switch-offset (`v48 -= 2`) routes fixed & verified: UILock **`(13, 127/129/131/134)`** (`lobby_and_spawn.rs:576-583`) and Patriarch Tax Rate **`(13, 118/120)`** (`lobby_and_spawn.rs:735-736`).
  - Live diagnostic logging (`tracing::info!`) active in `ClientLineAnalysis` fallback (`_ =>`), `ModeChangeRequest` (`[13, 21]`), and `[29, 2]` billing inform decision in `pc_NewPosStart` (`lobby_and_spawn.rs:1830`).
  - `zs-db` audit fixes: `debit_cash_coin` delegates to `pg_debit_cash_coins_acid`; `world_characters` partial unique indexes `WHERE is_deleted = FALSE`; atomic single-tx `save_avator_logout` (char + items + trunk, `rows_affected() == 1`); non-swallowed `load_avator` errors; clamped casts; UTF-8-safe `event_type` (`chars().take(48)`); duplicate `ensure_m4_schema()` removed from `main.rs`.
  - Earlier live fixes included: `ModSyncServer` opcode `501` (`S2C_MAP_COUNT`) sends `map_count = 77` (`main.rs:536`); empty-map hibernation in `crates/zs-sim/src/{spawner,monster}.rs` (`soak_m10.rs:795`); dependency-free file logging via `TeeMakeWriter` / `[observability] log_file = "logs/synaptix-zoned.log"` (`config.rs`, `main.rs`, `zoneserver.sample.toml`).
- **CRITICAL RE Pitfall — IDA double switch-offset shift in `CNetworkEX::ClientLineAnalysis`:** Outer switch uses `switch (--v39)` on `m_byType[0]` (`case 12:` → wire `type0 = 13`, NOT `12`); inner switches subtract a base offset (e.g. `v48 -= 2; switch (v48)` so `case 19:` → wire `type1 = 21`, NOT `19`). `_mode_change_request_clzo` is wire **`[13, 21]`** (`RF_Online_415.bin.c:334910-334953`). Always cross-check wire `(type0, type1)` against the client sender when adding/auditing opcodes.
- **Live Windows E2E verified (`2026-12-25`, PG 17 `127.0.0.1:5432/synaptix_auth` + real `synaptix-authd` `127.0.0.1:29000`, world `RF NOVUS`, `--dev-mock-license`):** M1–M10 schemas (`world/trunk/summons/war/social/audit`) bootstrapped idempotently with zero errors; `/healthz`: `status: "ok"`, `world_open: true`, `world_service: true`, `loaded_maps: 77`, `loaded_tables: 66`; live `OnRun` tick latency (`5,173` mon blocks / `30,263` spawn cap) = **`676–677 µs` (`0.68 ms`)**; graceful `Ctrl+C` drain = `exit_code=0`, **`113.18 ms`** internal (`190.44 ms` E2E). Local `SynaptixZoneServer/zoneserver.toml` is strictly gitignored (`.gitignore:12`).

## Cross-Team Contracts (Read-Only Upstream)

- **AuthServer Zone Listener (`:29000`):** Match `SynaptixAuthServer/crates/auth-core/src/zone_listener.rs` (`[1,1]` `OpenWorldRequest`, `[20,1]`, `[50,x]`) and [../../contracts/wire-protocols/ports-and-framing.md](../../contracts/wire-protocols/ports-and-framing.md).
- **Licensing v1:** Consume `../SynaptixLicense/crates/synaptix-license-core` (`features = ["hwid", "fetch"]`, pure-Rust `rustls` / `aws-lc-rs v1.20.0`, no `native-tls`/`openssl-sys`, 72h signed offline grace cache, 6h refresh, `max_users <= min(2532, license.max_users)`) per [../../contracts/licensing/INDEX.md](../../contracts/licensing/INDEX.md).
- **World/Map & Client Symmetry:** Follow `.aether/Specs/World & Map/World & Map Reference/` (`CBsp::GetNextYposForServer` `±23` parity, `Map_Data.spt`) and `SynaptixClient/docs/PROTOCOL_CONCORDANCE.md` (`VCAES`, `5050 ms` SpeedHack `[102,2..3]`, `2500 ms` keepalive `[101,0]`, Atmosphere Sync `(251, 10)`).

## Performance Target & Guardrails

- **Target:** `2,532+` concurrent players/bots at `< 5 ms` fixed simulation tick (`unsafe_code = "forbid"`, zero production `.unwrap()`/`.expect()`, pre-allocated entity arenas, sparse sector maps, `[u64; 40]` AOI bitsets, encrypt-once `CircleReport` fan-out).
- **No Legacy C++ Porting:** Never continue or edit `Synaptix_Client_Server_Rebuild_AoP_4.15/Server/Synaptix-ZoneServer/` (read-only secondary hint CSVs only).
- **Cross-Platform Law:** Never introduce Win32 API calls, ODBC drivers, or case-insensitive path assumptions.
- **Single-Door Deploy Law & Secrets:** Never write directly into `RFO_AoP_415/Server/` or `RFO_AoP_415/Client/` (stage into `SynaptixGuard/{content,prebuilt,release}/` and deploy exclusively via `SynaptixGuard/deploy.bat`). Never commit `zoneserver.toml`, `.env`, `*.key`, or DB credentials.
- **Do NOT edit other tracks:** Keep writes strictly inside `SynaptixZoneServer/`.
