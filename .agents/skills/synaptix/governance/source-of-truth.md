---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .aether/AETHER_OPERATING_SYSTEM.md
  - .aether/PROJECT_CONTEXT.md
  - .aether/PROJECT_STATUS.md
  - .aether/Index/MASTER_INDEX.md
---

# Source-of-Truth Hierarchy

When two sources disagree, follow this strict order and report the conflict — never guess silently.

| Tier | Source | Authority |
|---|---|---|
| **1** | Live source code, build/test scripts, shipped assets (`RFO_AoP_415/Client`), and IDA decompiles (`RF_Online_415.bin.c`, `ZoneServer` IDA) | **Authoritative ground truth.** |
| **2** | `.agents/skills/synaptix-client-rebuild/` (Client Rebuild) and `.agents/skills/synaptix/` (once verified against live code) | **Curated operational truth.** Verify against Tier 1 when `status != verified` or commit drifted. |
| **3** | `.aether/` specs, ADRs, and status docs; product `README.md`s; `GITHUB_MONOREPO_PLAN.md`; `01. ClientEngine 2.15/` | **Orientation only.** Never copy claims into Tier 2 without Tier 1 verification. |

## Known `.aether/` Drift (Observed 2026-12-16)

- `.aether/PROJECT_CONTEXT.md` lists legacy `C#`, `LoginServer`, and `AccountServer`; omits Rust, TypeScript, Website, Studio, and Client Rebuild.
- `.aether/PROJECT_STATUS.md` cites pre-refactor prefixed filenames (`Features_*`, `Mod_*`, `Opt_*`, `Twk_*`) removed during the `SynaptixGuard` standardization.
- `.aether/Index/MASTER_INDEX.md` cites retired folders (`Synaptix_Client/`, `Synaptix-LoginServerSD/`).
- Never recursively walk `.aether/` or execute scripts under its `tools/` folders.

## Binary-Domain Isolation

Never mix 32-bit client (`RF_Online.bin`) and 64-bit server (`ZoneServer_Regular_1_0_x64.exe`) in-memory offsets or RVAs. Only packed wire and on-disk layouts cross the boundary.
