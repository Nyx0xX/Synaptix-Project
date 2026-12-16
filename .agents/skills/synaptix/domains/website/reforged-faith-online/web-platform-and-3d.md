---
owner: website
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/package.json
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/vite.config.ts
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/App.tsx
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/src/engine-3d/shared/modelConditioning.ts
  - .gitattributes
---

# `web-platform` Frontend and 3D Pipeline

- Stack: React `^18.3.1`, Vite `^6.0.5`, TypeScript `^5.7.2`, Tailwind CSS `^3.4.17`, Three.js `^0.170.0`, `lucide-react`.
- `src/` layout: `configuration/`, `contexts/`, `engine-3d/`, `portals/`, `shared-interface/`, `App.tsx`, `ether-shell.css`, `index.css`, `main.tsx`.
- Routes: `/atlas` routes directly to `WorldAtlasPage` alongside `/world` (`App.tsx:390-392`).
- Dev/preview server: Vite binds `host: true`, port `5173`, proxying `/api` → `http://127.0.0.1:4150` (`vite.config.ts`). Production serves static `dist/` behind a reverse proxy.
- Tests: **0** frontend test suites currently (all 9 test suites live in `platform-api`).

## 3D `.glb`, 4K PBR Pipeline & WebGL NO-GOs

- **13 `.glb` models (~61.5 MB)** under `public/models/` are tracked via **Git LFS** (`*.glb` in root `.gitattributes`). Fresh clones must run `git lfs pull` or `GLTFLoader` receives text pointers.
- **No Draco, Meshopt (`gltfpack -cc`), or KTX2 compression:** `EtherStageEngine.ts` and `CharacterStudioEngine.ts` use plain `new GLTFLoader()` with no decoders — only `EXT_texture_webp` is supported.
- **Immutable cache busting:** `/models/*?v=...` is served with `Cache-Control: immutable` (`vite.config.ts:5-36`). Updating any `.glb` requires bumping `ASSET_VERSION` (`EtherStageEngine.ts`) or `ARCHETYPE_ASSET_VERSION` (`CharacterStudioEngine.ts`).
- **HDR procedural IBL & deterministic disposal:** `createProceduralIBL(pmrem, 'ether' | 'studio', accentHex)` (`modelConditioning.ts:139-276`) drives PBR reflections; `disposeObject3D()` (`modelConditioning.ts:492-536`) disposes `SkinnedMesh.skeleton` and `THREE.Light` shadow maps (`light.dispose()`).
- **WebGL telemetry hook:** `window.__RFO_WEBGL_METRICS__` (`publishWebGLMetrics` / `clearWebGLMetrics`, `modelConditioning.ts:69-131`) exposes live read-only draw calls, triangles, geometries, textures, FPS, avg frame time, quality, and DPR for `ether-stage` and `character-studio`.
- **`ShaderMaterial` fog pitfall:** Never set `fog: true` on a custom `THREE.ShaderMaterial` without merging `THREE.UniformsLib.fog` into `uniforms`, or `WebGLRenderer.refreshUniformsFog` throws `Cannot read properties of undefined (reading 'value')` on first render (`EtherStageEngine.ts:1683,1764`).
