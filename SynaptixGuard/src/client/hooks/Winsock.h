#pragma once

namespace Hooks {
namespace Winsock {
extern bool g_bHandshakeSent; // Flag to ensure single send
void Init();
} // namespace Winsock
} // namespace Hooks
