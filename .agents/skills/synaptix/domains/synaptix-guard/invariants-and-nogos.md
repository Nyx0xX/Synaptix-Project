---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/CONTRIBUTING.md
  - SynaptixGuard/docs/conventions.md
  - SynaptixGuard/Directory.Build.props
  - SynaptixGuard/src/client/app/Exports.def
  - SynaptixGuard/Tools/Test-Naming.ps1
---

# SynaptixGuard Invariants and NO-GOs

## Naming, Includes & Compiler Rules

- **PascalCase only**; **zero category prefixes** (`Mod_`, `Features_`, `Twk_`, `Fix_`, `Opt_`); **zero `../` cross-includes** (include from configured roots, e.g. `#include "protocol/Protocol.h"`).
- **Extra `docs/conventions.md` bans:** `_new/_old/_v2/_backup/_final/_copy`, `Helper/Common/Misc/Util/Manager`, `Ultra/Super/Smart/Enhanced/Advanced`, `Synaptix*` prefix inside `src/`. Note `Test-Naming.ps1` currently scans only `src/{client,server}/{mods,nativefix}` and enforces uppercase `HTTP`.
- **No per-file line caps** (`D3D11Renderer.cpp` ~6k LOC, `WarRenderOptimizer.cpp` ~4.6k LOC).
- **Compiler flags (`Directory.Build.props`, `v143`):** `stdcpp17`, `/W3` (no `/WX`), `/sdl`, `/permissive-`, `/GL` (Release), `/MD`/`/MDd`. Server additionally requires `/DELAYLOAD:lua51.dll`, `/NODEFAULTLIB:LIBCMT`, `USE_MIMALLOC`.
- **`Tools/Move-Tracked.ps1`:** Optional historical helper appending to `docs/rename-map.csv`; not enforced by `Test-Repository.ps1`.

## Frozen Runtime Names, Exports & Security NO-GOs

- **Never rename** `Synaptix.dll`, `SynaptixBoot.dll`, `Synaptix-core.dll`, `SynaptixLauncher.exe`.
- **Frozen exports:** Server `Synaptix_Wakeup`; Client **`>= 7` exports** (`Exports.def`: `SynAPI_*` plus legacy `SynaptixInit`, `SynaptixVersion`, `SynaptixConfig`, checked by `Test-Repository.ps1`).
- **Shared wire/renderer boundary:** Any edit under `src/shared/` must be reported in `SKILL DELTA` (Track 5 vendor sync).
- **Dependencies & creds:** Preserve local patch in `third_party/nanodbc`; keep `argon2`/`asio` as submodules; never hardcode MSSQL credentials (`SYNAPTIX_MSSQL_USER` / `SYNAPTIX_MSSQL_PASS` env vars only).
