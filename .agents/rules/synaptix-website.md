---
trigger: glob
description: "SynaptixWebsite (Track 3) Node/build order, WebGL .glb, and security guardrails."
globs: "SynaptixWebsite/**"
---

# Track 3 — Synaptix Website Rules

- **Skill router (load only needed leaves):** `.agents/skills/synaptix/domains/website/INDEX.md`
- **UI/UX & theme tasks:** Read `.agents/skills/synaptix/governance/ui-craft/INDEX.md` (`core-craft-and-anti-slop.md` + active theme leaf only, e.g. `v1-ether-of-heaven.md` or `v2-cauldron-of-ash.md`).
- **Runtime & tests:** Requires Node `>= 22.5.0` (`node:sqlite`). Always run `npm run build` before `npm test` or `npm start` (`npm test` runs compiled `dist/tests/*.test.js`). Keep all 4 `services/platform-api/data/catalog/*.json` files tracked in Git.
- **WebGL / `.glb` NO-GOs:** 13 `.glb` models are Git LFS-tracked (`git lfs pull`). Do NOT apply Draco, Meshopt (`gltfpack -cc`), or KTX2 unless decoders are wired into `GLTFLoader` (`EXT_texture_webp` only). Bump `ASSET_VERSION` / `ARCHETYPE_ASSET_VERSION` whenever any `.glb` changes (`/models/*?v=` is cached `immutable`).
- **Env/security:** Never set empty `RATE_LIMIT_*_MAX=` (leave unset); `JWT_SECRET` must be non-default `>= 32` chars in prod or with `RF_ALLOW_LIVE_WRITES=true`; leave `TRUST_PROXY` empty unless behind a trusted reverse proxy.
- **Cache hygiene:** After verified builds/milestones, proactively clean unused `node_modules/.cache/`, `.vite/`, and stale temp files inside `SynaptixWebsite/`; never delete `services/platform-api/data/` (SQLite DBs & `catalog/*.json`) or Git LFS `.glb` assets.
