# SynaptixClient Offline RF 4.15 Asset Pipeline (`Track 7`)

Deterministic, strictly read-only offline batch extractor and binary glTF 2.0 (`.glb`) converter for **RF Online Age of Patron 4.15** assets targeting **Godot 4.8 Stable (Forward+ 4K PBR & `StreamedTexture2D`)**.

Runs on standard **Python 3.11+** (`python -B`) with **zero mandatory third-party packages** (`struct`, `json`, `hashlib`, `pathlib`, `dataclasses`, `math`, `unittest`, `argparse`). When `Pillow` (`PIL`) is installed, unlocked `.dds` / `.rft` textures are automatically transcoded to `.webp` for Godot 4.8 `StreamedTexture2D` import; otherwise unlocked `.dds` textures are emitted cleanly.

## Guardrails & Architectural Invariants

- **Read-Only Upstream Corpus:** Never modifies `RFO_AoP_415/`. `convert_rf_assets.py` rejects any `--out-dir` (`--out`) resolving inside `RFO_AoP_415/`.
- **Gitignored Output Cache:** Defaults `--out-dir` to `SynaptixClient/godot/assets/generated/` (gitignored in `SynaptixClient/.gitignore`), writing `maps/`, `characters/`, and `manifest.json` directly underneath so `godot --headless --import` pre-compiles `.scn` and `StreamedTexture2D` `.ctex` caches in place.
- **Godot 4.8 Surface Cap (`MAX_SURFACES_PER_MESH = 64`):** Static `.bsp` v39 geometry is partitioned into 2D XZ spatial sectors (`4096.0` RF units = `409.6 m`), merged by `mtl_id` within each sector, and strictly capped at `<= 64` surfaces per glTF `Mesh` (`<< 256` `RenderingServerEnums::MAX_MESH_SURFACES`).
- **Metric Coordinate & Handedness Parity:** Converts RF DirectX9 LHS `(x, y, z)` to Godot 4.8 RHS metric `(x * 0.1, y * 0.1, -z * 0.1)` (`10.0` RF units = `1.0` meter) and stands 3ds Max `+Z` up Biped skeletons (`belmale.bbx` `16.5` -> `1.65 m`) upright facing `-Z` forward.

## Usage (Windows PowerShell 5.1)

```powershell
Set-Location "D:\Coding Zone\Synaptix_Project\SynaptixClient"

# 1. Run deterministic format, legacy skinning, and MAX_MESH_SURFACES <= 64 unit tests
python -B ".\tools\test_pipeline.py"

# 2. Read-only audit of all shipped client .bsp v39 maps (verifying sequential cursor & Dungeon00)
python -B ".\tools\convert_rf_assets.py" --audit-maps

# 3. Convert Bellato HQ (NeutralBS1) into godot/assets/generated/maps/NeutralBS1.glb + WebP textures
python -B ".\tools\convert_rf_assets.py" --convert-map "NeutralBS1"

# 4. Convert rigged default player character preset (BM, BF, CM, CF, AA, or ALL) with Idle/Walk/Run clips
python -B ".\tools\convert_rf_assets.py" --convert-player-preset "BM"
```
