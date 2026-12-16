---
owner: website
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/package.json
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/index.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/configuration/environment.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/database/sqliteConnection.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/security/synaptixLicense.ts
---

# `platform-api` Backend (`@reforged-faith/platform-api`)

- Stack: Express `^4.21.2`, TypeScript `^5.7.2` (ESM), `dotenv`, `helmet`, `cors`, `jsonwebtoken`, `zod`, `mssql`, built-in `node:sqlite` (`DatabaseSync`: `WAL`, `foreign_keys=ON`, `busy_timeout=5000`, `synchronous=NORMAL`), `tsx`.
- Default listen: `PORT=4150` (`index.ts`, wildcard bind; no `HOST` env). No `express.static` — serve `web-platform/dist` behind a reverse proxy forwarding `/api` → `127.0.0.1:4150`.
- Tests: **9** backend test suites (`74` tests total, incl. `synaptixLicense.test.ts`) under `services/platform-api/src/tests/*.test.ts` (executed from compiled `dist/tests/*.test.js`).

## Data, Env Loading & Single-Instance State

- **Tracked catalog (4 files, required by runtime & tests):** `data/catalog/{items.json,classes.json,maps.json,sprites.json}` loaded by `ItemCodeDecoder.ensureLoaded()` — never gitignore.
- **Gitignored runtime data:** `data/storage/` (`platform.sqlite*`) and `data/backups/` (`VACUUM INTO`).
- **Env loading:** `.env.example` sits at site root (`Reforged Faith Online/.env.example`). `environment.ts` loads `services/platform-api/.env` then site-root `.env` (first-defined wins).
- **Single-instance RAM state:** `node:sqlite` + in-memory `Map`s for IP rate limiting, `LoginFailureTracker`, and SSE concurrency (`rateLimiter.ts`). Horizontal scaling requires PostgreSQL + Redis.
- **Live MSSQL note:** Empty `RF_MSSQL_PASSWORD` spawns a `sqlcmd -E` subprocess per query (`mssqlGameDriver.ts`); use a least-privilege SQL login in production for pooled queries.

## Cross-Team Contracts & External Paths

- Contracts: [../../../contracts/auth-website/INDEX.md](../../../contracts/auth-website/INDEX.md), [../../../contracts/studio-datatables/edf-415-455-parity.md](../../../contracts/studio-datatables/edf-415-455-parity.md).
- `environment.ts`, `compile_game_catalog.py`, `export_default_archetypes.py`, and `optimize_ether_glbs.mjs` already reflect the `SynaptixWebsite/` and `SynaptixStudio/` folder names (inner `SynaptixStudio\dist\Synaptix Studio\` remains spaced).
