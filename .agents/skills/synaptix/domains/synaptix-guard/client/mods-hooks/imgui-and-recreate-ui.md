---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixGuard/src/client/ui
  - SynaptixGuard/src/client/hooks/D3D.cpp
  - SynaptixGuard/src/client/hooks/Input.cpp
  - SynaptixGuard/src/client/ui/EtherAtlas.h
  - SynaptixGuard/src/client/ui/NativeIconProvider.h
  - SynaptixGuard/src/client/ui/windows/CGUIVendingWindows.cpp
---

# Client ImGui (`1.92.6`), `EtherAtlas` and Recreated UI Invariants

- **ImGui version:** `1.92.6` WIP (`19255`). Render strictly **once** per frame inside `hkPresent` (`g_inPresentImGuiPass`).
- **Keep `ImGui_ImplDX9_Init(pDevice)` (`d3d11ImGuiReady = false`):** Do not switch to `ImGui_ImplDX11_Init` — `RadarUI` passes `IDirect3DTexture9*` directly as `ImTextureID`.
- **Fast ImGui bridge path (`RenderBridgeImGuiDrawDataFast` in `hooks/D3D.cpp`):** Requires all `ImTextureData->Status == OK`, no `UserCallback`, `sizeof(ImDrawVert) == 20`, and `sizeof(ImDrawIdx) == 2`. Must call `D3D11StateCache::InvalidateBindings()` after raw D3D11 rendering.
- **Hybrid 9-Slice Atlas & Native Icon Pipeline:** `EtherAtlas` (`ui/EtherAtlas.{h,cpp}`, `content/client/Synaptix/Assets/UI/ether-of-heaven-ui-atlas.png` 1024×1024 RGBA8, 11 regions, `>=16px` gutters, 0 `UserCallback`s) + `NativeIconProvider` (`ui/NativeIconProvider.{h,cpp}`, resolves native `IDirect3DTexture9*` + UVs from `CSpriteMgr` `0x027BE9F8`, invalidated on `hkReset` & world exit).
- **CRITICAL `Input.cpp` Keyboard & Mouse Isolation (`hooks/Input.cpp:204-308`):** NEVER gate native keystroke/mouse swallowing on passive `io.WantCaptureKeyboard` — ImGui sets it whenever any ImGui window has focus, breaking native hotkeys (`I`, `C`, `J`, `Ctrl+H`) and `RightClickBuff` right-clicks outside ImGui. Gate keyboard isolation strictly on `io.WantTextInput || itemColModal` and mouse capture on `io.WantCaptureMouse || itemColModal`.
- **`CGUIVendingWindows` (`ui/windows/CGUIVendingWindows.cpp`):** Includes `RegDialogVtableRva` (`0x6B2D3C`), hollow 9-slice `EtherAtlas` framing, Gold/Cash badges, and a live Cash Coin balance pill in the `CGUIVendingMachineWindow` top-right header band.
- **Preserved settings:** Keep `io.IniFilename = nullptr` and preserve `Fonts[0]` / `Fonts[1]` slot order.
