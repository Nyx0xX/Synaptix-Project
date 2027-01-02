# SynaptixData Master Assets

Stores lossless master textures (`PNG`, `EXR`) and canonical `JSON` sprite atlas metadata exported from read-only legacy `.spr` archives or authored directly for **Reforged Faith Online**.

## Phase 1 Policy (Desktop Only)

- Icons and UI sprite sheets are stored as lossless `PNG` (and optional lossless `WebP` where requested). **Never** emit lossy WebP for icons.
- Git LFS is **not** configured in Phase 1; large binary master packs will be migrated to Git LFS tracking rules in a later phase once the master asset corpus stabilizes.
