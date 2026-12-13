#pragma once

#include <string>
#include <vector>

struct ImFont;
namespace Mods {
namespace GameCredits {

struct CreditEntry {
  std::string role;
  std::string name;
  float roleScale; // 3.0f, 2.0f, etc.
  float nameScale;
  unsigned int rColor; // 0xAABBGGRR (or similar)
  unsigned int nColor;
};

void BindTitleFont(ImFont *font);                  // Cinzel for the Ether design
void Init();                                       // Install Hook
void Render();                                     // Holographic UI
bool IsOpen();                                     // True while Credits overlay is active
void SendRequest();                                // Request Data from Server
void AddEntry(const char *role, const char *name); // Called by Network
void ParsePacket(char *buf, int len);              // Parse Opcode 0xFFFC
} // namespace GameCredits
} // namespace Mods
