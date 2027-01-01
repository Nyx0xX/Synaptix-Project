---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths: []
---

# Project Decision Log

> **Mandatory rule:** Search this log **before** asking the owner anything. Only the owner may change an `owner` entry. Entries marked `on hold` ("jangan dulu") must **not** be reopened until the owner brings them up. Move replaced entries to `state/decisions-archive.md` when approaching 150 lines; never delete history.

## Owner Decisions

**D-001** | `2026-12-31` | owner | `active`
- Q: How do players enter the game? → **The launcher stays the way into the game.**
- Words: `"Ya, tetap launcher"` | Scope: Tracks 2 & 7 | Reopen if: owner asks | Replaces: —

**D-002** | `2026-12-31` | owner | `active`
- Q: Should players see the engine name? → **Hide Godot Engine from players; keep required licence notices in the package.**
- Words: `"aku ga pengen player tahu kita pakai Godot Engine"` | Scope: Track 7 release & UI | Reopen if: owner asks | Replaces: —

**D-003** | `2026-12-31` | owner | `on hold`
- Q: Build client anti-reverse-engineering protection now? → **Waits (on hold).**
- Words: `"skip dlu aja deh"` | Scope: Track 7 client hardening | Reopen if: owner reopens it | Replaces: —

**D-004** | `2026-12-31` | owner | `active`
- Q: Who changes the converter and re-converts assets? → **Main client dev (`Antigravity Track 7`) reviews/applies `tools/` and converts without overwriting remastered files.**
- Words: `"kita harus ke dev utama dulu"`, `"tanpa timpa yang remaster"` | Scope: Track 7 `tools/` & `godot/assets/` | Reopen if: owner changes roles | Replaces: —

**D-005** | `2027-01-01` | owner | `active`
- Q: Which layout for the character window? → **Layout A, 16 slots.**
- Words: `"Pilih A"` | Scope: `SynaptixClient` character window | Reopen if: owner asks or pets get a slot | Replaces: —

**D-006** | `2027-01-01` | owner | `active`
- Q: Loot, map, and radar hotkeys? → **`X` picks up loot (`Ctrl+X` in chat mode), `M` opens large map, `R` opens radar.**
- Words: `"bukan ctrl x, tapi x"` (`M`/`R` quote: `source missing`) | Scope: `SynaptixClient` controls | Reopen if: owner asks | Replaces: —

**D-007** | `2027-01-01` | owner | `active`
- Q: Attacking a target out of range? → **Walk into range, then attack (melee, ranged, force).**
- Words: `source missing` | Scope: `SynaptixClient` combat | Reopen if: owner asks | Replaces: —

**D-008** | `2027-01-01` | owner | `active`
- Q: Map transition screens? → **Smooth transitions first; per-map loading pictures later.**
- Words: `"yang penting smooth dlu aja deh"` | Scope: `SynaptixClient` map loading | Reopen if: owner requests map art | Replaces: —

**D-009** | `2026-12-31` | owner | `active`
- Q: May `ULTRA` / `EXTREME` lose quality for test laptop speed? → **Never; keep quality on `ULTRA` and `EXTREME` regardless of test laptop performance.**
- Words: `"JANGAN mengorbankan kualitas visual Ultra dan Extreme"` | Scope: `SynaptixClient` rendering | Reopen if: owner changes quality tiers | Replaces: —

**D-010** | `2027-01-01` | owner | `on hold`
- Q: Install converted VFX drops now? → **Do not install before Astra's next review and explicit owner yes.**
- Words: `source missing` (review brief passed by owner) | Scope: `SynaptixClient` converted VFX | Reopen if: Astra approves + owner says yes | Replaces: —

**D-011** | `2026-12-31` | owner | `active`
- Q: Allowed public product names? → **Only `Reforged Faith Online` and `Synaptix` (zero legacy publisher, engine, or internal DB/service names).**
- Words: `source missing` | Scope: All player-facing surfaces (Tracks 1–8) | Reopen if: owner rebrands | Replaces: —

**D-012** | `2026-12-18` | owner | `active`
- Q: How do modified game files enter `RFO_AoP_415/{Client,Server}`? → **Single-Door Deploy Law: stage in `SynaptixGuard/{content,prebuilt,release}` and deploy exclusively via `SynaptixGuard/deploy.bat`.**
- Words: `source missing` (from `state/changelog.md`) | Scope: All tracks & `.Aether` | Reopen if: legacy 4.15 client retired | Replaces: —

**D-013** | `2026-12-19` | owner | `active`
- Q: Status of Track 5 (`03. Rebuild/` C++20/D3D11) & `CTR-001`? → **Frozen read-only reference; Track 7 Godot 4.8 is the active next-gen client; `CTR-001` vendor sync deferred (`2026-12-16`).**
- Words: `source missing` (from `state/changelog.md` & `open-contracts.md`) | Scope: Tracks 1, 5, 7 | Reopen if: owner unfreezes Track 5 | Replaces: —

**D-014** | `2026-12-25` | owner | `active`
- Q: Canonical UI theme system? → **`v0` Brushed Silver (`#c9d6e3`) + Dynamic Race Tint, `v1`/`v2` layered over `v0`; `alpine-frost` light mode retired.**
- Words: `source missing` (from `state/changelog.md`) | Scope: Tracks 2, 3, 4, 6, 7 (`governance/ui-craft/`) | Reopen if: owner changes palette | Replaces: —

**D-015** | `2026-12-26` | owner | `active`
- Q: Who writes Gemini Web App prompts? → **Master briefs Antigravity tracks only; each track writes its own Gemini Web App (`Gemini Neon`) prompt.**
- Words: `source missing` (from `governance/ownership-matrix.md`) | Scope: Master & Tracks 1–8 | Reopen if: owner changes workflow | Replaces: —

**D-016** | `2027-01-01` | owner | `active`
- Q: Remote AuthPanel & Launcher news updates? → **Serve AuthPanel at `panel.reforgedfaith.id` behind Grade 4 `forward_auth` (zero browser bearer token); Website auto-syncs latest 5 published news to Launcher Hub.**
- Words: `source missing` (production feature rollout approved `2027-01-01`) | Scope: Tracks 2, 3 & VM | Reopen if: owner changes admin architecture | Replaces: —

**D-017** | `2027-01-01` | owner | `active`
- Q: May tracks clean unused build caches without asking? → **Yes, proactively clean regenerable caches in own folder; never delete protected datasets, assets, DBs, or backups.**
- Words: `"kalau di folder track 8 ini ada cache ga terpakai, boleh dihapus yha... biar storage tetep terjaga"` | Scope: All tracks | Reopen if: owner changes hygiene policy | Replaces: —

**D-018** | `2027-01-01` | owner | `on hold`
- Q: Flip `require_client_hwid = true` in live `rfo-authd`? → **Wait until players auto-update past Launcher `v0.5.2` (keep `false` during rollout).**
- Words: `source missing` (Track 2 rollout plan) | Scope: Track 2 live `rfo-authd` | Reopen if: owner confirms rollout complete | Replaces: —

## Technical Decisions

**T-001** | `2027-01-01` | technical (Tracks 2 & 7) | `active`
- Q: Login handoff format from Launcher to `SynaptixClient.exe`? → **Track 2 stdin JSON (`synaptix.launch_handoff` v1, `cabb83d`); older `[T7-4]` format withdrawn.**
- Words: N/A (technical) | Scope: Tracks 2 & 7 (`launch-and-injection.md`) | Reopen if: schema v2 required | Replaces: —

**T-002** | `2026-12-26` | technical (Tracks 3, 4, 7, 8) | `active`
- Q: Canonical cross-track game data format? → **ADR-0001 `SynaptixData/` JSONL source + compiled `SYXD` v1 (`MessagePack + zstd`) bundles.**
- Words: N/A (technical) | Scope: Tracks 3, 4, 7, 8 | Reopen if: ADR-0001 superseded | Replaces: —

**T-003** | `2026-12-27` | technical (Tracks 1 & 8) | `active`
- Q: Intentional ZoneServer divergences from stock 4.15? → **Keep `MAX_OVERLAP_STACK = 200` (matching Guard), `PROTOCOL_VER_NATIVE_CLIENT_415 = 100_644`, and log unknown opcodes without disconnect.**
- Words: N/A (technical) | Scope: Track 8 (`SynaptixZoneServer`) | Reopen if: dual-client era ends | Replaces: —
