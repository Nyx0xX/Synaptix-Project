#define _CRT_SECURE_NO_WARNINGS
#include "mods/GameCredits.h"
#include "net/ModSyncClient.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>
#include <winsock2.h>

// Native Function Pointer
typedef void *(__cdecl *t_CreditsLogic)();
t_CreditsLogic oCreditsLogic = nullptr;

namespace Mods {
namespace GameCredits {

// --- STRUCT DATA ---
std::vector<CreditEntry> creditData;
std::mutex creditMutex;
bool isLoaded = false;

static ImVec2 MCalcTextSize(const char *text, ImFont *font, float fontSize) {
  return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
}

static std::string ToUpperAscii(const std::string &s) {
  std::string out = s;
  for (size_t i = 0; i < out.size(); ++i) {
    out[i] = (char)std::toupper((unsigned char)out[i]);
  }
  return out;
}

static bool EqualsIgnoreCase(const std::string &a, const char *b) {
  size_t lenB = std::strlen(b);
  if (a.size() != lenB)
    return false;
  for (size_t i = 0; i < lenB; ++i) {
    if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i]))
      return false;
  }
  return true;
}

// State Animation
float scrollY = 0.0f;
static float scrollVelocity = 0.0f;
static bool isPaused = false;
bool wasOpen = false;
bool showWindow = false; // Local Override Flag
DWORD uiOpenTime = 0;    // Track when UI opened for debounce

bool IsOpen() { return showWindow; }

// Multi-Layer Parallax Particles (Starfield + Ether Frost Motes + Golden Embers)
struct Particle {
  float x, y;
  float speed;
  float driftX;
  float alpha;
  float size;
  float phase;
  int layer; // 0 = deep starfield, 1 = ether frost mote, 2 = reforged golden ember
};
std::vector<Particle> bgParticles;

// Shooting Star / Ether Comet State
struct ShootingStar {
  bool active;
  float x, y;
  float vx, vy;
  float life;
  float maxLife;
  float nextSpawnTimer;
};
static ShootingStar s_comet = {false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.5f};

// --- HOOK FUNCTION ---
void LoadCredits();
void SendRequest();
void SendReloadRequest();

// REPLACEMENT HOOK: We DO NOT call the original function.
// This prevents staff.txt load and legacy UI rendering.
void *__cdecl Detour_Credits() {
  scrollY = -60.0f;
  scrollVelocity = 0.0f;
  isPaused = false;
  showWindow = true;

  int *pState = (int *)0x00FEF950;
  if (pState)
    *pState = 10;

  LoadCredits();
  if (creditData.empty()) {
    SendRequest();
  }

  return nullptr;
}

// Helper: Parse #x tags (e.g. "#3Title")
// Modifies the input string to remove the tag.
float ParseScale(std::string &text) {
  if (text.length() < 2)
    return 0.42f;

  if (text[0] == '#') {
    char code = text[1];
    float scale = 0.42f;

    switch (code) {
    case '3':
      scale = 0.90f; // Grand Title
      break;
    case '2':
      scale = 0.65f; // Section Header
      break;
    case '1':
      scale = 0.45f; // Role / Sub-Header
      break;
    case '0':
      scale = 0.42f; // Lore Epigraph / Body
      break;
    default:
      scale = 0.42f;
      break;
    }

    if (text.length() > 2)
      text = text.substr(2);
    else
      text = "";

    return scale;
  }
  return 0.42f;
}

// --- REQUEST LOGIC ---
void SendRequest() {
  std::lock_guard<std::mutex> lock(creditMutex);
  creditData.clear();

  std::vector<char> response;
  if (::Core::Network::SendCommand(300, 0, &response)) {
    if (response.size() >= 4) {
      int count = *(int *)response.data();
      size_t offset = 4;

      for (int i = 0; i < count && offset < response.size(); i++) {
        if (offset >= response.size())
          break;
        int rLen = (unsigned char)response[offset++];
        if (offset + rLen > response.size())
          break;
        std::string role(response.data() + offset, rLen);
        offset += rLen;

        if (offset >= response.size())
          break;
        int nLen = (unsigned char)response[offset++];
        if (offset + nLen > response.size())
          break;
        std::string name(response.data() + offset, nLen);
        offset += nLen;

        float rScale = ParseScale(role);
        float nScale = ParseScale(name);
        creditData.push_back({role, name, rScale, nScale, 0, 0});
      }

      return;
    }
  }

  creditData.push_back({"Server Error", "Data Empty", 0.9f, 0.42f, 0, 0});
}

void SendReloadRequest() {
  if (g_GameSocket != INVALID_SOCKET && g_GameSocket != 0 &&
      g_GameSocket != -1) {
    char pkt[4];
    *(unsigned short *)pkt = 4;
    *(unsigned short *)(pkt + 2) = 0xFFFA; // 0xFFFA = Reload Trigger
    send(g_GameSocket, pkt, 4, 0);
  }
}

void AddEntry(const char *role, const char *name) {
  std::lock_guard<std::mutex> lock(creditMutex);

  std::string r = role ? role : "";
  std::string n = name ? name : "";

  float rScale = ParseScale(r);
  float nScale = ParseScale(n);

  creditData.push_back({r, n, rScale, nScale, 0, 0});
}

// PACKET PARSER (Called by WinsockHooks)
void ParsePacket(char *buf, int len) {
  if (len < 5)
    return;

  int offset = 4; // Skip Header
  std::lock_guard<std::mutex> lock(creditMutex);

  while (offset < len) {
    if (offset + 1 > len)
      break;
    unsigned char rLen = (unsigned char)buf[offset++];

    if (offset + rLen > len)
      break;
    std::string role(buf + offset, rLen);
    offset += rLen;

    if (offset + 1 > len)
      break;
    unsigned char nLen = (unsigned char)buf[offset++];

    if (offset + nLen > len)
      break;
    std::string name(buf + offset, nLen);
    offset += nLen;

    unsigned int rCol = 0;
    unsigned int nCol = 0;

    if (offset + 8 <= len) {
      rCol = *(unsigned int *)(buf + offset);
      offset += 4;
      nCol = *(unsigned int *)(buf + offset);
      offset += 4;
    }

    float rScale = ParseScale(role);
    float nScale = ParseScale(name);
    creditData.push_back({role, name, rScale, nScale, rCol, nCol});
  }

  showWindow = true;
}

void LoadCredits() {
  if (isLoaded)
    return;

  bgParticles.clear();
  bgParticles.reserve(165);

  for (int i = 0; i < 165; i++) {
    int layer = (i < 70) ? 0 : ((i < 120) ? 1 : 2);
    float speed = (layer == 0) ? (5.0f + (rand() % 10))
                  : (layer == 1) ? (20.0f + (rand() % 24))
                                 : (34.0f + (rand() % 32));
    float driftX = ((rand() % 100) - 50) * 0.18f;
    float size = (layer == 0) ? (0.9f + (rand() % 5) * 0.1f)
                 : (layer == 1) ? (1.4f + (rand() % 10) * 0.08f)
                                : (1.7f + (rand() % 12) * 0.10f);
    float alpha = (layer == 0) ? (0.14f + (rand() % 25) * 0.01f)
                  : (layer == 1) ? (0.24f + (rand() % 35) * 0.01f)
                                 : (0.34f + (rand() % 40) * 0.01f);
    float phase = (float)(rand() % 628) * 0.01f;

    bgParticles.push_back({(float)(rand() % 1920), (float)(rand() % 1080),
                           speed, driftX, alpha, size, phase, layer});
  }

  s_comet.active = false;
  s_comet.nextSpawnTimer = 2.0f;
  isLoaded = true;
}

// Helper: Draw crisp text with soft drop shadow
static void DrawCinematicText(ImDrawList *dl, ImFont *font, float size,
                              ImVec2 pos, ImU32 color, const char *text,
                              float alpha, bool glow = false,
                              ImU32 glowColor = 0) {
  pos.x = std::floor(pos.x);
  pos.y = std::floor(pos.y);

  int shadowA = (int)(195.0f * alpha);
  if (shadowA > 0) {
    dl->AddText(font, size, ImVec2(pos.x + 1.0f, pos.y + 2.0f),
                IM_COL32(0, 0, 0, shadowA), text);
  }

  if (glow && alpha > 0.05f) {
    dl->AddText(font, size, ImVec2(pos.x - 1.0f, pos.y), glowColor, text);
    dl->AddText(font, size, ImVec2(pos.x + 1.0f, pos.y), glowColor, text);
    dl->AddText(font, size, ImVec2(pos.x, pos.y - 1.0f), glowColor, text);
    dl->AddText(font, size, ImVec2(pos.x, pos.y + 1.0f), glowColor, text);
  }

  dl->AddText(font, size, pos, color, text);
}

// Helper: Draw a rotated 45-degree diamond
static void DrawDiamond(ImDrawList *dl, ImVec2 center, float radius,
                        ImU32 col) {
  ImVec2 pts[4] = {ImVec2(center.x, center.y - radius),
                   ImVec2(center.x + radius, center.y),
                   ImVec2(center.x, center.y + radius),
                   ImVec2(center.x - radius, center.y)};
  dl->AddConvexPolyFilled(pts, 4, col);
}

enum class CreditRowKind {
  Spacer,
  OverlineLabel,     // e.g. "DEVELOPED BY", "PRODUCED BY"
  FeaturedSpotlight, // e.g. "CCR INC.", "Youn Seok-Ho" following OverlineLabel
  GrandTitle,        // #3 Major Block Title
  SectionHeader,     // #2 Department / Group Header
  SoloCallout,       // #1 Centered Solo Callout
  LoreEpigraph,      // #0 Poetic Lore / Epigraph Quote
  RoleAndName,       // Two-column: Role (left) | Name (right)
  ContinuationName,  // Right-column continuation under preceding Role
  CenteredName       // Centered solo name (under Special Thanks / Ops Team)
};

struct LayoutRow {
  size_t index;
  CreditRowKind kind;
  float yOffset;
};

// The original design, kept intact: used when Synaptix\credits_legacy.flag exists (no rebuild needed).
static void RenderLegacy() {
  int *pState = (int *)0x00FEF950;
  bool isOpen = showWindow;

  if (isOpen && !wasOpen) {
    scrollY = -60.0f;
    scrollVelocity = 0.0f;
    isPaused = false;
    uiOpenTime = GetTickCount();
  }

  // Safe Fallback Fetch in Lobby (State 9) or InGame (State 6)
  static bool hasFallbackRequest = false;
  if (pState && (*pState == 9 || *pState == 6)) {
    if (!hasFallbackRequest && creditData.empty()) {
      SendRequest();
      hasFallbackRequest = true;
    }
  }

  // INSERT -> Hot Reload (Admin/Dev)
  if (GetAsyncKeyState(VK_INSERT) & 0x8000) {
    static DWORD lastIns = 0;
    if (GetTickCount() - lastIns > 1000) {
      SendReloadRequest();
      lastIns = GetTickCount();
    }
  }

  if (!isOpen && wasOpen) {
    scrollY = 0.0f;
    scrollVelocity = 0.0f;
  }

  wasOpen = isOpen;

  if (!isOpen)
    return;
  if (!isLoaded)
    LoadCredits();

  // Toggle Pause on SPACE key press
  static bool s_spaceWasDown = false;
  bool spaceDown = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
  if (spaceDown && !s_spaceWasDown) {
    isPaused = !isPaused;
  }
  s_spaceWasDown = spaceDown;

  ImGuiIO &io = ImGui::GetIO();
  float dt = io.DeltaTime;
  if (dt <= 0.0f || dt > 0.1f)
    dt = 0.016f;
  float time = (float)ImGui::GetTime();

  // Select High-Resolution Display Font (Fonts[1] @ 36px) if available
  ImFont *hudFont = ImGui::GetFont();
  ImFont *creditsFont =
      (io.Fonts->Fonts.Size > 1 && io.Fonts->Fonts[1] != nullptr)
          ? io.Fonts->Fonts[1]
          : hudFont;

  // --- FULLSCREEN TOPMOST WINDOW ---
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

  ImGui::Begin("PremiumCredits_FS", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoCollapse |
                   ImGuiWindowFlags_NoSavedSettings);

  ImDrawList *drawList = ImGui::GetWindowDrawList();
  ImVec2 winPos = ImGui::GetWindowPos();
  ImVec2 winSize = ImGui::GetWindowSize();
  float centerX = std::floor(winPos.x + winSize.x * 0.5f);
  float centerY = std::floor(winPos.y + winSize.y * 0.5f);

  // =========================================================================
  // 1. DEEP ETHER ABYSS BACKDROP
  // =========================================================================
  ImU32 colTopVoid = IM_COL32(2, 4, 8, 250);
  ImU32 colMidVoid = IM_COL32(6, 11, 19, 244);
  ImU32 colBotVoid = IM_COL32(2, 4, 8, 250);

  drawList->AddRectFilledMultiColor(
      winPos, ImVec2(winPos.x + winSize.x, centerY), colTopVoid, colTopVoid,
      colMidVoid, colMidVoid);
  drawList->AddRectFilledMultiColor(
      ImVec2(winPos.x, centerY),
      ImVec2(winPos.x + winSize.x, winPos.y + winSize.y), colMidVoid,
      colMidVoid, colBotVoid, colBotVoid);

  // Subtle central vertical spine hairline
  drawList->AddLine(ImVec2(centerX, winPos.y),
                    ImVec2(centerX, winPos.y + winSize.y),
                    IM_COL32(125, 228, 242, 8), 1.0f);

  // =========================================================================
  // 2. ENHANCED PARTICLE ENGINE (Starfield + Ether Frost + Golden Embers + Comet)
  // =========================================================================
  float speedMult = isPaused ? 0.15f : 1.0f;
  float safeW = (winSize.x > 1.0f) ? winSize.x : 1920.0f;
  float safeH = (winSize.y > 1.0f) ? winSize.y : 1080.0f;

  for (auto &p : bgParticles) {
    p.y -= p.speed * speedMult * dt;
    p.x += p.driftX * speedMult * dt;

    if (p.y < -20.0f) {
      p.y = safeH + 15.0f;
      p.x = (float)(rand() % (int)safeW);
    }
    if (p.x < 0.0f)
      p.x += safeW;
    if (p.x >= safeW)
      p.x -= safeW;

    float sway =
        std::sin(time * 1.1f + p.phase) * (p.layer == 0 ? 1.5f : 10.0f);
    float swayVelX =
        std::cos(time * 1.1f + p.phase) * (p.layer == 0 ? 1.0f : 6.0f);
    float px = winPos.x + std::fmod(p.x + sway + safeW, safeW);
    float py = winPos.y + p.y;

    float twinkle = 0.50f + 0.50f * std::sin(time * 2.2f + p.phase);
    float a = p.alpha * twinkle;

    if (p.layer == 0) {
      // Layer 0: Deep Starfield (Crisp twinkling stars, occasional 4-point glint)
      ImU32 starCol = IM_COL32(175, 205, 235, (int)(a * 255.0f));
      drawList->AddCircleFilled(ImVec2(px, py), p.size, starCol);
      if (twinkle > 0.92f && p.size > 1.1f) {
        int glintA = (int)(a * 110.0f);
        drawList->AddLine(ImVec2(px - 3.5f, py), ImVec2(px + 3.5f, py),
                          IM_COL32(200, 235, 255, glintA), 1.0f);
        drawList->AddLine(ImVec2(px, py - 3.5f), ImVec2(px, py + 3.5f),
                          IM_COL32(200, 235, 255, glintA), 1.0f);
      }
    } else if (p.layer == 1) {
      // Layer 1: Ether Frost Motes (Ice Cyan with soft aura & delicate motion trail)
      float tailLen = (p.speed * 0.22f) * speedMult;
      float tailX = px - (p.driftX + swayVelX) * 0.18f;
      float tailY = py + tailLen;
      drawList->AddLine(ImVec2(px, py), ImVec2(tailX, tailY),
                        IM_COL32(80, 215, 235, (int)(a * 75.0f)), 1.0f);
      drawList->AddCircleFilled(ImVec2(px, py), p.size + 2.2f,
                                IM_COL32(0, 185, 205, (int)(a * 42.0f)));
      drawList->AddCircleFilled(ImVec2(px, py), p.size,
                                IM_COL32(155, 242, 255, (int)(a * 255.0f)));
    } else {
      // Layer 2: Reforged Golden Embers (Warm amber/gold sparks with rising tail)
      float tailLen = (p.speed * 0.30f) * speedMult;
      float tailX = px - (p.driftX + swayVelX) * 0.22f;
      float tailY = py + tailLen;
      drawList->AddLine(ImVec2(px, py), ImVec2(tailX, tailY),
                        IM_COL32(245, 165, 55, (int)(a * 110.0f)), 1.3f);
      drawList->AddCircleFilled(ImVec2(px, py), p.size + 2.8f,
                                IM_COL32(245, 175, 65, (int)(a * 48.0f)));
      drawList->AddCircleFilled(ImVec2(px, py), p.size,
                                IM_COL32(255, 232, 170, (int)(a * 255.0f)));
    }
  }

  // Occasional Ether Comet / Shooting Star across the upper void
  if (!s_comet.active) {
    s_comet.nextSpawnTimer -= dt * speedMult;
    if (s_comet.nextSpawnTimer <= 0.0f) {
      s_comet.active = true;
      s_comet.life = 0.0f;
      s_comet.maxLife = 0.85f + (rand() % 45) * 0.01f;
      bool fromLeft = (rand() % 2) == 0;
      s_comet.x = fromLeft ? (safeW * (0.10f + (rand() % 35) * 0.01f))
                           : (safeW * (0.55f + (rand() % 35) * 0.01f));
      s_comet.y = safeH * (0.10f + (rand() % 28) * 0.01f);
      float spd = 520.0f + (rand() % 220);
      s_comet.vx = fromLeft ? spd : -spd;
      s_comet.vy = 140.0f + (rand() % 90);
    }
  } else {
    s_comet.life += dt * speedMult;
    s_comet.x += s_comet.vx * dt * speedMult;
    s_comet.y += s_comet.vy * dt * speedMult;

    float progress = s_comet.life / s_comet.maxLife;
    if (progress >= 1.0f) {
      s_comet.active = false;
      s_comet.nextSpawnTimer = 3.5f + (rand() % 45) * 0.1f;
    } else {
      float cometAlpha = std::sin(progress * 3.14159265f);
      ImVec2 head(winPos.x + s_comet.x, winPos.y + s_comet.y);
      const int segments = 8;
      for (int s = 0; s < segments; ++s) {
        float t0 = (float)s / (float)segments;
        float t1 = (float)(s + 1) / (float)segments;
        ImVec2 p0(head.x - s_comet.vx * 0.14f * t0,
                  head.y - s_comet.vy * 0.14f * t0);
        ImVec2 p1(head.x - s_comet.vx * 0.14f * t1,
                  head.y - s_comet.vy * 0.14f * t1);
        int segA = (int)(cometAlpha * (1.0f - t0) * 165.0f);
        float segW = 2.0f * (1.0f - t0 * 0.7f);
        drawList->AddLine(p0, p1, IM_COL32(175, 242, 255, segA), segW);
      }
      drawList->AddCircleFilled(head, 2.2f,
                                IM_COL32(245, 252, 255, (int)(cometAlpha * 230.0f)));
    }
  }

  // =========================================================================
  // 3. SMOOTH SCROLL & MOUSE WHEEL SCRUBBING
  // =========================================================================
  if (io.MouseWheel != 0.0f) {
    scrollVelocity -= io.MouseWheel * 260.0f;
  }

  if (std::fabs(scrollVelocity) > 0.5f) {
    scrollY += scrollVelocity * dt;
    scrollVelocity *= std::pow(0.04f, dt); // Smooth exponential damping
  } else {
    scrollVelocity = 0.0f;
    if (!isPaused) {
      scrollY += 46.0f * dt; // Cinematic auto-scroll pace
    }
  }

  // =========================================================================
  // 4. SEMANTIC LAYOUT ENGINE & CREDIT ROLL RENDERING
  // =========================================================================
  const float letterboxH = 52.0f;
  const float fadeZone = 150.0f;

  {
    std::lock_guard<std::mutex> lock(creditMutex);

    if (creditData.empty()) {
      const char *msg =
          (g_GameSocket == INVALID_SOCKET || g_GameSocket == -1 ||
           g_GameSocket == 0)
              ? "CONNECTING TO SYNAPTIX ARCHIVE..."
              : "SYNCHRONIZING CREDITS STREAM...";
      ImVec2 tSz = MCalcTextSize(msg, creditsFont, 18.0f);
      DrawCinematicText(drawList, creditsFont, 18.0f,
                        ImVec2(centerX - tSz.x * 0.5f, centerY - tSz.y * 0.5f),
                        IM_COL32(245, 208, 125, 220), msg, 1.0f);
    } else {
      std::vector<LayoutRow> rows;
      rows.reserve(creditData.size());

      float curY = 0.0f;
      bool inRoleGroup = false;

      for (size_t i = 0; i < creditData.size(); ++i) {
        const auto &c = creditData[i];

        // 1. Blank Spacer Row
        if (c.role.empty() && c.name.empty()) {
          rows.push_back({i, CreditRowKind::Spacer, curY});
          curY += 32.0f;
          inRoleGroup = false;
          continue;
        }

        // 2. Check for Overline Caption ("Developed by", "Produced by")
        if (c.name.empty() &&
            (EqualsIgnoreCase(c.role, "Developed by") ||
             EqualsIgnoreCase(c.role, "Produced by"))) {
          if (curY > 0.0f)
            curY += 14.0f;
          rows.push_back({i, CreditRowKind::OverlineLabel, curY});
          curY += 24.0f;
          inRoleGroup = false;

          // If immediately followed by the studio/producer name, pair it tightly
          if (i + 1 < creditData.size() && creditData[i + 1].name.empty() &&
              !creditData[i + 1].role.empty()) {
            ++i;
            rows.push_back({i, CreditRowKind::FeaturedSpotlight, curY});
            curY += 54.0f;
          }
          continue;
        }

        // 3. Headers, Callouts & Lore Epigraphs (name is empty)
        if (c.name.empty()) {
          inRoleGroup = false;
          if (c.roleScale > 0.8f) {
            if (curY > 0.0f)
              curY += 38.0f;
            rows.push_back({i, CreditRowKind::GrandTitle, curY});
            curY += 80.0f;
          } else if (c.roleScale > 0.55f) {
            if (curY > 0.0f)
              curY += 22.0f;
            rows.push_back({i, CreditRowKind::SectionHeader, curY});
            curY += 52.0f;
          } else if (c.roleScale > 0.43f) {
            if (curY > 0.0f)
              curY += 10.0f;
            rows.push_back({i, CreditRowKind::SoloCallout, curY});
            curY += 38.0f;
          } else {
            // #0 Poetic Lore Epigraph line
            rows.push_back({i, CreditRowKind::LoreEpigraph, curY});
            curY += 27.0f;
          }
          continue;
        }

        // 4. Role + Name Pair (Two-Column Spine Layout)
        if (!c.role.empty() && !c.name.empty()) {
          if (inRoleGroup && i > 0 && creditData[i - 1].role.empty()) {
            curY += 8.0f;
          }
          rows.push_back({i, CreditRowKind::RoleAndName, curY});
          curY += 31.0f;
          inRoleGroup = true;
          continue;
        }

        // 5. Name Only (role is empty, name is present)
        if (inRoleGroup) {
          rows.push_back({i, CreditRowKind::ContinuationName, curY});
          curY += 27.0f;
        } else {
          rows.push_back({i, CreditRowKind::CenteredName, curY});
          curY += 31.0f;
        }
      }

      float totalContentH = curY;
      float startY = winPos.y + winSize.y - letterboxH;

      // Seamless Loop
      if (scrollY > totalContentH + winSize.y * 0.85f) {
        scrollY = -60.0f;
      }
      if (scrollY < -winSize.y * 0.5f) {
        scrollY = -winSize.y * 0.5f;
      }

      float topVisibleY = winPos.y + letterboxH;
      float botVisibleY = winPos.y + winSize.y - letterboxH;

      for (size_t rIdx = 0; rIdx < rows.size(); ++rIdx) {
        const LayoutRow &lr = rows[rIdx];
        if (lr.kind == CreditRowKind::Spacer)
          continue;

        float screenY = startY - scrollY + lr.yOffset;

        // Culling outside viewport
        if (screenY > botVisibleY + 60.0f || screenY < topVisibleY - 90.0f)
          continue;

        // Smooth Hermite Alpha Fade at Top & Bottom Letterbox Edges
        float alpha = 1.0f;
        if (screenY < topVisibleY + fadeZone) {
          alpha = (screenY - topVisibleY) / fadeZone;
        } else if (screenY > botVisibleY - fadeZone) {
          alpha = (botVisibleY - screenY) / fadeZone;
        }
        if (alpha < 0.0f)
          alpha = 0.0f;
        if (alpha > 1.0f)
          alpha = 1.0f;
        alpha = alpha * alpha * (3.0f - 2.0f * alpha);
        if (alpha <= 0.01f)
          continue;

        const CreditEntry &c = creditData[lr.index];
        int a255 = (int)(alpha * 255.0f);

        switch (lr.kind) {
        case CreditRowKind::GrandTitle: {
          std::string upper = ToUpperAscii(c.role);
          float fSize = 31.0f;
          ImVec2 sz = MCalcTextSize(upper.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);

          // Radiant Champagne Gold Title + Soft Amber Glow
          ImU32 colTitle = IM_COL32(246, 212, 132, a255);
          ImU32 colGlow = IM_COL32(215, 145, 35, (int)(alpha * 42.0f));
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colTitle, upper.c_str(), alpha, true, colGlow);

          // Ornamental Geometric Divider beneath Grand Title
          float divY = std::floor(screenY + sz.y + 11.0f);
          float wingW = (sz.x * 0.55f > 140.0f) ? (sz.x * 0.55f) : 140.0f;
          ImU32 colGoldMid = IM_COL32(240, 198, 110, (int)(alpha * 190.0f));
          ImU32 colGoldEdge = IM_COL32(240, 198, 110, 0);

          // Left fading wing
          drawList->AddRectFilledMultiColor(
              ImVec2(centerX - wingW, divY),
              ImVec2(centerX - 12.0f, divY + 1.0f), colGoldEdge, colGoldMid,
              colGoldMid, colGoldEdge);
          // Right fading wing
          drawList->AddRectFilledMultiColor(
              ImVec2(centerX + 12.0f, divY),
              ImVec2(centerX + wingW, divY + 1.0f), colGoldMid, colGoldEdge,
              colGoldEdge, colGoldMid);

          // Center Diamond & Flanking Micro-Diamonds
          DrawDiamond(drawList, ImVec2(centerX, divY + 0.5f), 4.2f,
                      IM_COL32(252, 226, 155, a255));
          DrawDiamond(drawList, ImVec2(centerX - 9.0f, divY + 0.5f), 2.0f,
                      colGoldMid);
          DrawDiamond(drawList, ImVec2(centerX + 9.0f, divY + 0.5f), 2.0f,
                      colGoldMid);
          break;
        }

        case CreditRowKind::OverlineLabel: {
          std::string upper = ToUpperAscii(c.role);
          float fSize = 13.5f;
          ImVec2 sz = MCalcTextSize(upper.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);
          ImU32 colOverline = IM_COL32(228, 188, 108, (int)(alpha * 225.0f));
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colOverline, upper.c_str(), alpha);
          break;
        }

        case CreditRowKind::FeaturedSpotlight: {
          float fSize = 25.0f;
          ImVec2 sz = MCalcTextSize(c.role.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);
          ImU32 colSpot = IM_COL32(248, 250, 252, a255);
          ImU32 colGlow = IM_COL32(125, 228, 242, (int)(alpha * 38.0f));
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colSpot, c.role.c_str(), alpha, true, colGlow);
          break;
        }

        case CreditRowKind::SectionHeader: {
          std::string upper = ToUpperAscii(c.role);
          float fSize = 20.0f;
          ImVec2 sz = MCalcTextSize(upper.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);

          ImU32 colSec = IM_COL32(122, 226, 240, a255);
          ImU32 colGlow = IM_COL32(0, 175, 195, (int)(alpha * 36.0f));
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colSec, upper.c_str(), alpha, true, colGlow);

          // Flanking Horizontal Accent Rules (──  SECTION  ──)
          float lineY = std::floor(screenY + sz.y * 0.52f);
          float gap = 16.0f;
          float ruleLen = 65.0f;
          ImU32 colRuleIn = IM_COL32(122, 226, 240, (int)(alpha * 140.0f));
          ImU32 colRuleOut = IM_COL32(122, 226, 240, 0);

          drawList->AddRectFilledMultiColor(
              ImVec2(tx - gap - ruleLen, lineY), ImVec2(tx - gap, lineY + 1.0f),
              colRuleOut, colRuleIn, colRuleIn, colRuleOut);
          drawList->AddRectFilledMultiColor(
              ImVec2(tx + sz.x + gap, lineY),
              ImVec2(tx + sz.x + gap + ruleLen, lineY + 1.0f), colRuleIn,
              colRuleOut, colRuleOut, colRuleIn);
          break;
        }

        case CreditRowKind::SoloCallout: {
          float fSize = 18.5f;
          ImVec2 sz = MCalcTextSize(c.role.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);
          ImU32 colCallout = IM_COL32(246, 212, 132, a255);
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colCallout, c.role.c_str(), alpha);
          break;
        }

        case CreditRowKind::LoreEpigraph: {
          float fSize = 15.5f;
          ImVec2 sz = MCalcTextSize(c.role.c_str(), creditsFont, fSize);
          float tx = centerX - (sz.x * 0.5f);
          ImU32 colLore = IM_COL32(198, 212, 228, (int)(alpha * 220.0f));
          DrawCinematicText(drawList, creditsFont, fSize, ImVec2(tx, screenY),
                            colLore, c.role.c_str(), alpha);
          break;
        }

        case CreditRowKind::RoleAndName: {
          float roleSize = 16.0f;
          float nameSize = 17.0f;
          float spineGap = 22.0f;

          // Left of Spine: Role (Right-Aligned)
          ImVec2 rSz = MCalcTextSize(c.role.c_str(), creditsFont, roleSize);
          float roleX = centerX - spineGap - rSz.x;
          float roleY = screenY + (nameSize - roleSize) * 0.5f;
          ImU32 colRole = IM_COL32(156, 176, 198, (int)(alpha * 235.0f));
          DrawCinematicText(drawList, creditsFont, roleSize,
                            ImVec2(roleX, roleY), colRole, c.role.c_str(),
                            alpha);

          // Center Spine Diamond Node
          float nodeY = std::floor(screenY + nameSize * 0.52f);
          DrawDiamond(drawList, ImVec2(centerX, nodeY), 2.3f,
                      IM_COL32(90, 215, 225, (int)(alpha * 175.0f)));

          // Right of Spine: Name (Left-Aligned)
          float nameX = centerX + spineGap;
          ImU32 colName = IM_COL32(246, 249, 252, a255);
          DrawCinematicText(drawList, creditsFont, nameSize,
                            ImVec2(nameX, screenY), colName, c.name.c_str(),
                            alpha);
          break;
        }

        case CreditRowKind::ContinuationName: {
          float nameSize = 17.0f;
          float spineGap = 22.0f;

          // Subtle spine tick mark
          float nodeY = std::floor(screenY + nameSize * 0.52f);
          drawList->AddCircleFilled(
              ImVec2(centerX, nodeY), 1.3f,
              IM_COL32(120, 155, 180, (int)(alpha * 95.0f)));

          float nameX = centerX + spineGap;
          ImU32 colName = IM_COL32(238, 244, 250, a255);
          DrawCinematicText(drawList, creditsFont, nameSize,
                            ImVec2(nameX, screenY), colName, c.name.c_str(),
                            alpha);
          break;
        }

        case CreditRowKind::CenteredName: {
          float nameSize = 17.5f;
          ImVec2 nSz = MCalcTextSize(c.name.c_str(), creditsFont, nameSize);
          float nameX = centerX - (nSz.x * 0.5f);
          ImU32 colName = IM_COL32(244, 248, 252, a255);
          DrawCinematicText(drawList, creditsFont, nameSize,
                            ImVec2(nameX, screenY), colName, c.name.c_str(),
                            alpha);
          break;
        }

        default:
          break;
        }
      }
    }
  }

  // =========================================================================
  // 5. ANAMORPHIC CINEMA LETTERBOX BARS & BOTTOM HUD CONTROLS
  // =========================================================================
  ImU32 colBarSolid = IM_COL32(2, 4, 7, 255);
  ImU32 colBarClear = IM_COL32(2, 4, 7, 0);

  // Top Fade Mask & Matte Bar (Clean, no header text)
  drawList->AddRectFilledMultiColor(
      ImVec2(winPos.x, winPos.y + letterboxH),
      ImVec2(winPos.x + winSize.x, winPos.y + letterboxH + fadeZone),
      colBarSolid, colBarSolid, colBarClear, colBarClear);
  drawList->AddRectFilled(
      winPos, ImVec2(winPos.x + winSize.x, winPos.y + letterboxH), colBarSolid);

  // Bottom Fade Mask & Matte Bar
  drawList->AddRectFilledMultiColor(
      ImVec2(winPos.x, winPos.y + winSize.y - letterboxH - fadeZone),
      ImVec2(winPos.x + winSize.x, winPos.y + winSize.y - letterboxH),
      colBarClear, colBarClear, colBarSolid, colBarSolid);
  drawList->AddRectFilled(
      ImVec2(winPos.x, winPos.y + winSize.y - letterboxH),
      ImVec2(winPos.x + winSize.x, winPos.y + winSize.y), colBarSolid);

  // Letterbox Hairline Borders
  float topEdgeY = winPos.y + letterboxH;
  float botEdgeY = winPos.y + winSize.y - letterboxH;
  drawList->AddLine(ImVec2(winPos.x, topEdgeY),
                    ImVec2(winPos.x + winSize.x, topEdgeY),
                    IM_COL32(255, 255, 255, 22), 1.0f);
  drawList->AddLine(ImVec2(winPos.x, botEdgeY),
                    ImVec2(winPos.x + winSize.x, botEdgeY),
                    IM_COL32(255, 255, 255, 22), 1.0f);

  // Bottom Bar Status & Controls (using crisp 14px HUD font)
  float hudSize = ImGui::GetFontSize() * 0.9f;
  float barPadX = 24.0f;

  const char *stateTxt = isPaused ? "PAUSED" : "PLAYING";
  ImU32 stateCol = isPaused ? IM_COL32(250, 204, 21, 230)
                            : IM_COL32(74, 222, 128, 230);
  ImVec2 szState = MCalcTextSize(stateTxt, hudFont, hudSize);
  float botTextY = std::floor(winPos.y + winSize.y - letterboxH +
                              (letterboxH - szState.y) * 0.5f);
  float dotY = std::floor(winPos.y + winSize.y - letterboxH * 0.5f);

  drawList->AddCircleFilled(ImVec2(winPos.x + barPadX + 3.0f, dotY), 2.5f,
                            stateCol);
  drawList->AddText(hudFont, hudSize,
                    ImVec2(winPos.x + barPadX + 12.0f, botTextY), stateCol,
                    stateTxt);

  const char *ctrlTxt =
      "[SCROLL] Scrub     [SPACE] Pause / Resume     [ESC] Return to Lobby";
  ImVec2 szCtrl = MCalcTextSize(ctrlTxt, hudFont, hudSize);
  drawList->AddText(hudFont, hudSize,
                    ImVec2(winPos.x + winSize.x - barPadX - szCtrl.x, botTextY),
                    IM_COL32(158, 172, 190, 200), ctrlTxt);

  // --- ESC Key to Return to Lobby ---
  if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
    scrollY = 0.0f;
    scrollVelocity = 0.0f;
    isPaused = false;
    showWindow = false;

    if (pState && *pState == 10)
      *pState = 9;
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

// =============================================================================
// ETHER OF HEAVEN DESIGN (default). Same data, scroll, pause and ESC behaviour as the legacy design; only the look changes:
// Cinzel titles, tracked gold kickers, ink slabs with chamfered chips, frost/gold light and sparse snow and embers.
// =============================================================================
static ImFont *g_titleFont = nullptr;
void BindTitleFont(ImFont *font) { g_titleFont = font; }

static bool LegacyRequested() {
  static DWORD lastCheck = 0;
  static bool legacy = false;
  const DWORD now = GetTickCount();
  if (now - lastCheck > 1000 || lastCheck == 0) {
    lastCheck = now;
    legacy = GetFileAttributesA(".\\Synaptix\\credits_legacy.flag") != INVALID_FILE_ATTRIBUTES;
  }
  return legacy;
}

namespace Ether = UI::Ether;
using Ether::Clamp01;

// Tracked text; returns the drawn width.
static float TrackedWidth(ImFont *font, float size, const std::string &text, float track) {
  float w = 0;
  for (char c : text) w += font->CalcTextSizeA(size, FLT_MAX, 0.0f, &c, &c + 1).x + track;
  return w > 0 ? w - track : 0;
}
static void TrackedText(ImDrawList *d, ImFont *font, float size, ImVec2 at, ImU32 color, const std::string &text, float track, float alpha) {
  float x = std::floor(at.x);
  const float y = std::floor(at.y);
  const ImU32 shadow = IM_COL32(0, 0, 0, (int)(170.0f * alpha));
  for (char c : text) {
    d->AddText(font, size, ImVec2(x + 1.0f, y + 1.5f), shadow, &c, &c + 1);
    d->AddText(font, size, ImVec2(x, y), color, &c, &c + 1);
    x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, &c, &c + 1).x + track;
  }
}
static void SoftText(ImDrawList *d, ImFont *font, float size, ImVec2 at, ImU32 color, const std::string &text, float alpha) {
  at.x = std::floor(at.x); at.y = std::floor(at.y);
  d->AddText(font, size, ImVec2(at.x + 1.0f, at.y + 1.5f), IM_COL32(0, 0, 0, (int)(185.0f * alpha)), text.c_str());
  d->AddText(font, size, at, color, text.c_str());
}
// A chamfered chip (the plate material of the recreated screens); `hover` is 0..1.
static void Chip(ImDrawList *d, float x0, float y0, float x1, float y1, float hover, bool gold, float a) {
  using namespace Ether;
  const float c = (std::min)(8.0f, (y1 - y0) * .26f);
  const ImVec2 poly[] = {{x0 + c, y0}, {x1, y0}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}, {x0, y0 + c}};
  Polygon(d, poly, 6, y0, y1, Ink800((.35f + .4f * hover) * a), Ink900((.5f + .35f * hover) * a));
  if (gold) Polygon(d, poly, 6, y0, y1, Gold((.12f + .1f * hover) * a), Gold(.03f * a));
  d->AddPolyline(poly, 6, gold ? Gold((.4f + .4f * hover) * a) : Frost200((.22f + .35f * hover) * a), ImDrawFlags_Closed, 1.0f);
}

static void RenderEther() {
  using namespace Ether;
  int *pState = (int *)0x00FEF950;
  const bool isOpen = showWindow;
  static float openClock = 0.0f;

  if (isOpen && !wasOpen) {
    scrollY = -60.0f; scrollVelocity = 0.0f; isPaused = false; uiOpenTime = GetTickCount(); openClock = 0.0f;
  }
  static bool hasFallbackRequest = false;
  if (pState && (*pState == 9 || *pState == 6)) {
    if (!hasFallbackRequest && creditData.empty()) { SendRequest(); hasFallbackRequest = true; }
  }
  if (GetAsyncKeyState(VK_INSERT) & 0x8000) {
    static DWORD lastIns = 0;
    if (GetTickCount() - lastIns > 1000) { SendReloadRequest(); lastIns = GetTickCount(); }
  }
  if (!isOpen && wasOpen) { scrollY = 0.0f; scrollVelocity = 0.0f; }
  wasOpen = isOpen;
  if (!isOpen) return;
  if (!isLoaded) LoadCredits();

  static bool s_spaceWasDown = false;
  const bool spaceDown = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
  if (spaceDown && !s_spaceWasDown) isPaused = !isPaused;
  s_spaceWasDown = spaceDown;

  ImGuiIO &io = ImGui::GetIO();
  float dt = io.DeltaTime;
  if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
  const float time = (float)ImGui::GetTime();
  openClock += dt;
  const float intro = Smooth(Clamp01(openClock / 0.9f));

  ImFont *bodyFont = (io.Fonts->Fonts.Size > 1 && io.Fonts->Fonts[1] != nullptr) ? io.Fonts->Fonts[1] : ImGui::GetFont();
  ImFont *hudFont = ImGui::GetFont();
  ImFont *titleFont = (g_titleFont && g_titleFont->IsLoaded()) ? g_titleFont : bodyFont;

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::Begin("EtherCredits_FS", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

  ImDrawList *d = ImGui::GetWindowDrawList();
  Ether::white = ImGui::GetFontTexUvWhitePixel();
  const ImVec2 winPos = ImGui::GetWindowPos(), winSize = ImGui::GetWindowSize();
  const float W = winSize.x > 1.0f ? winSize.x : 1920.0f, H = winSize.y > 1.0f ? winSize.y : 1080.0f;
  const float s = (std::clamp)(H / 900.0f, 0.8f, 1.5f);
  const float cx = std::floor(winPos.x + W * 0.5f), cy = std::floor(winPos.y + H * 0.5f);
  const float bar = std::floor(64.0f * s), fadeZone = 150.0f * s;

  // 1. Backdrop: ink void with a cold grade toward the middle, a soft frost shaft and two faint gold wells.
  d->AddRectFilledMultiColor(winPos, ImVec2(winPos.x + W, cy), Ink900(.985f), Ink900(.985f), Ink800(.97f), Ink800(.97f));
  d->AddRectFilledMultiColor(ImVec2(winPos.x, cy), ImVec2(winPos.x + W, winPos.y + H), Ink800(.97f), Ink800(.97f), Ink900(.985f), Ink900(.985f));
  Glow(d, ImVec2(cx, cy), W * .42f, H * .62f, Grade(.20f * intro), 40);
  {
    const float shaft = 150.0f * s, breathe = .75f + .25f * std::sin(time * Tau / 7.0f);
    Quad(d, {cx - shaft * .35f, winPos.y}, {cx + shaft * .35f, winPos.y}, {cx + shaft, winPos.y + H}, {cx - shaft, winPos.y + H},
         Ray(.075f * breathe * intro), Ray(.075f * breathe * intro), Ray(0), Ray(0));
  }
  Glow(d, ImVec2(winPos.x, winPos.y + H), W * .38f, H * .30f, Gold(.05f * intro), 28);
  Glow(d, ImVec2(winPos.x + W, winPos.y + H), W * .38f, H * .30f, Gold(.05f * intro), 28);
  d->AddLine(ImVec2(cx, winPos.y), ImVec2(cx, winPos.y + H), Frost400(.07f * intro), 1.0f);

  // 2. Particles: sparse frost snow, ice motes and gold embers (the layer split of the legacy engine), plus the ether comet.
  const float speedMult = isPaused ? 0.15f : 1.0f;
  for (auto &p : bgParticles) {
    p.y -= p.speed * speedMult * dt;
    p.x += p.driftX * speedMult * dt;
    if (p.y < -20.0f) { p.y = H + 15.0f; p.x = (float)(rand() % (int)W); }
    if (p.x < 0.0f) p.x += W;
    if (p.x >= W) p.x -= W;
    const float sway = std::sin(time * 1.1f + p.phase) * (p.layer == 0 ? 1.5f : 9.0f);
    const ImVec2 q(winPos.x + std::fmod(p.x + sway + W, W), winPos.y + p.y);
    const float tw = 0.5f + 0.5f * std::sin(time * 2.2f + p.phase), a = p.alpha * tw * intro;
    if (p.layer == 0) {
      d->AddCircleFilled(q, p.size, Flake(a * .9f), 6);
      if (tw > 0.93f && p.size > 1.1f) Glint(d, q, 5.0f * s, 1.0f, Frost100(a * .5f));
    } else if (p.layer == 1) {
      Glow(d, q, p.size * 4.0f, p.size * 4.0f, Ice(a * .22f), 10);
      d->AddCircleFilled(q, p.size, Frost100(a), 8);
    } else {
      Glow(d, q, p.size * 4.6f, p.size * 4.6f, Gold(a * .28f), 10);
      d->AddCircleFilled(q, p.size, GoldLight(a), 8);
    }
  }
  if (!s_comet.active) {
    s_comet.nextSpawnTimer -= dt * speedMult;
    if (s_comet.nextSpawnTimer <= 0.0f) {
      s_comet.active = true; s_comet.life = 0.0f; s_comet.maxLife = 0.85f + (rand() % 45) * 0.01f;
      const bool fromLeft = (rand() % 2) == 0;
      s_comet.x = fromLeft ? W * (0.10f + (rand() % 35) * 0.01f) : W * (0.55f + (rand() % 35) * 0.01f);
      s_comet.y = H * (0.12f + (rand() % 28) * 0.01f);
      const float spd = 520.0f + (rand() % 220);
      s_comet.vx = fromLeft ? spd : -spd; s_comet.vy = 140.0f + (rand() % 90);
    }
  } else {
    s_comet.life += dt * speedMult; s_comet.x += s_comet.vx * dt * speedMult; s_comet.y += s_comet.vy * dt * speedMult;
    const float progress = s_comet.life / s_comet.maxLife;
    if (progress >= 1.0f) { s_comet.active = false; s_comet.nextSpawnTimer = 3.5f + (rand() % 45) * 0.1f; }
    else {
      const float ca = std::sin(progress * 3.14159265f) * intro;
      const ImVec2 head(winPos.x + s_comet.x, winPos.y + s_comet.y), tail(head.x - s_comet.vx * 0.16f, head.y - s_comet.vy * 0.16f);
      const float nl = std::sqrt(s_comet.vx * s_comet.vx + s_comet.vy * s_comet.vy), w = 1.6f;
      const ImVec2 o(-s_comet.vy / nl * w, s_comet.vx / nl * w);
      Quad(d, tail, {head.x + o.x, head.y + o.y}, {head.x - o.x, head.y - o.y}, tail, Ice(0), Frost100(ca * .7f), Frost100(ca * .7f), Ice(0));
      Glow(d, head, 9.0f, 9.0f, Ice(ca * .5f), 12);
      d->AddCircleFilled(head, 2.0f, Frost100(ca), 8);
    }
  }

  // 3. Scroll.
  if (io.MouseWheel != 0.0f) scrollVelocity -= io.MouseWheel * 260.0f;
  if (std::fabs(scrollVelocity) > 0.5f) { scrollY += scrollVelocity * dt; scrollVelocity *= std::pow(0.04f, dt); }
  else { scrollVelocity = 0.0f; if (!isPaused) scrollY += 46.0f * dt; }

  // 4. Rows.
  float totalContentH = 0.0f;
  {
    std::lock_guard<std::mutex> lock(creditMutex);
    if (creditData.empty()) {
      const char *msg = (g_GameSocket == INVALID_SOCKET || g_GameSocket == -1 || g_GameSocket == 0) ? "CONNECTING TO SYNAPTIX ARCHIVE" : "SYNCHRONIZING CREDITS STREAM";
      const float size = 15.0f * s, track = 3.2f * s, w = TrackedWidth(hudFont, size, msg, track);
      const float pulse = .55f + .45f * std::sin(time * 2.4f);
      TrackedText(d, hudFont, size, ImVec2(cx - w * .5f, cy - size * .5f), Mix(Frost400(1), GoldHigh(1), pulse), msg, track, intro);
      Hairline(d, cx - w * .5f, cx + w * .5f, cy + size + 8.0f * s, 1, Gold(0), Gold(.5f * intro));
    } else {
      struct Row { size_t index; CreditRowKind kind; float y; };
      std::vector<Row> rows; rows.reserve(creditData.size());
      float curY = 0.0f; bool inRoleGroup = false;
      for (size_t i = 0; i < creditData.size(); ++i) {
        const auto &c = creditData[i];
        if (c.role.empty() && c.name.empty()) { curY += 32.0f * s; inRoleGroup = false; continue; }
        if (c.name.empty() && (EqualsIgnoreCase(c.role, "Developed by") || EqualsIgnoreCase(c.role, "Produced by"))) {
          if (curY > 0.0f) curY += 14.0f * s;
          rows.push_back({i, CreditRowKind::OverlineLabel, curY}); curY += 26.0f * s; inRoleGroup = false;
          if (i + 1 < creditData.size() && creditData[i + 1].name.empty() && !creditData[i + 1].role.empty()) {
            ++i; rows.push_back({i, CreditRowKind::FeaturedSpotlight, curY}); curY += 58.0f * s;
          }
          continue;
        }
        if (c.name.empty()) {
          inRoleGroup = false;
          if (c.roleScale > 0.8f) { if (curY > 0.0f) curY += 40.0f * s; rows.push_back({i, CreditRowKind::GrandTitle, curY}); curY += 88.0f * s; }
          else if (c.roleScale > 0.55f) { if (curY > 0.0f) curY += 24.0f * s; rows.push_back({i, CreditRowKind::SectionHeader, curY}); curY += 54.0f * s; }
          else if (c.roleScale > 0.43f) { if (curY > 0.0f) curY += 10.0f * s; rows.push_back({i, CreditRowKind::SoloCallout, curY}); curY += 40.0f * s; }
          else { rows.push_back({i, CreditRowKind::LoreEpigraph, curY}); curY += 28.0f * s; }
          continue;
        }
        if (!c.role.empty() && !c.name.empty()) {
          if (inRoleGroup && i > 0 && creditData[i - 1].role.empty()) curY += 8.0f * s;
          rows.push_back({i, CreditRowKind::RoleAndName, curY}); curY += 32.0f * s; inRoleGroup = true; continue;
        }
        if (inRoleGroup) { rows.push_back({i, CreditRowKind::ContinuationName, curY}); curY += 28.0f * s; }
        else { rows.push_back({i, CreditRowKind::CenteredName, curY}); curY += 32.0f * s; }
      }
      totalContentH = curY;
      const float startY = winPos.y + H - bar;
      if (scrollY > totalContentH + H * 0.85f) scrollY = -60.0f;
      if (scrollY < -H * 0.5f) scrollY = -H * 0.5f;
      const float topY = winPos.y + bar, botY = winPos.y + H - bar;

      for (const Row &lr : rows) {
        const float y = startY - scrollY + lr.y;
        if (y > botY + 60.0f || y < topY - 90.0f) continue;
        float alpha = 1.0f;
        if (y < topY + fadeZone) alpha = (y - topY) / fadeZone; else if (y > botY - fadeZone) alpha = (botY - y) / fadeZone;
        alpha = Smooth(Clamp01(alpha)) * intro;
        if (alpha <= 0.01f) continue;
        const CreditEntry &c = creditData[lr.index];
        switch (lr.kind) {
        case CreditRowKind::GrandTitle: {
          const std::string t = ToUpperAscii(c.role);
          ImFont *f = Glyphs(titleFont, t) ? titleFont : bodyFont;
          const float size = 34.0f * s, w = TrackedWidth(f, size, t, 3.0f * s);
          Glow(d, ImVec2(cx, y + size * .55f), w * .7f, size * 1.4f, Gold(.07f * alpha), 28);
          TrackedText(d, f, size, ImVec2(cx - w * .5f, y), Frost100(alpha), t, 3.0f * s, alpha);
          const float dy = std::floor(y + size + 16.0f * s), wing = (std::max)(w * .55f, 150.0f * s);
          Hairline(d, cx - wing, cx - 14.0f * s, dy, 1, Gold(0), Gold(.75f * alpha));
          Hairline(d, cx + 14.0f * s, cx + wing, dy, 1, Gold(.75f * alpha), Gold(0));
          DrawDiamond(d, ImVec2(cx, dy + .5f), 4.2f * s, Gold(alpha));
          Glint(d, ImVec2(cx, dy + .5f), 11.0f * s + 2.0f * std::sin(time * Tau / 3.2f), 1.2f, GoldLight(.5f * alpha));
          break;
        }
        case CreditRowKind::OverlineLabel: {
          const std::string t = ToUpperAscii(c.role);
          const float size = 11.5f * s, track = 4.0f * s, w = TrackedWidth(hudFont, size, t, track);
          TrackedText(d, hudFont, size, ImVec2(cx - w * .5f, y), Frost400(alpha), t, track, alpha);
          Hairline(d, cx - w * .5f - 56.0f * s, cx - w * .5f - 12.0f * s, std::floor(y + size * .55f), 1, Frost400(0), Frost400(.5f * alpha));
          Hairline(d, cx + w * .5f + 12.0f * s, cx + w * .5f + 56.0f * s, std::floor(y + size * .55f), 1, Frost400(.5f * alpha), Frost400(0));
          break;
        }
        case CreditRowKind::FeaturedSpotlight: {
          const std::string &t = c.role;
          ImFont *f = Glyphs(titleFont, t) ? titleFont : bodyFont;
          const float size = 27.0f * s, w = TrackedWidth(f, size, t, 1.6f * s);
          Glow(d, ImVec2(cx, y + size * .55f), w * .65f, size * 1.2f, Gold(.06f * alpha), 24);
          TrackedText(d, f, size, ImVec2(cx - w * .5f, y), GoldHigh(alpha), t, 1.6f * s, alpha);
          break;
        }
        case CreditRowKind::SectionHeader: {
          const std::string t = ToUpperAscii(c.role);
          const float size = 15.0f * s, track = 4.2f * s, w = TrackedWidth(bodyFont, size, t, track);
          TrackedText(d, bodyFont, size, ImVec2(cx - w * .5f, y), GoldHigh(alpha), t, track, alpha);
          const float ly = std::floor(y + size * .56f), gap = 18.0f * s, rule = 90.0f * s;
          Hairline(d, cx - w * .5f - gap - rule, cx - w * .5f - gap, ly, 1, Gold(0), Gold(.6f * alpha));
          Hairline(d, cx + w * .5f + gap, cx + w * .5f + gap + rule, ly, 1, Gold(.6f * alpha), Gold(0));
          DrawDiamond(d, ImVec2(cx - w * .5f - gap + 4.0f * s, ly + .5f), 2.4f * s, Gold(.9f * alpha));
          DrawDiamond(d, ImVec2(cx + w * .5f + gap - 4.0f * s, ly + .5f), 2.4f * s, Gold(.9f * alpha));
          break;
        }
        case CreditRowKind::SoloCallout: {
          const float size = 18.5f * s, w = bodyFont->CalcTextSizeA(size, FLT_MAX, 0.0f, c.role.c_str()).x;
          SoftText(d, bodyFont, size, ImVec2(cx - w * .5f, y), Frost200(alpha), c.role, alpha);
          break;
        }
        case CreditRowKind::LoreEpigraph: {
          const float size = 15.5f * s, w = bodyFont->CalcTextSizeA(size, FLT_MAX, 0.0f, c.role.c_str()).x;
          SoftText(d, bodyFont, size, ImVec2(cx - w * .5f, y), Frost400(alpha * .95f), c.role, alpha);
          break;
        }
        case CreditRowKind::RoleAndName: {
          const float roleSize = 16.0f * s, nameSize = 17.5f * s, gap = 24.0f * s;
          const float rw = bodyFont->CalcTextSizeA(roleSize, FLT_MAX, 0.0f, c.role.c_str()).x;
          SoftText(d, bodyFont, roleSize, ImVec2(cx - gap - rw, y + (nameSize - roleSize) * .5f), Frost400(alpha), c.role, alpha);
          const float ny = std::floor(y + nameSize * .54f);
          DrawDiamond(d, ImVec2(cx, ny), 2.6f * s, Gold(.85f * alpha));
          Glow(d, ImVec2(cx, ny), 9.0f * s, 9.0f * s, Gold(.12f * alpha), 10);
          SoftText(d, bodyFont, nameSize, ImVec2(cx + gap, y), Frost100(alpha), c.name, alpha);
          break;
        }
        case CreditRowKind::ContinuationName: {
          const float nameSize = 17.5f * s, gap = 24.0f * s, ny = std::floor(y + nameSize * .54f);
          d->AddCircleFilled(ImVec2(cx, ny), 1.3f * s, Frost400(.4f * alpha), 6);
          SoftText(d, bodyFont, nameSize, ImVec2(cx + gap, y), Frost100(alpha * .96f), c.name, alpha);
          break;
        }
        case CreditRowKind::CenteredName: {
          const float size = 17.5f * s, w = bodyFont->CalcTextSizeA(size, FLT_MAX, 0.0f, c.name.c_str()).x;
          SoftText(d, bodyFont, size, ImVec2(cx - w * .5f, y), Frost100(alpha), c.name, alpha);
          break;
        }
        default: break;
        }
      }
    }
  }

  // 5. Slabs: top (title and BACK) and bottom (state, key tags, progress), matte over the roll with gold hairlines.
  const ImU32 matte = Ink900(1.0f), matteClear = Ink900(0);
  d->AddRectFilledMultiColor(ImVec2(winPos.x, winPos.y + bar), ImVec2(winPos.x + W, winPos.y + bar + fadeZone), matte, matte, matteClear, matteClear);
  d->AddRectFilledMultiColor(ImVec2(winPos.x, winPos.y + H - bar - fadeZone), ImVec2(winPos.x + W, winPos.y + H - bar), matteClear, matteClear, matte, matte);
  d->AddRectFilledMultiColor(winPos, ImVec2(winPos.x + W, winPos.y + bar), Ink800(1), Ink800(1), Ink900(1), Ink900(1));
  d->AddRectFilledMultiColor(ImVec2(winPos.x, winPos.y + H - bar), ImVec2(winPos.x + W, winPos.y + H), Ink900(1), Ink900(1), Ink800(1), Ink800(1));
  Hairline(d, winPos.x, cx, winPos.y + bar, 1, Gold(0), Gold(.55f * intro));
  Hairline(d, cx, winPos.x + W, winPos.y + bar, 1, Gold(.55f * intro), Gold(0));
  Hairline(d, winPos.x, cx, winPos.y + H - bar - 1, 1, Frost400(0), Frost400(.4f * intro));
  Hairline(d, cx, winPos.x + W, winPos.y + H - bar - 1, 1, Frost400(.4f * intro), Frost400(0));

  // Header: kicker and title left, BACK chip right.
  {
    const float m = std::floor(48.0f * s), a = intro;
    const float tSize = 26.0f * s;
    const std::string title = "CREDITS";
    ImFont *tf = Glyphs(titleFont, title) ? titleFont : bodyFont;
    TrackedText(d, tf, tSize, ImVec2(winPos.x + m, winPos.y + (bar - tSize) * .5f - 2.0f * s), Frost100(a), title, 3.4f * s, a);
    DrawDiamond(d, ImVec2(winPos.x + m - 18.0f * s, winPos.y + bar * .5f), 3.4f * s, Gold(a));
    Glint(d, ImVec2(winPos.x + m - 18.0f * s, winPos.y + bar * .5f), 9.0f * s + 2.0f * std::sin(time * Tau / 3.2f), 1.2f, GoldLight(.5f * a));

    const float bw = 130.0f * s, bh = 34.0f * s, bx = winPos.x + W - m - bw, by = winPos.y + (bar - bh) * .5f;
    static float hover = 0.0f;
    const bool over = io.MousePos.x >= bx && io.MousePos.x <= bx + bw && io.MousePos.y >= by && io.MousePos.y <= by + bh;
    hover += ((over ? 1.0f : 0.0f) - hover) * (std::min)(1.0f, dt * 12.0f);
    Chip(d, bx, by, bx + bw, by + bh, hover, false, a);
    const ImVec2 v[] = {{bx + 16.0f * s + 2.0f, by + bh * .5f - 4.5f * s}, {bx + 16.0f * s - 2.0f, by + bh * .5f}, {bx + 16.0f * s + 2.0f, by + bh * .5f + 4.5f * s}};
    d->AddPolyline(v, 3, Frost200(.7f + .3f * hover), 0, 1.6f);
    const float lw = TrackedWidth(hudFont, 12.5f * s, "BACK", 2.6f * s);
    TrackedText(d, hudFont, 12.5f * s, ImVec2(bx + 22.0f * s + (bw - 22.0f * s - lw) * .5f, by + bh * .5f - 7.0f * s), Mix(Frost200(1), Frost100(1), hover), "BACK", 2.6f * s, a);
    static bool wasDown = false;
    const bool down = io.MouseDown[0];
    if (over && down && !wasDown && openClock > 0.4f) {
      scrollY = 0.0f; scrollVelocity = 0.0f; isPaused = false; showWindow = false;
      if (pState && *pState == 10) *pState = 9;
    }
    wasDown = down;
  }
  // Footer: state pill, key tags, progress.
  {
    const float m = std::floor(48.0f * s), a = intro, y0 = winPos.y + H - bar, cyBar = y0 + bar * .5f, size = 11.5f * s;
    const float pw = 96.0f * s, ph = 26.0f * s, px = winPos.x + m, py = cyBar - ph * .5f;
    Chip(d, px, py, px + pw, py + ph, 0.0f, isPaused, a);
    const ImU32 dot = isPaused ? Gold(a) : Ice(a);
    Glow(d, ImVec2(px + 14.0f * s, cyBar), 8.0f * s, 8.0f * s, Fade(dot, .35f), 10);
    d->AddCircleFilled(ImVec2(px + 14.0f * s, cyBar), 2.6f * s, dot, 8);
    TrackedText(d, hudFont, size, ImVec2(px + 26.0f * s, cyBar - size * .55f), isPaused ? GoldHigh(a) : Frost200(a), isPaused ? "PAUSED" : "PLAYING", 2.2f * s, a);

    const char *keys[3][2] = {{"SCROLL", "SCRUB"}, {"SPACE", "PAUSE"}, {"ESC", "BACK"}};
    float x = winPos.x + W - m;
    for (int i = 2; i >= 0; --i) {
      const float lw = TrackedWidth(hudFont, size, keys[i][1], 2.0f * s), kw = TrackedWidth(hudFont, size, keys[i][0], 1.4f * s) + 16.0f * s;
      x -= lw; TrackedText(d, hudFont, size, ImVec2(x, cyBar - size * .55f), Frost400(a), keys[i][1], 2.0f * s, a);
      x -= 10.0f * s + kw; Chip(d, x, cyBar - 11.0f * s, x + kw, cyBar + 11.0f * s, 0.0f, false, a * .9f);
      TrackedText(d, hudFont, size, ImVec2(x + 8.0f * s, cyBar - size * .55f), Frost100(a), keys[i][0], 1.4f * s, a);
      x -= 26.0f * s;
    }
    // Scroll progress along the bottom slab's top edge.
    if (totalContentH > 1.0f) {
      const float prog = Clamp01((scrollY + 60.0f) / (totalContentH + 60.0f));
      Hairline(d, winPos.x, winPos.x + W * prog, y0 - 1, 2, Gold(0), Gold(.9f * a));
      Glint(d, ImVec2(winPos.x + W * prog, y0), 8.0f * s, 1.2f, GoldLight(.7f * a));
    }
  }

  if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
    scrollY = 0.0f; scrollVelocity = 0.0f; isPaused = false; showWindow = false;
    if (pState && *pState == 10) *pState = 9;
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

void Render() {
  int *pState = (int *)0x00FEF950;
  const int currentState = (pState && !SafeRead::IsBad(pState, sizeof(int))) ? *pState : 0;
  // Stage G Rev4: Early-out while in-game and credits window is closed; throttle VK_INSERT poll to every 4th frame.
  static uint32_t s_creditsFrame = 0u;
  ++s_creditsFrame;
  if (currentState == 20 && !showWindow && !wasOpen) {
    if ((s_creditsFrame & 3u) != 0u || !(GetAsyncKeyState(VK_INSERT) & 0x8000)) {
      return;
    }
  }
  if (LegacyRequested()) RenderLegacy(); else RenderEther();
}

void Init() {
  if (MH_CreateHook((LPVOID)0x00751970, &Detour_Credits,
                    (LPVOID *)&oCreditsLogic) == MH_OK) {
    MH_EnableHook((LPVOID)0x00751970);
  }
}

} // namespace GameCredits
} // namespace Mods
