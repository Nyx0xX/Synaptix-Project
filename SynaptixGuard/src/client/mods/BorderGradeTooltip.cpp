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
bool g_HasTooltipFrameBounds = false;
int g_TooltipFrameX1 = 0;
int g_TooltipFrameY1 = 0;
int g_TooltipFrameX2 = 0;
int g_TooltipFrameY2 = 0;
bool g_HasEquippedBadgeBounds = false;
int g_EquippedBadgeX1 = 0;
int g_EquippedBadgeY1 = 0;
int g_EquippedBadgeX2 = 0;
int g_EquippedBadgeY2 = 0;
ULONGLONG g_TooltipRenderNowMs = 0;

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
  if (idx >= 0 && idx < 3 &&
      g_TooltipSlotGrades[idx] <= Mods::GradeVisuals::kMaxDisplayGrade)
    return g_TooltipSlotGrades[idx];
  return 0xFF;
}

unsigned char GetTooltipGradeForIndex(int idx) {
  if (idx >= 0 && idx < 3 &&
      g_TooltipSlotGrades[idx] <= Mods::GradeVisuals::kMaxDisplayGrade)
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

// --- [ Observer & Hook Implementations ] ---

void OnGetGradeColor(unsigned char grade, D3DCOLOR color) {
  // Always capture grade during SlotDraw for BorderGradeIcon even when
  // BorderGradeTooltip itself is disabled.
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
  if (g_bEnableBorderGradeTooltip && g_InTooltipPreparer && grade < 255) {
    unsigned char w = *pEngineTipWindowIdx;
    if (w < 3) {
      if (Mods::GradeVisuals::IsValidDisplayGrade(grade)) {
        g_TooltipSlotColors[w] = static_cast<unsigned int>(color);
        g_TooltipSlotGrades[w] = grade;
      } else {
        // Default to Grade 0 (Blue-Lavender 0xFFC8D9FF)
        g_TooltipSlotColors[w] =
            static_cast<unsigned int>(Mods::GradeVisuals::GetGradeColor(0));
        g_TooltipSlotGrades[w] = 0;
      }
    }
  }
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
    if (active && index < 3) {
      if (g_ActiveRenderIndex != static_cast<int>(index)) {
        // Flush previous tooltip window's icon borders strictly below the next tooltip window.
        Mods::GradeVisuals::Get().FlushBorders();
        g_HasTooltipFrameBounds = false;
        g_HasEquippedBadgeBounds = false;
      }
      g_ActiveRenderIndex = static_cast<int>(index);
    } else if (!active && index == g_ActiveRenderIndex) {
      g_ActiveRenderIndex = -1;
      g_HasTooltipFrameBounds = false;
      g_HasEquippedBadgeBounds = false;
    }
  }
  return active;
}

int __fastcall hkTooltipRender(void *pThis, void *edx) {
  // Flush dragged cursor item and any prior UI strictly below Tooltip 0.
  Mods::GradeVisuals::Get().FlushBorders();
  if (!g_bEnableBorderGradeTooltip) {
    int result = oTooltipRender(pThis, edx);
    Features::BorderGradeIcon::FlushTooltipBorders(true);
    return result;
  }
  // [Aether] Bugfix Tooltip Preview Race:
  // Initialize render index cleanly at scope entry and clear on exit.
  g_ActiveRenderIndex = 0;
  g_ActiveTooltipMgr = pThis;
  g_HasTooltipFrameBounds = false;
  g_HasEquippedBadgeBounds = false;
  g_TooltipRenderNowMs = GetTickCount64();
  g_InTooltipScope = true;
  int result = oTooltipRender(pThis, edx);
  g_InTooltipScope = false;
  g_HasTooltipFrameBounds = false;
  g_HasEquippedBadgeBounds = false;
  g_TooltipRenderNowMs = 0;
  g_ActiveTooltipMgr = nullptr;
  g_ActiveRenderIndex = -1;
  // Tooltip render done: flush the final tooltip's borders strictly below the mouse cursor.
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
  const bool prevHasBounds = g_HasTooltipFrameBounds;
  g_HasTooltipFrameBounds = false;
  g_IsDrawingEquippedLabel = true;
  void *result = oEquippedLabelProc(pThis, edx);
  g_IsDrawingEquippedLabel = false;
  g_HasTooltipFrameBounds = prevHasBounds;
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

static float InferBorderEdgePhaseForBounds(int x1, int y1, int x2, int y2,
                                           bool hasBounds, int bx1, int by1,
                                           int bx2, int by2) {
  const int w = x2 - x1;
  const int h = y2 - y1;
  if (hasBounds) {
    const int midX = (bx1 + bx2) / 2;
    const int midY = (by1 + by2) / 2;
    if (h <= 2 && w > 2) {
      return (y1 <= midY) ? 0.0f : Mods::GradeVisuals::kPi;
    }
    if (w <= 2 && h > 2) {
      return (x1 <= midX) ? Mods::GradeVisuals::kThreeHalfPi
                          : Mods::GradeVisuals::kHalfPi;
    }
  }
  return 0.0f;
}

static float InferBorderEdgePhase(int x1, int y1, int x2, int y2) {
  return InferBorderEdgePhaseForBounds(x1, y1, x2, y2, g_HasTooltipFrameBounds,
                                       g_TooltipFrameX1, g_TooltipFrameY1,
                                       g_TooltipFrameX2, g_TooltipFrameY2);
}

int __cdecl hkDrawRect(int x1, int y1, int x2, int y2, int color) {
  if (!g_bEnableBorderGradeTooltip)
    return oDrawRect(x1, y1, x2, y2, color);
  if (g_InTooltipScope && g_ActiveRenderIndex >= 0 && g_ActiveRenderIndex < 3) {
    const bool isTooltipBorder =
        (color == -595954259 || (color & 0x00FFFFFF) == 0x007A75AD);
    const bool isEquippedBadgeBorder =
        (color == -5846288 || (color & 0x00FFFFFF) == 0x00A6CAD0);
    if (!isTooltipBorder && !isEquippedBadgeBorder) {
      const int rectW = x2 - x1;
      const int rectH = y2 - y1;
      // Capture main tooltip frame bounds ONLY ONCE per window so the small inline
      // "Equipped" badge background never overwrites the main tooltip's shimmer bounds.
      if (!g_HasTooltipFrameBounds && rectW > 40 && rectH > 28) {
        g_TooltipFrameX1 = x1;
        g_TooltipFrameY1 = y1;
        g_TooltipFrameX2 = x2;
        g_TooltipFrameY2 = y2;
        g_HasTooltipFrameBounds = true;
      } else if (g_ActiveRenderIndex >= 1 && rectH >= 14 && rectH <= 24 &&
                 rectW > 20) {
        g_EquippedBadgeX1 = x1;
        g_EquippedBadgeY1 = y1;
        g_EquippedBadgeX2 = x2;
        g_EquippedBadgeY2 = y2;
        g_HasEquippedBadgeBounds = true;
      }
    }
    unsigned int activeColor = g_TooltipSlotColors[g_ActiveRenderIndex];
    if (activeColor != 0 && isTooltipBorder) {
      const unsigned char activeGrade =
          g_TooltipSlotGrades[g_ActiveRenderIndex];
      if (Mods::GradeVisuals::HasShimmerBorder(activeGrade)) {
        const ULONGLONG nowMs =
            g_TooltipRenderNowMs ? g_TooltipRenderNowMs : GetTickCount64();
        const float edgePhase = InferBorderEdgePhase(x1, y1, x2, y2);
        activeColor = static_cast<unsigned int>(
            Mods::GradeVisuals::EvaluateShimmerColor(activeGrade, nowMs,
                                                     edgePhase));
        const int res = oDrawRect(x1, y1, x2, y2, static_cast<int>(activeColor));
        // Forged 2px inner aura line on outer tooltip border edges (Grades 10 & 11)
        if (g_HasTooltipFrameBounds) {
          const int w = x2 - x1;
          const int h = y2 - y1;
          const int midX = (g_TooltipFrameX1 + g_TooltipFrameX2) / 2;
          const int midY = (g_TooltipFrameY1 + g_TooltipFrameY2) / 2;
          const unsigned int innerColor = static_cast<unsigned int>(
              Mods::GradeVisuals::WithAlpha(
                  Mods::GradeVisuals::EvaluateShimmerColor(
                      activeGrade, nowMs,
                      edgePhase + Mods::GradeVisuals::kQuarterPi),
                  170));
          if (h <= 2 && w > 12) {
            const int dy = (y1 <= midY) ? 1 : -1;
            oDrawRect(x1 + 1, y1 + dy, x2 - 1, y2 + dy,
                      static_cast<int>(innerColor));
          } else if (w <= 2 && h > 12) {
            const int dx = (x1 <= midX) ? 1 : -1;
            oDrawRect(x1 + dx, y1 + 1, x2 + dx, y2 - 1,
                      static_cast<int>(innerColor));
          }
        }
        return res;
      }
      return oDrawRect(x1, y1, x2, y2, static_cast<int>(activeColor));
    }
    if (activeColor != 0 && isEquippedBadgeBorder && g_ActiveRenderIndex >= 1) {
      const unsigned char activeGrade =
          g_TooltipSlotGrades[g_ActiveRenderIndex];
      if (Mods::GradeVisuals::HasShimmerBorder(activeGrade)) {
        const ULONGLONG nowMs =
            g_TooltipRenderNowMs ? g_TooltipRenderNowMs : GetTickCount64();
        const float edgePhase = InferBorderEdgePhaseForBounds(
            x1, y1, x2, y2, g_HasEquippedBadgeBounds, g_EquippedBadgeX1,
            g_EquippedBadgeY1, g_EquippedBadgeX2, g_EquippedBadgeY2);
        activeColor = static_cast<unsigned int>(
            Mods::GradeVisuals::EvaluateShimmerColor(activeGrade, nowMs,
                                                     edgePhase));
      }
      // 1px crisp border on the compact 20px "Equipped" badge.
      return oDrawRect(x1, y1, x2, y2, static_cast<int>(activeColor));
    }
  }

  if (g_IsDrawingEquippedLabel) {
    y1 -= 12;
    y2 -= 12;
    unsigned int gradeColor = g_TooltipSlotColors[1];
    if (gradeColor != 0) {
      const unsigned char equippedGrade = g_TooltipSlotGrades[1];
      if (Mods::GradeVisuals::HasShimmerBorder(equippedGrade)) {
        const ULONGLONG nowMs = GetTickCount64();
        const float edgePhase = InferBorderEdgePhase(x1, y1, x2, y2);
        gradeColor = static_cast<unsigned int>(
            Mods::GradeVisuals::EvaluateShimmerColor(equippedGrade, nowMs,
                                                     edgePhase));
      }
      return oDrawRect(x1, y1, x2, y2, static_cast<int>(gradeColor));
    }
  }

  return oDrawRect(x1, y1, x2, y2, color);
}
void Init() {
  unsigned int grade0Color =
      static_cast<unsigned int>(Mods::GradeVisuals::GetGradeColor(0));
  for (int i = 0; i < 3; ++i) {
    g_TooltipSlotColors[i] = grade0Color;
    g_TooltipSlotGrades[i] = 0;
  }

  // Subscribe to GradeVisuals' native GetGradeColor (0x005F6680) hook
  Mods::GradeVisuals::Get().SetGetGradeColorObserver(&OnGetGradeColor);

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
