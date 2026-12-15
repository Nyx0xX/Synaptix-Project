---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/mods
  - SynaptixGuard/src/client/core/ModRegistry.cpp
  - SynaptixGuard/src/client/app/DllMain.cpp
  - SynaptixGuard/src/shared/protocol/ModNames.h
---

# Switchable Client Mods (`src/client/mods/` — 114 Files)

## Adding a Switchable Mod

1. Add `inline constexpr const char*` key inside `namespace ModNames` in `src/shared/protocol/ModNames.h` (39 constants; not `Protocol::ModNames`).
2. Add `src/client/mods/<PascalCase>.{h,cpp}` implementing `IClientMod` returning `ModNames::<Key>`.
3. Register via `ModRegistry::Register()` in `src/client/app/DllMain.cpp` (registration order = execution order; `ModRegistry.cpp` dispatches inside a single SEH frame).
4. Mirror server handler in `src/server/mods/` (if needed) and toggle in `content/server/Synaptix/Config/ModConfig.lua`.

## Directory Breakdown

- **Top-level (`59` files = `29` pairs + `Adapters.h`):** `AnimusRank`, `BorderGradeIcon`, `BorderGradeTooltip`, `CameraUnlock`, `ClientStrings`, `CooldownTimer`, `DiscordRPC`, `FPS`, `GameCredits`, `GradeVisuals`, `HideLootName`, `InGameProbe`, `ItemFormat455Bridge`, `ItemFormat455Codec`, `ItemLock`, `MapLimitPatch`, `MaxStackSize`, `MountSystem`, `NativeFont`, `OreWindow`, `Ping`, `RecreateCharacterCreation`, `RecreateCharacterSelection`, `RecreateHudGauges`, `RecreateLobby`, `RecreateWindowChrome`, `RightClickBuff`, `StatUncap`, `Watermark`.
- **`mods/windows/` (`55` files):** `WindowModule.h`, `WindowReaderHelpers.{h,cpp}`, `WindowRegistry.{h,cpp}`, and 25 `CGUI*Window{s}.{h,cpp}` pairs.
- **4.55 EDF bridge invariant:** `ItemFormat455Bridge.cpp` MUST restore `CEDF` pointers in `hkEdfClear`.
