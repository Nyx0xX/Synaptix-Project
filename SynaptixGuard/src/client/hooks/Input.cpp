#include "hooks/Input.h"
#include "core/Globals.h"
#include "core/SafeRead.h"
#include "diagnostics/EngineReferenceProbe.h"
#include "core/Logger.h"
#include "ui/Overlay.h"
#include "ui/ItemCollectionWindow.h"
#include "imgui.h"
#include "mods/MountSystem.h"
#include "mods/RightClickBuff.h"
#include "mods/ItemLock.h"
#include "mods/AutoReconnect.h"
#include "mods/ItemCollection.h"
#include "mods/AuctionHouse.h"
#include "mods/NpcBuffer.h"
#include "mods/RecreateLobby.h"
#include "mods/RecreateCharacterSelection.h"
#include "mods/RecreateWindowChrome.h"
#include <atomic>
#include <cstring>

// Forward declare ImGui Handler
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd,
                                                             UINT msg,
                                                             WPARAM wParam,
                                                             LPARAM lParam);

// WNDPROC g_oWndProc = nullptr; // [FIX] Removed duplicate definition. Defined
// in Globals.cpp

namespace Hooks {
namespace Input {

namespace {

constexpr uintptr_t kAddrNativeKeyStateArray = 0x02911F68u; // dword_2911F68[256] (1024 B)
constexpr size_t    kNativeKeyStateBytes     = 256u * sizeof(uint32_t);

std::atomic<bool> g_swallowLButtonUp{false};
std::atomic<bool> g_swallowRButtonUp{false};
std::atomic<bool> g_swallowMButtonUp{false};

void ClearNativeKeyStateArraySafe() {
#ifdef SYNAPTIXCLIENT_EXPORTS
  __try {
    void* pKeys = reinterpret_cast<void*>(kAddrNativeKeyStateArray);
    if (!SafeRead::IsBadWrite(pKeys, kNativeKeyStateBytes)) {
      std::memset(pKeys, 0, kNativeKeyStateBytes);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
#endif
}

bool IsWin32KeyboardMessage(UINT uMsg) {
  return uMsg == WM_KEYDOWN || uMsg == WM_KEYUP || uMsg == WM_CHAR ||
         uMsg == WM_DEADCHAR || uMsg == WM_SYSKEYDOWN || uMsg == WM_SYSKEYUP ||
         uMsg == WM_SYSCHAR;
}

} // namespace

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
  if (uMsg == WM_SIZE) {
    Mods::RecreateLobby::InvalidateLayout();
    Mods::RecreateCharacterSelection::InvalidateLayout();
  }
  if (uMsg == WM_KILLFOCUS ||
      (uMsg == WM_CAPTURECHANGED && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) ||
      (uMsg == WM_ACTIVATEAPP && !wParam)) {
    g_swallowLButtonUp.store(false, std::memory_order_relaxed);
    g_swallowRButtonUp.store(false, std::memory_order_relaxed);
    g_swallowMButtonUp.store(false, std::memory_order_relaxed);
    Mods::RecreateLobby::InvalidateInput();
    Mods::RecreateCharacterSelection::InvalidateInput();
  }

  bool bWantCaptureMouse = false;
  bool bWantCaptureKeyboard = false;
  bool bWantTextInput = false;

  const bool itemColOpen = Mods::ModItemCollection::Get().IsWindowOpen();
  const bool itemColModal = Mods::ModItemCollection::Get().IsConfirmModalOpen();
  const bool npcBufferOpen = Mods::NpcBuffer::Get().IsWindowOpen();
  const bool interactiveOverlayOpen = itemColOpen || npcBufferOpen;

  // ImGui Input & Blocking logic (ONLY if ImGui context is initialized!)
  if (ImGui::GetCurrentContext() != nullptr) {
    ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam);

    ImGuiIO &io = ImGui::GetIO();
    bWantCaptureMouse = io.WantCaptureMouse;
    bWantCaptureKeyboard = io.WantCaptureKeyboard;
    bWantTextInput = io.WantTextInput;

    // Native Inventory Drag-and-Drop release interception runs BEFORE mouse-up
    // swallowing so releasing a dragged native inventory item onto an eligible
    // ItemCollection slot returns it cleanly to the bag and opens ConfirmModal.
    if (uMsg == WM_LBUTTONUP && itemColOpen && !itemColModal) {
      if (Mods::ModItemCollection::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
        g_swallowLButtonUp.store(false, std::memory_order_relaxed);
        return TRUE;
      }
    }

    const bool bUIActive = bWantCaptureMouse || bWantCaptureKeyboard || itemColModal;
    if (bUIActive) {
      if (uMsg == WM_LBUTTONDOWN) {
        g_swallowLButtonUp.store(true, std::memory_order_relaxed);
        return TRUE;
      }
      if (uMsg == WM_RBUTTONDOWN) {
        g_swallowRButtonUp.store(true, std::memory_order_relaxed);
        return TRUE;
      }
      if (uMsg == WM_MBUTTONDOWN) {
        g_swallowMButtonUp.store(true, std::memory_order_relaxed);
        return TRUE;
      }
      if (uMsg == WM_LBUTTONDBLCLK || uMsg == WM_RBUTTONDBLCLK ||
          uMsg == WM_MBUTTONDBLCLK || uMsg == WM_MOUSEWHEEL ||
          uMsg == WM_MOUSEHWHEEL) {
        return TRUE;
      }
    }

    // Swallow matching mouse-up ONLY for clicks that began inside ImGui so
    // native camera/inventory drags passing over ImGui never get stuck.
    if (uMsg == WM_LBUTTONUP && g_swallowLButtonUp.exchange(false, std::memory_order_acq_rel)) {
      return TRUE;
    }
    if (uMsg == WM_RBUTTONUP && g_swallowRButtonUp.exchange(false, std::memory_order_acq_rel)) {
      return TRUE;
    }
    if (uMsg == WM_MBUTTONUP && g_swallowMButtonUp.exchange(false, std::memory_order_acq_rel)) {
      return TRUE;
    }
  }

  // [SYNAPTIX] AutoReconnect input gate (after ImGui so Exit Game button still works)
  if (Mods::AutoReconnect::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
    return TRUE;
  }

  // [SYNAPTIX] Priority VK_ESCAPE routing for interactive ImGui overlays
  // (ItemCollection modal -> ItemCollection window -> NpcBuffer window -> Native Game)
  if ((uMsg == WM_KEYDOWN || uMsg == WM_KEYUP) && wParam == VK_ESCAPE) {
    if (Mods::ModItemCollection::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
    }
    if (Mods::NpcBuffer::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
      return TRUE;
    }
  }

  // [SYNAPTIX] Strict keyboard isolation whenever ImGui captures keyboard/text input
  // or a confirmation modal is active. Runs AFTER ImGui_ImplWin32_WndProcHandler and
  // overlay ESC handlers, and BEFORE mod hotkeys (Ctrl+H, etc.) and native WndProc
  // so typing in searchBuf or confirming a modal NEVER leaks I/C/S/M/H/skills.
  const bool bEffectiveCaptureKeyboard = bWantCaptureKeyboard || itemColModal;
  if (UI::ItemCollectionWindow::ShouldSwallowNativeKeyMessage(
          static_cast<uint32_t>(uMsg),
          static_cast<uintptr_t>(wParam),
          bEffectiveCaptureKeyboard,
          bWantTextInput,
          interactiveOverlayOpen)) {
    ClearNativeKeyStateArraySafe();
    return 0;
  }

  // [SYNAPTIX] Window Chrome & Mount System interaction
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

  // [SYNAPTIX] Item Collection (Ctrl+J / ESC)
  if (Mods::ModItemCollection::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
    return TRUE;
  }

  // [SYNAPTIX] Auction House (Ctrl+H portable open)
  if (Mods::ModAuctionHouse::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
    return 0;
  }

  // [SYNAPTIX] NPC Buffer (ESC close)
  if (Mods::NpcBuffer::Get().HandleWndProc(hWnd, uMsg, wParam, lParam)) {
    return TRUE;
  }

  // Final safety net: if ImGui still wants keyboard/text input on an unhandled
  // keyboard message (e.g. VK_ESCAPE while an ImGui combo/input has focus with
  // no overlay ESC consumer), swallow it so native RF Online never receives it.
  if ((bEffectiveCaptureKeyboard || bWantTextInput) && IsWin32KeyboardMessage(uMsg)) {
    ClearNativeKeyStateArraySafe();
    return 0;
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
