#include "ui/Overlay.h"
#include "imgui.h"
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cstdlib> // For rand()
#include <string>
#include <vector>

// Constants for Synaptix Theme
const ImVec4 COL_TEAL = ImVec4(0.00f, 0.66f, 0.62f, 1.00f); // #00A99D
const ImVec4 COL_CYAN = ImVec4(0.50f, 1.00f, 1.00f, 1.00f); // #80FFFF
const ImVec4 COL_DARK_BG =
    ImVec4(0.05f, 0.07f, 0.09f, 0.95f); // rgba(13, 17, 23, 0.95)

// Helper to draw text with a black outline (Simulates Bold/Stroke)
static void TextWithShadow(const char *text, ImVec4 color) {
  ImVec2 pos = ImGui::GetCursorPos();
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
  // Draw thick outline
  ImGui::SetCursorPos(ImVec2(pos.x + 1, pos.y + 1));
  ImGui::Text("%s", text);
  ImGui::SetCursorPos(ImVec2(pos.x - 1, pos.y - 1));
  ImGui::Text("%s", text);
  ImGui::SetCursorPos(ImVec2(pos.x + 1, pos.y - 1));
  ImGui::Text("%s", text);
  ImGui::SetCursorPos(ImVec2(pos.x - 1, pos.y + 1));
  ImGui::Text("%s", text);
  ImGui::PopStyleColor();

  // Draw Main Text
  ImGui::SetCursorPos(pos);
  ImGui::TextColored(color, "%s", text);
}

void SynaptixUI::ApplyTheme() {
  ImGuiStyle *style = &ImGui::GetStyle();

  style->WindowPadding = ImVec2(15, 15);
  style->WindowRounding = 5.0f;
  style->FramePadding = ImVec2(5, 5);
  style->FrameRounding = 4.0f;
  style->ItemSpacing = ImVec2(12, 8);
  style->ItemInnerSpacing = ImVec2(8, 6);
  style->IndentSpacing = 25.0f;
  style->ScrollbarSize = 15.0f;
  style->ScrollbarRounding = 9.0f;
  style->GrabMinSize = 5.0f;
  style->GrabRounding = 3.0f;
  style->WindowBorderSize = 1.0f;

  // Base Colors
  style->Colors[ImGuiCol_Text] = COL_CYAN;
  style->Colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
  style->Colors[ImGuiCol_WindowBg] = COL_DARK_BG;
  style->Colors[ImGuiCol_PopupBg] = ImVec4(0.07f, 0.07f, 0.09f, 1.00f);

  // Borders
  style->Colors[ImGuiCol_Border] = COL_TEAL;
  style->Colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

  // Headers & Titles
  style->Colors[ImGuiCol_TitleBg] = ImVec4(0.04f, 0.04f, 0.04f, 1.00f);
  style->Colors[ImGuiCol_TitleBgActive] = ImVec4(0.00f, 0.33f, 0.31f, 1.00f);
  style->Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.00f, 0.00f, 0.00f, 0.51f);
  style->Colors[ImGuiCol_MenuBarBg] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);

  // Buttons
  style->Colors[ImGuiCol_Button] = ImVec4(0.05f, 0.07f, 0.09f, 0.8f);
  style->Colors[ImGuiCol_ButtonHovered] = COL_TEAL;
  style->Colors[ImGuiCol_ButtonActive] = COL_CYAN;

  style->Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.02f, 0.02f, 0.02f, 0.53f);
  style->Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.31f, 0.31f, 0.31f, 1.00f);
  style->Colors[ImGuiCol_CheckMark] = COL_CYAN;
  style->Colors[ImGuiCol_SliderGrab] = COL_TEAL;
  style->Colors[ImGuiCol_SliderGrabActive] = COL_CYAN;

  style->Colors[ImGuiCol_Tab] = ImVec4(0.05f, 0.07f, 0.09f, 0.8f);
  style->Colors[ImGuiCol_TabHovered] = COL_TEAL;
  style->Colors[ImGuiCol_TabActive] = COL_CYAN;
  style->Colors[ImGuiCol_TabUnfocused] = ImVec4(0.05f, 0.07f, 0.09f, 0.8f);

  style->Colors[ImGuiCol_Header] = ImVec4(0.05f, 0.07f, 0.09f, 0.8f);
  style->Colors[ImGuiCol_HeaderHovered] = COL_TEAL;
  style->Colors[ImGuiCol_HeaderActive] = COL_CYAN;
}

void SynaptixUI::RenderWatermark() {
  ImGuiIO &io = ImGui::GetIO();

  // Text Content
  const char *txtTitle = "Protected by: Synaptix";
  const char *txtVersion = "Version: 1.0";

  // Positioning: Bottom Center
  ImGui::SetNextWindowPos(
      ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 28.0f),
      ImGuiCond_Always, ImVec2(0.5f, 0.5f));

  // Style: Glass Pill (Dark Semi-Transparent BG + Rounded Corners)
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.02f, 0.05f, 0.85f));
  ImGui::PushStyleColor(ImGuiCol_Border, COL_TEAL);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(15, 5));

  ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

  if (ImGui::Begin("Watermark", nullptr, flags)) {
    // Line 1: Caption (Bold + Cyan)
    float winWidth = ImGui::GetWindowSize().x;
    float textWidth1 = ImGui::CalcTextSize(txtTitle).x;
    ImGui::SetCursorPosX((winWidth - textWidth1) * 0.5f);

    TextWithShadow(txtTitle, COL_CYAN);

    // Line 2: Version (Teal)
    float textWidth2 = ImGui::CalcTextSize(txtVersion).x;
    ImGui::SetCursorPosX((winWidth - textWidth2) * 0.5f);

    TextWithShadow(txtVersion, COL_TEAL);
  }
  ImGui::End();

  ImGui::PopStyleVar(4);
  ImGui::PopStyleColor(2);
}

void SynaptixUI::RenderMenu() {
  ImGui::SetNextWindowSize(ImVec2(650, 450), ImGuiCond_FirstUseEver);

  // Begin Main Window
  if (ImGui::Begin("Synaptix Control Panel", nullptr,
                   ImGuiWindowFlags_NoCollapse)) {

    if (ImGui::BeginTabBar("SynaptixTabs")) {

      // Tab 1: General
      if (ImGui::BeginTabItem("General")) {
        ImGui::Text("Welcome to Synaptix Client.");
        ImGui::Separator();
        ImGui::Text("Status: Connected");

        ImGui::Spacing();

        // Example of the "Start" style button requested
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(0.05f, 0.07f, 0.09f, 0.8f));
        ImGui::PushStyleColor(ImGuiCol_Border, COL_TEAL);
        ImGui::PushStyleColor(ImGuiCol_Text, COL_CYAN);

        if (ImGui::Button("START BOT", ImVec2(120, 30))) {
          // Action
        }

        ImGui::PopStyleColor(3);

        ImGui::EndTabItem();
      }

      // Tab 2: Scripts
      if (ImGui::BeginTabItem("Scripts")) {
        static char scriptBuffer[1024] = "print('Hello from Synaptix')";
        ImGui::InputTextMultiline("##lua_edit", scriptBuffer,
                                  IM_ARRAYSIZE(scriptBuffer),
                                  ImVec2(-1.0f, 200.0f));

        if (ImGui::Button("Execute Script")) {
          // Hook to Lua
        }
        ImGui::EndTabItem();
      }

      // Tab 3: Settings
      if (ImGui::BeginTabItem("Settings")) {
        static bool bAutoLoot = true;
        static bool bNoDelay = false;

        ImGui::Checkbox("Auto Loot", &bAutoLoot);
        ImGui::Checkbox("No Skill Delay", &bNoDelay);
        ImGui::EndTabItem();
      }

      ImGui::EndTabBar();
    }
  }
  ImGui::End();
}

// Credits Data
std::vector<std::string> g_CreditsLines;
bool g_CreditsLoaded = false;

// ==========================================
// VISUAL FX DATA
// ==========================================
struct Particle {
  float x, y;
  float speed;
  float size;
  float alpha;
};

std::vector<Particle> g_Particles;
bool g_ParticlesInit = false;

// Animation reset tracking
bool g_WasInCreditsState = false; // Extern linkage for SynaptixClient.cpp
static float g_CreditsStartTime = 0.0f;

// Call this to reset animation state when entering credits
void ResetCreditsAnimation() {
  g_ParticlesInit = false;
  g_Particles.clear();
  g_CreditsStartTime = (float)ImGui::GetTime();
}

// Helper for random float
float GetRandomFloat(float min, float max) {
  return min + static_cast<float>(rand()) /
                   (static_cast<float>(RAND_MAX / (max - min)));
}

// Helper to parse Lua file (Basic String Extractor)
void ParseLuaCredits(const char *path) {
  FILE *f = nullptr;
  if (fopen_s(&f, path, "r") != 0) {
    return; // Silent fail if optional file missing
  }
  if (!f)
    return;

  char buffer[512];
  while (fgets(buffer, sizeof(buffer), f)) {
    std::string line = buffer;
    size_t firstQuote = line.find('\"');
    if (firstQuote != std::string::npos) {
      size_t secondQuote = line.find('\"', firstQuote + 1);
      if (secondQuote != std::string::npos) {
        std::string content =
            line.substr(firstQuote + 1, secondQuote - firstQuote - 1);
        std::vector<std::string> parts;
        parts.push_back(content);

        size_t nextStart = secondQuote + 1;
        while (true) {
          size_t q1 = line.find('\"', nextStart);
          if (q1 == std::string::npos)
            break;
          size_t q2 = line.find('\"', q1 + 1);
          if (q2 == std::string::npos)
            break;
          parts.push_back(line.substr(q1 + 1, q2 - q1 - 1));
          nextStart = q2 + 1;
        }

        if (parts.size() == 2) {
          std::string p1 = parts[0];
          std::string p2 = parts[1];
          if (p1.size() > 2 && p1[1] == '1' && p2.size() > 2 && p2[1] == '0') {
            g_CreditsLines.push_back(p1 + "|" + p2);
          } else {
            g_CreditsLines.push_back(p1);
            g_CreditsLines.push_back(p2);
          }
        } else {
          for (const auto &p : parts)
            g_CreditsLines.push_back(p);
        }
      }
    }
  }
  fclose(f);
}

// [NETWORK MODE]
// Credits are loaded exclusively via Mod_Credits.cpp (Network Packet)
// Local file loading is disabled for security and consistency.
void LoadCreditsFile() {
  if (g_CreditsLoaded)
    return;

  // Fallback: If network failed, show "Waiting..."
  if (g_CreditsLines.empty()) {
    // Do nothing. Wait for packet.
  }

  // Do NOT set g_CreditsLoaded = true here, let the Packet Handler do it.
  // Actually, SynaptixUI uses g_CreditsLines directly.
  // Mod_Credits.cpp populates Mods::GameCredits::creditData.
  // Wait, SynaptixUI.cpp uses g_CreditsLines, but Mod_Credits uses creditData.
  // They are separate vectors!

  // CRITICAL FIX: SynaptixUI.cpp is the OLD/LEGACY renderer?
  // Mod_Credits.cpp has its OWN Render() function (ImGui).

  // If D3DHooks calls Mods::GameCredits::Render(), then SynaptixUI.cpp is
  // UNUSED? I need to start verification.
}

void SynaptixUI::ClearCredits() {
  g_CreditsLines.clear();
  g_CreditsLoaded = false;
  g_WasInCreditsState = false;
}

void SynaptixUI::RenderCredits() {
  ImGuiIO &io = ImGui::GetIO();

  // RESET ANIMATION when first entering credits state
  // This makes animation restart each time user enters credits
  if (!g_WasInCreditsState) {
    ResetCreditsAnimation();
    g_WasInCreditsState = true;
  }

  if (!g_CreditsLoaded) {
    LoadCreditsFile();
  }

  // 1. Setup Window Fullscreen
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);

  // Background base (Deep Dark Teal/Black) -> OPAQUE to hide Native UI
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

  ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoBringToFrontOnFocus;

  if (ImGui::Begin("SynaptixCredits", nullptr, flags)) {
    ImDrawList *draw_list = ImGui::GetWindowDrawList();
    float centerX = io.DisplaySize.x * 0.5f;
    // Use RELATIVE time from when credits started (for proper animation reset)
    float time = (float)ImGui::GetTime() - g_CreditsStartTime;

    // ============================================================
    // [UPGRADE 1] DYNAMIC BACKGROUND & PULSE (Now Semi-Transparent)
    // ============================================================
    // Alpha reduced to ~100-200 to let RF background show through
    float pulse = (sin(time * 0.5f) + 1.0f) * 0.5f; // 0.0 to 1.0

    // Center: More transparent (Alpha ~100)
    ImU32 bgCenterColor =
        IM_COL32(0, 40 + (int)(20 * pulse), 50 + (int)(30 * pulse), 100);
    // Edge: Darker but visual (Alpha ~200)
    ImU32 bgEdgeColor = IM_COL32(5, 5, 10, 200);

    // Radial Gradient manually (using RectFilledMultiColor as large Vignette)
    draw_list->AddRectFilledMultiColor(ImVec2(0, 0), io.DisplaySize,
                                       bgEdgeColor, bgEdgeColor, bgEdgeColor,
                                       bgEdgeColor);

    // Large Glow in center back layer (Very subtle)
    draw_list->AddCircleFilled(
        ImVec2(centerX, io.DisplaySize.y * 0.5f), io.DisplaySize.y * 0.6f,
        IM_COL32(0, 169, 157, 10) // Faint Teal, very transparent
    );

    // ============================================================
    // [UPGRADE 2] "DIGITAL NEURAL FLOW" PARTICLES
    // ============================================================

    // Init Particles once
    if (!g_ParticlesInit) {
      for (int i = 0; i < 100; i++) { // Particle count
        Particle p;
        p.x = GetRandomFloat(0, io.DisplaySize.x);
        p.y = GetRandomFloat(0, io.DisplaySize.y);
        p.speed = GetRandomFloat(10.0f, 50.0f); // Variable speed
        p.size = GetRandomFloat(1.0f, 3.0f);    // Variable size
        p.alpha = GetRandomFloat(0.1f, 0.5f);   // Variable alpha
        g_Particles.push_back(p);
      }
      g_ParticlesInit = true;
    }

    // Render & Update Particles
    for (auto &p : g_Particles) {
      // Update pos (move up)
      p.y -= p.speed * io.DeltaTime;

      // Reset if out of screen top
      if (p.y < -10) {
        p.y = io.DisplaySize.y + 10;
        p.x = GetRandomFloat(0, io.DisplaySize.x);
      }

      // Particle Color (Cyan/Teal) with dynamic Alpha
      // Flicker effect based on pos
      float flicker = (sin(time * 2.0f + p.x) + 1.0f) * 0.5f;
      ImU32 pColor =
          IM_COL32(0, 255, 255, (int)(255 * p.alpha * (0.5f + 0.5f * flicker)));

      draw_list->AddCircleFilled(ImVec2(p.x, p.y), p.size, pColor);
    }

    // ============================================================
    // 4. AUTO SCROLL TEXT
    // ============================================================
    float scrollSpeed = 50.0f;
    float lineHeight = 40.0f;
    float totalHeight = io.DisplaySize.y + (g_CreditsLines.size() * lineHeight);
    float scrollOffset = fmodf(time * scrollSpeed, totalHeight);
    float startY = io.DisplaySize.y - scrollOffset;

    for (size_t i = 0; i < g_CreditsLines.size(); i++) {
      std::string line = g_CreditsLines[i];
      if (line.empty())
        continue;

      int type = 0;
      if (line.size() > 2 && line[0] == '#') {
        type = line[1] - '0';
        line = line.substr(2);
      }

      std::string role = "";
      std::string name = "";
      size_t sepPos = line.find('|');
      if (sepPos != std::string::npos) {
        role = line.substr(0, sepPos);
        name = line.substr(sepPos + 1);
        if (name.size() > 2 && name[0] == '#')
          name = name.substr(2);
      } else {
        role = line;
      }

      float lineY = startY + (i * lineHeight);

      // Visibility optimization
      if (lineY > -100 && lineY < io.DisplaySize.y + 100) {
        if (type == 3) { // MAIN HEADER
          ImGui::SetWindowFontScale(2.5f);
          float textW = ImGui::CalcTextSize(role.c_str()).x;

          // Header Shadow Text Effect
          ImGui::SetCursorPos(ImVec2(centerX - (textW * 0.5f) + 2, lineY + 2));
          ImGui::TextColored(ImVec4(0, 0, 0, 0.5f), "%s", role.c_str());

          ImGui::SetCursorPos(ImVec2(centerX - (textW * 0.5f), lineY));
          ImGui::TextColored(COL_TEAL, "%s", role.c_str());

          // Glowing Underline
          float lineYBottom = lineY + 35.0f;
          draw_list->AddLine(ImVec2(centerX - 100, lineYBottom),
                             ImVec2(centerX + 100, lineYBottom),
                             IM_COL32(0, 255, 255, 255), 2.0f);
          // Line Glow edges
          draw_list->AddLine(ImVec2(centerX - 120, lineYBottom),
                             ImVec2(centerX + 120, lineYBottom),
                             IM_COL32(0, 255, 255, 50), 4.0f);

          ImGui::SetWindowFontScale(1.0f);
        } else if (type == 2) { // SUB HEADER
          ImGui::SetWindowFontScale(1.8f);
          float textW = ImGui::CalcTextSize(role.c_str()).x;
          ImGui::SetCursorPos(ImVec2(centerX - (textW * 0.5f), lineY));
          ImGui::TextColored(COL_CYAN, "%s", role.c_str());
          ImGui::SetWindowFontScale(1.0f);
        } else if (!name.empty()) { // SPLIT ROLE | NAME
          ImVec4 colorRole = ImVec4(0.6f, 0.7f, 0.8f, 0.8f);
          ImGui::SetWindowFontScale(1.2f);

          float roleW = ImGui::CalcTextSize(role.c_str()).x;
          ImGui::SetCursorPos(ImVec2(centerX - roleW - 20, lineY));
          ImGui::TextColored(colorRole, "%s", role.c_str());

          ImGui::SetCursorPos(ImVec2(centerX + 20, lineY));
          ImGui::TextColored(ImVec4(1, 1, 1, 1), "%s", name.c_str());
          ImGui::SetWindowFontScale(1.0f);
        } else { // STANDARD TEXT
          ImGui::SetWindowFontScale(1.2f);
          float textW = ImGui::CalcTextSize(role.c_str()).x;
          ImGui::SetCursorPos(ImVec2(centerX - (textW * 0.5f), lineY));
          ImGui::TextColored(ImVec4(1, 1, 1, 1), "%s", role.c_str());
          ImGui::SetWindowFontScale(1.0f);
        }
      }
    }

    // ============================================================
    // 5. HOLOGRAM FADE MASKS (Smoother)
    // ============================================================
    // Top Fade
    draw_list->AddRectFilledMultiColor(
        ImVec2(0, 0), ImVec2(io.DisplaySize.x, 150), IM_COL32(3, 5, 8, 255),
        IM_COL32(3, 5, 8, 255), IM_COL32(3, 5, 8, 0), IM_COL32(3, 5, 8, 0));
    // Bottom Fade
    draw_list->AddRectFilledMultiColor(
        ImVec2(0, io.DisplaySize.y - 150),
        ImVec2(io.DisplaySize.x, io.DisplaySize.y), IM_COL32(3, 5, 8, 0),
        IM_COL32(3, 5, 8, 0), IM_COL32(3, 5, 8, 255), IM_COL32(3, 5, 8, 255));
  }
  ImGui::End();

  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}
