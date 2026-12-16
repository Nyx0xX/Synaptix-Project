---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLauncher/src/fx/Crest.svelte
  - SynaptixLauncher/themes/ether-of-heaven/assets/crest.svg
  - SynaptixAuthServer/panel/public/themes/alpine-frost/assets/crest.svg
  - SynaptixGuard/src/client/ui/EtherKit.h
  - SynaptixGuard/src/client/ui/RecreateLobby.cpp
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/shared-interface/Masthead.tsx
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/shared-interface/EntranceCurtain.tsx
---

# Iconic Brand Emblems & Spinning Sigils

Canonical vector/procedural brand marks shared across the Synaptix ecosystem. **Never invent a random generic logo, star, or shield SVG** when a brand mark is needed — reuse one of these two marks and bind its colors to the active theme's tokens.

## 1. The Ether Crest (4-Point Star / Astrolabe Sigil)

Primary emblem for **Reforged Faith Online** (`v1` Ether of Heaven, Launcher, Website, Auth Panel, and in-game Lobby) and loading/waiting cues.

| Surface | Source | ViewBox / Scale | Signature Motion |
|---|---|---|---|
| **Launcher Hero** | `SynaptixLauncher/src/fx/Crest.svelte:10-61` | `120×120` (default `84px`; `BrandMark` `76px`) | Outer dashed ring (`44s linear infinite`); 4-point star (`0°→180°→0°`, `scale 1→1.03`, `9s ease-in-out`); radial glow (`9s`); gated by `:root[data-shimmer='1']` |
| **In-Game Lobby** | `RecreateLobby.cpp:168-204`, `EtherKit.h:148-153` (`Ether::Star`) | Procedural `u` scale | Exact ImGui parity: dashed ring `t * Tau / 44`, breathing star `outer=23u` / `inner=9.6u` (`9s`, `breathe * Tau / 2`), stroke draw-in intro, waiting cue (`:372-378`), compact button star (`t * Tau / 14`) |
| **Website Masthead** | `Masthead.tsx:127-144`, `ether-shell.css:277-282` | `64×64` (`35×35` px) | Static compact mark (`ring-a` `r=27`, 4 ticks, 4-point star, `r=9` + `r=4.4` core) via `currentColor` |
| **Website Curtain** | `EntranceCurtain.tsx:41-67`, `ether-shell.css:1265-1283` | `100×100` (`72×72` px) | Counter-rotating orbits (`18s` / `27s reverse`), frozen when `#curtain.done` |
| **Static SVG** | `SynaptixLauncher/themes/ether-of-heaven/assets/crest.svg` *(light: `panel/public/themes/alpine-frost/assets/crest.svg`)* | `120×120` | Outer ring `r=54`, dashed `r=46`, dual 4-point star, 4 cardinal diamonds (ice/brass) |

### Canonical Animated SVG Geometry (`120×120`, from `Crest.svelte`)

- **Outer rings:** `r=48` subtle track (`0.18` opacity) + dashed `r=48` (`stroke-dasharray="6.7 1.68 6.7 10.05"`, `0.48` opacity).
- **Cardinal ticks:** 4 round-cap strokes at N/E/S/W (`12..23` and `97..108` along centerlines `60`).
- **4-point star ("shuriken"):** `d="M60 19 L72 48 L101 60 L72 72 L60 101 L48 72 L19 60 L48 48 Z"` (`fill-opacity="0.18"`, `stroke-width="2.1"`, `stroke-linejoin="round"`).
- **Core:** inner ring `r=16` (`0.52` opacity), solid core `r=7.8` (`0.92`), bright center `r=3.2` (`0.95`), radial glow `r=56`.

## 2. The Synaptix Hex Seal (Platform / Security Mark)

Companion mark for **Synaptix engineering & security tools** (`RecreateLobby.cpp:389-409`, `SynaptixLicenseManager` vault brand mark, trust seals, `SynaptixStudio` about/splash):

- Pointy-top 6-sided hexagon shield (`-Tau/4 + k*Tau/6`, outer `r` + inner `0.7r`), dark vertical gradient fill, accent outer stroke (`0.6` opacity), hairline inner stroke (`0.16`).
- Centered pulsing 4-point star (`outer=0.5r`, `inner=0.17r`, `3.2s` sine pulse).
- Optional subtle rotating 4-segment scanning arc (`r * 1.38`, `3.6s` revolution) and soft expanding pulse ring (`4.5s` cadence).

## 3. Usage & Performance Rules

- **Theme color binding:** Always tint via `currentColor` or semantic theme CSS tokens (`gold` for `v1` Ether & `SynaptixLicenseManager`, `burnished brass` for `Alpine Frost`, `molten gold` for `v2` Cauldron, `teal` for `SynaptixStudio`, `ice` for Guard seal).
- **Motion discipline:** Animate strictly `transform` and `opacity` with `transform-box: view-box; transform-origin: center`. Keep ambient speeds calm (`9s–44s`); never spin aggressively except briefly on active loading states.
- **Accessibility & idle stop:** Add `aria-hidden="true"` when paired with visible brand text, disable all rotation/pulse under `@media (prefers-reduced-motion: reduce)`, and pause animations once an overlay/curtain is hidden (`#curtain.done`, off-screen tabs).
