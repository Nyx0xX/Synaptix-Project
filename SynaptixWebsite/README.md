# Reforged Faith Online — Web Platform Monorepo

Unified monorepo for the **Reforged Faith Online (RF Online AoP 4.15)** web platform, API service, shared contracts, and interchangeable theme design system.

## Workspace Layout

- `packages/shared-contracts` (`@reforged-faith/shared-contracts`) — Canonical RF AoP 4.15 enumerations, RBAC permissions, Zod schemas, and API v1 DTOs.
- `packages/design-system` (`@reforged-faith/design-system`) — Interchangeable theme engine (`ether-of-heaven` Episode I & `cauldron-of-ash` Episode II preview) and reusable UI primitives.
- `services/platform-api` (`@reforged-faith/platform-api`) — Express + TypeScript backend API with live Synaptix/MSSQL/Sandbox driver abstraction and two-way Discord Ticket Bridge.
- `applications/web-platform` (`@reforged-faith/web-platform`) — React + Vite + Three.js player portal, showcase, store, and staff console.

## Development & Production Release

```bash
npm install
npm run typecheck
npm run build
npm test
npm run dev
```

Requires Node.js >= 22.5 (
ode:sqlite). Production: 
pm run build, then 
pm start (API from services/platform-api/dist, graceful shutdown on SIGINT/SIGTERM); set NODE_ENV=production, a strong JWT_SECRET and TRUST_PROXY (only behind a trusted reverse proxy). Copy .env.example to services/platform-api/.env and review every variable. Local demo accounts are only seeded with SEED_DEV_DATA=true outside production (see documentation/security-and-operations.md). Back up the platform database with 
pm run backup:db --workspace=@reforged-faith/platform-api.

