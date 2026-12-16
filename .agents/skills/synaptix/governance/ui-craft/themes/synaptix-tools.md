---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/crates/synaptix-studio/src/theme.rs
  - SynaptixLicense/apps/license-manager/src/app.css
---

# Internal Tooling Themes (`synaptix-tools`)

Operator and creator desktop tools intentionally **separate** from player-facing serif/lore themes (`Cinzel`/`Cormorant`). They prioritize long-session legibility, precision data density, and instantaneous state scanning (Linear / JetBrains / Swiss-grid instrument craft). For brand marks, use the canonical **Synaptix Hex Seal** (or compact **Ether Crest** spinner for loading) from [../brand-emblems.md](../brand-emblems.md) tinted with the tool's accent (gold for License Manager, teal for Studio).

## 1. `SynaptixLicenseManager` — Obsidian-Gold Tactical Vault (`app.css`)

- **Brand mood:** High-trust cryptographic signing vault — restrained antique gold over deep slate-obsidian, crisp hairlines, calm authority.
- **Typography:** `'Segoe UI', system-ui, -apple-system, sans-serif` (UI) + `'Cascadia Mono', 'JetBrains Mono', Consolas, monospace` (`tabular-nums` for keys, fingerprints, diffs, revisions).
- **Geometry & motion:** `--radius: 4px`, `--radius-lg: 6px`, `--dur-fast: 140ms`, `--dur-base: 240ms`, `--ease-out: cubic-bezier(0.22, 1, 0.36, 1)`.

| Role | Value | Notes |
|---|---|---|
| Surfaces (`void` → `chrome` → `panel` → `panel-alt` / `inset`) | `#0b0e14` · `#0f131c` · `#121722` · `#181f2e` · `#0c1018` | Pair with subtle top inner specular `1px` highlight |
| Borders (`border` / `hover` / `accent` / `divider`) | `rgba(148,163,184,0.14)` · `0.28` · `rgba(212,168,79,0.42)` · `0.10` | Active bg `rgba(212,168,79,0.13)` |
| Text (`primary` / `secondary` / `muted`) | `#eef2f7` · `#a8b3c7` · `#6c788e` | `on-accent`: `#0b0e14` (`>= 7:1` on gold) |
| Accents & Status (`gold` / `bright` / `info` / `ok` / `warn` / `danger`) | `#d4a84f` · `#f0c975` · `#58b7d4` · `#3fcf8e` · `#e5a93c` · `#e55b69` | Never stack yellow/gold badge text on active gold pill |

## 2. `SynaptixStudio` — Teal-Slate Technical Workbench (`theme.rs`, `egui`)

- **Brand mood:** Precision game-data & sprite IDE — cool dark slate surfaces with surgical teal accent and distinct syntax colors for binary EDF/DAT field types.

| Role | Value | Notes |
|---|---|---|
| Surfaces (`sidebar` → `canvas` → `panel-sub` → `main` → `card` → `hover` → `active`) | `#0D1015` · `#11141C` · `#151922` · `#181D27` · `#1F2532` · `#2C3547` · `#333E54` | Alternating row: `#1B202C` |
| Borders (`border` / `light` / `hover`) | `#283041` · `#364158` · `#4B5A7A` | Crisp `1px` strokes |
| Text (`primary` / `secondary` / `muted` / `dim`) | `#E6EAF2` · `#A6B1C6` · `#78849E` · `#525D75` | Accent text `#7EE8DE` |
| Accents & Status (`teal` / `hover` / `solid` / `ok` / `amber` / `danger`) | `#2EC4B6` · `#45D6C8` · `#1D847C` · `#4ED18B` · `#EEC36E` · `#EB6F7C` | Distinct from License Manager gold so operators never confuse windows |
| EDF Data Syntax (`code`/`str`/`int`/`float`/`hex`/`nibbles`/`raw`/`zero`) | `#63D6C8` · `#F2CE8A` · `#82BBF8` · `#64DC9E` · `#C9A0FA` · `#E3A896` · `#96A0B8` · `#4B556E` | Preserve across parser grids & inspectors |
