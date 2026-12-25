# SynaptixGuard Client (`Synaptix.dll`) Index

> Direct router across `renderer/`, `war-optimizer/`, and `mods-hooks/` (no extra wrapper hop).

| Path | Open when... | Approx. |
|---|---|---|
| [renderer/d3d9-bridge-and-frontend.md](./renderer/d3d9-bridge-and-frontend.md) | Touching `FrontendDevice9`, dirty bits, shader cache, `CrowdInstBucketHot`, or D3D9 mapping | ~30 lines |
| [renderer/shared-d3d11-backend.md](./renderer/shared-d3d11-backend.md) | Touching `src/shared/renderer/`, `D3D11StateCache`, MPO present, or vendor-sync impact | ~30 lines |
| [renderer/flags-and-diagnostics.md](./renderer/flags-and-diagnostics.md) | Checking `EngineReference.*` markers, configs, F6/F9/F10 hotkeys, or DXVK probes | ~32 lines |
| [war-optimizer/500-bot-track.md](./war-optimizer/500-bot-track.md) | Checking 500-bot 60 FPS progression, Stage H regression, or `%bot` + F9 benchmark repro | ~30 lines |
| [war-optimizer/stages-nogos-and-governor.md](./war-optimizer/stages-nogos-and-governor.md) | Checking zero-sacrifice rules, 8 permanently unhooked FX RVAs, or `WarFrameGovernor` | ~30 lines |
| [war-optimizer/threading-and-saferead.md](./war-optimizer/threading-and-saferead.md) | Working on `SafeRead.h`, `ThreadOptimizer`, `SynaptixThreadPool`, or `RfsAsyncCache` | ~28 lines |
| [mods-hooks/hooks-and-nativefix.md](./mods-hooks/hooks-and-nativefix.md) | Checking client `DllMain` init order, loader-lock rules, `hooks/`, `nativefix/`, or `addresses/` | ~34 lines |
| [mods-hooks/client-mods.md](./mods-hooks/client-mods.md) | Adding/editing `IClientMod` modules (126 files incl. 7 new mods & `mods/windows/`) or `ModRegistry` | ~30 lines |
| [mods-hooks/imgui-and-recreate-ui.md](./mods-hooks/imgui-and-recreate-ui.md) | Touching ImGui `1.92.6`, `EtherAtlas`, `NativeIconProvider`, `Input.cpp` capture rules, or `CGUIVendingWindows` | ~26 lines |
