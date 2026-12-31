---
owner: zoneserver-rebuild
status: verified
last_verified_commit: 94b1308
last_verified_date: 2027-01-01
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
- **Baseline git checkpoint (`c48bccb`, `2026-12-25`):** **`125/125` PASS** (`wall_edits.rs`, `0` legacy publisher hits, `PROTOCOL_VER_NATIVE_CLIENT_415 = 100_644`). Prior commit-`6362527` LTO+strip `synaptix-zoned.exe` = `10,048,000` B (`9.58 MiB`, `aws-lc-rs v1.20.0`); safety audit: `0` `unsafe` workspace-wide, `0` `odbc`/`tiberius`/`winapi`/`native-tls`/`openssl` in `Cargo.lock`.
- **S6-RC (Final) verified, pushed & LIVE (`a41428b`, tag `v0.1.0-s6rc`, `2026-12-26`):**
  - **Live VM production:** `reforged-faith-id-01` (`rfo-zoned`, `/opt/reforged-faith/zone/synaptix-zoned`, Ubuntu `26.04.1`, PG `17.12`, `77` maps / `66` tables / `278` stores+NPCs / `12,880` spawners, `outcome=valid_online`, ports `play.reforgedfaith.id:27780` Gate / `:10005` ModSync / `127.0.0.1:28180/healthz`) is **LIVE on `a41428b` (`v0.1.0-s6rc`)**, deployed cleanly via GitHub Actions `Build & Deploy Production (reforgedfaith.id) #2` (replacing `c48bccb`; prior live tick on `c48bccb` was `188 µs`).
  - **Workspace split:** `bins/zs-bot` moved to `exclude = ["bins/zs-bot"]` (`SynaptixZoneServer/Cargo.toml:16`) with standalone `[workspace]` (`bins/zs-bot/Cargo.toml:5`). Server-only Linux builds need only `SynaptixZoneServer/` + `../SynaptixLicense/` (no `SynaptixClient/`).
  - **Standalone `SynaptixZoneServer`:** `cargo check`, `clippy -D warnings`, **`135/135` PASS** (`synaptix-zoned 7` incl. `rotating_log_file_rotates_to_backup_when_exceeding_cap`, `zs-protocol 38`, `zs-sim 48`, `zs-db 16`, `zs-world 8`, `zs-data 7`, `zs-crypto 4`, `zs-auth-link 3`, `zs-modsync 2`, `zs-net 2`), `--release -p synaptix-zoned` green (`2m 50s`), live `--check-config` PASS (`604 ms`).
  - **Standalone `bins/zs-bot`:** **`5/5` PASS** (`s1_e2e`..`s5_e2e`, `0.17s`). Combined total: **`140/140` PASS**. `SynaptixClient/gdext`: **`37/37` PASS** (untracked in `SynaptixClient/`).
  - **Ops & contract:** `50 MiB` `RotatingLogFile` (`<log_file>.1`, `main.rs:157`); `docs/RELEASE_NOTES_S6_RC.md`; `docs/contract/protocol.json` **`1.5.0`** (`milestone: "S6-RC"`); `STATUS_MATRIX.md` `91 DONE / 159 PARTIAL / 30 MISSING (deferred OQ-10) / 29 WONT_IMPLEMENT = 309`; `OQ-02` keeps `100644` during dual-client rollout; `0` `unsafe`, `0` prod `.unwrap()`, `0` legacy publisher hits, `CaseSafeFs` intact.
  - **Deploy & doc alignment:** Root `.github/workflows/deploy-production.yml` is the canonical CI deploy path (systemd **`rfo-zoned`**, OS user **`synaptix`**, binary `/opt/reforged-faith/zone/synaptix-zoned`, healthcheck `127.0.0.1:28180/healthz`). Nested `SynaptixZoneServer/.github/workflows/zoneserver-linux-release.yml` does **not** run in this monorepo (`docs/M10_SECURITY_AND_RELEASE_CHECKLIST.md` aligned to `rfo-zoned` in `d903b45`).
- **Dedicated Mount Slot & PG 17 `world_character_mounts` (`94b1308`, pushed & CI `#34` GREEN `2027-01-01`):**
  - Gates: **`338/338` workspace + `5/5` `zs-bot` = `343/343` PASS**, `zs-bot checklist --section 4 --postgres` **`19 PASS / 0 FAIL / 2 SKIP`** on local PG `17.5` (`world_character_mounts` verified).
  - Deploy: GitHub Actions `Build & Deploy Production (reforgedfaith.id) #34` completed green (`6m 6s`, carrying client commit **`072da5d`** `#33` `4m 12s` and **`fb9aafa`** `%matchless`/`%nomatchless`). Direct VM `/healthz` + `world_character_mounts` journal check pending SSH from owner's VM terminal.
- **`stat_uncap32` Width Audit + Animus/GM/First-Row Fixes (`597461b`, pushed & LIVE on `reforged-faith-id-01` `2026-12-31`):**
  - Gates: **`327/327` workspace + `5/5` `zs-bot` = `332/332` PASS**, `cargo check`, `clippy -D warnings` `0` warnings, `0` legacy publisher hits. Includes `STAT_UNCAP32_WIDTH_AUDIT.md` (`10` messages aligned to `Synaptix.dll` readers, keeping `[22, 2/9/10]` 16-bit), `086e4d7` (Animus/Fast Recall, `area_type -1` skills), `840e383` (GM `%animuslv`/`%recallexp`/`%anipow`), `2c29494` (repeated `.dat` first-row match + add-char/briefing logs), and `9bb76b7` (Godot Wave 1/1b).
  - **Live VM verified (`15:03 UTC`):** `rfo-zoned` `active` (`12,922,600` B, `Dec 31 14:50 UTC`), `/healthz` `status: "ok"` (`loaded_maps: 77`, `loaded_tables: 80`, `453 µs` tick, `valid_online`), `"schema verified"` + `"world state loaded ... characters=3"`, **`0` SQL/startup warnings**.
- **Stage 7/7 Full Native AoP 4.15 Parity (`66c269b`, prior baseline):**
  - **`zs-bot checklist` (`2026-12-30`):** **`PASS 103, FAIL 0, SKIP 9, total 112`** (`58.1 s`; `5,437` sent / `27,173` recv / `0` lost); `[4/112]` start items + starter quests (`Q083000`, `Q082000`, `Q091010`) PASS (`7/9`, `6/9`, `5/9` kinds in bag A/B/C).
  - Gates: **`314/314` workspace + `5/5` `zs-bot` = `319/319` PASS**; **`297/298` client opcodes**, **`620/669` server messages**; **PG `17.5` (`24` tables, Boot `#1/#2`) & PG `17.9` (upgrade from `50b502c`/`6d30417`, round-trip, rollback, drain, parallel cash debit) PASS**.
  - **Live VM verified (`16:00 UTC`):** `rfo-zoned` `active` (`10,267,440` B), `/healthz` `status: "ok"` (`loaded_maps: 77`, `loaded_tables: 80`, `400 µs` tick, `valid_online`), `"schema verified"` + `"world state loaded guilds=0 listings=0 mailboxes=0 characters=1"`, `world_account_trunk.ext_slot_num` (`smallint`) live (`0` SQL warnings). Backup: `synaptix_auth_pre_stage7_20261228_155419Z.dump`.
  - Features: monster AI/skills, guild/personal Automine, transport ships, `+40` extra bank slots, timed items, cash shop discounts/coupons, dynamic tax/exchange, Action Points, Golden Box, rename, PC room, play-time limits, GM stealth.
- **Stages 3–6/6 Native Parity Audit — COMPLETE (`6d30417`, prior commit):**
  - Gates: **`265` workspace + `5` `zs-bot` = `270` PASS**, `check` / `clippy -D warnings` `0` warnings, `--release -p synaptix-zoned` green (`3m 23s`, `12,802,048` B). Local **PostgreSQL `17.5` migration test PASS** (`24` tables, `0` errors/warnings across Boot `#1` & Boot `#2`). Live pre-deploy backup saved on `reforged-faith-id-01` (`/opt/reforged-faith/backups/synaptix_auth_pre_stage3to6_20261227_173436Z.dump`).
  - **Read first:** `docs/audit/NATIVE_PARITY_AUDIT.md` (every rule with its native line), `docs/audit/STATUS_MATRIX.md` (`268/298` client opcodes handled, `549/669` server messages sent), `docs/audit/PLAYTEST_CHECKLIST_E2E.md`.
  - **Contract `2.0.0`:** `docs/contract/PACKETS.md` + `native_packets.json` hold every native opcode with byte offsets; `GODOT_CLIENT_GUIDE.md` lists login order, keepalive and what the `gdext` bridge must change. Generated layouts beat hand-written tables.
  - New `zs-sim` modules: `attack`, `battle`, `clock`, `crafting`, `dungeon`, `effect_param`, `effects`, `growth`, `guild_room`, `informs`, `mastery`, `minor_requests`, `nuclear`, `persist`, `player_attack`, `potion`, `pvp`, `race_vote`, `ranking`, `recall`, `return_gate`, `sf_rules`, `target`, `throwing`; tables in `zs-data/src/{craft,dungeon,holy,quest}_tables.rs`, `native_rows.rs`, `trader_groups.rs`.
  - Rules that surprise: levels stop at `50` until a level quest; monsters drop no Dalant; `wForceSerial` is an item serial; auction items stay locked in the bag; staff (`dgr > 0`) cannot sell in the auction, found guilds or hurt holy stones while `release_service_mode = true`; `[11, 13]` is a speed, EXP is `[11, 4]`.
  - Kept on purpose: `MAX_OVERLAP_STACK = 200` (native `99`), unknown packets are logged and do not disconnect.
- **Stage 2/6 Native Parity Audit (`50b502c`, pushed to `origin/main` — auto-deploys via `deploy-production.yml`):**
  - `docs/audit/NATIVE_PARITY_AUDIT.md`: **`183` workspace + `5` `zs-bot` = `188` PASS**, `clippy -D warnings`, `--release` green, `0` legacy publisher hits.
  - New `zs-sim` modules: `buddy.rs`, `link_board.rs`, `trunk.rs`.
  - Fixed all 5 live Stage 1 follow-ups: Mailbox `[58, x]` native rewrite; Set Item `setem01` re-query code `0`; Booster `[17, 4]` `15B` native payload (unblocking normal skill buffs); force range effect `26` (`+60` on `>1,600` armor pieces) + `AF002`/`AF00F`; 50-slot LinkBoard `byLinkCode + storage_pos` persistence.
  - Audited & aligned: Bank/Trunk (`6` bank NPCs distance check, HQ withdraw), Trade (`[18, 13]` `7B`), Party HP & lobby leave, Buddy list, Chat (`[2, 11]` native channels + blocked non-GM system broadcast security hole), and Login/Spawn download burst.
  - Cross-track & open items: `docs/contract/{protocol.json,PROTOCOL.md,bridge.md}` updated (`SynaptixClient` must align Mail, Trade, Buddy, Chat `[2, 11]`/`[2, 20]`, Quest packets; `SynaptixData` needs `Quest.dat` + 2 trunk item flags). Queued for Stages 3–6: Mail/AH/Guild DB persistence, native AH & Guild rewrites, `Quest.dat` loader.
- **Stage 1/6 Native Parity Audit (`a80026e`, prior commit):**
  - `docs/audit/NATIVE_PARITY_AUDIT.md`: **`160` workspace + `5` `zs-bot` = `165` PASS** (reported by Dev Claude), `clippy -D warnings`, `--release` green, `0` legacy publisher hits.
  - **Loot (`ItemLooting.dat`):** native `0..=0x7FFF7FFF` (`i32::MAX`) roll, `OperationCount == 0` disabled, `[DROPRATE]` from `MonsterSet.ini`, truncate at `"0"`, monster speed `speed * 15 * seconds` (`5.628` vs `5.623` native items/kill).
  - **Combat:** `m_fActDelay` unit fixed (ms, not sec), non-native `CanYouGoThere` LoS removed from monster attacks, width/prev-pos range check, area forces (groups `4` & `6`), `[5, 6]` native error codes, hit-before-death order, AOI `[17, 3/6/9]` cast informs.
  - **Booster/Set/Store:** `Skill.dat` row `47` (`AF1F1`) → fly mode (`[4, 25]` bit `26`) + `SenseState` on spawn; `[7, 46]` result codes (`0/1/8`) + 7 embellish slots (`Infernal Dragon` has no `SetItemEff.dat` entry; `setwc02` verified); `[12, 15]` emitted at spawn using `e_nTaxDft = 10` (`1..=30%`) and `e_nMgrDft = 1000` (`WorldSystem.ini` defaults unused by native exe), fixing `100%` initial tax / `0` Sell tab preview, plus gold-currency store checks.
- **Gold-Point Wallet Guard, Attack Range & Multi-Bucket Loot Fixes (`c407d50`, prior commit):**
  - `SynaptixZoneServer`: **`148/148` standalone** (`zs-sim 58`, `zs-data 9`) + `zs-bot 5/5` = **`153/153` PASS**, `clippy -D warnings` green, `--release` green (`2m 18s`), `0` legacy publisher hits.
  - `store_and_trunk.rs`: fail-closed `Gold Point` / `money_type >= 2` purchase rejection (`byErrCode = 10`) when point wallet is `0`/unhydrated (`StoreOfferItem::{money_type, point_price}`); `combat.rs`: `ATTACK_RANGE_LATENCY_TOLERANCE = 25.0` + `mon.m_fAttExt` in `validate_monster_target` and `att_mods.range_bonus` in `pc_PlayAttack_Force`; `m6_tables.rs` & `monster.rs`: `find_all_item_looting_by_code` rolls all consecutive `ItemLooting.dat` buckets sharing `m_strCode`.
  - Track 8 surgical fixes: `mon.m_fWidth -> mon.m_fAttExt`, removed duplicate `point_price`, `SimConfig::default(), Vec::new()`, and added `money_type`/`point_price` in `bins/zs-bot/src/main.rs`.
- **Move-Speed / SP-Drain, Item Eff Switch & Set Dedup Fixes (`c7918b7`, prior commit):**
  - `SynaptixZoneServer`: **`147/147` standalone** (`zs-data 9`, `zs-sim 57`) + `zs-bot 5/5` = **`152/152` PASS**, `clippy -D warnings` green, `--release` green (`2m 57s`), `0` legacy publisher hits.
  - `crates/zs-sim/src/combat.rs`: `m_fEquipSpeed` (`@348`/`@620`) is native **SP drain multiplier** (`1.0–1.407`), NOT move speed (removed from `m_fEquipSpeedBonus` to fix walking blink/stutter regression from `d37e9c0`); only `SFCont` `MOVE_SPEED` and item/set `m_nEffCode == 12` feed ground `nAddSpeed` (`0.01` units) while flying (`m_byMoveType == 2`) returns `booster_speed * 100.0`; replaced guessed `1..=31` `apply_item_eff_code` with native `CPlayer::apply_normal_item_std_effect` switch (`.exe.c:59742`); added `count_matched_set_pieces` (consumes each equipped copy at most once for duplicate ring/amulet slots e.g. `setwb01`).
- **Equip/Set/Booster, Mount Prefix, Sell Offsets & `[17, 110]` Refresh (`d37e9c0`, prior commit):**
  - `SynaptixZoneServer`: **`147/147` standalone** (`zs-data 9`, `zs-sim 57`) + `zs-bot 5/5` = **`152/152` PASS**, `clippy -D warnings` green, `--release` green (`3m 15s`), `0` legacy publisher hits.
  - `CloakItem.dat` (`7`, `544B`): fixed `m_bSell @ 444`, `m_bGround @ 452`, `m_bStoragePossible @ 456`, `m_nUpLmt @ 464`, `m_fBoosterSpeed @ 540`; `MountItem.dat` (`iv*`) mapped to table `7` (not Bag `12`).
  - `RingItem.dat` (`8`) & `AmuletItem.dat` (`9`, `468B`): decoded `elem_tol @ 328..343`, `eff_codes`/`eff_units @ 344..375`, `m_bSell @ 376`.
  - `SetItemEff.dat` (`1028B`) loaded + `[7, 45/46]` `SetItemCheckRequest` wired; equip/set/booster bonuses aggregated into `recalc_max_vitals`, `calc_add_speed`, `base_attack_profile`, `base_defense_power` on `[7, 9/11/13]` and `CPlayer::Load`.
  - `[17, 110]` `pc_EffectCancelRequest` logs receipt/`matched_slot` via `tracing::info!` and refreshes max vitals/speed; fixed `E0502` borrow in `combat.rs:353-364` (`refresh_equip_and_set_bonuses`).
- **Store/SFLevel/ContParam/wHPRate/FireCracker Fixes (`1957d68`, pushed to `origin/main`):**
  - `SynaptixZoneServer`: **`145/145` PASS** (`zs-data 8`, `zs-sim 56`), `zs-bot 5/5` = **`150/150` PASS**, `clippy -D warnings` green, `--release` green (`2m 23s`), `0` legacy publisher hits.
  - Fixes: exact native `GetItemStdPrice` (`0x1400143D0`) offsets for all 26 non-equipment item tables (`m4_tables.rs`); native `GetSFLevel` (`sR = 200.0`, `1..=7`) wired into `pc_ForceRequest` / `pc_PlayAttack_Force` / `pc_SkillRequest`; always emit `[17, 2]` `_force_result_one_zocl` and `[17, 5/8]` `_skill_result_one_zocl`; decode `m_ContParamList` (`EFF_RATE`, `EFF_PLUS 0x14 MOVE_SPEED`, `EFF_STATE`) + `calc_add_speed()` in `[4, 4]` & `[4, 21]`; `[13, 27]` `wHPRate` fixed `0..=100` → `0..=10_000` basis points; `[7, 37/38/39]` `UseFireCrackerItemRequest`.
  - **Ping overlay root cause (Track 1 — verified live `0ms–15ms`):** `Hooks::Winsock::Init()` hooks `recv`/`WSARecv` (`t_BridgeBypassDepth`/`MSG_PEEK` guards) to strip 8-byte `0xFFF8` frames into `Mods::Ping::OnPong(DWORD)` with atomic `s_HasPong`.
- **Post-Playtest Serial/Buff/Stack/Ping Fixes (`07c2002`, prior commit):**
  - `SynaptixZoneServer`: **`142/142` PASS** (`zs-protocol 39`, `zs-sim 54`), `zs-bot 5/5` = **`147/147` PASS**, `clippy -D warnings` green, `--release` green (`2m 15s`), `0` legacy publisher hits.
  - Fixes: 0-based native `AppointSerialStorageItem` / `GetNewItemSerial` (`0..=0xFFFE`; fixed `+1` Force buff shift & `post.rs:136` serial `0` check); `RightClickBuff` `[17, 110]` hex `m_strCode` + fuzzy 12-bit/4-bit matcher; unified `MAX_OVERLAP_STACK = 200` (matching `SynaptixGuard` `MaxStackSize.cpp:9`); plaintext `0xFFF8` (`[0x08, 0x00, 0xF8, 0xFF, tick_ms]`) ping echo in `EncryptedZoneCodec::decode` + `drive_client_socket`.
- **Live Playtest 6-Bug Fix + 77-File Audit (`d903b45`, `11` files inside `SynaptixZoneServer/`, LIVE on `reforged-faith-id-01` with `[wire] mode = "stat_uncap32"`):**
  - `SynaptixZoneServer`: **`138/138` PASS** (`zs-sim 51` incl. Bugs `#1`–`#6` regression tests), `zs-bot 5/5` = **`143/143` PASS**, `clippy -D warnings` green, `--release` green (`2m 08s`), `0` legacy publisher hits.
  - Key root causes fixed: `NPCharacter.dat::_npc_fld::m_nRace` @ `132` + `m_sellLimitList` (Bugs `#1`/`#5`), `ForceItem.dat` (`304..368`) → `force.dat` resolution + `SF_CONT_CODE` inversion (Bug `#2` + `[17, 110]` cancel), `%full` `recalc_max_vitals` + `[11, 3]`/`[11, 2]` (Bug `#3` — requires `[wire] mode = "stat_uncap32"` in live `zoneserver.toml` for `Synaptix.dll`), `[13, 26]` store NPC `dwStoreIndex` targeting (Bug `#4`), `pc_ThrowStorageItem` `race_index()` + partial-stack drop (Bug `#6`).
- **S5/S4 key fixes (committed in `a41428b`):** `bsp.rs:1324` (`-32_000.0` sentinel), `CRAG_MINE_BRIDGE_PLUG` (`y = -158.2`), `[18, 22]` `16B`, `[30, 3]` `16B`, `[30, 32]` `14B` (4B fallback), whisper `[2, 5] -> [2, 3]`.
- **S2 prior milestone (committed in `a41428b`):** PG `world_character_sfcont` persistence (`zs-db/src/lib.rs:159`, active buffs re-emitted on `[3, 1]` relogin), `L2` `_MASTERY_PARAM` vitals, `MAX_PLAYER_LEVEL = 66` (`combat.rs:43`), natural combat PT/EXP/Dalant, death/recovery `[7, 26]`, class `[11, 6/24/26]`.
- **S1 baseline (committed in `a41428b`):** live `--export-client-data` (`bins/synaptix-zoned/src/main.rs:365`: `maps=77`, `stores=278`, `monsters=1999`, `npcs=278`, `portals=886`, `8` JSON tables — **dev-only; leaks `server_rates`/`exp_reward`/`att_fc_std`/`view_ext`/`att_ext`**, and unit test `export_data.rs:495` has stale path `Server/RF_Bin` vs `Server/Zoneserver/RF_Bin`).
- **S0 tooling & docs (committed in `a41428b`):** `bins/zs-seed`, `bins/zs-bot`, `zoneserver.dev.toml` (loopback `127.0.0.1` + public-bind mock license fail-fast guard), `scripts/dev-{start,stop}.ps1`, `docs/OPEN_QUESTIONS.md` (`OQ-01..OQ-09`), `docs/contract/portal_sequence.md`.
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
