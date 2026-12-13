# R-XREF-01 — cross-check against the owner's research ("holybook")

Status: **input, not fact.** The owner stated these notes may be wrong. Each item below is marked:
**[C]** confirmed by an independent source (native IDA `.c` or my own real-file survey),
**[A]** agrees with my survey numbers (two independent walks, same result),
**[N]** new to this project, not yet confirmed here; an install test must confirm it before it is used.

Sources (read-only, outside the write boundary, not copied):
- `D:\Coding Zone\Synaptix_Project\.aether\Specs\Engine\Engine Reference\` — `skeletal_file_formats.md`,
  `rfs_archives.md`, `asset_pipeline_415.md`, `bsp_format_visibility.md`, `asset_packages_and_map_sidecars.md`
- `D:\Coding Zone\Synaptix_Project\.aether\Specs\World & Map\World & Map Reference\` —
  `native_geometry_and_collision_schema.md`, `map_card_and_map_count.md`
- Also present, not yet read: `.aether\Specs\Assets\`, `.aether\Specs\UI\` (UI window/sprite catalogues, several MB),
  remaining Engine and World & Map notes.

## Corrections to the pending GM-2 WP2 brief

| # | Topic | Owner note | Check | Consequence |
|---|---|---|---|---|
| 1 | Legacy MSH/BN weight branch | DWORD at record+642 **non-zero** → `u32 dictCount`; if `dictCount != 0` read `dictCount×100` names + `weightCount×40`; if `dictCount == 0` skip both; flag zero → `weightCount×424` | **[C]** `RF_Online_415.bin.c:810265-810301` (`v10+642` tested for non-zero; `if (v16)` guards both arrays) | Parser uses `flag != 0`, not `== 1`; a zero dictionary count reads nothing more |
| 2 | ANI track count | Native `923210`/`9245E0` iterate the **low byte** of the u16 prefix; all local files agree | **[N]** | Store u16, expose low byte; install test asserts they agree |
| 3 | ANI header word +100 | Binding gate, not a frame count; WORD+102 = max/end time | **[N]** | Rename the field `bindGate`; meaning stays partial |
| 4 | ANI 4th channel | Per-node **alpha** (`9062F0`), 8-byte `{f32 value, u32 time}` | **[N]** | Name the channel `alpha` |
| 5 | ANI single-key channels | 20 single-key rotation channels in packed data | **[N]** | Sampler must handle n == 1 |
| 6 | RFS extensionless entries | 44 entries: name field does contain a NUL (36 printable chars + 2 non-printable bytes before it); bodies are 38 ANI + 6 MESH08 | **[A]** my probe: 44 entries in 4 archives, printable prefix 36, bytes `b5 03 00 00` follow | Classify by body content, not name; native lookup key keeps the 2 extra bytes (C-string), so no name repair |
| 7 | RFS archive selection | Directory uses `RFSINFO.DAT` list, else `DATA0..DATA1023.RFS` until the first missing; 75 of 734 archives are not selected by those rules (`91FDE0`, C:806892-807142); duplicate key keeps the first insertion (`91FC40`) | **[N]** | Resource resolution must model the selection rule; "entry exists in some .rfs" is too loose |
| 8 | Resource.edf availability | 28,393 rows; 18,317 resolved, 10,076 unresolved by disk/archive lookup | **[N]** | Use as the cross-check total for `ResourceTableFilesResolve`; not a failure gate |
| 9 | Unresolved mesh | `BELMALE_ARMOR_CLOAK_005_TEST.MSH`: flag non-zero, dictionary zero, later walk overruns | **[N]** | Expected parser Error; list as a known asset exception, do not add a layout to make it pass |
| 10 | Malformed packed mesh | `EXILEB3.RFS` entry 1 `BLACKCLAWWARBEAST~1.msh`: count 0, 280,618 residual bytes | **[A]** | Known exception |
| 11 | BSP `Dungeon00` | Overlapping stored ranges; 10 offsets disagree with the native sequential schedule (pairs 13, 16, 45-52) | **[A]** `evidence\GM-2\maps\bsp_ebp_survey.txt`: canonical = 45/46, `Dungeon00 ... False` | The BSP reader must follow the native sequential schedule, never seek stored offsets. (My earlier summary said "offsets canonical" for all; that was wrong for this one file.) |
| 12 | EBP pairs | Native reads 0-8 then 27-29 (27 = 38-byte entity placements, 28 = 64-byte sound names, 29 = 56-byte sound placements) | **[A]** matches `R-ASSET-01` | none |
| 13 | Corpus size | 96 BSP / 110 EBP across client **and server** trees | **[A]** client tree alone: 46 BSP / 54 EBP | Client install test scope stays the client tree |
| 14 | Textures | Packed RFT: 5,113 decode as DDS, 5,057 exact, 55 carry trailing bytes = missing mips, 1 other; loose RFT: 13 empty, 1 too short, 1 BMP | **[A]** `evidence\GM-2\characters\textures_survey.txt`: 13 zero-size, 63 longer than declared, 2 not DDS (`env1.RFT` = BMP, `texture.RFT` = 88-byte path text), 0 shorter | Longer-than-declared is legal; BMP needs the D3DX-fallback path (`91CE20`) |
| 15 | Map count | Client Map/NDMap = 37; 4.15 loader constant 60 | **[A]** | Do not require a count |
| 16 | MSH 28-byte vertex | Native `923410` negates components +16/+20/+24 (the normal) when expanding | **[N]** | Keep raw on disk; record for the D3D convention decision |

## Not yet used
Owner tools under `.aether\Specs\...\tools\` (`audit_skeletal_formats.py`, `audit_rfs.py`, `audit_bsp_tree.py`, ...)
are independent walkers; their JSON outputs can serve as a second opinion for install-test totals.
They were not run (outside the write boundary; they write into their own tree).
