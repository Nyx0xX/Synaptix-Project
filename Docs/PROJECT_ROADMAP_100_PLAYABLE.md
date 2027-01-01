# Reforged Faith Online (Synaptix Project) — Master Roadmap & 100% Playable Checklist

> **Canonical Project Roadmap (All Tracks 1–8 + `SynaptixData` + `.Aether` + Client Security)**  
> **Snapshot Date:** `2027-01-01` | **Verified Git `HEAD`:** `dd22184` (`main`) | **Steward:** Synaptix Master  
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
| **Milestone A — Closed Beta (First Playable Player Test)** | Clean-PC `ReforgedFaithOnline.exe` (Godot 4.8) via Launcher → Live Server core loop (`D3`: login, char CRUD, walk, portals, combat, loot, bag/equip, EXP, death/revive, chat, party, visible player armor, 1h 3-account soak) | **~83%** | **62%** | **Track 7 (`SynaptixClient`)** |
| **Milestone B — 100% Full Public Launch** | Full AoP 4.15 MMORPG feature parity in Godot client (Quests, Shop, Bank, Mail, Guild, Trade, AH, Craft, MAU, Animus, Dungeons, Chip War 500-player crowd), map remasters, Astra VFX, `SynaptixData` runtime cutover, security S1–S6 (if `D-003` reopens), commercial readiness | **~68%** | **34%** | **Track 7 (`SynaptixClient`)** |

> **Classic 32-bit Note (`RF_Online.bin + Synaptix.dll`):** Playing via the Classic 32-bit client + `SynaptixLauncher v0.5.4` against live `rfo-zoned` + `rfo-authd` + `reforgedfaith.id` is already **~93% playable today** (`LIVE` testbed). The remaining road to public launch is predominantly finishing **Track 7 (`SynaptixClient` Godot 4.8)**.

---

## 3. Per-Track Completion Matrix (All Tracks 1–8)

*Weights used for overall rollup: Track 7 (`35%`), Track 8 (`25%`), Track 2 (`15%`), Track 3 (`10%`), Track 4 (`5%`), Track 6 (`5%`), Track 1 (`5%`).*

| Track / Subsystem | Weight | Milestone A % | Milestone B % | Highest Evidence | Verified Anchor | Remaining Key Gaps |
|---|---:|---:|---:|---|---|---|
| **Track 2 — `SynaptixAuthServer` (`rfo-authd`) + `panel.reforgedfaith.id`** | 7.5% | **96%** | **92%** | `LIVE` | `e23d8b6` | `require_client_hwid = true` (`D-018` `ON HOLD`); optional CI auto-deploy for `panel/dist/` |
| **Track 2 — `SynaptixLauncher`** | 7.5% | **92%** | **84%** | `LIVE` (`v0.5.4`) / `TESTED` (`cabb83d`) | `1de7951` (live), `cabb83d` (main) | Receive Track 7 `<kid>:<64-hex>` for `client_manifest_pubkey.hex`; release `v0.5.5` with Phase S5 stdin handoff (`T-001`); `CTR-008`/`010` cleanup |
| **Track 3 — `SynaptixWebsite` (`reforgedfaith.id`)** | 10% | **98%** | **92%** | `LIVE` | `53b4660`, `ea706d6` (`113/113`) | `CTR-005`/`006` cleanup; optional `SynaptixData/dist/web/` cutover (Midtrans real-IDR checkout `LIVE` verified on `!nyxserver`) |
| **Track 6 — `SynaptixLicense`** | 5% | **98%** | **95%** | `LIVE` | `rustls` Ed25519 v1 live in 6 products | Verify Track 7 clean-PC release build without `--dev-mock-license` |
| **Track 8 — `SynaptixZoneServer` (`rfo-zoned`)** | 25% | **94%** | **84%** | `LIVE` (`597461b`) / CI `#34` green (`94b1308`) | `94b1308` (`343/343`, `103/112` bot) | VM SSH confirmation of `94b1308` `world_character_mounts`; human E2E check of `PLAYTEST_CHECKLIST_E2E.md` (9 visual `SKIP`s, Chip War, Guild/AH/Mail/Trade soak); `[251, 20..23]` attestation if `D-003` reopens; `SynaptixData/dist/server/` cutover |
| **Track 4 — `SynaptixStudio` + `SynaptixData` (ADR-0001)** | 5% | **88%** | **78%** | `TESTED` *(uncommitted locally)* | `90/90`, `0` clippy, `202` tables `SYXD` v1 | Commit & push Track 4 Phase 2.6 + `SynaptixData/`; fix `CTR-007`/`CTR-013`; runtime `SYXD` v1 wiring in Tracks 3/7/8 (Milestone B) |
| **Track 7 — `SynaptixClient` (Godot 4.8 + `gdext` + `security/`)** | 35% | **62%** | **34%** | `LIVE` (Wave 2 `072da5d`) / `TESTED` (#40–42, `security/` S1–S5) | `072da5d` (`50/50` proto), 42 local drops | **Milestone A:** commit #40–42 + `security/`, live test #40–42 & GM `%matchless`, visible player armor, real bag/equip/EXP/chat/party UI (0 sample data), bundle sounds & remove `RFO_AoP_415` reads (`B7`), clean-PC release build (`D-002`), map-transition fix install, 1h 3-acct soak + perf/DPI check.<br>**Milestone B:** full MMORPG windows, 500-player crowd, Astra VFX (`D-010`), map remasters (`neutralB`+), security S1–S6 (`D-003`), dedicated GPU test |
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

### Phase 3 — Milestone A Gate: NextGen Godot 4.8 Core Playable Loop (**Closed Beta**, `~62%`)
*Every item below must pass in the **exported release build** (`ReforgedFaithOnline.exe`), against **live `play.reforgedfaith.id`**, on a clean PC with **no `RFO_AoP_415/` folder**.*

- [x] **`LIVE`** Wave 1 / 1b / 2 committed (`7cec25c`, `9bb76b7`, `45a2761`, `072da5d`): 14/14 player steps passed live round 4 (login, char select/create, movement, portals, basic combat, death, loot, gates, `50/50` `synaptix-protocol`). *(Owner: Track 7)*
- [x] **`TESTED`** Packages **#40–#42** installed locally on owner's PC (`2027-01-01`, uncommitted): JSON stdin handoff reader, approach-before-attack (`D-007`), mount slot, Layout A 16-slot character window (`D-005`), large map `M` + loot `X` (`D-006`). *(Owner: `[T7-4]`, `[T7-3]`)*
- [x] **`TESTED`** Map transition stutter optimization (`_claude_release_drop/map_transition/wip/`): `resources` load `19.7s -> 12.28s`, peak RAM `-1.14 GB` (`D-008`). *(Owner: `[T7-5]` / `[T7-1]`)*
- [ ] **`PENDING`** Live-test packages #40–#42 + GM `%matchless` on `reforged-faith-id-01`, then Master commits #40–#42 + `SynaptixClient/security/` (without `target/` or private keys; asks owner for live restart moment). *(Owner: Nyx, `[T7-0]`, Master)*
- [ ] **`PENDING`** Install map-transition speedup package (`D-008`) after owner yes. *(Owner: `[T7-0]`, Nyx)*
- [ ] **`PENDING`** **Visible player armor** (`[3, 30..39]`): render other players in real worn armor/weapons/faces with distance LOD (replace capsules/placeholders). *(Owner: `[T7-5]`)*
- [ ] **`PENDING`** **Core UI real data (zero sample data):** wire real Bag, Equipment, EXP/Stats, Chat, and Party windows; clearly hide or label post-beta windows. *(Owner: `[T7-4]`, `[T7-3]`)*
- [ ] **`PENDING`** **Standalone clean-PC asset independence (`B7`/`B8`):** pack only required sounds (`WAVE_2_CONVERTER.md` Step 8), pack `item_names_server.json` (72,846 items) & keymaps inside the project so the client never reads `RFO_AoP_415/Client/`; fix `PUBLIC_HOST` in `ui/server_address.gd` (`B9`). *(Owner: `[T7-2]`, `[T7-5]`, `[T7-3]`)*
- [ ] **`PENDING`** **Release build branding & Launcher `v0.5.5` handoff (`D-001`, `D-002`, `T-001`):** build `ReforgedFaithOnline.exe` hiding Godot Engine (licence notices kept), verify `SynaptixLicense v1` without `--dev-mock-license`, publish Track 7 `<kid>:<64-hex>` to `SynaptixLauncher/src-tauri/client_manifest_pubkey.hex`, and ship `SynaptixLauncher v0.5.5` with zero-disk `--stdin-handoff`. *(Owner: `[T7-5]`, Track 2, Master)*
- [ ] **`PENDING`** **Closed Beta Sign-Off Soak:** 1-hour live playtest with 3 accounts (0 crash / 0 disconnect), 720p/1080p/4K UI readability, AMD laptop target (`60 FPS` on `LOW`, `>= 30 FPS` on `HIGH` with 30 players — without degrading `ULTRA`/`EXTREME` per `D-009`), zero legacy publisher/engine names (`D-011`). *(Owner: Nyx + `[T7-0]..[T7-5]`)*

### Phase 4 — Milestone B Gate: Full MMORPG Feature Parity (`~34%` Client / `~84%` Server)
- [ ] **`PENDING`** Full in-game windows wired to live ZoneServer: Quests, NPC Store, Bank/Trunk, Mail/Post, Guild & GvG, Direct Trade, Auction House, Crafting/Combine, Upgrade/Talic, Cash Shop, Buddy List, LinkBoard 50-slot persistence. *(Owner: `[T7-4]`, `[T7-3]`)*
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
