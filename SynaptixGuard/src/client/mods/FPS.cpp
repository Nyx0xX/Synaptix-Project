#include "mods/FPS.h"
#include "mods/Ping.h"
#include "core/Logger.h"
#include "imgui.h"
#include <cstdio>
#include <windows.h>
#include <winsock2.h>

namespace Mods {
namespace FPS {

static float s_displayedFPS = 0.0f;
static DWORD s_lastFPSUpdate = 0;

float GetCurrentFPS() {
  DWORD curTime = GetTickCount();
  if (curTime - s_lastFPSUpdate > 500 || s_lastFPSUpdate == 0) {
    s_displayedFPS = ImGui::GetIO().Framerate;
    s_lastFPSUpdate = curTime;
  }
  return s_displayedFPS;
}

void Render() {
  // If Ping mod is active, it already rendered the unified badge
  if (Mods::Ping::IsBadgeRendered())
    return;

  // Fallback: Standalone FPS badge (if Ping mod is disabled)
  int *pState = (int *)0x00FEF950;
  if (!pState || *pState != 20 || g_bMapLoading)
    return;

  float fps = GetCurrentFPS();

  // Status Color for FPS (Mint Green, Yellow, Red)
  ImU32 colFPS = IM_COL32(74, 222, 128, 255); // Mint Green
  if (fps < 60.0f) colFPS = IM_COL32(250, 204, 21, 255); // Yellow
  if (fps < 30.0f) colFPS = IM_COL32(248, 113, 113, 255); // Red

  char buf[32];
  sprintf(buf, "%d FPS", (int)fps);

  ImGuiIO &io = ImGui::GetIO();
  ImFont *font = ImGui::GetFont();
  float fontSize = ImGui::GetFontSize() * 0.9f;

  ImVec2 txtSz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, buf);

  float padX = 8.0f;
  float padY = 3.5f;
  float badgeW = txtSz.x + (padX * 2.0f);
  float badgeH = txtSz.y + (padY * 2.0f);

  float posX = g_layoutMarginX;
  float posY = io.DisplaySize.y - badgeH - g_layoutMarginY;

  ImGui::SetNextWindowPos(ImVec2(posX, posY));
  ImGui::SetNextWindowBgAlpha(0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

  if (ImGui::Begin("FPSOverlay", NULL,
                   ImGuiWindowFlags_NoDecoration |
                   ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImDrawList *drawList = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 pMin = p;
    ImVec2 pMax = ImVec2(p.x + badgeW, p.y + badgeH);

    // Dark Charcoal Pill Background (40-50% opacity)
    drawList->AddRectFilled(pMin, pMax, IM_COL32(18, 20, 24, 140), 4.0f);

    // Crisp 1px Subtle Border
    drawList->AddRect(pMin, pMax, IM_COL32(255, 255, 255, 25), 4.0f, 0, 1.0f);

    // FPS Text (Colored)
    drawList->AddText(font, fontSize, ImVec2(p.x + padX, p.y + padY), colFPS, buf);

    ImGui::Dummy(ImVec2(badgeW, badgeH));
    ImGui::End();
  }
  ImGui::PopStyleVar(2);
}

} // namespace FPS
} // namespace Mods
