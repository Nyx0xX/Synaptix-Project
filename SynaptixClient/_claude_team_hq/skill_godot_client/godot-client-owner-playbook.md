---
owner: godot-client
status: verified
last_verified_commit: ed8b77c
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/_claude_skill_delta_proposal/USER_PLAYBOOK.md
---

# Track 7 Owner & Session Playbook (`SynaptixClient/`)

Distilled from 38 live packages (`2026-12-23` to `2027-01-01`). Every rule reflects real friction or proven workflow on this machine.

## 1. Working With the Owner (Nyx)

| Topic | Rule |
|---|---|
| Language | Short, plain Bahasa Indonesia to the owner; English for docs, code, and dev briefs |
| Go-ahead | `"Gas"`, `"Lanjut"`, `"Pasang sekarang"` approve **only the thing just asked**. `"Jangan dulu"` / `"sabar dulu"` means stop and do not re-offer |
| Big features | Plan first, build in phases, show proof at each gate |
| Evaluation | **Pictures first** (before/after, same camera, same size; all 3 themes for UI); numbers back up the pictures |
| Aesthetic & icons | AAA quality yet unmistakably RF Online; original RF art first, draw only what is missing; clean line icons (no colored icon packs, no AI slop) |
| UI density | Compact — keep combat visible (radar, quest list, and windows must stay tight) |
| Scalability | Scale effects `LOW → EXTREME` (`LOW` cheap for laptops, `ULTRA`/`EXTREME` allowed to push higher-end GPUs) |
| Player control & naming | Keep toggles/macros/bar rows customizable; use only **Reforged Faith Online** and **Synaptix** (never old publisher names) |
| Who checks | The lead does not investigate; findings go to the session that owns the files, and the lead reports the result |
| Low-end vs. high-end | `ULTRA` and `EXTREME` never lose quality for the test laptop |
| Converter | Changes go to the main client dev first; that dev converts, never over the remaster |
| Live tests | The owner tests through launcher → client → live server and types the password; no mock server for the owner |
| Tools for GMs | Anything a player should not use is hidden for players, not greyed out |
| Honesty & handover | Label untested items and sample/missing data openly; keep `_claude_LAPORAN_UNTUK_DEV.md` current (files, RunId, undo order, open items) |

## 2. Parallel Sessions & File Ownership

- **One session per area** (map, VFX, UI) with its own `_claude_<topic>_drop/`. A coordinator directs, verifies hashes/diffs/live client, and maintains the handover report without editing feature drop folders.
- **One writer per live file per round.** High-contention shared files (`godot/scripts/`): `core/client_session.gd`, `core/main_client.gd`, `ui/graphics_settings_panel.gd`, `ui/hud_shell.gd`, `world/map/map_loader.gd`, `world/map/portal_manager.gd`, `world/combat_director.gd`, `core/graphics_settings.gd`, and the two `gdext` DLLs.
- **Rebase, never force:** when two staged drops touch one file, install one, then rebase, re-hash, and re-test the other.
- **Subagents:** best for read-only audits, independent reviews, or isolated components with an exact output dir and read-only boundary list. Never trust a report without checking hashes, diff, or live runtime.

## 3. Drop Folder & Installer Standard

```text
_claude_<topic>_drop/
  godot/...                 changed files matching live paths
  APPLY_MANIFEST.json       rel_path, action, drop_sha256, live_baseline_sha256 (null = new)
  VERIFY_AND_APPLY.ps1      -DryRun | -Apply | -Rollback -RunId <id>
  REPORT.md / STATUS.md     state, changes, tests, untested, limits, undo order
  build/  tests/  qa/       sources, checks, screenshots
  _backups/<RunId>/         created on install; never delete
```

1. Refuse to run while Godot/game runs (match exact exe names so a login server is never mistaken for the game).
2. Stop if any live file hash differs from `live_baseline_sha256`, naming the file.
3. Back up → copy → hash-check → import/boot/test; any **new** failure rolls everything back (record pre-existing failures).
4. Rollback must stop on files edited after install (use map/walls/effects installers as template, not overwriting sky/UI scripts).
5. Delete created files, `.uid` files, and empty dirs on rollback.
6. Rehearse on a safe copy: apply, idempotent re-apply, rollback, forced failure, and post-install external edit.

## 4. Safe Linked Test Copies & Single-Godot Rule

- Copy `scenes/`, `scripts/`, `shaders/`, `project.godot`; junction big asset dirs + `.godot/imported` (template: `_claude_ui_redesign_concept_drop/phase1_windows/build/make_copy.ps1`). Put copies on `D:` (`C:` is small) with isolated `APPDATA`.
- **Never run `--import` or `--editor` in a linked copy** (corrupts live import cache).
- **Never delete recursively through junctions** — remove junctions first (`cmd /c rmdir <link>`), then delete the copy dir.
- **One Godot at a time** for timing and installs; kill only processes you launched:
  `Get-Process | Where-Object { $_.ProcessName -match '^(godot|ReforgedFaithOnline|RF_Online)' }`
- Logic tests use `--headless`; shader/visual tests need a windowed run (off-screen, low priority, `--audio-driver Dummy`).

## 5. AMD iGPU Profiling (1080p)

1. Same scene, camera, viewport, preset, frozen time of day; close other apps.
2. Alternate old vs new **inside one run** every few frames across multiple rounds (template: `_claude_map_remaster_resources_drop/tests/audit_ab.gd`).
3. Measure the baseline **twice** — the delta between them is the noise floor (~1 ms, spikes to 3 ms).
4. Report median / p20 in **ms** (never FPS) alongside both controls; compute gain from the faster baseline.
5. Discard runs with another Godot open, zero GPU timing, or missing textures; never extrapolate iGPU numbers to dedicated GPUs.

## 6. Gate Checklist Before Declaring Done

- **Baseline:** live files re-read today + hashes in manifest.
- **Visual & Logic:** before/after screenshots (`v0`/`v1`/`v2`, 16:9 + 4:3 for UI); own tests + `tools/test_*.py` + all 53 maps (when touching map/sky); `tools/test_normals.py` PASS.
- **Collision & Cost:** identical triangles or `COLLISION_DELTA.md` + server edit; section 5 timings for touched presets.
- **Install & Post-check:** dry-run clean, rollback rehearsed, explicit owner yes, live hashes verified, clean boot log, visual check in real client, report updated.

## 7. Short Brief Template for New Sessions

```text
Goal: <what the player will see>
Read first: <report, plan, live files>. Re-read live files from disk.
Your folder: _claude_<topic>_drop/. Do not edit: <files and folders>.
Shared files: <file> is also edited by <session>. Coordinate first.
Original data: <source>. Never invent missing values; ask.
Levels: Low to Extreme, with a budget/cap for each.
Show the owner: <screenshots> at <gate>. Stop there.
Done when: <checks>. No commit. No live install without explicit owner yes.
Report: changed files, tests, not tested, undo order. SKILL DELTA or NONE.
```
