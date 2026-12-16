---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/packages/design-system/src/theme/themes.ts
  - SynaptixLauncher/themes/ether-of-heaven/tokens.css
  - SynaptixAuthServer/panel/public/themes/alpine-frost/tokens.css
  - SynaptixAuthServer/panel/public/themes/alpine-frost/theme.json
---

# Theme `v1` — Ether of Heaven (Episode I)

Flagship **Episode I** identity for **Reforged Faith Online** across `SynaptixWebsite`, `SynaptixLauncher` (`themes/ether-of-heaven/`), `SynaptixAuthServer/panel` (`public/themes/ether-of-heaven/`), and in-game `EtherKit.h`.

- **Brand mood:** High-altitude arctic cathedral meets cold orbital steel — restrained, aristocratic, and mythic. Never warm/neon cyberpunk or flat corporate gray.
- **Canonical typography:**
  - Display: `"Cinzel", "Times New Roman", serif` (headings, hero titles, realm crests)
  - Lore / editorial serif: `"Cormorant Garamond", Georgia, serif` (subtitles, flavor, italic callouts)
  - Technical / UI sans: `"Space Grotesk", "Segoe UI", system-ui, sans-serif` (controls, tables, HUD)
  - Monospace: `"Cascadia Mono", Consolas, monospace` (with `tabular-nums`)
- **Geometry & motion:** `--radius: 2px`, `--chamfer: 10px`, `--blur: 14px`, `--ease-out: cubic-bezier(0.16, 1, 0.3, 1)`, `--dur-fast: 180ms`, `--dur-base: 450ms`.
- **Canonical emblems:** Use the spinning **Ether Crest** (4-point star sigil) and companion **Synaptix Hex Seal** — exact SVG geometry, `crest.svg` paths, and `44s`/`9s` rotation specs live in [../brand-emblems.md](../brand-emblems.md).

## Dark Variant — `ether-of-heaven` (Primary)

| Role | Token / Value | Notes |
|---|---|---|
| Surfaces (`abyss` → `surface` → `elevated` → `ink-600`) | `#04070d` · `#070c15` · `#0b1220` · `#101a2b` | Glass: `rgba(7, 12, 21, 0.52)` / deep `0.74` |
| Borders (`hairline` / `rule-strong` / `gold-strong`) | `rgba(207,222,239,0.14)` · `rgba(238,245,253,0.26)` · `rgba(216,176,101,0.42)` | Always `1px` |
| Text (`primary` / `secondary` / `muted` / `dim`) | `#eef5fd` · `#d4e2f2` (`#cfdeef` launcher) · `#93a9c4` · `#5a7390` | Frost-white hierarchy |
| Accents (`gold` / `gold-high` / `ice` / `decem-violet`) | `#d8b065` · `#f0d7a0` · `#8fc9ea` · `#a98fd4` | Gold = primary CTA; ice/violet = restrained highlights |
| Status (`success` / `warning` / `danger`) | Web `#4ea885` · `#d8b065` · `#c95a5a` *(Launcher `#7fd6a4` · `#e0b25a` · `#e07a86`)* | Tuned to cold steel |
| Factions (`Bellato` / `Cora` / `Accretia`) | `#e3c27a` · `#a98fd4` · `#d9606c` | Use strictly for race semantics |

## Light Variant — `alpine-frost` (AuthServer Panel)

Episode I daylight companion (`colorScheme: "light"`, `shimmer: false`, `subtleGlow: false`): glacial plates, deep slate ink, and burnished brass — **never sterile `#ffffff` blinding white**.

| Role | Value |
|---|---|
| Surfaces (`ink-900` → `800` → `700` → `600`) | `#e1ebf4` · `#edf4fa` · `#f7fbff` · `#e8f0f8` |
| Text (`primary` → `secondary` → `muted` → `dim`) | `#13293b` · `#263f55` · `#415971` · `#4c6175` |
| Accents (`gold` / `gold-high` / `on-gold` / `ice` / `violet`) | `#86601f` · `#6b4614` · `#ffffff` · `#245d7d` · `#62498b` |
| Status (`ok` / `warn` / `err`) | `#176345` · `#765013` · `#a0273c` |
