> **WITHDRAWN, 1 January 2027. Do not apply these patches.** A review found that loose materials were not
> read, so different effects shared one untextured model. A revision is in
> `_claude_vfx_convert_drop\round2\` and waits for a second review.

# Converter changes for review: effect slots and missing effect models

From the Godot client team ([T7-0] / [T7-2]), 1 January 2027. **This is a proposal.** No file in `tools\` or
`godot\assets\` has been changed. You review, apply to `tools\` and run the conversion. Full findings:
`_claude_vfx_wave2_drop\VFX_CONVERSION_CHECK.md`.

Commands are PowerShell 5.1 and run **from `SynaptixClient\`**, except the `git apply` commands, which run from the
repository root above it. The `_claude_*` folders exist only on the development machine; they are not in git.
Run all of a step's commands in **one PowerShell window** (they share variables).

## 0. Before anything
```powershell
python -B _claude_release_drop\converter_handover\check_generated.py
```
Expected: `checked 1295 files, 0 changed or missing`. None of the files below is in `protected_generated.json`,
so it stays at 0 after both steps.

## 1. Step A: right tables, timing, particle values, texture errors (no new models)
Apply from the repository root:
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_vfx_convert_drop\patches\01-vfx_slot_tables.patch
```
**Fault.** `corpus/vfx_attacks.py` looks every `.EFF` slot number up in `Effect/EffectEntityList.spt`. Slots 0-2 are
`INDEX` rows of `Chef/Particle.ini`, slot 3 of `Chef/Entity.ini`. 3,016 of 12,792 slots show another effect's
model (a fire arrow on chest armour, a force on an axe) and 9,591 show nothing where the original has a mesh.
**Change.** `vfx_attacks.py` and `test_vfx.py` only:
- lookup per table and number, through the particle script to its `entity_file`;
- a model is named only if it was made from the same mesh, material and texture bytes; otherwise `glb_rel` is
  empty and `model_status` says why;
- `duration_s` = `live_time / time_speed` of the particle script (was 2.2 s for 12,658 slots); the 24-layer cut is gone;
- the script of every particle is kept once, in `particle_scripts`;
- one `try` per texture; a model with a failed texture is marked `partial`;
- new entry point that rebuilds the three indexes without converting anything.

**Result** (own comparison of all 12,792 slots, `verify_slots.py`): **wrong model 0**, right model 4,053,
model not converted yet 8,484 (each says so), no mesh in the original 255.
**Test.** `python -B tools\test_vfx.py` (9 tests, about 45 s, writes only to temporary folders). The four new ones
fail on the old code or do not exist there; the two traced slots and the texture test were seen to fail on it.
**Who reads the changed fields.**
| Reader | Reads | Effect of the change |
|---|---|---|
| `godot/scripts/vfx/chef_vfx_player.gd` (only the `%vfx` chat preview) | `rel`, `stem`, `layers`, `resolved_glb_count`, per layer `glb_rel`, `offset_m`, `delay_s`, `duration_s`, `scale` | no code change needed: an empty `glb_rel` is already skipped; new fields are ignored |
| `corpus_catalog.gd` `get_entity_vfx_binding` | the `bindings` dictionary | same 4,063 keys; its one user asks for `idle_aura`, which never existed |
| `corpus_catalog.gd` catalog `vfx` | `vfx_catalog.json` | unchanged in step A |

**Risk.** `chef_index.json` grows from 7.8 to 15.4 MB (read only by the preview). A preview name with no playable
layer can fall back to a model that merely has a similar name (existing behaviour of `spawn_preview`). The preview
does not loop `always_live` particles. `delay_s` is as before: the field it comes from is not verified.

### 1.1 Into a staging folder
```powershell
$S = "$env:TEMP\rf_vfx_a"
$env:PYTHONPATH = "tools"; python -B -m rf_asset_pipeline.corpus.vfx_attacks --generated godot\assets\generated --out $S
```
Expected output: `"layers_ready": 4053, "layers_not_converted": 8484`.

### 1.2 Compare
```powershell
Get-FileHash $S\vfx\*.json | Format-List Path, Hash
```
| File | Installed now | Expected from staging |
|---|---|---|
| `chef_index.json` | `52ba6a83a856d1e45d4191b7d5c819cc34e94f0dd00f0c636d3c7f477a4bac46` | `8b6207dae18990c531943591593879263d685b6fd5d38427d3e116f92e9454e1` |
| `entity_vfx_bindings.json` | `04504d7c15441d8336c15b5435efcc273295f39a50898312d144c7cd7b411682` | `efabc8e79d3e3a5598cc50bc2ce8ab2daed88a77a540091b14aec7999a58b511` |
| `vfx_catalog.json` | `40306f0a7030b987f9f73ba0ef9e2ac90adf99b3c00f30db0678307f87b5ca7a` | the same (nothing to copy) |

### 1.3 Copy (game and editor closed)
```powershell
New-Item -ItemType Directory -Force "$S\old" | Out-Null; Copy-Item godot\assets\generated\vfx\chef_index.json, godot\assets\generated\vfx\entity_vfx_bindings.json "$S\old"
```
```powershell
Copy-Item "$S\vfx\chef_index.json", "$S\vfx\entity_vfx_bindings.json" godot\assets\generated\vfx
```
**Undo:**
```powershell
Copy-Item "$S\old\*.json" godot\assets\generated\vfx
```
`$env:TEMP` can be cleared by the system, so move `old\` somewhere lasting.

## 2. Step B: the missing models (approve separately, after step A)
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_vfx_convert_drop\patches\02-vfx_missing_models.patch
```
**Fault.** The converter reads only `Effect/*.rpk`. Meshes under `Chef/`, which most `.EFF` slots need, and 47 loose
ones under `Effect/` are never converted. Also, 12 pairs of names that differ only in punctuation
(`light_star.r3e`, `light_star__.r3e`) share one output file, so the first mesh of each pair is lost.
**Change.** Those meshes are converted too. A `Chef/` mesh with a byte-identical twin under `Effect/` (mesh, material
and texture) reuses the twin. The second mesh of a shared name gets a suffix. `--missing` converts only what the
live folder lacks and makes no existing model again.
**Measured** (the whole step run into staging, not a sample): **829 models, 9.6 MB** (770 from `Chef/`, 30
`item_8`, 17 `character_3`, 12 shared names) and **244 new textures, 3.7 MB**; 0 failed, 0 partial; about 30 s.
**Result:** wrong model 0, right model **12,537**, not converted 0; the other 255 slots have no mesh in the
original (31 no table row, 165 missing file, 59 script without mesh).
**Test.** `python -B tools\test_vfx.py` (10 tests, about 95 s).
**Risk.** Godot imports 829 GLBs and 244 textures at the next editor start, and an export that packs
`assets/generated` grows by about 13 MB plus import data. The models were not viewed in the client.

### 2.1 Into a staging folder
```powershell
$S = "$env:TEMP\rf_vfx_b"
$env:PYTHONPATH = "tools"; python -B -m rf_asset_pipeline.corpus.vfx_attacks --missing --generated godot\assets\generated --out $S
```
Expected: `"discovered": 829, "converted": 829, "failed": 0`.

### 2.2 Compare
```powershell
Get-FileHash $S\vfx\*.json | Format-List Path, Hash
```
| File | Expected from staging |
|---|---|
| `chef_index.json` | `2816e78b453807f99778f96f2c482153483d186e2105048d2296e785f11308bd` |
| `entity_vfx_bindings.json` | `f584c4222dfb5ca1f6e88f973e53c2732f7ab4c1be743ca7be9bae662e2f2fbc` |
| `vfx_catalog.json` | `18c1e8d0668ec0739350291c3048a44e5805ac9061f14e1623e50a40df00701b` |

### 2.3 Copy (game and editor closed)
This copies only files that do not exist yet, then the three indexes, and writes down what it added:
```powershell
$S = (Get-Item $S).FullName; $G = "godot\assets\generated"
```
```powershell
$new = Get-ChildItem $S -Recurse -File -Include *.glb,*.webp | ForEach-Object { $_.FullName.Substring($S.Length + 1) } | Where-Object { -not (Test-Path "$G\$_") }; $new | Set-Content "$S\new_files.txt"; $new.Count
```
Expected count: `1073`.
```powershell
New-Item -ItemType Directory -Force "$S\old" | Out-Null; Copy-Item "$G\vfx\vfx_catalog.json", "$G\vfx\chef_index.json", "$G\vfx\entity_vfx_bindings.json" "$S\old"
```
```powershell
foreach ($f in $new) { New-Item -ItemType Directory -Force (Split-Path "$G\$f") | Out-Null; Copy-Item "$S\$f" "$G\$f" }; Copy-Item "$S\vfx\*.json" "$G\vfx"
```
**Do not copy `$S` as a whole.** Then open the project once in the editor.

**Undo** (also removes the import files the editor made):
```powershell
Get-Content "$S\new_files.txt" | ForEach-Object { Remove-Item "$G\$_"; if (Test-Path "$G\$_.import") { Remove-Item "$G\$_.import" } }; Copy-Item "$S\old\*.json" "$G\vfx"
```
Copy and undo were rehearsed on a copy of the live folder: 0 differences afterwards (`rehearse.ps1`).
Keep `$S` until you no longer need the undo.

## 3. Hashes
| File (SHA-256, LF line endings) | Before | After patch 01 | After patch 02 |
|---|---|---|---|
| `tools/rf_asset_pipeline/corpus/vfx_attacks.py` | `5f7041cd571df9a6b0b177f154f68548685f17eec4b86c4cefe6a7bca6c6a659` | `4ed184148c2b0ec6e42f8f834332bdcb3df21c49c482e4d3f211b1bd888fd1cb` | `fb8d15246197f960c49ad67af107ca998ad22b6847843ddee25934cfb4515653` |
| `tools/test_vfx.py` | `c4b23344a34f9029b952c2dc3679afe484842c05552ce6a8253a3e28cb2838da` | `150add5e396207b60f64b0b32b787b0aa70eb872140f482dfe4f8313ef4d7d56` | `05e65e5532a51c902470a1dbd4ca523d5f8df51a45440b2afc5f0c3187a39858` |

Patches (file bytes): 01 `13d18a68ef95b91b49791858e828c784bdbd162fe2d51f029a61f8e067f3ee0f`, 02 `e75733c3c257c04e79d8a3e038b65b286bbba54a2f3a0b6921151a2005c86d9d`. Both were applied to a clean copy and give the files above;
`git apply --check` of 01 passes on the present repository. They sit on top of your changes of 1 January.

## 4. Do not
- Do not run `convert_rf_corpus.py --domain vfx` into the live folder. It makes every model again, and with
  `--filter` or `--limit` it writes a catalog that holds only the matched models.

## 5. Not verified
- How the original draws these effects: no run of the original client.
- Which copy the original takes when a packed and a loose file of one name differ (packed is used).
- The 12 shared names were found by name; the staged first mesh differs from the live file in all 12.
- `%vfx` with the new indexes in a running client: the JSON was checked by script only.

## 6. Questions
1. Do you accept patch 01? And 02? If not, what has to change?
2. Who commits them, and when?
3. Did your hashes match sections 1.2 and 2.2?
4. Does your converter differ from `tools\` here? If so, please send it, so that we rebase.
5. Should `chef_index.json` be written without indentation to keep it small?
