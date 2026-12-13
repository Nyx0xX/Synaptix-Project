#include "mods/BorderGradeTooltip.h"
#include "core/Globals.h"
#include "hooks/NativeRectGateway.h"
#include "core/Logger.h"
#include "addresses/Engine.h"
#include "addresses/Logic.h"
#include "addresses/UI.h"
#include "hooks/UI.h"
#include "mods/GradeVisuals.h"
#include "mods/BorderGradeIcon.h"
#include "MinHook.h"
#include <cstdio>
#include <cstring>

namespace Mods {
namespace BorderGradeTooltip {

// --- [ Internal Hook Signatures ] ---
typedef int(__cdecl *tGetGradeColor)(unsigned char grade);
tGetGradeColor oGetGradeColor = (tGetGradeColor)(RVA_GET_GRADE_COLOR);

typedef void(__cdecl *tTooltipPreparer)(void *a1, void *Source,
                                        unsigned char a3);
tTooltipPreparer oTooltipPreparer = (tTooltipPreparer)(RVA_TOOLTIP_PREPARER);

// Universal tooltip content dispatcher (sub_4241E0): builds ALL windows for ALL
// item types in one call. We scope grade capture around it.
typedef void(__cdecl *tTooltipContentDispatch)(void *a1, char a2, char a3);
tTooltipContentDispatch oTooltipContentDispatch =
    (tTooltipContentDispatch)(RVA_TOOLTIP_CONTENT_DISPATCH);

typedef int(__fastcall *tTooltipRender)(void *pThis, void *edx);
tTooltipRender oTooltipRender = (tTooltipRender)(RVA_TOOLTIP_RENDER_LOOP);

// [Aether] Bugfix Tooltip Preview Race:
// Replace RVA_TOOLTIP_TOGGLE (sub_60C3B0 = SetTalicSockets, which receives NULL for
// accessories/capes/plain-text) with RVA_TOOLTIP_CLEAR_ALL (sub_60C700) and
// RVA_TOOLTIP_INIT_BUFFER (sub_625100) so plain-text tooltips still reset to Grade 0
// without wiping Rings/Amulets/Capes/Talic-free items.
typedef void *(__fastcall *tTooltipClearAll)(void *pThis, void *edx);
tTooltipClearAll oTooltipClearAll = (tTooltipClearAll)(RVA_TOOLTIP_CLEAR_ALL);

typedef void *(__cdecl *tTooltipInitBuffer)(char windowIdx);
tTooltipInitBuffer oTooltipInitBuffer =
    (tTooltipInitBuffer)(RVA_TOOLTIP_INIT_BUFFER);

typedef bool(__fastcall *tTooltipIsActive)(void *pThis, void *edx,
                                           unsigned char index);
tTooltipIsActive oTooltipIsActive = (tTooltipIsActive)(RVA_TOOLTIP_IS_ACTIVE);

typedef int(__cdecl *tDrawRect)(int x1, int y1, int x2, int y2, int color);
tDrawRect oDrawRect = (tDrawRect)(RVA_DRAW_RECT);

typedef void *(__fastcall *tEquippedLabelProc)(void *pThis, void *edx);
tEquippedLabelProc oEquippedLabelProc =
    (tEquippedLabelProc)(RVA_EQUIPPED_LABEL_PROC);

typedef void(__cdecl *tTextOut)(int x, int y, const char *text, int color,
                                int size, float alpha);
tTextOut oTextOut = (tTextOut)(RVA_TEXT_OUT_PROC);

// --- [ State Management ] ---
bool g_InTooltipScope = false;
bool g_IsDrawingEquippedLabel = false;
bool g_InTooltipPreparer = false;
int g_ActiveRenderIndex = -1;
void *g_ActiveTooltipMgr = nullptr;
unsigned int g_TooltipSlotColors[3] = {0, 0, 0};
unsigned char g_TooltipSlotGrades[3] = {255, 255,
                                        255}; // grade per tooltip window

// Engine's per-window tooltip index (IDA byte_27C0CFC). The preparer sets this
// via sub_625100(N) to the window it's building, then calls GetGradeColor and
// stores the color in its own per-window array — the SAME source that drives
// the (always-correct) item-name color. Capturing with THIS index while inside
// the preparer locks our grade to the same window as the name → no fast-hover
// drift.
static unsigned char *const pEngineTipWindowIdx =
    (unsigned char *)ADDR_TOOLTIP_WINDOW_INDEX;

// The render loop (sub_60C8B0) walks the same window index space 0..2 and calls
// sub_60C7B0(_, i) — our hkTooltipIsActive — so g_ActiveRenderIndex tracks the
// window currently being drawn. Capture (preparer index) and replay (render
// index) therefore share one index space; there is no capture/draw mismatch.

// Grade for the tooltip window currently being rendered (for the tooltip icon
// border). Returns 0xFF if none.
unsigned char GetActiveTooltipGrade() {
  // [Aether] Bugfix Tooltip Preview Race:
  // Enforce active tooltip render scope before returning active tooltip window grade.
  if (!g_InTooltipScope)
    return 0xFF;
  int idx = g_ActiveRenderIndex;
  if (idx >= 0 && idx < 3 && g_TooltipSlotGrades[idx] <= 11)
    return g_TooltipSlotGrades[idx];
  return 0xFF;
}

unsigned char GetTooltipGradeForIndex(int idx) {
  if (idx >= 0 && idx < 3 && g_TooltipSlotGrades[idx] <= 11)
    return g_TooltipSlotGrades[idx];
  return 0xFF;
}

bool IsTooltipTalicSlotWidget(const void *widget) {
  if (!g_InTooltipScope || !g_ActiveTooltipMgr || !widget)
    return false;
  int idx = g_ActiveRenderIndex;
  if (idx < 0 || idx >= 3)
    return false;
  uintptr_t base = reinterpret_cast<uintptr_t>(g_ActiveTooltipMgr) +
                   static_cast<size_t>(idx) * 88880u + 69680u;
  uintptr_t addr = reinterpret_cast<uintptr_t>(widget);
  return addr >= base && addr < base + 7u * 1092u &&
         ((addr - base) % 1092u) == 0u;
}

// --- [ Shared State for BorderGradeIcon ] ---
// When GetGradeColor is called during SlotDraw, capture the grade
// so BorderGradeIcon can use it for the current slot.
unsigned char g_SlotDrawGrade = 255;
bool g_SlotDrawGradeCaptured = false;

// --- [ Hook Implementations ] ---

int __cdecl hkGetGradeColor(unsigned char grade) {
  if (!g_bEnableBorderGradeTooltip)
    return oGetGradeColor(grade);
  int color = (int)Mods::GradeVisuals::Get().GetGradeColor(grade);

  // Capture grade during SlotDraw for BorderGradeIcon feature
  if (Hooks::UI::SlotDraw::IsInSlotDraw()) {
    g_SlotDrawGrade = grade;
    g_SlotDrawGradeCaptured = true;
  }

  // Capture for the tooltip, keyed by the engine's own per-window index
  // (byte_27C0CFC). The engine computes this exact color here and stores it in
  // its per-window array to color the item NAME (always correct). Mirroring
  // that — same window index, same moment — guarantees our border matches the
  // name, even on fast hover. Only capture while the preparer is building a
  // window.
  if (g_InTooltipPreparer && grade < 255) {
    unsigned char w = *pEngineTipWindowIdx;
    if (w < 3) {
      if (grade >= 1 && grade <= 10) {
        g_TooltipSlotColors[w] = (unsigned int)color;
        g_TooltipSlotGrades[w] = grade;
      } else {
        // Harga Mati: Grade 0 (Biru Lavender 0xFFC8D9FF)
        g_TooltipSlotColors[w] = (unsigned int)Mods::GradeVisuals::Get().GetGradeColor(0);
        g_TooltipSlotGrades[w] = 0;
      }
    }
  }
  return color;
}

void __cdecl hkTooltipContentDispatch(void *a1, char a2, char a3) {
  if (!g_bEnableBorderGradeTooltip) {
    oTooltipContentDispatch(a1, a2, a3);
    return;
  }
  // Initialize ALL tooltip windows (0: Hover, 1: Comparison/Equipped, 2: Extra) to Grade 0
  // Sesuai aturan HARGA MATI: item grade 0, non-grade (potion/ore/peluru), non-item (skill/force/buff)
  // semuanya default menggunakan border Grade 0 (Biru Lavender 0xFFC8D9FF).
  unsigned int grade0Color = (unsigned int)Mods::GradeVisuals::Get().GetGradeColor(0);
  for (int i = 0; i < 3; ++i) {
    g_TooltipSlotColors[i] = grade0Color;
    g_TooltipSlotGrades[i] = 0;
  }

  // This single call (re)builds the tooltip content for every window this hover
  // shows — the main window and, when a3==1, the comparison window — routing to
  // per-type builders that each select their engine window index (sub_625100)
  // and compute that window's grade color via GetGradeColor. Opening this scope
  // here lets hkGetGradeColor capture each window's grade keyed by the engine's
  // own window index, so 1-window and 2-window (comparison) tooltips both work,
  // for every item type — no per-builder hooking needed.
  g_InTooltipPreparer = true;
  oTooltipContentDispatch(a1, a2, a3);
  g_InTooltipPreparer = false;
}

bool __fastcall hkTooltipIsActive(void *pThis, void *edx, unsigned char index) {
  if (!g_bEnableBorderGradeTooltip)
    return oTooltipIsActive(pThis, edx, index);
  bool active = oTooltipIsActive(pThis, edx, index);
  // [Aether] Bugfix Tooltip Preview Race:
  // sub_60C7B0 is also called from non-render UI paths; only track active window
  // while executing inside hkTooltipRender scope.
  if (g_InTooltipScope) {
    if (active && index < 3)
      g_ActiveRenderIndex = (int)index;
    else if (!active && index == g_ActiveRenderIndex)
      g_ActiveRenderIndex = -1;
  }
  return active;
}

int __fastcall hkTooltipRender(void *pThis, void *edx) {
  if (!g_bEnableBorderGradeTooltip)
    return oTooltipRender(pThis, edx);
  // [Aether] Bugfix Tooltip Preview Race:
  // Initialize render index cleanly at scope entry and clear on exit.
  g_ActiveRenderIndex = 0;
  g_ActiveTooltipMgr = pThis;
  g_InTooltipScope = true;
  int result = oTooltipRender(pThis, edx);
  g_InTooltipScope = false;
  g_ActiveTooltipMgr = nullptr;
  g_ActiveRenderIndex = -1;
  // Tooltip render done: window grades finalized. Paint the recorded
  // preview-icon borders, keyed to the same render index as the (correct) name
  // color.
  Features::BorderGradeIcon::FlushTooltipBorders(true);
  return result;
}

// [Aether] Bugfix Tooltip Preview Race:
// Real tooltip hide/clear hook (sub_60C700 = CGUITooltip::ClearAll) resets all windows.
void *__fastcall hkTooltipClearAll(void *pThis, void *edx) {
  if (g_bEnableBorderGradeTooltip) {
    unsigned int grade0Color =
        (unsigned int)Mods::GradeVisuals::Get().GetGradeColor(0);
    for (int i = 0; i < 3; ++i) {
      g_TooltipSlotColors[i] = grade0Color;
      g_TooltipSlotGrades[i] = 0;
    }
    g_ActiveRenderIndex = -1;
  }
  return oTooltipClearAll(pThis, edx);
}

// [Aether] Bugfix Tooltip Preview Race:
// Per-window tooltip buffer init (sub_625100) runs at top of every tooltip builder
// (including sub_62D530 plain-text tooltips), ensuring windowIdx starts at Grade 0
// without letting sub_60C3B0(NULL) wipe Rings/Amulets/Capes/Grade 1..10 items.
void *__cdecl hkTooltipInitBuffer(char windowIdx) {
  if (g_bEnableBorderGradeTooltip && windowIdx >= 0 && windowIdx < 3) {
    unsigned int grade0Color =
        (unsigned int)Mods::GradeVisuals::Get().GetGradeColor(0);
    g_TooltipSlotColors[(int)windowIdx] = grade0Color;
    g_TooltipSlotGrades[(int)windowIdx] = 0;
  }
  return oTooltipInitBuffer(windowIdx);
}

void *__fastcall hkEquippedLabelProc(void *pThis, void *edx) {
  if (!g_bEnableBorderGradeTooltip)
    return oEquippedLabelProc(pThis, edx);
  g_IsDrawingEquippedLabel = true;
  void *result = oEquippedLabelProc(pThis, edx);
  g_IsDrawingEquippedLabel = false;
  return result;
}

void __cdecl hkTextOut(int x, int y, const char *text, int color, int size,
                       float alpha) {
  if (!g_bEnableBorderGradeTooltip) {
    oTextOut(x, y, text, color, size, alpha);
    return;
  }
  if (g_IsDrawingEquippedLabel)
    y -= 12;
  oTextOut(x, y, text, color, size, alpha);
}

int __cdecl hkDrawRect(int x1, int y1, int x2, int y2, int color) {
  if (!g_bEnableBorderGradeTooltip)
    return oDrawRect(x1, y1, x2, y2, color);
  if (g_InTooltipScope && g_ActiveRenderIndex != -1) {
    unsigned int activeColor = g_TooltipSlotColors[g_ActiveRenderIndex];
    if (activeColor != 0) {
      if (color == -595954259 || (color & 0x00FFFFFF) == 0x007A75AD) {
        return oDrawRect(x1, y1, x2, y2, activeColor);
      }
    }
  }

  if (g_IsDrawingEquippedLabel) {
    y1 -= 12;
    y2 -= 12;
    unsigned int gradeColor = g_TooltipSlotColors[1];
    if (gradeColor != 0)
      return oDrawRect(x1, y1, x2, y2, gradeColor);
  }

  return oDrawRect(x1, y1, x2, y2, color);
}
void Init() {
  unsigned int grade0Color = (unsigned int)Mods::GradeVisuals::Get().GetGradeColor(0);
  for (int i = 0; i < 3; ++i) {
    g_TooltipSlotColors[i] = grade0Color;
    g_TooltipSlotGrades[i] = 0;
  }

  MH_CreateHook((LPVOID)RVA_GET_GRADE_COLOR, &hkGetGradeColor,
                (LPVOID *)&oGetGradeColor);
  MH_CreateHook((LPVOID)RVA_TOOLTIP_CONTENT_DISPATCH, &hkTooltipContentDispatch,
                (LPVOID *)&oTooltipContentDispatch);
  // [Aether] Bugfix Tooltip Preview Race:
  // Hook ClearAll (0x0060C700) + InitBuffer (0x00625100) instead of SetTalicSockets (0x0060C3B0).
  MH_CreateHook((LPVOID)RVA_TOOLTIP_CLEAR_ALL, &hkTooltipClearAll,
                (LPVOID *)&oTooltipClearAll);
  MH_CreateHook((LPVOID)RVA_TOOLTIP_INIT_BUFFER, &hkTooltipInitBuffer,
                (LPVOID *)&oTooltipInitBuffer);
  MH_CreateHook((LPVOID)RVA_TOOLTIP_IS_ACTIVE, &hkTooltipIsActive,
                (LPVOID *)&oTooltipIsActive);
  MH_CreateHook((LPVOID)RVA_TOOLTIP_RENDER_LOOP, &hkTooltipRender,
                (LPVOID *)&oTooltipRender);
  if (!Hooks::NativeRect::shared.Ready()) {
    const uintptr_t target = static_cast<uintptr_t>(RVA_DRAW_RECT);
    const bool verified = Hooks::NativeRect::shared.PrepareBeforeHook(target);
    const auto status = MH_CreateHook((LPVOID)target, &hkDrawRect, (LPVOID *)&oDrawRect);
    const bool published = Hooks::NativeRect::shared.PublishAfterCreate(
        target, oDrawRect, status == MH_OK);
    (void)verified; (void)published;
    // Core::Log("[NativeRect] owner=BorderGradeTooltip verified-before-hook=%d create-status=%d original-ready=%d\n",
    //           verified ? 1 : 0, static_cast<int>(status), published ? 1 : 0);
  }
  MH_CreateHook((LPVOID)RVA_EQUIPPED_LABEL_PROC, &hkEquippedLabelProc,
                (LPVOID *)&oEquippedLabelProc);
  MH_CreateHook((LPVOID)RVA_TEXT_OUT_PROC, &hkTextOut, (LPVOID *)&oTextOut);

  MH_EnableHook(MH_ALL_HOOKS);
}

} // namespace BorderGradeTooltip
} // namespace Mods
