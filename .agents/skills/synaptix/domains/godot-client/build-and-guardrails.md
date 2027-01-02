---
owner: godot-client
status: verified
last_verified_commit: 6cab205
last_verified_date: 2027-01-02
source_paths:
  - SynaptixClient/README.md
  - SynaptixClient/.gitignore
  - SynaptixClient/tools/rf_asset_pipeline/gltf_writer.py
  - SynaptixClient/_claude_skill_delta_proposal/SKILL_DELTA_FOR_MASTER.md
---

# Godot Client — Build, Performance & Guardrails

> **Live drops & rollback order:** Open [live-drops-and-rollback.md](./live-drops-and-rollback.md) before editing, rolling back, or re-applying anything in `SynaptixClient/` (74 live packages committed through `1c6f326`; `godot/assets/` has no Git history). Converter work: [converter-and-protected-assets.md](./converter-and-protected-assets.md).

## Toolchain & Build Commands (Windows PowerShell 5.1)

- **Rust toolchain (verified installed):** `rustc 1.96.0` / `cargo 1.96.0` (`x86_64-pc-windows-msvc`).
- **Godot 4.8 Stable (installed):** `D:\Apps\Godot\Godot_v4.8-stable_win64.exe` (GUI Editor) and `D:\Apps\Godot\Godot_v4.8-stable_win64_console.exe` (CLI/headless builds; set `$env:GODOT_BIN = "D:\Apps\Godot\Godot_v4.8-stable_win64_console.exe"`).
- **Rust `gdext` check/test/build & Godot headless import/export:**

```powershell
Set-Location "D:\Coding Zone\Synaptix_Project\SynaptixClient\gdext"
cargo test --workspace; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo build --release; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Set-Location "D:\Coding Zone\Synaptix_Project\SynaptixClient\godot"
& $env:GODOT_BIN --headless --quit --import; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $env:GODOT_BIN --headless --export-release "Windows Desktop" "..\dist\ReforgedFaithOnline.exe"
```

- **One Godot at a time:** `mkdir SynaptixClient/_claude_team_hq/godot.lock` with your name in `owner.txt` before starting it, remove it afterwards. Never close a Godot that you did not start.
- **Current test counts:** `cargo test -p synaptix-protocol` **`94/94`** (`79` unit + `15` integration; `zs-bot` `5/5`); `tools/test_pipeline.py` **`37/37 OK`**, `tools/test_*.py` `19/19`; `lang.json` `728` keys.
- **`MSG_TYPE = 17` dispatch order & typed quest tracker:** In `systems/mod.rs`, `tower_trap::MSG_TYPE if tower_trap::handles(sub)` MUST precede `skills::MSG_TYPE if skills::handles(sub)` (shared `MSG_TYPE = 17`). `journal_window.gd:get_open_quests()` must return typed `Array[Dictionary]` for `radar_frame.gd:refresh_tracker`.

## Verified Asset, Orientation, VFX & Normals Rules (M6–M7 + Drops #2/#3)

- **Map & BGM concordance:** `Platform01` is **Ether Plateau** (`Snd/BGM/Platform01.mp3`); **Crag Mine (Chip War Core)** is `RFO_AoP_415/Client/Map/resources/` (`Snd/BGM/Battle_00.mp3`).
- **Alpha histogram classification (`gltf_writer.py`):** `export_character_to_glb` inspects decoded texture alpha histograms to emit `alphaMode: "BLEND"` (`zero >= 5%` and `mid >= 3%`, e.g. `ISIS_SHIELD.webp`), `alphaMode: "MASK"` (`zero >= 0.5%`, `alphaCutoff = 0.45`, e.g. `ISIS.webp`), or `OPAQUE`.
- **Cross-clip track parity & loop modes:** Pad all character clips (`Idle`, `Walk`, `Run`, `Attack`, `AttackTop`, `AttackBottom`, `Jump`) with identical `(node, path)` tracks (`32` tracks on BM) and set `Animation.LOOP_NONE` on one-shot attack/jump clips.
- **Authentic assets-only & Boss VFX split:** Zero fake procedural glow/rim/halo shaders on stock RF 4.15 models *(exception: Talic `+4..+7` overlay, see below)*. Separate one-shot `spawn` (`monsters/boss_born.glb`, `LOOP_NONE`, auto-hide `1.65s`, `DEPTH_DRAW_DISABLED`) from looping `ambient` boss auras (`force_fire_circle.glb`, `boss_aura_ring.glb`, `force_mcircle.glb` with `BLEND_MODE_ADD` + `DEPTH_DRAW_DISABLED`).
- **Normals & Weapon Material Gate:** Run `python -B tools/test_normals.py` (~12s) after any converter or GLB edit. Weapons keep original RF material at every Talic level; `+4..+7` add `shaders/rf_talic_glow_overlay.gdshader` as `material_overlay` (offhand included; default `+0`).
- **Godot 4.8 orientation & physics invariants:**
  - All `export_character_to_glb` rigs (player, monsters, Animus, MAUs) face Godot **`-Z`** (`atan2(-dir.x, -dir.z)`).
  - Post-warp placement must `await` `2` `physics_frame` ticks before raycasting `SectorStaticCol` trimeshes across the sector's full world `AABB`.
  - `MultiMeshInstance3D` updated in `_process()` must set `physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF`; always call `add_child()` before reading/writing `global_position`.
- **MAU & GuardTower layout:** Bellato MAUs (`Character/Unit/`) assemble 6 modular `.msh` slots (`HELMET`, `UPPER`, `LOWER`, `ARMS`, `SHOULDER`, `BACK`) from `GOUNM.RFS`/`CAUNM.RFS` onto `GOLIATH.bn`/`CATAPULT.bn`; Guard Towers (`Character/GuardTower/`) load single `.msh` + `.bn` + `GTA.RFS`/`GTT.RFS`.

## Godot 4.8 Pitfalls (Verified in Production Drops)

- **Strict typing:** use `var x: Type = ...` (never `:=`) in new GDScript; cast `Dictionary` and `call()` results explicitly (152 older lines still use `:=`).
- **Shader & sky traps:** `const vec3 A` indexed by `A[i]` floods `OpVectorExtractDynamic` (use `const float A[3]`); shader `TIME` drifts & resets at 1h (pass own uniform); sky `TIME`/`LIGHTn_*`/moving `POSITION`/uniform or fog changes re-render the ambient cubemap (animate via shader globals).
- **NaN in shaders:** clamp varyings before `pow()`, `sqrt()`, `log()`, or a division (MSAA extrapolates them; this caused white light balls).
- **Sky jitter (LOW–HIGH):** cloud edges finer than the quarter-size cloud buffer plus a screen-fixed dither. Reduced by about a third on 2027-01-01, not gone.
- **Waterfall receiver shader split (`map_loader.gd:1145`):** Shared body in `shaders/rf_realistic_water_body.gdshaderinc`; `rf_realistic_water.gdshader` (`depth_draw_never`) for `BLEND` water pools vs. `rf_water_receiver.gdshader` (`depth_draw_always`) for opaque `TRANSPARENCY_DISABLED` materials explicitly classified `surface_policy.fluid == "WATER"` (9 materials across 7 maps; `test_depth.py` PASS, `tools/test_pipeline.py` `37/37 OK`; `-0.43..-0.72 ms`, `0` extra VRAM).
- **Rendering quirks:** thin rain vanishes under TAA (check `HIGH`/`ULTRA`); writing `NORMAL` in lava shader double-runs it; mirrored negative-scale two-sided meshes light inverted (bake mirror into mesh); `Texture2DArray` requires a GPU (unavailable in `--headless`); headless skips shader compilation; during map swaps the new map mounts before the old leaves (only the last owner reverts globals).

## Performance Reality (AMD iGPU, 1080p) & Targets

- **Quality rule (owner):** `ULTRA` and `EXTREME` are for dedicated GPUs. Never lower their render scale, effects, or detail for the iGPU laptop. There, only the same picture for less work; cheaper pictures only in lower presets or by the player's choice.
- **Targets:** `>= 120 FPS` standard / `>= 60 FPS` in 300–500 player Crag Mine Chip Wars at 1080p–4K (`RenderingServer`/`MultiMesh`, skeletal LOD/throttling, `StreamedTexture2D`, off-thread Rust `gdext`).
- **Audit on neutralC (AMD iGPU):** cost follows the pixel count, not the draw calls. MEDIUM 720p about 77 FPS, MEDIUM 1080p 38, HIGH 1080p 26, ULTRA 1080p 14 to 18; no crowd, no combat.
- **Measured AMD iGPU reality (report, ~1 ms noise, spikes to 3 ms):** `HIGH` costs `+1.7..+3.3 ms` over Classic in 4 test scenes (target *not met*; plants + SSAO dominate). Crag Mine remaster kit is `1.2..5.4 ms` faster on `HIGH` than the prior map. 500 full-armor characters exceed `1 s/frame` (`33,600` draws, dominated by character rigs). `ULTRA`/`EXTREME` unmeasured on dedicated GPUs.

## Open Client ↔ Server Gaps

- See [server-connection.md](./server-connection.md) for what is proven and what is missing.
- ZoneServer still lacks the invisible Crag Mine bridge floor from `COLLISION_DELTA.md`.
- Skill names exist in two versions (client "Shining Cut", server "Slash": 35 skills, 45 forces). The client keeps its own names; undecided. The PT requirement for forces is invented by the client.
- `SynaptixData/` is the source of `skill_force.json`, but is not in Git.

## Launcher, Licensing & Non-Negotiable Guardrails

- **Launcher & licensing:** [../../contracts/guard-launcher/launch-and-injection.md](../../contracts/guard-launcher/launch-and-injection.md) (`NextGenX64`, 93B `DefaultSet.tmp`, zero DLL injection) and [../../contracts/licensing/INDEX.md](../../contracts/licensing/INDEX.md).
- **Single-Door Deploy Law:** Never write `ReforgedFaithOnline.exe`, `.pck`, `.dll`, or `.edf` directly into `RFO_AoP_415/Client/` (stage in `SynaptixGuard/{content,prebuilt,release}/` + `SynaptixGuard/deploy.bat`).
- **Git & Track Isolation:** Never commit `.godot/`, `target/`, `converted_assets/`, `*.pck`, `*.exe`, or `*.dll`; never edit other tracks or `.agents/skills/synaptix-client-rebuild/`.
