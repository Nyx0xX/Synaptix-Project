---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - README.md
---

# Team and Domain Ownership Matrix

Strict single-owner write boundaries prevent cross-chat file collisions. A dev track edits **only** its owned paths unless explicitly authorized by Synaptix Master and the owning track.

| Track | Owned Paths | Scope Summary |
|---|---|---|
| **Synaptix Master** | `.agents/skills/synaptix/` | Architecture, cross-team contracts, sequencing, task briefs, skill stewardship. Does **not** edit application source code. |
| **1. SynaptixGuard** | `SynaptixGuard/` | x86 `Synaptix.dll` (D3D9-to-D3D11 bridge, `WarRenderOptimizer`, hooks/nativefix/mods), x64 `Synaptix-core.dll` & `SynaptixBoot.dll`, Rust `synaptix_engine`, and `SynaptixGuard/src/shared/`. |
| **2. AuthServer & Launcher** | `SynaptixAuthServer/`, `SynaptixLauncher/` | Single dev owns both: unified Rust/PostgreSQL AuthServer (+ Tauri panel, Discord bot) and 32-bit `i686` Rust/Tauri launcher. |
| **3. Synaptix Website** | `SynaptixWebsite/` | Multi-site root (currently `Reforged Faith Online/`; future sites live as siblings). |
| **4. Synaptix Studio** | `SynaptixStudio/` | Rust/eframe desktop suite (`synaptix-core`, `synaptix-parser`, `synaptix-sprite`, `synaptix-studio`). |
| **5. Client Rebuild** | `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/`, `05. Dev_Tracks/02. Antigravity_2026-11-22/`, `05. Dev_Tracks/Checklists/`, `.agents/skills/synaptix-client-rebuild/` | Clean-room x64 C++20 D3D11 client (`SynaptixClient.exe` / drop-in `RFO_AoP_415/Client/Reforged Faith Online.bin`) and its canonical skill. Master links it; never overwrites it without owner approval. |
| **6. Synaptix Licensing** | `SynaptixLicense/` | Shared Rust Ed25519 licensing SDK (`synaptix-license-core`), signer CLI (`synaptix-license-cli`), local Desktop License Manager UI (Tauri v2 + Svelte 5), and GitHub Pages license repo schema tooling. |

## Shared / Read-Only Roots

- `RFO_AoP_415/`, `.aether/`, `Materials/`, `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/05. Dev_Tracks/01. Devin_2026-11-22/evidence/` — treat as read-only unless executing an explicit, owner-approved deploy or migration.
- `SynaptixGuard/src/shared/` is owned by Track 1; Track 5 consumes exact vendored copies. Coordinate breaking changes through Master first.
- `SynaptixGuard/content/launcher/remote.json` & `Tools/Publish-LauncherConfig.ps1` are owned by Track 1, invoking Track 2's `SynaptixLauncher/Tools/Sign-PatchManifest.ps1` — see [../contracts/guard-launcher/packaging.md](../contracts/guard-launcher/packaging.md).
