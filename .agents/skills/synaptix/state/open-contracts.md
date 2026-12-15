---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/vendor/SynaptixGuard/SYNC.md
---

# Open Cross-Team Contract Issues

| ID | Boundary | Issue | Status | Next Action |
|---|---|---|---|---|
| `CTR-001` | Guard ↔ Client Rebuild | `check_vendor_sync.py` reports **5/14 `OUT_OF_SYNC`** (`renderer/D3D11Types.h`, `D3D11Resources.{h,cpp}`, `D3D11StateCache.{h,cpp}`). All 7 `protocol/*` files are `IN_SYNC`. Track 5 confirmed all 5 are source-compatible; never mirror Guard's 7 D3D9-emulation files (`renderer\*.cpp` `/WX` wildcard). | `OPEN` | Deferred to Track 5 (`Synaptix Client Rebuild`) after Stage G/H stabilizes (owner decision `2026-12-16`). |
| `CTR-002` | Guard ↔ Client Rebuild | `SynaptixGuard/src/shared/protocol/MountItem455.h` excluded from `SYNC.md`. | `RESOLVED` | Track 5 confirmed (`2026-12-16`): EDF 4.55→4.15 converter, not a wire header; Track 5 parses EDFs natively in `src/data/`. |
| `CTR-003` | Studio ↔ Website | Monorepo folder rename path alignment (`SynaptixStudio/`, `SynaptixWebsite/`). | `RESOLVED` | Verified by Track 3 (`2026-12-16`): `environment.ts`, `compile_game_catalog.py`, `export_default_archetypes.py`, and `optimize_ether_glbs.mjs` already use current paths. |
| `CTR-004` | Guard ↔ Launcher | Both Tracks 1 & 2 confirmed `New-ReleasePackage.ps1:66-70` `$keptIni` is dead code safe to delete (`release\` wiped earlier; release Launcher ignores `Launcher.ini`) and `Publish-LauncherConfig.ps1` is superseded for AuthServer-hosted Hub. | `OPEN` | Schedule removal of dead L66-70 in Track 1's next cleanup brief. |
| `CTR-005` | Studio ↔ Website | `compile_game_catalog.py` decodes `RFO_AoP_415/Client/DataTable/Item.edf` assuming 4.15 37-table byte offsets (`72/76/152/168`) with no 4.55 format guard despite active 4.55 test mode. | `OPEN` | Schedule guard/4.55 awareness in Track 3. |
| `CTR-006` | AuthServer ↔ Website | Inconsistent `RF_ALLOW_LIVE_WRITES` gating (`reset-pin` enforces it; `/account/password` & `/auth/password-recovery/*` do not), missing Website wrappers for AuthServer 2FA enroll/disable & email-change (`wave3_routes.rs`), and Discord bridge `Bearer ` case-sensitivity + `archived`/`already_closing` response typing drift. | `OPEN` | Schedule aligned cleanup across Tracks 2 & 3. |
| `CTR-007` | Studio ↔ Website | Studio producer `crates/synaptix-studio/examples/export_item_spr_sheets.rs:10` still outputs `item_sheets` to stale spaced `Synaptix Studio\dist\...`, while Website consumer `compile_game_catalog.py` reads non-spaced `SynaptixStudio\dist\Synaptix Studio\...`. | `OPEN` | Bundle path update into Track 4's next cleanup brief (alongside `backup.bat` `docs/` fix & `engine_integration_test.rs`). |
| `CTR-008` | Guard ↔ Launcher | Runtime config/flag asymmetry: Launcher writes dead `SynaptixGraphics.ini` & `EngineReference.resize` (0 Guard readers), toggles `EngineReference.fontfix` without `EngineReference.capture` (non-D3D11), leaves `PostProcess.on` unmanaged, and does not call `SynAPI_SetHost`. | `OPEN` | Schedule aligned writer↔reader cleanup across Tracks 1 & 2. |
| `CTR-009` | Guard Server ↔ Client / Rebuild | `ModSyncServer` binds `0.0.0.0:10005` plaintext TCP with no auth enforcement on opcodes `300..1200`, keys `m_SessionMap` by `remoteIP_` (NAT collision), stubs `SessionAuthRequest` (`103`), and `ModSyncClient` hardcodes `127.0.0.1:10005`. | `OPEN` | Track for production hardening across Tracks 1, 2 & 5 before public VPS launch. |
| `CTR-010` | AuthServer ↔ Launcher | `SynaptixLauncher/Tools/New-PatchManifest.ps1` omits `revision`/`expires_at` (conflicts with Panel `revision >= 1`) and `$Exclude` misses `SynaptixGraphics.ini`, `Renderer.dat`, `RF_Online.bin.bak`, `manifest.rev`; `src-tauri/endpoints.json` currently ships dev loopback `127.0.0.1`/`http://`. | `OPEN` | Bundle into Track 2's pre-release hardening brief (`-Production` guard in `New-LauncherPackage.ps1`). |
| `CTR-011` | Client Rebuild ↔ Guard / Auth / DataTable | Track 5 has no live TCP `10005` client wired yet (`ControlPlaneCodec` unit-tested only; missing `101..104`/`401`/`"@UIConfig/1"`/`StatUncap` `[17,13..14]`/`ItemLock` remap), has not run a live probe against Rust `SynaptixAuthServer`, and 14 `--require-assets` EDF tests fail under active 4.55 `DataTable/*`. | `OPEN` | Tracked for Track 5 integration waves when owner schedules Rebuild live-server / 4.55 parity work. |
| `CTR-012` | Launcher ↔ Client Rebuild | Minor `DefaultSet.tmp` offset `87` (`adult`, 4B) XOR mismatch: Rebuild `DefaultSet.cpp` XORs with `0xD29C283Bu`, Launcher `default_set.rs` writes plain `0u32` (non-blocking for `[1,1]` Zone login). | `OPEN` | Low-priority alignment between Tracks 2 & 5. |
