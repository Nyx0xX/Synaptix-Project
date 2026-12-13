#include "hooks/Input.h"
#include "core/Globals.h"
#include "diagnostics/EngineReferenceProbe.h"
#include "core/Logger.h"
#include "ui/Overlay.h"
#include "imgui.h"
#include "mods/MountSystem.h"
#include "mods/RightClickBuff.h"
#include "mods/ItemLock.h"
#include "mods/RecreateLobby.h"
#include "mods/RecreateCharacterSelection.h"
#include "mods/RecreateWindowChrome.h"

// Forward declare ImGui Handler
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd,
                                                             UINT msg,
                                                             WPARAM wParam,
                                                             LPARAM lParam);

// WNDPROC g_oWndProc = nullptr; // [FIX] Removed duplicate definition. Defined
// in Globals.cpp

namespace Hooks {
namespace Input {

void Init() {
  if (g_oWndProc) return; // Already hooked

  // Find RF Online Window
  HWND hGameWnd = FindWindowA("RF Online", nullptr);
  if (!hGameWnd) {
    hGameWnd = FindWindowA(nullptr, "RF Online");
  }

  if (hGameWnd) {
    LONG_PTR prev = GetWindowLongPtrA(hGameWnd, GWLP_WNDPROC);
    if (prev && prev != (LONG_PTR)hkWndProc) {
      g_oWndProc =
          (WNDPROC)SetWindowLongPtrA(hGameWnd, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
    }
  }
}
LRESULT __stdcall hkWndProc(HWND hWnd, UINT uMsg, WPARAM wParam,
                            LPARAM lParam) {
  Diagnostics::EngineReference::WindowMessage(uMsg, wParam, lParam);
  if (uMsg == WM_SIZE) { Mods::RecreateLobby::InvalidateLayout(); Mods::RecreateCharacterSelection::InvalidateLayout(); }
  if (uMsg == WM_KILLFOCUS || (uMsg == WM_CAPTURECHANGED && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) ||
      (uMsg == WM_ACTIVATEAPP && !wParam)) { Mods::RecreateLobby::InvalidateInput(); Mods::RecreateCharacterSelection::InvalidateInput(); }
  bool bUIActive = false;

  // ImGui Input & Blocking logic (ONLY if ImGui context is initialized!)
  if (ImGui::GetCurrentContext() != nullptr) {
    ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam);

    ImGuiIO &io = ImGui::GetIO();
    bUIActive = io.WantCaptureMouse || io.WantCaptureKeyboard;

    // If ImGui wants input, we block the game
    if (bUIActive) {
      if (uMsg == WM_LBUTTONDOWN || uMsg == WM_RBUTTONDOWN ||
          uMsg == WM_MBUTTONDOWN || uMsg == WM_MOUSEWHEEL) {
        return true; // Block clicks/scroll
      }
    }
  }

  // [SYNAPTIX] Mount System interaction
  if (Mods::RecreateWindowChrome::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
  }
  if (Mods::ModMountSystem::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
  }

  // [SYNAPTIX] Right-Click Remove Buff interaction
  if (Mods::ModRightClickBuff::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
  }

  // [SYNAPTIX] Item Lock interaction
  if (Mods::ModItemLock::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
  }

  // [SYNAPTIX] Credits Escape Logic
  if (uMsg == WM_KEYDOWN && wParam == VK_ESCAPE) {
    // Just clear custom data. Let Native Game handle state transition.
    SynaptixUI::ClearCredits();
  }

  // [SYNAPTIX] Cursor Logic Debugging
  // If Cursor logic is broken, maybe we need to override WM_SETCURSOR?
  if (uMsg == WM_SETCURSOR) {
    // Core::Log("[Input] WM_SETCURSOR intercepted.");
    // If we return TRUE here, we block game's SetCursor.
    // For now, let's pass it through but log it if needed.
  }

  if (!g_oWndProc || g_oWndProc == hkWndProc) {
    return DefWindowProcA(hWnd, uMsg, wParam, lParam);
  }
  return CallWindowProc(g_oWndProc, hWnd, uMsg, wParam, lParam);
}
} // namespace Input
} // namespace Hooks
