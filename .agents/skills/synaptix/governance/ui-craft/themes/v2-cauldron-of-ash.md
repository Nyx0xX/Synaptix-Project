---
owner: synaptix-master
status: verified
last_verified_commit: 6362527
last_verified_date: 2026-12-25
source_paths:
  - SynaptixWebsite/Reforged Faith Online/packages/design-system/src/theme/themes.ts
---

# Theme `v2` — Cauldron of Ash (`v0` + Volcanic Ash Atmosphere & FX)

**Episode II** theme (`cauldron-of-ash`) built as a **volcanic ash & ember layer on top of [`v0` Default Upgraded](./v0-default-upgraded.md)** (sharing `v0` layout, typography `"Cinzel"` / `"Cormorant Garamond"` / `"Space Grotesk"` / `tabular-nums`, and geometry).

- **Brand mood:** Volcanic basalt, forged bronze, smoldering embers, and warm parchment ivory — disciplined and ominous. Never cartoonish bright orange/red fire gradients or muddy brown-on-brown text.
- **Label sync drift (pending Track 3):** `themes.ts:34` in `SynaptixWebsite` currently sets `episodeLabel: 'V0 · Cauldron'`; remap user-facing label to **`'V2 · Ash'`** once Track 3 updates the Website (keep internal `ThemeId` `'cauldron-of-ash'` unchanged).

## Cauldron Layer Delta (Over `v0`)

| Role | Value | Notes |
|---|---|---|
| Surfaces (`abyss` → `surface` → `elevated`) | `#0a0605` · `#130b09` · `#1c110e` | Warm volcanic obsidian — never pure `#000000` |
| Borders (`hairline` / `strong`) | `rgba(227, 203, 192, 0.16)` · `rgba(224, 159, 76, 0.46)` | `1px` crisp hairlines |
| Text (`primary` / `secondary` / `muted`) | `#fdf2ec` · `#e8d2c7` · `#b5998f` | Ember ivory; keep high contrast over `#130b09` |
| Accents (`gold` / `cinder` / `faction`) | `#e09f4c` · `#e86a48` · `#b84a4a` | Molten gold = primary CTA; cinder = sparing secondary highlight |
| Status (`success` / `warning` / `danger`) | `#5ea878` · `#e09f4c` · `#d9534f` | Distinct from ember accent so errors read cleanly |
| Atmospheric FX & 3D | Sparse drifting embers, warm bronze rim lighting, volcanic IBL | Web hero set: Infernal Dragonborn (`infernal-dragonborn/*.glb`) |

## Theme-Switching Invariants

- Every component must consume semantic tokens (never hardcoded `v1` cold-blue hexes) so switching `v0` ↔ `v1` ↔ `v2` updates chrome, borders, scrims, and focus rings cleanly.
- Update 3D IBL/accent hex and scrim warmth so frost-blue particles never clash with volcanic UI chrome.
