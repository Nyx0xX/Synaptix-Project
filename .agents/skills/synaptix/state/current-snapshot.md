---
owner: synaptix-master
status: verified
last_verified_commit: fd85332
last_verified_date: 2027-01-02
source_paths:
  - Docs/PROJECT_ROADMAP_100_PLAYABLE.md
---

# Current Workspace Snapshot

> **Volatile.** Re-verify with `python -B .agents\skills\synaptix\scripts\probe_workspace_state.py`.  
> **Canonical Roadmap & 100% Playable Checklists:** [../../../../Docs/PROJECT_ROADMAP_100_PLAYABLE.md](../../../../Docs/PROJECT_ROADMAP_100_PLAYABLE.md)

- **Captured:** `2027-01-02` (21:00 WIB, `main @ fd85332`, CI green; dirty working tree across Tracks 1/4/7/8 — never bulk-stage)
- **Overall Progress (Honest Weighted / Critical Path):**
  - **Milestone A (Closed Beta — Godot Core Playable Loop):** **`~93%` weighted** / **`85%` critical path** (bottleneck: Track 7 `SynaptixClient` — `1c6f326` + uncommitted 10/10 gameplay systems)
  - **Milestone B (100% Full Public Launch):** **`~85%` weighted** / **`72%` critical path** (Tracks 2, 3, 4, 6 `100% CLOSED`; Track 7 10/10 core systems PG 17 PASS; remaining: Crafting, Cash Shop, Chip War HUD/500-player crowd, remasters, VFX, security)
  - **Classic 32-bit Testbed (`RF_Online.bin + Synaptix.dll` + live server):** **`~93%` live playable**
- **Submodules:** `argon2` (`f57e61e1`), `asio` (`55684d42`)
- **Track 6 Licensing Pubkey (`SynaptixLicense/license_pubkey.hex`):** `fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

## Production Live Services (`reforged-faith-id-01`, Ubuntu `26.04.1` / PG `17.12`)

| Service | Live Commit / Version | Status | Notes |
|---|---|---|---|
| `rfo-authd` (`api.reforgedfaith.id`) | `e23d8b6` | `LIVE` | IPv6 HTTP auth, `max_windows_per_hwid`, `PATCH /launcher-hub/news`, signed `remote.json` + `manifest.json` |
| `panel.reforgedfaith.id` | `e23d8b6` + `53b4660` | `LIVE` | Owner Grade-4 `forward_auth` (`D-016`), zero browser bearer token |
| `rfo-web` (`reforgedfaith.id`) | `53b4660` / `ea706d6` | `LIVE` | `RF_GAME_DRIVER=synaptix`, Midtrans Snap prod, News auto-sync, `113/113` tests, Git LFS `.glb` |
| `rfo-zoned` (`play.reforgedfaith.id:27780`) | `94b1308` (CI `#34` green) | `LIVE` / CI green | `343/343` tests, `103/112` bot checklist, Stage 7 + `%matchless` + `world_character_mounts` (`597461b` VM-verified; `94b1308` SSH check pending) |
| `SynaptixLauncher.exe` (players) | `v0.5.4` (`1de7951`) | `LIVE` | `cabb83d` Phase S5 stdin handoff (`T-001`) merged on `main`, queued for `v0.5.5` |

## Deployed Local Test Runtime (`RFO_AoP_415/`, Probed `2027-01-01`)

| File | State | Bytes | Timestamp | SHA-256 (prefix) |
|---|---|---|---|---|
| `Client\Synaptix\Synaptix.dll` | Exists | `4,635,648` | `2026-12-26 23:41:33` | `1A678FB2833F82F5...` |
| `Client\SynaptixLauncher.exe` | Exists | `4,860,928` | `2026-12-31 19:38:15` | `B9C16BA72786960C...` |
| `Client\Reforged Faith Online.bin` | Exists | `2,825,216` | `2026-11-30 02:44:12` | `D7A360752E25772A...` |
| `Server\Zoneserver\RF_Bin\SynaptixBoot.dll` | Exists | `12,800` | `2026-12-17 23:07:52` | `37FF865A5C6326A1...` |

## Active Priority & Uncommitted Work

- **Priority #1 (Milestone A):** Track 7 `SynaptixClient` (`1c6f326`, drops #1–#74 committed) — finish `wave16` (4 local UI toggles), `arrival_fix` multi-player stutter, clean-PC sound/data bundle (`B7`), Launcher `v0.5.5` stdin handoff (`T-001`), and final 1h 3-account live soak.
- **Frozen Reference (`D-013`):** Track 5 (`03. Rebuild/`) C++20/D3D11 stays read-only (`vendor_sync: 7/14 OUT_OF_SYNC`, `CTR-001` deferred).
