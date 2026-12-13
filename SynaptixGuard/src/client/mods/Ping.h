#pragma once
#include "core/Globals.h"

#include <windows.h>

namespace Mods {
namespace Ping {

void Init();
void Update();                 // Logic Loop (Send Ping)
void Render();                 // ImGui Draw
void OnPong(DWORD serverTime); // Callback from Network
bool IsBadgeRendered();

extern int g_CurrentPing;

} // namespace Ping
} // namespace Mods
