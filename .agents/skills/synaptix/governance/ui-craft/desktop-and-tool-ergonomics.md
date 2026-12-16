---
owner: synaptix-master
status: verified
last_verified_commit: f55aed9
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/crates/synaptix-studio/src/widgets.rs
  - SynaptixLicense/apps/license-manager/src/lib/api.ts
---

# Desktop & Operator Tool Ergonomics

Applies to `SynaptixLauncher`, `SynaptixAuthServer/panel`, `SynaptixLicenseManager` (Tauri v2 + Svelte 5), and `SynaptixStudio` (`eframe` / `egui` `0.37`). Read alongside [./core-craft-and-anti-slop.md](./core-craft-and-anti-slop.md).

## 1. Layout Density & Multi-Resolution Scaling

- **Design for `1280x800` minimum, crisp up to `4K` (`3840x2160`):** Never rely on fixed pixel assumptions that overflow at `1280x800` or leave barren voids on `1440p`/`4K`.
- **Master-detail & split panes:** For registries/lists (licenses, customers, accounts, EDF tables), prefer a sticky searchable left list paired with a structured right inspector/editor or a tight sortable tabular grid with instant status filter pills (`All`, `Active`, `Expiring`, `Revoked`).
- **Keep critical trust/state visible:** Surface key operational status (active license/offline grace LED, key fingerprint, branch/sync state, staged queue count) in a slim persistent rail or header strip without eating vertical workspace.
- **No hidden CLI cliffs:** If an operator task needs a common value (e.g. Guard wildcard `*`, preset mod names, live GitHub Pages URL, copyable config snippet, `Copy HWID`), provide a 1-click button/chip and inline safety warning when a dangerous empty default is active (e.g. `Guard Server` ON with `0` allowed mods).

## 2. Feedback, Modals & Destructive Safety

- **Immediate lightweight feedback:** Every copy, save, stage, and verify action MUST acknowledge completion (e.g. 1.5–2s `"Copied!"` label swap or non-intrusive `aria-live="polite"` toast).
- **Modal discipline:** Center modals cleanly over a dimmed backdrop scrim (`Esc` closes, click-outside closes unless an irreversible async job is running). Keep modal widths bounded (`420px–680px`) and scroll internal body content rather than clipping off-screen.
- **Post-create handoff:** When issuing a one-time or newly generated artifact (e.g. a `SYN-...` Studio license key), show a dedicated monospace handoff card with 1-click Copy and the exact next action (e.g. "Sign & Push to publish").
- **Destructive confirmation:** Never revoke, delete, clear saved keys, or push irreversible changes on a single accidental click without an explicit confirmation step.

## 3. Framework-Specific Pitfalls (Verified in Live Code)

- **Svelte 5 `$state` proxy trap (`SynaptixLicense` `api.ts`):** Never call `structuredClone` directly on a Svelte 5 `$state` reactive proxy (throws `DataCloneError`). Use plain JSON cloning (`JSON.parse(JSON.stringify(...))`) plus defensive array copies.
- **Svelte 5 / Tauri startup flash:** Keep Tauri windows hidden until theme/spec is loaded; disable text selection on structural chrome while keeping hashes, IDs, logs, and errors explicitly selectable.
- **`egui 0.37` `Layout::right_to_left(Align::Center)` trap (`SynaptixStudio` `widgets.rs`, fixed `f55aed9`):** **NEVER** call `ui.with_layout(Layout::right_to_left(Align::Center), ...)` directly inside a vertical `Modal` or `ui` without wrapping it in `ui.horizontal(|ui| { ... })` (or `allocate_ui_with_layout` with explicit height). In `egui 0.37`, bare `right_to_left(Align::Center)` grabs the full remaining viewport height, vertically centering the button and clipping the top of the modal off-screen.
- **Desktop secret hygiene:** Mask raw HWIDs/tokens in shared logs and dashboards by default; never render private key material (`.key`, `vault.json` seeds) on screen.
