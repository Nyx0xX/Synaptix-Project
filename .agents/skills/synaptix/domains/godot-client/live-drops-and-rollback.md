---
owner: godot-client
status: verified
last_verified_commit: 6362527
last_verified_date: 2026-12-25
source_paths:
  - SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md
  - SynaptixClient/_claude_skill_delta_proposal/SKILL_DELTA_FOR_MASTER.md
---

# Godot Client — Live Drops & Rollback (`SynaptixClient/`)

`SynaptixClient/` is **not tracked in Git** (0 tracked files as of `2026-12-25`, HEAD `6362527`). The 13 live Claude drops below and their `_backups/<RunId>/` folders are the only rollback history. Install scripts live at `<folder>/VERIFY_AND_APPLY.ps1`; all RunIds are UTC.

## 13 Live Claude Drops (Verified Present on Disk)

| # | Drop | Folder (under `SynaptixClient/`) | RunId (UTC) | Roll Back These First |
|---:|---|---|---|---|
| 1 | Dynamic sky | `_claude_sky_system_drop` | `20261223_013929` | 2, 4, 5, 7, 9, 11, 12, 13 |
| 2 | Weapon colours (v2) | `_claude_weapon_color_drop` | `20261223_173017` | 11, 12, 13 |
| 3 | Normals fix (1,189 GLBs) | `_claude_normals_fix_drop` | `20261223_175611` | none (re-import in Godot afterwards) |
| 4 | World surface polish | `_claude_world_surface_polish_drop` | `20261224_181427` | 5, 10 |
| 5 | Crag Mine remaster | `_claude_map_remaster_resources_drop` | `20261225_031624` | 10 |
| 6 | UI themes 0A | `_claude_ui_redesign_concept_drop/phase0_theme` | `20261225_034856` | 7, 9 |
| 7 | UI glass 0B | `_claude_ui_redesign_concept_drop/phase0b_glass` | `20261225_041504` | 9, 11 |
| 8 | F11 spots | `_claude_map_remaster_resources_drop/f11_spots` | `20261225_035143` | 9 |
| 9 | HUD & windows | `_claude_ui_redesign_concept_drop/phase1_windows` | `20261225_062508` | 11, 12 |
| 10 | Gate walls + ZoneServer | `_claude_map_remaster_resources_drop/walls` | `20261225_063041` | none |
| 11 | Link Board | `_claude_ui_redesign_concept_drop/phase2_link_board` | `20261225_070240` | 12, 13 |
| 12 | Login clean-up | `_claude_ui_redesign_concept_drop/phase2b_login_cleanup` | `20261225_071105` | 13 |
| 13 | Status text | `_claude_ui_redesign_concept_drop/phase2c_status_text` | `20261225_071744` | none |

## Rollback & Safety Rules

- **Safe full rollback order:** `13 → 12 → 11 → 9 → 8 → 7 → 6 → 10 → 5 → 4 → 2 → 1`. Drop `#3` is independent.
- **Hidden dependency correction:** `_claude_LAPORAN_UNTUK_DEV.md` misses that drops **`#11`, `#12`, and `#13`** must be rolled back **before `#2`** (they share `client_session.gd` and `main_client.gd`).
- **Never delete `_backups/`** inside any drop folder (it is the only restore path while `SynaptixClient/` is untracked).
- **Script behavior differs:** drops `#5`, `#8`, and `#10` stop if a file was edited later; `#3` skips edited files; all others **overwrite** — copy later edits out first.
- **Drop `#10` warning:** rollback also restores an older `synaptix-zoned.exe`. If `SynaptixZoneServer` changed since installation, revert `wall_edits.rs` by hand per `walls/README.md`.
- **Drop `#9` extra step:** also restore `phase1_windows/_backups/test_pipeline/test_pipeline_before.py`.
- **Never re-apply:** `_gemini_converter_perfection_drop/PATCH_NOTES_MAIN_CLIENT.md`; `map_loader.gd` or water/lightmap shaders from `_gemini_3fix_drop` and `_gemini_5fix_drop`; `_astra_perfect_pipeline_drop` (its `gltf_writer.py` reverts the normals fix).

## Staged (Not Live — Awaiting Owner Approval)

- Council auras (`_claude_vfx_remaster_drop/`), UI round 3 (`_claude_ui_redesign_concept_drop/phase3_upgrade/`), and Crag Mine cliffs (`_claude_map_remaster_resources_drop/cliffs/`).
