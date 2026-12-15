---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/crates/synaptix-sprite/src/format.rs
  - SynaptixStudio/crates/synaptix-sprite/src/codec.rs
  - SynaptixStudio/crates/synaptix-sprite/src/ops.rs
  - SynaptixStudio/crates/synaptix-sprite/src/item_atlas.rs
---

# `synaptix-sprite` Codec and Atlas Invariants

## Bounds & Header Validation

- `MAX_TEXTURE_DIM = 16_384` (`format.rs`, enforced across `format.rs`, `codec.rs`, `ops.rs`, `item_atlas.rs`).
- `parse_spr_bytes` caps `num_sections <= 1024`, `num_images <= 65535`, checks `remaining / 24`, and uses `checked_add(data_size)`.
- Uncompressed DDS headers require `DDSD_PITCH` (`0x0000_100F`) + `width.checked_mul(bpp)` — never `DDSD_LINEARSIZE` (`0x0008_1007`) (`ops.rs`).

## Encoding, Mips & Save Asymmetry

- **Save asymmetry (critical):** Unlike Parser (`doc.rs` atomic temp + `.synaptix-backup/`), `SpriteDocument::save_to` (`format.rs`) writes directly via `fs::write` with **NO temp file and NO `.synaptix-backup/`**.
- `SpriteDocument::save_to` drops stale `trailing_mips` and rebuilds a single-mip header whenever `entry.dirty` or dimensions change.
- BC1/BC2/BC3 subrect patching (`codec.rs`) re-encodes only overlapping 4×4 blocks (`texpresso` `IterativeClusterFit`); DXT1 warns on 1-bit alpha loss (`format.rs`, `widgets.rs`).
- `item_atlas.rs` enforces `checked_add` and `checked_next_power_of_two() <= MAX_TEXTURE_DIM`.
