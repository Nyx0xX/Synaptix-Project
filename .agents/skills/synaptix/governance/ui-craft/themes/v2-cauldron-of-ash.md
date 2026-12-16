---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/packages/design-system/src/theme/themes.ts
---

# Theme `v2` — Cauldron of Ash (Episode II Preview)

**Episode II Preview** identity (`cauldron-of-ash`) currently live as the dual-theme option in `SynaptixWebsite/Reforged Faith Online` (aligned with future volcanic launcher themes).

- **Brand mood:** Volcanic basalt, forged bronze, smoldering embers, and warm parchment ivory — disciplined and ominous. Never cartoonish bright orange/red fire gradients or muddy unreadable brown-on-brown text.
- **Canonical typography:** Shared with Episode I for brand continuity — `"Cinzel"` (display), `"Cormorant Garamond"` (lore/editorial), `"Space Grotesk"` (UI/tech sans), monospace with `tabular-nums`.

## Core Tokens (`CAULDRON_OF_ASH_THEME`)

| Role | Value | Notes |
|---|---|---|
| Surfaces (`abyss` → `surface` → `elevated`) | `#0a0605` · `#130b09` · `#1c110e` | Warm volcanic obsidian — never pure `#000000` |
| Borders (`hairline` / `strong`) | `rgba(227, 203, 192, 0.16)` · `rgba(224, 159, 76, 0.46)` | `1px` crisp hairlines |
| Text (`primary` / `secondary` / `muted`) | `#fdf2ec` · `#e8d2c7` · `#b5998f` | Ember ivory; keep high contrast over `#130b09` |
| Accents (`gold` / `cinder` / `faction`) | `#e09f4c` · `#e86a48` · `#b84a4a` | Molten gold = primary CTA; cinder = sparing secondary highlight |
| Status (`success` / `warning` / `danger`) | `#5ea878` · `#e09f4c` · `#d9534f` | Distinct from ember accent so errors read cleanly |

## Theme-Switching Invariants

- Every component inside `Reforged Faith Online` MUST consume semantic CSS variables (never hardcoded `v1` cold-blue hexes) so switching `ether-of-heaven` ↔ `cauldron-of-ash` updates chrome, borders, scrims, and focus rings cleanly.
- If a 3D/WebGL stage or ambient shader renders behind `v2`, update its IBL/accent hex and scrim warmth so frost-blue particles do not clash with volcanic UI chrome.
