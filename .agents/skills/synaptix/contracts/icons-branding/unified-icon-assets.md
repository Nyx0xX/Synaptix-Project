---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLauncher/src-tauri/icons
  - SynaptixStudio/crates/synaptix-studio/assets
  - SynaptixAuthServer/discord-bot/assets
  - SynaptixAuthServer/panel/src-tauri/icons
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/public
  - SynaptixGuard/src/client/res
  - SynaptixGuard/src/server/res
---

# Unified Icons and Branding Assets

## Master Source (Verified Across Tracks 1–5)

- **Unified 3D Obsidian-Diamond Icons** (introduced in commit `e6c04c3`) are archived in Google Drive — see [../../governance/google-drive-map.md](../../governance/google-drive-map.md).

## Product Icon Targets

- **Launcher:** `SynaptixLauncher/src-tauri/icons/{icon.ico,icon.png}` (`tauri.conf.json`, plus theme `crest.svg`)
- **Studio:** `SynaptixStudio/crates/synaptix-studio/assets/icon.ico` (compiled into PE via `build.rs` & embedded via `include_bytes!` in `theme.rs`); `assets/icon.png` is unreferenced source/reference only.
- **AuthServer Panel:** `SynaptixAuthServer/panel/src-tauri/icons/{icon.ico,icon.png}`
- **Discord Bot:** `SynaptixAuthServer/discord-bot/assets/{bot_avatar.png,rfo_banner.jpg,rfo_emblem.jpg}`
- **Website (`web-platform`):** `SynaptixWebsite/Reforged Faith Online/applications/web-platform/public/{favicon.ico,favicon-16x16.png,favicon-32x32.png,apple-touch-icon.png,icon-512x512.png}`
- **SynaptixGuard Client:** `SynaptixGuard/src/client/res/{client_icon.ico,client_icon.png}` (`Synaptix.rc`, `IDI_CLIENT_ICON = 1002`, `hooks/D3D.cpp`)
- **SynaptixGuard Server:** `SynaptixGuard/src/server/res/{zoneserver_icon.ico,zoneserver_icon.png}` (`SynaptixServer.rc`, `IDI_ZONESERVER_ICON = 2001`, `server/app/DllMain.cpp`)
- **Client Rebuild (`SynaptixClient.exe`):** None yet (`SynaptixClient.vcxproj` has no `<ResourceCompile>`/`.rc`/`.ico`; `Window.cpp` leaves `hIcon`/`hIconSm` null; PE `.rsrc` contains only `RT_MANIFEST`).

## Notes & Rule

- Existing `.ico` byte sizes vary slightly across products (`web-platform`/`Launcher`: `131,435 B`; `Studio`: `136,259 B`; `Panel`: `136,245 B`; `Guard`: `131,035 B`).
- Propagate future icon replacements via coordinated `SKILL DELTA` briefs across all tracks.
