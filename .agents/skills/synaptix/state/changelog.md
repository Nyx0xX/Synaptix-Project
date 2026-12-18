---
owner: synaptix-master
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-18
source_paths: []
---

# Skill Changelog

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

## `2026-12-16` — Merge `DELTA-005` (`Client Rebuild`, `032aa5b`) — 100% Initial Review Complete

- Merged Track 5 review across `domains/client-rebuild/` and promoted the final 6 draft leaves to `status: verified` (**100% `verified`**, `0` `draft-needs-dev-review`, `0` `unresolved_TBD`): `domains/client-rebuild/{bridge-to-canonical-skill,cross-team-interfaces}.md`, `contracts/guard-rebuild/{vendor-sync,control-plane-wire}.md`, `contracts/guard-launcher/launch-and-injection.md`, and `contracts/icons-branding/unified-icon-assets.md`.
- Recorded Track 5 writable `05. Dev_Tracks/` paths & `Reforged Faith Online.bin` drop-in target; documented `SynaptixClientLib.vcxproj:51` `renderer\*.cpp` `/WX` wildcard hazard; resolved `CTR-002`; opened `CTR-011` and `CTR-012`.
- Upgraded `scripts/probe_workspace_state.py`: added `Reforged Faith Online.bin` hash, structured `rebuild_gap_probe.py --json --fail-on-regression`, opt-in `--with-skill-refs`, and informational untracked upstream `src/shared/` listing.
- Whitelisted `.agents/rules/` and `.agents/skills/synaptix/` in root `.gitignore` for GitHub tracking (keeping `.agents/skills/synaptix-client-rebuild/` local-only alongside `/Synaptix_Client_Server_Rebuild_AoP_4.15/`).

## `2026-12-16` — Licensing v1 Contract Freeze & Track 6 Onboarding (`032aa5b`)

- Froze `SynaptixLicense v1` contract (`contracts/licensing/{INDEX,schema-and-crypto,product-integration-matrix}.md`) per owner-approved plan (100% GitHub Pages `Nyx0xX/synaptix-licenses`, Ed25519 + salted SHA-256, 72h/24h offline grace cache, Phase 1→2 rollout).
- Registered Track 6 (`SynaptixLicense/`) in `governance/ownership-matrix.md`, `governance/gitignore-and-secrets.md`, `domains/INDEX.md`, `domains/licensing/*`, `scripts/verify_skill.py` (`VALID_OWNERS`), and queued `DELTA-006`.
- Applied Antigravity `/docs/skills/` polish to `SKILL.md`: added negative trigger for `synaptix-client-rebuild` and `--help` note for utility scripts.
- Added flat workspace rules under `.agents/rules/` (`synaptix-guardrails.md` `always_on` + 6 per-track `glob` rules) to separate core invariants into the dedicated 20k rules budget and enforce automatic per-track skill routing with zero cross-track token bloat.

## `2026-12-16` — Merge `DELTA-002` (`AuthServer & Launcher`, `032aa5b`)

- Merged Track 2 review across `domains/auth-launcher/` (split `security-and-nogos.md` into `authserver-security.md` + `launcher-security.md`; all 7 Auth/Launcher leaves now `status: verified` with 0 TBDs).
- Split `contracts/auth-launcher/auth-and-remote-config.md` (adding `patch-and-self-update.md`) and promoted **8 cross-team contract leaves** to `status: verified`: `contracts/auth-launcher/*` (3), `contracts/auth-website/*` (2), `contracts/guard-launcher/{packaging,runtime-handoff}.md` (2), and `contracts/wire-protocols/ports-and-framing.md` (1).
- Updated `contracts/guard-launcher/launch-and-injection.md` (documented 93B `DefaultSet.tmp`, `requireAdministrator`, x86 injection, and already-implemented x64 `NextGenX64` direct spawn; pending Track 5 confirmation) and `contracts/icons-branding/unified-icon-assets.md`.
- Logged Track 2 repo drift in `governance/audit-and-drift-workflow.md`, updated `governance/gitignore-and-secrets.md` (`guild_state.json` tracked nuance) & `playbooks/dispatch-dev-task.md`, and opened `CTR-010` (`New-PatchManifest.ps1` + dev loopback `endpoints.json`).

## `2026-12-16` — Merge `DELTA-001` (`SynaptixGuard`, `032aa5b`)

- Merged Track 1 review across `domains/synaptix-guard/` (folded 3 thin `client/*/INDEX.md` wrappers into `client/INDEX.md`; applied 4 leaf splits; all 16 Guard leaves now `status: verified` with 0 TBDs).
- Added `contracts/guard-launcher/runtime-handoff.md`; promoted `contracts/studio-datatables/edf-415-455-parity.md` to `status: verified` (confirmed by Tracks 1, 3 & 4); updated `contracts/guard-rebuild/*`, `contracts/guard-launcher/packaging.md`, `contracts/wire-protocols/ports-and-framing.md`, and `contracts/icons-branding/unified-icon-assets.md`.
- Updated `governance/{ownership-matrix,release-and-deploy-guardrails,audit-and-drift-workflow}.md` with `Deploy-Release.ps1` `DataTable\*` & dry-run backup-wipe hazards; updated `CTR-004`, opened `CTR-008` and `CTR-009`.
- Extended `scripts/verify_skill.py` (allows parent `INDEX.md` to link leaves directly inside flattened subdirs) and `scripts/probe_workspace_state.py` (added deployed `Synaptix-core.dll` & `SynaptixBoot.dll` hashes).

## `2026-12-16` — Merge `DELTA-004` (`Synaptix Studio`, `032aa5b`)

- Merged Track 4 review across `domains/studio/` (split `schemas-and-sprites.md` into `parser-schemas.md` + `sprite-codec.md`; all 5 Studio leaves now `status: verified` with 0 TBDs).
- Updated `contracts/studio-datatables/edf-415-455-parity.md` (exact 10 resized `Item.edf` tables, `0xF130 -> 0xF12F` 368B cap, `e = 0..=3`, `item_sheets` `manifest.json` contract) and `contracts/icons-branding/unified-icon-assets.md` (`icon.ico` compiled vs `icon.png` reference).
- Opened `CTR-007` (`export_item_spr_sheets.rs` stale spaced output path), logged Studio repo drift (`backup.bat` missing `docs/`, stale test/example paths) in `governance/audit-and-drift-workflow.md`, and tightened `maintenance/skill-delta-protocol.md` (no secrets/HWIDs in deltas; read-only vs code-change verb split).

## `2026-12-16` — Merge `DELTA-003` (`Synaptix Website`, `032aa5b`)

- Merged Track 3 review across `domains/website/` (all 6 leaves now `status: verified`), relocated `commands-and-runtime.md` under `domains/website/reforged-faith-online/`, and split out `environment-and-security.md`.
- Updated `contracts/auth-website/*`, `contracts/studio-datatables/edf-415-455-parity.md`, `contracts/wire-protocols/ports-and-framing.md`, and `contracts/icons-branding/unified-icon-assets.md` with verified paths, ports (`4150`/`5173`), error-code mappings, and Discord bridge endpoints (kept shared contracts `draft-needs-dev-review` pending partner track reviews).
- Resolved `CTR-003`; opened `CTR-005` (4.15-only catalog parser vs. 4.55 test mode) and `CTR-006` (Auth ↔ Website live-writes/2FA/Discord parity); logged Website repo-doc drift in `governance/audit-and-drift-workflow.md`.
- Updated `maintenance/{skill-delta-protocol,single-writer-merge-loop}.md` for status promotion, repo-doc boundaries, and `:line` evidence; added `INDEX.md` `Approx.` line-drift checking to `scripts/verify_skill.py`.

## `2026-12-16` — Initial Scaffold (`032aa5b`)

- Created `.agents/skills/synaptix/` progressive-disclosure master skill suite (`SKILL.md`, `governance/`, `maintenance/`, `contracts/`, `domains/` for all 5 dev tracks, `playbooks/`, `templates/`, `state/`, `scripts/`).
- Linked `.agents/skills/synaptix-client-rebuild/SKILL.md` as a thin bridge without modifying or duplicating it.
- Added `scripts/verify_skill.py` (structure, links, budgets, metadata, orphans, headings, script syntax, `[TBD]`-vs-`verified` guard, `--check-staleness`) and `scripts/probe_workspace_state.py`.
- Tagged leaves requiring dev confirmation as `draft-needs-dev-review` with explicit `[TBD — confirm with <Dev Track>]` markers; queued `DELTA-001`..`DELTA-005` and `CTR-001`..`CTR-004`.
- Recorded owner decisions (`2026-12-16`): keep `/.agents/` local-only until `DELTA-001`..`DELTA-005` are merged and verified; retain `GITHUB_MONOREPO_PLAN.md` as an ignored historical reference; defer `CTR-001` vendor re-sync to Track 5 (`Synaptix Client Rebuild`).
