---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-17
source_paths:
  - SynaptixStudio/crates/synaptix-sprite/src/format.rs
  - SynaptixStudio/crates/synaptix-sprite/src/codec.rs
  - SynaptixStudio/crates/synaptix-sprite/src/ops.rs
  - SynaptixStudio/crates/synaptix-sprite/src/item_atlas.rs
---

# `synaptix-sprite` Codec and Atlas Invariants

## Bounds & Header Validation

- `MAX_TEXTURE_DIM = 16_384` (`format.rs`; note `parse_spr_bytes`, `ops.rs` `build_dds_header`, and `export_contact_sheet_png` do not enforce it directly).
- `parse_spr_bytes` caps `num_sections <= 1024`, `num_images <= 65535`, checks `remaining / 24`, and uses `checked_add(data_size)`. **Native 4.15 client `.SPR` limits (`sub_8B80F0`/`sub_8DB380`):** `< 16` sections (max `15`), **5 `D3DFORMAT`s only** (`DXT1`, `DXT5`, `A8R8G8B8`, `R5G6B5`, `A1R5G5B5`; rejects `DXT2/3/4`, `R8G8B8`, `X8R8G8B8`, `A4R4G4B4`), and `sub_747400` divides `width_rf`/`height_rf` (diverging from `item_atlas.rs:113` `actual_width`).
- Uncompressed DDS headers require `DDSD_PITCH` (`0x0000_100F`) + `width.checked_mul(bpp)` — never `DDSD_LINEARSIZE` (`0x0008_1007`) (`ops.rs`).

## Encoding, Mips & Save Asymmetry

- **Save asymmetry (critical):** Unlike Parser (`doc.rs` atomic temp + `.synaptix-backup/`), `SpriteDocument::save_to` (`format.rs:497-567`, inherited by all 3 non-test callers: `sprite_view.rs`, `item_importer.rs`, `apply_tw455_itemspr.rs`) writes `.dds`/`.spr`/`.bmp`/`.png` directly via `fs::write`/`image::save_with_format` with **NO temp file and NO `.synaptix-backup/`**, leaves `entry.dirty`/`self.path` unchanged, and drops `trailing_mips` on dirty/resized standalone `.dds` (`L523-539`).
- BC1/BC2/BC3 subrect patching (`codec.rs`, plus `Dxt2`/`Dxt4` pass-through at `:5-12`) re-encodes only overlapping 4×4 blocks (`texpresso` `IterativeClusterFit`); `format.rs` exposes `is_dxt1()` while the DXT1 1-bit alpha-loss warning is UI-only (`widgets.rs`); watch PoT `UniformCell` misclassification in `autodetect.rs:123-157`.
- `item_atlas.rs` enforces `checked_add` and `checked_next_power_of_two() <= MAX_TEXTURE_DIM`.
