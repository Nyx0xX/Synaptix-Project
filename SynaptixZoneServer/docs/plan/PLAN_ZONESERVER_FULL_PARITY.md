# SynaptixZoneServer (`synaptix-zoned`) — Plan-First Full-Parity Rebuild Blueprint (Track 8)

**Status:** Phase 1 Complete — **Awaiting Owner Sign-Off Before Phase 2 Implementation**
**Target Workspace:** `D:\Coding Zone\Synaptix_Project\SynaptixZoneServer\` (`24,087` live Rust LOC across `10` crates, `45` unit/async tests, `0` production `.unwrap()` / `.expect()` / `todo!()` / `unsafe`) `[CODE]`
**Reference Binary:** `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`, `23,564` funcs, `16,794` types, `35,620` call edges in `Tools/ZoneServer_RE_MCP/zoneserver_index.sqlite`) `[RE]`
**Target Platforms:** `x86_64-unknown-linux-gnu` (primary VPS) & `x86_64-pc-windows-msvc` (local dev/QA) `[CONTRACT]`

**Evidence Tag Legend:**
- `[CODE]` — Verified directly from live `.rs` / `.toml` / `.py` files on disk
- `[RE]` — Verified directly from `Tools/ZoneServer_RE_MCP/zoneserver_index.sqlite` (VA / RVA / `.c` or `.h` line range)
- `[CONTRACT]` — Verified from `docs/ARCHITECTURE.md`, `docs/PROMPT_ANTIGRAVITY_TRACK8_BUILD.md`, `zoneserver.sample.toml`, or `SynaptixClient/_gemini_ui_datatable_sync_drop/SERVER_CONTRACT_ATMOSPHERE_SYNC.md`
- `[TBD]` — Exact binary constant, wire size, or formula not yet extracted; scheduled for targeted Phase 2 RE lookup prior to coding

---

## 1. Honest Current-State Matrix (M0 through M10+)

All M0–M4 claims were independently verified against live disk files rather than trusted from prior docs:

| Milestone | Scope | Honest Status | Verified Live Evidence (`[CODE]` / `[CONTRACT]`) | Key Remaining Gaps |
| :--- | :--- | :--- | :--- | :--- |
| **Phase 0** | Workspace scaffold, `#![forbid(unsafe_code)]`, `zs-crypto`, `zs-protocol` frame, `SynaptixLicense v1`, config/observability | **DONE** | `Cargo.toml` (`[workspace.lints.rust] unsafe_code = "forbid"`), `crates/zs-crypto/src/lib.rs` (635L, 4 tests), `bins/synaptix-zoned/src/{config,license,main}.rs` (1,094L, 3 tests) `[CODE]` | Linux cross-compile: `synaptix-license-core` pulls `ureq` with `native-tls` (requires `libssl-dev` on Linux unless switched to `rustls`) `[CODE]` |
| **M1** | `CaseSafeFs`, `RF_Bin` `.dat`/`.ini`/`.spt` loaders, `CBsp`/`EBP` v20 collision, `CMapData` sparse sectors, `:29000` `zs-auth-link`, `:10005` `zs-modsync` (`CTR-009`), `:27780` `zs-net` | **DONE** | `crates/zs-data/src/{lib,ini,tables,map_scripts}.rs` (1,763L), `crates/zs-world/src/{lib,bsp,map_oper}.rs` (2,794L, 5 tests), `crates/zs-auth-link/src/{client,wire}.rs` (985L, 3 tests), `crates/zs-net/src/lib.rs` (535L, 2 tests), `crates/zs-modsync/src/lib.rs` (294L, 2 tests) `[CODE]` | Live runtime test against `SynaptixAuthServer` `:29000` + Linux `cargo check --target x86_64-unknown-linux-gnu` verification pending in Antigravity QA `[TBD]` |
| **M2** | Gate `:27780` handover `[1, 1..15]`, character CRUD (`world_characters`), `[3, 1..57]` init downloads, `pc_NewPosStart`, `[3, 30..36]` shape/AOI spawn | **DONE** | `crates/zs-protocol/src/{gate_wire,init_wire,stat_uncap}.rs` (2,343L), `crates/zs-db/src/lib.rs` (1,362L, 4 tests), `crates/zs-sim/src/lobby_and_spawn.rs` (1,522L, 55 dispatch arms) `[CODE]` | `InvenDownload` / `ForceDownload` / `QuestDownload` / `UnitDownload` / `AnimusDownload` currently populate baseline/M4 data; full M5–M7 payload hydration follows those milestones `[CODE]` |
| **M3** | Movement `[4, 1..31]` (`DeCrypt_Move` + `CBsp` `±23.0` / `+16.0` EBP), AOI `CircleReport`, portals `[8, 1..5]`, multi-channel chat & `%*` GM cheats `[2, 1..14]`, CCR crash backdoor removal | **DONE** | `crates/zs-protocol/src/{move_wire,chat_wire}.rs` (1,015L), `crates/zs-sim/src/{movement,chat_and_gm}.rs` (1,522L) `[CODE]` | Cross-map portal integration test across all 77 maps / 40 unique `.bsp` files scheduled in M10 soak `[TBD]` |
| **M4** | Inventory `_STORAGE_LIST`, equip/embellish, potions, Talic upgrades (`dwUptInfo`), 5,064-slot `CItemBox`, NPC stores, Dalant/Gold exchange, Account Trunk `[34, 1..25]`, Cash Shop ACID billing `[57, 3..4]` | **PARTIAL (~85%)** | `crates/zs-protocol/src/item_wire/*` (5 files, 1,588L — 61/61 pub items match `reference_already_on_disk/item_wire.rs`), `crates/zs-data/src/m4_tables.rs` (391L — 15/15 pub items match ref), `crates/zs-sim/src/{inventory,upgrade_and_loot,store_and_trunk}.rs` (3,416L), 55 dispatch arms wired in `lobby_and_spawn.rs` `[CODE]` | **3 concrete gaps:** (1) `crates/zs-db/src/m4_persistence.rs` (203L) is **missing** `pg_load_account_trunk` & `pg_save_account_trunk` (present in `reference_already_on_disk/m4_persistence.rs` 377L); (2) `bins/synaptix-zoned/src/main.rs` has **0** calls wiring `m4_persistence` async DB tasks to `CMainThread`; (3) `reference_already_on_disk/` & `tools/apply_m4_sim_wiring.py` (759L) need post-closure archival/cleanup `[CODE]` |
| **M5** | Combat (`AttackGen`/`Skill`/`Force`/`Siege`/`SelfDestruction`), `SFCont` buffs/debuffs/auras, PT/Mastery/EXP/level-up, death & revival, `StatUncap32` combat scaling | **MISSING** | Only `crates/zs-protocol/src/stat_uncap.rs` (177L) exists `[CODE]` | Full `zs-protocol::combat_wire`, `zs-sim::combat` + `sfcont`, `zs-db::m5_combat` needed |
| **M6** | Monsters (`CMonster`, `CMonsterAI`, `CMonsterAggroMgr`), `_mon_block` / `Map_Data.spt` spawns, Pit Bosses (`CBossSchedule`), loot drops (`ItemLooting.dat` -> `CItemBox`) | **MISSING** | Only `CItemBox` ground loot arena exists in `crates/zs-sim/src/upgrade_and_loot.rs` & `_mon_block_fld` parser in `crates/zs-data/src/map_scripts.rs` `[CODE]` | Full `zs-protocol::monster_wire`, `zs-sim::monster` + `monster_ai` + `spawner` needed |
| **M7** | Cora Animus (`CAnimus`), Bellato MAU (`CUnitFrame`), Guard Towers (`CGuardTower`), Traps (`CTrap`) | **MISSING** | Only `[3, 14..15]` download structs in `crates/zs-protocol/src/init_wire.rs` `[CODE]` | Full `zs-protocol::summon_wire`, `zs-sim::{animus,mau_unit,tower_trap}`, `zs-db::m7_summons` needed |
| **M8** | Chip War (`CHolyStoneSystem`, `CHolyStone`, `CHolyKeeper`), Mining/Ore Cutting, Patriarch Elections & Nuclear Bombs + **`[251, 1..=4, 10]` Atmosphere/Chip War Sync** | **MISSING** | Contract finalized in `SERVER_CONTRACT_ATMOSPHERE_SYNC.md` `[CONTRACT]`; `0` lines in `SynaptixZoneServer` `[CODE]` | Full `zs-protocol::{chipwar_wire,atmosphere_wire}`, `zs-sim::{chipwar,mining,patriarch,atmosphere}`, `zs-db::m8_war` needed |
| **M9** | Party (`CPartyPlayer`), Guild (`CGuild`, `CGuildRoomSystem`), GuildBattle (`GUILD_BATTLE::*`), P2P Trade (`CDTrade`), Unmanned Trader (AH), Post/Mail (`CPostSystem`), Quests (`CQuestMgr`) | **MISSING** | Partial `CPartyPlayer` stub in `crates/zs-sim/src/lib.rs` & party chat hook in `chat_and_gm.rs` `[CODE]` | Full `zs-protocol::{social_wire,economy_social_wire,quest_wire}`, `zs-sim::{party,guild,guild_battle,dtrade,auction,post,quest}`, `zs-db::m9_social_economy` needed |
| **M10** | Hardening, anti-dupe ACID audit, 2,532-bot Crag Mine Chip War soak (`< 5.0 ms` p99), `x86_64-unknown-linux-gnu` release build & Antigravity QA handoff | **MISSING** | `zs-net` SpeedHack `[102, 2..3]` & `zs-modsync` `CTR-009` done `[CODE]` | Load-test harness crate/bin, worst-case soak benchmark, Linux CI/cross-compile gate, `zoneserver.toml` production checklist |

---

## 2. Exact Milestone Roadmap (Phase 2 Execution Sequence)

```text
M4 Closure (1-2 days)
  └─> M5 Combat, Skills, Forces & SFCont
        ├─> M6 Monsters, AI FSM, Aggro, Spawns & Drops
        └─> M7 Animus, Bellato MAU, Guard Towers & Traps
              └─> M8 Chip War, Holy Stone, Patriarch & [251, 1..=4, 10] Atmosphere Sync
                    └─> M9 Party, Guild, GuildBattle, P2P Trade, Unmanned Trader, Post & Quests
                          └─> M10 Security Hardening, 2,532-Bot Soak (< 5.0 ms p99) & Linux Release
```

- **M4 Closure (Gate 0 before M5):** Port missing `pg_load_account_trunk` and `pg_save_account_trunk` from `reference_already_on_disk/m4_persistence.rs` into `crates/zs-db/src/m4_persistence.rs`; wire `ensure_m4_schema` and async `SimToDb`/`DbToSim` M4 persistence channels in `bins/synaptix-zoned/src/main.rs` and `crates/zs-sim/src/lobby_and_spawn.rs`; add unit/integration tests covering inventory, Talic upgrade, NPC store, trunk, and ACID cash debit; retire `reference_already_on_disk/` once diff is 0.
- **M5 (Combat & `SFCont`):** Implement `CAttack` (`AttackGen`, `AttackSkill`, `AttackForce`, `AttackUnit`, `AttackSiege`, `SelfDestruction`), `SFCont` timed buff/debuff/aura engine, PT/Mastery/EXP progression, `StatUncap32` damage/vital clamping, and death/revival (`pc_Revival`).
- **M6 (Monsters, AI, Spawns & Drops):** Pre-allocate `g_Monster[30000]` slab arena, `_mon_block` spawner, `CMonsterAI` FSM + `CMonsterAggroMgr` threat table, Pit Boss `CBossSchedule` announcements/logging, and `ItemLooting.dat` drop dispatch into M4's 5,064-slot `CItemBox`.
- **M7 (Animus, MAU, Guard Towers & Traps):** Implement `CAnimus` recall/AI/EXP/leveling, Bellato `CUnitFrame` purchase/tuning/repair/bullet/delivery/mount/dismount, `CGuardTower` placement/targeting, and `CTrap` stealth/trigger mechanics.
- **M8 (Chip War, Patriarch & `[251, 1..=4, 10]` Atmosphere Sync):** Implement `CHolyStoneSystem` 3x daily schedule, `CHolyStone` (3 race chips), `CHolyKeeper`, mining/ore cutting (`pc_Mine*`, `pc_OreCutting`), `PatriarchElectProcessor` voting/tax, `CNuclearBombMgr`, and byte-exact `[251, 1..=4, 10]` Atmosphere/WorldTime/Weather/ChipWar sync for `SynaptixClient`.
- **M9 (Social, Economy & Quests):** Implement full `CPartyPlayer` (invite/kick/lock/loot/HP-FP-SP sync), `CGuild` + `CGuildRoomSystem` + `GUILD_BATTLE::*`, atomic P2P `CDTrade`, `CUnmannedTraderController` (Auction House), `CPostSystem` (Mail escrow), and `CQuestMgr`.
- **M10 (Hardening, 2,532-Bot Soak & Linux Release):** Run full security/anti-dupe audit, execute 2,532-bot Crag Mine mega-battle soak verifying `< 5.0 ms` p99 tick duration, validate `x86_64-unknown-linux-gnu` + `x86_64-pc-windows-msvc` builds, and deliver Antigravity QA handoff.

---

## 3. Standardized Per-Squad Audit Reports (Squads 1–10)

### Squad 1 — M0–M4 Reality Audit & Persistence

#### 1. Existing Files & LOC
- `crates/zs-crypto/src/lib.rs` (635L, 4 tests) `[CODE]` — **DONE**
- `crates/zs-protocol/src/{lib,frame,gate_wire,init_wire,move_wire,chat_wire,stat_uncap}.rs` (4,022L) + `crates/zs-protocol/src/item_wire/{mod,bank_wire,economy_wire,equip_and_slot,trunk_and_cash_wire}.rs` (1,588L, 12 tests total) `[CODE]` — **DONE (61/61 pub items match `reference_already_on_disk/item_wire.rs` 2,159L)**
- `crates/zs-data/src/{lib,ini,tables,map_scripts,m4_tables}.rs` (2,154L, 5 tests) `[CODE]` — **DONE (15/15 pub items match `reference_already_on_disk/m4_tables.rs` 475L)**
- `crates/zs-db/src/{lib,m4_persistence}.rs` (1,565L, 4 tests) `[CODE]` — **PARTIAL (`m4_persistence.rs` 203L vs ref 377L; missing 2 trunk persistence functions)**
- `crates/zs-sim/src/{lib,lobby_and_spawn,movement,chat_and_gm,inventory,upgrade_and_loot,store_and_trunk}.rs` (8,421L, 5 tests) `[CODE]` — **PARTIAL (55 dispatch arms wired in `lobby_and_spawn.rs`; DB roundtrip hooks missing in `main.rs`)**
- `bins/synaptix-zoned/src/{main,config,license}.rs` (1,094L, 3 tests) `[CODE]` — **PARTIAL (M4 DB persistence not wired into `main.rs` async loop)**
- `tools/apply_m4_sim_wiring.py` (759L) `[CODE]` — Staged patcher script; all target modules already exist in `crates/zs-sim/src/`.

#### 2. RE Symbols Verified
- `GetItemTableCode` (`0x140010D40`), `IsOverLapItem` (`0x1400168F0`), `CPlayer::pc_EquipPart` (`0x140077F80`), `pc_OffPart` (`0x140078AF0`), `pc_EmbellishPart` (`0x140078440`), `pc_UsePotionItem` (`0x140077A30`), `pc_UpgradeItem` (`0x14007BA10`), `pc_DowngradeItem` (`0x14007D100`), `pc_ThrowStorageItem` (`0x14007E500`), `pc_TakeGroundingItem` (`0x14007D7E0`), `CreateItemBox` (`0x14010F840`), `pc_BuyItemStore` (`0x1400AEF40`), `pc_SellItemStore` (`0x1400B0390`), `pc_ExchangeDalantForGold` (`0x1400B0D30`), `pc_ExchangeGoldForDalant` (`0x1400B11D0`), `CashItemRemoteStore::BuyByCash` (`0x14026B410`) `[RE]` `[CONTRACT]`.

#### 3. Opcodes / Wire Delta
- Wired in `crates/zs-sim/src/lobby_and_spawn.rs::ClientLineAnalysis`: `[1, 6..14]`, `[3, 1..54]`, `[4, 1..31]`, `[7, 2..21]`, `[8, 1]`, `[12, 1..11]`, `[13, 6..133]`, `[34, 1..24]`, `[57, 3]` (55 arms) `[CODE]`.
- Wire delta to close M4: Verify `[3, 20]` / `[3, 28]` / `[3, 34]` S2C broadcasts and `[57, 4]` Cash Shop response roundtrips with async DB result callback `[CODE]`.

#### 4. DB Schema Delta
- Live `crates/zs-db/src/m4_persistence.rs` defines DDL for `world_character_items`, `world_account_trunk`, `world_account_trunk_items`, and uses shared `account_billing` + `cash_transactions`, with `pg_load_character_items`, `pg_save_character_items`, `pg_debit_cash_coins_acid` `[CODE]`.
- **Missing in live `crates/zs-db/src/m4_persistence.rs`:** `pg_load_account_trunk` and `pg_save_account_trunk` (exist in `reference_already_on_disk/m4_persistence.rs`) `[CODE]`.
- **Missing in `bins/synaptix-zoned/src/main.rs`:** Startup `ensure_m4_schema()` invocation and `SimToDb`/`DbToSim` message variants for character item load/save, account trunk load/save, and Cash Shop ACID debit `[CODE]`.

#### 5. Cross-Squad Dependencies
- Provides `_STORAGE_LIST`, `CItemBox` (5,064 slots), item serial allocator, and Dalant/Gold/CashCoin APIs consumed by Squad 2 (weapon/armor stats), Squad 3 (monster loot drops), Squad 4 (MAU/Animus keys), Squad 7 (DTrade/AH/Post escrow), and Squad 9 (anti-dupe ACID guarantees).

#### 6. Risks & Open Questions
- Confirm whether `reference_already_on_disk/` and `tools/apply_m4_sim_wiring.py` should be deleted or moved to `docs/archive/` once M4 Closure passes `cargo test --workspace`.

---

### Squad 2 — Combat, Skills, Forces & `SFCont`

#### 1. Existing Files & LOC
- `crates/zs-protocol/src/stat_uncap.rs` (177L) `[CODE]` — defines `WireMode::Vanilla415` vs `WireMode::StatUncap32`.
- `crates/zs-sim/src/lib.rs` — `CPlayer` has base vitals (`hp`, `fp`, `sp`, `level`, `exp`), no combat/SFCont module yet `[CODE]`.
- Target new modules: `crates/zs-protocol/src/combat_wire.rs`, `crates/zs-sim/src/combat.rs`, `crates/zs-sim/src/sfcont.rs`.

#### 2. RE Symbols Verified
- `CPlayer::pc_PlayAttack_Gen` (`0x1400534B0`, `.c:71667-71934`), `pc_PlayAttack_Skill` (`0x140054170`, `.c:71935-72276`), `pc_PlayAttack_Force` (`0x1400551F0`, `.c:72277-72570`), `pc_PlayAttack_Unit` (`0x1400560B0`, `.c:72571-72668`), `pc_PlayAttack_Test` (`0x140056580`, `.c:72669-72782`), `pc_PlayAttack_Siege` (`0x140056A00`, `.c:72783-73047`), `pc_PlayAttack_SelfDestruction` (`0x140057DF0`, `.c:73227-73346`) `[RE]`.
- `CPlayer::pc_ForceRequest` (`0x140067890`, `.c:79677-80045`), `pc_SkillRequest` (`0x140068790`, `.c:80046-80073`), `pc_ClassSkillRequest` (`0x140068870`, `.c:80074-80099`), `pc_ForceInvenChange` (`0x1400B8500`, `.c:117074-117239`), `pc_Revival` (`0x14008AD40`, `.c:95485-95574`), `AlterExp` (`0x1400345C0`, `.c:57071-57336`), `GetFireTol` (`0x140039CC0`, `.c:59291-59328`) `[RE]`.
- `CAttack::AttackGen` (`0x140111720`, `.c:159414-159711`), `CAttack::AttackForce` (`0x140112400`, `.c:159712-159904`) `[RE]`.
- `CCharacter::InsertSFContEffect` (`0x14011A7B0`, `.c:162778-162997`), `RemoveSFContEffect` (`0x14011B350`, `.c:162998-163075`), `RemoveSFContHelpByEffect` (`0x14011B5F0`, `.c:163076-163122`), `UpdateSFCont` (`0x14011B800`, `.c:163149-163228`), `SFContInit` (`0x14011BF20`, `.c:163359-163388`), `CPlayer::SFContInsertMessage` (`0x14002B360`), `SFContDelMessage` (`0x14002B5A0`), `SFContUpdateTimeMessage` (`0x14002B750`), `UpdateAuraSFCont` (`0x140071960`) `[RE]`.
- Structs: `_skill_fld` (`.h:17389-17442`), `_force_fld` (`.h:17443-17488`), `_class_fld` (`.h:19956-19985`), `_attack_gen_request_clzo` (`.h:105322-105331`), `_attack_skill_request_clzo` (`.h:105332-105344`), `_attack_unit_request_clzo` (`.h:105356-105363`), `_force_request_clzo` (`.h:105375-105383`), `_player_revival_request_clzo` (`.h:105071-105075`) `[RE]`.

#### 3. Opcodes / Wire Delta
- Attack & Skill/Force family `[5, *]` (major `5` = attack/combat) and SFCont/Effect family `[6, *]` / `[3, *]` revival `[RE]` (exact minor sub-opcodes and `StatUncap32` widened damage field offsets `[TBD]` — extract from `CNetworkEX::ClientLineAnalysis` switch table in Phase 2 M5 kickoff).
- All damage/HP/FP/SP broadcasts MUST branch cleanly on `WireMode` (`Vanilla415` u16 clamping vs `StatUncap32` u32) `[CONTRACT]`.

#### 4. DB Schema Delta
- New tables: `world_character_sfcont` (active buff/debuff effect code, level, remaining ms, caster serial), `world_character_mastery` (80-slot `_STAT_DB_BASE` PT/Mastery + skill/force cooldown timestamps), `world_character_pvp` (PvP point, contribution, kill/death counters, daily cap) `[CONTRACT]`.

#### 5. Cross-Squad Dependencies
- Reads equipment/weapon/upgrade stats from Squad 1 (`zs-sim::inventory`, `zs-data::m4_tables`).
- Exposes `CombatTarget` trait/enum (`Player(u16)`, `Monster(u16)`, `Animus(u16)`, `Tower(u16)`, `HolyStone(u8)`, `HolyKeeper`) shared with Squads 3, 4, 5.
- Checks friendly-fire / party / guild / race rules via Squad 6.

#### 6. Risks & Open Questions
- **PvP Damage Formula & `StatUncap32` Overflow:** Stock 4.15 uses `i16`/`u16` intermediates; Rust implementation MUST use `i64`/`u64` intermediates with saturating casts to prevent wrap-around exploits at high gear tiers.

---

### Squad 3 — Monsters, AI FSM, Aggro, Spawns & Drops

#### 1. Existing Files & LOC
- `crates/zs-data/src/map_scripts.rs` (474L) `[CODE]` — already parses `_mon_block_fld` / `_mon_block_fld_dummy_info`.
- `crates/zs-sim/src/upgrade_and_loot.rs` (959L) `[CODE]` — provides 5,064-slot `CItemBox` ground loot arena (`CreateItemBox`).
- Target new modules: `crates/zs-protocol/src/monster_wire.rs`, `crates/zs-sim/src/monster.rs`, `crates/zs-sim/src/monster_ai.rs`, `crates/zs-sim/src/spawner.rs`.

#### 2. RE Symbols Verified
- `CMonster::Create` (`0x1400F1960`, `.c:144328-144438`), `Destroy` (`0x1400F2200`, `.c:144479-144534`), `Loop` (`0x1400F7A20`, `.c:147022-147103`), `Attack` (`0x1400FBB30`, `.c:149253-149407`), `IsBossMonster` (`0x140050850`, `.c:69893-69905`), `_BossBirthWriteLog` (`0x1400F3620`), `_BossDieWriteLog_Start` (`0x1400F36E0`), `SendMsg_Create` (`0x1400F8110`), `SendMsg_FixPosition` (`0x1400F8220`), `SendMsg_RealMovePoint` (`0x1400F8350`), `SendMsg_Destroy` (`0x1400F8760`), `SendMsg_Move` (`0x1400F8800`) `[RE]`.
- `CMonsterAggroMgr::SetAggro` (`0x140109BD0`, `.c:155461-155521`), `GetTopAggroCharacter` (`0x140109DD0`), `ResetAggro` (`0x14010A730`), `SendChangeAggroData` (`0x14010A780`), `CMonster::GetAggroShortTime` (`0x14010B010`), `GetAggroResetTime` (`0x14010B040`), `GetBonusInAreaAggro` (`0x14010B0D0`) `[RE]`.
- Structs: `CMonster` (`.h:21324-21366`), `CMonsterAI` (`.h:21301-21310`), `CMonsterAggroMgr` (`.h:21132-21146`), `CMonsterSkillPool` (`.h:21243-21250`), `_mon_block` (`.h:20779-20788`), `_mon_active` (`.h:20745-20757`), `_mon_active_fld` (`.h:21788-21798`), `_monster_sp_fld` (`.h:17357-17373`) `[RE]`.

#### 3. Opcodes / Wire Delta
- S2C Monster lifecycle & movement broadcasts (`SendMsg_Create`, `SendMsg_Destroy`, `SendMsg_FixPosition`, `SendMsg_Move`, `SendMsg_RealMovePoint`, `SendMsg_Emotion`, `SendChangeAggroData`) — exact `[major, minor]` & packed byte sizes `[TBD]` (verify from `0x1400F8110..0x1400F8800` decomp in M6 kickoff).

#### 4. DB Schema Delta
- New table: `world_boss_schedule` (Pit Boss code, map index, last kill timestamp, next respawn timestamp, killer character serial/race for crash-safe boss timers) `[CONTRACT]`.

#### 5. Cross-Squad Dependencies
- Spatial sector registration & `CBsp` floor clamping via `zs-world` (`CMapData` / `CBsp`).
- Combat damage & `SFCont` debuffs via Squad 2; loot box spawning via Squad 1 (`CItemBox`); party EXP/loot sharing via Squad 6; kill-count triggers via Squad 7 (`CQuestMgr`).

#### 6. Risks & Open Questions
- **30,000-Monster Tick Scaling:** Iterating all `30,000` `g_Monster` slots every `50 ms` tick would blow the `< 5.0 ms` budget. **Mitigation:** Active-sector sleep (only tick monsters in sectors within `±2` cells of at least one live player, plus Pit Bosses) + staggered AI slices (`200 ms` AI cadence across 4 buckets).

---

### Squad 4 — Animus, Bellato MAU (`Unit`), Guard Towers & Traps

#### 1. Existing Files & LOC
- `crates/zs-protocol/src/init_wire.rs` (1,046L) `[CODE]` — already defines `_unit_download_result_zocl` (`[3, 14]`, `1 + 63*U B`) and `_animus_download_result_zocl` (`[3, 15]`, `1 + 18*A B`).
- Target new modules: `crates/zs-protocol/src/summon_wire.rs`, `crates/zs-sim/src/{animus,mau_unit,tower_trap}.rs`.

#### 2. RE Symbols Verified
- **Cora Animus:** `CAnimus::Create` (`0x1400DD5F0`), `Destroy` (`0x1400DD910`), `Loop` (`0x1400DD9A0`), `Attack` (`0x1400DADD0`), `AlterExp` (`0x1400DA790`), `SendMsg_Create` (`0x1400DEC70`), `SendMsg_Destroy` (`0x1400DEDA0`), `SendMsg_Move` (`0x1400DEE50`), `SendMsg_FixPosition` (`0x1400DEF60`); `CPlayer::pc_AnimusRecallRequest` (`0x1400946A0`), `pc_AnimusReturnRequest` (`0x140094E10`), `pc_AnimusCommandRequest` (`0x140094EA0`), `pc_AnimusTargetRequest` (`0x140094F20`), `pc_AnimusInvenChange` (`0x1400B8AF0`); `_ANIMUS_DB_BASE` (`.h:19448-19453`) `[RE]`.
- **Bellato MAU (`Unit`):** `CPlayer::pc_UnitFrameBuyRequest` (`0x1400BD6E0`), `pc_UnitSellRequest` (`0x1400BDF00`), `pc_UnitPartTuningRequest` (`0x1400BE500`), `pc_UnitFrameRepairRequest` (`0x1400BF000`), `pc_UnitBulletFillRequest` (`0x1400BF5E0`), `pc_UnitPackFillRequest` (`0x1400BFD00`), `pc_UnitBulletReplaceRequest` (`0x1400C0430`), `pc_UnitDeliveryRequest` (`0x1400C0550`), `pc_UnitReturnRequest` (`0x1400C0C20`), `pc_UnitTakeRequest` (`0x1400C0DC0`), `pc_UnitLeaveRequest` (`0x1400C1110`); `_UNIT_DB_BASE` (`.h:18045-18050`) `[RE]`.
- **Guard Towers & Traps:** `CGuardTower::{Create,Destroy,Attack,Loop,SendMsg_Create,SendMsg_Destroy,SendMsg_FixPosition}` (`0x1400E28A0..0x1400E3D50`), `CPlayer::pc_MakeTowerRequest` (`0x14006A9D0`), `pc_BackTowerRequest` (`0x14006B340`); `CTrap::{Create,Destroy,Attack,Loop,SendMsg_Create}` (`0x1400EEF10..0x1400EFDA0`), `CPlayer::pc_MakeTrapRequest` (`0x14006B4B0`) `[RE]`.

#### 3. Opcodes / Wire Delta
- C2S/S2C Animus (`_animus_recall_request_clzo` `.h:104605`, `_animus_return_request_clzo` `.h:104613`, `_animus_command_request_clzo` `.h:104618`, `_animus_inven_change_request_clzo` `.h:104190`), MAU (`_unit_return/take/leave/bullet_replace_request_clzo` `.h:104159-104182`), Tower & Trap requests `[RE]` — exact `[major, minor]` dispatch numbers `[TBD]` (verify from `ClientLineAnalysis` in M7 kickoff).

#### 4. DB Schema Delta
- New tables: `world_character_units` (4 MAU key slots: frame code, 6 part codes, spare bullets, gauge/HP, destroyed flag) and `world_character_animus` (Animus item serial binding, EXP, HP, FP) `[CONTRACT]`. Towers & Traps are ephemeral world objects (despawn on timeout/disconnect/server restart).

#### 5. Cross-Squad Dependencies
- Key item binding & Dalant deductions via Squad 1 (`_STORAGE_LIST`); damage/heal (`Inanna`) via Squad 2 (`CAttack`); monster aggro via Squad 3; sector AOI visibility via `zs-world`.

#### 6. Risks & Open Questions
- **MAU Destruction & Key Recovery:** Confirm whether destroyed MAU keys follow stock AoP 4.15 permanent destruction or custom Synaptix repair-at-NPC rule.

---

### Squad 5 — Chip War, Holy Stone, Patriarch & `[251, 1..=4, 10]` Atmosphere Sync

#### 1. Existing Files & LOC
- `SynaptixClient/_gemini_ui_datatable_sync_drop/SERVER_CONTRACT_ATMOSPHERE_SYNC.md` (87L) `[CONTRACT]` — finalized v1 binary contract.
- `SynaptixZoneServer` live code: `0` lines for Chip War / Patriarch / Atmosphere `[CODE]`.
- Target new modules: `crates/zs-protocol/src/{atmosphere_wire,chipwar_wire}.rs`, `crates/zs-sim/src/{atmosphere,chipwar,mining,patriarch}.rs`.

#### 2. RE Symbols Verified
- **Holy Stone / Chip War:** `CHolyStoneSystem::{InitHolySystem,AlterSchedule,OnLoop,SetTermTimeDefault,SetScene,GetSceneCode,IsControlScene}` (`0x1401F30D0..0x1401F4D10`), scene handlers `On_HS_SCENE_INIT` (`0x1401F4540`), `On_HS_SCENE_BATTLE_TIME` (`0x1401F4590`), `On_HS_SCENE_BATTLE_END_WAIT_TIME` (`0x1401F4850`), `On_HS_SCENE_KEEPER_ATTACKABLE_TIME` (`0x1401F49B0`), `On_HS_SCENE_KEEPER_DEATTACKABLE_TIME` (`0x1401F4A80`), `On_HS_SCENE_KEEPER_DIE_TIME` (`0x1401F4B90`), `On_HS_SCENE_KEEPER_CHAOS_TIME` (`0x1401F4BE0`); `CHolyStone::{Init,Create,Destroy}` (`0x1400E8AF0..0x1400E8DF0`); `CHolyKeeper::{Init,Create,Destroy,Loop}` (`0x1400E5630..0x1400E72C0`) `[RE]`.
- **Mining & Ore:** `CPlayer::pc_MineStart` (`0x140095870`), `pc_MineCancle` (`0x140095E60`), `pc_MineComplete` (`0x140095ED0`), `pc_OreCutting` (`0x140096640`), `pc_OreIntoBag` (`0x140096E40`); `COreCuttingTable` (`.h:17304`), `_OreCutting_fld` (`.h:42532`), `_OreItem_fld` (`.h:81557`) `[RE]`.
- **Patriarch & Nukes:** `PatriarchElectProcessor::{Initialize,InitProcess,Loop,ForceChangeProcessor,TimeCheck,Doit,LoadDatabae,Insert_Elect,LoadElectState,Update_Elect}` (`0x140230A00..0x140232380`, preserving CCR typo `LoadDatabae`); `CNuclearBombMgr::{MissileInit,Request_SelectDropPosition,CreateMissile,Loop}` (`0x1400EB800..0x1400EC960`); `CNuclearBomb::{Init,Create,Loop,SendMsg_*}` (`0x1400ECD80..0x1400EE9A0`); `CPlayer::pc_NuclearAfterEffect` (`0x14008B010`) `[RE]`.

#### 3. Opcodes / Wire Delta
- **NEW `SynaptixClient` Atmosphere & Chip War Sync Contract (`msg_type = 251`, `ATMOSPHERE_CONTRACT_VERSION = 1`, LE + IEEE-754 `f32`) `[CONTRACT]`:**
  - `[251, 1]` S2C `WorldTimeSync` (Fixed `18 B`): `[version:u8=1][flags:u8 (0x01=slew,0x02=has_ms)][day_fraction:f32 (0..=1)][day_length_sec:f32 (60..=864000, def 6000)][server_unix_ms:u64]`
  - `[251, 2]` S2C `WeatherStateSync` (Var `>= 16 B`): `[version:u8=1][flags:u8 (0x01=has_seed)][intensity:f32][transition_sec:f32][seed:u32][state_id_len:u8<=32][state_id:utf8][map_id_len:u8<=64][map_id:utf8]`
  - `[251, 3]` S2C `ChipWarPhaseSync` (Var `>= 9 B`): `[version:u8=1][phase:u8 (0=none,1=omen,2=war,3=climax,4=aftermath)][winner_faction:i8 (-1=none,0=Bellato,1=Cora,2=Accretia)][flags:u8=0][progress:f32 (0..=1)][map_id_len:u8<=64][map_id:utf8]`
  - `[251, 4]` S2C `AtmosphereSnapshot` (Var `>= 3 B`): `[version:u8=1][presence_mask:u16 LE]` + ascending bit payloads (`0x0001` unix_ms, `0x0002` day_fraction+day_length_s, `0x0004` map_id, `0x0008` weather+intensity+transition_s, `0x0010` seed, `0x0020` war_phase+war_progress+war_winner)
  - `[251, 10]` C2S `AtmosphereSyncRequest` (Var `>= 2 B`): `[version:u8=1][map_id_len:u8][map_id:utf8]`
- **Scene-to-Phase Mapping (`CHolyStoneSystem` -> `[251, 3]`):** `HS_SCENE_INIT` -> `0 (none)` (or `1 (omen)` within 15 min pre-war window), `HS_SCENE_BATTLE_TIME` -> `2 (war)` (transitions to `3 (climax)` when any chip HP `< 25%` or last 15 min), `HS_SCENE_BATTLE_END_WAIT_TIME` / `KEEPER_*` -> `4 (aftermath)` with `winner_faction` set. Broadcast `[251, 4]` on `pc_NewPosStart`, map warp (`OutOfMap`), and `[251, 10]` pull; broadcast `[251, 3]` on phase transitions `[CONTRACT]`.
- Native Chip War / Mining / Patriarch / Nuclear opcodes: `[TBD]` exact minor sub-opcodes to extract from `ClientLineAnalysis` in M8 kickoff.

#### 4. DB Schema Delta
- New tables: `world_holy_stone_state` (current winner race, chip breaker serial, mining rights expiry, war serial/schedule), `world_patriarch_elections` (term serial, phase, candidate registrations, voter deduplication, race tax rates & treasury) `[CONTRACT]`.

#### 5. Cross-Squad Dependencies
- `CHolyStone` & `CHolyKeeper` implement Squad 2 `CombatTarget`; `[251, 4]` hooks into `lobby_and_spawn.rs::pc_NewPosStart` & `movement.rs::OutOfMap`; race tax feeds Squad 1 `CItemStore` and Squad 7 `CUnmannedTraderController`.

#### 6. Risks & Open Questions
- **Legacy Client Compatibility for `[251, *]`:** Native `RF_Online_415.bin` without `SynaptixGuard` ignores or disconnects on unknown `msg_type = 251` — **Gate `[251, 1..=4]` emission to `WireMode::StatUncap32` or clients that have sent `[251, 10]` / `SynaptixClient` handshake** unless owner confirms `RF_Online_415.bin` safely ignores `251`.

---

### Squad 6 — Party, Raid, Guild, GuildBattle & Alliance

#### 1. Existing Files & LOC
- `crates/zs-protocol/src/chat_wire.rs` (319L), `crates/zs-sim/src/chat_and_gm.rs` (848L), `crates/zs-sim/src/lib.rs` (contains basic `CPartyPlayer` struct) `[CODE]`.
- Target new modules: `crates/zs-protocol/src/social_wire.rs`, `crates/zs-sim/src/{party,guild,guild_battle}.rs`.

#### 2. RE Symbols Verified
- **Party:** `CPartyPlayer::{Init,PartyListInit,IsPartyMode,IsPartyBoss,IsPartyLock,GetPopPartyMember,IsPartyMember,FoundParty,DisjointParty,InsertPartyMember,RemovePartyMember,IsJoinPartyLevel}` (`0x14001C850..0x14001DAC0`); `_party_join_invitation_clzo`..`_party_lock_request_clzo` (`.h:104808-104859`) `[RE]`.
- **Guild & GuildRoom:** `CPlayer::pc_GuildEstablishRequest` (`0x140072690`), `pc_GuildDownLoadRequest` (`0x140073250`), `pc_GuildJoinApplyRequest` (`0x1400732D0`), `pc_GuildJoinAcceptRequest` (`0x1400735D0`), `pc_GuildSelfLeaveRequest` (`0x140073930`), `pc_GuildOfferSuggestRequest` (`0x140073BA0`), `pc_GuildVoteRequest` (`0x140073E20`), `pc_GuildPushMoneyRequest` (`0x140074030`), `pc_GuildRoomRentRequest` (`0x140076480`), `pc_GuildRoomEnterRequest` (`0x140076A10`), `pc_GuildRoomOutRequest` (`0x140076F90`), `pc_GuildListRequest` (`0x140077280`), `pc_GuildSetHonorRequest` (`0x140077340`) `[RE]`.
- **GuildBattle:** `GUILD_BATTLE::CGuildBattleState::Loop` (`0x140052850`), `CNormalGuildBattleState::Loop` (`0x140052C60`), `CNormalGuildBattleStateInBattle::Loop` (`0x1400530B0`); `_guild_battle_current_battle_info_request_clzo` (`.h:105167`), `_guild_battle_take_gravity_stone_request_clzo` (`.h:105173`) `[RE]`.

#### 3. Opcodes / Wire Delta
- Party (`[15, *]` / `[TBD]` exact minors), Guild (`[22, *]` / `[TBD]`), GuildBattle (`[35, *]` / `[TBD]`) — extract exact wire opcodes and packed sizes from `ClientLineAnalysis` in M9 kickoff.

#### 4. DB Schema Delta
- New tables: `world_guilds` (serial, name, race, grade, emblem, master serial, dalant/gold treasury, greeting/notice), `world_guild_members` (guild serial, char serial, committee/grade), `world_guild_money_io` (audit ledger), `world_guild_battles` (schedule, scores, rank), `world_character_buddies` `[CONTRACT]`.

#### 5. Cross-Squad Dependencies
- Party EXP/loot distribution hooks into Squad 3; party/guild chat hooks into `zs-sim::chat_and_gm.rs`; guild bank ACID transfers use Squad 1 currency helpers; GuildBattle PvP rules hook into Squad 2.

#### 6. Risks & Open Questions
- **Guild Money Dupe / Race Conditions:** Guild bank deposit/withdraw MUST execute under serializable PostgreSQL row locks (`SELECT ... FOR UPDATE`) and mutate in-memory player Dalant/Gold only after commit or via deterministic single-threaded reservation.

---

### Squad 7 — Unmanned Trader (AH), P2P Trade, Post/Mail & Quests

#### 1. Existing Files & LOC
- `crates/zs-sim/src/store_and_trunk.rs` (1,477L) `[CODE]` — covers NPC store, Trunk, and Cash Shop only; P2P Trade, AH, Post, and Quests are `0` LOC.
- `crates/zs-protocol/src/init_wire.rs` `[CODE]` — already has `[3, 12]` `_quest_download_result_zocl` and `[3, 57]` `_quest_history_download_result_zocl`.
- Target new modules: `crates/zs-protocol/src/{trade_post_wire,quest_wire}.rs`, `crates/zs-sim/src/{dtrade,auction,post,quest}.rs`.

#### 2. RE Symbols Verified
- **P2P Trade:** `CPlayer::pc_DTradeAskRequest` (`0x1400B1850`), `pc_DTradeAnswerRequest` (`0x1400B1AE0`), `pc_DTradeCancleRequest` (`0x1400B1F20`), `pc_DTradeLockRequest` (`0x1400B2020`), `pc_DTradeAddRequest` (`0x1400B2140`), `pc_DTradeDelRequest` (`0x1400B24E0`), `pc_DTradeBetRequest` (`0x1400B2730`), `pc_DTradeOKRequest` (`0x1400B28D0`) `[RE]`.
- **Unmanned Trader (AH):** `CUnmannedTraderController::{Load,CompleteCreate,GetMaxRegistCnt,Regist,ModifyPrice,CancelRegist,Buy,Search,ReRegist,UpdateLazyClean,CompleteRegistItem,CompleteBuy,CompleteCancelRegist}` (`0x14004CC40..0x1401950F0`) `[RE]`.
- **Post / Mail:** `CPlayer::pc_PostListRequest` (`0x14008E260`), `pc_PostContentRequest` (`0x14008E330`), `pc_PostItemGoldRequest` (`0x14008E520`), `pc_PostDeleteRequest` (`0x14008E900`), `pc_PostReturnConfirmRequest` (`0x14008EA30`) `[RE]`.
- **Quests:** `CQuestMgr::{CQuestMgr,InitMgr,Loop,GetCountQuestType,GetLastHappenEvent}` (`0x140094160`, `0x1401FD100..0x1401FD5B0`), `CPlayer::pc_QuestGiveupRequest` (`0x140091B10`) `[RE]`.

#### 3. Opcodes / Wire Delta
- DTrade, Unmanned Trader, Post/Mail, and Quest trigger/complete/reward opcodes — exact `[major, minor]` and struct sizes `[TBD]` (verify from `ClientLineAnalysis` in M9 kickoff).

#### 4. DB Schema Delta
- New tables: `world_unmanned_trader` (listing serial, seller serial, race, item snapshot + unique item serial, price, tax, expiry, status `ACTIVE`/`SOLD`/`EXPIRED`/`CANCELLED`), `world_post_storage` (post serial, sender/receiver serials, title, body, attached item + currency escrow, read/returned flags, expiry), `world_character_quests` (active slots + completed history bitset) `[CONTRACT]`.

#### 5. Cross-Squad Dependencies
- Atomic item locking/transfer with Squad 1 (`_STORAGE_LIST`); monster-kill quest triggers from Squad 3; race tax rate from Squad 5; anti-dupe transaction invariants audited by Squad 9.

#### 6. Risks & Open Questions
- **Classic RF Online Dupe Vectors (DTrade + Disconnect / AH Buy-Cancel Race):**
  - P2P `pc_DTradeOKRequest` executes **atomically inside a single `CMainThread::OnRun` tick** (both players' inventories validated for free slots + exact serials + non-overflowing currency before mutating either, followed by immediate paired DB checkpoint).
  - AH `Buy` vs `CancelRegist` vs `UpdateLazyClean` uses PostgreSQL `UPDATE world_unmanned_trader SET status='SOLD' WHERE id=$1 AND status='ACTIVE' RETURNING ...` so at most one claimant can ever succeed.

---

### Squad 8 — World/Map/Collision & Worst-Case `< 5.0 ms` p99 Tick Budget / Bot Soak

#### 1. Existing Files & LOC
- `crates/zs-world/src/{lib,bsp,map_oper}.rs` (2,794L, 5 tests) `[CODE]` — sparse `100.0` RF-unit `HashMap<u32, Vec<u16>>` sectors, `Arc<CBsp>` sharing (40 unique `.bsp` across 77 maps), `[u64; 40]` AOI bitsets, `±23.0` ground snap, `+16.0` EBP 3D quads.
- `crates/zs-sim/src/movement.rs` (674L) `[CODE]` — `NextPoint`, `RealMovPosRequest`, `Stop`, `MovePortalRequest`, `OutOfMap`.
- `zoneserver.sample.toml:18` `[CONTRACT]` — fixed tick interval `50 ms` (20 Hz).

#### 2. RE Symbols Verified
- `CMapData::{Init,OpenMap,OnLoop,UpdateSecterList,GetRandPosInDummy}` (`0x140124B60..0x1401295C0`), `CMapOperation::{Init,LoadMaps,OnLoop,GetStartMap,GetPosStartMap}` (`0x140136B30..0x1401383C0`), `CBsp::{LoadBsp,LoadExtBsp,GetNextYposForServer,CanYouGoThere,GetPathCrossPoint}` (`0x140425D70..0x1404519D0`) `[RE]`.

#### 3. Opcodes / Wire Delta
- Movement `[4, 1..31]` & Portal `[8, 1..5]` already wired `[CODE]`.
- Add `[251, 4]` `AtmosphereSnapshot` emission hook inside `movement.rs::OutOfMap` upon cross-map warp `[CONTRACT]`.

#### 4. DB Schema Delta
- `world_characters` already stores `map_idx`, `pos_x/y/z`, `bind_map`, `bind_dummy` (`crates/zs-db/src/lib.rs`) `[CODE]` — no new spatial table required.

#### 5. Cross-Squad Dependencies — `< 5.0 ms` p99 Tick Budget & Worst-Case Chip War Soak Spec
**Per-Subsystem Tick Budget (`CMainThread::OnRun` @ `20 Hz` / `50 ms` period, `2,532` concurrent players, target p99 `< 5.00 ms`):**

| Subsystem | Tick Budget (p99) | Complexity & Optimization Invariant |
| :--- | ---: | :--- |
| 1. `NetToSim` + `AuthToSim` + `DbToSim` Channel Drain | `0.50 ms` | Bounded `flume` drain, `<= 20` pkts/socket/tick (`max_packets_per_tick = 20`) |
| 2. Movement, `CBsp` Ground/EBP Raycasts & Sector Grid | `0.90 ms` | Active-moving players only; `Arc<CBsp>` read-only leaf cache; `O(1)` sparse sector swap |
| 3. Monster AI FSM & Spawners (Squad 3) | `0.85 ms` | Active-sector sleep (`±2` cells around live players) + 4-bucket staggered AI (`200 ms` cadence) |
| 4. Combat, AoE, `SFCont` & Regen (Squad 2) | `0.90 ms` | Intrusive/dense active-`SFCont` list (skip players with 0 buffs); spatial sector AoE lookup |
| 5. Animus, MAU, Guard Towers & Traps (Squad 4) | `0.35 ms` | Active-only slab iteration (`<= 2,532` Animus/MAUs, bounded tower/trap lists) |
| 6. Chip War, Patriarch, Atmosphere & Economy Timers (Squads 5–7) | `0.15 ms` | `1 Hz` / event-driven state checks; zero per-tick DB blocking |
| 7. `CircleReport` AOI Fan-Out & `SimToNet` Egress | `1.00 ms` | **Encrypt-once `VCAES` + `Bytes::clone`**; movement coalescing; soft AOI cap in congested sectors |
| 8. Headroom / Allocator / Metrics Jitter Margin | `0.35 ms` | Pre-allocated scratch buffers (zero heap allocs in hot tick loop) |
| **Total Tick Budget** | **`5.00 ms`** | **10x headroom inside `50 ms` tick period** |

**Worst-Case Crag Mine Chip War Mega-Battle Soak Scenario (M10 Gate):**
- **Topology:** `2,532` headless Rust bots (`tools/zs-soak-bot` or `bins/zs-soak`): `750` bots concentrated inside **4 adjacent sectors** around Crag Mine Center/Control Chips (3 races fighting simultaneously with skills/AoE + `30` Guard Towers + `50` Animus + `40` MAUs + `60` monsters), plus `1,782` bots distributed across HQ/Sette/Ether/Elan performing movement, grinding, store buys, and chat.
- **Anti-`O(N^2)` Mitigation Required:** In sectors with `> 120` players, coalesce peer movement updates to `200 ms` cadence, prioritize combat/HP packets over cosmetic movement, and guarantee encrypt-once `VCAES` framing in `zs-net` so 750 recipients perform `1` AES-192-CBC pass instead of `750`.
- **Pass Criteria:** 30-minute sustained soak with p99 `OnRun` tick `< 5.0 ms`, p99.9 `< 10.0 ms`, `0` panics, `0` unbounded channel growth, RSS `< 1.5 GiB`.

#### 6. Risks & Open Questions
- Confirm whether `CircleReport` soft AOI culling (e.g., max `120–150` closest peers rendered per player in ultra-dense Chip War sectors) is acceptable if raw 750-player full-mesh fan-out exceeds `1.0 ms` egress budget.

---

### Squad 9 — Security, Anti-Exploit, Licensing & AuthLink Resilience

#### 1. Existing Files & LOC
- `crates/zs-crypto/src/lib.rs` (635L, 4 tests), `crates/zs-net/src/lib.rs` (535L, 2 tests), `crates/zs-modsync/src/lib.rs` (294L, 2 tests), `crates/zs-auth-link/src/{lib,client,wire}.rs` (985L, 3 tests), `bins/synaptix-zoned/src/license.rs` (254L) `[CODE]`.
- **Static Safety Audit across all 10 crates (`24,087` LOC):** `0` production `.unwrap()`, `0` production `.expect()`, `0` `todo!()`/`unimplemented!()`, `0` `unsafe` blocks (`workspace.lints.rust.unsafe_code = "forbid"`) `[CODE]`.

#### 2. RE Symbols Verified
- `VCAES::Encrypt` (`0x1403D1B50`), `VCAES::Decrypt` (`0x1403D2650`), `CalcCodeKey` (`0x1403CCE20`), `EnCrypt_Move` (`0x140398740`), `DeCrypt_Move` (`0x1403987E0`), `CMainThread::CheckAccountLineState` (`0x14018B010`), `CNetProcess::_CkeckSpeedHackDeley` (`[102, 2..3]`), CCR whisper crash backdoor (`0x140061130`, permanently neutralized) `[RE]` `[CONTRACT]`.

#### 3. Opcodes / Wire Delta
- `zs-auth-link/src/wire.rs` implements `[1, 1..22]`, `[20, 1]`, `[50, 2]`, `[50, 100]` matching `docs/ARCHITECTURE.md` §5.2 `[CODE]`.
- `SynaptixAuthServer/crates/auth-core/src/zone_listener.rs` exists on disk `[CODE]`; exact constant-named opcode parity verification against `zs-auth-link` scheduled as an automated M10 cross-repo contract test (read-only).
- `zs-modsync` (`:10005`) enforces `strict_session_auth = true` (`CTR-009`) `[CODE]`.

#### 4. DB Schema Delta
- Add `UNIQUE` constraint on active `item_serial` across `world_character_items`, `world_account_trunk_items`, `world_unmanned_trader` (`WHERE status = 'ACTIVE'`), and `world_post_storage` (`WHERE claimed_at IS NULL`) — **database-level anti-dupe invariant** so duplicate serials fail closed at PostgreSQL commit time.
- Add `world_security_audit_log` (speedhack kicks, malformed packet disconnects, GM command executions, high-value trade/AH/cash anomalies).

#### 5. Cross-Squad Dependencies
- Enforces checked arithmetic (`checked_add`/`checked_sub`) across Squads 1, 2, 6, 7; enforces `SynaptixLicense v1` `max_users <= min(2532, license.max_users)` in `synaptix-zoned`.

#### 6. Risks & Open Questions
- **CRITICAL Linux Cross-Compile Risk (`[CODE]`):** `../SynaptixLicense/crates/synaptix-license-core/Cargo.toml` enables `ureq = { version = "3", features = ["native-tls", "gzip"] }`. On Linux VPS (`x86_64-unknown-linux-gnu`), `native-tls` links against system OpenSSL (`libssl-dev` + `pkg-config`), whereas `zs-db` uses pure-Rust `rustls`. Document `libssl-dev` as a Linux build prerequisite OR coordinate with `SynaptixLicense` owner to enable `ureq`'s `rustls` feature.

---

### Squad 10 — Integration Sequencing, Cross-Compile & Antigravity QA Gates

#### 1. Existing Files & LOC
- Workspace total: `24,087` LOC, `45` tests (`zs-protocol`: 12, `zs-data`: 5, `zs-sim`: 5, `zs-world`: 5, `zs-crypto`: 4, `zs-db`: 4, `zs-auth-link`: 3, `synaptix-zoned`: 3, `zs-modsync`: 2, `zs-net`: 2) `[CODE]`.
- Cross-platform audit: `0` occurrences of `winapi`, `windows-sys`, `odbc`, or `cfg(windows)` inside `SynaptixZoneServer/` `[CODE]`.
- Note on shell environment: `cargo` was not on the non-interactive PATH in this audit session; Antigravity Track 8 runner (`docs/PROMPT_ANTIGRAVITY_TRACK8_BUILD.md`) owns `cargo check`/`cargo test`/`cargo clippy`/`cargo build --release` execution `[CODE]` `[CONTRACT]`.

#### 2. RE Symbols Verified
- `docs/SYMBOL_CONCORDANCE.md` (74L) logs 44 function/method deviations and 23 nested struct/keyword/global deviations `[CODE]`. Every Phase 2 milestone MUST append any unavoidable Rust naming deviation to `docs/SYMBOL_CONCORDANCE.md` in the same PR/handoff.

#### 3. Opcodes / Wire Delta (Central Registry Ownership)
- To prevent opcode collisions across parallel Phase 2 workers, `crates/zs-protocol/src/lib.rs` owns the top-level `msg_type` table:
  - `1` Gate/Login (M2), `2` Chat/GM (M3), `3` Init/Equip/Shape (M2/M4), `4` Movement (M3), `5` Combat/Attack (M5), `6` SFCont/Buffs (M5), `7` Inventory/Upgrade (M4), `8` Portals (M3), `12`/`13` Store/UI (M4), `15` Party (M9), `22` Guild (M9), `34` Trunk (M4), `35` GuildBattle (M9), `57` CashShop (M4), `101` Keepalive (M1), `102` SpeedHack (M1), **`251` Atmosphere/ChipWar Sync (M8, `[CONTRACT]`)**.

#### 4. DB Schema Delta (Ordered Idempotent PostgreSQL 17 Migrations)
Store versioned idempotent SQL migrations under `crates/zs-db/migrations/`:
1. `0001_m2_world_characters.sql` (existing `world_characters`)
2. `0002_m4_items_trunk_cash.sql` (`world_character_items`, `world_account_trunk`, `world_account_trunk_items`, unique serial index)
3. `0003_m5_combat_sfcont_pvp.sql` (`world_character_sfcont`, `world_character_mastery`, `world_character_pvp`)
4. `0004_m6_boss_schedule.sql` (`world_boss_schedule`)
5. `0005_m7_units_animus.sql` (`world_character_units`, `world_character_animus`)
6. `0006_m8_chipwar_patriarch.sql` (`world_holy_stone_state`, `world_patriarch_elections`)
7. `0007_m9_social_economy_quests.sql` (`world_guilds`, `world_guild_members`, `world_guild_money_io`, `world_guild_battles`, `world_character_buddies`, `world_unmanned_trader`, `world_post_storage`, `world_character_quests`)
8. `0008_m10_security_audit.sql` (`world_security_audit_log` + cross-table anti-dupe constraints)

#### 5. Cross-Squad Dependencies (Phase 2 Zero-Conflict File Ownership Map)
During Phase 2 parallel execution, **no two workers may edit the same file in the same wave**. Shared hub files (`crates/zs-sim/src/lib.rs`, `crates/zs-sim/src/lobby_and_spawn.rs`, `crates/zs-protocol/src/lib.rs`, `crates/zs-db/src/lib.rs`, `bins/synaptix-zoned/src/main.rs`) are updated **only** by the designated Integrator at milestone merge time:

| Milestone Wave | Parallel Track A (Wire + Data) | Parallel Track B (Simulation Core) | Parallel Track C (DB Persistence) | Integrator (Hub Wiring) |
| :--- | :--- | :--- | :--- | :--- |
| **M4 Closure** | — (already done) | `zs-sim/src/{inventory,store_and_trunk,upgrade_and_loot}.rs` tests | `zs-db/src/m4_persistence.rs` (+trunk load/save) | `bins/synaptix-zoned/src/main.rs`, `zs-db/src/lib.rs` |
| **M5** | `zs-protocol/src/combat_wire.rs`, `zs-data/src/m5_tables.rs` | `zs-sim/src/combat.rs`, `zs-sim/src/sfcont.rs` | `zs-db/src/m5_combat.rs`, `0003_*.sql` | `zs-sim/src/{lib,lobby_and_spawn}.rs` |
| **M6** | `zs-protocol/src/monster_wire.rs` | `zs-sim/src/{monster,monster_ai,spawner}.rs` | `zs-db/src/m6_boss.rs`, `0004_*.sql` | `zs-sim/src/lib.rs` (`OnRun` hook) |
| **M7** | `zs-protocol/src/summon_wire.rs` | `zs-sim/src/{animus,mau_unit,tower_trap}.rs` | `zs-db/src/m7_summons.rs`, `0005_*.sql` | `zs-sim/src/{lib,lobby_and_spawn}.rs` |
| **M8** | `zs-protocol/src/{atmosphere_wire,chipwar_wire}.rs` | `zs-sim/src/{atmosphere,chipwar,mining,patriarch}.rs` | `zs-db/src/m8_war.rs`, `0006_*.sql` | `zs-sim/src/{lib,lobby_and_spawn,movement}.rs` |
| **M9** | `zs-protocol/src/{social_wire,trade_post_wire,quest_wire}.rs` | `zs-sim/src/{party,guild,guild_battle,dtrade,auction,post,quest}.rs` | `zs-db/src/m9_social_economy.rs`, `0007_*.sql` | `zs-sim/src/{lib,lobby_and_spawn,chat_and_gm}.rs` |
| **M10** | `bins/zs-soak/` (2,532-bot harness) | Perf/tick profiling + security hardening | `0008_*.sql` + migration replay test | Release & Linux cross-compile QA |

#### 6. Risks & Open Questions
- Confirm PostgreSQL 17 test instance availability for Antigravity to run `sqlx` integration tests on migrations `0001..0008`.

---

## 4. Deterministic Verification Gates per Milestone (Antigravity QA Handoff)

Every milestone MUST pass these PowerShell 5.1 commands before advancing (aligned with `docs/PROMPT_ANTIGRAVITY_TRACK8_BUILD.md`):

```powershell
cargo fmt --all -- --check; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo clippy --workspace --all-targets -- -D warnings; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo test --workspace; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

- **M4 Closure Gate:** Unit tests for `pg_load_account_trunk`/`pg_save_account_trunk`, Talic bitpacking golden vectors, ACID Cash Shop rollback on insufficient balance, zero `unwrap()`/`expect()` in prod.
- **M5 Gate:** Golden wire-byte tests for `[5, *]` in both `Vanilla415` and `StatUncap32` modes; deterministic damage/crit/elemental tolerance & `SFCont` expiry tests.
- **M6 Gate:** `_mon_block` spawn count parity against `Map_Data.spt`, aggro switch & leash reset tests, Pit Boss drop -> `CItemBox` ownership timer test.
- **M7 Gate:** Animus EXP/level-up persistence test, MAU buy/tune/mount/destroy key lifecycle test, Guard Tower auto-target & Trap stealth trigger tests.
- **M8 Gate:** **Byte-for-byte golden tests for `[251, 1..=4, 10]` matching `SERVER_CONTRACT_ATMOSPHERE_SYNC.md`**; 3x daily Chip War FSM transition tests (`0 -> 1 -> 2 -> 3 -> 4`); Patriarch election & vote dedup tests.
- **M9 Gate:** Concurrent DTrade disconnect anti-dupe test; AH concurrent `Buy` vs `CancelRegist` race test (only 1 succeeds); Post escrow expiry return test; Quest trigger-to-reward test.
- **M10 Gate:** 30-min 2,532-bot Crag Mine Chip War soak (`p99 OnRun < 5.0 ms`, `0` panics, RSS `< 1.5 GiB`); Linux `x86_64-unknown-linux-gnu` release build + Windows `x86_64-pc-windows-msvc` release build PASS; zero Win32/ODBC imports.

---

## 5. Top Risks & Decisions Requiring Owner Confirmation Before Phase 2

1. **Legacy Client `[251, *]` Atmosphere Gating:** Should `[251, 1..=4]` packets be sent **only** to `SynaptixClient` / `WireMode::StatUncap32` (or after client sends `[251, 10]`), to guarantee stock `RF_Online_415.bin` never disconnects on unknown `msg_type = 251`? *(Recommended: Yes — gate on `WireMode::StatUncap32` or opt-in `[251, 10]`.)*
2. **Ultra-Dense Chip War AOI Culling (`> 120` players/sector):** To guarantee `< 5.0 ms` p99 tick during a 750-player Crag Mine mega-battle, do you approve soft AOI throttling/culling (closest `120–150` peers for movement updates while keeping combat/HP prioritized)?
3. **Linux VPS `synaptix-license-core` TLS Dependency:** `../SynaptixLicense/crates/synaptix-license-core/Cargo.toml` uses `ureq` with `native-tls` (requires `libssl-dev` on Linux). Do you want us to keep `libssl-dev` as a Linux build prerequisite, or flag a follow-up in `SynaptixLicense` to switch `ureq` to `rustls` for zero-OpenSSL static Linux builds?
4. **M4 Staged Cleanup:** After M4 Closure passes `cargo test --workspace`, should we delete `reference_already_on_disk/` and `tools/apply_m4_sim_wiring.py` or archive them?
5. **MAU Destruction Policy (M7):** Stock AoP 4.15 permanent MAU key destruction on 0 HP, or Synaptix custom NPC repair?
