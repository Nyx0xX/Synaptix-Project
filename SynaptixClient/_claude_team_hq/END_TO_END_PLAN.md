# Track 7 end-to-end plan: from today's client to the first player test

Written by [T7-0] Client Lead, 2026-12-31. **Approved: the owner answered "Ya, semua" to D1 to D6 on 2026-12-31.** Rules: `TEAM_RULES.md`. Current tasks: `WAVE_1.md`.

## 1. Decisions for the owner

| # | Question | My recommendation |
|---|---|---|
| D1 | Approve the team and the file ownership in section 3, and start one new session, [T7-5]? | **Yes** |
| D2 | Make [T7-4] the only writer of `SynaptixClient/gdext/`? The server developer has edited it too, and most online blockers are in it. | **Yes** |
| D3 | Limit the first player test to the core loop: log in, create a character, walk, fight, loot, use the bag, chat, party? Guild, mail, auction, crafting, MAU, animus and dungeons follow in later rounds. | **Yes** |
| D4 | Allow [T7-4] to start and stop a local login server and `synaptix-zoned` for tests, with test accounts only? The owner types the password. | **Yes** |
| D5 | Ask Synaptix Master to put the client code (not the 6.6 GB of assets) under git before wave 1? Today none of it is tracked, so a wrong overwrite can only be repaired from drop backups. | **Yes** |
| D6 | Remaster maps in parallel, starting with `neutralB`, without making the first player test wait for them? | **Yes** |

These yeses do not cover live installs. Each install still gets its own yes/no question.

## 2. Where we really are

Checked on disk today. Four points differ from the brief:

| Brief | Found |
|---|---|
| 13 live drops | **25 live drops.** List and RunIds: `_claude_LAPORAN_UNTUK_DEV.md` |
| Aura, UI round 3, cliffs and Crag Mine walls are held | **All four are live** since 25 December (section 5) |
| EXP, bag, mail and guild need UI wiring | The bridge has functions and decoders for much of this, but **the game calls about 25 of its 133 functions**. About 18 requests also send the wrong bytes |
| 500 full-armour players are a performance problem | True, but there is an earlier gap: **other players are drawn as capsules or simple figures**, not in their armour |

### What blocks a player today

| # | Blocker | Evidence | Owner |
|---|---|---|---|
| B1 | A new player cannot create a character: the bridge has `create_character`, but no screen calls it | `gdext/crates/synaptix-gdext/src/lib.rs:194` | T7-4, T7-3 |
| B2 | Portals are not proven online. The bridge now sends `[3, 1]` by itself after a map change, but right away; the guide says to load the map first. Never tested against a server | `adapter.rs:1584`, `GODOT_CLIENT_GUIDE.md` section 3 | T7-4 |
| B3 | About 18 requests have the wrong layout (trade, auction, combine, mail and others) | `GODOT_CLIENT_GUIDE.md` section 6 | T7-4 |
| B4 | Every force is sent as number 7. The server expects the item serial of the force | Same guide, section 6 | T7-4, T7-2 |
| B5 | Bag, mail, guild and buddies show sample data; EXP, attack and defence are empty | `arsenal_window.gd:70`, `post_window.gd:62`, `guild_roster_window.gd:94` | T7-4, T7-3 |
| B6 | Server weather never reaches the sky: nothing creates the `AtmosphereSyncBridge` node | `atmosphere_sync_bridge.gd` | T7-4 |
| B7 | The client reads sounds, key maps and text tables from `RFO_AoP_415/Client/`, which players will not have | `audio_director.gd:109`, `client_session.gd:243-256, 380`, `keybind_manager.gd:236-240` | T7-2 for sound, T7-5 for the rest |
| B8 | A release build starts, but the first map is silently missing: names in a package are case-sensitive, and `map_catalog.gd` cannot correct them there. Tested on 31 December with a small trial; a candidate fix works in the trial. JSON files are packed without a filter, unlike this plan first said | `_claude_release_drop/wave1/REPORT.md` | T7-1, T7-5 |
| B9 | The login screen starts with `127.0.0.1` | `login_lobby_overlay.gd:78` | T7-3 |

The server side is ahead of the client: Track 8 reports `56b51c7` live, and its automatic checklist shows 103 pass, 0 fail and 9 that need human eyes. The full 25-drop client has not been played against a server.

## 3. Team and file ownership

Five specialists. The fifth is needed because a release build and visible player armour are both blockers and fit nobody else. A sixth would only wait: this laptop runs one Godot at a time.

| Session | Today's name | Mission |
|---|---|---|
| **[T7-0] Client Lead** | This session | Plan, file locks, drop review, install order, owner questions |
| **[T7-1] Remaster 4K - Maps** | Remaster 4K map: plan first | Map remasters, sky and world surfaces, collision notes for Track 8 |
| **[T7-2] Remaster 4K - VFX & Audio** | Remaster 4K efek: skill, force, buff, aura | Effects, auras, sound bundle and mix. Also reviews and installs Astra's work |
| **[T7-3] UI/UX - Design & Windows** | Redesign UI | All screens and windows, input keys, themes |
| **[T7-4] Client Core - Wiring & E2E** | Dunia asli tahap 1: login, NPC, monster | Bridge, server events, game loop, end-to-end tests |
| **[T7-5] Characters, Perf & Release** | New, after D1 | Release build, other players in armour, crowds, graphics presets |

### Who may write what

Paths are inside `SynaptixClient/`. If two rows match, the **longer path wins**. Every script, scene and shader has exactly one owner.

<!-- owners:start -->
| Path | Owner |
|---|---|
| `godot/scripts/world/map/` | T7-1 |
| `godot/scripts/world/atmosphere/` | T7-1 |
| `godot/shaders/` | T7-1 |
| `godot/scripts/vfx/` | T7-2 |
| `godot/scripts/audio/` | T7-2 |
| `godot/scripts/world/scene_tape/` | T7-2 |
| `godot/scripts/world/monster_aura_fx.gd` | T7-2 |
| `godot/shaders/vfx/` | T7-2 |
| `godot/shaders/rf_vfx_circle_feather.gdshader` | T7-2 |
| `godot/shaders/rf_air_burst_ring.gdshader` | T7-2 |
| `godot/shaders/rf_blade_trail.gdshader` | T7-2 |
| `godot/scripts/ui/` | T7-3 |
| `godot/scenes/ui/` | T7-3 |
| `godot/scripts/core/keybind_manager.gd` | T7-3 |
| `godot/shaders/ui_` | T7-3 |
| `godot/shaders/hud_` | T7-3 |
| `gdext/` | T7-4 |
| `godot/scripts/core/` | T7-4 |
| `godot/scripts/world/` | T7-4 |
| `godot/scripts/player/` | T7-4 |
| `godot/scenes/main/` | T7-4 |
| `godot/scripts/player/equipment/` | T7-5 |
| `godot/scripts/player/animation/` | T7-5 |
| `godot/scripts/world/live_actor_director.gd` | T7-5 |
| `godot/scripts/world/chip_war_crowd_manager.gd` | T7-5 |
| `godot/scripts/core/graphics_settings.gd` | T7-5 |
| `godot/scripts/core/corpus_catalog.gd` | T7-5 |
| `godot/shaders/chip_war_crowd_instanced.gdshader` | T7-5 |
| `godot/shaders/rf_talic_glow_overlay.gdshader` | T7-5 |
| `godot/shaders/talic_resonance_pbr.gdshader` | T7-5 |
| `godot/project.godot` | T7-5 |
| `godot/export_presets.cfg` | T7-5 |
| `godot/synaptix_client.gdextension` | T7-5 |
| `tools/` | T7-5 |
<!-- owners:end -->

| Asset folder in `godot/assets/` | Owner |
|---|---|
| `custom_4k/maps/`, `generated/maps/`, `atmosphere/` | T7-1 |
| `custom_4k/vfx/`, `generated/vfx/`, `generated/effects*.json`, `generated/audio_manifest.json`, new audio folder | T7-2 |
| `ui_kit/`, `ui_fx/`, `generated/sprites/` | T7-3 |
| Everything else in `generated/` | T7-5 |

### Working rules
1. Specialists write only in their own drop folder. **Nothing goes live without [T7-0]'s check and the owner's yes.**
2. If you need a change in somebody else's file, send [T7-0] a short request. The file's owner makes the change.
3. `main_client.gd`, `client_session.gd` and `combat_director.gd` were changed by many drops. Only [T7-4] edits them, always from the live version, and their hashes are checked again just before installing.
4. One Godot at a time. At most three sessions work at once, to protect the laptop and the usage limit.
5. One install at a time, each with a backup and a RunId. The order is: bridge, core, characters, effects and sound, UI, maps.
6. No writes to `RFO_AoP_415/`, `.agents/`, `SynaptixZoneServer/`, live databases or any backup folder. No commit or push. Server problems go to Track 8 as a written request.

## 4. Critical path

**Shortest line to a player test:** correct bridge → create, enter, walk, portal → fight, loot, bag → other players visible → release build on a clean PC → player test.

| Wave | T7-4 Core | T7-5 Characters & Release | T7-3 UI | T7-2 VFX & Audio | T7-1 Maps |
|---|---|---|---|---|---|
| **1. Can enter and move** | Test B2 online, fix B3 and B4. Publish the list of events and fields for the UI. Create `AtmosphereSyncBridge` | Trial release build; list everything missing from it | Character create and delete screen, server address | Move the sounds in use into the project | `neutralB` audit and plan, no Godot |
| **2. Can play** | Combat, loot, bag, equipment, EXP, death and revival, chat, party | Other players in armour, with cheaper models at a distance | Replace sample data in those windows; hide or label windows that have no data | Correct effect for each real force | `neutralB` build |
| **3. Can be handed out** | Full end-to-end run on the live server | Final build, clean-PC test, performance pass | 720p to 4K check, fixes | Sound mix, with the owner listening | `neutralB` install, then `neutralC` |
| **After the first test** | Quests, shop, bank, mail, guild, trade, then the rest | 500-player battles | Gear Sets, Premium (still undecided) | More forces and skills | `neutralA`, `Elan`, `Platform01` |

In wave 1, [T7-4], [T7-5] and [T7-2] start first. [T7-3] takes the next free place once the event list exists. [T7-1] follows when another place is free.

### Can start now, and what waits for Track 8

| Work | Needs Track 8? |
|---|---|
| Release build, sound bundle, screens, armour models, maps | No |
| Bridge fixes | No. The layouts are in `FLOWS.md` and `PACKETS.md` |
| Test of login, movement, combat and loot | A local server is enough (D4) |
| Final end-to-end run | Yes: live server, reachable login address, three test accounts, and the packet mode sent in `[251, 11]` |
| Weather and Chip War sky | Yes: confirm that the live server sends `[251, 1..4]` |
| Collision for a remastered map | Yes, if the map needs it: one `COLLISION_DELTA.md` per map |

## 5. Drops that the brief lists as held

| Drop | On disk today | Recommendation |
|---|---|---|
| Aura (Phase 1) | Live, RunId `20261225_092044` | **Keep.** It has no server trigger yet, so only the demo command shows it. T7-2 and T7-4 connect it after the first test |
| UI round 3 | Live, RunId `20261225_093156` | **Keep** |
| Crag Mine cliffs | Live, RunId `20261225_094044` | **Keep.** Performance after all later drops has not been measured |
| Crag Mine gate walls | Live, RunId `20261225_063041`; server side included | **Keep.** The server bot passes all 10 gates in both directions |

Nothing is waiting to be installed. In the 12 packages I compared, no script, scene or shader is missing from the live client. Files that differ were changed again by later packages.

**Hold:** gate sills, the group C tunnel fence, Gear Sets and Premium. The owner has not decided on them.

**Rollback order for everything:** 25, 24, 23, 21, 20, 19, 18, 17, 15, 14, 13, 12, 11, 9, 8, 7, 6, 16, 10, 5, 4, 2, 1. Number 3 stands alone. Number 22 (bridge) can only go after 23. The numbers are those of `_claude_LAPORAN_UNTUK_DEV.md`.

## 6. Ready for the first player test when

All of these pass with the **release build**, against the **live server**, on a PC that has no `RFO_AoP_415` folder:

**Start and login**
- [ ] The game starts, with sound, and without missing files in the log.
- [ ] Log in, choose the world, create a character of each race, delete one, log in again.
- [ ] A wrong password and a server that is offline each give a clear message.

**World**
- [ ] The character stands on the map and place that the server gives.
- [ ] Walk, run, jump and take a portal there and back, with no permanent refusal.
- [ ] Time and weather are the same for two players.
- [ ] All 10 Crag Mine gates and the bridge can be crossed.

**Playing**
- [ ] Attack, skill and force work, with the correct effect also visible to another player.
- [ ] Kill a monster, pick up loot, see it in the bag, equip it; EXP, attack and defence change.
- [ ] Die, revive, relog: level, items, money and place are kept.
- [ ] Chat and party work between two players, who see each other in their armour.
- [ ] No window shows sample data as if it were real.

**Quality**
- [ ] One hour of play by three accounts, without a crash or a lost connection.
- [ ] On the AMD laptop at 1080p: 60 FPS on LOW, and at least 30 FPS on HIGH, with 30 players on screen.
- [ ] Every screen is readable at 720p, 1080p and 4K.
- [ ] No old publisher name appears anywhere.

The FPS limits are my proposal. "HIGH never costs more than Classic" stays a goal, not a condition: the last measurements missed it by 1.7 to 3.3 ms in four scenes.

## 7. Risks

| Risk | What we do |
|---|---|
| The release build may reveal more missing files than B7 and B8 | Trial build in wave 1, not at the end |
| Drive D: has 34 GB free after the server build folder was cleaned on 31 December. A full release build needs about 17 GB. The Crag Mine remaster takes 0.8 GB live, plus 1.1 GB of working files | Check free space before each map and each build. Stop below 8 GB and ask the owner. Nothing is deleted without a yes |
| 100 players in full armour already cost about 30 ms of processor time per frame | T7-5 starts with nearby players only; large battles come after the first test |
| Two people editing `gdext` overwrite each other | D2, and a hash check before each install |
| No tests on a dedicated graphics card yet | Ask one player with such a PC to join the first test |
| The package would contain original RF Online art and sound | The owner decides about the rights before it is given to anyone outside the team |

## 8. After the yes
1. Send each session its mission, its files and its wave 1 task.
2. Start [T7-5].
3. Give the owner one short status per wave, plus one yes/no question per install.
