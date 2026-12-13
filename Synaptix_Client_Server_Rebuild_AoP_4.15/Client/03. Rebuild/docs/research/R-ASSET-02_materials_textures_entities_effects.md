# R-ASSET-02 — Materials, textures, entities, sprites, effect scripts (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-2`. Reported by read-only review of
> the 2.15 engine source (`B\` = `01. ClientEngine 2.15\R3Engine\R3Engine\`) and the Blender add-on; the
> 4.15 decompile was **not** consulted for these formats, and nothing is validated against real files yet.
> All 2.15 structs are packed(1). Fixed-point shorts are `float * 256`.

## 1. `.r3m` — material file (`LoadIndependenceR3M`, `B\1stclass\r3material.cpp:592-647`)
`f32 version` (must equal 1.1) · `u32 material_count` · then per material:

| Offset | Field | Type |
| ---: | :--- | :--- |
| +0 | layer count | `u32` |
| +4 | flag (`0x01` lightmap, `0x02` no LOD texture) | `u32` |
| +8 | detail surface (-1 none) | `i32` |
| +12 | detail scale | `f32` |
| +16 | name | `char[128]` |
| +144 | layers | `layer_count` x 46 bytes |

The Blender add-on agrees (`rf_shared.py:72-79`). **The legacy `R3mFile` field names are wrong** (same sizes).

Layer record `_ONE_LAYER` (46 bytes, `r3material.h:61-84`):

| Off | Field | Type |
| ---: | :--- | :--- |
| 0 | tile-animation texture count | `i16` |
| 2 | surface = texture id (entry of the `.r3t`) | `i32` |
| 6 | alpha type (low bits blend type; `0x80000000` alpha sort; `0x2000` z-write) | `u32` |
| 10 | ARGB tint | `u32` |
| 14 | flags (below) | `u32` |
| 18 | lava wave, lava speed | `i16` x2 |
| 22 | scroll U, scroll V | `i16` x2 |
| 26 | rotate | `i16` |
| 28 | scale start, end, speed | `i16` x3 |
| 34 | metal | `i16` |
| 36 | alpha flicker | `i16` |
| 38 | alpha flicker range (hi byte start, lo byte end) | `u16` |
| 40 | texture-animation frame, speed | `i16` x2 |
| 44 | gradient alpha | `i16` |

Layer flags: `0x01` env · `0x02` metal floor · `0x04` lava · `0x08` metal wall · `0x10` scroll U · `0x20`
scroll V · `0x40` rotate · `0x80` scale · `0x100/0x200` gradient alpha U/V · `0x400` alpha flicker ·
`0x800` animated texture · `0x1000` tile animation · `0x8000` env bump · `0x10000` clamp · `0x20000` no
collision (layer 0) · `0x40000` water (layer 0; implies no collision).

Blend types (`B\1stclass\r3render.h:12-27`) and the state the engine sets (`r3render.cpp:230-316`):

| Type | Name | SRC | DEST | Extra |
| ---: | :--- | :--- | :--- | :--- |
| 0 | NONE | — | — | blending off |
| 1 | OPPA | SRCALPHA | INVSRCALPHA | alpha test on |
| 2 | DEFAULT | SRCALPHA | INVSRCCOLOR | |
| 3 | BRIGHT | SRCALPHA | ONE | alpha = texture x diffuse |
| 5 | INV_DEFAULT | SRCCOLOR | INVSRCALPHA | |
| 6 | INV_BRIGHT | INVSRCALPHA | ZERO | |
| 8 | BACK_BRIGHT | ONE | INVSRCCOLOR | |
| 10 | LIGHTMAP | DESTCOLOR | SRCCOLOR | |
| 11 | INV_LIGHTMAP | ZERO | INVSRCCOLOR | |
| 13 | ONLY_TRANSPARENCY | SRCALPHA | INVSRCALPHA | |
| 14 | SHADOW | SRCALPHA | INVSRCCOLOR | |

Lightmap pass: second texture stage with MODULATE2X. No two-sided flag exists in the file; culling is a
renderer decision. Animated textures: a `$` in the texture name expands to `name%04d` frames (max 64).

`.mst` is the **text** source of the same data (`LoadOneMaterial`, `r3material.cpp:46-353`); keywords
include `layer_num`, `layer`, `light_map`, `detail_texture`, `map_name`, `uv_scroll_u/v`, `uv_scale*`,
`uv_rotate`, `uv_lava*`, `uv_metal_floor/wall`, `ani_alpha_flicker*`, `ani_tex_speed/frame`, `uv_env`,
`alpha_sort`, `tex_clamp`, `zwrite`, `bump_env`, `type`, `alpha`, `color`, `no_collision`, `water`.

## 2. `.r3t` — texture package (`LoadR3T`, `B\1stclass\r3d3dtex.cpp:1238-1295`)
`f32 version` (>= 1.1; real files about 1.2) · `u32 count` · **name table `count x char[128]`** · then per
texture `u32 size` + `size` bytes = a complete DDS file. Texture id = entry index (plus a base per package).

**XOR lock:** if the first four bytes are not `DDS ` (`0x20534444`), XOR the first 128 bytes, as 32 dwords,
with the fixed key (`UnLockDDS`, `r3d3dtex.cpp:104-128`; same key as add-on `rf_shared.py:26-39` and legacy
`L\src\render\DdsLoader.cpp:11-20`). `FixDDSHeader` patches pixel-format flags 5 -> 4.

`<map>Lgt.r3t` (`LoadR3TLightMap`, `:476-580`): `f32 version` · `u32 count` · per page `u32 size` + DDS,
**no name table**, pages are A8R8G8B8 or R5G6B5.

The legacy `assets\R3tFile` is wrong; the legacy `render\DdsLoader` reads both packages correctly.

## 3. `.r3e` — entity / mesh (`CEntity::LoadEntity`, `B\1stclass\entity.cpp:79-284`)
`u32 version = 113` · `u32 identity` (0 entity, 1 particle; a particle record follows in that case) · header
of 10 x `{u32 offset; u32 size}` in this order, sections read **contiguously**: CompHeader, Vertex, VColor,
UV, Face, FaceId, VertexId, MatGroup, Object, Track. A `.r3m` and `.r3t` with the same base name are loaded
implicitly.

- CompHeader: `u16 type` (`0x8000` char vertices, `0x4000` short, else float) · `Vector3s bb_min, bb_max` ·
  `Vector3f pos` · `f32 scale` · `f32 uv_min, uv_max`.
- Vertex decode: char `c/127 * scale + pos`; short `s/32767 * scale + pos`; float raw. UV is `Vector2s`
  normalised with `uv_min/uv_max` (exact formula not read).
- Face `{u16 v_num; u32 v_start_id}` (6) · FaceId `u16` · VertexId `u16`.
- MatGroup (20): `u16 face_num` · `u32 face_start_id` · `i16 mtl_id` · `u16 object_id` · `Vector3s bb_min, bb_max`.
- Object: same fields as the BSP animated object but **60 bytes** here per the source reading — verify
  against real files (BSP uses 88). Track records as in BSP (16 / 20 / 32 bytes).
- Particle record `_SAVE_PARTICLE` (`r3particle.h:35-51`): `char entity[128]`, `u32 flag, num, alphaType`,
  `i32 createArea[3]`, `f32 liveTime`, `f32 gravity[3]`, `Vector3f powerNormal`, `f32 timeSpeed`,
  `u8 A/R/G/B track[6]` each, `f32 scaleTrack[6]`, `u32 spare[127]`.

The legacy `render\SkyboxRenderer.cpp` has a working `.r3e` sky-dome reader.

## 4. `.r3x` — map environment (`LoadR3X`, `r3material.cpp:509-590`)
`f32 version = 1.1` + one `_EXT_MAT`: `u32 flag` (`0x01` no fog on sky, `0x02` fog range, `0x04` first fog,
`0x08` second fog, `0x10` lens flare, `0x20` environment entity) · `f32 fogStart, fogEnd` · `u32 fogColor` ·
`f32 fogStart2, fogEnd2` · `u32 fogColor2` · `Vector3f bbMin2, bbMax2` · `f32 lensFlareScale[16]` ·
`char lensTexName[128]` · `Vector3f lensFlarePos` · `char envEntityName[128]` · `u32 envID` · `u8 spare[636]`.

## 5. `.spr` — sprites (`CSprite::RestoreTexMemSprite`, `2dsprite.cpp:49-102`)
`f32 version = 1.1` · `u32 actions` (max 16) · per action `u32 frames`, then per frame `u32 format`
(D3DFORMAT), `u32 orgXL`, `u32 orgYL`, `u32 XL`, `u32 YL`, `u32 size`, `size` bytes of raw pixels.
The legacy `render\SprFile.cpp` matches at structure level; check its format handling.

## 6. Effect scripts (text)

| Kind | Example | 2.15 loader |
| :--- | :--- | :--- |
| Particle `.spt` (`[Particle]`) | `Effect\Character_3\ranking_reward\src\circle.spt` | `RF_Client\addcodebyyun\particlelist.cpp:782+` |
| Magic track `.spt` (`[MagicTrack]`) | `Effect\Character_3\ranking_reward\reward_Ac_mag.spt` | `addcodebyjang\cmagicscript.cpp:87-360` |
| `EffectEntityList.spt` | — | `effectentitylist.cpp:207-243` |
| `.EFF` item / monster effect definitions | `Chef\60LV_WHITE\ACCRETIA_ARMOR_GLOVES_013.EFF` | `effectcore.cpp`, `itemspecialeffect.cpp`, `monsterspecialeffect.cpp` (parser not traced) |
| Effect binding tables | `Chef\EffectFileList.txt`, `Monster.ini`, `Unit.ini` | `LoadEffectFileList` (`cgp_login.cpp:2980-2985`) |

Particle keywords: `entity_file`, `num`, `pos box`, `live_time`, `time_speed`, `gravity`, `start_scale`,
`start_alpha`, `start_color`, `alpha_type`, `y_billboard`, `always_live`, `z_disable`, `start_time_range`,
`start_power`, then `time <f>` key lines with `alpha`, `color`, `scale`.
Magic-track keywords: `ctrl_0/1/2`, `time`, `billboard`, `quake_time`, `speed`, `quake_density`,
`sky_fade_color/time`, `tex_fade_color/time`, `entity_fade`, `z_disable`, `check_damage`, `create_type`,
`create_pos`, `attach`, `dynamic_light`, `magic_light`, `scale`, `color`, `alpha`, `entity_id`,
`alpha_disapear`, `alpha_apear`, `y_angle`, `pos` (`rand_xz`, `track`, `xyz`).

## 7. Other
- `.bbx` next to character bones: loaded through the bone-data path (`rtmovie.cpp:202-211`); layout unknown.
- `.tga`: loaded through D3DX for UI/system textures (`system\titlelogo.tga`, `System\han.tga` font).

## 8. Open questions
1. Is the `.r3e` version still 113 in 4.15, and is its object record 60 or 88 bytes? Read real headers.
2. `.r3e` UV decode formula.
3. `.EFF` and `.bbx` layouts.
4. Material-group "reflect" bit `0x4000` in the alpha type (add-on annotation only).
