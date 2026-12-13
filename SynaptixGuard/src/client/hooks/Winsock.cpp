#define _CRT_SECURE_NO_WARNINGS
#include "hooks/Winsock.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include "net/ModSyncClient.h"
#include "mods/GameCredits.h"
#include "mods/MountSystem.h"
#include "MinHook.h"
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>


// winsock2.h and ws2tcpip.h are in Globals.h

namespace Hooks {
namespace Winsock {

// -------------------------------------------------------------
// GLOBALS & TYPEDEFS
// -------------------------------------------------------------
bool g_bHandshakeSent = false;
std::vector<SOCKET> g_AuthenticatedSockets; // Track sockets we've handshaked
static std::mutex g_AuthSocketsMutex;

// Helper: Check if socket is authenticated
bool IsAuthenticated(SOCKET s) {
  std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
  auto it = std::find(g_AuthenticatedSockets.begin(),
                      g_AuthenticatedSockets.end(), s);
  return it != g_AuthenticatedSockets.end();
}

// Types
typedef int(WSAAPI *t_connect)(SOCKET, const struct sockaddr *, int);
typedef int(WSAAPI *t_recv)(SOCKET, char *, int, int);
typedef int(WSAAPI *t_send)(SOCKET, const char *, int, int);
typedef int(WSAAPI *t_WSARecv)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD,
                               LPWSAOVERLAPPED,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int(WSAAPI *t_WSASend)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD,
                               LPWSAOVERLAPPED,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int(WSAAPI *t_closesocket)(SOCKET);
typedef int(WSAAPI *t_WSAConnect)(SOCKET, const struct sockaddr *, int,
                                  LPWSABUF, LPWSABUF, LPQOS, LPQOS);

// Originals (Initialized to nullptr)
t_connect fpConnect = nullptr;
t_recv fpRecv = nullptr;
t_send fpSend = nullptr;
t_WSARecv fpWSARecv = nullptr;
t_WSASend fpWSASend = nullptr;
t_closesocket fpClosesocket = nullptr;
t_WSAConnect fpWSAConnect = nullptr;

// [SYNAPTIX TUNNEL] Packet Structure
#pragma pack(push, 1)
struct SynaptixPacketHeader {
  DWORD Magic;    // 0x53594E ('SYN')
  WORD CommandID; // 0x01: Credit, 0x02: Guard, 0x03: Lua
  DWORD PayloadSize;
};
#pragma pack(pop)

// Forward Declarations
void ProcessBuffer(SOCKET s, char *buf, int &len);

// -------------------------------------------------------------
// HELPERS
// -------------------------------------------------------------

// Helper to Process Buffer (Synaptix Tunnel Implementation)
// Helper to Process Buffer (Synaptix Tunnel Implementation)
void ProcessBuffer(SOCKET s, char *buf, int &len) {
  // SAFETY CHECK: Are we in Character Creation (State 16/17)?
  // If so, we operate in "Native Mode" -> No new handshakes, but STILL FILTER
  // packets.
  bool bNativeMode = false;
  int *pGameState = (int *)0x00FEF950;
  if (pGameState && !IsBadReadPtr(pGameState, 4)) {
    int state = *pGameState;
    if (state == 16 || state == 17) {
      bNativeMode = true;
    }
  }

  // [SMART AUTO-CAPTURE & MULTI-SOCKET AUTH]
  // Only authenticate if NOT in Native Mode (or if already authed)
  if (!IsAuthenticated(s) && !bNativeMode) {
    struct sockaddr_in name;
    int namelen = sizeof(name);
    if (getpeername(s, (struct sockaddr *)&name, &namelen) == 0) {
      int port = ntohs(name.sin_port);
      bool bIsLogin = (port == 10001);
      bool bIsZone = (port >= 27000 && port <= 29000);

      if (bIsLogin || bIsZone) {
        {
          std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
          if (std::find(g_AuthenticatedSockets.begin(),
                        g_AuthenticatedSockets.end(), s) ==
              g_AuthenticatedSockets.end()) {
            g_AuthenticatedSockets.push_back(s);
          }
        }

        if (bIsZone)
          g_GameSocket = s;
      }
    }
  }

  // Process Buffer (Valid Game Socket Only)
  if (s != g_GameSocket)
    return;

  if (len < 8)
    return;

  // FORCE HANDSHAKE (DISABLED for Parallel Auth)
  /*
  if (!g_bHandshakeSent && g_GameSocket == s) {
    char pkt[8];
    *(unsigned short *)pkt = 8;
    *(unsigned short *)(pkt + 2) = 0xFFFE; // NYX Legacy Header
    memcpy(pkt + 4, "NYX", 4);

    if (fpSend)
      fpSend(g_GameSocket, pkt, 8, 0);
    else
      send(g_GameSocket, pkt, 8, 0);

    g_bHandshakeSent = true;
  }
  */

  // BRUTE FORCE SCAN for NYX Signature
  // Signature: 08 00 FE FF 4E 59 58 00 (Length 8)

  for (int i = 0; i <= len - 8; ++i) {
    if (buf[i] == 0x08 && buf[i + 1] == 0x00 &&
        (unsigned char)buf[i + 2] == 0xFE &&
        (unsigned char)buf[i + 3] == 0xFF && buf[i + 4] == 'N' &&
        buf[i + 5] == 'Y' && buf[i + 6] == 'X') {

      // Ensure 4th byte is 0x00 (from memcpy string termination)
      if (buf[i + 7] == 0x00) {
        // Found NYX!
        g_bHookVerified = true;

        // Update socket if matched (redundant with Smart Capture but safe)
        if (g_GameSocket != s && g_GameSocket == INVALID_SOCKET)
          g_GameSocket = s;

        // REMOVE IT
        int remaining = len - (i + 8);
        if (remaining > 0) {
          memmove(buf + i, buf + i + 8, remaining);
        }
        len -= 8;

        i--;
        continue;
      }
    }
  }
}

// -------------------------------------------------------------
// HOOKS
// -------------------------------------------------------------

int WSAAPI HookedConnect(SOCKET s, const struct sockaddr *name, int namelen) {
  if (name != nullptr && namelen >= static_cast<int>(sizeof(sockaddr_in)) &&
      name->sa_family == AF_INET) {
    struct sockaddr_in *sin = (struct sockaddr_in *)name;
    int port = ntohs(sin->sin_port);

    // RF Online Server Filter (Zone + Login)
    // - Zone Server: 27000-29000
    // - Login Server: 10001
    // We STRICTLY exclude 80/443 (Web/CashShop) to avoid lag.
    if ((port >= 27000 && port <= 29000) || port == 10001) {

      // Send Handshake Immediately (DISABLED)
      /*
      char pkt[8];
      *(unsigned short *)pkt = 8;
      *(unsigned short *)(pkt + 2) = 0xFFFE;
      memcpy(pkt + 4, "NYX", 4);
      if (fpSend)
        fpSend(s, pkt, 8, 0); // Use original send
      else
        send(s, pkt, 8, 0);
      */

      {
        std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
        if (std::find(g_AuthenticatedSockets.begin(),
                      g_AuthenticatedSockets.end(), s) ==
            g_AuthenticatedSockets.end()) {
          g_AuthenticatedSockets.push_back(s);
        }
      }

      // Only Capture "Zone" as the Main Game Socket (for Features like Credits)
      // Login Server (10001) is temporary and doesn't need features.
      if (port >= 27000 && port <= 29000) {
        g_GameSocket = s;
        // Reset legacy flags if overwriting
        g_bHookVerified = false;
        g_bHandshakeSent = true;
      }
    }
  }

  return fpConnect(s, name, namelen);
}

int WSAAPI HookedRecv(SOCKET s, char *buf, int len, int flags) {
  // 1. Call Original Recv
  int result = fpRecv(s, buf, len, flags);

  // 2. If Error or Disconnect, return immediately
  if (result <= 0)
    return result;

  // 3. Process Buffer & Swallow Custom Packets
  int modifiedLen = result;

  // ALWAYS call ProcessBuffer to allow Smart Capture to invoke
  ProcessBuffer(s, buf, modifiedLen);

  // 4. Return WSAEWOULDBLOCK if fully consumed
  if (modifiedLen == 0) {
    // RECURSIVE FETCH STRATEGY
    // If we swallowed the packet, we must try to read AGAIN immediately.
    // Why? Because if the OS signaled FD_READ, it expects us to read.
    // If we return WOULDBLOCK without draining the real queue, we might
    // stave off the next packet (e.g. Login Response) which is waiting.

    // Core::Log("[NET] Packet Swallowed. Retrying Recv...");
    return HookedRecv(s, buf, len, flags);
  }

  return modifiedLen;
}

int WSAAPI HookedWSAConnect(SOCKET s, const struct sockaddr *name, int namelen,
                            LPWSABUF lpCallerData, LPWSABUF lpCalleeData,
                            LPQOS lpSQOS, LPQOS lpGQOS) {
  if (name != nullptr && namelen >= static_cast<int>(sizeof(sockaddr_in)) &&
      name->sa_family == AF_INET) {
    struct sockaddr_in *sin = (struct sockaddr_in *)name;
    int port = ntohs(sin->sin_port);

    if ((port >= 27000 && port <= 29000) || port == 10001) {

      // Send Handshake Immediately (DISABLED)
      /*
      char pkt[8];
      *(unsigned short *)pkt = 8;
      *(unsigned short *)(pkt + 2) = 0xFFFE;
      memcpy(pkt + 4, "NYX", 4);
      if (fpSend)
        fpSend(s, pkt, 8, 0);
      */

      {
        std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
        if (std::find(g_AuthenticatedSockets.begin(),
                      g_AuthenticatedSockets.end(), s) ==
            g_AuthenticatedSockets.end()) {
          g_AuthenticatedSockets.push_back(s);
        }
      }

      if (port >= 27000 && port <= 29000) {
        g_GameSocket = s;
      }
    }
  }

  return fpWSAConnect(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS,
                      lpGQOS);
}

int WSAAPI HookedWSARecv(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesRecvd, LPDWORD lpFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {

  // Call original
  int result = fpWSARecv(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd,
                         lpFlags, lpOverlapped, lpCompletionRoutine);

  // If completed synchronously
  if (result == 0 && lpNumberOfBytesRecvd && *lpNumberOfBytesRecvd > 0) {
    int totalBytes = *lpNumberOfBytesRecvd;
    int totalConsumed = 0;

    for (DWORD i = 0; i < dwBufferCount; i++) {
      if (totalBytes <= 0)
        break;

      int bytesInThisBuf = (totalBytes < (int)lpBuffers[i].len)
                               ? totalBytes
                               : (int)lpBuffers[i].len;
      if (bytesInThisBuf > 0) {
        int modifiedLen = bytesInThisBuf;
        ProcessBuffer(s, lpBuffers[i].buf, modifiedLen);
        totalConsumed += (bytesInThisBuf - modifiedLen);
      }
      totalBytes -= bytesInThisBuf;
    }

    if (totalConsumed > 0) {
      *lpNumberOfBytesRecvd -= totalConsumed;

      // CRITICAL FIX: If we consumed everything, DO NOT return 0 (Closed
      // Connection). We must retry the receive operation to get valid data for
      // the game.
      if (*lpNumberOfBytesRecvd == 0) {
        // Recursive retry (swallows the packet completely from Game Engine
        // perspective)
        return HookedWSARecv(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd,
                             lpFlags, lpOverlapped, lpCompletionRoutine);
      }
    }
  }

  return result;
}

int WSAAPI HookedWSASend(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesSent, DWORD dwFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {
  return fpWSASend(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags,
                   lpOverlapped, lpCompletionRoutine);
}

int WSAAPI HookedClosesocket(SOCKET s) {
  if (s == g_GameSocket) {
    g_GameSocket = INVALID_SOCKET;
    g_bHookVerified = false;
  }
  // Remove from auth list
  {
    std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
    auto it = std::find(g_AuthenticatedSockets.begin(),
                        g_AuthenticatedSockets.end(), s);
    if (it != g_AuthenticatedSockets.end()) {
      g_AuthenticatedSockets.erase(it);
    }
  }
  return fpClosesocket(s);
}

void Init() {
  HMODULE hWs2 = LoadLibraryA("ws2_32.dll");
  if (hWs2) {
    MH_CreateHookApi(L"ws2_32.dll", "connect", &HookedConnect,
                     (LPVOID *)&fpConnect);
    MH_CreateHookApi(L"ws2_32.dll", "WSAConnect", &HookedWSAConnect,
                     (LPVOID *)&fpWSAConnect);
    MH_CreateHookApi(L"ws2_32.dll", "closesocket", &HookedClosesocket,
                     (LPVOID *)&fpClosesocket);

    MH_EnableHook(MH_ALL_HOOKS);
    // Core::Log("[Winsock] Safe socket tracking hooks initialized.");
  }
}

} // namespace Winsock
} // namespace Hooks
