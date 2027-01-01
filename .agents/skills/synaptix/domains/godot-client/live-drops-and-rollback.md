---
owner: godot-client
status: verified
last_verified_commit: 6cab205
last_verified_date: 2027-01-02
source_paths:
  - SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md
  - SynaptixClient/_claude_core_drop/INSTALL_REPORT_20270101.md
---

# Godot Client — Live Packages & Rollback (`SynaptixClient/`)

Client code is in Git since `7cec25c` (1–25), `9bb76b7` (26–32), `072da5d` (33–39), `353e715` (40–42 + `2a7c321` `security/`), and **`1c6f326`** (**43–74**, `57/298` proven actions per `SYSTEM_MATRIX.md`). `godot/assets/` and `_claude_*_drop/` are **not** in Git, so `_backups/<RunId>/` stays the only rollback for assets. Full table & commands for all 74 packages: `_claude_LAPORAN_UNTUK_DEV.md`.

## 74 Live Packages (under `SynaptixClient/`)

RunIds are UTC, except 29, 30, 31, and 36 (WIB).

| # | Package | Folder | RunId |
|---:|---|---|---|
| 1 | Dynamic sky | `_claude_sky_system_drop` | `20261223_013929` |
| 2 | Weapon colours (v2) | `_claude_weapon_color_drop` | `20261223_173017` |
| 3 | Normals fix (1,189 GLBs) | `_claude_normals_fix_drop` | `20261223_175611` |
| 4 | World surface polish | `_claude_world_surface_polish_drop` | `20261224_181427` |
| 5 | Crag Mine remaster | `_claude_map_remaster_resources_drop` | `20261225_031624` |
| 6 | UI themes 0A | `_claude_ui_redesign_concept_drop/phase0_theme` | `20261225_034856` |
| 7 | UI glass 0B | `_claude_ui_redesign_concept_drop/phase0b_glass` | `20261225_041504` |
| 8 | F11 spots | `_claude_map_remaster_resources_drop/f11_spots` | `20261225_035143` |
| 9 | HUD and windows | `_claude_ui_redesign_concept_drop/phase1_windows` | `20261225_062508` |
| 10 | Gate walls + ZoneServer | `_claude_map_remaster_resources_drop/walls` | `20261225_063041` |
| 11 | Link Board | `_claude_ui_redesign_concept_drop/phase2_link_board` | `20261225_070240` |
| 12 | Login clean-up | `_claude_ui_redesign_concept_drop/phase2b_login_cleanup` | `20261225_071105` |
| 13 | Status text | `_claude_ui_redesign_concept_drop/phase2c_status_text` | `20261225_071744` |
| 14 | Auras and race skills | `_claude_vfx_remaster_drop` | `20261225_092044` |
| 15 | UI round 3 | `_claude_ui_redesign_concept_drop/phase3_upgrade` | `20261225_093156` |
| 16 | Crag Mine cliffs | `_claude_map_remaster_resources_drop/cliffs` | `20261225_094044` |
| 17 | Camera and stuck fix | `_claude_map_remaster_resources_drop/camera_stuck` | `20261225_101839` |
| 18 | Scene recorder | `_claude_scene_recorder_drop` | `20261225_103449` |
| 19 | MSAA light ball fix | `_claude_orb_fix_drop` | `20261225_113459` |
| 20 | Chain Lightning, Meteor Swarm | `_claude_vfx_forces_drop` | `20261225_115359` |
| 21 | Race, server map, gates | `_claude_real_world_drop/stage1` | `20261225_125835` |
| 22 | `gdext` world connect | `_claude_real_world_drop/gdext_fix` | `20261225_133312` |
| 23 | Server monsters and NPCs | `_claude_real_world_drop/actors` | `20261225_144025` |
| 24 | Frost Nova, Sand Storm | `_claude_vfx_forces2_drop` | `20261225_230932` |
| 25 | Four more forces | `_claude_vfx_forces3_drop` | `20261225_231104` |
| 26 | Core and `gdext`, wave 1 | `_claude_core_drop/wave1` | `20261231_123336` |
| 27 | Character screen, server address | `_claude_ui_lobby_drop/wave1` | `20261231_123743` |
| 28 | 36 sounds | `_claude_audio_drop/wave1` | `20261231_123958` |
| 29 | Maps in the release build | `_claude_map_fixes_drop/wave1` (set `maps`) | `20261231_194602` |
| 30 | Gate numbers | `_claude_map_fixes_drop/wave1` (set `portals`) | `20261231_194604` |
| 31 | Two monsters | `_claude_release_drop/monsters3` | `20261231_194909` |
| 32 | Launcher start, net log, capsule | `_claude_core_drop/wave1b` | `20261231_142835` |
| 33 | Combat, death, GM list, return | `_claude_core_drop/wave1c` | `20261231_172306` |
| 34 | Skill data as JSON | `_claude_core_drop/wave1d` | `20261231_172357` |
| 35 | UI wave 2 | `_claude_ui_lobby_drop/wave2` | `20261231_172506` |
| 36 | Gates wave 2 | `_claude_map_fixes_drop/wave2` | `20270101_002535` |
| 37 | Loot | `_claude_core_drop/wave1e` | `20261231_175241` |
| 38 | Gate, death, sky effects | `_claude_vfx_wave2_drop` | `20261231_175916` |
| 39 | `%matchless` button, death tilt fix (`072da5d`) | `_claude_core_drop/wave1f` | `20261231_184526` |
| 40 | JSON login handoff, approach-attack, mount slot, loot cube (`353e715`) | `_claude_core_drop/wave4/package` | `20270101_022819` |
| 41 | 16-slot character window Layout A (`353e715`) | `_claude_ui_lobby_drop/wave3` | `20270101_023517` |
| 42 | Large map (`M`), NPC names/colours, dark death, loot `X` (`353e715`) | `_claude_ui_lobby_drop/wave4` | `20270101_023545` |
| 43–72 | Map transitions, body/roster, `en-ph` `SYXD` text (`#56 p2c`), Party 12, Whisper, Friends/Block, Trade core + real money (`#72 p2g`, `1c6f326`) | see `_claude_LAPORAN_UNTUK_DEV.md` (`#69 wave13`: `20270101_131144`, `#72 p2g`: `20270101_145109`) | latest `20270101_145109` |
| 73 | Skills, forces, buffs over server + `may_show_local()` (`1c6f326`) | `_claude_core_drop/wave6/p2h/package` | `20270101_154101` |
| 74 | Two-player trade window, ignore cache, player menu (`1c6f326`) | `_claude_ui_lobby_drop/wave15` | `20270101_154511` |

## Undo Order

- **Newest first:** `74 → 73 → 72 → ... → 43 → 42 → 41 → 40 → 39 → 38 → ... → 1` (exact rollback commands for #74 down to #1 live in `_claude_LAPORAN_UNTUK_DEV.md`). Package 3 is independent; package 22 only after 26.
- **Package 40 note:** Replaces `_claude_core_drop/wave2_handover` and `wave3_gear` (do **not** install those). `gdext` now uses `SynaptixClient/security/` (must be tracked in Git without `target/` or secrets before/with committing #40). Mount slot requires ZoneServer `>= 94b1308`.
- For one package, undo every later package that shares a file with it first (compare the two `APPLY_MANIFEST.json`).
- Command: `<folder>\VERIFY_AND_APPLY.ps1 -Rollback -RunId <id>`. Packages 29, 30, 31, and 36: `<folder>\INSTALL.ps1 -Rollback <id>`. Close the game and Godot first.

## Rollback & Safety Rules

- **Never delete `_backups/`** in any package folder.
- **Scripts differ:** 1, 2, 4, 6, 7, 9, 11, 12, 13, and 15 **overwrite** files that were edited later; copy those edits out first. 3 skips them. 5, 8, 10, 14, and 16 to 20 stop.
- **Package 3** needs a Godot re-import after a rollback.
- **Package 10** also restores an older `synaptix-zoned.exe`. If `SynaptixZoneServer` changed since, revert `wall_edits.rs` by hand per `walls/README.md`.
- **Package 9:** also restore `phase1_windows/_backups/test_pipeline/test_pipeline_before.py`.
- **No `git checkout`, `restore`, `stash`, or `clean` on `SynaptixClient/`:** changed line endings break the installers' hash checks.
- **Never re-apply:** `_gemini_converter_perfection_drop/PATCH_NOTES_MAIN_CLIENT.md`; `map_loader.gd` or water/lightmap shaders from `_gemini_3fix_drop` and `_gemini_5fix_drop`; `_astra_perfect_pipeline_drop` (its `gltf_writer.py` reverts the normals fix).

## Prepared, Not Live / Uncommitted

- **Waterfall depth fix (4 uncommitted files in `SynaptixClient/godot/`):** `shaders/{rf_realistic_water_body.gdshaderinc,rf_realistic_water.gdshader,rf_water_receiver.gdshader}` + `scripts/world/map/map_loader.gd` — validated (`test_depth.py` PASS, `test_pipeline.py` `37/37 OK`), pending Astra sign-off + owner commit yes.
- **Held packages (`DO NOT INSTALL`):** `wave16` (`[T7-3]`), `arrival_fix` (`[T7-5]`), `weapon_fx_w2` & VFX round 4 (`D-010`, Astra review).
- Remaster of `neutralB`: audit and plan only, no start without the owner's yes.
