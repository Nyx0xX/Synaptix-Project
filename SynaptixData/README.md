# SynaptixData — Canonical Authoring Repository

Canonical, version-controlled game data for **Reforged Faith Online** powered by **Synaptix** (ADR-0001 Phase 1).

## Directory Contract

- `tables/` — Canonical `JSONL` data tables (one record per line, sorted by permanent `id`, default values omitted, LF line endings, repeated numbered columns collapsed into arrays, auto-sharded below 10 MiB such as `CombineTable.000.jsonl`).
- `schema/` — Generated JSON Schema (`*.schema.json`) files emitted deterministically from `synaptix-data-schema`.
- `strings/` — Per-language string tables (`en-ph/`, `ru-ru/`, etc.) stored as `JSONL` keyed by permanent `id` and field path.
- `registry/` — Immutable identity and audit ledgers:
  - `id_ledger.jsonl` — Permanent `RecordId` ↔ `table` ↔ `legacy_index` ↔ `source_version` allocation ledger.
  - `tombstones.jsonl` — Deleted `RecordId`s that may **never** be reused.
  - `gaps_report.json` — Honest, machine-readable record of verified legacy corpus gaps.
- `masters/` — Lossless `PNG` / `EXR` master art assets and JSON sprite atlas metadata.
- `dist/` — Gitignored compiled target outputs (`client/`, `server/`, `web/`, and `manifest.json`) generated deterministically as `MessagePack + zstd` (`SYXD` container).

## Non-Negotiable Rules

1. **Read-Only Legacy Archives:** Legacy archives under `SynaptixStudio/dist/Synaptix Studio/{4.15,4.55}/` are strictly read-only inputs. Never modify, move, or delete them.
2. **Identity Stability:** Every record is keyed by its permanent `RecordId(u64)`. Never key records by `code` (legacy item tables contain 46 duplicate `code` rows). Deleted IDs are permanently retired in `registry/tombstones.jsonl`.
3. **Deny-by-Default Visibility:** Every field defaults to `Visibility::Server`. Only fields explicitly tagged `Client` or `Web` are projected into `dist/client/` or `dist/web/`.
4. **Brand Discipline:** Use only **Reforged Faith Online** and **Synaptix** in all modern data, schemas, and manifests.
