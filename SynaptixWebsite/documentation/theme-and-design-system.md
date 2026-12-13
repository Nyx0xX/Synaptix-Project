# Theme & Design System (`@reforged-faith/design-system`)

## Design Philosophy

Reforged Faith Online uses a dark-fantasy sci-fi aesthetic anchored in **Episode I: Ether of Heaven**, with built-in support for switching to **Episode II Preview: Cauldron of Ash** via `ThemeProvider`.

### CSS Custom Properties

| Token | Ether of Heaven | Cauldron of Ash | Usage |
| :--- | :--- | :--- | :--- |
| `--rfo-bg-abyss` | `#04070d` | `#0a0605` | Page canvas & modal backdrops |
| `--rfo-bg-surface` | `#070c15` | `#130b09` | Primary cards & panels |
| `--rfo-bg-elevated` | `#0b1220` | `#1c110e` | Table headers, slots, secondary buttons |
| `--rfo-text-primary` | `#eef5fd` | `#fdf2ec` | Headings & primary values |
| `--rfo-text-secondary` | `#cfdeef` | `#e3cbc0` | Body copy & table cells |
| `--rfo-text-muted` | `#7f93ab` | `#9e8177` | Labels, metadata, empty slot text |
| `--rfo-accent-gold` | `#d8b065` | `#e09f4c` | Primary actions, active borders, upgrade highlights |
| `--rfo-accent-secondary` | `#8fc9ea` | `#e86a48` | Ether/Ember highlights & telemetry |
| `--rfo-accent-faction` | `#a98fd4` | `#b84a4a` | Faction / Decem accents |
| `--rfo-border-hairline` | `rgba(207, 222, 239, 0.12)` | `rgba(227, 203, 192, 0.13)` | 1px structural hairlines |
| `--rfo-border-strong` | `rgba(216, 176, 101, 0.36)` | `rgba(224, 159, 76, 0.40)` | Focused modals & tooltips |

### Typography

Loaded in `applications/web-platform/index.html` from Google Fonts:
- `--rfo-font-display`: `'Cinzel', Georgia, serif` (Section titles, hero headlines, item names)
- `--rfo-font-serif`: `'Cormorant Garamond', Georgia, serif` (Lore subtitles & editorial copy)
- `--rfo-font-sans`: `'Space Grotesk', system-ui, sans-serif` (UI controls, tables, tabular numbers)

## Core UI Primitives

- `Panel`: `surface | elevated | abyss` backgrounds with 1px hairline border.
- `HairlineButton`: `primary | secondary | ghost | danger` variants with `loading` state.
- `StatusBadge`: `neutral | gold | ice | faction | success | warning | danger` tones with optional status dot.
- `SectionHeader`: Eyebrow, Cinzel title, serif subtitle, and right-aligned action slot.
- `DataTable`: Typed columns, empty states, and row click handlers.
- `ModalDialog` & `ConfirmationModal`: Escape-key accessible dialogs for destructive or high-privilege actions.
- `ItemSlot`:
  - Full-bleed RF sprite rendering (`60×60px` Paperdoll `lg`, `56×56px` Inventory/Bank `md`) with recessed dashed empty state vs elevated filled state.
  - Authentic **`Mod BorderGradeIcon`** 4-edge diagonal corner-glow borders across grades `0..11` (matching `GradeVisuals.cpp`; non-equipment items default to Grade `0` `#C8D9FF`).
  - Compact corner `+N` upgrade badge and stack quantity pill.
- `ItemTooltip` (Item Inspector):
  - Displays grade badge, grade-tinted border/title, and native RF Talic sprite icons (`/assets/talics/talic-0.png .. talic-13.png`) alongside recessed empty diamond sockets (`0..7`).
  - Restricts internal `Code:` visibility to authenticated Staff (`showItemCode`).
- **Inventory & Account Trunk Grids**: Supports both per-bag (`Bag I..V` / `Page I..V`) and full **`All Bags (100)`** / **`All Pages (100)`** simultaneous views.
