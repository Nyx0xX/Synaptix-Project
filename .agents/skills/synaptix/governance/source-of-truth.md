---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths:
  - .aether/README.md
---

# Source-of-Truth Hierarchy

When two sources disagree, follow this strict tier order and report the conflict — never guess silently. For per-question operational precedence (wire vs. shipped asset vs. owner taste vs. conflicting rules), see [./decision-model.md](./decision-model.md).

| Tier | Source | Authority |
|---|---|---|
| **1** | Live source code, build/test scripts, shipped assets (`RFO_AoP_415/Client`), and IDA decompiles (`RF_Online_415.bin.c`, `ZoneServer` IDA) | **Authoritative ground truth.** |
| **2** | `.agents/skills/synaptix-client-rebuild/` (Client Rebuild) and `.agents/skills/synaptix/` (once verified against live code) | **Curated operational truth.** Verify against Tier 1 when `status != verified` or commit drifted. |
| **3** | `.aether/Specs/` HolyBooks & research specs; product `README.md`s; `GITHUB_MONOREPO_PLAN.md`; `01. ClientEngine 2.15/` | **Orientation & R&D only.** Never copy claims into Tier 2 without Tier 1 verification. |

## `.aether/` HolyBook Vault Layout (Cleaned `2026-12-17`)

- Obsolete June-2026 legacy root files/folders (`AETHER_OPERATING_SYSTEM.md`, `PROJECT_CONTEXT.md`, `PROJECT_STATUS.md`, `Index/`, `AccountServer/`, `LoginServer/`, `ZoneServer/`, `Client/`, `Decisions/`, `Synaptix/`, `Unknowns/`) were retired; `.aether/README.md` is now the vault index.
- Active HolyBooks live at `.aether/Specs/{Engine,World & Map,Assets,UI}/` (plus shared `Protocol-*.md` notes referenced by Track 5). Non-HolyBook researched specs live in `.aether/Specs/Backlog/` (with `IDEAS.md`), and completed historical specs live in `.aether/Specs/_archive/Done/`.
- Never recursively walk `.aether/` (~`4.95 GB` of research artifacts) or execute scripts under its `tools/` folders.

## Binary-Domain Isolation

Never mix 32-bit client (`RF_Online.bin`) and 64-bit server (`ZoneServer_Regular_1_0_x64.exe`) in-memory offsets or RVAs. Only packed wire and on-disk layouts cross the boundary.
