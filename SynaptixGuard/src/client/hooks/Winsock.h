#pragma once
#include <winsock2.h>

namespace Hooks {
namespace Winsock {
extern bool g_bHandshakeSent; // Flag to ensure single send
void Init();
void Shutdown(bool waitForThread = true);
void ApplyClientSocketBdpTuning(SOCKET s);
bool EnqueueGameSend(const void* data, int len);
} // namespace Winsock
} // namespace Hooks
