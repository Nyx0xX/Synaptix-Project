# Architecture Decision Records — Track 01 (`ADR-T01-nnn`)

> Decisions taken by the active dev track for the 64-bit client. The legacy records `ADR-001..013` live in
> `Client\DECISIONS.md`; where they conflict with a record here, this file wins. Append new records at the
> end; never rewrite an accepted record — supersede it with a new one.

| ID | Date | Decision | Status |
| :--- | :--- | :--- | :--- |
| ADR-T01-001 | 2026-11-22 | Reset with salvage: new 9-module tree, legacy archived intact | Accepted |
| ADR-T01-002 | 2026-11-22 | Layer-1 renderer: vendor the generic SynaptixGuard files, write our own device and draw layers | Accepted |
| ADR-T01-003 | 2026-11-22 | One static library + client exe + separate test exe; module boundaries enforced by a checker | Accepted |
| ADR-T01-004 | 2026-11-22 | Tests never depend on a snapshot of live game data | Accepted |
| ADR-T01-005 | 2026-11-22 | Build configurations: `Debug\|x64` and `Release\|x64`; `/W4 /WX`; dev binary `SynaptixClient.exe` | Accepted |
| ADR-T01-006 | 2026-11-22 | Target server is the native, unmodified ZoneServer; every live claim names the server build | Accepted |
| ADR-T01-007 | 2026-11-22 | Research notes are inputs, not facts, until validated on real files or a live server | Accepted |

---

## ADR-T01-001 — Reset with salvage
**Context.** The legacy tree compiles but its structure is the defect: `render/ClientApp` owns the window,
the state machine, the network session and the UI; tests are linked into the product; a global include hub
couples every file; there is no version control. What is worth keeping is a set of leaf units.
**Decision.** Archive the legacy tree unchanged at `Client\99. Legacy_Archive\03. Rebuild_legacy\`. Build a
new tree at the canonical path `Client\03. Rebuild\` with nine modules (`app, core, assets, data, net,
world, render, ui, audio`). Port units one at a time according to
`05. Dev_Tracks\01. Devin_2026-11-22\AUDIT_FILE_CLASSIFICATION.tsv`: `KEEP`/`REFACTOR` are ported with new
tests, `REWRITE` is re-implemented from behaviour, `ARCHIVE` is not ported.
**Consequences.** Nothing in the legacy tree is trusted until it passes tests in the new tree. Every ported
file records its legacy origin in the module documentation.

## ADR-T01-002 — Layer-1 renderer
**Context.** `SynaptixGuard\src\shared\renderer\` is clean and isolated, but it is a Direct3D 9
fixed-function emulation layer: no hardware instancing, no structured buffers, a 3,147-line D3D9-style
façade. The 500-player gate needs instancing and GPU skinning from the start.
**Decision.** Copy unmodified into `vendor\SynaptixGuard\shared\renderer\`: `D3D11Types.h`,
`D3D11Formats.{h,cpp}`, `D3D11Resources.{h,cpp}`, `D3D11StateCache.{h,cpp}`, with a `SYNC.md` (source path,
sync date, SHA-256 per file) and a drift checker. Do not adopt `D3D11Renderer`, `D3D11FixedFunction`,
`D3D11Core`; use them as the reference for swap-chain creation, device loss, ring buffers and the
debug-layer message pump. The device layer and the draw systems are written for this client in `src\render`.
**Consequences.** Vendored files are never edited; improvements go into our own layer. If a vendored file
cannot be used unmodified it is dropped from the vendor set and the reason is recorded here.

## ADR-T01-003 — Project layout and module boundaries
**Decision.** `SynaptixClientLib` (static library, all modules) + `SynaptixClient` (exe: `src\app\Main.cpp`)
+ `SynaptixClientTests` (exe). Sources are picked up by glob. Includes are root-relative
(`#include "core/Log.h"`). `tools\check_module_deps.py` enforces the dependency matrix
(`core` <- everything; `assets, data, net, audio` -> `core`; `world` -> `core, assets, data, net`;
`render` -> `core, assets`; `ui` -> `core, data, world, render`; `app` -> all), forbids `../` includes,
restricts Direct3D headers to `render` and platform headers to `app, core, net, render, audio`, and forbids
Direct3D 9. `build.ps1` runs the checker on every build.
**Consequences.** `world` never includes `render`; the frame extraction that feeds the renderer from the
world store lives in `app`. `net` decodes; `world` applies.

## ADR-T01-004 — Test policy
**Decision.** Tests live only in the test executable. A test that reads real game files obtains the root
from `--assets` / `SYNAPTIX_ASSET_ROOT`, is skipped without it (or fails under `--require-assets`), and
asserts structural invariants only: sizes add up, offsets are in range, counts are consistent, every file
of a kind parses. No hard-coded counts, offsets, hashes, strings or screen sizes taken from the live install.
**Consequences.** The live install can change without breaking the suite; a failure means a code or format
problem.

## ADR-T01-005 — Build configurations and binary name
**Context.** The workspace rule file (outside this track's write boundary) says "Release-only builds"; the
onboarding brief requires Debug and Release, and `GM-1` requires debug-layer validation.
**Decision.** Both configurations exist, x64 only, C++20, `/W4 /WX /permissive- /utf-8 /sdl`, static CRT
(`/MT`, `/MTd`) so the executables need no redistributable. Outputs go to `build\`. The development binary
is `SynaptixClient.exe` (it can be launched from any shell and cannot be mistaken for the live
`RF_Online.bin` process). Renaming for launcher parity is a `GM-10` packaging step. Nothing in this tree
ever copies a build into `RFO_AoP_415\`.

## ADR-T01-006 — Target server and the wording of live claims
**Decision.** The compatibility target is the native ZoneServer in `RFO_AoP_415\Server\Zoneserver\RF_Bin\`
with `Synaptix-core.dll`. The rebuilt ZoneServer is not a target. A statement that something was verified
live must name the server executable that was running, the date, and the log that shows it. The legacy
"verified live" results were against the rebuilt server and count as unverified here.

## ADR-T01-007 — Status of research notes
**Decision.** `docs\research\R-*.md` record what code reviews of the decompiles, the 2.15 source and the
Blender add-on report. Each note labels items as measured, reported or hypothesis. A format becomes a fact
when the loader suite parses 100% of the real files; a protocol behaviour becomes a fact when a live run
against the native server shows it. Then the content moves into the module documentation.
