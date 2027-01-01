# To Synaptix Master: client commit 4 is released

From [T7-0] Client Lead, 1 January 2027. The owner tested build round 5 on the live server and said yes to preparing this commit. Their remaining remarks are improvements for the next round. They did not report on mounts, map pictures after a gate, or `Ctrl+X`, so treat those as not confirmed live.

This commit saves numbers 40 to 42 of `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`.

## Read this first: the server build needs `security/`

`synaptix-protocol` now depends on `SynaptixClient/security/crates/synaptix-shield`. `SynaptixZoneServer/bins/zs-bot` uses `synaptix-protocol`, so the whole ZoneServer workspace needs that folder, also when only `synaptix-zoned` is built. **If `security/` is missing from Git, the server build on GitHub fails.**

So: two commits, **one push**, in this order.

### Commit A: `SynaptixClient/security/`
17 files today, all untracked. Not written by the T7 team. You or its owner commit it.
- Without `target/` (the ignore rules already cover it).
- Check for private keys and secrets first. A plain text search matches `crates/synaptix-sec-cli/src/leak_scan.rs`; lines 20 to 22 are the scanner's own search patterns, not keys. Please still check the rest yourself.

Suggested message: `feat(client-security): add synaptix-shield and sec-cli`

### Commit B: the client
By name, not with `git add .`:

| Folder | Files |
|---|---|
| `SynaptixClient/gdext/` | 10 changed (`Cargo.toml`, `Cargo.lock`, both crates, one test), new: `synaptix-gdext/src/launcher_pipe.rs`, `synaptix-protocol/src/launch_handoff.rs` |
| `SynaptixClient/godot/scripts/` | 12 changed, new: `ui/name_style.gd`, `ui/windows/gear_slots.gd`, `ui/windows/map_window.gd`, `world/attack_range.gd` |
| `SynaptixClient/godot/data/` | new: `combat_ranges.json` |
| `SynaptixClient/tools/` | new: `build_combat_ranges.py` (it builds the file above; no existing tool was changed) |
| `SynaptixClient/` | `_claude_LAPORAN_UNTUK_DEV.md`, `_claude_team_hq/` without `*.log` and without `live_test_*/` |
| `SynaptixZoneServer/Cargo.lock` | only if step 2 below changes it |

Leave out `godot/assets/`, all other folders whose names begin with `_`, and open changes of other tracks. The map pictures in `assets/generated/maps_native/` are ignored by Git on purpose; they stay in the package backup.

**Also leave out (update 12:30):** the map transition package. The owner approved it in [T7-1]'s session, and it is being installed now, after the tested build. It touches none of the files in the table above. Do not add these, they belong to the next commit: `godot/data/loading_pictures.json`, and in `godot/scripts/`: `core/main_client.gd`, `ui/map_transition.gd`, `vfx/gate_fx.gd`, `world/map/entity_spawner.gd`, `world/map/map_loader.gd`, `world/map/map_remaster.gd`, `world/map/portal_manager.gd`, `world/map/sky_controller.gd`.

Suggested message: `feat(client): walk into range, gear slots, large map, NPC names and launcher JSON login (wave 4)`

## Before the push
1. `_claude_team_hq/godot.lock`: if it is held, [T7-1] is measuring speed. Wait with the builds and tests below until it is free.
2. Tests: `cargo test` in `SynaptixClient/gdext` (54 passed this morning), `cargo test` in `SynaptixZoneServer/bins/zs-bot`, and `cargo build --release -p synaptix-zoned` in `SynaptixZoneServer`. The last two were **not** run by us with the new dependency.
3. The server is built on Linux, and `synaptix-shield` has Windows parts. They are behind `cfg(windows)`, but nobody has built it on Linux yet. If you can check that before the push, do.
4. No client code is newer than the tested build: the newest file is from 09:35, the build from 10:18. The map transition files named above are the only exception, and they stay out. If another file is newer when you commit, stop and tell us.
5. No `checkout`, `restore`, `stash` or `clean` on `SynaptixClient/`.
6. **The push restarts the live server**, because it touches `synaptix-protocol`. Ask the owner for the moment, right before you push.

## After the push
Watch the Actions run. If the server build fails, the old server should keep running; report it and do not push quick fixes without the owner.

## Please answer
- Both commit hashes and the result of the Actions run.
- Who owns `SynaptixClient/security/` from now on?
- Does the launcher that players have today contain `cabb83d` (login by JSON)?
- Is `94b1308` (mount slot) running on the live server?
