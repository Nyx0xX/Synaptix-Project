# SynaptixZoneServer (`synaptix-zoned`) — Release Notes (`S6-RC`, Contract `1.5.0`)

**Target Production VM:** `reforged-faith-id-01` (`/opt/reforged-faith/zone/`)  
**Protocol Contract:** `docs/contract/protocol.json` **`1.5.0`** (`Milestone S6-RC`)  
**Parity Tally (`docs/audit/STATUS_MATRIX.md`):** `309` total native AoP 4.15 rows -> **`91 DONE`**, **`159 PARTIAL`** (`250` active handlers), **`29 WONT_IMPLEMENT`** (`OQ-03`), **`30 MISSING`** (explicitly deferred post-launch in `OQ-10`).

---

## 1. Summary of Completed Milestones (S0–S6)

| Milestone | Scope & Verified Deliverables |
|---|---|
| **S0** | Core login/char-select/world-enter, BSP floor snapping, Pit Boss announcement fix (`P0-3`), `CaseSafeFs` Linux parity, `--export-client-data`. |
| **S1** | Movement, AOI, portals (`portal_sequence.md`), NPC merchants & account trunk, `SynaptixClient/gdext` bridge & `s1_e2e`. |
| **S2** | 1:1 native combat formulas (`AttackGen`/`Skill`/`Force`/`Siege`, hit/miss/block/crit/element), `L2` live `_MASTERY_PARAM` HP/FP/SP & PT/XP growth, buff/debuff ticks, loot & `s2_e2e`. |
| **S3** | Economy & social wire parity: NPC store/trunk/cash shop, P2P trade escrow (`[18, *]`), Auction House (`[30, *]`), Post/Mail (`[58, *]`), item upgrade & combine (`F-COMB`), `s3_e2e`. |
| **S4** | Party, Guild (bank, management, rank, Guild Battle), Quest lifecycle, CashShop ACID PostgreSQL debits, `[30, 32]` native 14B RE fix, `s4_e2e`. |
| **S5** | `DarkHole*` instanced dungeons (`F-DH`), Patriarch voting & punishment (`[56, 4/5/14]`), Animus/Force inven change, Class recall, Siege transform, Throw skill/unit, **Crag Mine Bridge invisible floor (`SectorRMPlug`)** + BSP `-32_000.0` floor fix, data-driven `GmCommandSpec` registry, `s5_e2e`. |
| **S6-RC** | Standalone Linux workspace split (`bins/zs-bot` moved to `exclude` + standalone `[workspace]`), GitHub Actions `x86_64-unknown-linux-gnu` release workflow (`zoneserver-linux-release.yml`), `50 MiB` size-capped `RotatingLogFile` in `synaptix-zoned`, static security audit (`0` unsafe, `0` prod unwrap/expect, `0` SQL concat, `0` secrets, `0` legacy publisher hits), final contract `1.5.0`, `OQ-02`/`OQ-10`, and `reforged-faith-id-01` deploy/rollback runbook. |

---

## 2. Key S6-RC Changes

1. **Standalone Linux Build (`Cargo.toml` + `bins/zs-bot/Cargo.toml`):**
   - `bins/zs-bot` is now excluded from the root `SynaptixZoneServer` workspace and configured as its own `[workspace]`.
   - `cargo build --release -p synaptix-zoned` and `cargo test --workspace` now succeed on Linux with **only** `SynaptixZoneServer/` + `../SynaptixLicense/` (zero dependency on `../SynaptixClient/`).
   - Cross-repo E2E tests (`s1_e2e`–`s5_e2e`) continue to run cleanly on dev machines via:
     `cargo test --manifest-path bins/zs-bot/Cargo.toml`.
2. **GitHub Actions Linux Release Workflow (`.github/workflows/zoneserver-linux-release.yml`):**
   - Triggers on `workflow_dispatch` (manual) and `v*` git tags.
   - Runs `cargo check --workspace`, `cargo clippy --workspace --all-targets -- -D warnings`, `cargo test --workspace`, builds `x86_64-unknown-linux-gnu` release `synaptix-zoned`, generates `synaptix-zoned-linux-x86_64.sha256`, and uploads the artifact (+ attaches to GitHub Release on tags).
3. **Production Ops Hardening (`bins/synaptix-zoned/src/main.rs` + `docs/M10_SECURITY_AND_RELEASE_CHECKLIST.md`):**
   - Added `RotatingLogFile` (`50 MiB` cap, automatic `<log_file>.1` rotation, cross-platform Windows fallback) + unit test `rotating_log_file_rotates_to_backup_when_exceeding_cap`.
   - Documented `/healthz` JSON fields, `/metrics` Prometheus gauges/counters, `logrotate` config, graceful `SIGINT`/`SIGTERM` drain order, and exact `reforged-faith-id-01` deploy & rollback commands.
4. **Owner Decision & Deferred Scope (`docs/OPEN_QUESTIONS.md`):**
   - **`OQ-02` (`100644`):** Recommended to retain `PROTOCOL_VER_NATIVE_CLIENT_415 = 100_644` alongside `126455` during initial dual-client rollout; toggle off in `zoneserver.toml` once `SynaptixClient` reaches GA.
   - **`OQ-10` (30 `MISSING` rows):** All 30 remaining handlers (novelty consumables, cash rename, talik recovery, PvP rank/SMS, Patriarch sub-queries, transport ship ticket, unmapped legacy entries) audited and explicitly deferred post-launch.

---

## 3. Track 8 Pre-Tag Verification Commands (PowerShell 5.1)

```powershell
# 1. Verify standalone SynaptixZoneServer workspace (mirrors Linux CI)
Set-Location "D:\Coding Zone\Synaptix_Project\SynaptixZoneServer"
cargo check --workspace; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo clippy --workspace --all-targets -- -D warnings; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo test --workspace; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cargo build --release -p synaptix-zoned; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 2. Verify standalone zs-bot cross-repo E2E suite (s1_e2e .. s5_e2e)
cargo test --manifest-path bins/zs-bot/Cargo.toml; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

After Track 8 confirms green:
1. Commit `SynaptixZoneServer` (and `SynaptixClient/gdext` if any S5 changes remain unstaged).
2. Tag `v0.1.0-rc1` (or trigger `ZoneServer Linux Release` via `workflow_dispatch`) to produce `synaptix-zoned-linux-x86_64` + `.sha256`.
3. Follow Section 4.5 of `docs/M10_SECURITY_AND_RELEASE_CHECKLIST.md` to deploy to `/opt/reforged-faith/zone/` on `reforged-faith-id-01` (keeping `dev_mock_bypass = false` and real `SynaptixLicense v1`).
