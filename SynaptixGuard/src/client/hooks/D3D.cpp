#include "core/Globals.h"
#include "core/SafeRead.h"
#include "hooks/D3D.h"
#include "diagnostics/EngineReferenceProbe.h"
#include "diagnostics/ResetEvidence.h"
#include "nativefix/FontStateBlock.h"
#include "nativefix/WarRenderOptimizer.h"
#include "renderer/D3D9Bridge.h"
#include "core/Logger.h"
#include <mutex>
#include <unordered_set>
#include "core/ModRegistry.h"
#include "mods/GameCredits.h"
#include "mods/RecreateLobby.h"
#include "mods/RecreateCharacterSelection.h"
#include "mods/RecreateCharacterCreation.h"
#include "ui/RecreateLobby.h"
#include "ui/RecreateCharacterSelection.h"
#include "ui/RecreateCharacterCreation.h"
#include "ui/RecreateHudGauges.h"
#include "ui/RecreateWindowChrome.h"
#include "mods/CooldownTimer.h"
#include "mods/BorderGradeIcon.h"
// #include "mods/OreWindow.h"
// Mod_FPS, Mod_Ping, Mod_Watermark — now dispatched via ModRegistry
#include "hooks/Input.h"

#include "MinHook.h"
#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "imgui.h"
#include "core/MemoryModule.h"
#include "res/resource.h"
#include <intrin.h>
#include <cstdio>
#include <wincrypt.h>
#include <vector>
#pragma comment(lib, "Crypt32.lib")
// windows.h is already in Globals.h

namespace Hooks {
namespace D3D {
IDirect3DDevice9 *g_pd3dDevice = nullptr; // [NEW] Global Device Instance
bool manualResizeAttempted = false;
bool createdWindowed = false;
bool requestedFullscreen = false;
bool requestedResizable = false;
enum class DisplayMode : unsigned char { Windowed, Borderless, Fullscreen };
static DisplayMode displayMode = DisplayMode::Windowed;
static bool protectedDisplayConfig = false;
static UINT configuredWidth = 0, configuredHeight = 0;
bool d3d11BackendSelected = false;
static IDirect3DDevice9 *g_activeD3D11Device = nullptr;
static thread_local bool g_inPresentImGuiPass = false;

void OnBeforeUIFlipRender() {
  if (d3d11BackendSelected && g_activeD3D11Device) {
    Synaptix::Client::Renderer::ResolveBridge3DSceneScale(g_activeD3D11Device);
  }
}

// Read the local startup configuration before the network/mod handshake.
// This deliberately accepts only the declarative boolean, never executes Lua.
static bool ReadResizable() {
  wchar_t path[MAX_PATH]{};
  if (!Diagnostics::EngineReference::ResolveExecutableRelativePath(L"Synaptix\\Config\\Renderer.lua", path)) return false;
  FILE* file = nullptr;
  if (_wfopen_s(&file, path, L"rt") != 0 || !file) return false;
  char line[256]{};
  bool result = false;
  while (fgets(line, sizeof(line), file)) {
    char value[16]{};
    if (sscanf_s(line, " Resizable = %15[a-z]", value, static_cast<unsigned>(sizeof(value))) == 1) {
      result = strcmp(value, "true") == 0;
      break;
    }
  }
  fclose(file);
  return result;
}

static bool ReadFullscreenRequest(bool nativeFullscreen) {
  wchar_t path[MAX_PATH]{}, value[16]{};
  if (!Diagnostics::EngineReference::ResolveExecutableRelativePath(L"R3Engine.ini", path)) return nativeFullscreen;
  GetPrivateProfileStringW(L"RenderState", L"bFullScreen", nativeFullscreen ? L"TRUE" : L"FALSE", value, 16, path);
  return _wcsicmp(value, L"TRUE") == 0;
}

// DPAPI is user-bound; reject corrupt/unknown versions and never execute the payload.
static bool ReadProtectedDisplayConfig() {
  wchar_t path[MAX_PATH]{};
  if (!Diagnostics::EngineReference::ResolveExecutableRelativePath(L"Synaptix\\Config\\Renderer.dat", path)) return false;
  FILE* file = nullptr;
  if (_wfopen_s(&file, path, L"rb") != 0 || !file) return false;
  std::vector<BYTE> buffer(65537);
  const size_t size = fread(buffer.data(), 1, buffer.size(), file);
  const bool okRead = !ferror(file) && size > 0 && size < buffer.size();
  fclose(file);
  if (!okRead) return false;
  DATA_BLOB in{static_cast<DWORD>(size), buffer.data()}, out{};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
  bool ok = false;
  if (out.pbData && out.cbData >= 14 && out.cbData <= 65536 && memcmp(out.pbData, "SRC1", 4) == 0 && out.pbData[4] <= 2) {
    UINT w = 0, h = 0;
    memcpy(&w, out.pbData + 5, 4); memcpy(&h, out.pbData + 9, 4);
    if (w >= 640 && w <= 7680 && h >= 480 && h <= 4320) {
      displayMode = static_cast<DisplayMode>(out.pbData[4]);
      configuredWidth = w; configuredHeight = h; ok = true;
    }
  }
  LocalFree(out.pbData);
  return ok;
}

static void ApplyDisplayPresentation(HWND hwnd, D3DPRESENT_PARAMETERS* pp) {
  if (!protectedDisplayConfig || !pp) return;
  MONITORINFO monitor{sizeof(monitor)};
  const bool hasMonitor =
      IsWindow(hwnd) &&
      GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
  const UINT monW = hasMonitor ? static_cast<UINT>(monitor.rcMonitor.right - monitor.rcMonitor.left) : 0u;
  const UINT monH = hasMonitor ? static_cast<UINT>(monitor.rcMonitor.bottom - monitor.rcMonitor.top) : 0u;

  if (displayMode == DisplayMode::Borderless) {
    pp->Windowed = TRUE;
    pp->FullScreen_RefreshRateInHz = 0;
    if (hasMonitor) {
      pp->BackBufferWidth = monW;
      pp->BackBufferHeight = monH;
    }
  } else if (displayMode == DisplayMode::Fullscreen) {
    pp->BackBufferWidth = configuredWidth;
    pp->BackBufferHeight = configuredHeight;
    // RF's post-CreateDevice SetWindowPos(HWND_NOTOPMOST, ..., SWP_SHOWWINDOW)
    // breaks DXGI exclusive fullscreen transitions. Keep windowed flip presentation
    // when RF has already switched the monitor mode via ChangeDisplaySettingsA.
    const bool modeAlreadySwitched = hasMonitor && monW == configuredWidth && monH == configuredHeight;
    pp->Windowed = (modeAlreadySwitched || createdWindowed) ? TRUE : FALSE;
    if (pp->Windowed) pp->FullScreen_RefreshRateInHz = 0;
  } else {
    pp->Windowed = TRUE;
    pp->FullScreen_RefreshRateInHz = 0;
  }
}

static void ApplyBorderlessFullscreen(HWND hwnd) {
  MONITORINFO monitor{sizeof(monitor)};
  if (!IsWindow(hwnd) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return;
  const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  const auto exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(hwnd, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW)) | WS_POPUP);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle & ~static_cast<LONG_PTR>(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME));
  const auto& r = monitor.rcMonitor;
  if (!SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                    SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE)) {
    Core::Log("[Renderer] borderless SetWindowPos failed err=%lu", GetLastError());
    return;
  }
  RECT client{};
  POINT origin{};
  if (GetClientRect(hwnd, &client) && ClientToScreen(hwnd, &origin)) {
    const LONG mw = r.right - r.left;
    const LONG mh = r.bottom - r.top;
    const bool exact = origin.x == r.left && origin.y == r.top && client.right == mw && client.bottom == mh;
    Core::Log("[Renderer] borderless monitor=%ldx%ld client=%ldx%ld origin=%ld,%ld exact=%d",
              mw, mh, client.right, client.bottom, origin.x - r.left, origin.y - r.top, exact ? 1 : 0);
  }
}

// Function Pointers
typedef IDirect3D9 *(APIENTRY *t_Direct3DCreate9)(UINT SDKVersion);
t_Direct3DCreate9 oDirect3DCreate9 = nullptr;

typedef HRESULT(APIENTRY *t_CreateDevice)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND,
                                          DWORD, D3DPRESENT_PARAMETERS *,
                                          IDirect3DDevice9 **);
t_CreateDevice oCreateDevice = nullptr;

typedef HRESULT(APIENTRY *t_EndScene)(IDirect3DDevice9 *);
t_EndScene oEndScene = nullptr;

typedef HRESULT(APIENTRY *t_Reset)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
t_Reset oReset = nullptr;

typedef HRESULT(APIENTRY *t_Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
t_Present oPresent = nullptr;

typedef HWND(WINAPI *t_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int,
                                        int, int, HWND, HMENU, HINSTANCE,
                                        LPVOID);
t_CreateWindowExA oCreateWindowExA = nullptr;

static HWND WINAPI hkCreateWindowExA(DWORD dwExStyle, LPCSTR lpClassName,
                                     LPCSTR lpWindowName, DWORD dwStyle,
                                     int X, int Y, int nWidth, int nHeight,
                                     HWND hWndParent, HMENU hMenu,
                                     HINSTANCE hInstance, LPVOID lpParam) {
  const bool isD3DWindow = lpClassName && !IS_INTRESOURCE(lpClassName) &&
                           strcmp(lpClassName, "D3D Window") == 0;
  bool borderlessCreate = false;
  if (isD3DWindow) {
    protectedDisplayConfig = ReadProtectedDisplayConfig();
    if (protectedDisplayConfig && displayMode == DisplayMode::Borderless) {
      MONITORINFO monitor{sizeof(monitor)};
      if (GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY),
                          &monitor)) {
        // RF_Online.bin creates "D3D Window" with WS_CAPTION when bFullScreen=FALSE;
        // Windows clamps overlapped windows to ~1071px client height on 1080p before
        // R3 InitDeviceObjects reads GetClientRect for native HUD layout. Create the
        // borderless popup at full monitor bounds immediately so native UI anchors at 1080.
        dwStyle = (dwStyle & ~static_cast<DWORD>(WS_OVERLAPPEDWINDOW | WS_VISIBLE)) |
                  WS_POPUP;
        dwExStyle &= ~static_cast<DWORD>(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE |
                                         WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME);
        if (hMenu) {
          DestroyMenu(hMenu);
          hMenu = nullptr;
        }
        X = monitor.rcMonitor.left;
        Y = monitor.rcMonitor.top;
        nWidth = monitor.rcMonitor.right - monitor.rcMonitor.left;
        nHeight = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
        borderlessCreate = true;
      }
    }
  }
  HWND hwnd = oCreateWindowExA
                  ? oCreateWindowExA(dwExStyle, lpClassName, lpWindowName,
                                     dwStyle, X, Y, nWidth, nHeight, hWndParent,
                                     hMenu, hInstance, lpParam)
                  : nullptr;
  if (hwnd && borderlessCreate) {
    SetClassLongPtrW(hwnd, GCLP_HBRBACKGROUND,
                     reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
  }
  return hwnd;
}

void Init() {
  MH_CreateHookApi(L"user32.dll", "CreateWindowExA",
                   (LPVOID)hkCreateWindowExA,
                   (LPVOID *)&oCreateWindowExA);
  // Hook Direct3DCreate9
  MH_CreateHookApi(L"d3d9.dll", "Direct3DCreate9",
                   (LPVOID)hkDirect3DCreate9,
                   (LPVOID *)&oDirect3DCreate9);
  MH_EnableHook(MH_ALL_HOOKS);
}

HRESULT APIENTRY hkEndScene(IDirect3DDevice9 *pDevice) {
  Diagnostics::ResetEvidence::ObserveEndSceneEntry();
  g_pd3dDevice = pDevice;

  if (g_inPresentImGuiPass) {
    return oEndScene(pDevice);
  }

  const HRESULT result = oEndScene(pDevice);
  // Wait until native initialization and a complete main scene have finished.
  // SetWindowPos can dispatch window messages; never do it inside CreateDevice.
  if (!manualResizeAttempted && SUCCEEDED(result)) {
    manualResizeAttempted = true;
    const bool borderlessOrFullscreenWindow =
        (protectedDisplayConfig &&
         (displayMode == DisplayMode::Borderless || (displayMode == DisplayMode::Fullscreen && createdWindowed))) ||
        (!protectedDisplayConfig && requestedFullscreen && createdWindowed);
    if (borderlessOrFullscreenWindow) ApplyBorderlessFullscreen(g_hGameWindow);
    else if (!requestedFullscreen && createdWindowed) Diagnostics::EngineReference::EnableManualResize(g_hGameWindow, true, requestedResizable);
  }

  if (Diagnostics::EngineReference::IsCaptureActive()) {
    IDirect3DSurface9 *pCurrentRT = nullptr;
    IDirect3DSurface9 *pBackBuffer = nullptr;
    bool isMainTarget = true;
    bool targetKnown = false;
    D3DSURFACE_DESC mainDesc{};

    if (SUCCEEDED(pDevice->GetRenderTarget(0, &pCurrentRT)) && pCurrentRT) {
      if (SUCCEEDED(pDevice->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pBackBuffer)) && pBackBuffer) {
        isMainTarget = (pCurrentRT == pBackBuffer);
        targetKnown = true;
        if (isMainTarget) {
          pBackBuffer->GetDesc(&mainDesc);
        }
        pBackBuffer->Release();
      }
      pCurrentRT->Release();
    }

    int currentState = -1;
    if (isMainTarget) {
      int *pGameState = (int *)0x00FEF950;
      currentState = (pGameState && !SafeRead::IsBad(pGameState, 4)) ? *pGameState : 0;
    }
    Diagnostics::EngineReference::EndScene(isMainTarget, targetKnown, mainDesc.Width, mainDesc.Height, currentState, result);
  }
  return result;
}

HRESULT APIENTRY hkReset(IDirect3DDevice9 *pDevice,
                         D3DPRESENT_PARAMETERS *pPresentationParameters) {
  ApplyDisplayPresentation(g_hGameWindow, pPresentationParameters);
  Diagnostics::ResetEvidence::WrapperScope resetScope;
  Diagnostics::ResetEvidence::Observe("entry", pDevice);
  Diagnostics::EngineReference::Parameters("reset-before", S_OK, pPresentationParameters, false);
  // 1. Notify features of device loss
  Features::CooldownTimer::OnDeviceLost();
  Mods::RecreateLobby::DeviceReady(false);
  Mods::RecreateCharacterSelection::DeviceReady(false);
  Mods::RecreateCharacterCreation::DeviceReady(false);

  // 2. Invalidate ImGui resources & capture GPU timer queries before reset
  if (d3d11BackendSelected && pDevice) {
    Synaptix::Client::Renderer::ResolveBridge3DSceneScale(pDevice);
  }
  g_activeD3D11Device = nullptr;
  Diagnostics::EngineReference::InvalidateGpuTimerQueries();
  ImGui_ImplDX9_InvalidateDeviceObjects();
  Diagnostics::ResetEvidence::Observe("after-overlay-invalidate", pDevice);

  // 3. Call original Reset
  HRESULT hr;
  {
    Diagnostics::ResetEvidence::OriginalScope originalScope;
    hr = oReset(pDevice, pPresentationParameters);
  }
  Diagnostics::ResetEvidence::Observe("after-original", pDevice);
  Diagnostics::EngineReference::Parameters("reset-result", hr, pPresentationParameters);

  // 4. Recreate resources after reset
  if (SUCCEEDED(hr)) {
    if (d3d11BackendSelected) {
      g_activeD3D11Device = pDevice;
    }
    ImGui_ImplDX9_CreateDeviceObjects();
    Features::CooldownTimer::OnDeviceReset();
    Mods::RecreateLobby::DeviceReady(true);
    Mods::RecreateCharacterSelection::DeviceReady(true);
    Mods::RecreateCharacterCreation::DeviceReady(true);
  }

  return hr;
}

HRESULT APIENTRY hkPresent(IDirect3DDevice9 *pDevice,
                           const RECT *pSourceRect,
                           const RECT *pDestRect,
                           HWND hDestWindowOverride,
                           const RGNDATA *pDirtyRegion) {
  const bool captureActive = Diagnostics::EngineReference::IsCaptureActive();
  NativeFix::WarRenderOptimizer::SetProfileCaptureActive(captureActive);
  if (d3d11BackendSelected) {
    g_activeD3D11Device = pDevice;
    Synaptix::Client::Renderer::ResolveBridge3DSceneScale(pDevice);
    static bool s_timingEnabled = false;
    static IDirect3DDevice9 *s_timingDevice = nullptr;
    if (s_timingEnabled != captureActive || s_timingDevice != pDevice) {
      Synaptix::Client::Renderer::SetBridgeCaptureTimingEnabled(pDevice, captureActive);
      s_timingEnabled = captureActive;
      s_timingDevice = pDevice;
    }
  }

  int *pGameState = (int *)0x00FEF950;
  const int currentState =
      (pGameState && !SafeRead::IsBad(pGameState, 4)) ? *pGameState : 0;

  // Render ImGui strictly once per Present on top of the completed native frame.
  const uint64_t imguiStartTsc = captureActive ? __rdtsc() : 0;
  if (captureActive && d3d11BackendSelected) {
    Synaptix::Client::Renderer::SetBridgeInImGuiPass(pDevice, true);
  }

  IDirect3DSurface9 *pBackBuffer = nullptr;
  IDirect3DSurface9 *pSavedRT = nullptr;
  bool restoredRT = false;
  D3DSURFACE_DESC mainDesc{};
  if (SUCCEEDED(pDevice->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pBackBuffer)) && pBackBuffer) {
    pBackBuffer->GetDesc(&mainDesc);
    if (SUCCEEDED(pDevice->GetRenderTarget(0, &pSavedRT)) && pSavedRT) {
      if (pSavedRT != pBackBuffer) {
        pDevice->SetRenderTarget(0, pBackBuffer);
        restoredRT = true;
      }
    }
  }

  if (SUCCEEDED(pDevice->BeginScene())) {
    if (mainDesc.Width > 0 && mainDesc.Height > 0) {
      Mods::RecreateLobby::ObserveEndScene(mainDesc.Width, mainDesc.Height);
      Mods::RecreateCharacterSelection::ObserveEndScene(mainDesc.Width, mainDesc.Height);
      Mods::RecreateCharacterCreation::ObserveEndScene(mainDesc.Width, mainDesc.Height);
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ModRegistry::Get().UpdateAll(currentState);
    ModRegistry::Get().RenderAll(currentState);

    Features::CooldownTimer::OnEndScene();
    Features::BorderGradeIcon::OnEndScene();

    // F6: Check Stats (Opcode 0xFFF9)
    if (GetAsyncKeyState(VK_F6) & 0x8000) {
      static DWORD lastF6 = 0;
      if (GetTickCount() - lastF6 > 1000) {
        if (g_GameSocket != INVALID_SOCKET && g_GameSocket != 0) {
          char pkt[4];
          *(unsigned short *)pkt = 4;
          *(unsigned short *)(pkt + 2) = 0xFFF9;
          send(g_GameSocket, pkt, 4, 0);
        }
        lastF6 = GetTickCount();
      }
    }

    ImGui::EndFrame();
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());

    Mods::RecreateLobby::FinishFrame();
    Mods::RecreateCharacterSelection::FinishFrame();
    Mods::RecreateCharacterCreation::FinishFrame();

    g_inPresentImGuiPass = true;
    oEndScene(pDevice);
    g_inPresentImGuiPass = false;
  }

  if (restoredRT && pSavedRT) {
    pDevice->SetRenderTarget(0, pSavedRT);
  }
  if (pSavedRT) pSavedRT->Release();
  if (pBackBuffer) pBackBuffer->Release();

  if (captureActive) {
    if (d3d11BackendSelected) {
      Synaptix::Client::Renderer::SetBridgeInImGuiPass(pDevice, false);
    }
    const uint64_t imguiCycles = __rdtsc() - imguiStartTsc;
    Diagnostics::EngineReference::RecordImGuiCycles(imguiCycles);
    if (d3d11BackendSelected) {
      Synaptix::Client::Renderer::AddBridgeImGuiCycles(pDevice, imguiCycles);
    }
    Diagnostics::EngineReference::EndGpuFrame(pDevice);
  }
  const HRESULT result =
      oPresent(pDevice, pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion);
  NativeFix::WarRenderOptimizer::OnPresent();
  if (d3d11BackendSelected && SUCCEEDED(result)) {
    const float nextScale = NativeFix::WarRenderOptimizer::GetRecommendedSceneRenderScale();
    Synaptix::Client::Renderer::BeginBridge3DSceneScale(pDevice, nextScale);
  }
  if (captureActive) {
    Diagnostics::EngineReference::ObservePresent(pDevice, currentState, result, d3d11BackendSelected);
    if (SUCCEEDED(result)) {
      Diagnostics::EngineReference::BeginGpuFrame(pDevice);
    }
  }
  return result;
}

HRESULT APIENTRY hkCreateDevice(IDirect3D9 *pD3D, UINT Adapter,
                                D3DDEVTYPE DeviceType, HWND hFocusWindow,
                                DWORD BehaviorFlags,
                                D3DPRESENT_PARAMETERS *pPresentationParameters,
                                IDirect3DDevice9 **ppReturnedDeviceInterface) {
  Diagnostics::EngineReference::Parameters("create-device-before", S_OK, pPresentationParameters, false);
  requestedFullscreen = ReadFullscreenRequest(pPresentationParameters && !pPresentationParameters->Windowed);
  requestedResizable = ReadResizable();
  HWND targetWindow = (pPresentationParameters && pPresentationParameters->hDeviceWindow)
                          ? pPresentationParameters->hDeviceWindow
                          : hFocusWindow;
  if (IsWindow(targetWindow)) {
    // RF_Online.bin registers "D3D Window" with WHITE_BRUSH; use BLACK_BRUSH so
    // popup show/activation transitions never paint a solid white client area.
    SetClassLongPtrW(targetWindow, GCLP_HBRBACKGROUND,
                     reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
  }
  protectedDisplayConfig = ReadProtectedDisplayConfig();
  if (protectedDisplayConfig) {
    requestedFullscreen = displayMode != DisplayMode::Windowed;
    ApplyDisplayPresentation(targetWindow, pPresentationParameters);
  }
  HRESULT hr =
      oCreateDevice(pD3D, Adapter, DeviceType, hFocusWindow, BehaviorFlags,
                    pPresentationParameters, ppReturnedDeviceInterface);
  Diagnostics::EngineReference::Parameters("create-device-result", hr, pPresentationParameters);

  if (SUCCEEDED(hr) && ppReturnedDeviceInterface &&
      *ppReturnedDeviceInterface) {
    IDirect3DDevice9 *pDevice = *ppReturnedDeviceInterface;
    g_pd3dDevice = pDevice; // [NEW] Store global pointer
    g_hGameWindow = hFocusWindow;
    createdWindowed = pPresentationParameters && pPresentationParameters->Windowed;
    manualResizeAttempted = false;

    // Init ImGui
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // Disable automatic imgui.ini file generation (zero disk footprint)
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // Load modern gaming font (Bahnschrift DIN-standard), fallback to Consolas
    // Fonts[0]: 14.0f (Standard HUD / Overlay font)
    // Fonts[1]: 36.0f (High-resolution Display / Cinematic Credits font)
    ImFont *font = nullptr;
    if (GetFileAttributesA(".\\Synaptix\\Fonts\\bahnschrift.ttf") != INVALID_FILE_ATTRIBUTES) {
      font = io.Fonts->AddFontFromFileTTF(".\\Synaptix\\Fonts\\bahnschrift.ttf", 14.0f);
      io.Fonts->AddFontFromFileTTF(".\\Synaptix\\Fonts\\bahnschrift.ttf", 36.0f);
    } else if (GetFileAttributesA("C:\\Windows\\Fonts\\bahnschrift.ttf") != INVALID_FILE_ATTRIBUTES) {
      font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\bahnschrift.ttf", 14.0f);
      io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\bahnschrift.ttf", 36.0f);
    } else if (GetFileAttributesA(".\\Synaptix\\Fonts\\consola.ttf") != INVALID_FILE_ATTRIBUTES) {
      font = io.Fonts->AddFontFromFileTTF(".\\Synaptix\\Fonts\\consola.ttf", 14.0f);
      io.Fonts->AddFontFromFileTTF(".\\Synaptix\\Fonts\\consola.ttf", 36.0f);
    }
    if (!font)
      io.Fonts->AddFontDefault();

    // Append the title face; preserve existing Fonts[0]/Fonts[1] contracts.
    ImFont* lobbyTitle = nullptr;
    ImFontConfig lobbyFontConfig;
    lobbyFontConfig.Flags |= ImFontFlags_NoLoadError;
    if (GetFileAttributesA(".\\Synaptix\\Fonts\\Cinzel.ttf") != INVALID_FILE_ATTRIBUTES)
      lobbyTitle = io.Fonts->AddFontFromFileTTF(".\\Synaptix\\Fonts\\Cinzel.ttf", 44.0f, &lobbyFontConfig);
    UI::RecreateLobby::BindFonts(lobbyTitle, io.Fonts->Fonts.Size ? io.Fonts->Fonts[0] : nullptr);
    UI::RecreateCharacterSelection::BindFonts(lobbyTitle, io.Fonts->Fonts.Size ? io.Fonts->Fonts[0] : nullptr);
    UI::RecreateCharacterCreation::BindFonts(lobbyTitle, io.Fonts->Fonts.Size ? io.Fonts->Fonts[0] : nullptr);
    UI::RecreateHudGauges::BindFonts(lobbyTitle, io.Fonts->Fonts.Size ? io.Fonts->Fonts[0] : nullptr);
    UI::RecreateWindowChrome::BindFonts(io.Fonts->Fonts.Size ? io.Fonts->Fonts[0] : nullptr);
    Mods::GameCredits::BindTitleFont(lobbyTitle);

    ImGui_ImplWin32_Init(hFocusWindow);
    ImGui_ImplDX9_Init(pDevice); // Essential
    Mods::RecreateLobby::DeviceReady(true);
    Mods::RecreateCharacterSelection::DeviceReady(true);
    Mods::RecreateCharacterCreation::DeviceReady(true);

    // Hook Input safely (avoid overwriting g_oWndProc with hkWndProc)
    if (hFocusWindow) {
      LONG_PTR prev = GetWindowLongPtrA(hFocusWindow, GWLP_WNDPROC);
      if (prev && prev != (LONG_PTR)Hooks::Input::hkWndProc) {
        g_oWndProc = (WNDPROC)SetWindowLongPtrA(hFocusWindow, GWLP_WNDPROC,
                                                (LONG_PTR)Hooks::Input::hkWndProc);
      }
    }

    // Hook Reset, Present & EndScene via VTable
    void **vTable = *(void ***)pDevice;
    Diagnostics::EngineReference::DeviceTargets(vTable[16], vTable[42], vTable[17]);
    Diagnostics::ResetEvidence::Configure(vTable[16]);
    // Promoted automatically for the D3D11 bridge backend; on legacy D3D9/DXVK
    // backends it stays test-only until EngineReference.capture + EngineReference.fontfix exist.
    NativeFix::FontStateBlock::Install(vTable[61], d3d11BackendSelected);

    // Index 16: Reset
    if (MH_CreateHook(vTable[16], &hkReset, (LPVOID *)&oReset) == MH_OK) {
      MH_EnableHook(vTable[16]);
    }

    // Index 17: Present
    if (vTable[17] &&
        MH_CreateHook(vTable[17], &hkPresent, (LPVOID *)&oPresent) == MH_OK) {
      MH_EnableHook(vTable[17]);
    }

    // Index 42: EndScene
    if (MH_CreateHook(vTable[42], &hkEndScene, (LPVOID *)&oEndScene) == MH_OK) {
      MH_EnableHook(vTable[42]);
    }

    if (d3d11BackendSelected && Diagnostics::EngineReference::IsCaptureActive()) {
      Synaptix::Client::Renderer::SetBridgeCaptureTimingEnabled(pDevice, true);
    }
    NativeFix::WarRenderOptimizer::SetProfileCaptureActive(Diagnostics::EngineReference::IsCaptureActive());
  }
  return hr;
}

typedef LONG NTSTATUS;
typedef NTSTATUS(WINAPI *pfnRtlGetCompressionWorkSpaceSize)(
    USHORT CompressionFormatAndEngine,
    PULONG CompressBufferWorkSpaceSize,
    PULONG CompressFragmentWorkSpaceSize
);
typedef NTSTATUS(WINAPI *pfnRtlDecompressBufferEx)(
    USHORT CompressionFormat,
    PUCHAR UncompressedBuffer,
    ULONG UncompressedBufferSize,
    PUCHAR CompressedBuffer,
    ULONG CompressedBufferSize,
    PULONG FinalUncompressedSize,
    PVOID WorkSpace
);
typedef NTSTATUS(WINAPI *pfnRtlDecompressBuffer)(
    USHORT CompressionFormat,
    PUCHAR UncompressedBuffer,
    ULONG UncompressedBufferSize,
    PUCHAR CompressedBuffer,
    ULONG CompressedBufferSize,
    PULONG FinalUncompressedSize
);

static HMEMORYMODULE s_hVulkanModule = nullptr;
static t_Direct3DCreate9 s_pfnVulkanCreate9 = nullptr;
static bool s_bVulkanAttempted = false;

static bool IsVulkanAvailable() {
  HMODULE hVulkan = LoadLibraryA("vulkan-1.dll");
  if (!hVulkan) return false;
  FARPROC pFunc = GetProcAddress(hVulkan, "vkCreateInstance");
  FreeLibrary(hVulkan);
  return pFunc != nullptr;
}

static IDirect3D9 *LoadEmbeddedRenderEngine(UINT SDKVersion) {
  if (s_pfnVulkanCreate9) {
    return s_pfnVulkanCreate9(SDKVersion);
  }

  if (s_bVulkanAttempted) {
    return nullptr;
  }
  s_bVulkanAttempted = true;

  if (!IsVulkanAvailable()) {
    return nullptr;
  }

  HMODULE hSelf = g_hModule ? g_hModule : GetModuleHandleA("Synaptix.dll");
  if (!hSelf) {
    return nullptr;
  }

  HRSRC hRes = FindResourceA(hSelf, MAKEINTRESOURCEA(IDR_RENDER_ENGINE), (LPCSTR)RT_RCDATA);
  if (!hRes) {
    return nullptr;
  }

  HGLOBAL hGlob = LoadResource(hSelf, hRes);
  if (!hGlob) return nullptr;

  BYTE *pBlob = (BYTE *)LockResource(hGlob);
  DWORD dwBlobSize = SizeofResource(hSelf, hRes);
  if (!pBlob || dwBlobSize < 12) return nullptr;

  // Header verification: 'SYNX' (0x584E5953)
  if (*(DWORD *)pBlob != 0x584E5953) {
    return nullptr;
  }

  DWORD dwOrigSize = *(DWORD *)(pBlob + 4);
  DWORD dwCompSize = *(DWORD *)(pBlob + 8);
  BYTE *pPayload = pBlob + 12;

  if (dwBlobSize < dwCompSize + 12) return nullptr;

  // Decrypt XOR payload in memory
  BYTE *pCompDecrypted = (BYTE *)VirtualAlloc(nullptr, dwCompSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!pCompDecrypted) return nullptr;

  static const char s_Key[] = "Synaptix_Engine_Secret_Key_2026!";
  size_t keyLen = strlen(s_Key);
  for (DWORD i = 0; i < dwCompSize; ++i) {
    pCompDecrypted[i] = pPayload[i] ^ (BYTE)s_Key[i % keyLen];
  }

  // Decompress into raw PE memory buffer
  BYTE *pRawPE = (BYTE *)VirtualAlloc(nullptr, dwOrigSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!pRawPE) {
    VirtualFree(pCompDecrypted, 0, MEM_RELEASE);
    return nullptr;
  }

  HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
  pfnRtlGetCompressionWorkSpaceSize RtlGetCompressionWorkSpaceSize = 
      hNtdll ? (pfnRtlGetCompressionWorkSpaceSize)GetProcAddress(hNtdll, "RtlGetCompressionWorkSpaceSize") : nullptr;
  pfnRtlDecompressBufferEx RtlDecompressBufferEx = 
      hNtdll ? (pfnRtlDecompressBufferEx)GetProcAddress(hNtdll, "RtlDecompressBufferEx") : nullptr;
  pfnRtlDecompressBuffer RtlDecompressBuffer = 
      hNtdll ? (pfnRtlDecompressBuffer)GetProcAddress(hNtdll, "RtlDecompressBuffer") : nullptr;

  ULONG workSpaceSize = 0, fragSpaceSize = 0;
  if (RtlGetCompressionWorkSpaceSize) {
    RtlGetCompressionWorkSpaceSize(0x0004, &workSpaceSize, &fragSpaceSize);
  }
  PVOID pWorkSpace = (workSpaceSize > 0) ? VirtualAlloc(nullptr, workSpaceSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : nullptr;

  ULONG finalUncompressed = 0;
  NTSTATUS status = -1;
  if (RtlDecompressBufferEx && pWorkSpace) {
    status = RtlDecompressBufferEx(0x0004, pRawPE, dwOrigSize, pCompDecrypted, dwCompSize, &finalUncompressed, pWorkSpace);
  } else if (RtlDecompressBuffer) {
    status = RtlDecompressBuffer(0x0004, pRawPE, dwOrigSize, pCompDecrypted, dwCompSize, &finalUncompressed);
  }

  if (pWorkSpace) {
    VirtualFree(pWorkSpace, 0, MEM_RELEASE);
  }

  // Securely wipe and free decrypted compressed buffer
  RtlSecureZeroMemory(pCompDecrypted, dwCompSize);
  VirtualFree(pCompDecrypted, 0, MEM_RELEASE);

  if (status != 0 || finalUncompressed != dwOrigSize) {
    VirtualFree(pRawPE, 0, MEM_RELEASE);
    return nullptr;
  }

  // Configure environment variables for silent zero-log operation and high multi-thread draw speed
  SetEnvironmentVariableA("DXVK_LOG_LEVEL", "none");
  SetEnvironmentVariableA("DXVK_LOG_PATH", "none");
  Diagnostics::EngineReference::ConfigureBackendWarnings();
  SetEnvironmentVariableA("DXVK_STATE_CACHE", "0");
  SetEnvironmentVariableA("DXVK_CONFIG",
      "dxvk.enableStateCache=false;"
      "dxvk.enableAsync=true;"
      "dxvk.gpl=true;"
      "dxvk.numCompilerThreads=0;"
      "d3d9.maxPendingFrameQueries=1;"
      "d3d9.presentInterval=0;"
      "d3d9.maxFrameRate=0;"
      "d3d9.lenientClear=True;"
      "d3d9.allowDiscard=True;"
      "d3d9.invariantPosition=True;"
      "d3d9.forceSamplerTypeSpecConstants=True;"
      "d3d9.deferSurfaceCreation=True;"
      "d3d9.evictManagedOnUnlock=True;"
      "d3d9.memoryTrackTest=True;"
      "d3d9.samplerAnisotropy=16;"
      "d3d9.noExplicitFrontBuffer=True"
  );

  // Load PE directly from memory without writing to disk
  s_hVulkanModule = MemoryLoadLibrary(pRawPE, dwOrigSize);

  // Securely wipe raw PE memory buffer immediately
  RtlSecureZeroMemory(pRawPE, dwOrigSize);
  VirtualFree(pRawPE, 0, MEM_RELEASE);

  if (!s_hVulkanModule) {
    return nullptr;
  }

  s_pfnVulkanCreate9 = (t_Direct3DCreate9)MemoryGetProcAddress(s_hVulkanModule, "Direct3DCreate9");
  if (!s_pfnVulkanCreate9) {
    return nullptr;
  }

  return s_pfnVulkanCreate9(SDKVersion);
}

static void LogD3D11BridgeUnimplemented(const char* slotName) {
  if (!slotName) return;
  static std::mutex s_mutex;
  static std::unordered_set<const void*> s_loggedPtrs;
  {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_loggedPtrs.insert(slotName).second) return;
  }
  Diagnostics::EngineReference::LogFormatted("d3d11-bridge-unimplemented slot=%s", slotName);
  Core::Log("[D3D11Bridge] Unimplemented D3D9 slot first hit: %s", slotName);
}

static void LogD3D11BridgeDiag(const char* message) {
  if (!message) return;
  Diagnostics::EngineReference::LogFormatted("%s", message);
  Core::Log("[D3D11Bridge] %s", message);
}

IDirect3D9 *APIENTRY hkDirect3DCreate9(UINT SDKVersion) {
  const bool forcedSystem = Diagnostics::EngineReference::IsEmbeddedRendererDisabled();
  const bool d3d11OptIn = !forcedSystem && Diagnostics::EngineReference::IsD3D11OptInEnabled();

  IDirect3D9 *pD3D = nullptr;
  bool d3d11Selected = false;
  if (d3d11OptIn) {
    Synaptix::Client::Renderer::BridgeOptions opts{};
    opts.enableDebugLayer = false;
    opts.forcePresentInterval = 0;
    opts.unimplementedLog = &LogD3D11BridgeUnimplemented;
    opts.diagnosticsLog = &LogD3D11BridgeDiag;
    std::string probeDiag;
    pD3D = Synaptix::Client::Renderer::CreateDirect3D9(SDKVersion, opts, &probeDiag);
    if (!probeDiag.empty()) {
      LogD3D11BridgeDiag(probeDiag.c_str());
    }
    if (pD3D) {
      d3d11Selected = true;
    } else {
      LogD3D11BridgeDiag("d3d11-optin-fallback reason=probe-failed-falling-back-before-createdevice");
    }
  }

  if (!pD3D && !forcedSystem) {
    pD3D = LoadEmbeddedRenderEngine(SDKVersion);
  }
  const bool embeddedReturnedObject = !d3d11Selected && (pD3D != nullptr);
  if (!pD3D) {
    pD3D = oDirect3DCreate9(SDKVersion);
  }
  d3d11BackendSelected = d3d11Selected;
  if (pD3D) {
    void **vTable = *(void ***)pD3D;
    Diagnostics::EngineReference::Factory(embeddedReturnedObject, pD3D, vTable[16], forcedSystem, d3d11Selected);
    if (MH_CreateHook(vTable[16], &hkCreateDevice, (LPVOID *)&oCreateDevice) ==
        MH_OK) {
      MH_EnableHook(vTable[16]);
    }
  } else Diagnostics::EngineReference::Factory(embeddedReturnedObject, nullptr, nullptr, forcedSystem, d3d11Selected);
  return pD3D;
}
} // namespace D3D
} // namespace Hooks
