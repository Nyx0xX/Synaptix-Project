---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixGuard/src/client/mods
  - SynaptixGuard/src/client/core/ModRegistry.cpp
  - SynaptixGuard/src/client/app/DllMain.cpp
  - SynaptixGuard/src/shared/protocol/ModNames.h
  - SynaptixGuard/src/client/ui/ItemCollectionWindow.cpp
---

# Switchable Client Mods (`src/client/mods/` — 126 Files)

## Adding a Switchable Mod

1. Add `inline constexpr const char*` key inside `namespace ModNames` in `src/shared/protocol/ModNames.h` (`45` constants; not `Protocol::ModNames`).
2. Add `src/client/mods/<PascalCase>.{h,cpp}` implementing `IClientMod` returning `ModNames::<Key>`.
3. Register via `ModRegistry::Register()` in `src/client/app/DllMain.cpp` (registration order = execution order; `ModRegistry.cpp` dispatches inside a single SEH frame).
4. Mirror server handler in `src/server/mods/` (if needed) and toggle in `content/server/Synaptix/Config/ModConfig.lua`.

## Directory Breakdown & Key Mod Invariants

- **Core & 7 New Production Mods (`src/client/mods/`):** Original 29 pairs (`AnimusRank`..`Watermark`) + 6 client mod pairs (`AuctionHouse`, `AutoReconnect` [disabled by default], `BuffExtension`, `ItemCollection`, `NpcBuffer`, `PartySizeExpansion`) + `NpcButtonHook` infra in `src/client/hooks/` (`0x004613A0`, IDs `156..255`), plus `mods/windows/` (`WindowModule.h`, `WindowReaderHelpers`, `WindowRegistry`, 25 `CGUI*Window{s}` pairs).
- **`RightClickBuff::HitTestBuff` (`mods/RightClickBuff.cpp:61-115`):** Hit-tests live per-child `CGUIObject` screen rects up to **16** buff slots (paired with `BuffExtension` slots `8..15`).
- **`ItemCollectionWindow` (`ui/ItemCollectionWindow.cpp`):** `##RowHit` MUST render BEFORE socket buttons with `ImGui::SetNextItemAllowOverlap()`, and active inventory drags non-destructively promote matching collections to the top of `cachedFilteredPos` with both socket-level and row-level drop targets.
- **4.55 EDF bridge invariant:** `ItemFormat455Bridge.cpp` MUST restore `CEDF` pointers in `hkEdfClear`.
- **Zero client outbound HTTP:** `Synaptix.dll` must remain `CLIENT_HTTP_IMPORTS=NONE` (`dumpbin /imports`).
