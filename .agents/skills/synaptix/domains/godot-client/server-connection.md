---
owner: godot-client
status: verified
last_verified_commit: ed8b77c
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/gdext/crates/synaptix-protocol/src/adapter.rs
  - SynaptixClient/gdext/crates/synaptix-protocol/src/netlog.rs
  - SynaptixClient/godot/scripts/core/client_session.gd
  - SynaptixClient/godot/scripts/core/main_client.gd
  - SynaptixClient/_claude_core_drop/wave1c/EVENTS_FOR_UI.md
---

# Godot Client — Connection to the Server

Each line says how far it is proven: **live** = seen on the live server, **fake** = only against a fake zone server on the owner's laptop.

## Start and login

- **Player path:** launcher → client program with the one argument `start` → `System\DefaultSet.tmp` beside the program → character screen. The client stops there; only `--auto-enter` enters by itself (**live**).
- `DefaultSet.tmp` holds session keys. Never open, print, copy, or start a test with it. Canonical replacement is Track 2's stdin JSON handoff (`synaptix.launch_handoff` v1, `cabb83d`; see [../../state/decisions.md](../../state/decisions.md) **T-001** & **D-001**, [../../contracts/guard-launcher/launch-and-injection.md](../../contracts/guard-launcher/launch-and-injection.md)).
- A problem on this path opens the login window with a message to start again from the launcher (missing/unusable file, old session, no answer in 15 s, licence).
- **One race per account** is a server rule. A second race needs an empty account; it is not a client fault.
- Only the owner types passwords. No session connects to the live server by itself. `--dev-mock-license` needs the owner's yes each time.

## Movement, maps, gates

- The server echoes the own movement (`[4, 4]`, `[4, 20]`). `adapter.rs` drops a motion whose serial is the own world serial from `[1, 15]`; without that the player wears a capsule (**live**). Monster motion `[4, 5]` is never dropped.
- Send `[3, 1]` only after the map is loaded: first entry, after a gate, and after revival on another map. A send before that is refused.
- Gate numbers come from the server's `-[PORTAL].dat` (`core/server_portals.gd`; 95 of 98 match, 3 in `Dungeon00` have none, so that map has no gate).
- `*_environment.json` stores the **centre of the server's gate box**, not the floor. `portal_manager.gd` puts the gate on the floor below or above it. `min_level`/`use_race` in those files have shifted columns ("level 110" is the race code `00110`): read the server table instead.
- One gate per spot with all destinations; travel only after a choice. The player is held from the choice to the arrival (**fake**).

## Combat, vitals, death, loot

- On a server the client never changes HP/FP/SP by itself. Vitals come only from the server; maximum vitals in `[11, 3]` are 32 bit. EXP bar is `[11, 4]`.
- The normal attack repeats; refusals `[5, 6]` go to the chat (**fake**).
- Death: `[11, 14]` to 0, then `[3, 23]`. Movement and attacks stop, the body lies down, the Death window revives (**fake**). The `Death` animation waits for the converter change.
- Loot (`world/loot_director.gd`): name on the ground, click or `X` (`Ctrl+X` in chat mode, **D-006** / package #42). Stackables take a new bag slot (**fake**).
- Item names: `godot/assets/generated/item_names_server.json` by **server table + row**. Until it exists the client shows `Item 13-0`. Never look a name up by item code or in the old model index.

## Data widths shared with Track 8

- The client decodes `[5, 7/8/9]` and `[11, 2/3/14]`. A width change on either side must be made on both and tested before deployment.
- `synaptix-protocol` is also compiled by `SynaptixZoneServer/bins/zs-bot`.

## Game masters

- `ClientSession.is_gm_account()` uses the grade in `[1, 2]`, else a login name beginning with `!`. **This only shows or hides tools; the server decides.** `%` commands are refused for grade 0.
- Known commands: `core/gm_commands.gd` (`GmCommands.LIST`, field `risky` asks first). `%matchless` / `%nomatchless` are now implemented in ZoneServer (`fb9aafa`, deployed with `94b1308`).

## Logs and tests

- `%APPDATA%\Reforged Faith Online\logs\synaptix_net.log` in the player build, `%APPDATA%\Godot\app_userdata\Reforged Faith Online\logs\` in the development client. No account names, passwords, or keys are written.
- Order of proof: `cargo test` → fake zone server → owner's live test through the launcher. Signal names for UI work: `_claude_core_drop/wave1c/EVENTS_FOR_UI.md`.

## Still missing

Crafting/Combine, Chip War HUD/Patriarch/Vote, Cash Shop (`[57, *]`), live GUI visual pass (720p/1080p), `PUBLIC_HOST` in `ui/server_address.gd`. (**10/10 core gameplay systems complete & PG 17 E2E verified, uncommitted:** `systems/{store(12),trunk(34),auction(30),post(58),guild(27),quest(24),mau(23),animus(22),mining(14),tower_trap(17)}.rs` + `Systems::init_event` (`MSG_TYPE = 3` subs `12/14/15/18/19/21/26/27/29/35/57/208/213`); `client_session.gd` inherits `tower_trap -> mining -> animus -> mau -> quest -> guild -> post -> auction -> trunk -> store -> skills`; `window_register.gd` exposes all 10 windows to `"player"` with zero sample data; `scenario_systems14.gd` `33/33` PASS.)
