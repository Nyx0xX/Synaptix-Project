# Task for Astra: read-only audit of the asset converters

## Mission
A thorough, **read-only** engineering and parity audit of the Python converter suite in
`D:\Coding Zone\Synaptix_Project\SynaptixClient\tools\`. These scripts turn the original RF Online 4.15 client
files (`RFO_AoP_415/`) into the assets of our Godot 4.8 client (`SynaptixClient/godot/`). The owner suspects bugs
are still in them. You find and explain them; you do not fix them. **Do not use Blender at all.**

## Hard rules
- No edits in `SynaptixClient/tools/`, `SynaptixClient/godot/`, `RFO_AoP_415/`, `.agents/`,
  `SynaptixZoneServer/` or any `_backups/` folder.
- Write **only** inside `SynaptixClient\_claude_converter_audit\`.
- No `git checkout`, `restore`, `stash`, `clean`, `commit` or `push`. Reading with `status`, `log`, `diff` is fine.
- Never re-export, overwrite or re-import `godot/assets/generated/maps/resources.glb` or
  `resources_environment.json`: they carry later remaster work that an export would destroy.
- Other people work in this folder. Delete only files you made yourself.

## Storage limits (D: has about 18 GB free)
- No copy of the project or of the assets. No batch export. No Godot import or export. No Blender.
- Read files in place; test on small samples, in memory where possible.
- At most **200 MB** of temporary files, all in `_claude_converter_audit\tmp\`. Check the size as you go, and
  remove that folder at the end.
- Stop and report if free space on D: falls below 10 GB.

Before running any script:

```powershell
$env:PYTHONDONTWRITEBYTECODE = "1"; $env:TEMP = "D:\Coding Zone\Synaptix_Project\SynaptixClient\_claude_converter_audit\tmp"; $env:TMP = $env:TEMP
```

## Save quota
- Work in the priority order below (water and item names first).
- Use small scripts that print counts and a few examples. Do not read whole large files: `binary_readers.py`,
  `gltf_writer.py`, `convert_rf_assets.py` and `test_pipeline.py` are 1,500 to 2,700 lines, and an
  `*_environment.json` or `item_names_index.json` printed whole is over 1 MB.
- **Write the report after each domain**, so that a stop loses nothing.

## Scope
- `tools/convert_rf_assets.py`, `convert_rf_corpus.py`, `build_actor_index.py`, `rf_census.py`
- `tools/rf_asset_pipeline/`: `binary_readers.py` and `gltf_writer.py` (they hold our normals fix, which must be
  preserved), `actors`, `geometry`, `bsp_objects`, `collision`, `effects`, `rain`, `audio`, `native_portals`,
  `glb_check`
- every file in `tools/rf_asset_pipeline/corpus/`
- every `tools/test_*.py`

## Already known or solved (do not search for these again)
- **Normals:** a fix is in `binary_readers.py` and `gltf_writer.py` and applied to the assets. Preserve it.
- **Monster rigs:** `bloodvaferrex` and `bloodkingtweezer` are exported and installed. Only `mutant` is open: it was
  left out because no server monster row uses that model and `mutant.msh` is not listed in `Resource.edf`
  (`_claude_release_drop/monsters3/REPORT.md`, with pictures).
- **Letter case of map file names:** some catalogue names differ in case from the files on disk. The client
  handles this in `map_catalog.gd`, and an exported build loads those maps with all textures. It is only worth
  reporting where a converter still writes the wrong case.
- **Release build:** the client was exported and runs without any `RFO_AoP_415` path. The only mention left in
  the package is a `source` note in `map_catalog.json`.
- **Sounds:** 36 sounds are already packaged as `.res` under `godot/assets/audio/` and load in the exported
  client. Audit what `audio.py` still does not cover, not whether these load.

## To root-cause, in this order
1. **Water and waterfalls.** In `neutralC_environment.json` > `surface_policies`,
   `cola_field_048_cora_sea_304` is `face_flags: 96, fluid: "WATER"`, but `water_d03_305` is
   `face_flags: 0, fluid: ""`; look also at `water_d02_front_306` and `water_d03_big_307`. So the fluid seems to
   follow the face flags only. Where does the original keep water and scrolling-texture information, and how are
   both classified on all 53 maps? (Over all maps: 54 `WATER`, 121 `LAVA`, 13,990 empty entries.)
2. **Item names.** `godot/assets/generated/item_names_index.json` (made by `corpus/nditem_names.py`) uses table
   numbers that differ from ZoneServer's, and potions are missing. A first clue, not verified as the cause:
   table 13 is named `potion` in `ITEM_TABLE_CATEGORIES` but is not in `EQUIPMENT_TABLES`, the tables that carry a
   model id. Compare read-only with `RFO_AoP_415/Server/Zoneserver/RF_Bin/script/`. A game inventory needs a
   name for every item by the server's table and item number: say what the minimal change would be.
3. **Monster rigs:** only the `mutant` question above, briefly.
4. **Geometry, normals, UVs, alpha, PBR:** triangle winding, mirrored meshes (negative determinant), T-junction
   welds, lightmap gutters, the choice of OPAQUE / MASK / BLEND, PBR defaults.
5. **Textures, `.spr` atlases, `.EFF`:** missing sub-materials, `.unlocked_dds`, the R5G6B5 colour key, the
   2048 px atlas limit, `chef_index.json` version 2.
6. **`audio.py`**, and what is still missing for a release that does not ship `Client/Snd/`.
7. **Code health:** dead code, duplicates, silent `except Exception: pass`, stale hard-coded values, untested paths.

## Tests
Run each `tools/test_*.py` with `python -B` in PowerShell 5.1, with the variables above set. Before running one,
look at what it writes and calls (`tempfile`, converter functions, output paths). Nobody has measured how much
they write. If a test would write outside the temporary folder, or more than the 200 MB limit, **do not run it**:
name it in the report with the reason. `test_pipeline.py` is the largest; check it last and most carefully.

## Deliverable
One report: `SynaptixClient\_claude_converter_audit\AUDIT_REPORT.md`
1. A summary per domain: **SOLID**, **NEEDS FIX** or **CRITICAL**.
2. A findings table: priority (P0/P1/P2), file and line, root cause, affected assets, minimal fix, and whether it
   is safe to apply without touching `resources.glb`.
3. Exact test results, including the tests you skipped and why.
4. A fix order by owner: **[T7-5]** converter tools, **[T7-1]** map shader and loader, **[T7-2]** effects and sound.

Say clearly what you verified and what you only suspect. Then stop. **No code change.**
