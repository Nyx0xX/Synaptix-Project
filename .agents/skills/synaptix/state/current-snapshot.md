---
owner: synaptix-master
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths: []
---

# Current Workspace Snapshot

> **Volatile.** Re-verify with `python -B .agents\skills\synaptix\scripts\probe_workspace_state.py`.

- **Captured:** `2026-12-16`
- **Git `HEAD` (`main...origin/main`):** Website 4K upgrade + Full `SynaptixLicense v1` rollout (Phase 1 `SynaptixLicense`/`Studio`/`Launcher` + Phase 2 `AuthServer`/`Guard Server`/`Website`) + master skill deltas committed cleanly on `main` (re-verify exact SHA with `probe_workspace_state.py`)
- **Submodules:** `argon2` (`f57e61e1`), `asio` (`55684d42`)
- **Track 6 Licensing Pubkey (`SynaptixLicense/license_pubkey.hex`):** `fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501` (SHA-256 `58aa000a9e0e64b1`)

## Deployed Test Runtime (`RFO_AoP_415/`)

| File | State | Bytes | Timestamp | SHA-256 |
|---|---|---|---|---|
| `Client\Synaptix\Synaptix.dll` | Exists | `4,257,792` | `2026-12-16 00:53:11` | `4CCA0920D5ED5399D11D909C57740CA7500DDA58E75A88DB3D5015D33AFB1627` |
| `Client\SynaptixLauncher.exe` | Exists | `4,805,632` | `2026-12-14 05:26:36` | `FEAF9C4275C2E2C7C0A1D517E71E16ACF5563F36B81E9BBB8F708128C2EFB26E` |
| `Client\Synaptix\EngineReference.d3d11` | Exists | `0` | `2026-12-14 05:09:07` | `E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855` |
| `Client\Synaptix\PostProcess.on` | Missing | — | — | — |
| `Server\Zoneserver\RF_Bin\Synaptix-core.dll` | Exists | `389,120` | `2026-10-31 16:04:45` | `8C2408A5A6B71C88F604F0B92B231E8856998D3C38A9367F72BACEC7A872DCF1` |
| `Server\Zoneserver\RF_Bin\SynaptixBoot.dll` | Exists | `12,800` | `2026-12-13 23:51:20` | `3D7C914251FD44042EA184D3E439655DDBBAD5FB42AA5EE525BC22C2783D78BF` |

## Active High-Priority Track

- **Track 1 (`SynaptixGuard`) 500-bot 60 FPS push:** Pending Stage H investigation (`presentMs` spiked `0.24 ms` → `11.37 ms` in Stage G Rev4; total `38.98 ms` / `25.7 FPS` vs. Stage F Rev3 `26.46 ms` / `37.8 FPS`). See [../domains/synaptix-guard/client/war-optimizer/500-bot-track.md](../domains/synaptix-guard/client/war-optimizer/500-bot-track.md).
- **Track 5 (`Client Rebuild`) visual-parity probe:** `OK=11, OPEN=25` (`verify_skill_refs.py`: `0` errors, `0` warnings).
