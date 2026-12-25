---
owner: synaptix-master
status: verified
last_verified_commit: 6362527
last_verified_date: 2026-12-25
source_paths:
  - SynaptixWebsite/Reforged Faith Online/packages/design-system/src/theme/themes.ts
  - SynaptixLauncher/themes/ether-of-heaven/tokens.css
---

# Theme `v1` — Ether of Heaven (`v0` + Ether Atmosphere & FX)

Flagship **Episode I** theme for **Reforged Faith Online**. Built as an **Ether atmosphere & FX layer on top of [`v0` Default Upgraded](./v0-default-upgraded.md)** (reusing `v0` dark obsidian surfaces, typography, geometry, status, and faction tokens).

- **Brand mood:** High-altitude arctic cathedral meets cold orbital steel — restrained, aristocratic, and mythic. Never warm/neon cyberpunk or flat corporate gray.
- **Canonical emblem:** Spinning **Ether Crest** (4-point star sigil, `44s` / `9s`) and companion **Synaptix Hex Seal** — exact SVG geometry lives in [../brand-emblems.md](../brand-emblems.md).

## Ether Layer Delta (Added Over `v0`)

| Layer | Addition / Override | Notes |
|---|---|---|
| Secondary accents (`ice` / `cyan` / `decem-violet`) | `#8fc9ea` · `#7ee0dc` · `#a98fd4` | Glacial highlights layered cleanly over `v0` brushed silver `#c9d6e3` (`#d8b065` semantic-only) |
| Atmospheric FX | Aurora ribbons, drifting frost/snow motes, soft horizon mist, mirror-ice shimmer | Strictly subtle & GPU-composited (`transform`/`opacity`, respect `prefers-reduced-motion`) |
| 3D / Stage / Backdrop | Floating obsidian & sapphire-ice cathedral sanctuary, cool glacial HDR IBL | Matching `EtherStageEngine` (Web), Launcher hero, and Antigravity `synaptix-theme` |
| Hero set (`SynaptixWebsite`) | Absolute Zero (`absolut-zero/*.glb`) | `HERO_ASSET_VERSION = 'hero-dual-v3'` |

## Retired Light Companion (`alpine-frost`)

- **Owner decision (`2026-12-25`):** `alpine-frost` (`SynaptixAuthServer/panel/public/themes/alpine-frost/`) is **RETIRED** from the canonical Synaptix theme standard (pending Track 2 cleanup in `SynaptixAuthServer/panel/`). Do **not** propagate light-mode variants to Website, Launcher, Studio, or Godot Client.
