# R-DATA-01 — Client data tables: containers, block order, loaders (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-2`. Reported by read-only review
> of the client decompile, the vendor parser definitions in `02. Structorian\`, and legacy notes. Counts and
> strides marked *measured* come from legacy tool runs on an **older snapshot** of the live files — they are
> examples, never test baselines. `.c:N` = `RF_Online_415.bin.c`.

## 1. Container (verified — port from legacy `L\src\data\EdfFile.cpp`)
`29-byte magic` ("RF Online by OdinTeam s(^O^)z", read but not checked) · `u32 payloadLength` · encrypted
payload · **256-byte trailing key block**. Key restore: per byte `+/- bit[(i+1)%8]` alternating, reverse,
pairwise swap (`sub_5CBB00`, `.c:378813-378857`). Payload cipher: alternating `-=` / `+=` of
`key[(i+1)%256]` (`sub_5CBA00`, `.c:378780-378804`). Read order `sub_5CB890` (`.c:378723-378740`).
The native reader allocates unchecked and accepts short reads; the rebuild must bound-check instead.

Record array: `[u32 count][u32 stride][count*stride bytes]` (`sub_5CD7C0`, `.c:379568-379582`; the native
multiply is unchecked).

## 2. File inventory — `DataTable\`

| File | Container kind | Native loader | Field definitions |
| :--- | :--- | :--- | :--- |
| `Character.edf` | 7 record arrays | `sub_5D7D00` (`.c:385186`) | vendor `Character.edf\*` sheets |
| `EventShip.edf` | 7 record arrays | `sub_5D9FA0` (`.c:385974`) | none found |
| `Item.edf` | **coded sections**: 46 tables `0xF100..0xF12D` + metadata `0xF12F`; section header `{u16 code, u32 len, u32 offset}`; each table `[count][stride][rows]` | `sub_5DB090` (`.c:386464`; codes at `:386549`, metadata `:386656`) | `Item415.strs` (36 of 46 structs right; 10 oversized by 4–32 bytes — stride in the file is authoritative) |
| `ItemCombine.edf` | 2 record arrays | `sub_509D30` (`.c:281610`), also `sub_5DA900` (`:386240`) | `struct ItemCombine` (unverified) |
| `ItemPremium.edf` | 1–3 record arrays | in `sub_5DF9D0` (`.c:388421`) | none |
| `ItemSetEffect.edf` | 1 record array | `sub_5E4850` (`.c:390658`) | vendor `setitemeffect.php` |
| `ItemTimer.edf` | record array | in `sub_5E4CA0` (`.c:390749`) | vendor `timeritem.php` |
| `itemcash.edf` | record array | in `sub_5D5610` (`.c:384227`) | vendor `cashshop.php` |
| `Map.edf` | **custom, no stride field** | `sub_75C490` (declared `.c:21374`, called `:303491`; **body absent from the decompile**) | vendor `Map.xlsx` (45 sheets) |
| `MsgEvent.edf` | record array | in `sub_5D9740` (`.c:385732`) | none |
| `PlayerCharacter.edf` | 1 record array (races/genders) | in `sub_5D7D00` | vendor `cliplayer.txt` |
| `Quest.edf` | 12 record arrays | `sub_5E1D30` -> `sub_5E1D60` (`.c:389326-389370`) | vendor `quest.php` |
| `Resource.edf` | **custom**: 9 groups x 3 sub-blocks `[u32 count][rows]`, no stride stored | `sub_5E43C0` (`.c:390599`) | vendor `resource.php` |
| `SkillForce.edf` | 5 record arrays | in `sub_5D7D00` (`.c:385284`) | vendor `skillforce.php` |
| `Store.edf` | 1 record array (stores) | in `sub_5D7D00` (`.c:385398`) | vendor `storecli.txt` |
| `clientdb.dat` | INI (per-character flags) | `.c:140338`, `:140362` | — |
| `BlockData.dat` | `[u32 count <= 50][count x 40 bytes]` block list | `sub_4C52B0` / `sub_4C5410` (`.c:240539-240619`) | — |
| `GameSetting.ini` | INI: Performance, Camera, AutoTarget | `.c:307659`, `:307790` | — |

## 3. File inventory — `DataTable\en-ph\`

| File | Kind | Loader |
| :--- | :--- | :--- |
| `NDLanguage.edf` | `[u32 n]` then n x `{i32 id, i32 len, char[len]}` | `sub_5DF1A0` (`.c:388250-388292`); lookup `sub_5DE430(mgr, id)` |
| `NDItem.edf` | 44 x `[u32 count][count x 64-byte names]`, then 46 description blocks `{u32 id, u32 0, u32 len, char[len]}` | in `sub_5DB090` (`.c:386682-386705`) |
| `NDCharacter.edf` | 4 record arrays: class `32 + 1024`, grade 96, monster name 32, action 32 | in `sub_5D7D00` |
| `NDSkillForce.edf` | 5 record arrays of `32 name + 512 description` | in `sub_5D7D00` (`.c:385300`) |
| `NDQuest.edf` | 2 blocks, **not** a mirror of `Quest.edf`: quest-item names (32 B), then description headers + strings | in `sub_5E1D60` (`.c:389371-389421`) |
| `NDStore.edf` | `[count]` then `[u32 index][record]` rows (no stride) | in `sub_5D7D00` (`.c:385434`) |
| `NDMap.edf` | `[u32 count][count x 64-byte names]` (legacy reading) | in `sub_75C490` |
| `NDItemCash`, `NDEventShip`, `NDMsgEvent`, `NDMsgMonster` | text companions | with their base loaders |
| `Exp`, `GameData`, `Hint`, `PcRoom`, `Player`, `UIHelp` `.edf` | EDF; no literal file name found in the decompile for most | unknown — load structurally only |
| `KeyMap.dat`, `KeyMap_NKM.dat` | key-binding blobs | `.c:316347-316352` |
| `CcrLogo.dat` | INI `[PlayAvi]` `Logo`, `PlayedNum`, `Play%d` — title movies | `.c:315265-315398` |
| `ChatCommand.ini`, `RF_WebURL.dat` | INI / URL config | `.c:162163`, `:298460` |
| `*.scp` (11 files: `{a,b,c}{f,r,s,w}`-style race/part codes) | character model scripts, path `"%s\\%s%s.scp"` | `.c:222157-222170` (`sub_428900`) |
| `Apa.dic`, `Ipa.dic`, `Cepa.env`, `Cspa.txt` | anti-cheat data; not referenced by the client code | — |

Text is single-byte for the PH build (CP1252); vendor comments inside scripts and sound lists are CP949.

## 4. Block order of the multi-block files

**`Character.edf`** (7 blocks; example strides from a legacy measurement):
0 class table (1532) · 1 grade (112) · **2 monster table (224)** — the `wRecIndex` of spawn packets indexes
this block · 3 action (48) · 4 mastery limits · 5 experience table · 6 animus/summon tables.
The vendor build script writes them in a different order; the shipped order is the one above. NPCs are rows
of the monster table. Monster mesh/bone/animation paths are **not** in the record: they come from
`Resource.edf` group `1_Monster`.

**`SkillForce.edf`** (5 blocks): 0 Force · 1 Skill · 2 ClassSkill · 3 BulletItemEffect · 4 PotionItemEffect.

**`Quest.edf`** (12 blocks, confirmed by the loader reading 7 + 2 + 3 arrays, `.c:389357-389370`):
0–6 event tables (dummy, NPC, kill other race, level up, promote, grade, gain item) · 7 main quests ·
8 holy-war quests · 9 quest items · 10–12 quest order. `NDQuest` block 0 count is checked against block 8.

**`Item.edf`** section order (table index = code − `0xF100`): 0 Face · 1 Upper · 2 Lower · 3 Gauntlet ·
4 Shoe · 5 Helmet · 6 Weapon · 7 Shield · 8 Cloak · 9 Ring · 10 Amulet · 11 Bullet · 12 MakeTool ·
13 Potion · 14 Bag · 15 Battery · 16 Ore · 17 Resource · 18 Force · 19 UnitKey · 20 Booty · 21 Map ·
22 Town · 23 BattleDungeon · 24 Animus · 25 GuardTower · 26 Trap · 27 SiegeKit · 28 Ticket · 29 Event ·
30 Recovery · 31 Box · 32 Firecracker · 33 UnmannedMiner · 34 Radar · 35 NPCLink · 36 Coupon ·
37–43 Unit Head/Upper/Lower/Arms/Shoulder/Back/Bullet · 44 ItemMakeData · 45 ItemCombineData.
Row prefix: `+0 u32 rowIndex`, `+4` item id (packed code), `+8 char[64]` (empty; names live in `NDItem`),
then model, icon, race restriction, type, prices, description index, a 52-byte upgrade block, class limits.
The native loader tolerates a legacy fallback (46 sequential arrays, `.c:386676-386679`) that the legacy
rebuild rejects.

**Server table code is not the client table index**: 17 of the first 37 differ. Always translate
`byTableCode` from the wire through the generated map (legacy `L\src\data\ItemTableMap.gen.h`,
generator `L\tools\generate_item_table_map.py`).

**`Resource.edf`** — 9 groups (`0_Player, 1_Monster, 2_Animus, 3_GuardTower, 4_NPC, 5_Item, 6_Unit,
7_Skill, 8_Force`), each with Bone, Mesh and Ani sub-blocks; strides are implied by group and kind, not
stored. The payload starts with the path `.\CHARACTER\PLAYER\BONE\`. Group 0's second reader is
special-cased (`.c:390613-390621`). This is the master table of mesh / bone / animation paths.

**`Map.edf`** — `[u32 count]` then per-map variable records. Legacy reading (unverified because the native
loader body is missing): fixed part 298 bytes `{u32 index, char code[32], char bspPath[128],
char minimapSpr[128], ...}`, then `[u32 n]` records of 288 bytes (portals/regions), then `[u32 m]` records
of 96 bytes. Observed strings: `NeutralB`, `.\map\NeutralB\NeutralB.BSP`, `Bel_Field.spr`.
Monster / NPC / store placement is not in `Map.edf`; it comes from the server.

**`Store.edf`** — vendor row (partly cross-checked in legacy notes): NPC code, race, map name, NPC name,
trade type, angle, item list count, 200 x 8-byte packed item codes, class limits, price set, limited-item
list.

## 5. Native load order (start-up "ClientData Loding", `.c:303476-303504`)
item cash (+ caste grade) -> item set effect -> Item + NDItem -> Resource -> PlayerCharacter + SkillForce +
Store + Character (+ ND companions) -> Quest -> EventShip -> message/premium tables -> MsgEvent ->
ItemCombine -> ItemTimer -> SpecialStore -> Map.

## 6. Tables the code references that this install does not ship
`CasteGrade`, `EventDrop`, `ItemGradeUp`, `ItemMagicEnchant`, `ItemRankUp`, `MinerGradeUp`,
`PERIOD_MISSION`, `PatriarchEnchant`, `SpecialStore`, `BattleDungeon`, `EventSound` (and their ND
companions). Loaders must treat a missing file as "absent", not as an error.

## 7. Legacy defects to avoid when porting
- `StringLoader` invents a "stride" word and special-cases entry 0; implement the native model of §3.
- Typed row structs in legacy `Datatables.h` are unverified; trust the stride in the file.
- No hard-coded counts, offsets or strings from the live files anywhere in code or tests.

## 8. Open questions
1. `Map.edf` record layout — derive from the vendor `Map.xlsx` type rows or the disassembly, then validate
   by walking the real file to its exact end.
2. `Resource.edf` sub-block strides per group and kind.
3. Loaders for `Exp`, `GameData`, `Hint`, `Player`, `PcRoom`.
4. Vendor `.txt` sheets are CP1251 — read them with an explicit decoder.
