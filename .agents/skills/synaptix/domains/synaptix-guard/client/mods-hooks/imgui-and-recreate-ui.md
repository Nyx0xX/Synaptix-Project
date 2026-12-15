---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/ui
  - SynaptixGuard/src/client/hooks/D3D.cpp
---

# Client ImGui (`1.92.6`) and Recreated UI Invariants

- **ImGui version:** `1.92.6` WIP (`19255`). Render strictly **once** per frame inside `hkPresent` (`g_inPresentImGuiPass`).
- **Keep `ImGui_ImplDX9_Init(pDevice)` (`d3d11ImGuiReady = false`):** Do not switch to `ImGui_ImplDX11_Init` — `RadarUI` passes `IDirect3DTexture9*` directly as `ImTextureID`.
- **Fast ImGui bridge path (`RenderBridgeImGuiDrawDataFast` in `hooks/D3D.cpp`):** Requires all `ImTextureData->Status == OK`, no `UserCallback`, `sizeof(ImDrawVert) == 20`, and `sizeof(ImDrawIdx) == 2`. Must call `D3D11StateCache::InvalidateBindings()` after raw D3D11 rendering.
- **Preserved settings:** Keep `io.IniFilename = nullptr` and preserve `Fonts[0]` / `Fonts[1]` slot order.
