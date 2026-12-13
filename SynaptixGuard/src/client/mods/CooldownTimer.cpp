#include "mods/CooldownTimer.h"
#include "core/SafeRead.h"
#include "core/Logger.h"
#include "hooks/D3D.h"
#include "hooks/UI.h"
#include "imgui.h"
#include <cstdio>
#include <d3d9.h>
#include <unordered_map>

namespace Mods {
namespace CooldownTimer {

// ── Slot data ──
struct SlotStatus {
  float fRemaining;
  bool bActive;
  DWORD dwLastUpdate;
  float x, y, w, h;
};

static std::unordered_map<void *, SlotStatus> g_StatusMap;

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
    if (sx > 3840 || sy > 2160)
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

  // Clear cooldown data saat pindah map
  Hooks::UI::MapChange::Subscribe([](int /*enterMap*/, int /*exitMap*/) {
    g_StatusMap.clear();
    g_bMapLoading = true;
  });
}

// ─────────────────────────────────────────────────────────────────────────────
// RENDERER — ImGui (safe, proven working)
// ─────────────────────────────────────────────────────────────────────────────
void OnEndScene() {
  if (!g_bEnableCooldownTimer)
    return;
  auto *drawList = ImGui::GetBackgroundDrawList();
  if (!drawList)
    return;

  DWORD now = GetTickCount();

  // g_bMapLoading diset oleh MapChange hook (sub_4FA1A0)
  // Auto-reset setelah 3 detik supaya Ping/FPS muncul kembali
  static DWORD s_MapLoadTime = 0;
  if (g_bMapLoading) {
    if (s_MapLoadTime == 0)
      s_MapLoadTime = now;
    if (now - s_MapLoadTime > 7000) {
      g_bMapLoading = false;
      s_MapLoadTime = 0;
    }
  } else {
    s_MapLoadTime = 0;
  }

  // Clear semua data saat tidak in-game atau sedang loading
  int *pState = (int *)0x00FEF950;
  int curState = (pState && !SafeRead::IsBad(pState, 4)) ? *pState : 0;
  if (curState != 20 || g_bMapLoading) {
    if (!g_StatusMap.empty())
      g_StatusMap.clear();
    return;
  }

  for (auto it = g_StatusMap.begin(); it != g_StatusMap.end();) {
    SlotStatus &st = it->second;

    // Cleanup stale
    if (now - st.dwLastUpdate > 2000) {
      it = g_StatusMap.erase(it);
      continue;
    }

    float v = st.fRemaining;
    if (st.bActive && v > 0.05f) {

      // Format
      char buf[16];
      if (v > 60.0f) {
        sprintf_s(buf, "%dm", (int)(v / 60.0f) + 1); // "10m", "2m", "1m"
      } else if (v > 5.0f) {
        sprintf_s(buf, "%d", (int)v + 1); // "59", "18"
      } else {
        sprintf_s(buf, "%.1f", v); // "4.2", "0.8"
      }

      // Color: white > 10s | yellow 3-10s | red < 3s
      ImU32 color;
      if (v > 10.0f)
        color = IM_COL32(255, 255, 255, 255);
      else if (v > 3.0f)
        color = IM_COL32(255, 220, 50, 255);
      else
        color = IM_COL32(255, 70, 70, 255);

      // Font scale x1.1
      ImFont *font = ImGui::GetFont();
      float baseSize = ImGui::GetFontSize();
      float scale = 1.1f;
      float fontSize = baseSize * scale;

      ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, buf);
      float tx = st.x + (st.w - tsz.x) * 0.5f;
      float ty = st.y + (st.h - tsz.y) * 0.5f;

      // Fake bold outline
      drawList->AddText(font, fontSize, ImVec2(tx + 1, ty),
                        IM_COL32(0, 0, 0, 200), buf);
      drawList->AddText(font, fontSize, ImVec2(tx - 1, ty),
                        IM_COL32(0, 0, 0, 200), buf);
      drawList->AddText(font, fontSize, ImVec2(tx, ty + 1),
                        IM_COL32(0, 0, 0, 200), buf);
      drawList->AddText(font, fontSize, ImVec2(tx, ty - 1),
                        IM_COL32(0, 0, 0, 200), buf);
      drawList->AddText(font, fontSize, ImVec2(tx, ty), color, buf);
    }
    ++it;
  }
}

void OnDeviceLost() {}
void OnDeviceReset() {}

} // namespace CooldownTimer
} // namespace Mods
