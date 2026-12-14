#include "mods/Ping.h"
#include "mods/FPS.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "core/SafeRead.h"
#include "hooks/Winsock.h"
#include "imgui.h"
#include <windows.h>
#include <winsock2.h>
#include <cstdio>

namespace Mods {
namespace Ping {

int g_CurrentPing = 0;
DWORD g_LastSendTime = 0;
bool g_WaitPong = false;
static bool s_bBadgeRendered = false;
static IClientMod *s_pFPSMod = nullptr;

bool IsBadgeRendered() {
  return s_bBadgeRendered;
}

// Config: Update rate
const DWORD PING_INTERVAL = 2000; // 2 Seconds

void SendPingRequest() {
  const SOCKET sock = g_GameSocket.load(std::memory_order_acquire);
  if (sock != INVALID_SOCKET && sock != 0 && sock != static_cast<SOCKET>(-1)) {
    // [Len:2][Op:2][Time:4] = 8 Bytes
    char pkt[8];
    *(unsigned short *)pkt = 8;
    *(unsigned short *)(pkt + 2) = 0xFFF8;

    DWORD now = ::GetTickCount();
    *(DWORD *)(pkt + 4) = now;

    if (Hooks::Winsock::EnqueueGameSend(pkt, sizeof(pkt))) {
      g_WaitPong = true;
    }
  }
}

void OnPong(DWORD echoedTime) {
  DWORD now = GetTickCount();
  DWORD rtt = now - echoedTime;

  // Smooth check
  if (rtt > 10000)
    rtt = 0; // Sanity check

  g_CurrentPing = (int)rtt;
  g_WaitPong = false;
}

void Init() {
  g_CurrentPing = 0;
  g_LastSendTime = GetTickCount();
  s_bBadgeRendered = false;
  s_pFPSMod = ModRegistry::Get().FindByName("FPS");
}

void Update() {
  // Only run if socket valid
  if (g_GameSocket.load(std::memory_order_acquire) == INVALID_SOCKET) {
    g_CurrentPing = 0;
    return;
  }

  DWORD now = GetTickCount();
  if (now - g_LastSendTime > PING_INTERVAL) {
    SendPingRequest();
    g_LastSendTime = now;
  }
}

void Render() {
  s_bBadgeRendered = false;

  // Only verify Game State 20 (In-Game), hide during map loading
  int *pState = (int *)0x00FEF950;
  if (!pState || SafeRead::IsBad(pState, sizeof(int)) || *pState != 20 || g_bMapLoading)
    return;

  // Check if FPS mod is active (cached pointer — avoid per-frame ModRegistry linear scan)
  if (!s_pFPSMod) {
    s_pFPSMod = ModRegistry::Get().FindByName("FPS");
  }
  bool bIncludeFPS = (s_pFPSMod && s_pFPSMod->IsEnabled());

  // Ping Text & Status Color (No dot, text color only)
  char bufPing[32];
  if (g_CurrentPing > 0) {
    sprintf(bufPing, "%d ms", g_CurrentPing);
  } else {
    sprintf(bufPing, "-- ms");
  }

  ImU32 colPing = IM_COL32(74, 222, 128, 255); // Mint Green
  if (g_CurrentPing > 60)  colPing = IM_COL32(250, 204, 21, 255);  // Yellow
  if (g_CurrentPing > 120) colPing = IM_COL32(251, 146, 60, 255);  // Orange
  if (g_CurrentPing > 200) colPing = IM_COL32(248, 113, 113, 255); // Red

  // FPS Text & Status Color (if active)
  char bufFPS[32] = "";
  ImU32 colFPS = IM_COL32(74, 222, 128, 255); // Mint Green
  if (bIncludeFPS) {
    float fps = Mods::FPS::GetCurrentFPS();
    sprintf(bufFPS, "%d FPS", (int)fps);
    if (fps < 60.0f) colFPS = IM_COL32(250, 204, 21, 255); // Yellow
    if (fps < 30.0f) colFPS = IM_COL32(248, 113, 113, 255); // Red
  }

  ImGuiIO &io = ImGui::GetIO();
  ImFont *font = ImGui::GetFont();
  float fontSize = ImGui::GetFontSize() * 0.9f;

  ImVec2 szPing = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, bufPing);
  ImVec2 szFPS = bIncludeFPS ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, bufFPS) : ImVec2(0, 0);

  float padX = 8.0f;
  float padY = 3.5f;
  float dividerGap = 7.0f;
  float dividerWidth = 1.0f;

  float badgeW = (padX * 2.0f) + szPing.x;
  if (bIncludeFPS) {
    badgeW += (dividerGap * 2.0f) + dividerWidth + szFPS.x;
  }
  float maxTxtH = (szPing.y > szFPS.y) ? szPing.y : szFPS.y;
  float badgeH = maxTxtH + (padY * 2.0f);

  float posX = g_layoutMarginX;
  float posY = io.DisplaySize.y - badgeH - g_layoutMarginY;

  // Expose layout vars for backward compatibility
  g_pingPosX = posX;
  g_pingPosY = posY;
  g_pingWidth = badgeW;
  g_pingHeight = badgeH;

  ImGui::SetNextWindowPos(ImVec2(posX, posY));
  ImGui::SetNextWindowBgAlpha(0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

  if (ImGui::Begin("PingOverlay", NULL,
                   ImGuiWindowFlags_NoDecoration |
                   ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImDrawList *drawList = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 pMin = p;
    ImVec2 pMax = ImVec2(p.x + badgeW, p.y + badgeH);

    // 1. Dark Charcoal Pill Background (40-50% opacity)
    drawList->AddRectFilled(pMin, pMax, IM_COL32(18, 20, 24, 140), 4.0f);

    // 2. Crisp 1px Subtle Border
    drawList->AddRect(pMin, pMax, IM_COL32(255, 255, 255, 25), 4.0f, 0, 1.0f);

    // 3. Ping Text (Colored)
    float curX = p.x + padX;
    float textY = p.y + padY;
    drawList->AddText(font, fontSize, ImVec2(curX, textY), colPing, bufPing);
    curX += szPing.x;

    // 4. Divider | and FPS Text (if active)
    if (bIncludeFPS) {
      curX += dividerGap;
      float divY1 = p.y + padY + 1.0f;
      float divY2 = p.y + badgeH - padY - 1.0f;
      drawList->AddLine(ImVec2(curX, divY1), ImVec2(curX, divY2), IM_COL32(255, 255, 255, 40), 1.0f);
      curX += dividerWidth + dividerGap;

      drawList->AddText(font, fontSize, ImVec2(curX, textY), colFPS, bufFPS);
      s_bBadgeRendered = true;
    }

    ImGui::Dummy(ImVec2(badgeW, badgeH));
    ImGui::End();
  }
  ImGui::PopStyleVar(2);
}

} // namespace Ping
} // namespace Mods
