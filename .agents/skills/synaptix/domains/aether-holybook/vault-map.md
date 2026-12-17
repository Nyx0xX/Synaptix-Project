---
owner: synaptix-master
status: verified
last_verified_commit: a7ee9fa
last_verified_date: 2026-12-17
source_paths:
  - .aether/README.md
  - .aether/Specs/Engine/README.md
  - .aether/Specs/World & Map/README.md
  - .aether/Specs/Assets/README.md
  - .aether/Specs/UI/README.md
---

# Aether HolyBook Vault Map (`.aether/Specs/`)

All 4 HolyBooks share the twin convention **`README.md` + `<Domain> Reference/` (deep encyclopedia) + `<Domain> Features/` (R&D specs & WIP assets)**. Never recursively walk `.aether/`.

| HolyBook Chat | Exact Entry Point | High-Signal Reference | Active `<Domain> Features/` |
|---|---|---|---|
| **Engine** | `.aether/Specs/Engine/README.md` | `Engine Reference/README.md` (`44` top-level `.md`, **100% static complete `2026-12-17`**: +7 chapters `terrain_water_lighting_shadows`, `picking_collision`, `resource_memory_lifecycle`, `input_focus_ime`, `audio_miles`, `timing_threads_shutdown`, `abi_sdk_dossiers`; `runtime_plan.md` [`RT-SUITE-01..10`], `verify_holybook.py`; provenance: `.asm`=REF, `.c`=LOC) | D3D11 pipeline modernization, bottleneck profiling, single-core war & 4K modernization, 500-bot 60 FPS optimization (`Half Implemented`) |
| **World & Map** | `.aether/Specs/World & Map/README.md` | `World & Map Reference/README.md` (`41` direct `.md`, **100% static complete `2026-12-17`**: `world_map_pipeline_spec.md`, `manifest.schema.json`, `runtime_test_runbook.md` [`RT-01..15`], `tools/verify_holybook.py`, `rf_world_importer.md` [48/48 maps]; safe zones use `<map>EXT.spt`, `[HolySystem]` uses `NewHolySystem.ini`) | `Planned - Custom Map Support`, `Planned - Etherfall Arena` (WIP map/Blender/renders) |
| **Assets** | `.aether/Specs/Assets/README.md` | `Assets Reference/README.md` (`19` `.md`, **100% static complete `2026-12-17`**: `handoff.schema.json`, `15` `tools/*.py`, `20` `evidence/*`, `133` `[V-static]`, `62` runtime gates in `runtime_test_runbook.md`; hard caps: `Particle.ini` `3071/3072` [14 sparse holes], `30` bones/node, `64,000` idx) | `Planned - Custom Creature Mounts`, `Vesper Regalia` (universal 3-race custom mount `012`/`0x00C`) |
| **UI Dev** | `.aether/Specs/UI/README.md` | `UI Reference/README.md` (`68` `.md`, **100% static complete `2026-12-17`**: `22` top-level + `9` `ui_window_semantics/` + `37` `Visual Reference/`, `494` classes, `318` `.spr`, `runtime_test_runbook.md` [`102` gates], `verify_ui_holybook.py`), `Renderer Display Modes.md` | `Done - Recreate {Character Creation, Character Selection, Credits, Lobby}`, `Planned - NativeFont`, `Recreate In-Game UI` (`10` subfolders; 6/6 `Planned - *` backed by live code) |

## Shared Root & Lifecycle Folders

- **Track 5 cross-referenced protocol notes:** `.aether/Specs/NetworkProtocol.md`, `.aether/Specs/Protocol-ControlPlane.md` (keep at exact paths).
- **Non-HolyBook backlog:** `.aether/Specs/Backlog/` (`6` researched `Planned - *` specs + consolidated `IDEAS.md`).
- **Completed archive:** `.aether/Specs/_archive/Done/` (`14` historical specs).

## Hard Skip List (Prevent Context Blowup & Side Effects)

- **Never open or walk:** `evidence/` (`Engine Reference/evidence/` alone is ~`2.53 GB` of `.etl`/`.obj`/`.pdb`/`.dll`), `*.blend*`, `*.etl`, `*.dds`, `*.msh`, `*.bsp`, `*.r3t`, `*.png`/`*.jpg`/`*.hdr`, `Visual Reference/`.
- **Never run blindly:** scripts under `.aether/Specs/*/tools/` (some mutate their own tree).
