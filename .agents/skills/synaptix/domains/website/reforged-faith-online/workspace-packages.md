---
owner: website
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/package.json
  - SynaptixWebsite/Reforged Faith Online/scripts/start-dev.mjs
---

# Workspace Packages (`Reforged Faith Online`)

npm workspaces monorepo (`packages/*`, `services/*`, `applications/*`), requiring **Node.js `>= 22.5.0`** (for built-in `node:sqlite`) and **npm `>= 10.0.0`**.

- `packages/shared-contracts` (`@reforged-faith/shared-contracts`) — RF AoP 4.15 enumerations (`enumerations.ts`), RBAC permissions (`permissions.ts`), Zod schemas, and API v1 DTOs (`contracts.ts`).
- `packages/design-system` (`@reforged-faith/design-system`) — interchangeable theme engine (`ether-of-heaven` Episode I, `cauldron-of-ash` Episode II preview) and reusable UI primitives.
- Deep site documentation lives in `documentation/` (`api-reference-v1.md`, `architecture-overview.md`, `database-and-rf-integration.md`, `security-and-operations.md`, `theme-and-design-system.md`, `webgl-and-3d-pipeline.md`).

## Fresh-Clone Build Order

- `npm run typecheck` works immediately (`exports["."].types` points to `./src/index.ts`).
- `npm run dev` auto-builds `packages/*` via `scripts/start-dev.mjs`.
- `npm run build` **must** run before `npm test`, `npm start`, or standalone `npm run dev:api` (`default` export points to `./dist/index.js`, and `npm test` runs compiled `dist/tests/*.test.js`).
