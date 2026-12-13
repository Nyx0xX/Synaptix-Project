# Native RF Online 4.15 Asset Formats (GM-2 Verified)

> **Milestone:** GM-2 Verified (`2026-11-22`, Track 02)
> **Implementation:** `src/assets/` (`RfsArchive`, `DdsFile`, `ModelFiles`, `MapFiles`, `MiscAssets`), `src/render/AssetPreviewScene`
> **Verification:** `Release|x64` & `Debug|x64` (`0` warnings `/W4 /WX`), whole-install tests across `RFO_AoP_415\Client`, plus 5 hardware D3D11 `--d3d-debug` visual captures (`0` errors, `0` warnings, `0` live leaked objects).

## 1. Archive & Image Formats

| Format | Module | Header / Structure | Live Install Results & Quirks |
| :--- | :--- | :--- | :--- |
| `.RFS` | `RfsArchive` | `[u32 count]` then `count x {char name[56], u32 offset, u32 size}`; plain uncompressed byte slices (`sub_9207A0` / `91EBC0`). | `734` archives, `28,648` entries (`4,099` mesh, `19,415` ani, `5,134` tex); case-insensitive first-match lookup (`sub_91FC40`). `44` archive filenames contain non-printable padding bytes. |
| `.DDS` / `.RFT` | `DdsFile` | Plain `"DDS "` (`0x20534444`) or XOR-locked 128-byte header (`kDdsHeaderKey`, symmetric XOR). `DXT1`, `DXT3`, `DXT5`, uncompressed 16/24/32-bit RGB(A). | `7,351` valid (`5,096` locked, `2,255` plain; `63` carry extra trailing bytes), `13` 0-byte, `2` non-DDS placeholder (`item/ModelItem/Tex/env1.RFT`, `texture.RFT`). |

## 2. Character, Monster & Prop Models

| Format | Module | Layout & Native Subroutines | Live Install Results & Coordinate Truth |
| :--- | :--- | :--- | :--- |
| `.BN` | `ModelFiles` | `[u16 boneCount]` then legacy `693 B ObjectRecord` sequence (`sub_9246E0`); hierarchical `parent` resolved by name. | `1,328` files, `41,443` bones (max `159`), `0` unresolved parents. |
| `.BBX` | `ModelFiles` | Fixed `280 B`: `char name[256], vec3 max, vec3 min`. | `1,069` files, `0` failures. |
| `.MSH` | `ModelFiles` | Optional `"MESH08"` magic (`sub_90AF30`): `u16 objCount`, `693 B ObjectRecord`, `64 B` vertices, `u16` indices, `404 B` weight groups (`n <= 4`). Legacy `< v8` (`sub_925150`): `28 B` verts, `88 B` faces, `40 B` compact (`flag != 0`) or `424 B` expanded weights. | `4,659` files: `4,642` parsed (`951 MESH08`, `3,691` legacy), `16` empty (`kEmptyMeshError`), `1` shipped malformed (`BELMALE_ARMOR_CLOAK_005_TEST.MSH`). **Visual parity (WP5):** `MESH08` UVs are raw (`sub_90AF30`); legacy `.msh` flips `V = 1 - v` (`sub_9239E0`). Character exports use 3ds Max `+Z`-up / `-Y`-front; root transform `unk_BD5208` (`sub_917FE0`) swaps `Y <-> Z` into D3D `+Y`-up. Skinning (`sub_90BF70`): `boneSkin[i] = objWorld * inv(boneBindWorld) * boneCurrentWorld` (row-vector `v * M`). |
| `.ANI` | `ModelFiles` | `[u16 trackCount]`; per track `140 B` header (`bindGate`, `maxTick`, `160` ticks/frame) then `rot(20 B), pos(16 B), scale(16 B), alpha(8 B)` key arrays (`sub_9245E0`, `sub_9064C0`, `sub_906690`). | `20,758` `.ani` parsed (`874,830` tracks; `0` decreasing rotation ticks; `0` files exceed 255 tracks); `7` RIFF/ACON cursor files rejected with `kCursorAnimationError`. |

## 3. World Maps, Entities, Textures & Scripts

| Format | Module | Layout & Native Subroutines | Live Install Results & Settled Quirks |
| :--- | :--- | :--- | :--- |
| `.BSP` | `MapFiles` | `u32 version (39)` + `85 x {u32 offset, u32 size}` directory (`sub_8D2730`, `sub_8E63B0`). **Mandatory sequential read schedule** (`Dungeon00\dungeon00.bsp` has non-canonical/overlapping stored offsets; `45/46` canonical). Entry `0` = `12 B` plane normals (`maxNormalId + 1 == size / 12`); `FreeSpare[53..84]` always `0`; Entry `7` (`EventObjectID`) may be `0 B` even when `objects > 0`. | `46/46` `.bsp` parsed (`184` planes, `4,861,687` faces). **Visual parity (WP5):** D3D `+Y`-up, CW front face, triangle fan `(0, k+1, k+2)`. Compressed vertex decoding (`attr & 0x8000` `BVertex/127`, `attr & 0x4000` `WVertex/32767`, else `FVertex`), raw diffuse UV, lightmap `LgtUV / 32767.0f` blended via `MODULATE2X` (`diffuse * lightmap * 2`), Entry `5` object transform uses 3ds Max column `1<->2` swap (`GetMatrixFrom3DSMAXMatrix`). |
| `.EBP` | `MapFiles` | `u32 version (20)` + `48`-entry directory (`sub_8E7790`). Entry `5` (`EntityID`) indexes Entry `27` (`MapEntitiesList` placements); Entry `7` (`SoundEntityID`) indexes Entry `29` (`SoundEntitiesList`). | `54/54` `.ebp` parsed (`77,040` placements), all `46` matched `.bsp` files pass exact BSP/EBP leaf-count parity. |
| `.R3M` | `MapFiles` | `f32 version (1.1)`, `u32 matCount`, materials with variable layer counts (`46 B` `R3mLayer`; `sub_8F3DA0`). | `211/211` `.r3m` parsed (`12,252` materials). Supports up to 7+ layers (`590` x2, `29` x3, `3` x4, `30` x5, `9` x7). |
| `.R3T` / `Lgt.r3t` | `MapFiles` | `[f32 version (1.1/1.2)][u32 count]` + optional `count x char[128]` name table + `{u32 blobSize, DDS}` slices (`sub_8DA770`, `sub_8E61E0`). | `257/257` `.r3t` parsed (`213` named including `Chef\...\lgt.r3t`, `43` nameless `*Lgt.r3t`, `1` 0-byte `Newcamp_Asky.r3t`), **`6,251/6,251` inner DDS valid**. |
| `.R3X` | `MapFiles` | `1,028 B` or `1,036 B` environment/fog/lens-flare descriptor (`sub_8F3DA0` -> `sub_8F3330`). | `45/45` `.r3x` parsed (`38` x `1036 B`, `7` x `1028 B`). |
| `.R3E` | `MapFiles` | `u32 version (113)` + `u32 identity (0)` + `10`-entry directory; `38 B CompHeader`, `22 B R3eMatGroup`, `88 B BspAniObject` (`sub_8FDAC0`). | `839/839` `.r3e` parsed (`79,638` vertices; `0` invalid indices). |
| `.CAM` | `MapFiles` | `f32 version (1.2)`, camera tracks + trailing dummy object block (`sub_8BA5D0`, `anicamera.cpp:112`). | `24/24` `.cam` parsed byte-exact (`118` cameras, `452` dummies). |
| `EXT.spt` / `Map.spt` | `MapFiles` | Text script (`script_begin`..`script_end`) with fog/music/matrix helper blocks (`sub_8F4050`). | `138/138` map-helper `.spt` parsed (`43` `*EXT.spt` + `95` `.spt`). |
| `.SPR` | `MiscAssets` | Native `f32 1.1f` and Synaptix `u32 1` (`Synaptix\Maps\*-radar.spr`) with interleaved `frameCount` per action (`sub_8B80F0`). | `342/342` `.spr` parsed (`307` native, `35` Synaptix radar; `4,830` total frames). |
| `.SPT` / `.TXT` / `.EFF` | `MiscAssets` | CP949 text tables (`WaveList.spt` `id path [loop]` `sub_8A7090`, `BGMList.spt` `sub_8A6910`, `EffectEntityList.spt`, `MagicSptList.spt` `[MagcicSptList]`, `EffectFileList.txt`, `Particle`, `MagicTrack`, `LevelDummy`) and binary `.eff` (`sub_911880` / `9137B0`, `172`/`176 B` records). | `7,965` `WaveList` (`7,822` on disk), `8` `BGMList`, `1,155` `EffectFileList`, `1,258` `.spt` (`974` particle, `138` mapHelper, `114` levelDummy, `28` magicTrack, `1` entityList, `1` magicList, `0` unknown), `3,197` `.eff` (`3,195` populated = `15,699` records, `2` empty). |

## 4. Visual Verification Evidence

Five hardware `AMD Radeon(TM) Graphics` (`--d3d-debug --frames 30`) captures saved under `05. Dev_Tracks/02. Antigravity_2026-11-22/evidence/GM-2/visual/`:
- `map_lobby_preview.png` (`72,927` verts, `29` diffuse, `3` lightmaps)
- `map_bellato_preview.png` (`293,313` verts, `192` diffuse, `14` lightmaps)
- `char_belmale_preview.png` (`19` meshes, `7,386` verts, `52` textures — upright warrior armor + face/hair)
- `char_bluepig_preview.png` (`33` meshes, `2,808` verts, `1` texture — upright crowned monster mesh)
- `combined_lobby_belmale_preview.png` (`BelMale` placed on interior `lobby` floor)
All 5 JSON reports recorded `corruption: 0, error: 0, warning: 0, liveObjectsAtExit: 0`.
