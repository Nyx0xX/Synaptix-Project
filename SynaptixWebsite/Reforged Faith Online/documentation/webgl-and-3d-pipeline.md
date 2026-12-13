# WebGL & 3D Asset Pipeline

## Three.js Code-Splitting (`vite.config.ts`)

To keep initial bundle sizes lean, `applications/web-platform/vite.config.ts` splits 3D dependencies into dedicated chunks:
- `three`: Core `three` runtime.
- `ether-stage`: `src/engine-3d/ether-stage/*` (Episode I hero stage).
- `character-viewer`: `src/engine-3d/character-viewer/*` (Game CP & Staff Portal character studio).
- `game-cp` & `staff-portal`: Lazy-loaded via `React.lazy()` in `src/App.tsx`.

## 1. Ether of Heaven Stage (`EtherStageCanvas`)

- **Models**: `/models/ether_platform_real.glb`, `/models/cora_character_dimensional.glb`, `/models/cora_wings.glb`, `/models/cora_staff.glb`, `/models/isis_75.glb`, `/models/paimon_75.glb`, `/models/hecate_75.glb`, `/models/inanna_75.glb`.
- **Effects**: Grade Ani `.SPT` GPU curve-texture particle emitters + `/assets/animus-effects/*.png`.
- **Features**: Summoning Dock (`Isis`, `Paimon`, `Hecate`, `Inanna`), Summoner's Watch & Stratosphere camera cuts, drag-orbit + scroll-dolly, adaptive quality (`auto | ultra | balanced | mobile`), `prefers-reduced-motion` support, procedural Web Audio API soundscape (`EtherAudioEngine`), and automatic fallback to `/assets/media/ether-panorama.png` when WebGL is unavailable.
- **Lifecycle**: Strict `engine.dispose()` on unmount to prevent WebGL context leaks.

## 2. Character Studio Viewer (`CharacterStudioCanvas`)

Used in Game Control Panel (`CharacterEquipmentInspector`), Guides, and Staff Portal:
- **Archetype GLBs**: `/models/archetypes/{BELFEMALE,BELMALE,CORMALE,CORFEMALE,ACCRETIA}.glb` (`?v=4k-v6`), exported via `export_default_archetypes.py` from authentic RF AoP 4.15 `.MSH` + `.DDS` assets with official Character Select `*_COMMON_GESTURE_LOBBYSTAND_NONE_01_00.ANI` animations normalized to Y-up meters (`~1.74m`).
- **Stance Controls**: Pure `stance` presentation with `Pause Pose / Animate` and `Orbit: Auto / Manual` toggles plus smooth orbit damping.
- **Talic Resonance Aura**: Driven dynamically by the character's equipped `weaponUpgradeTier` and `armorUpgradeTier` (`+4` Ice Blue, `+5` Sovereign Gold, `+6` Crimson Storm, `+7` Void Amethyst).
- **Fallback**: Displays `/assets/media/{BELLATO,CORA,ACCRETIA}.png` when WebGL is unavailable.
