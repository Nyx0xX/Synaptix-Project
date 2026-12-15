---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/crates/synaptix-parser/src/item_version.rs
  - SynaptixStudio/crates/synaptix-parser/src/edf.rs
  - SynaptixGuard/src/shared/protocol/MountItem455.h
  - SynaptixGuard/src/client/mods/ItemFormat455Codec.cpp
  - SynaptixGuard/src/client/mods/ItemFormat455Bridge.cpp
  - SynaptixGuard/src/server/mods/MountItem455Bridge.cpp
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/scripts/compile_game_catalog.py
---

# Studio ↔ Guard ↔ Website: EDF 4.15 / 4.55 Parity

## Studio ↔ Guard Format Agreements (Verified Across Tracks 1, 3 & 4)

- **EDF envelope cipher:** Studio (`edf.rs`) supports both `PlusMinus` (OdinTeam, 29B magic) and legacy `Xor`. Guard's `MountItem455.h` (`DecryptEdfFile`, used by server `MountItem455Bridge.cpp`) **ONLY decrypts `PlusMinus`** (21B magic prefix); client `ItemFormat455Bridge.cpp` (`hkEdfOpen`) hooks post-decryption inside `CEDF::Open`.
- **`Item.edf` (4.55 ↔ 4.15):** 10 resized tables — `1,2,3,4,5,7` (`244↔240`), `8` Cloak (`248↔244` at `+236`), `11` Bullet (`240↔232` at `+216`), `35` NPCLink (`212↔180` at `+156` + 10×`u32↔u8` + 2B pad), `43` UnitBullet (`252↔240`); `0xF130 → 0xF12F` capped at `368B`. (`schemas/rf455/item.json` defines 48 entries incl. `ExtBlock47` `0xF130`; `ItemFormat455Codec.cpp` keeps `0xF130` as `F1Raw`.)
- **`NDItem.edf`:** `91 ↔ 93` sections (sections `44` & `91`).
- **`ItemCombine.edf`:** RF 4.55 is **128 bytes** (`Unknown_8` at `+8`); AoP 4.15 is **124 bytes** (`SynaptixStudio/crates/synaptix-parser/schemas/{rf455,aop}/itemcombine.json`).
- **`MountItem` (Table 46, RF 4.55, 204 bytes):** `EffFlag` at `+176` is a mode flag (`1 = none`, `2 = active`), **not** an effect count (`Eff1..5` `+177..181`, `EffPad` `+182`, `Eff1Unit..5Unit` `+184..203`). Both client (`ConvertMount204ToCloak244Proxy`) and server (`BuildServerCloak544FromMount204`) iterate `e = 0..=3` (`Eff1..Eff4`) and compact non-zero codes into 4.15 `CloakItem` (4 slots max).

## Studio → Website `item_sheets` & Catalog Contract

- **Consumer (`compile_game_catalog.py`):** Reads `SynaptixStudio\dist\Synaptix Studio\4.15\Sprite\output\item_sheets` (`manifest.json`: `cell_size`, `sheets[].{sheet, file}` + 40 `item_s0_m{idx}.png` → `item-1-{sheet+1}.png`), plus `RFO_AoP_415/Client/{DataTable,SpriteImage,Character/Player}`, `Zoneserver/RF_Bin/script`, and `Materials/Parser_GU_Clean_English_Fixed_2019/gu_in`.
- **Open hazards:** `CTR-005` (`compile_game_catalog.py` assumes 4.15 37-table byte offsets `72/76/152/168` with no 4.55 guard) and `CTR-007` (Studio producer `examples/export_item_spr_sheets.rs` still writes to stale spaced `Synaptix Studio\dist\...`).
- **Guardrail:** Never overwrite `RFO_AoP_415/Client/DataTable/*` without explicit owner approval (active 4.55 test mode).
