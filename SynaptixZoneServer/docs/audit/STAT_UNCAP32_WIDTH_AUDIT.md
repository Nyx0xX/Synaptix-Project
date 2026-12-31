# `stat_uncap32` width audit (2026-12-31)

Which messages may be wide, and whether the 4.15 client with `Synaptix.dll` reads them where the server writes them.

**Rule.** A message is 32 bit in `stat_uncap32` only when `Synaptix.dll` patches the client function that reads it.
`ModStatUncap` cannot be switched off (`StatUncap.h`, `CanDisable` = false).

Sources: `SynaptixGuard/src/client/mods/StatUncap.cpp` (DLL), `Materials/RF ONLINE - EXE (REFF)/Client/RF_Online_415.bin.c`
and `.asm` (client, `sub_XXXXXX` = address), `Server/ZoneServer/...exe.c` (native server).
All findings come from reading the code. None was checked with a real client.

## Table

"Before" is what the server sent in `stat_uncap32` before this audit.

| Message | Before | Client read it correctly | Evidence | Now |
|---|---|---|---|---|
| `[5, 7]` normal attack | 14 B entries | yes | DLL switches to 14 B entries for it (`StatUncap.cpp:203`), reader `sub_582C90` | unchanged |
| `[5, 8]` skill attack | 14 B entries | yes | `StatUncap.cpp:211`, `sub_582ED0` | unchanged |
| `[5, 9]` force attack | 14 B entries | yes | `StatUncap.cpp:219`, `sub_583130` | unchanged |
| `[5, 25]` self destruction | 14 B entries | yes | `StatUncap.cpp:227`, `sub_583D40` | unchanged |
| `[5, 10]` MAU attack | 14 B entries | **no** | not in the DLL list; `sub_5832A0` -> `sub_582570` steps 10 B | 10 B |
| `[5, 122]` siege attack | 14 B entries | **no** | not in the list; `sub_5834B0` -> `sub_582570` | 10 B |
| `[5, 151]` holy keeper attack | 14 B entries | **no** | not in the list; `sub_5839B0` -> `sub_582570` | 10 B |
| `[5, 152]` trap attack | 14 B entries | **no** | not in the list; `sub_583940` -> `sub_582570` | 10 B |
| `[5, 15]` tower attack | damage `u32` | **no** above 65535 (wraps) | `sub_5838B0` reads a `u16` at byte 11 | `u16`, clamped |
| `[11, 2]` recover | 16 B | yes | DLL hook `0x00584690` | unchanged |
| `[11, 3]` max HP/FP/SP | 12 B | yes | hook `0x00584830` | unchanged |
| `[11, 14]` HP | 4 B | yes | hook `0x00585590` | unchanged |
| `[11, 12]` SP on starting to run | **2 B** | **no**, reads 4 B | hook `0x00585530` (`hkUnpackAlterSP`) | 4 B |
| `[11, 133]` max DP | **2 B** | **no**, reads 4 B | hook `0x00584970` (`hkUnpackMaxDP`) | 4 B |
| `[17, 13]` HP (effects, revival) | **2 B** | **no**, reads 4 B | hook `0x0057F9A0`; the 4 B encoder existed but nothing sent it | 4 B |
| `[17, 14]` SP (effects, revival) | **2 B** | **no**, reads 4 B | hook `0x0057F9D0` | 4 B |
| `[17, 21]` tower taken back | HP `u32` (7 B) | yes: it reads bytes 0-2 only | `sub_580040` | 5 B as native |
| `[17, 22]` tower HP | HP `u32` | **no** above 65535 (wraps) | `sub_5800E0` reads a `u16` at byte 2 | `u16`, clamped |

Checked and unchanged, 16 bit in both modes and read as 16 bit: `[17, 12]` FP (`sub_57F970`, not patched),
`[17, 114]` DP (`sub_57FA00`), `[22, 2/9/10]` animus (fixed earlier, commit `086e4d7`).

The guide listed `[5, 23]` and `[5, 24]` as mode dependent; they are not. `[5, 23]` has a `u32` gauge natively
(`SendMsg_AlterUnitHPInform` @ `0x14009F130`, client `sub_583C40` reads 4 B), `[5, 24]` has no value.

## `SynaptixClient` (gdext)

`synaptix-protocol` decodes `[5, 7/8/9]`, `[11, 2]`, `[11, 3]` and `[11, 14]` by mode, all unchanged here. It decodes
none of the messages that changed.

## Open: two faults in the DLL (not fixable in the server without leaving the native behaviour)

A blocked hit is damage `-2`. Native `sub_581F20` compares the slot with `0xFFFE`, writes `0` to its low 16 bit and
adds the slot to the shown total. The DLL turns the compare and the adds into 32 bit, but not the write of the `0`.

1. **14 B messages** (`[5, 7/8/9/25]`): the slot is `0xFFFFFFFE`, the write leaves `0xFFFF0000`, and that is added as
   damage (`asm` at `0x00582004`..`0x00582048`).
2. **16 bit damage** (`[5, 10/13/14/15/122/151/152]`, and everything in `vanilla415` with the DLL): the slot is
   `0x0000FFFE`, the patched compare wants `0xFFFFFFFE`, so a block shows as 65534 damage.

A fix belongs in `StatUncap.cpp`: widen the write of `0` to 32 bit, and in `hkSub5818D0` turn a narrow `0xFFFE`
into `0xFFFFFFFE`.
