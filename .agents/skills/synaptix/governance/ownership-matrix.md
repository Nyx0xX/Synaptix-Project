---
owner: synaptix-master
status: verified
last_verified_commit: a7ee9fa
last_verified_date: 2026-12-17
source_paths:
  - README.md
  - .aether/README.md
---

# Team and Domain Ownership Matrix

Strict single-owner write boundaries prevent cross-chat file collisions. A dev track edits **only** its owned paths unless explicitly authorized by Synaptix Master and the owning track.

| Track | Owned Paths | Scope Summary |
|---|---|---|
| **Synaptix Master** | `.agents/skills/synaptix/`, `.aether/README.md` | Architecture, cross-team contracts, sequencing, task briefs, skill stewardship. Does **not** edit application source code. |
| **1. SynaptixGuard** | `SynaptixGuard/` | x86 `Synaptix.dll` (D3D9-to-D3D11 bridge, `WarRenderOptimizer`, hooks/nativefix/mods), x64 `Synaptix-core.dll` & `SynaptixBoot.dll`, Rust `synaptix_engine`, and `SynaptixGuard/src/shared/`. |
| **2. AuthServer & Launcher** | `SynaptixAuthServer/`, `SynaptixLauncher/` | Single dev owns both: unified Rust/PostgreSQL AuthServer (+ Tauri panel, Discord bot) and 32-bit `i686` Rust/Tauri launcher. |
| **3. Synaptix Website** | `SynaptixWebsite/` | Multi-site root (currently `Reforged Faith Online/`; future sites live as siblings). |
| **4. Synaptix Studio** | `SynaptixStudio/` | Rust/eframe desktop suite (`synaptix-core`, `synaptix-parser`, `synaptix-sprite`, `synaptix-studio`). |
| **5. Client Rebuild** | `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/`, `05. Dev_Tracks/02. Antigravity_2026-11-22/`, `05. Dev_Tracks/Checklists/`, `.agents/skills/synaptix-client-rebuild/` | Clean-room x64 C++20 D3D11 client (`SynaptixClient.exe` / drop-in `RFO_AoP_415/Client/Reforged Faith Online.bin`) and its canonical skill. Master links it; never overwrites it without owner approval. |
| **6. Synaptix Licensing** | `SynaptixLicense/` | Shared Rust Ed25519 licensing SDK (`synaptix-license-core`), signer CLI (`synaptix-license-cli`), local Desktop License Manager UI (Tauri v2 + Svelte 5), and GitHub Pages license repo schema tooling. |

## Aether Specialist Dev Team (4 Chats, Under Synaptix Master)

Specialist co-dev chats owning both their **HolyBook** (`.aether/Specs/<Domain>/`) **and** end-to-end delivery in their deep domain (coordinating with Tracks 1/4/5 via Master so two chats never edit the same file concurrently):

| Chat | Primary HolyBook | Delivery & Code/Asset Specialty |
|---|---|---|
| **`.Aether - Engine dev [HolyBook]`** | `.aether/Specs/Engine/` | R3Engine, **DirectX 11**, **4K / 120 FPS**, rendering, `WarRenderOptimizer`, profiling, `SynaptixGuard/src/{client,shared}/renderer/` (when dispatched; never overlap with Track 1) |
| **`.Aether - UI Dev dev [HolyBook]`** | `.aether/Specs/UI/` | **In-game UI recreation & modern UI**: `EtherKit.h`, `SynaptixGuard/src/client/ui/`, `Recreate*` mods (Lobby, CharSelect/Create, Credits, In-Game UI), `NativeFont`, sprite layouts |
| **`.Aether - Assets dev [HolyBook]`** | `.aether/Specs/Assets/` | **New skins, mounts, weapons, armor & VFX** (`Vesper Regalia`, `Custom Creature Mounts`, `.MSH`/`.BN`/`.ANI`/`.DDS`/`.EFF`/`.SPT`, Blender export, `Resource.edf` prep) |
| **`.Aether - World And Map dev [HolyBook]`** | `.aether/Specs/World & Map/` | **New custom maps**, terrain, BSP/collision, weather/time, Blender 48/48 world pipeline (`Etherfall Arena`), map bundle authoring |

- **Collision rule vs. Track 1 (`SynaptixGuard`):** Track 1 owns gameplay mods, server/ZoneServer, Lua, `ModSyncServer`, licensing, protocol, packaging, and builds. Engine/UI Aether chats execute inside their assigned `SynaptixGuard/src/client/{renderer,ui}` / `Recreate*` slices only when Track 1 is not concurrently editing those files, and always follow Track 1's build/test rules + `SKILL DELTA`.

## Shared / Read-Only Roots

- `RFO_AoP_415/`, `Materials/`, `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/05. Dev_Tracks/01. Devin_2026-11-22/evidence/` — treat as read-only unless executing an explicit, owner-approved deploy or migration.
- `.aether/` — owned by the 4 Aether HolyBook chats (under Synaptix Master); **read-only** for Tracks 1–6. Never recursively walk `.aether/`.
- `SynaptixGuard/src/shared/` is owned by Track 1; Track 5 consumes exact vendored copies. Coordinate breaking changes through Master first.
- `SynaptixGuard/content/launcher/remote.json` & `Tools/Publish-LauncherConfig.ps1` are owned by Track 1, invoking Track 2's `SynaptixLauncher/Tools/Sign-PatchManifest.ps1` — see [../contracts/guard-launcher/packaging.md](../contracts/guard-launcher/packaging.md).
