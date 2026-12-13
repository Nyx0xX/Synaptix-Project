#include "mods/CooldownTimer.h"
#include "core/SafeRead.h"
#include "core/Logger.h"
#include "hooks/D3D.h"
#include "hooks/UI.h"
#include <algorithm>
#include <cstdio>

namespace Mods {
namespace CooldownTimer {

// ─────────────────────────────────────────────────────────────────────────────
// INIT — Subscribe ke UIHooks::SlotDraw
// ─────────────────────────────────────────────────────────────────────────────
void Init() {
  Hooks::UI::SlotDraw::Subscribe([](void *pThis, int /*a2*/) {
    if (!g_bEnableCooldownTimer)
      return;
    if (!pThis)
      return;

    // CGUITimer at +200: [22]=total_ms [23]=start_ts [24]=elapsed_saved
    // [25]=active
    int *timer = (int *)((char *)pThis + 200);
    if (timer[25] == 0)
      return;

    DWORD total_ms = (DWORD)timer[22];
    DWORD start_ts = (DWORD)timer[23];
    DWORD elapsed_sav = (DWORD)timer[24];
    DWORD now = GetTickCount();
    DWORD elapsed = elapsed_sav + (now - start_ts);
    float remaining =
        (total_ms > elapsed) ? (total_ms - elapsed) / 1000.0f : 0.0f;
    if (remaining <= 0.05f)
      return;

    int sx = *(int *)((char *)pThis + 4);
    int sy = *(int *)((char *)pThis + 8);
    int sw = *(int *)((char *)pThis + 12);
    int sh = *(int *)((char *)pThis + 16);
    if (sx < 1 || sy < 1 || sw < 1 || sh < 1)
      return;

    const int vpW = Hooks::D3D::GetViewportWidth();
    const int vpH = Hooks::D3D::GetViewportHeight();
    const int maxW = (vpW > 0) ? (std::min)(7680, vpW) : 7680;
    const int maxH = (vpH > 0) ? (std::min)(4320, vpH) : 4320;
    if (sx > maxW || sy > maxH)
      return;

    // Format
    char buf[16];
    if (remaining > 60.0f)
      sprintf_s(buf, "%dm", (int)(remaining / 60.0f) + 1);
    else if (remaining > 5.0f)
      sprintf_s(buf, "%d", (int)remaining + 1);
    else
      sprintf_s(buf, "%.1f", remaining);

    // Color — matched to grade border palette
    // Grade 0  (0xFFC8D9FF) > 10s | Grade 1 (0xFFFFFF80) 3-10s | Grade 10
    // (0xFFFF3B0D) < 3s
    int color;
    if (remaining > 10.0f)
      color = (int)0xFFC8D9FF; // Grade 0 - Blue-Lavender
    else if (remaining > 3.0f)
      color = (int)0xFFFFFF80; // Grade 1 - Bright Yellow
    else
      color = (int)0xFFFF3B0D; // Grade 10 - Red-Orange

    // Render via game's own text engine — ikut z-order engine
    typedef int(__cdecl * tDrawText)(int x, int y, char *text, int color,
                                     int a5, float scale);
    auto DrawText = (tDrawText)0x008AE590;

    // Center text in slot (approximate — game font ~8px wide per char)
    int textW = (int)(strlen(buf) * 8);
    int cx = sx + (sw - textW) / 2;
    int cy = sy + (sh / 2) - 6;

    // Shadow (hitam, offset 1px)
    DrawText(cx + 1, cy + 1, buf, (int)0xFF000000, 0, 1.0f);
    // Main text
    DrawText(cx, cy, buf, color, 0, 1.0f);
  });

  // Reset map-loading flag cleanly on map transition
  Hooks::UI::MapChange::Subscribe([](int /*enterMap*/, int /*exitMap*/) {
    g_bMapLoading = true;
  });
}

void OnEndScene() {
  // g_bMapLoading set by MapChange hook (sub_4FA1A0); auto-reset after 7s safety timeout
  static DWORD s_MapLoadTime = 0;
  if (g_bMapLoading) {
    DWORD now = GetTickCount();
    if (s_MapLoadTime == 0)
      s_MapLoadTime = now;
    if (now - s_MapLoadTime > 7000) {
      g_bMapLoading = false;
      s_MapLoadTime = 0;
    }
  } else {
    s_MapLoadTime = 0;
  }
}

void OnDeviceLost() {}
void OnDeviceReset() {}

} // namespace CooldownTimer
} // namespace Mods
