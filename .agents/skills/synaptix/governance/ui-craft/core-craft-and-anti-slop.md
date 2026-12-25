---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths: []
---

# Core UI Craft & Anti-AI-Slop Standard

Universal visual engineering law across **all** Synaptix surfaces (web, launcher, admin panel, license manager, and Studio). Brand colors and fonts live strictly in `./themes/` — never hardcode one theme's palette into another.

## 1. Anti-AI-Slop Prohibitions (Hard NO-GOs)

- **No generic AI-SaaS clichés:** Never introduce purple/indigo/cyan gradient hero cards, neon rainbow glow spam, multi-color blurred blob backgrounds, bubbly `rounded-2xl` pill soup, or emoji clutter inside product chrome.
- **No decorative stat spam:** Never pad a screen with hollow 4-column KPI cards, fake sparklines, or redundant hero banners. Every pixel must serve navigation, status clarity, or operator action.
- **No flat "one-gray" stacking:** Never stack identical background fills on top of each other without a clear surface step (`abyss` → `surface` → `elevated` → `inset`) and a crisp `1px` hairline border.
- **No accidental contrast collisions:** Never place accent text/badges on matching solid accent fills, bright text over bright glass/snow without a scrim, or muted text below WCAG AA contrast (`>= 4.5:1` body, `>= 3:1` large text/UI chrome; `>= 7:1` dark ink on solid accent primary buttons).
- **No generic default system look:** Never leave unstyled browser scrollbars, raw white focus boxes, default OS dropdown chrome on dark themes without `color-scheme`, or dead interactive controls without hover/active/disabled states.

## 2. Structural Craft & Hierarchy

- **Three-tier depth:** Separate recessed canvas/void, primary panel surfaces, and elevated cards/modals with deliberate luminance steps (plus a subtle `1px` top-edge inner highlight `inset 0 1px 0` on dark metallic/obsidian surfaces).
- **Sharp architectural geometry:** Prefer crisp radii (`2px–6px`) and intentional chamfers (game-facing shells) over soft consumer rounding. Keep borders razor-thin (`1px`) and low-opacity; reserve strong accent borders for active/selected/focused states only.
- **Typographic discipline:**
  - Use the active theme's display/serif/sans/mono hierarchy consistently — never mix unapproved fonts.
  - Enforce `font-variant-numeric: tabular-nums` on **every** number, table column, countdown, price, user cap, revision, timestamp, hash, and fingerprint so values align and never jitter.
  - Use tracked uppercase micro-eyebrows sparingly to anchor dense sections; pair with calm, scannable body prose (`line-height: 1.45–1.6`).
- **One primary action per view/modal:** Only one button carries the solid accent fill; secondary actions use hairline/ghost surfaces; destructive actions use restrained semantic crimson (with confirmation for irreversible ops).
- **Deliberate copy & iconography:** Use crisp, uniform-stroke custom/SVG icons (never raw Unicode emojis in toolbars/buttons). Keep labels concise, domain-accurate, and free of hype or filler text.

## 3. Motion, Accessibility & Modern Web

- **GPU-composited motion only:** Animate strictly `transform` and `opacity` (never `width`, `height`, `max-height`, `top`/`left`, `letter-spacing`, or `filter: blur()`). Use the active theme's snappy easing curves (`140ms–240ms` UI feedback; longer only for cinematic hero transitions).
- **Honor reduced motion:** Wrap non-essential transitions and ambient shaders/particles in `prefers-reduced-motion: reduce`.
- **Keyboard & focus hygiene:** Every interactive control MUST expose a clear `:focus-visible` ring using the theme accent. Support `Esc` to close modals/popovers, `Enter` to submit active forms, `role="alert"` for blocking errors, and `aria-live="polite"` for toasts/status updates.
- **No-login modern web baseline:** On HTML/CSS/JS tasks, pair this leaf with the installed **`modern-web-guidance`** skill (native `<dialog>`, popover/anchor APIs, container queries, `color-scheme`, modern form validation).

## 4. Mandatory Visual & Runtime QA Gate

- Before closing any visual/UI change on web or Tauri frontends, verify in a **real browser** via **`chrome-devtools-plugin`** across target viewports (desktop `1280x800` & `1920x1080`, plus `3840x2160` for `SynaptixWebsite` 4K work):
  1. `0` console errors, `0` uncaught exceptions, `0` unexpected failed network requests.
  2. Inspect every touched tab, modal, empty state, error state, active-pill contrast, and dual-theme mode (if supported).
  3. Confirm zero overflow/clipping, zero overlapping rails/bars, and clean unmount/disposal for any WebGL/canvas view.
  4. Stop any temporary dev server cleanly before reporting completion.
