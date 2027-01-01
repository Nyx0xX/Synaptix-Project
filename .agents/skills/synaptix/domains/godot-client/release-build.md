---
owner: godot-client
status: verified
last_verified_commit: 6cab205
last_verified_date: 2027-01-02
source_paths:
  - SynaptixClient/godot/synaptix_client.gdextension
  - SynaptixClient/gdext/.cargo/config.toml
  - SynaptixClient/_claude_release_drop/test_build/REPORT.md
---

# Godot Client — Release Build & Live Test

## What the player gets

| File | Note |
|---|---|
| `ReforgedFaithOnline.bin` + `.pck` | Exported Godot program; a `.bin` works like an `.exe` |
| `SynaptixCore.dll` | The release `synaptix_gdext.dll` under a neutral name |
| `SynaptixLauncher.exe` | The launcher stays (owner) |
| `Synaptix\Licenses\THIRD_PARTY_NOTICES.txt` | Engine & 4 OFL font licence notices (65 libs); must stay |

- **Players must not notice the engine:** own icon, start picture, title, file details, user folder, and log names. Extra protection against reverse engineering is put off (owner).
- No `DataTable\` folder: `SkillForce.edf` and both `KeyMap*.dat` are built in since 2027-01-01.
- The DLL links the C runtime statically (`gdext/.cargo/config.toml`), so no Visual C++ package is needed.

## How it is built ([T7-5])

1. Bring the build copy `_claude_release_drop/test_build/project` in line with the live client. Neutral-name edits exist only there, not in the live project.
2. Import the copy, run `_claude_release_drop/wave1/check_release.py`, then export.
3. Check the payload, then start it without login. `System\DefaultSet.tmp` is never opened.
4. Write `LIVE_TEST.md`. **The owner** does the live test through the launcher.

- Needs about 5.5 GB for the result. Stop below 8 GB free on `D:`.
- Any script, shader, asset, or DLL change needs a new export; the player build does not read the project.
- `load()` with exact letter case works in an export; `FileAccess` on imported files does not. Data files need an export filter or `all_resources` — **`export_presets.cfg` `include_filter` MUST include `*.msgpack.zst`** (`test_build/project/godot/export_presets.cfg:10`, 56 `en-ph` game-text files from drop `#56 p2c`).
- **Latest exported test build (`2027-01-02`, from `1c6f326` drops #1–#74):** `ReforgedFaithOnline.bin` (`104,544,768 B`), `.pck` (`5.40 GB`), `SynaptixCore.dll` (`5,626,368 B`), `check_release.py --payload --pck` **`RESULT: OK`** (`0` unexplained, `0` missing), offline smoke boot **`0` script/shader/parse errors**, `0` Godot headers *(does not yet include uncommitted waterfall depth fix)*.

## Live tests

| Round | Date | Result |
|---|---|---|
| 1 | 2026-12-31 | Login, create and delete character, enter, walk, gates inside a map, weather: work |
| 2 | 2026-12-31 | Capsule gone; twelve findings on UI, gates, combat, and death, answered by packages 33 to 38 |
| 3 | open | Those packages, exported build |

## Before a public release

- `SynaptixCore.dll` still contains build paths with the Windows user name: build with `--remap-path-prefix`, without the PDB path.
- Fill in `PUBLIC_HOST` in `ui/server_address.gd`.
- `map_catalog.json` names `RFO_AoP_415` in a source note.
- Deploy only through `SynaptixGuard/deploy.bat`, never into `RFO_AoP_415/Client/` by hand.
