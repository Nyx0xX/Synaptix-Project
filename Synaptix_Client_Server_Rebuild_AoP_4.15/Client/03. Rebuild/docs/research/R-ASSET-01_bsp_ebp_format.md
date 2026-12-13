# R-ASSET-01 — `.bsp` v39 and `.ebp` v20 payload specification (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-2`. Reported by read-only code
> review; **not yet validated against the real files** — the `GM-2` loader suite over 100% of
> `RFO_AoP_415\Client\Map\` is the validation.
> Sources: **[2.15H]** `01. ClientEngine 2.15\R3Engine\R3Engine\1stclass\r3bsp.h` (runtime header, matches
> 4.15) · **[2.15C]** `...\1stclass\bsp.cpp`, `animation.{h,cpp}`, `entity.h`, `soundentity.h`,
> `toolcollision.h`, `2ndclass\level.cpp`, `anicamera.cpp` · **[BB]** Blender add-on `bsp.py`,
> `rf_shared.py` · **[AUDIT]** `Client\CLIENT_ASSET_FORMATS.md`.
> All integers little-endian, all structs packed(1).

## 1. `.bsp` container (established)
- 684-byte header: `u32 version = 39` + 85 x `{u32 offset, u32 size}`.
- Read **sequentially by size**: entries 0..7, then skip the sum of sizes of 8..42, then 43..52. Stored
  offsets are not seek targets (`Dungeon00\dungeon00.bsp` has non-canonical offsets and must load).
- In all 46 shipped maps entries 53..84 have size 0 and `684 + sum(size[0..52]) == file size`.
- The *exporter* header `Util\R3Bsp\R3Bsp.h` has a different, older layout — do not use it.

## 2. Directory

| Idx | Name [2.15H] | Element | Bytes | Meaning |
| ---: | :--- | :--- | ---: | :--- |
| 0 | CPlanes | see conflict note | 12 or 24 | plane data for BSP nodes / collision |
| 1 | CFaceId | `u32` | 4 | per-leaf face index list |
| 2 | Node | `_BSP_NODE` | 24 | BSP split node |
| 3 | Leaf | `_BSP_LEAF` | 25 | BSP leaf |
| 4 | MatListInLeaf | `u16` | 2 | per-leaf material-group ids |
| 5 | Object | `_READ_ANI_OBJECT` | 88 | animated / dynamic objects |
| 6 | Track | raw bytes | — | keyframe blob addressed by byte offset |
| 7 | EventObjectID | `u16` | 2 | one per object |
| 8–42 | ReadSpare[35] | — | — | skipped; some maps carry dead exporter bytes at 13 and 16 |
| 43 | BVertex | `Vector3c` | 3 | byte-compressed vertices (empty in all 46 maps) |
| 44 | WVertex | `Vector3s` | 6 | word-compressed vertices (empty in all 46 maps) |
| 45 | FVertex | `Vector3f` | 12 | float vertices |
| 46 | VertexColor | `u32` ARGB | 4 | per-vertex colour |
| 47 | UV | `Vector2f` | 8 | diffuse UV |
| 48 | LgtUV | `Vector2s` | 4 | lightmap UV, divide by 32767 |
| 49 | Face | `_BSP_READ_FACE` | 6 | polygon |
| 50 | FaceId | `u32` | 4 | material-group -> face list |
| 51 | VertexId | `u32` | 4 | face-vertex index list |
| 52 | ReadMatGroup | `_BSP_READ_M_GROUP` | 42 | material group |
| 53–84 | FreeSpare[32] | — | 0 | unused |

> **CONFLICT to settle on real files.** One review reads entry 0 as 12-byte plane normals
> (`Vector3f`, matched by the Blender add-on `bsp.py:139`), with collision faces *derived at load* from the
> render faces (`OnlyStoreCollisionStructure`, [2.15C] `bsp.cpp:157-246`). Another reads the collision code
> as indexing 24-byte `_BSP_C_FACE` records (`u8 Attr, u8 VNum, u32 VStartId, u16 MatGIndex, Vector4f Normal`,
> [2.15H]:220-226). Both can be true (12-byte normals on disk, 24-byte faces built in memory). Check
> `size[0] % 12` and `% 24` across all maps and compare `size[0]/12` with the node count.

## 3. Element layouts
**`_BSP_NODE`** (24): `u32 f_normal_id` (into CPlanes) · `f32 d` (plane ax+by+cz=d) · `i16 front` · `i16 back`
(>= 0 node index; < 0 leaf `-v-1`) · `i16 bb_min[3]` · `i16 bb_max[3]`. Node 0 is unused; the root is node 1.

**`_BSP_LEAF`** (25): `u8 type` · `u16 face_num` · `u32 face_start_id` (into CFaceId) · `u16 m_group_num` ·
`u32 m_group_start_id` (into MatListInLeaf) · `i16 bb_min[3]` · `i16 bb_max[3]`. Leaf 0 is skipped.

**`_BSP_READ_M_GROUP`** (42): `u16 attr` · `u16 face_num` · `u32 face_start_id` (into FaceId) · `i16 mtl_id`
(-1 none; index into `<map>.r3m`) · `i16 lgt_id` (-1 none; page in `<map>Lgt.r3t`) · `i16 bb_min[3]` ·
`i16 bb_max[3]` · `Vector3f pos` · `f32 scale` · `u16 object_id` (0 none, else object index + 1).
`attr`: `0x8000` uses BVertex, `0x4000` WVertex, `0x2000` FVertex; `0x0800` Y-billboard, `0x0400` corona.

**`_BSP_READ_FACE`** (6): `u16 v_num` · `u32 v_start_id`. Vertices are `VertexId[v_start_id .. +v_num)`;
UV and LgtUV are indexed by the **same position** `v_id`; position and colour by `VertexId[v_id]`.
Triangulate as a fan `(0, k+1, k+2)` ([2.15C] `bsp.cpp:662-666`).

**Vertex decode** ([2.15C] `bsp.cpp:128-146`): BVertex `(c/127.0)*group.scale + group.pos`; WVertex
`(s/32767.0)*group.scale + group.pos`; FVertex raw. Groups with `object_id != 0` are in object-local space.

**`_READ_ANI_OBJECT`** (88): `u16 flag` (`0x8000` dynamic, `0x4000` no-merge, `0x2000` event animation,
`0x1000` default animation) · `u16 parent` (0 root, else index + 1) · `i32 frames` · `i32 Pos_cnt, Rot_cnt,
Scale_cnt` · `Vector3f scale` · `Vector4f scale_quat` · `Vector3f pos` · `Vector4f quat` · `u32 pos_offset,
rot_offset, scale_offset` (byte offsets into Track).
Track records: position `{f32 frame; 3f}` 16 B · rotation `{f32 frame; 4f quat xyzw}` 20 B · scale
`{f32 frame; 3f scale; 4f axis}` 32 B. Evaluation ([2.15C] `animation.cpp:43-233`): local = T(lerp) · R(slerp)
· S; parent matrices concatenated recursively; time = `seconds * 30` for dynamic objects.
The Blender add-on negates quaternion Z for rotation keys (`bsp.py:583`) — check handedness when rendering.

## 4. Materials and lightmaps
- `mtl_id` indexes the material array of `<map>.r3m`; `lgt_id` indexes pages of `<map>Lgt.r3t`
  (see `R-ASSET-02`).
- Lightmap texcoord = `LgtUV[v_id] / 32767.0`. If `lgt_id == -1` and the material has a detail surface
  with the lightmap flag, texcoord2 = `uv * detail_scale * 8`. Vertex colour applies only when `lgt_id == -1`.

## 5. Coordinates
Y is up; world units are stored as-is; bounding boxes are int16 world coordinates (not normalised).
Floor faces have `normal.y >= 0` with the stored fan winding.

## 6. Runtime traversal in the original engine
No PVS or portals. `WalkNode(1)`: frustum-test the node box, classify the camera against the split plane,
recurse near side first; leaves set bits for their material groups and entities; draw iterates the
material-group bitmask, deferring alpha/corona groups ([2.15C] `bsp.cpp:2050-2400`).

## 7. `.ebp` (version 20, 48 entries, 388-byte header)
Read entries 0..8, skip 9..26 by size, read 27..29.

| Idx | Name | Element | Bytes | Use |
| ---: | :--- | :--- | ---: | :--- |
| 0 | CFVertex | `Vector3f` | 12 | collision vertices |
| 1 | CFLine | `_TOOL_COL_LINE` | 16 | wall lines |
| 2 | CFLineId | `u16` | 2 | line id list |
| 3 | CFLeaf | `{u32 start_id; u16 line_num}` | 6 | per-leaf wall lines |
| 4 | EntityList | `_ENTITY_LIST` | 84 | entity templates |
| 5 | EntityID | `u16` | 2 | ids into EntityList |
| 6 | LeafEntityList | `{u32 start_id; u16 entities_num}` | 6 | must equal the BSP leaf count |
| 7 | SoundEntityID | `u16` | 2 | |
| 8 | LeafSoundEntityList | `{u16 start_id; u16 entities_num}` | 4 | |
| 27 | MapEntitiesList | `_READ_MAP_ENTITIES_LIST` | 38 | entity placements |
| 28 | SoundEntityList | `char name[64]` | 64 | wave file names |
| 29 | SoundEntitiesList | `_READ_SOUND_ENTITIES_LIST` | 56 | sound placements |

**`_TOOL_COL_LINE`** (16): `u32 attr` · `u16 start_v, end_v` (into CFVertex) · `f32 height` · `u16 front, back`.
Each line is a vertical quad: the floor edge extruded upward by `height`.
**`_ENTITY_LIST`** (84): `u8 IsParticle` · `u8 IsFileExist` · `char Name[62]` · `f32 FadeStart, FadeEnd` ·
`u16 Flag` · `u16 ShaderID` · `f32 Factor[2]`.
**`_READ_MAP_ENTITIES_LIST`** (38): `u16 ID` · `f32 Scale` · `Vector3f Pos` · `f32 RotX, RotY` (degrees) ·
`i16 BBmin[3], BBmax[3]`.
**`_READ_SOUND_ENTITIES_LIST`** (56): `u16 id` · `u16 event_time` · `u32 flag` (`0x1` sphere, `0x2` box, `0x4`
loop, `0x8` event) · `f32 scale` · `f32 attn` · `Vector3f pos` · `Vector3f box_scale` · `f32 box_attn` ·
`f32 box_rot_x, box_rot_y` · `u32 spare`.

## 8. Companion files
- `.cam` — animated camera: `u32 version (0)`, `u32 cameraCount`, `u32 startFrame`, `u32 endFrame`; per
  camera `char name[64]`, `f32 fov`, `f32 tdist`, `u32 handleCount`; per handle a 64-byte matrix,
  `Vector3f pos`, `Vector4f quat`, `u32 Pos_cnt`, `u32 Rot_cnt`, then the 16/20-byte tracks.
  The legacy `render\AniCamera.cpp` parses this.
- `.rvp` — loaded by the cut-scene ("RT movie") code, **not** visibility data. Layout unknown.
- `.r3x` — per-map environment (fog, lens flare, sky entity): see `R-ASSET-02`.
- `<Map>EXT.spt` — text dummy/zone script, parsed by client `sub_8F4050` (legacy `MapHelperSpt` matches).

## 9. Open questions
1. Entry 0 element size (conflict above).
2. Whether any 4.15 map uses BVertex/WVertex or non-zero entries >= 53.
3. Quaternion Z sign and face winding for Direct3D rendering — settle by rendering a known map.
4. `.rvp` layout.
