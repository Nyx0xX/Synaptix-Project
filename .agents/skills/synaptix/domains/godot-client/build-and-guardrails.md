---
owner: godot-client
status: verified
last_verified_commit: 6362527
last_verified_date: 2026-12-25
source_paths:
  - SynaptixClient/README.md
  - SynaptixClient/.gitignore
  - SynaptixClient/tools/rf_asset_pipeline/gltf_writer.py
  - SynaptixClient/_claude_skill_delta_proposal/SKILL_DELTA_FOR_MASTER.md
---

# Godot Client — Build, Performance & Guardrails

> **Live drops & rollback order:** Open [live-drops-and-rollback.md](./live-drops-and-rollback.md) before editing, rolling back, or re-applying anything in `SynaptixClient/` (13 live Claude drops, no Git history).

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
- **Rendering quirks:** thin rain vanishes under TAA (check `HIGH`/`ULTRA`); writing `NORMAL` in lava shader double-runs it; mirrored negative-scale two-sided meshes light inverted (bake mirror into mesh); `Texture2DArray` requires a GPU (unavailable in `--headless`); headless skips shader compilation; during map swaps the new map mounts before the old leaves (only the last owner reverts globals).

## Performance Reality (AMD iGPU, 1080p) & Targets

- **Targets:** `>= 120 FPS` standard / `>= 60 FPS` in 300–500 player Crag Mine Chip Wars at 1080p–4K (`RenderingServer`/`MultiMesh`, skeletal LOD/throttling, `StreamedTexture2D`, off-thread Rust `gdext`).
- **Measured AMD iGPU reality (report, ~1 ms noise, spikes to 3 ms):** `HIGH` costs `+1.7..+3.3 ms` over Classic in 4 test scenes (target *not met*; plants + SSAO dominate). Crag Mine remaster kit is `1.2..5.4 ms` faster on `HIGH` than the prior map. 500 full-armor characters exceed `1 s/frame` (`33,600` draws, dominated by character rigs). `ULTRA`/`EXTREME` unmeasured on dedicated GPUs.

## Open Client ↔ Server Gaps

- **Missing UI payloads:** `EXP`, `Attack`, `Defense`, `bag`, `mail`, and `guild` (currently empty or sample data).
- **Atmosphere & collision:** instantiate `AtmosphereSyncBridge` (`[251, 1..4]` live test pending); ZoneServer still lacks the invisible Crag Mine bridge floor from `COLLISION_DELTA.md`.
- **Self-buffs & login version:** `link_store.gd` `_give_slot()` turns every dragged skill into an attack (fix staged in `phase3_upgrade`; client bridge sends `[5, x]`, not native force/skill **`[17, 1/4/7]`** — never stale `type0 = 6`). Client always sends `126455` (`100644` belongs to native `RF_Online_415.bin`; remove remaining legacy publisher label per `phase2b_login_cleanup/PROMPT_DEV_UTAMA.md`).

## Launcher, Licensing & Non-Negotiable Guardrails

- **Launcher & licensing:** [../../contracts/guard-launcher/launch-and-injection.md](../../contracts/guard-launcher/launch-and-injection.md) (`NextGenX64`, 93B `DefaultSet.tmp`, zero DLL injection) and [../../contracts/licensing/INDEX.md](../../contracts/licensing/INDEX.md).
- **Single-Door Deploy Law:** Never write `ReforgedFaithOnline.exe`, `.pck`, `.dll`, or `.edf` directly into `RFO_AoP_415/Client/` (stage in `SynaptixGuard/{content,prebuilt,release}/` + `SynaptixGuard/deploy.bat`).
- **Git & Track Isolation:** Never commit `.godot/`, `target/`, `converted_assets/`, `*.pck`, `*.exe`, or `*.dll`; never edit other tracks or `.agents/skills/synaptix-client-rebuild/`.
