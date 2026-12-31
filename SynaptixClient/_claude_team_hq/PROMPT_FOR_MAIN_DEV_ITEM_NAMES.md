# Item names: mounts and effect bullets (one patch, for review)

From the Godot client team ([T7-3]), 1 January 2027. **A proposal:** nothing in `tools\` or in the live JSON was changed.
It comes on top of patch 1.3 of `PROMPT_FOR_MAIN_DEV_CONVERTER.md` (`build_item_names.py` as you have it now).

## Why
1. Mounts count as items of table 7 (the cloak table) and live in `MountItem.dat`, rows 2509 to 2615. The name file
   stops at row 2507, so a mount would read "Item 7-2509".
2. A bullet with an effect type (`m_strEffBulletType`, offset 340 of `BulletItem.dat`) goes to the special bullet place.
   The client's own data has no effect type.

## The change (`tools/build_item_names.py`, `tools/test_item_names.py` only)
- Appends the 107 mount names at their rows; row 2508 is used by neither file and stays `""`.
- Stops the build if `CloakItem.dat` ever grows into row 2509, or if the `MountItem` pair is missing.
- Adds the key `effect_bullet_rows` (today `[391, 392, 393, 394, 482]`). `version` stays 1: only a key and rows are added.

## Apply (from the repository root, PowerShell 5.1)
```powershell
git apply --directory=SynaptixClient SynaptixClient\_claude_ui_lobby_drop\wave3\05-item_names_mounts.patch
```

## Staging run and comparison (from `SynaptixClient\`)
```powershell
python -B tools\build_item_names.py --out "$env:TEMP\item_names_server.json"
```
```powershell
$env:ITEM_NAMES_FILE = "$env:TEMP\item_names_server.json"; python -B tools\test_item_names.py; Remove-Item Env:ITEM_NAMES_FILE
```
```powershell
python -B -c "import json,os; a=json.load(open('godot/assets/generated/item_names_server.json',encoding='utf8'))['tables']; b=json.load(open(os.environ['TEMP']+'/item_names_server.json',encoding='utf8'))['tables']; print('changed', sum(n!=b[t][i] for t,r in a.items() for i,n in enumerate(r)), [(t,len(a[t]),len(b[t])) for t in a if len(a[t])!=len(b[t])])"
```
Expected: `[OK] 72954 names`, 10 tests OK, `changed 0 [('7', 2508, 2616)]`.

## Install the file (game and editor closed)
```powershell
Copy-Item godot\assets\generated\item_names_server.json "$env:TEMP\item_names_server.before.json"
```
```powershell
Copy-Item "$env:TEMP\item_names_server.json" godot\assets\generated
```

## Hashes (SHA-256; sources with LF line endings)
| File | Before | After |
|---|---|---|
| `tools/build_item_names.py` | `29a24f495e8645abd08b599264f7d9f6d592fdbf9f14cc52d1cdf0c8843dd6f9` | `c4225dac3ae9c7817eb8d6e7e7fa6835a6d863164f5995c8d4d1e230ff713fd5` |
| `tools/test_item_names.py` | `f2de7c4ecf137af4b138957f9b7ca9146b79195761bda1d742baf23cd50a1465` | `f4020a6d3998cafc7e4eed024af5cb6ef32745aa018dfe6a5ed9f1b5d8925be9` |
| `item_names_server.json` | `f07528f331dd899e7135ec8ff622afc174054934fbc2016d86db3a052c9e77f4` | `6b1f041a4220f86fdf068b035d66e0a64f6d50026c4e799d1776f85c0128a277` |

The new JSON hash holds for today's server and client tables.

## Undo
```powershell
git apply -R --directory=SynaptixClient SynaptixClient\_claude_ui_lobby_drop\wave3\05-item_names_mounts.patch
```
and copy `item_names_server.before.json` back (`$env:TEMP` can be cleared: move it somewhere lasting to keep it).

## Tested
In a staging copy of `tools\` and the tables: the unchanged builder gave the installed file byte for byte; the patched
one gave 10 of 10 tests, 0 changed names; apply and reverse work; `git apply --check` passes on the repository.
Not tested: the running client with the new file.

## Client side
The character window works with the present file: it has its own copy of the five rows and of the mount ranges
(`gear_slots.gd`). Reading `effect_bullet_rows` from the file instead is a later client change ([T7-3] with [T7-4]).
