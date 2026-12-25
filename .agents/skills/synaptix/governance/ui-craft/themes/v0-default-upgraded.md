---
owner: synaptix-master
status: verified
last_verified_commit: 6362527
last_verified_date: 2026-12-25
source_paths:
  - SynaptixWebsite/Reforged Faith Online/packages/design-system/src/theme/themes.ts
  - SynaptixLauncher/themes/ether-of-heaven/tokens.css
---

# Theme `v0` — Default Upgraded (Dark Base Foundation)

Canonical **shared dark base foundation** across **Reforged Faith Online** (`SynaptixWebsite`, `SynaptixLauncher`, `SynaptixAuthServer/panel`, `SynaptixClient` Godot 4.8, and in-game `EtherKit.h`). Every episodic theme (`v1`, `v2`, `v3+`) layers its own atmospheric vibe and VFX **on top of `v0`**.

- **Brand mood:** Clean, restrained, modern dark obsidian + **brushed silver / platinum** (`#c9d6e3`) — **zero episode-specific FX** (no snow, no aurora, no embers, no volcanic ash, no themed sanctuary backdrops) and zero generic dark+gold AI-template look.
- **Combo Accent Architecture (`owner decision 2026-12-25`):**
  - **Global `v0` Base (`Opsi 1`):** Brushed Silver / Platinum (`#c9d6e3` / `#e8f0f7`) for primary CTAs, active tabs, and focus rings across neutral surfaces (landing, login, admin panel, launcher shell).
  - **Dynamic Race Accent (`Opsi 4`):** On race-bound surfaces (**character select, account profile, and in-game HUD**), keep the `v0` obsidian + silver frame and tint using the player's faction token (**Bellato** `#e3c27a`, **Cora** `#a98fd4`, **Accretia** `#d9606c`).
  - **In-game HUD override (`owner decision 2026-12-25`):** In the in-game HUD, race colour marks **player identity only** (portrait ring, level badge, race name, own map arrow, chosen character). Active tabs, borders, and highlights stay silver, because a Bellato HUD turned fully gold.
  - **Gold Semantic Scope (`value_gold` vs `accent_gold`):** Antique gold (`#d8b065`) is **no longer** the global UI accent; reserve it strictly for **Dalant/Gold currency, VIP status, rare loot/tier badges, and Bellato faction identity** (`SynaptixClient` uses `value_gold` for this; legacy `accent_gold` now aliases the active UI accent, silver in `v0`).
- **Canonical typography (shared across `v0`–`v2`):**
  - Display: `"Cinzel", "Times New Roman", serif` (headings, hero titles)
  - Lore / editorial serif: `"Cormorant Garamond", Georgia, serif` (subtitles, flavor)
  - Technical / UI sans: `"Space Grotesk", "Segoe UI", system-ui, sans-serif` (controls, tables, HUD)
  - Monospace: `"Cascadia Mono", Consolas, monospace` (`tabular-nums`)
- **Geometry & motion:** `--radius: 2px`, `--chamfer: 10px`, `--blur: 14px`, `--ease-out: cubic-bezier(0.16, 1, 0.3, 1)`, `--dur-fast: 180ms`, `--dur-base: 450ms`.

## Base Tokens (Dark, No Atmospheric FX)

| Role | Token / Value | Notes |
|---|---|---|
| Surfaces (`abyss` → `surface` → `elevated` → `ink-600`) | `#04070d` · `#070c15` · `#0b1220` · `#101a2b` | Glass: `rgba(7, 12, 21, 0.52)` / deep `0.74` |
| Borders (`hairline` / `rule-strong` / `accent-strong`) | `rgba(207,222,239,0.14)` · `rgba(238,245,253,0.26)` · `rgba(201,214,227,0.36)` | Always `1px` |
| Text (`primary` / `secondary` / `muted` / `dim`) | `#eef5fd` · `#d4e2f2` · `#93a9c4` · `#5a7390` | Frost-white hierarchy |
| Global primary accent (`silver` / `silver-high`) | `#c9d6e3` · `#e8f0f7` | Global CTAs, active rules & focus rings (`#070c15` dark ink on fill) |
| Semantic gold (`gold` / `gold-high`) | `#d8b065` · `#f0d7a0` | **Semantic only:** currency, VIP, rare loot, Bellato |
| Status (`success` / `warning` / `danger`) | Web `#4ea885` · `#d8b065` · `#c95a5a` *(Launcher `#7fd6a4` · `#e0b25a` · `#e07a86`)* | Distinct from silver primary accent |
| Dynamic faction accents (`Bellato` / `Cora` / `Accretia`) | `#e3c27a` · `#a98fd4` · `#d9606c` | Active tint on char-select and profile; identity marks only in the in-game HUD |

## Layering Rule

- **Never bake episode FX into `v0` components.** Consume semantic CSS/theme tokens so swapping `v0` ↔ `v1` (Ether) ↔ `v2` (Ash) swaps atmosphere, accent highlights, and ambient shaders cleanly with zero layout rewrite.
- **Retired:** `alpine-frost` light mode is **not** a canonical theme version (`owner decision 2026-12-25`); keep all player/operator product surfaces dark-first.
