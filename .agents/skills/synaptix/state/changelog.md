---
owner: synaptix-master
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-25
source_paths: []
---

# Skill Changelog

## `2026-12-27` — Track 8 Native Parity Audit Stages 3–6 Complete (`6d30417`)

- Updated `domains/zoneserver-rebuild/{build-and-guardrails,INDEX}.md`: **`6d30417`** pushed (`270/270` PASS, PG `17.5` `24`-table Boot `#1/#2` verified, release green, contract `2.0.0` `PACKETS.md`/`native_packets.json`/`GODOT_CLIENT_GUIDE.md`, new `zs-sim` modules). Pre-deploy VM DB backup verified; not played with a real client yet.

## `2026-12-26` — Live Production VM (`reforgedfaith.id`), CI/CD (`2c6690e`), ADR-0001 & Track 8 S4

- Added `governance/production-vm-and-deploy.md` + `.github/workflows/deploy-production.yml` (`2c6690e`, `lfs: true` `0f057e2`, retry `0b6634e`), **ADR-0001** (`SynaptixData/` + 3-mode `SynaptixStudio`), `Gemini Neon` prompt rule. Merged Track 1 (`Winsock` `0xFFF8`), Track 2/4, **Track 3 Midtrans + `b8d5360` + `9f348a8`** (`109/109`, `UI_LEAK_HITS=0`, mobile HUD/Caddy), Track 6, **Track 4 Phase 2.6 + sprites** (`90/90`), and **Track 8 `50b502c`** (**`188` PASS**).

## `2026-12-25` — Track 7 (`SynaptixClient`) Claude Drops #1–#13, Playbook & `v0` HUD Race-Badge Override (`6362527`)

- Added `domains/godot-client/live-drops-and-rollback.md` (13 live drops, RunIds, `#11–#13` before `#2` rollback rule, 3 staged drops) and `playbooks/godot-client-owner-playbook.md` (renamed from `USER_PLAYBOOK.md`); updated `domains/godot-client/{INDEX,architecture-and-workflow,build-and-guardrails}.md` (honest authorship, `AtmosphereSyncBridge` uninstantiated, `F10` quickbar vs `Ctrl+Shift+F10` theme, `rf_kit.gd`, remaster kits, normals/Talic gate, Godot 4.8 pitfalls, AMD iGPU reality, server gaps) and `governance/ui-craft/themes/v0-default-upgraded.md` (in-game HUD race colour identity-only + `value_gold` vs `accent_gold`).

## `2026-12-25` — Track 8 (`SynaptixZoneServer` / `synaptix-zoned`) Live-Playtest, `[13, 21]` RE Pitfall & `zs-db` Audit Delta (`6362527` + uncommitted)

- Updated `domains/zoneserver-rebuild/{build-and-guardrails,INDEX}.md` (checkpoint **`c48bccb`** + **S0/S1/S2**): **`S2 132/132` PASS** (`zs-bot 2/2`, `zs-sim 48/48`), `gdext 34/34` (`0` legacy hits, `RunId: 20261225_133312`), `world_character_sfcont`, `L2` `_MASTERY_PARAM`, `MAX_PLAYER_LEVEL = 66`, combat PT/EXP/Dalant, death/recovery `[7,26]`, class `[11,6/24/26]`, `protocol.json 1.1.0` + 6 golden hex fixtures; pending S3 docs (`STATUS_MATRIX` → `24 DONE`, `PROTOCOL.md`, `bridge.md`, 1 hit at `bridge.md:16`); flagged `--export-client-data` dev-only & `export_data.rs:495` stale test path.

## `2026-12-25` — Lock `v0` Accent Standard: Brushed Silver (`#c9d6e3`) + Dynamic Race Tint (`6362527`)

- Updated `governance/ui-craft/themes/{v0-default-upgraded,v1-ether-of-heaven,INDEX}.md` and `core-craft-and-anti-slop.md` per owner decision: global `v0` accent changed from antique gold to **Brushed Silver / Platinum (`#c9d6e3` / `#e8f0f7`, border `rgba(201,214,227,0.36)`, dark ink `#070c15`)**, paired with **Dynamic Race Accent** (`Bellato #e3c27a`, `Cora #a98fd4`, `Accretia #d9606c`) on character-select, account-profile, and in-game HUD surfaces. Demoted antique gold (`#d8b065`) strictly to semantic uses (currency, VIP, rare loot, Bellato identity).

## `2026-12-25` — Lock Canonical `v0` / `v1` / `v2` Layered Theme Standard & Retire `alpine-frost` (`6362527`)

- Added `governance/ui-craft/themes/v0-default-upgraded.md` (dark obsidian + antique gold base foundation, zero episode FX) and refactored `v1-ether-of-heaven.md` (`v0` + Ether glacial FX/aurora/Ether Crest) & `v2-cauldron-of-ash.md` (`v0` + volcanic ash/embers; flagged Website `themes.ts:34` `'V0 · Cauldron'` → `'V2 · Ash'` remap pending Track 3). Retired `alpine-frost` light mode from the canonical standard (pending Track 2 cleanup in `SynaptixAuthServer/panel/`).

## `2026-12-25` — Track 8 (`SynaptixZoneServer` / `synaptix-zoned`) M0–M10 Committed & Live E2E Verified (`6362527`)

- Merged live Windows E2E verification into `domains/zoneserver-rebuild/build-and-guardrails.md` (PG 17 `127.0.0.1:5432/synaptix_auth` + real `synaptix-authd` `:29000`, `RF NOVUS`, `--dev-mock-license`): M1–M10 schemas idempotent, `/healthz` `world_open: true` / `world_service: true`, live `OnRun` tick **`676–677 µs` (`0.68 ms`)**, graceful `Ctrl+C` drain `113.18 ms` (`190.44 ms` E2E, `exit_code=0`), and `zoneserver.toml` gitignored (`.gitignore:12`).

## `2026-12-25` — Track 8 (`SynaptixZoneServer` / `synaptix-zoned`) M0–M10 COMPLETE (`e41730b`)

- Merged final M0–M10 Complete delta into `domains/zoneserver-rebuild/{architecture-and-workflow,build-and-guardrails}.md` (rolling up prior M4 Closure + M5–M9 entries): M5 combat/skills/`SFCont`, M6 monsters/AI/pit bosses, M7 Animus/MAU/towers/traps, M8 Chip War/Mining/Patriarch/Nuclear/Atmosphere Sync `(251, 10)`, M9 Party/Guild/GvG/Trade/AH/Post/Quests (`136` C2S arms), and M10 dense AOI (`>= 120` → nearest-`150` + `200 ms`), defense-in-depth mutation guards, `world_security_audit_log` (`ensure_m10_schema`), `docs/M10_SECURITY_AND_RELEASE_CHECKLIST.md`, 2,532-bot Crag Mine soak (`4/4` PASS in `0.11s`), **`106/106` tests PASS**, `9.58 MiB` LTO+strip binary (`aws-lc-rs v1.20.0`), `0` `unsafe`, and `0` `odbc`/`tiberius`/`winapi`/`native-tls`/`openssl` in `Cargo.lock`.

## `2026-12-20` — Merge Track 7 (`SynaptixClient` Godot 4.8) M6 Polish + M7 Delta (`e41730b`)

- Merged Track 7 verified M6+M7 rules into `domains/godot-client/build-and-guardrails.md`: `Platform01` (`Snd/BGM/Platform01.mp3`) vs Crag Mine `Map/resources/` (`Snd/BGM/Battle_00.mp3`), `gltf_writer.py` alpha histogram `BLEND`/`MASK`/`OPAQUE` classification, cross-clip track parity + `LOOP_NONE`, authentic assets-only & boss spawn/ambient VFX split, Godot 4.8 `-Z` facing / post-warp 2-`physics_frame` raycast / `MultiMesh` `PHYSICS_INTERPOLATION_MODE_OFF` / `add_child()` ordering, and Bellato MAU / GuardTower slot layouts.

## `2026-12-19` — Merge Track 8 (`SynaptixZoneServer`) Combined M3 + M4 Verified Delta (`e41730b`)

- Merged Track 8 M3+M4 verified delta into `domains/zoneserver-rebuild/{architecture-and-workflow,build-and-guardrails}.md`: encrypted movement (`[4,1/2/19]`, BSP/EBP raycast, `PlayerBitset::diff`, `CircleReport`, portals, 11-channel chat, 13 GM `%` cheats), `_STORAGE_LIST` inventory/equip/bags, `[3,34]` AOI shape, `CItemBox[5064]`, `+1..+7` Talic `11x7` upgrade/downgrade, `CItemStore` + `Dalant ↔ Gold`, trunk `[34,1..25]`, unified PG 17 ACID `CashCoin` shop `[57,3..4]`, `45/45` tests PASS, `7.94 MiB` release binary, `2.87s` 77-map boot (`704.98 MiB` RSS, `30 µs` tick), and `81.98 ms` graceful `Ctrl+C` drain.

## `2026-12-19` — Merge Track 1 (`SynaptixGuard`) 7-Mod Live QA #2 & Guard ↔ Auth Cash Wallet Delta (`e41730b`)

- Added cross-team contract `contracts/guard-auth/cash-wallet-rest.md` (linked from `contracts/INDEX.md`): `AuctionHouse` server-side `winhttp.lib` integration with `SynaptixAuthServer` (`GET /api/v1/overview`, `GET /api/v1/billing/:serial`, `POST /api/v1/billing/:serial/wallet`, `"cash_balance"`) while keeping client `Synaptix.dll` strictly `CLIENT_HTTP_IMPORTS=NONE`.
- Merged Track 1 delta into `domains/synaptix-guard/{client/mods-hooks/{imgui-and-recreate-ui,client-mods},server/zoneserver/{boot-and-core,lua-and-modsync},build-deploy/package-and-deploy}.md`: `EtherAtlas` (`ether-of-heaven-ui-atlas.png`), `NativeIconProvider`, `Input.cpp` `WantTextInput` isolation invariant, `CGUIVendingWindows` `0x6B2D3C`, 7 production mods (`45` `ModNames`, `126` client mod files, `19` server mod pairs, `ContEffect` retired), `RVA::SendMsg_DelEffect = 0x0A4540`, 4 verified ZoneServer pitfalls (`GetRaceCode`, `m_nUsedNum` vs `m_wSerial`, 2-pass `RightClickBuff`, `CPlayer+0x790→+0x58`), ModSync `1300..1801`, 3 `RF_WORLD` migrations, and `Deploy-Release.ps1` `SynaptixCore.lua` preservation.

## `2026-12-19` — Merge Track 8 (`SynaptixZoneServer`) Milestone 2 (`M2`) Verified Delta (`e41730b`)

- Merged Track 8 M2 verified delta & 4/4 M1 QA closures into `domains/zoneserver-rebuild/{architecture-and-workflow,build-and-guardrails}.md`: Gate `:27780` `VCAES` lobby CRUD (`[1,6..15]`, `[1,21]`), dual-client Fireguard/UILock (`[13,126..135]`), 10-packet Field Download Burst (`zs-protocol::init_wire`), initial spawn + 2-player AOI (`pc_NewPosStart`), PG 17 `world_characters` async DQS + `InMemoryCharacterStore` fallback, sparse `HashMap<u32, Vec<u16>>` sector storage, `38/38` tests PASS (`zs-net` TCP `:27780` loopback `0.15s`), `7.70 MiB` release binary, and 77-map boot `4.57s` / `688.95 MiB` `WorkingSet64` (`-109.7 MiB` vs M1).

## `2026-12-19` — Merge Track 8 (`SynaptixZoneServer`) Milestone 1 (`M1`) Verified Delta (`e41730b`)

- Merged Track 8 M1 verified delta into `domains/zoneserver-rebuild/{architecture-and-workflow,build-and-guardrails}.md`: `10` Rust crates (`unsafe_code = "forbid"`, `0` production `.unwrap()`, `0` Win32/ODBC), `33/33` tests PASS (`zs-auth-link` `0.00s`, `zs-db` `4/4`), `7.30 MiB` LTO+strip `synaptix-zoned.exe`, `--check-config` (`659 ms`, `66` `.dat` tables / `96,783` records, `77` maps / `40` unique BSPv39/EBPv20), fail-fast missing `--config`, and live 77-map boot (`5.27s` load, `~798 MiB` RSS, `2–3 µs` idle tick, connected to `SynaptixAuthServer :29000`).

## `2026-12-19` — Merge Track 3 (`SynaptixWebsite`) Security, Perf, ItemCharge & Dual Hero 3D Delta (`e41730b`)

- Merged Track 3 delta into `domains/website/reforged-faith-online/{environment-and-security,platform-api,web-platform-and-3d,commands-and-runtime}.md`: cookie-only auth + session-bound HMAC CSRF, async PBKDF2 (`210k` / 3-slot semaphore), loopback `HOST=127.0.0.1` + ephemeral dev JWT + `ipFirewall` HTTP/SSE `BlockList`, UI/API OpSec copy policy, store saga reconciler, SQLite covering indexes + Audit Chain v2, Windows `sqlcmd -y 0` mutual-exclusion invariant, Staff ItemCharge `+0..+7` + `<TalicUpgradeBuilder />`, Three.js `0.187.0` + `postprocessing` `6.39.6`, dual hero live swap (`absolut-zero` `v1` ↔ `infernal-dragonborn` `v0`), `20` `.glb` (`~18.8 MB`), WebP atlases (`sanctuary-v3`), and direct `tsx` test runner (`103/103` across `13` suites).

## `2026-12-19` — Onboard Track 8 (`SynaptixZoneServer/` Cross-Platform Rust) (`e41730b`)

- Created `SynaptixZoneServer/` root monorepo track (`synaptix-zoned`, cross-platform Linux + Windows Rust + PostgreSQL 17 `sqlx`, strict as-is PDB naming + `SYMBOL_CONCORDANCE.md`, dual-client wire parity with legacy 4.15 & Track 7 `SynaptixClient`) with kickoff prompts for **Gemini Web App (Carbon)** and **Antigravity Track 8**.
- Onboarded `domains/zoneserver-rebuild/{INDEX,architecture-and-workflow,build-and-guardrails}.md`, `.agents/rules/synaptix-zoneserver-rebuild.md`, `VALID_OWNERS += "zoneserver-rebuild"`, and updated `governance/ownership-matrix.md`, `domains/INDEX.md`, `SKILL.md`, `.agents/rules/synaptix-guardrails.md`, and `Tools/ZoneServer_RE_MCP/server.py` read-only allowlist.

## `2026-12-19` — Onboard Track 7 (`SynaptixClient/` Godot 4.8) & Freeze Track 5 as Reference (`e41730b`)

- Created `SynaptixClient/` root monorepo track (`ReforgedFaithOnline.exe`, Godot 4.8 + Rust `gdext`, Path C hybrid) and onboarded `domains/godot-client/{INDEX,architecture-and-workflow,build-and-guardrails}.md`, `.agents/rules/synaptix-godot-client.md`, `VALID_OWNERS += "godot-client"`, and `governance/ownership-matrix.md` with the owner-approved Gemini-author / Antigravity-build-QA split backed by `Tools/Client_RE_MCP/` (`:13339`, `RF_Online_415.bin` + 4 HolyBooks) and `Tools/ZoneServer_RE_MCP/` (`:13338`).
- Marked Track 5 (`03. Rebuild/` C++20 D3D11) as `FROZEN / READ-ONLY REFERENCE` in `governance/ownership-matrix.md` and `domains/client-rebuild/bridge-to-canonical-skill.md` without modifying protected `.agents/skills/synaptix-client-rebuild/`.

## `2026-12-18` — Enforce Global Single-Door Deploy Law (`SynaptixGuard/deploy.bat`, `c615d2c`)

- Elevated the single-door staging/deploy rule to all dev roles (Tracks 1–6 & `.Aether` specialists) in `.agents/rules/synaptix-guardrails.md` (`always_on`), `governance/release-and-deploy-guardrails.md`, `domains/synaptix-guard/build-deploy/package-and-deploy.md`, `domains/studio/invariants-and-nogos.md`, and `domains/aether-holybook/handoff-and-workflow.md`: never write directly into `RFO_AoP_415/{Client,Server}`; stage all modified game files into `SynaptixGuard/{content,prebuilt,release}/` and deploy exclusively via `SynaptixGuard/deploy.bat`.

## `2026-12-17` — Merge `.Aether - UI Dev` HolyBook 100% Static Completion Delta (4/4 HolyBooks Complete, `625af67`)

- Independently verified `UI Reference/tools/verify_ui_holybook.py` (`PASS`, `38/38` required files, `994` links `0` broken, `356` classes, `1,037` vtables, `318/318` `.spr`, `17` states, `30` Visual Ref dirs / `38/38` SHA-256, `0` failures) and merged verified `SKILL DELTA` into `domains/aether-holybook/vault-map.md`, `domains/synaptix-guard/client/mods-hooks/hooks-and-nativefix.md`, updated `CTR-017`, and opened `CTR-018` (D3D11/Reset `postProcess*` & `data.Textures = nullptr` defects + `UI.h`/`Window.h` address traps).
- Protected Track 5 findings (`27` omitted windows in `IDA_267_CGUI_MAP.md`, `en-ph` `Tahoma` font, `CGUISkillForceQueue`, `CItemUpgradeBoard`, `common/dungeon.spr`) held for owner approval / Track 5 routing without modifying `.agents/skills/synaptix-client-rebuild/`.

## `2026-12-17` — Merge `.Aether - Engine` HolyBook 100% Static Completion Delta (`625af67`)

- Independently verified `Engine Reference/tools/verify_holybook.py` (`12/12 PASS`, `44` top-level `.md`, `1,128` links) and `verify_reference.py` (`898/898 PASS`), and merged verified `SKILL DELTA` into `domains/aether-holybook/vault-map.md`, `domains/synaptix-guard/client/mods-hooks/hooks-and-nativefix.md` (`LIBCMT 8.0` heap boundary), and opened `CTR-016` (5 critical live `SynaptixGuard` hazards: `D3DCREATE_MULTITHREADED` vs single-threaded D3D11 bridge, `WindowWatchdog` shutdown race, `0x0044FEE0` 8-bit ABI bug in `MountSystem.cpp`, 3 hook/vtable collisions) and `CTR-017` (5 confirmed cross-HolyBook contradictions `XBOOK-01,02,10,11,12`).

## `2026-12-17` — Merge `.Aether - Assets` HolyBook 100% Static Completion Delta (`625af67`)

- Verified `Assets Reference/tools/verify_holybook.py --no-write-report` (`PASS`, `21` `.md`, `804` links, `15/15` pure-stdlib tools, `17/17` handoff self-tests, `0` errors) and merged verified `SKILL DELTA` into `domains/aether-holybook/vault-map.md` (fixed `Vesper Regalia` as universal 3-race custom mount `012`/`0x00C`), `domains/studio/sprite-codec.md` (native 4.15 `.SPR` `< 16` sections & 5 `D3DFORMAT` limits), `contracts/studio-datatables/edf-415-455-parity.md` (mixed 4.55/4.15 `DataTable/` state, `MountItem455Bridge.cpp:428` `m_nFixPart = 200`, `item-1-40.png` unmapped in `compile_game_catalog.py`), updated `CTR-005`, and opened `CTR-015` (`Particle.ini` `3071/3072` cap, Manta-only `ResolveMantaMaterial`, `hkPlaySound` arg1 mismatch, 4 `VesperRegaliaAtelier` `plume.dds` headers).

## `2026-12-17` — Merge `.Aether - World & Map` HolyBook 100% Static Completion Delta (`625af67`)

- Verified `verify_holybook.py` (`PASS`, `53` files, `41` direct `.md`, `0` errors/warnings, `15/15` `RT-01..15` runbook gates) and merged `SD-01`..`SD-06` into `domains/aether-holybook/vault-map.md`, `domains/studio/{parser-schemas,sprite-codec}.md`, `contracts/studio-datatables/edf-415-455-parity.md`, and opened `CTR-013` (Studio `Map.edf` `blob32` regression + `ru-ru/NDMap.edf` desync) & `CTR-014` (Guard `WarSimulationBots.cpp:53`, `RecreateWindowChrome.cpp:614-617`, `RadarBakeRenderer.py:109`).
- Protected Track 5 deltas (`SD-07`, `SD-08`) and sibling HolyBook deltas (`SD-09`) logged for owner-approved routing without modifying `.agents/skills/synaptix-client-rebuild/`.

## `2026-12-17` — Reorganize `.aether/` HolyBook Vault & Onboard 4 Aether Chats (`a7ee9fa`)

- Cleaned `.aether/` per owner-approved plan (`aether_cleanup_plan.md`): deleted 3 stale June-2026 root files & 8 legacy non-`Specs/` folders, moved 14 completed specs to `Specs/_archive/Done/` and 6 researched specs to `Specs/Backlog/`, consolidated 7 empty stubs into `Specs/Backlog/IDEAS.md`, added `.aether/README.md`, and preserved 100% of all `4.95 GB` across the 4 HolyBook folders (`Engine`, `World & Map`, `Assets`, `UI`) & Track 5 protocol refs.
- Registered the 4 `.Aether [HolyBook]` chats under Synaptix Master in `governance/ownership-matrix.md` and updated `governance/source-of-truth.md`.
- Added thin progressive-disclosure sub-domain bridge `domains/aether-holybook/{INDEX,vault-map,handoff-and-workflow}.md` (no redundant top-level skill) plus scoped glob rule `.agents/rules/synaptix-aether.md` (`globs: ".aether/**"`).

## `2026-12-17` — Merge Track 4 (`SynaptixStudio` 4K/3D Workbench) & Track 6 (`SynaptixLicenseManager` Obsidian-Gold Craft) Deltas (`a7ee9fa`)

- Updated `domains/studio/workspace-crates.md` with `multisampling: 4`, `emblems.rs` (HiDPI hairlines, procedural Hex Seal & spinning Ether Crest), and `stage_3d.rs` (`egui_glow` 3D Lit Preview Stage + software mesh fallback).
- Updated `domains/licensing/overview-and-stack.md` with `13` IPC commands (incl. `setup_git_repository`), `PerMonitorV2` + `requireAdministrator` manifest (`src-tauri/app.manifest`), `BrandEmblem.svelte`, and `toast.svelte.ts`.

## `2026-12-16` — Add Modular UI Craft Standard & Versioned Theme Registry (`f55aed9`)

- Added progressive-disclosure `governance/ui-craft/` hierarchy (9 files, zero-login): `INDEX.md`, `core-craft-and-anti-slop.md`, `desktop-and-tool-ergonomics.md` (incl. `egui 0.37` `Layout::right_to_left` modal pitfall from `f55aed9` & Svelte 5 `$state` proxy trap), `brand-emblems.md` (canonical spinning 4-point **Ether Crest** sigil & **Synaptix Hex Seal** across Launcher/Lobby/Website/Panel), and `themes/{INDEX,v1-ether-of-heaven,v2-cauldron-of-ash,synaptix-tools,new-theme-template}.md` grounded in live hex/font tokens (`themes.ts`, `tokens.css`, `theme.json`, `theme.rs`, `app.css`).
- Wired `governance/ui-craft/INDEX.md` into `governance/INDEX.md`, `SKILL.md`, and added a 1-line conditional UI pointer in the 4 UI-owning `.agents/rules/synaptix-{website,auth-launcher,studio,licensing}.md` glob rules (keeping `always_on` untouched).

## `2026-12-16` — Merge Phase 2B (`SynaptixGuard` Server Licensing & `SynaptixMaster.dat` Retirement, `baa35e1`)

- Merged Track 1 Phase 2B into `domains/synaptix-guard/server/{rust-engine/synaptix-engine-ffi,zoneserver/boot-and-core,zoneserver/lua-and-modsync}.md`, `contracts/guard-rebuild/control-plane-wire.md`, and marked `SynaptixGuard` **DONE** + `SynaptixMaster.dat` **RETIRED** in `contracts/licensing/product-integration-matrix.md` (`29` C-ABI symbols with C/C++ compile-time layout assertions, post-`DllMain` `LicenseManager` + lock-free detach teardown, `ModSyncServer` `701`/`300..1200` gating with 0 client HTTP calls).

## `2026-12-16` — Merge Phase 2A (`SynaptixAuthServer` & Panel Licensing, `baa35e1`)

- Merged Track 2 Phase 2A into `domains/auth-launcher/{auth-server/crates-and-storage,auth-server/panel-and-discord-bot,invariants/authserver-security}.md` and marked `SynaptixAuthServer` **DONE** in `contracts/licensing/product-integration-matrix.md` (startup + 6h VPS HWID check, 72h cache, `clamp_zone_max_users_with_cap` `<= min(2532, license.max_users)`, TCP `login_ret=4` / HTTP `503 license.inactive` blocking, admin `GET /api/v1/license/status`, Panel 14-day expiry banner).

## `2026-12-16` — Merge Phase 2C (`SynaptixWebsite` Startup License Gate, `baa35e1`)

- Merged Track 3 Phase 2C into `domains/website/reforged-faith-online/{platform-api,environment-and-security,web-platform-and-3d}.md` and marked `SynaptixWebsite` **DONE** in `contracts/licensing/product-integration-matrix.md` (zero-dep Node.js v22+ Ed25519 startup gate in `services/platform-api/src/security/synaptixLicense.ts`, `9/9` backend suites / `74` tests, fail-closed on prod / `RF_ALLOW_LIVE_WRITES` / non-empty `SYNAPTIX_CUSTOMER_ID`).

## `2026-12-16` — Merge Phase 1A (`SynaptixStudio`) & Phase 1B (`SynaptixLauncher` `i686`) Licensing Deltas (`af4ae26`)

- Merged Track 4 Phase 1A into `domains/studio/{workspace-crates,build-and-tests,invariants-and-nogos}.md`: `nyx-dev.my.id` removed, `synaptix-license-core` (`features = ["hwid", "fetch"]`) + 72h signed cache (`%APPDATA%\SynaptixStudio\license\`) + 1-click Copy HWID UI wired, and legacy `core_tests.rs` host-HWID/dev-code caveats resolved.
- Merged Track 2 Phase 1B into `domains/auth-launcher/{launcher/workspace-and-themes,invariants/launcher-security}.md`: `synaptix-license-core` (`fetch`-only, `server_hwid = None`, `i686`), `Endpoints.license_customer_id` / `SYNAPTIX_LICENSE_CUSTOMER_ID` (fail-closed release when empty), `safe_fs`-guarded 24h cache, and bypass-proof `enforce_launch_gate` (`launch_cmd.rs:27`) + `StartButton.svelte`.
- Marked all Phase 1 rows (`SynaptixLicense`, `SynaptixStudio`, `SynaptixLauncher`) `DONE` in `contracts/licensing/product-integration-matrix.md`.

## `2026-12-16` — Merge Track 3 (4K Website) & Track 6 (Full-Ready Licensing) Deltas (`af4ae26`)

- Merged Track 3 4K WebGL2/UI upgrade delta into `domains/website/reforged-faith-online/web-platform-and-3d.md` (`/atlas` route alias, `window.__RFO_WEBGL_METRICS__`, `createProceduralIBL`, `disposeObject3D` skeleton + light shadow-map cleanup, and `ShaderMaterial` `fog: true` pitfall).
- Merged Track 6 Full-Ready Release & Rollout Kit delta into `domains/licensing/{overview-and-stack,invariants-and-security}.md` and `contracts/licensing/schema-and-crypto.md` (official Ed25519 pubkey in `SynaptixLicense/license_pubkey.hex`, SHA-256 fingerprint `58aa000a9e0e64b1`, release binaries, `examples/node-verify-v1.mjs`, `docs/integration-briefs.md`, and Svelte 5 `$state` proxy `structuredClone` pitfall).
- Recorded owner `/swarm` model policy (`Coordinator`: High/XHigh Neon; `workers`: max High Neon for complex tasks only, Medium Neon for routine tasks) in `playbooks/dispatch-dev-task.md`.

## `2026-12-16` — Merge `DELTA-006` (`Synaptix Licensing`, `af4ae26`)

- Merged Track 6 Phase 1 scaffold into `domains/licensing/{overview-and-stack,invariants-and-security}.md` and `contracts/licensing/schema-and-crypto.md` with live `source_paths` (`SynaptixLicense/`), `ureq` v3 `native-tls` (`i686` SChannel) note, `SynaptixLicenseManager` identifier (`online.synaptix.licensemanager`), and full test commands.
- Registered dev port `5176` (`SynaptixLicense` Manager Vite) in `contracts/wire-protocols/ports-and-framing.md` and marked `DELTA-006` `MERGED`.

## `2026-12-16` — Initial Scaffold, `DELTA-001`..`DELTA-005` Reviews & Track 6 Onboarding (`032aa5b`)

- Created `.agents/skills/synaptix/` progressive-disclosure master skill suite (`SKILL.md`, `governance/`, `maintenance/`, `contracts/`, `domains/`, `playbooks/`, `templates/`, `state/`, `scripts/{verify_skill,probe_workspace_state}.py`), linked `.agents/skills/synaptix-client-rebuild/SKILL.md` as a thin read-only bridge, and added flat `.agents/rules/` (`synaptix-guardrails.md` `always_on` + per-track `glob` rules).
- Merged all initial track reviews (`DELTA-001` Guard, `DELTA-002` Auth/Launcher, `DELTA-003` Website, `DELTA-004` Studio, `DELTA-005` Client Rebuild) promoting 100% of leaves to `status: verified` with `0` unresolved `[TBD]` markers, and whitelisted `.agents/rules/` + `.agents/skills/synaptix/` in root `.gitignore`.
- Froze `SynaptixLicense v1` contract (`contracts/licensing/*`, GitHub Pages `Nyx0xX/synaptix-licenses`, Ed25519 + salted SHA-256, 72h/24h offline cache) and onboarded Track 6 (`SynaptixLicense/`).
