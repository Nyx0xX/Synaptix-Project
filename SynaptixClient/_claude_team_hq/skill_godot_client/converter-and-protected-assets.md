---
owner: godot-client
status: verified
last_verified_commit: ed8b77c
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/tools/convert_rf_assets.py
  - SynaptixClient/tools/convert_rf_corpus.py
  - SynaptixClient/_claude_team_hq/PROMPT_FOR_MAIN_DEV_CONVERTER.md
  - SynaptixClient/_claude_team_hq/WAVE_2_CONVERTER.md
---

# Godot Client — Converter & Protected Assets

## Who changes the converter (owner, 2027-01-01)

1. A Claude session finds a fault, prepares a patch and a test, and writes it into `_claude_team_hq/PROMPT_FOR_MAIN_DEV_CONVERTER.md`.
2. The **main client dev** reviews it, applies it to `tools/`, and runs the conversion.
3. A fault in generated data is fixed **in the converter**, never by hand in the output. Only the files concerned are made again.

## Never overwrite

- `godot/assets/generated/maps/resources.glb` and `resources_environment.json` (Crag Mine remaster).
- The 1,295 files in `_claude_release_drop/converter_handover/protected_generated.json`: 1,189 GLBs of the normals fix, Crag Mine kit, sounds, atmosphere, effects, UI resources, `actor_index.json`, `skill_force.json`.
- It is **not** verified that the converter reproduces the repaired GLBs, so do not convert them again.
- `godot/assets/` is not in Git. It exists on the owner's laptop only.

Check before and after every conversion (from `SynaptixClient/`):

```powershell
python -B _claude_release_drop\converter_handover\check_generated.py
```

Expected: `checked 1295 files, 0 changed or missing`.

## Do not run on the live assets

- `--convert-all-maps` and the other map batches, `--export-portals-only`, `--convert-armor-presets`, `convert_rf_corpus.py`.
- The guard (`tools/rf_asset_pipeline/protected.py`) refuses to write the two Crag Mine files. It does **not** cover the rest of the protected list; extending it is proposed.
- Convert into a staging folder, compare hashes, then copy only the listed files.

## Applied by the main client dev (2027-01-01)

| Patch | Result |
|---|---|
| 1.1 Guard | Both Crag Mine files are refused in every folder |
| 1.2 `Death` clip | In the five player bodies (there is no hit animation in the originals). Old bodies: `_backups_converter_handover/20270101_old_chars/` |
| 1.3 Item names | `item_names_server.json`, 72,846 names by server table and row. Rebuild it when the server tables change |
| 1.4 Menu test | Follows the new player menu |

A changed GLB needs a Godot import in the live project, and an export after that, before a player sees it.

## Audit by Astra (2026-12-31)

`_claude_converter_audit/AUDIT_REPORT.md` covers seven domains. Only the guard and the item names are confirmed; every other finding is a **claim** until its owner has checked it. Order and owners: `WAVE_2_CONVERTER.md`. `mutant` stays out (no skeleton in the originals).
