#pragma once
#include "core/Globals.h"

namespace Hooks {
namespace Input {
void Init(); // [NEW] Initialization function
LRESULT __stdcall hkWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
} // namespace Input
} // namespace Hooks
