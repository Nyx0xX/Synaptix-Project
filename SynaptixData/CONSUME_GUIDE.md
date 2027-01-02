# SynaptixData Consumer Integration Guide (ADR-0001 Phase 2)

This guide defines the runtime integration contract for consuming compiled **Reforged Faith Online** / **Synaptix** data artifacts (`SynaptixData/dist/`) and lossless sprite masters (`SynaptixData/masters/sprites/`) across **Track 7 (Godot 4.8 Client)**, **Track 8 (Rust ZoneServer)**, and **Track 3 (Website)**.

---

## 1. Directory Layout & Visibility Isolation

Every compiled build in `SynaptixData/dist/` is **deterministic** (zero wall-clock timestamps, `BTreeMap` ordering, single-threaded zstd level 3) and physically partitioned by target:

| Target Directory | Consumer | Allowed Field Visibility | Included Localization |
| :--- | :--- | :--- | :--- |
| `dist/client/` | Track 7 (Godot 4.8 Client) | `Visibility::Client` only | `dist/client/strings/<locale>/<Table>.msgpack.zst` |
| `dist/server/` | Track 8 (Rust ZoneServer) | All (`Client`, `Web`, `Server`, `Staff`, `Embargo`) | Optional (server operates on `RecordId`) |
| `dist/web/` | Track 3 (Website / Catalog) | `Visibility::Web` only | `dist/web/strings/<locale>/<Table>.msgpack.zst` |
| `dist/manifest.json` | All consumers | Artifact index + SHA-256 checksums | Covers all table + string artifacts |

**Strict Isolation Guarantee:** Drop rates, RNG weights, combat formulas, AI aggro/patrol ranges, anti-cheat bounds, GM/staff notes, embargoed content, and untagged/placeholder columns default to `Visibility::Server` and **physically do not exist** in `dist/client/` or `dist/web/` structs.

---

## 2. `SYXD` v1 Binary Wire Format

Every `.msgpack.zst` file under `dist/{client,server,web}/` uses a fixed **23-byte little-endian header** followed by a single deterministic `zstd` frame containing **named MessagePack** (`rmp_serde::to_vec_named`):

| Byte Offset | Size | Type | Value / Meaning |
| :--- | :--- | :--- | :--- |
| `0..4` | 4 bytes | `[u8; 4]` | Magic bytes: `b"SYXD"` (`0x53 0x59 0x58 0x44`) |
| `4..6` | 2 bytes | `u16` (LE) | Format version: `1` |
| `6` | 1 byte | `u8` | Target tag: `1` = Client, `2` = Server, `3` = Web |
| `7..15` | 8 bytes | `u64` (LE) | `uncompressed_len` (exact MessagePack byte length) |
| `15..23` | 8 bytes | `u64` (LE) | `compressed_len` (exact zstd frame byte length) |
| `23..` | `compressed_len` | `[u8]` | `zstd` compressed frame (level 3, checksum enabled) |

### Safety Limits (Decompression Bomb Protection)
- **Max compressed payload:** `64 MiB` (`67_108_864` bytes).
- **Max decompressed payload:** `256 MiB` (`268_435_456` bytes).
- Consumers MUST verify `bytes.len() == 23 + compressed_len`, reject target mismatches, cap decompression at `min(uncompressed_len, 256 MiB)`, and verify `decoded.len() == uncompressed_len`.

---

## 3. `manifest.json` SHA-256 Verification

`dist/manifest.json` lists every compiled artifact with its lowercase hex SHA-256 computed over the **entire** `.msgpack.zst` file (23-byte `SYXD` header + zstd payload):

```json
{
  "schema_version": 1,
  "format": "syxd-msgpack-zstd-v1",
  "product": "Reforged Faith Online",
  "engine": "Synaptix",
  "artifacts": [
    {
      "relative_path": "client/AmuletItem.msgpack.zst",
      "table": "AmuletItem",
      "target": "client",
      "compressed_bytes": 34358,
      "uncompressed_bytes": 488315,
      "record_count": 1759,
      "sha256": "82a84e4fdbc91496276ba8df611f89fc4c3cbae69429a8d035c69fb72b6df83a"
    }
  ]
}
```

Always verify `sha256(file_bytes) == entry.sha256` before decompressing.

---

## 4. Consumer Integration by Track

### Track 8 — Rust ZoneServer (`dist/server/`)
Use `synaptix-data-schema` directly for zero-panic decoding, target enforcement, zstd bomb capping, and SHA-256 verification:

```rust
use synaptix_data_schema::{load_compiled_table, CompileTarget, ServerTablePayload};

let bytes = std::fs::read("dist/server/AmuletItem.msgpack.zst")?;
let table: ServerTablePayload = load_compiled_table(
    &bytes,
    CompileTarget::Server,
    Some(manifest_entry.sha256.as_str()),
)?;

for row in &table.rows {
    // Primary key is permanent `row.id: RecordId` (u64), NEVER legacy `Code`
    let id = row.id.get();
    let legacy_idx = row.legacy_index; // Option<u32> for wire protocol compatibility
    let fields = &row.fields;          // BTreeMap<String, serde_json::Value>
    let vis = &row.visibility_map;     // BTreeMap<String, Visibility>
}
```

### Track 7 — Godot 4.8 Client (`dist/client/`)
1. Load `dist/manifest.json` and filter entries where `target == "client"`.
2. For each table (`client/<Table>.msgpack.zst`) and string table (`client/strings/en-ph/<Table>.msgpack.zst`):
   - Verify SHA-256 against `entry.sha256`.
   - Parse the 23-byte `SYXD` header and verify `magic == "SYXD"`, `version == 1`, `target == 1`.
   - Decompress `bytes[23..]` with `zstd` (via GDExtension or native Rust GDExtension binding `synaptix-data-schema`), enforcing `uncompressed_len <= 256 MiB`.
   - Decode named MessagePack into:
     - `ClientTablePayload`: `{ table_name: String, schema_version: u32, rows: [{ id: u64, legacy_index?: u32, fields: Map<String, Any> }] }`
     - `StringTablePayload`: `{ locale: String, table_name: String, schema_version: u32, entries: [{ id: u64, field_path: String, locale: String, text: String }] }`
3. **Permanent `RecordId` String Lookup:** Index `StringTablePayload.entries` by `(entry.id, entry.field_path)` (e.g. `(id, "name")` and `(id, "description")`). Never join strings by legacy `Code` (46 duplicate codes exist in legacy item tables).

### Track 3 — Website / Public Catalog (`dist/web/`)
1. Consume ONLY `dist/web/` (`target == 3` in the `SYXD` header; configure `SYXD_WEB_CATALOG_DIR` pointing to `SynaptixData/dist/web` or `SynaptixData/dist`):
   - `WebTablePayload`: `{ table_name: String, schema_version: u32, rows: [{ id: u64, fields: Map<String, Any> }] }`
   - `web/strings/en-ph/<Table>.msgpack.zst`: `StringTablePayload` keyed by `RecordId` (`id`) + `field_path`.
2. Never ingest `dist/server/` or raw `SynaptixData/tables/` into public web pipelines.

---

## 5. Lossless Sprite Masters (`SynaptixData/masters/sprites/`)

Exported sprites are organized into semantic category folders with one subfolder per `.spr` (zero flat root dump, zero locale collisions):

```text
SynaptixData/masters/sprites/
├── items/                                           # flat 40 sheets named via native sub_747400 (00_WeaponItem..37_BootyItem_Overflow)
├── ui/{combat_skills,hud,inventory_items,world_social}/<stem>/
├── maps/{dungeons,fields,hq}/<stem>/                # minimap / zone map sheets (common/Map/* + common/common/Map/*)
├── worldmap/<stem>/                                 # world map sheets (common/worldmap/*)
├── npc/{acc,bel,cor}/<stem>/                        # NPC portrait/dialog sheets grouped by race
└── locales/
    ├── en-ph/<stem>/                                # localized en-ph UI/title sheets
    └── ru-ru/<stem>/                                # localized ru-ru UI/title sheets
```

Each leaf folder contains **strictly lossless PNG** (`<stem>_s<sec>_i<idx>.png`), optional **strictly lossless WebP** (`<stem>_s<sec>_i<idx>.webp`, never lossy WebP on icons), and canonical JSON atlas metadata (`<stem>_s<sec>_i<idx>.atlas.json`):

```json
{
  "schema_version": 1,
  "source_name": "item.spr",
  "png_file": "item_s00_i000.png",
  "webp_lossless_file": "item_s00_i000.webp",
  "sheet_width": 512,
  "sheet_height": 512,
  "section": 0,
  "legacy_index": 0,
  "frames": [
    {
      "frame_id": 0,
      "rect": { "x": 0, "y": 0, "w": 64, "h": 64 },
      "section": 0,
      "legacy_index": 0
    }
  ]
}
```

Godot 4.8 (`AtlasTexture`) and web icon sheets slice directly from `frames[i].rect` (`x, y, w, h`) using `png_file` (or `webp_lossless_file` when present).
