# Theme pack template (Episode 2 and beyond)

Copy this folder to `themes/<your-id>/` (id: `a-z`, `0-9`, `-`, 3–40 chars, equal to the folder name),
then edit data only. A pack contains **no JavaScript**; the launcher rejects anything that does.

| File | Purpose |
|---|---|
| `theme.json` | Manifest (schema 1): id, name, episode, `shell`, window size, stylesheets, fonts, assets, copy, feature flags |
| `tokens.css` | `:root` variables. Must define every token listed below |
| `theme.css` | Optional personality hooks (see below) and extra rules; `url()` must be pack-relative |
| `copy.json` | Visible strings. Missing keys fall back to the bundled English copy |
| `fonts/` | `.woff2` only; include the licence as `.txt` |
| `assets/` | `.png .jpg .webp .svg .ogg .mp3 .wav .webm` |

## Required tokens
`--ink-900 --ink-800 --ink-700 --ink-600 --glass --glass-deep --rule --rule-strong`
`--frost-100 --frost-200 --frost-400 --frost-600`
`--gold --gold-high --gold-dim --ice --violet`
`--status-ok --status-warn --status-err`
`--faction-bellato --faction-cora --faction-accretia`
`--font-display --font-lore --font-tech`
`--ease-out --ease-io --dur-fast --dur-base --dur-slow`
`--radius --chamfer --blur`

## Optional hooks (used when present)
`--hero-veil` (gradient over the hero image),
`--title-tracking`, `--title-case`, `--plate-edge`, `--start-glow`, `--mote-colour` (`r, g, b`).

## Assets the widgets look up by name (URLs in custom properties are avoided on purpose)
`assets.crest` (brand mark) and `assets.panorama` (hero backdrop). Omit either to hide it.

## Rules the loader enforces
Relative forward-slash paths, no `..`; file ≤ 24 MB, pack ≤ 64 MB, JSON ≤ 128 KB; no `@import`,
`expression(`, `javascript:` or non-relative `url()`; SVG without scripts or event attributes; no symlinks.
Start from `themes/dummy-ember` for the smallest working example.
