# Reforged Faith Online — Architecture Overview

## Monorepo Layout

The Reforged Faith Online web platform is organized as an npm workspaces monorepo under `Website/`:

```text
Website/
├── applications/
│   └── web-platform/              # React 18 + Vite 6 + Three.js + Tailwind SPA
│       ├── public/
│       │   ├── assets/            # Animus effects, media, item-sprites, talics, races
│       │   └── models/            # Real GLB models & 5 character archetypes
│       └── src/
│           ├── configuration/     # apiClient.ts, navigation.ts, seoMeta.ts
│           ├── contexts/          # AuthContext.tsx
│           ├── engine-3d/         # EtherStageCanvas, CharacterStudioCanvas
│           ├── portals/
│           │   ├── public-website/
│           │   ├── game-control-panel/
│           │   └── staff-portal/
│           └── shared-interface/  # Masthead, Footer, AuthModal
├── packages/
│   ├── design-system/             # @reforged-faith/design-system (tokens, themes, UI primitives)
│   └── shared-contracts/          # @reforged-faith/shared-contracts (Zod DTOs, RF enums, RBAC)
├── services/
│   └── platform-api/              # Express + SQLite/MSSQL API v1 server (port 4150)
│       ├── data/catalog/          # Compiled RF AoP 4.15 items, classes, maps, sprites
│       ├── data/storage/          # platform.sqlite
│       └── src/
│           ├── configuration/     # Zod-validated environment configuration
│           ├── database/          # SQLite migrations, password hashing, seedDevelopment
│           ├── game-integration/  # ItemCodeDecoder, Sandbox/MSSQL drivers, Auth & Discord clients
│           ├── middlewares/       # Auth, RBAC, CSRF, rate limiter, Idempotency-Key
│           ├── modules/           # public, auth, account, administration, tickets, health
│           └── scripts/           # compile_game_catalog.py, export_default_archetypes.py, optimize_ether_glbs.mjs
└── documentation/                 # Technical reference documentation
```

## System Architecture

1. **Client SPA (`@reforged-faith/web-platform`)**:
   - Served via Vite in development (`http://localhost:5173`) with `/api` proxied to `http://127.0.0.1:4150`.
   - Uses code-split manual chunks (`three`, `ether-stage`, `character-viewer`, `game-cp`, `staff-portal`) and lazy public routes (News, Armory, Media) so public visitors do not download staff, Game CP or armory bundles until navigated. Portal chunks are prefetched only for authenticated (and, for staff, staff) users. Production builds ship without source maps.
   - A page-level error boundary wraps the routed page; the WebGL stage, masthead and curtain stay outside it. Both WebGL engines recover from context loss, and the character studio pauses when off-screen and renders on demand.
   - Wrapped in `ThemeProvider` (`@reforged-faith/design-system`) and `AuthProvider` (`src/contexts/AuthContext.tsx`).

2. **Shared Packages**:
   - `@reforged-faith/shared-contracts`: Single source of truth for RF AoP 4.15 enumerations (`RaceCode`, `CharacterArchetype`, `ItemCategory`, `TalicType`, `ITEM_GRADE_METADATA`), RBAC (`StaffRole`, `Permission`, `ROLE_PERMISSIONS`), and Zod-validated API v1 DTOs.
   - `@reforged-faith/design-system`: CSS variable theme registry (`ether-of-heaven`, `cauldron-of-ash`) and reusable components (`Panel`, `HairlineButton`, `StatusBadge`, `SectionHeader`, `DataTable`, `ModalDialog`, `ConfirmationModal`, `ItemSlot`, `ItemTooltip`).

3. **Platform API (`services/platform-api`)**:
   - Dual-database architecture:
     - `platform.sqlite`: Platform users, auth sessions, news dispatches, store products/orders, coupons, support tickets & Discord-synced messages, notifications, idempotency keys, firewall IP blocks, and SHA-256 chained audit logs.
     - Process lifecycle: `npm start` runs the built API (`dist/index.js`, Node >= 22.5 for `node:sqlite`); SIGINT/SIGTERM trigger a graceful shutdown that closes the HTTP server, the MSSQL pool and the SQLite handles. `TRUST_PROXY` configures Express proxy trust.
     - Game Database Driver (`RF_GAME_DRIVER`): Supports `sandbox` (in-memory/SQLite mirror), `mssql` (direct SQL Server `RF_User`, `RF_WORLD`, `BILLING` with `RF_ALLOW_LIVE_WRITES=false` safety gate), or `synaptix` (live MSSQL + Synaptix AuthServer HTTP bridge at `SYNAPTIX_AUTH_API_URL`).
   - Two-way **Discord Bot Ticket Bridge** (`DiscordTicketBridgeClient` at `DISCORD_BRIDGE_URL`, default `http://127.0.0.1:28085`): Synchronizes web support tickets, replies, Discord staff responses, and ticket closures in real time.
