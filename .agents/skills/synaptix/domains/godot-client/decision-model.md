---
owner: godot-client
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/_claude_team_hq/TEAM_RULES.md
  - SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md
---

# Godot Client — Client-Specific Decision Rules

> **General decision model (source order, risk classes, authority, certainty, unknown cases):** read [../../governance/decision-model.md](../../governance/decision-model.md) and [../../governance/decision-authority.md](../../governance/decision-authority.md) first. This leaf adds **only** what is specific to `SynaptixClient/`.

## 1. Product Identity (Three Rules)

RF Online as its players remember it, on a modern engine: the original's rules and content, today's look, one server that decides.

- **Server owns game truth:** Client displays state and requests actions — never invents HP, items, positions, permissions, or prices.
- **Original owns content:** Models, names, numbers, and keys come from RF 4.15 data or the native client; missing items are marked missing, never substituted silently.
- **Owner owns taste & risk:** Look, controls, quality tiers (`ULTRA`/`EXTREME` never pay for a weak laptop), and live installs belong to the owner.

## 2. Client Cause Chains (Fix the First Broken Link)

- **Visual/asset chain:** original RF file → `tools/` converter → `godot/assets/` → loader → scene → screen. *Example: missing death clip = converter fix (`Antigravity Track 7`), not a hand-dropped `.glb`.*
- **Gameplay/network chain:** `SynaptixZoneServer` → wire packet → `gdext/crates/synaptix-protocol` → `client_session.gd` → UI/world. *Example: shifted column in map file vs. server table → server table wins.*

## 3. Client-Specific Irreversible Boundary

- `SynaptixClient/godot/assets/` and `_claude_*_drop/_backups/` are **not in Git**: overwriting a remastered asset (`protected_generated.json`, `resources.glb`) or deleting `_backups/` is **Irreversible** — stop and ask the owner.
- Never run `git checkout`, `restore`, `stash`, or `clean` on `SynaptixClient/` (line-ending drift breaks installer hash checks).
- Check [../../state/decisions.md](../../state/decisions.md) before asking the owner about client layout, keys, branding, quality tiers, or VFX installs.
