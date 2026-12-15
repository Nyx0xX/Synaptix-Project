---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - Docs/Audit_2026-12-13/00_Executive_Summary_CrossStack_Infra.md
  - Docs/Audit_2026-12-13/02_SynaptixGameGuard.md
---

# Audit and Drift Workflow

## Local Audit Archive

- Dated audit folders live at `Docs/Audit_YYYY-MM-DD/` (gitignored via `/Docs/Audit_*/`).
- Latest audit: `Docs/Audit_2026-12-13/` (6 files: `00_Executive_Summary_CrossStack_Infra.md` plus `01`–`05` per tracked product).
- Status as of `2026-12-16`: `00` (13 heading entries; summary table counts 15), `01` (19), `03` (9), `04` (7), and `05` (12) are all marked `RESOLVED`. `02_SynaptixGameGuard.md` has 19 `RESOLVED` and 2 `PARTIAL` (SQL credential rotation + deferred loader XOR redesign; deferred move of MinHook/Asio init out of `DllMain`).

## Known Repo Doc Drift (Outside This Skill)

Do not edit these silently from Master; bundle cleanup into the owning dev's next brief:

| File | Drift Observed (`2026-12-16`) | Owning Track |
|---|---|---|
| `SynaptixGuard/ARCHITECTURE.md` | Cites spaced `..\Synaptix Launcher`, says `5 test suites` (actual 6), and omits `rust/` & `tests/` from tree. | SynaptixGuard |
| `SynaptixGuard/CONTRIBUTING.md` & `Tools/Test-Repository.ps1` | Both say `"all 4 targets"` (actual 3 C++ `.sln` projects); `CONTRIBUTING.md` cites nonexistent `addresses/Offsets.h`; `Test-Repository.ps1` skips unbuilt/renderer/Python tests & reads `lua51.dll` from live `RFO_AoP_415`. | SynaptixGuard |
| `SynaptixGuard/Tools/{Deploy-Release,Build-Solution,create_backup}.ps1` | `Deploy-Release.ps1` lacks `DataTable\*` skip, misses `SynaptixLauncher.exe` lock check, and wipes `release\backup\` on dry-run; `Build-Solution.ps1` `-Platform x86` breaks clean build; `create_backup.ps1` omits `rust/` & `tests/`. | SynaptixGuard |
| `SynaptixAuthServer/README.md` | Lists migrations `0001`–`0005`; disk has `0001`–`0006` (`0006_security_hardening_v2.sql`). | AuthServer & Launcher |
| `SynaptixAuthServer/{docs/PRODUCTION_READINESS.md,panel/src/lib/api.ts,ops/Audit-ProductionReadiness.ps1}` | Stale `/ws/v1/live?token=` reference (server requires Bearer or 30s `?ticket=`); stale `DISCORD_BRIDGE_TOKEN` fallback claim (bridge disables when unset). | AuthServer & Launcher |
| `SynaptixLauncher/Tools/{Test-FileSize,New-PatchManifest,New-LauncherPackage}.ps1` & `endpoints.json` | `Test-FileSize.ps1` skips blank lines (3 `.rs` files >200 physical LOC); `New-PatchManifest.ps1` omits `revision`/`expires_at` & `$Exclude` gaps; `New-LauncherPackage.ps1:3` synopsis cites `+ sample ini`; `endpoints.json` ships dev loopback. | AuthServer & Launcher |
| `SynaptixWebsite/Reforged Faith Online/README.md` | Broken `\n` escapes (`ode:sqlite`, `pm run build`, `pm start`, `pm run backup:db`). | Website |
| `SynaptixWebsite/Reforged Faith Online/.env.example` | Claims default `SERVER_DISPLAY_INI_PATH` points to `RFO_AoP_415` (actual `''`); omits `NEWS_IMAGE_ALLOWED_HOSTS`. | Website |
| `SynaptixWebsite/Reforged Faith Online/documentation/{security-and-operations,architecture-overview}.md` | Claims `DISCORD_BRIDGE_TOKEN` falls back to `SYNAPTIX_AUTH_API_TOKEN` (removed); still cites `Website/`. | Website |
| `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/scripts/optimize_ether_glbs.mjs` | Still lists deleted `cora_character_65.glb` and calls `python -c` without `-B`. | Website |
| `SynaptixStudio/backup.bat` | Omits `docs/` (embedded via `include_str!` in `docs_view.rs`), so backup zip fails to compile standalone. | Studio |
| `SynaptixStudio` tests & examples (`engine_integration_test.rs`, `export_item_spr_sheets.rs`, 5 other `examples/*.rs`) | Still cite stale spaced `Synaptix Studio\` or retired `Synaptix Parser\` / `Synaptix SpriteStudio\` paths. | Studio |
| `.agents/skills/synaptix-client-rebuild/references/00-architecture-and-governance.md` & `03. Rebuild/docs/net/SYNAPTIX_MOD_PARITY.md` | `00-architecture-and-governance.md:150` still states root is not a Git repo & `:28` lists retired `AccountServerSD`/`LoginServerSD`; `SYNAPTIX_MOD_PARITY.md` still cites `[u32 bodySize][u32 opcode]`, `65536` max, and `14/14 IN_SYNC`. | Client Rebuild |
| `GITHUB_MONOREPO_PLAN.md` | Still marked `REVIEW IN PROGRESS` with pre-rename spaced folder names; intentionally kept as ignored historical reference for onboarding (owner decision `2026-12-16`). | Synaptix Master / Owner |
