# Wave 1: a player can enter and move

Read `TEAM_RULES.md` first, then `END_TO_END_PLAN.md`. Prepare and test packages; nothing goes live in this step.

## [T7-4] Client Core - Wiring & E2E
Drop folder: `_claude_core_drop/wave1/`. Sources: `SynaptixZoneServer/docs/contract/` (`GODOT_CLIENT_GUIDE.md`, `FLOWS.md`, `PACKETS.md`).

You are now the only writer of `gdext/`. Start from the live files: the server developer changed them on 26 December.

1. **Event contract for the UI, first.** Write `EVENTS_FOR_UI.md`: signal names, fields and types for character list, create and delete result, vitals, EXP, attack and defence, bag, equipment, loot, money, death and revival. [T7-3] waits for this.
2. **Wrong bytes.** Correct the requests in section 6 of the guide, each with a test against the documented layout. Also check the keepalive in section 4.
3. **Portals.** `adapter.rs:1584` sends `[3, 1]` as soon as `[8, 2]` arrives. The guide says to load the map first. Check it against the server code and correct it if needed.
4. **Real forces.** The hotbar always sends `force_id` 7. The server expects the item serial from list `[3, 10]`. Give [T7-2] the way to find the effect of a force.
5. **Weather.** Create the `AtmosphereSyncBridge` node and connect it to the sky.
6. **Lobby calls.** Connect `create_character` and `delete_character` in `client_session.gd`, with answers. [T7-3] makes the screen.
7. **Local test.** The owner allowed starting and stopping a local login server and `synaptix-zoned` with test accounts. Use the existing server program, do not build in `SynaptixZoneServer/`. Stop what you started. Ask the owner to type the password.

Done when: all Rust tests pass, and with the staged client on a local server a character enters, walks, takes a portal there and back, and still walks. If the owner is not there to log in, deliver points 1 to 6 and say that the local test is open.

## [T7-5] Characters, Perf & Release
Drop folder: `_claude_release_drop/wave1/`.

Goal: know exactly what a player's PC would be missing.
1. List every file the scripts open at run time: JSON files, paths outside the project, models loaded from disk instead of as a resource, the `gdext` library. Start with B7 and B8 in the plan. [T7-2] does the sounds; you do everything else.
2. Write a check script that compares this list with what an export would contain.
3. Prepare the corrected `export_presets.cfg`, and move the needed text tables and key maps into the project. Changes to `client_session.gd` or `keybind_manager.gd` go into your report as exact requests to [T7-4] and [T7-3].
4. Test the idea with a **small** trial project: one map, one character, the library. It must start from a folder without `RFO_AoP_415` nearby.
5. Estimate the full package size. **No full export until [T7-0] confirms that there is enough disk space.**
6. Then only a written plan, no code: how other players get their real armour, with cheaper models at a distance. `live_actor_director.gd` and `modular_armor_rig.gd` are yours. Start from the numbers in `_claude_map_remaster_resources_drop/REPORT.md`.

Done when: the small trial starts and runs on its own, the check script lists zero unexplained files, and the armour plan is written.

## [T7-2] Remaster 4K - VFX & Audio
Drop folder: `_claude_audio_drop/wave1/`.

Goal: sound works without `RFO_AoP_415/Client/Snd/`.
1. Find the sounds the client really uses: the scripts, `audio_manifest.json`, and what effects, maps and monsters refer to. The original folder is 1.2 GB; report the size of the used part before copying it.
2. Prepare an audio folder inside `godot/assets/` and change the loader in `scripts/audio/` so that it uses this folder first. The original folder may remain as a fallback in debug builds only.
3. The export must contain the files. Agree on the file format with what [T7-5] finds; write it in your report.
4. Test: with the original folder made unreachable for your test copy (never rename or move the real one), background music, interface, weapon, force and weather sounds all load. List missing ones.
5. Prepare a short listening list for the owner: which sounds to compare, and where.

Done when: the test copy finds every used sound inside the project.

## Waiting
- **[T7-3]** starts when `EVENTS_FOR_UI.md` exists: character create and delete screen, and the server address on the login screen.
- **[T7-1]** starts when one of the three has finished: audit and plan for `neutralB`.
