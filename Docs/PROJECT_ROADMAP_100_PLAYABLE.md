# Reforged Faith Online (Synaptix Project) — Master Roadmap & 100% Playable Checklist

> **Canonical Project Roadmap (All Tracks 1–8 + `SynaptixData` + `.Aether` + Client Security)**  
> **Snapshot Date:** `2027-01-02` (21:00 WIB) | **Verified Git `HEAD`:** `fd85332` (`main`) | **Steward:** Synaptix Master  
> **Decision Brain:** `.agents/skills/synaptix/governance/decision-model.md`, `decision-authority.md`, `state/decisions.md` (`D-001`..`D-018`, `T-001`..`T-003`)

---

## 1. Evidence Tags (Zero Overclaiming)

Every status in this roadmap uses one strict certainty tag per `.agents/skills/synaptix/governance/decision-model.md`:

| Tag | Meaning |
|---|---|
| **`LIVE`** | Running on production (`reforged-faith-id-01` / `reforgedfaith.id`) or verified by the owner in a live test |
| **`TESTED`** | Verified via automated tests, local PG 17 / fake server, or offline benchmark — **not** yet proven live |
| **`CONFIRMED`** | Observed directly in today's code, binaries, or data files on disk |
| **`PARTIAL`** | Implemented for a subset of the scope; explicit remaining items listed |
| **`PENDING`** | Planned / queued; implementation or rollout not yet started |
| **`ON HOLD`** | Paused by explicit owner decision (`D-003`, `D-010`, `D-018`); do **not** reopen until the owner does |

---

## 2. Executive Completion Summary (Honest Weighted + Critical Path)

We track **two separate milestones** so production-ready backend/infra never masks remaining NextGen client work:

| Milestone | Scope | Weighted Overall % | Critical-Path Gate % | Bottleneck Track |
|---|---|---:|---:|---|
| **Milestone A — Closed Beta (First Playable Player Test)** | Clean-PC `ReforgedFaithOnline.exe` (Godot 4.8) via Launcher → Live Server core loop (`D3`: login, char CRUD, walk, portals, combat, loot, bag/equip, EXP, death/revive, chat, party, visible player armor, 1h 3-account soak) | **~93%** | **85%** | **Track 7 (`SynaptixClient`)** |
| **Milestone B — 100% Full Public Launch** | Full AoP 4.15 MMORPG feature parity in Godot client (Quests, Shop, Bank, Mail, Guild, Trade, AH, Craft, MAU, Animus, Dungeons, Chip War 500-player crowd), map remasters, Astra VFX, `SynaptixData` runtime cutover, security S1–S6 (if `D-003` reopens), commercial readiness | **~85%** | **72%** | **Track 7 (`SynaptixClient`)** |

> **Classic 32-bit Note (`RF_Online.bin + Synaptix.dll`):** Playing via the Classic 32-bit client + `SynaptixLauncher v0.5.4` against live `rfo-zoned` + `rfo-authd` + `reforgedfaith.id` is already **~93% playable today** (`LIVE` testbed). The remaining road to public launch is predominantly finishing **Track 7 (`SynaptixClient` Godot 4.8)**.

---

## 3. Per-Track Completion Matrix (All Tracks 1–8)

*Weights used for overall rollup: Track 7 (`35%`), Track 8 (`25%`), Track 2 (`15%`), Track 3 (`10%`), Track 4 (`5%`), Track 6 (`5%`), Track 1 (`5%`).*

| Track / Subsystem | Weight | Milestone A % | Milestone B % | Highest Evidence | Verified Anchor | Remaining Key Gaps |
|---|---:|---:|---:|---|---|---|
| **Track 2 — `SynaptixAuthServer` (`rfo-authd`) + `panel.reforgedfaith.id`** | 7.5% | **100%** | **100%** | `LIVE` (`fd85332` pushed, `76/76`) | `fd85332` (`76/76`, `panel` 0 err) | **100% CLOSED:** `panel.reforgedfaith.id` CORS synced in sample/defaults/docs; `require_client_hwid = false` stays `ON HOLD` per `D-018` |
| **Track 2 — `SynaptixLauncher`** | 7.5% | **100%** | **96%** | `LIVE` (`v0.5.4`) / `TESTED` (`fd85332`) | `fd85332` (`156/156` + `8/8`, `203` files OK) | **100% CLOSED (Track 2 scope):** `CTR-010` & Launcher-side `CTR-008` closed, Phase S5 stdin handoff ready; `v0.5.5` release awaits ONLY Track 7 `<kid>:<64-hex>` for `client_manifest_pubkey.hex` (`T-001`) |
| **Track 3 — `SynaptixWebsite` (`reforgedfaith.id`)** | 10% | **100%** | **100%** | `LIVE` (`c0f94d2` pushed, `116/116`) | `c0f94d2` (`116/116`, `UI_LEAK_HITS=0`) | **100% CLOSED:** Grade-4 SSO role-sync fixed, `CTR-005`/`CTR-006` closed, optional `SYXD_WEB_CATALOG_DIR` (`SYXD` v1) loader ready, Midtrans real-IDR `LIVE` on `!nyxserver` |
| **Track 6 — `SynaptixLicense`** | 5% | **100%** | **100%** | `LIVE` (`d51411f` pushed, `0` clippy) | `d51411f` (`28/28` + `4/4` + `11/11`) | **100% CLOSED:** Windows `native-tls` (`x86_64`/`i686`) + Linux `rustls` split verified, Linux HWID verified, Track 7 offline `license_gate.rs` audited ready (Track 7 release builds must set `enforce_strict = true`) |
| **Track 8 — `SynaptixZoneServer` (`rfo-zoned`)** | 25% | **94%** | **84%** | `LIVE` (`597461b`) / CI `#34` green (`94b1308`) | `94b1308` (`343/343`, `103/112` bot) | VM SSH confirmation of `94b1308` `world_character_mounts`; human E2E check of `PLAYTEST_CHECKLIST_E2E.md` (9 visual `SKIP`s, Chip War, Guild/AH/Mail/Trade soak); `[251, 20..23]` attestation if `D-003` reopens; `SynaptixData/dist/server/` cutover |
| **Track 4 — `SynaptixStudio` + `SynaptixData` (ADR-0001)** | 5% | **100%** | **100%** | `TESTED` *(43 entries awaiting owner commit)* | `96/96`, `0` clippy, `553/553` `SYXD` v1 | **100% CLOSED (Track 4 scope):** `CTR-007` & `CTR-013` closed, `553/553` `SYXD` v1 artifacts verified (`0` err/warn); awaiting owner approval to commit & push |
| **Track 7 — `SynaptixClient` (Godot 4.8 + `gdext` + `security/`)** | 35% | **85%** | **72%** | `LIVE` (`1c6f326`) / `TESTED` (10/10 gameplay systems PG 17 PASS, `94/94` proto, `33/33` systems14) | `1c6f326` + uncommitted 10/10 systems + waterfall | **Milestone A:** commit 10/10 systems + waterfall, finish `wave16` & `arrival_fix`, bundle remaining sounds (`B7`), clean-PC release build (`D-002` + `SynaptixLicense v1`), Launcher `v0.5.5` (`T-001`), 1h 3-acct live soak.<br>**Milestone B:** Crafting/Combine, Chip War HUD/Patriarch/Vote + 500-player crowd, Cash Shop (`[57, *]`), Astra VFX (`D-010`), map remasters (`neutralB`+), security S1–S6 (`D-003`), dedicated GPU test |
| **Track 1 — `SynaptixGuard` (Classic 32-bit & Deploy Door)** | 5% | **90%** | **85%** | `LIVE` | `Synaptix.dll` + `deploy.bat` | Commit local `SynaptixGuard/` edits; Stage H + `CTR-014`/`015`/`016`/`018` only if Classic stays active alongside Godot |
| **Track 5 (`03. Rebuild/`) & `.Aether` HolyBooks** | — | `FROZEN` | `FROZEN` | `CONFIRMED` | `D-013`, 4/4 HolyBooks `PASS` | Read-only Tier 1/3 reference only (`D-013`); never edit `.agents/skills/synaptix-client-rebuild/` without owner approval |

---

## 4. Checkpoint-by-Checkpoint 100% Playable Checklist

### Phase 1 — Production Infrastructure, Auth, Website & Licensing (`~95%` — Mostly `LIVE`)
- [x] **`LIVE`** Production GCP VM `reforged-faith-id-01` (Ubuntu `26.04.1`, PG `17.12`, Caddy `v2.11.9`, Cloudflare `Full (strict)` + 22 trusted CIDRs, `TRUST_PROXY=2`). *(Owner: Master / Infra)*
- [x] **`LIVE`** `rfo-authd` (`e23d8b6`): IPv6 HTTP auth, `login.devIpDenied`, `max_windows_per_hwid`, `PATCH /api/v1/launcher-hub/news`, signed `remote.json` + `patches/manifest.json` (`Cache-Control: no-store`). *(Owner: Track 2)*
- [x] **`LIVE`** `https://panel.reforgedfaith.id`: Owner Grade-4 `forward_auth`, zero browser bearer token (`D-016`). *(Owner: Tracks 2 & 3 + Master)*
- [x] **`LIVE`** `https://reforgedfaith.id` (`53b4660`, `ea706d6`): `RF_GAME_DRIVER=synaptix`, Midtrans Snap Production API mounted, News → Launcher Hub auto-sync, Git LFS `.glb` models, `113/113` tests, `UI_LEAK_HITS=0`. *(Owner: Track 3)*
- [x] **`LIVE`** `SynaptixLauncher v0.5.4` (`1de7951`) auto-update verified; Phase S5 stdin JSON handoff + Ed25519 manifest preflight merged on `main` (`cabb83d`, `T-001`). *(Owner: Track 2)*
- [x] **`LIVE`** `SynaptixLicense v1` Ed25519 pure-Rust `rustls` active across AuthServer, ZoneServer, Website, Launcher, Studio, Guard. *(Owner: Track 6)*
- [x] **`LIVE`** Owner verified real-IDR Midtrans Snap checkout on `reforgedfaith.id/store` (`!nyxserver`: `settlement` → Cash Coin credit succeeded normally). *(Owner: Nyx + Track 3)*
- [ ] **`ON HOLD`** Flip `require_client_hwid = true` in live `rfo-authd` once players auto-update past Launcher `v0.5.2` (`D-018`). *(Owner: Track 2 + Nyx)*

### Phase 2 — Authoritative Game Server (`SynaptixZoneServer` / `rfo-zoned`, `~94%` Beta / `~84%` Full)
- [x] **`LIVE`** Stages 1–7 native AoP 4.15 parity (`297/298` client opcodes, `620/669` server messages, `77` maps, `80` tables, sub-ms tick `~400–453 µs`, clean `QuestLvUpEvent.dat`, PG 17 ACID persistence, pre-deploy PG backups). *(Owner: Track 8)*
- [x] **`TESTED`** CI `#34` green for **`94b1308`** (`338/338` workspace + `5/5` `zs-bot`, dedicated mount slot `world_character_mounts`, `fb9aafa` `%matchless`/`%nomatchless`, `zs-bot checklist` `103 PASS / 0 FAIL / 9 SKIP / 112`). *(Owner: Track 8)*
- [ ] **`PENDING`** Direct VM SSH check of `94b1308` `/healthz` + `journalctl -u rfo-zoned` + `\d world_character_mounts` (`0` SQL warnings). *(Owner: Nyx / Master)*
- [ ] **`PENDING`** Complete human live E2E pass on `SynaptixZoneServer/docs/audit/PLAYTEST_CHECKLIST_E2E.md` (the 9 visual `SKIP`s, Chip War, Guild/AH/Mail/Trade multi-account live soak, GM `%matchless`). *(Owner: Nyx + Track 8)*

### Phase 3 — Milestone A Gate: NextGen Godot 4.8 Core Playable Loop (**Closed Beta**, `~78%`)
*Every item below must pass in the **exported release build** (`ReforgedFaithOnline.exe`), against **live `play.reforgedfaith.id`**, on a clean PC with **no `RFO_AoP_415/` folder**.*

- [x] **`LIVE`** Waves 1–4 committed (`7cec25c`, `9bb76b7`, `45a2761`, `072da5d`, `2a7c321`, `353e715`): core login, char CRUD, walk, portals, combat, death, loot, gates, approach-attack (`D-007`), Layout A 16-slot char window (`D-005`), large map `M` & loot `X` (`D-006`), `SynaptixClient/security/` tracked & Linux-verified. *(Owner: Track 7 + Master)*
- [x] **`TESTED`** Drops **#43–#74** installed & committed in **`1c6f326`** (CI green; `57/298` player actions proven: 18 live + 39 local test server PG 17): fast map transitions (`D-008`, `19.7s -> 12.28s`, `-1.14 GB` RAM), character body/equipment roster (`character_builder.gd`, `character_roster.gd`), 56 `en-ph` `SYXD` v1 text tables bundled (`godot/data/text/`), Party 12, Whisper + `/w` guard, Friends & Block switches, Two-player Trade + real server money + `trade_window.gd` (`#74` `20270101_154511`), Skills/Forces/Buffs over server + `may_show_local()` (`#73` `20270101_154101`), Help window (`#69` `20270101_131144`), `zs-bot 5/5`, `19/19` repo tests. *(Owner: Track 7 + Master)*
- [ ] **`PARTIAL`** Turn off last 4 client-only UI actions for players (`wave16`, in `[T7-3]`) and resolve multi-player arrival frame-spike (`arrival_fix`, in `[T7-5]`). *(Owner: `[T7-3]`, `[T7-5]`)*
- [ ] **`PENDING`** **Standalone clean-PC asset independence (`B7`/`B8`/`B9`):** pack only required sounds (`WAVE_2_CONVERTER.md` Step 8) & remaining keymaps/data inside the project so the client never reads `RFO_AoP_415/Client/`; verify `PUBLIC_HOST` in `ui/server_address.gd`. *(Owner: `[T7-2]`, `[T7-5]`, `[T7-3]`)*
- [ ] **`PENDING`** **Release build branding & Launcher `v0.5.5` handoff (`D-001`, `D-002`, `T-001`):** build `ReforgedFaithOnline.exe` hiding Godot Engine (licence notices kept), verify `SynaptixLicense v1` without `--dev-mock-license`, publish Track 7 `<kid>:<64-hex>` to `SynaptixLauncher/src-tauri/client_manifest_pubkey.hex`, and ship `SynaptixLauncher v0.5.5` with zero-disk `--stdin-handoff`. *(Owner: `[T7-5]`, Track 2, Master)*
- [ ] **`PENDING`** **Closed Beta Sign-Off Soak:** 1-hour live playtest with 3 accounts (0 crash / 0 disconnect), 720p/1080p/4K UI readability, AMD laptop target (`60 FPS` on `LOW`, `>= 30 FPS` on `HIGH` with 30 players — without degrading `ULTRA`/`EXTREME` per `D-009`), zero legacy publisher/engine names (`D-011`). *(Owner: Nyx + `[T7-0]..[T7-5]`)*

### Phase 4 — Milestone B Gate: Full MMORPG Feature Parity (`~72%` Client / `~84%` Server)
- [x] **`TESTED`** **10/10 Core Gameplay Systems Complete (local PG 17 E2E PASS, uncommitted):** Economy 3/3 (`store` `[12, x]` `45/45`, `trunk` `[34, 1..=26]` `46/46`, `auction` `[30, x]` `31/31`) + Gameplay 7/7 (`post` `[58, *]`, `guild` `[27, *]`, `quest` `[24, *]`, `mau` `[23, *]`, `animus` `[22, *]`, `mining` `[14, *]`, `tower_trap` `[17, *]`, `scenario_systems14.gd` `33/33` PASS); all 10 windows flipped to `"player"` with zero sample data; `synaptix-protocol` `94/94`, `zs-bot` `5/5`, `tools/test_*.py` `19/19`, `lang.json` `728` keys. *(Owner: Track 7)*
- [ ] **`PENDING`** Final remaining client systems: Crafting/Combine, Upgrade/Talic UI, Cash Shop (`[57, *]`), Chip War HUD / Patriarch / Race Vote & Atmosphere Sync (`[251, 1..10]`), LinkBoard 50-slot persistence, and live GUI visual pass (720p/1080p). *(Owner: Track 7)*
- [ ] **`PENDING`** Race specialties & war systems in Godot client: Bellato MAU, Cora Animus, Accretia Siege/Launcher, Guard Towers, Traps, Mining, Dungeons, Chip War sky & Atmosphere Sync (`[251, 1..10]`). *(Owner: `[T7-4]`, `[T7-5]`, `[T7-1]`)*
- [ ] **`PENDING`** **500-player Chip War crowd performance:** instanced/LOD crowd rendering so large battles stay playable while keeping `ULTRA`/`EXTREME` visual quality sacred (`D-009`). *(Owner: `[T7-5]`)*

### Phase 5 — Visual, Audio & Canonical Data Polish (`Milestone B`)
- [ ] **`ON HOLD`** Converted VFX drops install — gated on Astra's next review and explicit owner yes (`D-010`). *(Owner: `[T7-2]`, Nyx)*
- [ ] **`PENDING`** Parallel 4K map remasters (`neutralB` → `neutralC` → `neutralA` → `Elan` → `Platform01`), each with `COLLISION_DELTA.md` for Track 8 if geometry shifts (`D6`). *(Owner: `[T7-1]`, Track 8)*
- [ ] **`PENDING`** Sound mix review with owner + remaining `WAVE_2_CONVERTER.md` steps (fluid resolver, UV scroll motion, `.EFF` slot table, alpha/sprite fixes). *(Owner: `[T7-2]`, `[T7-5]`, Antigravity Track 7)*
- [ ] **`TESTED`** `SynaptixData/` (ADR-0001 Phase 2.6, `202` tables, `SYXD` v1) ready locally → commit Track 4 + `SynaptixData/`, then cut over Website (`dist/web/`), Client (`dist/client/`), and ZoneServer (`dist/server/`) to single-source canonical data (`T-002`). *(Owner: Track 4 + Tracks 3, 7, 8)*

### Phase 6 — Security Hardening & Public Launch Release Gate (`Milestone B`)
- [ ] **`ON HOLD`** Client anti-RE & runtime shield (`SynaptixClient/security/` Phases S1–S6: `synaptix-shield` watchdog, `/DEBUG:NONE` + path remap, X25519 sealed `synaptix_net.synlog`, encrypted `.pck` custom Godot 4.8 template, `[251, 20..23]` server attestation) — built & tested in isolation; integration waits until owner reopens **`D-003`**. *(Owner: Track 7, Track 8, Nyx)*
- [ ] **`PENDING`** Dedicated-GPU benchmark pass (NVIDIA/AMD discrete GPU at `HIGH`/`ULTRA`/`EXTREME`) + clean-PC fresh-install test from `reforgedfaith.id` download → Launcher auto-patch → play. *(Owner: Nyx + Tracks 2, 3, 7)*
- [ ] **`PENDING`** Production ops hygiene: commit clean Track 1/4 local work, add `panel/dist/` CI deploy job, verify live PG automated daily backup & restore drill, owner legal/IP clearance before public distribution outside internal team. *(Owner: Master + Nyx)*

---

## 5. Canonical Documentation Directory ("Where Is Every Doc?")

| Need | Canonical File (Single Source of Truth) | Owner |
|---|---|---|
| **Master Roadmap & 100% Playable Checklist** | `Docs/PROJECT_ROADMAP_100_PLAYABLE.md` *(this file)* | Synaptix Master |
| **How Any Agent Decides (Project Brain)** | `.agents/skills/synaptix/governance/decision-model.md` | Synaptix Master |
| **Who Decides What (Authority Matrix)** | `.agents/skills/synaptix/governance/decision-authority.md` | Synaptix Master |
| **Owner & Technical Decision Log (`D-001..`, `T-001..`)** | `.agents/skills/synaptix/state/decisions.md` | Synaptix Master |
| **Live Workspace Snapshot & Open Contracts** | `.agents/skills/synaptix/state/current-snapshot.md` & `open-contracts.md` | Synaptix Master |
| **Always-On Workspace Rules & Cache Hygiene** | `.agents/rules/synaptix-guardrails.md` (+ per-track `.agents/rules/synaptix-*.md`) | Synaptix Master |
| **Production VM, DNS, Caddy, CI/CD & Ports** | `.agents/skills/synaptix/governance/production-vm-and-deploy.md` & `.github/workflows/deploy-production.yml` | Synaptix Master |
| **UI Craft Standard & `v0`/`v1`/`v2` Themes** | `.agents/skills/synaptix/governance/ui-craft/INDEX.md` | Synaptix Master |
| **Track 1 (`SynaptixGuard`)** | `.agents/skills/synaptix/domains/synaptix-guard/INDEX.md` & `SynaptixGuard/ARCHITECTURE.md` | Track 1 |
| **Track 2 (`AuthServer` & `Launcher`)** | `.agents/skills/synaptix/domains/auth-launcher/INDEX.md` & `contracts/guard-launcher/launch-and-injection.md` | Track 2 |
| **Track 3 (`SynaptixWebsite`)** | `.agents/skills/synaptix/domains/website/INDEX.md` & `SynaptixWebsite/Reforged Faith Online/documentation/deployment-dns-checklist.md` | Track 3 |
| **Track 4 (`SynaptixStudio` & `SynaptixData`)** | `.agents/skills/synaptix/domains/studio/INDEX.md`, `contracts/data-assets/canonical-data-and-asset-formats.md`, `SynaptixData/CONSUME_GUIDE.md` | Track 4 |
| **Track 5 (`03. Rebuild/` Frozen Reference)** | `.agents/skills/synaptix-client-rebuild/SKILL.md` *(read-only, `D-013`)* | Track 5 (Frozen) |
| **Track 6 (`SynaptixLicense`)** | `.agents/skills/synaptix/domains/licensing/INDEX.md` & `contracts/licensing/INDEX.md` | Track 6 |
| **Track 7 (`SynaptixClient` Godot 4.8)** | `.agents/skills/synaptix/domains/godot-client/INDEX.md`, `playbooks/godot-client-owner-playbook.md`, `SynaptixClient/_claude_team_hq/END_TO_END_PLAN.md`, `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md` | Track 7 (`[T7-0]..[T7-5]` + Antigravity Track 7) |
| **Track 7 Client Security (`security/`)** | `SynaptixClient/security/docs/{INTEGRATION_HANDOFF_T7,LAUNCHER_HANDOFF_CONTRACT_V1,SERVER_CONTRACT_CLIENT_ATTESTATION}.md` | Track 7 / Security |
| **Track 8 (`SynaptixZoneServer`)** | `.agents/skills/synaptix/domains/zoneserver-rebuild/INDEX.md`, `SynaptixZoneServer/docs/audit/{NATIVE_PARITY_AUDIT,STATUS_MATRIX,PLAYTEST_CHECKLIST_E2E}.md`, `docs/contract/{PACKETS,GODOT_CLIENT_GUIDE}.md` | Track 8 |
| **`.Aether` R&D HolyBooks (Tier 3 Ref)** | `.aether/README.md` & `.agents/skills/synaptix/domains/aether-holybook/INDEX.md` | 4 Aether Chats |
