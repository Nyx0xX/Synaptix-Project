---
owner: website
status: verified
last_verified_commit: 9f348a8
last_verified_date: 2026-12-27
source_paths:
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/package.json
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/vite.config.ts
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/App.tsx
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/engine-3d/shared/modelConditioning.ts
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/engine-3d/ether-stage/world/heroAndAnimus.ts
  - .gitattributes
---

# `web-platform` Frontend and 3D Pipeline

- Stack: React `^18.3.1`, Vite `^6.0.5`, TypeScript `^5.7.2`, Tailwind CSS `^3.4.17`, Three.js `0.187.0`, `postprocessing` `6.39.6`, `lucide-react`.
- `src/` layout: `configuration/`, `contexts/`, `engine-3d/`, `portals/`, `shared-interface/`, `App.tsx`, `ether-shell.css`, `index.css`, `main.tsx`.
- Routes & lazy 3D mount: `/atlas` routes to `WorldAtlasPage` alongside `/world`; `/reset-password` opens `AuthModal.tsx` live recovery; `/store` (`WebStorePage.tsx` + `midtransSnapLoader.ts`) dynamically loads Midtrans `snap.js` from `GET /api/v1/payments/midtrans/config` (zero rebuild on key rotation) with Top-Up checkout & order history/reconcile/cancel UI. `<EtherStageCanvas>` mounts lazily exclusively on `/` — guaranteeing a single active WebGL2 context across all routes and `< 200 KB` raw 2D entry JS (`index-*.js` ~`193.9 kB`, `0` 3D `modulepreload`).
- Dev server & self-hosted fonts: Vite binds loopback `127.0.0.1:5173`, proxying `/api` → `http://127.0.0.1:4150` (`vite.config.ts`). 8 variable `.woff2` fonts are self-hosted in `public/fonts/`. Tests live in `platform-api` (0 frontend test suites).
- Mobile HUD & 3D input UX (`9f348a8`): `dossierOpen` defaults collapsed (`false`) on viewports `<= 620px` (`App.tsx`, responsive rules in `ether-shell.css`); `onWheel` in `sanctuaryController.ts` respects `e.ctrlKey` pinch-zoom accessibility.

## Dual Hero Sets, 4K PBR Pipeline & WebGL NO-GOs

- **20 `.glb` models (~18.8 MB)** under `public/models/` are tracked via **Git LFS** (`*.glb` in root `.gitattributes`; 4 dead legacy `.glb`s totaling `51.27 MiB` purged). Fresh clones must run `git lfs pull`.
- **Dual Hero Set live swapping & `V2 → V0` realm labels (`heroAndAnimus.ts:27`, `themes.ts`):** `HERO_ASSET_VERSION = 'hero-dual-v3'`. **`v1` — Ether (`ether-of-heaven`)** loads `public/models/absolut-zero/cora_{character,weapon,wings}_absolut_zero.glb` (Absolute Zero `[Mythic]`); **`v0` — Cauldron (`cauldron-of-ash`)** lazy-loads `public/models/infernal-dragonborn/cora_{character,weapon,wings}_infernal_dragonborn.glb` (Infernal Dragonborn `[Rare M]`) on toggle with animation/grip/wing sync. User-facing Cauldron labels map `V2 → V0` (`themes.ts`, `UtilityRow.tsx`, `PhotoModePanel.tsx`) while preserving internal `ThemeId` keys.
- **Emissive lookdev invariant (`modelConditioning.ts`):** Preserve authored `mat.emissiveMap` & `emissiveFactor` for `AgX` bloom (never overwrite with `mat.map` when `emissiveMap` exists); keep `AZ_*_Skin` / `ID_*_Skin` strictly non-emissive; preserve `BLEND` + `DoubleSide` on crystal/flame orb & wing materials.
- **Atlases, draw-call batching & cache busting:** Animus `SkinnedMesh` primitives merged (`102 → 33` draws, `23,961` tris); 6 Sanctuary scalar maps packed into 2 RGB WebP atlases (`sanctuary_terrain_masks.webp`, `sanctuary_albedo_luma.webp`, `ASSET_VERSION = 'sanctuary-v3'`, `-17.33 MiB` VRAM). `/models/*?v=...` is served with `Cache-Control: immutable` (`vite.config.ts`) — bump `ASSET_VERSION`, `HERO_ASSET_VERSION`, or `ARCHETYPE_ASSET_VERSION` on any `.glb`/atlas update.
- **HDR procedural IBL, disposal & telemetry (`modelConditioning.ts`):** `createProceduralIBL(pmrem, 'ether' | 'studio', accentHex)` drives PBR reflections; `disposeObject3D()` disposes `SkinnedMesh.skeleton` and `THREE.Light` shadow maps; `window.__RFO_WEBGL_METRICS__` exposes live read-only WebGL telemetry.
- **`ShaderMaterial` fog pitfall (`icebergShader.ts`, `atmosphereShaders.ts`):** Warp-coherent `uThemeMix` GLSL branches keep `fog: false` — never set `fog: true` on custom `THREE.ShaderMaterial` without merging `THREE.UniformsLib.fog` into `uniforms`.
