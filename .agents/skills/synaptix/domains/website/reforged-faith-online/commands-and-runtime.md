---
owner: website
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixWebsite/Reforged Faith Online/package.json
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/package.json
---

# Website Build, Test, and Runtime Commands

Run inside `SynaptixWebsite\Reforged Faith Online\` (Windows PowerShell 5.1; separate statements, no `&&`):

```powershell
Set-Location "SynaptixWebsite\Reforged Faith Online"
npm run typecheck; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
npm run build; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
npm test
```

## Runtime Notes

- **Direct `tsx` test runner (`services/platform-api/package.json`):** `"test"` runs `node --import tsx --test "src/tests/*.test.ts"` cleanly on Node v22–26 (**`103/103`** backend tests across 13 suites). Still run `npm run build` on fresh clones before `npm test`, `npm start`, or standalone `npm run dev:api` so workspace `packages/*` (`shared-contracts`, `design-system`) are compiled.
- Dev stack: `npm run dev` (auto-builds `packages/*` via `scripts/start-dev.mjs`) or `START - Reforged Faith Online.bat` (loopback `127.0.0.1` default); targeted `npm run dev:api`, `npm run dev:web`.
- Production API: `npm run build` then `npm start` (set `NODE_ENV=production`, strong `JWT_SECRET`, `HOST`, and `TRUST_PROXY` only behind a trusted reverse proxy).
- **Live production (`2026-12-26`, `reforged-faith-id-01`):** `https://reforgedfaith.id` runs behind Cloudflare `Full (strict)` + Caddy HTTPS (`/api/*` → `127.0.0.1:4150`, currently `RF_GAME_DRIVER=sandbox`, `RF_ALLOW_LIVE_WRITES=false`). Two-stage `sandbox → synaptix` cutover & CI-built atomic Linux release note (incl. Caddy `flush_interval -1` for SSE) live in `documentation/deployment-dns-checklist.md`.
- Demo seed accounts (`SEED_DEV_DATA=true`, non-production only): startup throws unless `SEED_DEV_STAFF_PASSWORD` (and `SEED_DEV_PLAYER_PASSWORD` in `sandbox`) are also set with `>= 8` chars (`seedDevelopment.ts`).
- Backup SQLite DB: `npm run backup:db --workspace=@reforged-faith/platform-api`.
