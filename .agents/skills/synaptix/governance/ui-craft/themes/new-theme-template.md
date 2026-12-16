---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths: []
---

# Template: Adding a New Versioned Theme (`v3+` / New Brand)

Use this blueprint when introducing a new RF Online episode (`v3-*`), a new standalone site under `SynaptixWebsite/`, or a customer white-label Launcher theme. Keep one file per theme so unrelated agents never load it.

## Steps

1. Create `governance/ui-craft/themes/<version>-<slug>.md` (e.g. `v3-elven-sanctum.md` or `client-acme-realm.md`).
2. Add the live token file(s) (`themes.ts`, `tokens.css`, `theme.json`, or `theme.rs`) to YAML `source_paths` so `verify_skill.py --check-staleness` tracks drift.
3. Add **one row** to `./INDEX.md` with scope, mode (`Dark`/`Light`), and approximate line count.
4. Run `python -B .agents\skills\synaptix\scripts\verify_skill.py --strict` and verify `0 error(s), 0 warning(s)`.

## Required Sections (Copy & Fill)

- **Brand identity (2–3 bullets):** Setting/mood in plain concrete imagery, target surfaces/products, and what this theme explicitly avoids (anti-slop & differentiation from `v1`/`v2`).
- **Typography:** Display, serif/lore (if game-facing), UI sans, and monospace stacks (must bundle/declare fonts; `tabular-nums` for data).
- **Color token table (exact live hex/rgba):**
  - Surfaces (`abyss` → `surface` → `elevated` → `inset` + `glass`/`scrim`)
  - Borders (`hairline`, `strong`, `accent`)
  - Text (`primary`, `secondary`, `muted`, `on-accent`)
  - Accents (1 primary + max 1–2 restrained secondary)
  - Semantic status (`success`, `warning`, `danger`, `info`) — must contrast cleanly against surfaces AND stay visually distinct from the primary accent
  - Optional faction colors (`Bellato`, `Cora`, `Accretia`) for game-facing UI
- **Geometry & motion:** Radii, chamfer (if any), easing curve, fast/base durations.
- **Emblem / sigil tint:** Confirm whether the theme re-tints the canonical **Ether Crest** / **Synaptix Hex Seal** ([../brand-emblems.md](../brand-emblems.md)) or supplies its own `assets/crest.svg`.
- **3D / atmosphere harmony (optional):** Matching IBL tint, fog/scrim warmth, and particle palette if rendered over WebGL or panoramic art.

## Contrast Gate (Before Marking `verified`)

- Body text vs surface: `>= 4.5:1`
- Primary button ink (`on-accent`) vs primary accent fill: `>= 4.5:1` (`>= 7:1` preferred for gold/bright fills)
- Active tab/pill badge vs active container background: visually distinct (never yellow-on-yellow or dark-on-dark)
