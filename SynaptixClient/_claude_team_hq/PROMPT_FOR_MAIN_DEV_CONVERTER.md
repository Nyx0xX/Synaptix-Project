# Converter changes for review: guard, death clip, item names

From the Godot client team ([T7-0] / [T7-5]), 1 January 2027. **This is a proposal.** No existing file in `tools\` has been
changed and nothing has been installed. You review, apply to `tools\` and run the conversion. The owner's rule:
a fault in generated data is fixed in the converter and only the affected files are made again, **never over the
remaster** and never by hand.

Commands are PowerShell 5.1 and run **from `SynaptixClient\`**, except the four `git apply` commands, which run from
the repository root above it. The `_claude_*` folders exist only on the development machine; they are not in git.

## 0. Before anything: record the protected files
```powershell
python -B _claude_release_drop\converter_handover\check_generated.py
```
Expected: `checked 1295 files, 0 changed or missing`. Run it again after every step (section 3).

## 1. The changes, in this order
Apply from the repository root (the folder above `SynaptixClient`). The patches 1.1 to 1.3 were checked together with
`git apply --check`, and applied to a copy of `tools\` with the same git settings. Patch 1.4 (from [T7-3]) was checked
the same way, alone and after the other three.

### 1.1 Guard for the protected files (first: run no conversion without it)
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_release_drop\audit_guard\01-audit_guard.patch
```
**Fault.** Converter commands can overwrite the hand-remastered `resources.glb` and `resources_environment.json`:
- `tools/convert_rf_assets.py:1016` `convert_single_map` takes `resources`; also reached by `--convert-m7-maps`
  (`:243` lists it first), `--convert-all-maps` and the other batches.
- `tools/rf_asset_pipeline/native_portals.py:427` (`--export-portals-only`) rewrites every environment file.
- The four GLB writers in `gltf_writer.py` and `normalize_glb_pbr` in `corpus/common.py` accept any path.

**Evidence.** On copies of the real files, `--convert-map resources` changed the environment file (the GLB came out
identical). Portal-only mode left today's bytes the same, because the file already holds the same portal data; a
test with different data shows the overwrite.
**Test.** `python -B tools\test_protected_files.py` (4 tests). On the old code: 2 failures and 4 errors.
**Risk.** The two names are refused in every folder, so a comparison export of Crag Mine is not possible either.
Portal-only mode no longer updates the portal fields inside the protected file. **The guard covers only these two
files**, not the other files in section 3.

### 1.2 `Death` clip for the five player bodies
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_release_drop\death_clips\02-death_clips.patch
```
**Fault.** `convert_player_preset` (`tools/convert_rf_assets.py:1216`, clip list from `:1273`) never asks for a death
animation, so the client can only lay the body down. The owner missed it in the live test.
**Change.** One clip, `Death`, from `<BODY>_COMMON_DEAD1_NONE_NONE_01_00.ANI`; the conversion stops if it is missing.
There is no hit or flinch animation for player bodies in the originals, so there is no `Hit` clip.
**Evidence.** Without the change the command reproduces all five installed files byte for byte; with it, the only
difference is the added clip (nodes, meshes and the seven old clips unchanged). All textures and `.bbx.json`
files come out identical. Pictures of start, middle and end: `_claude_release_drop\death_clips\pictures\`.
**Test.** `python -B tools\test_death_clips.py` (2 tests). Without the change: 6 failures.
**Risk.** Seen only in pictures of the models, not in the running client or on a slope. The last frame dips 0.04
to 0.10 m under the floor, the Accretia body 0.26 m (as in the original data).

### 1.3 Item names by server table and row
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_release_drop\item_names\03-item_names.patch
```
**Fault.** `tools/rf_asset_pipeline/corpus/nditem_names.py:219` keeps only rows of equipment tables, keyed by model,
so no potion (0 of 712), ore, scroll or ticket has a name (`godot/scripts/core/corpus_catalog.gd` reads that index).
**Change.** Two new files, `tools/build_item_names.py` and its test. They are **not tracked yet**: they exist only as
this patch until you apply and commit them. The old model index is not touched.
**Result.** 72,846 names from the 37 server table pairs, keyed `tables["<server table>"][row]`. The server's name is
shown; where the server says `Translation` and the client has a real name in the same place, the client's name is
used (92 rows, nearly all mantles). 1,289 rows still say `Translation`.
**Test.** After building (section 2): `python -B tools\test_item_names.py` (7 tests).
**Risk.** The client does not read this file yet ([T7-4]/[T7-3] wire it up). Loading takes 81 to 90 ms. Item codes
repeat inside tables, so a name is never looked up by code. It must be rebuilt when the server tables change.

### 1.4 A repository test that expects the old menu
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_ui_lobby_drop\wave2\04-test_pipeline.patch
```
**Fault.** The installed UI (RunId `20261231_172506`) takes "Travel map" and "Asset browser" out of the player's menu
(owner's rule: game master only). `test_milestone6_polish_alpha_motor_grounding_vfx_hud_interp` still expects the
travel map there.
**Change.** `tools/test_pipeline.py` only. The test now checks the new rule: neither entry is in the menu; both have a
button in the radar head that only a GM sees; `Ctrl+Shift+F9` and `F11` answer a GM only.
**Evidence.** On a copy: the old test fails, the new one passes, alone and after 1.1 to 1.3; all 37 tests pass. It
fails again when the map is put back into the menu, the browser is shown to players, or the F11 guard is removed.
**Risk.** These are checks of the source text, like the rest of this test, not of the running client.

### Hashes of the sources (SHA-256 with LF line endings)
| File | Before | After all four |
|---|---|---|
| `tools/convert_rf_assets.py` | `ef1a7711a38e9e452597778b39c75264e11b2aaf34ad9b7c730613cf92d4a46e` | `6a07b64fd6f25d161557b59f783f6962321f9d82d212081acc9323a48fdedf66` |
| `tools/rf_asset_pipeline/corpus/common.py` | `16970a004548223f30f53c73dc351f1634cd5d706debd7fcb7994a2a2e2dbb26` | `07a9919465a8943edde695f30fbdfdbee835820491d070d35edbde109c53f2c4` |
| `tools/rf_asset_pipeline/gltf_writer.py` | `5d06bd362b92207f76b9fbc61dc87b37baa2d9b827da4b9cdf2b07f45a32358d` | `092505688dea28e1c549eed7e2788bf2d8d8c316068b3409b4cdc169d87c0d78` |
| `tools/rf_asset_pipeline/native_portals.py` | `f612e95dd61a63358f41ecb97b4402e6e0f19e188f6089787187b72158b533a0` | `c9b656ed04f1579c340665aa2049b64924a4a9f12370c004c384f361ce657ec1` |
| `tools/rf_asset_pipeline/protected.py` | new file | `701e3b06733761eac9a121e483c32e0857230dbfad571a759ce388304f8b9707` |
| `tools/test_protected_files.py` | new file | `44951a12d01632a08b73e72097ccde59871d8274f8ead78f8fc66c05ebcca6f1` |
| `tools/test_death_clips.py` | new file | `a77426c136aa868f6b03a27a3fd7e51e14c0112195fd5a151272dabb56473063` |
| `tools/build_item_names.py` | new file | `29a24f495e8645abd08b599264f7d9f6d592fdbf9f14cc52d1cdf0c8843dd6f9` |
| `tools/test_pipeline.py` | `e9a495f153b6c62c223827d995ebdf7e7be9fe88e3249b1aa80f126a928e5719` | `f140ca635e3a4207a653a587b3d933a4abd828f98c0755bbf1e1fa85d27e8fd1` |
| `tools/test_item_names.py` | new file | `f2de7c4ecf137af4b138957f9b7ca9146b79195761bda1d742baf23cd50a1465` |

## 2. After approval: make only these files
No command here converts all assets. **Do not run `--convert-all-maps`, any map batch, `--export-portals-only`,
`--convert-armor-presets` or `convert_rf_corpus.py`**: section 3 says why.

### 2.1 Into a staging folder
```powershell
$S = "$env:TEMP\rf_staging"
python -B tools\convert_rf_assets.py --out-dir $S --convert-player-preset ALL
python -B tools\build_item_names.py --out $S\item_names_server.json
```

### 2.2 Compare
```powershell
Get-FileHash $S\characters\*.glb, $S\item_names_server.json | Format-List Path, Hash
$env:ITEM_NAMES_FILE = "$S\item_names_server.json"; python -B tools\test_item_names.py; Remove-Item Env:ITEM_NAMES_FILE
```
| Body file | Installed now | Expected from staging |
|---|---|---|
| `accretia_default.glb` | `34eaf218db5a345395fc75414d662c9e5a467d807ead4f396b45be61d640a35d` | `7dc96b4ba7bf8e7542418fe8c2badc21a4347d1f9de743693ac9382b1a8afa2c` |
| `belfemale_default.glb` | `6c37b7bc0da72dedec3531774e106278603ed8b476cd0223d823f3e29d41d4ba` | `699e074e1c26950e12a7b499fbf8286e28c00f07c945bff69e2217d8de8339fa` |
| `belmale_default.glb` | `3d67a52329a4bd7570622cff876d1475e01d5f2383d361630517db84129e694b` | `d8cd30aae9dc8a011522b0a3e6be9d4127abe9b6ba01e91dd2c901d688882c53` |
| `corfemale_default.glb` | `fba3ba6073bd57507311097633ebd08f6612283d0f519ba8a823229078eca4f9` | `5732ce9eabd750260f7e3508b974228471b06be44216773498b3d0f06a030217` |
| `cormale_default.glb` | `2278135d7461928d27ac176a339a60c0098d81ebd37082ef049ab19651c0464f` | `e8c798f3e869bca0915332ca0afcec6d494b185ddb3f642b82ce39c57e0b0790` |

`item_names_server.json` expected: `f07528f331dd899e7135ec8ff622afc174054934fbc2016d86db3a052c9e77f4` (with today's server and client tables).

### 2.3 Copy (game and editor closed)
Keep the five old files first, so that the step can be undone:
```powershell
New-Item -ItemType Directory -Force "$S\old" | Out-Null; Copy-Item godot\assets\generated\characters\*.glb "$S\old"
```
```powershell
Copy-Item "$S\characters\*.glb" godot\assets\generated\characters
```
```powershell
Copy-Item "$S\item_names_server.json" godot\assets\generated
```
**Copy nothing else** from staging. In particular not `$S\manifest.json`: it holds only these five records. The live
`manifest.json` keeps the old `glb_sha256` for them; whether to update those five records is your call.
Then open the project once in the Godot editor, so that the five GLBs are imported again.
`$env:TEMP` can be cleared by the system, so move `old\` somewhere lasting if you want to keep it.

## 3. What must never be overwritten
1. `godot/assets/generated/maps/resources.glb` and `resources_environment.json` (Crag Mine remaster).
2. Every file in `_claude_release_drop\converter_handover\protected_generated.json`: **1,295 files** that our
   installed packages changed or added, with today's SHA-256 and the package each came from. It was built from the
   install manifests; `assets/custom_4k` and `assets/atmosphere` are included whole. Among them:
   - 1,189 GLBs repaired in place by the normals fix (monsters, weapons, armour, mounts and so on). All still carry
     the repaired bytes. **It is not verified that the converter reproduces them**, so do not convert them again.
   - Crag Mine textures, cliffs and relief; sounds; sky, water and lava resources; effect and UI resources.
   - `actor_index.json`, `data/skill_force.json`, the two added monsters.

Before and after each step:
```powershell
python -B _claude_release_drop\converter_handover\check_generated.py
```
The five body files and the name file are not in the list, so the result stays `0 changed or missing`. Any
`CHANGED OR MISSING` line means something else was overwritten: stop and restore it from its package.

## 4. Found by the audit, **not checked by us**
From `_claude_converter_audit\AUDIT_REPORT.md` and `_claude_team_hq\WAVE_2_CONVERTER.md`. Treat each as a claim.
None of these is in the patches.

| Step | Claim |
|---|---|
| 3 | Bag, loot and tooltips do not use server names; sample data is still in the bag |
| 4 | Fluid detection: "not a fluid" and "missing" are treated alike; waterfalls may become wading zones |
| 5 | No per-material motion data, so water ignores the original direction and speed |
| 6 | Particle and entity slots of `.EFF` files are looked up in one table by bare number |
| 7 | One texture error ends the loop in `vfx_attacks.py`; resume keys ignore dependencies; alpha choice unrecorded |
| 8 | No list of the sounds a release needs |
| 9 | Rendering cost of water, anti-aliasing and SSAO on weak graphics (Ultra and Extreme must look the same) |
| 10 | Shifted columns in gate data, portal helpers, sprite limit, colour key, dry run, record bounds |

Also seen by us: on the unchanged `tools\`, `python -B tools\test_pipeline.py` has one failure since the UI install
(`test_milestone6_polish_alpha_motor_grounding_vfx_hud_interp`); patch 1.4 is the fix. `test_vfx.py` was not run (it
converts a batch).

**One new file is already in `tools\`, please review it too:** `tools/build_skill_force_data.py` (untracked). It came with our skill data package on 1 January 2027 and only builds `data/skill_force.json` from SynaptixData. It changes no existing converter file.

## 5. What we need from you
1. Do you accept the four patches? If not, which one and why?
2. Who commits them, and when?
3. Have you run the conversion, and did the hashes match section 2.2?
4. Should the guard cover more than the two Crag Mine files, for example the whole protected list?
5. Does your converter or branch already differ from `tools\` here? If so, please send it, so that we rebase.
