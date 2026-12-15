---
owner: website
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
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

- **`npm run build` is mandatory before `npm test`**, `npm start`, or standalone `npm run dev:api` (`npm test` executes compiled `dist/tests/*.test.js`).
- Dev stack: `npm run dev` (auto-builds `packages/*` via `scripts/start-dev.mjs`) or `START - Reforged Faith Online.bat`; targeted `npm run dev:api`, `npm run dev:web`.
- Production API: `npm run build` then `npm start` (set `NODE_ENV=production`, strong `JWT_SECRET`, and `TRUST_PROXY` only behind a trusted reverse proxy).
- Demo seed accounts (`SEED_DEV_DATA=true`, non-production only): startup throws unless `SEED_DEV_STAFF_PASSWORD` (and `SEED_DEV_PLAYER_PASSWORD` in `sandbox`) are also set with `>= 8` chars (`seedDevelopment.ts`).
- Backup SQLite DB: `npm run backup:db --workspace=@reforged-faith/platform-api`.
