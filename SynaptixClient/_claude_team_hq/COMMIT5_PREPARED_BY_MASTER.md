# Prepared Commit 5 (Numbers 43–74) — READY FOR OWNER YES (NOT COMMITTED)

Prepared by Synaptix Master on `2027-01-01 22:50 WIB` (Task D of `HANDOFF_TO_MASTER_2027-01-01.md`).
- **Pre-commit check:** `SynaptixZoneServer/bins/zs-bot` `cargo test` **5/5 PASS** (`4.18s`), `tools/test_*.py` **19/19 PASS**.
- **Warning:** This commit touches `SynaptixClient/gdext/crates/synaptix-protocol/**`, so **pushing** to `origin/main` triggers CI to build & restart live `rfo-zoned`. Commit and push each require explicit owner approval.

## Suggested Commit Message

```text
feat(client): map transitions, character body/roster, friends, trade, skills/buffs and UI waves 5-15 (drops 43-74)
```

## Exact Paths to Stage (Client Code & Team Docs Only)

- `SynaptixClient/gdext/crates/` (modified `lib.rs`, `adapter.rs`, `items.rs`, `lib.rs`, `packets.rs`; new `synaptix-gdext/src/party.rs`, `synaptix-protocol/src/{character.rs,party.rs,players.rs,systems/}`)
- `SynaptixClient/godot/scripts/` (all modified & new scripts incl. `core/data_text.gd`, `core/layers/`, `core/stores/`, `player/equipment/{character_builder,character_roster}.gd`, `ui/{chat_guard,map_marks,map_transition,party_card,player_menu,text,window_register}.gd`, `ui/{items,lang,social,themes}/`, `ui/windows/{friends_window,help_window,trade_window}.gd`)
- `SynaptixClient/godot/shaders/ui_grade_edge.gdshader`
- `SynaptixClient/godot/data/{combat_ranges.json,body_models.json,loading_pictures.json,text/}`
- `SynaptixClient/tools/build_combat_ranges.py`
- `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`
- `SynaptixClient/_claude_team_hq/{CONTRACT_F1_F2,FULL_GAME_PLAN,HANDOFF_TO_MASTER_2027-01-01,NOTE_FOR_MASTER,PROMPT_FOR_MASTER_WAVE13_INSTALL,PROPOSAL_T7-4_split_and_testdb,REQUESTS_MAIN_DEV,REQUESTS_TRACK_8,SYSTEM_MATRIX,TEST_WORLD,UI_INVENTORY,COMMIT5_PREPARED_BY_MASTER}.md` and `SynaptixClient/_claude_team_hq/matrix/`

## Strictly Excluded

- `SynaptixClient/godot/assets/`, all `_backups/`, `*.log`, `live_test_*/`, `godot.lock/`, `godot.lock.done/`, `weapon_grip_no_stances.png`, `zoneserver.test.toml`, `ab2.sh`
- All uncommitted changes in `SynaptixGuard/`, `SynaptixStudio/`, `SynaptixLauncher/`, `SynaptixZoneServer/`, `.gitignore`, `.gitattributes`
