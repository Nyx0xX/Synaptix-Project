---
owner: godot-client
status: verified
last_verified_commit: ed8b77c
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/README.md
  - SynaptixClient/.gitignore
  - SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md
  - SynaptixClient/_claude_team_hq/TEAM_RULES.md
---

# Godot Client — Architecture & Split Workflow (`ReforgedFaithOnline.exe`)

Track 7 owns `SynaptixClient/` — the clean-room next-generation **RF Online AoP 4.15** client built on **Godot 4.8 Stable (MIT)** + **Rust `gdext` (`GDExtension`)**, superseding Track 5 (`03. Rebuild` C++20/D3D11, now **FROZEN / READ-ONLY REFERENCE**).

## Division of Labor (Owner-Approved 2026-12-31 and 2027-01-01)

| Who | Owns |
|---|---|
| **[T7-0] Client Lead** | Plan, file locks, install order, owner questions, `_claude_LAPORAN_UNTUK_DEV.md` |
| **[T7-1] Maps** | `world/map/`, gates, water and lava, Crag Mine kit |
| **[T7-2] VFX & Audio** | `vfx/`, `audio/`, sky shaders on request, review of Astra's effects |
| **[T7-3] UI/UX** | `ui/`, windows, keys, GM panel |
| **[T7-4] Client Core** | `gdext/`, `core/`, combat, death, loot, tests with the fake server |
| **[T7-5] Characters & Release** | Actors, converter proposals, exports |
| **Main client dev (`Antigravity Track 7`)** | Reviews and applies every change to `tools/`, runs conversions |
| **Synaptix Master** | The only one who commits, pushes, and edits `.agents/` |

- Each session writes only in its own `_claude_<area>_drop/`. Live installs need the owner's yes **for that install**. Rules: `SynaptixClient/_claude_team_hq/TEAM_RULES.md`.
- Read-only references: `Tools/Client_RE_MCP/` (`http://127.0.0.1:13339/mcp`) and `Tools/ZoneServer_RE_MCP/` (`http://127.0.0.1:13338/mcp`).

## Target Architecture (Path C — Phased Hybrid)

- **Godot 4.8 Stable (MIT):** Forward+/Vulkan (or D3D12) 4K PBR rendering, `StreamedTexture2D` VRAM streaming, native `Trail3D` weapon/skill ribbons, Makima skeletal interpolation, allocation-free physics queries, and native `Control` HUD.
- **Rust `gdext` (`SynaptixClient/gdext/`):** Off-thread raw TCP socket + AoP 4.15 framing/XOR/AES-192-CBC crypto, `DefaultSet.tmp` bootstrap, `.edf` DataTable loader, and `SynaptixLicense v1` integration behind a clean protocol adapter interface (connects to live `SynaptixAuthServer` + `ZoneServer 4.15` first; future clean-room Rust `ZoneServer` swaps in cleanly).
- **Offline Asset Pipeline (`SynaptixClient/tools/`):** Batch-converts legacy RF 4.15 maps/characters/animations/sprites (`.bsp`/`.r3m`, `.msh`, `.bn`, `.ani`, `.dds`, `.spr`) into Godot-ready `.glb` + WebP / `StreamedTexture2D` under gitignored `converted_assets/`.

## Atmosphere & World Surface Contracts

- **Single writer:** in Procedural mode only `godot/scripts/world/atmosphere/atmosphere_director.gd` writes sun, `Environment`, and atmosphere shader globals. Other scripts call it via group `atmosphere`.
- **Server entry points:** `apply_server_snapshot(snapshot)` (`version: 1`), `set_world_time(day_fraction, day_length_sec, slew)`, `set_weather_state(state_id, intensity, transition_sec)`, `set_chip_war_phase(phase, progress, winner_faction)`.
- **Priority:** Chip War > server weather > manual `%weather` > biome schedule (sealed-map rules always win). `%sky`, `%time`, `%tod`, `%weather` are local only.
- **Sync status:** `main_client.gd` creates `AtmosphereSyncBridge` and sends `[251, 10]` after each map load. Weather was seen on the live server on 2026-12-31. Players cannot change sky or weather; only a GM can open that panel.
- **Steam & mist:** `fog_vents.gd` caps per preset are `0 / 4 / 8 / 12 / 16` (`Presets.FOG_VENTS`); off in Classic, sealed maps, and Smart Mode (`FogVolume` only on `ULTRA`/`EXTREME`).
- **Baked data:** `assets/atmosphere/water_waves.res` and `lava_crust.res`; water ripples use uniform `ripple_now` (never shader `TIME`).

## Remastered Map Kits (`assets/custom_4k/maps/<map>/`)

- **Kit layout:** `remaster.json` (`format: 1`), `<map>.scn`, `lightmap.res`, texture arrays in `low/` (`LOW`/`MEDIUM`), `high/` (`HIGH`), and `ultra/` (`ULTRA`/`EXTREME`). `map_remaster.gd` falls back to the converted map on missing files or unknown format; tier swaps apply on next map load.
- **Source of truth:** entities, sky, and portals still load from `assets/generated/maps/`. Never rebuild or re-import `resources.glb` or `resources_environment.json` (kit hashes are checked only by the installer, not at runtime).
- **SSAO & layers:** `graphics_settings.gd` disables SSAO on `HIGH` for remastered maps and on all presets during Smart Mode Chip War. Render layers: `1 << 18` closed halls (no sun), `1 << 17` rest of kit.
- **Collision handoff to Track 8:** collision changes ship `COLLISION_DELTA.md`. Wall edits update `godot/scripts/world/map/wall_edits.gd` and `SynaptixZoneServer/crates/zs-world/src/wall_edits.rs` **together** or not at all (one-sided edits cause server pullbacks).
- **Debug spots:** `F11` lists 40 Crag Mine spots + coordinate box (`map_spots.gd`), `Shift+F11` jumps next (debug builds only; online non-GM jumps > 10 m get pulled back).

## UI Kit, Themes & Input Bindings

- **New windows:** build with `godot/scripts/ui/kit/rf_kit.gd` (`Kit.window()`, `Kit.theme()`) plus `rf_slot.gd`, `rf_bar.gd`, `rf_switch.gd`. No local styleboxes or raw hexes — query `Kit.c(role)`. Window shapes stay identical across `v0`/`v1`/`v2`.
- **Glass:** `ui_blur_effect.gd` renders one blurred copy per frame shared by all panels. Never add `hint_screen_texture` to a panel shader.
- **Color roles:** `value_gold` for currency, VIP, and tier badges. `accent_gold` is a legacy alias following the active UI accent (brushed silver in `v0`). Race color via `ThemeManager.get_active_accent(Scope.RACE)` is for **player identity marks only** in the in-game HUD.
- **Sharp text:** the UI is drawn 1:1 for windows of 88 to 108% of the design size (`theme_manager.gd`). `ui/world_text.gd` draws every world `Label3D` as flat 2D text; new world labels need nothing extra.
- **Menu (two rows of 7):** Character, Inventory, Skills and forces, Animus deck, Party/guild/buddies, Chat, Post / Quest journal, Relic collection, Macro and auto-potion, Radar and quest list, Settings, Support, Exit. Exit asks: character selection or quit.
- **GM only:** GM panel, sky and weather, Travel map, Asset browser, race/sex and gear preview (`ui/gm_gate.gd`). They are hidden, not greyed out; the weather picture at the radar looks normal but takes no click.
- **Keys are built in** (`keybind_manager.gd`, no `KeyMap*.dat`): `R` radar, `M` large radar, `N` walk/run, `Ctrl+N` post, `Ctrl+X` pick up. There is no screen to rebind one key.
- **Hotkeys & local links:** `1–0`, `F1–F10`, `Alt+1–Alt+0` are quickbar rows 1–3; `K` opens Link Board (`user://link_board.cfg`, local per character). Theme cycling moved from `F10` to **`Ctrl+Shift+F10`** (or Settings). Developer keys `Ctrl+Shift+F2–F10` require a debug build or developer panel; body, upgrade, and weapon preview are GM only.

## Read-Only Upstream References (Never Mutate)

- **4 Aether HolyBooks:** `.aether/Specs/{Engine,World & Map,Assets,UI}/` (verified formats, RVAs, 494 UI classes, 126 windows).
- **Existing Rust Asset Parsers:** `SynaptixStudio/crates/{synaptix-parser,synaptix-sprite}/` (reuse `.edf`/`.spr`/`.bsp`/`.msh` format knowledge).
- **Wire Protocol & Auth:** `SynaptixAuthServer/crates/`, `SynaptixLauncher/src-tauri/` (`NextGenX64` spawn), `SynaptixGuard/src/shared/protocol/`, and frozen Track 5 (`03. Rebuild/{src,docs}/`).
- **Layered Brand Themes:** [../../governance/ui-craft/INDEX.md](../../governance/ui-craft/INDEX.md) (`v0` base, `v1 Ether of Heaven`, `v2 Cauldron of Ash`, spinning Ether Crest, 1080p/1440p/4K scaling).
- **Official Engine & Rust `gdext` Docs (Verify APIs — Never Guess 4.3/4.4 Syntax):**
  - Godot 4.8 Stable: `https://github.com/godotengine/godot-docs/tree/4.8` / `https://docs.godotengine.org/en/4.8/`
  - Godot `master`: `https://github.com/godotengine/godot-docs/tree/master`
  - Rust `gdext` Book: `https://godot-rust.github.io/book/`
