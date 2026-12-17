#define _CRT_SECURE_NO_WARNINGS
#include "hooks/Winsock.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "net/ModSyncClient.h"
#include "mods/GameCredits.h"
#include "mods/MountSystem.h"
#include "MinHook.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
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

// Optional observer hooks for in-process client transport bridges (e.g. AutoReconnect).
// All pointers default to nullptr -> zero behaviour change when disabled.
namespace {
using RedirectConnectFn = bool (*)(SOCKET s, const struct sockaddr_in *origDst,
                                   struct sockaddr_in *outLoopbackDst);
using NotifyConnectResultFn = void (*)(SOCKET s,
                                       const struct sockaddr_in *origDst,
                                       int connectRet, int lastError);
using NotifyCloseSocketFn = void (*)(SOCKET s);

std::atomic<RedirectConnectFn> g_RedirectConnect{nullptr};
std::atomic<NotifyConnectResultFn> g_NotifyConnectResult{nullptr};
std::atomic<NotifyCloseSocketFn> g_NotifyCloseSocket{nullptr};
thread_local int t_BridgeBypassDepth = 0;
} // namespace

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
// BDP TUNING & NON-BLOCKING GAME SEND QUEUE
// -------------------------------------------------------------
static std::mutex s_SendQueueMutex;
static std::condition_variable s_SendQueueCv;
static std::deque<std::vector<uint8_t>> s_SendQueue;
static std::thread s_SendThread;
static std::atomic<bool> s_SenderRunning{false};
static std::atomic<bool> s_SenderStop{false};

void ApplyClientSocketBdpTuning(SOCKET s) {
  if (s == INVALID_SOCKET || s == 0 || s == static_cast<SOCKET>(-1))
    return;
  BOOL noDelay = TRUE;
  ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
               reinterpret_cast<const char *>(&noDelay), sizeof(noDelay));
  int rcvBuf = 512 * 1024;
  int sndBuf = 256 * 1024;
  ::setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&rcvBuf),
               sizeof(rcvBuf));
  ::setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char *>(&sndBuf),
               sizeof(sndBuf));
}

static void GameSenderLoop() {
  for (;;) {
    std::vector<uint8_t> pkt;
    {
      std::unique_lock<std::mutex> lock(s_SendQueueMutex);
      s_SendQueueCv.wait(lock, []() {
        return s_SenderStop.load(std::memory_order_acquire) ||
               !s_SendQueue.empty();
      });
      if (s_SenderStop.load(std::memory_order_acquire) && s_SendQueue.empty())
        break;
      pkt = std::move(s_SendQueue.front());
      s_SendQueue.pop_front();
    }
    const SOCKET sock = g_GameSocket.load(std::memory_order_acquire);
    if (sock != INVALID_SOCKET && sock != 0 &&
        sock != static_cast<SOCKET>(-1) && !pkt.empty()) {
      if (fpSend) {
        fpSend(sock, reinterpret_cast<const char *>(pkt.data()),
               static_cast<int>(pkt.size()), 0);
      } else {
        ::send(sock, reinterpret_cast<const char *>(pkt.data()),
               static_cast<int>(pkt.size()), 0);
      }
    }
  }
}

static void EnsureSenderThreadStarted() {
  bool expected = false;
  if (s_SenderRunning.compare_exchange_strong(expected, true,
                                              std::memory_order_acq_rel)) {
    s_SenderStop.store(false, std::memory_order_release);
    s_SendThread = std::thread(GameSenderLoop);
  }
}

bool EnqueueGameSend(const void *data, int len) {
  if (!data || len <= 0 || len > 4096)
    return false;
  const SOCKET sock = g_GameSocket.load(std::memory_order_acquire);
  if (sock == INVALID_SOCKET || sock == 0 || sock == static_cast<SOCKET>(-1))
    return false;
  EnsureSenderThreadStarted();
  {
    std::lock_guard<std::mutex> lock(s_SendQueueMutex);
    if (s_SendQueue.size() >= 64)
      s_SendQueue.pop_front();
    const auto *bytes = static_cast<const uint8_t *>(data);
    s_SendQueue.emplace_back(bytes, bytes + len);
  }
  s_SendQueueCv.notify_one();
  return true;
}

void Shutdown(bool waitForThread) {
  g_RedirectConnect.store(nullptr, std::memory_order_release);
  g_NotifyConnectResult.store(nullptr, std::memory_order_release);
  g_NotifyCloseSocket.store(nullptr, std::memory_order_release);
  s_SenderStop.store(true, std::memory_order_release);
  s_SendQueueCv.notify_all();
  if (s_SendThread.joinable()) {
    if (waitForThread)
      s_SendThread.join();
    else
      s_SendThread.detach();
  }
  s_SenderRunning.store(false, std::memory_order_release);
}

// -------------------------------------------------------------
// HELPERS
// -------------------------------------------------------------

// Helper to Process Buffer (Synaptix Tunnel Implementation)
void ProcessBuffer(SOCKET s, char *buf, int &len) {
  // SAFETY CHECK: Are we in Character Creation (State 16/17)?
  // If so, we operate in "Native Mode" -> No new handshakes, but STILL FILTER
  // packets.
  bool bNativeMode = false;
  int *pGameState = (int *)0x00FEF950;
  if (pGameState && !SafeRead::IsBad(pGameState, 4)) {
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
        ApplyClientSocketBdpTuning(s);
        {
          std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
          if (std::find(g_AuthenticatedSockets.begin(),
                        g_AuthenticatedSockets.end(), s) ==
              g_AuthenticatedSockets.end()) {
            g_AuthenticatedSockets.push_back(s);
          }
        }

        if (bIsZone)
          g_GameSocket.store(s, std::memory_order_release);
      }
    }
  }

  // Process Buffer (Valid Game Socket Only)
  if (s != g_GameSocket.load(std::memory_order_acquire))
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
        SOCKET expectedInvalid = INVALID_SOCKET;
        g_GameSocket.compare_exchange_strong(expectedInvalid, s,
                                             std::memory_order_acq_rel);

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
  if (t_BridgeBypassDepth > 0) {
    return fpConnect(s, name, namelen);
  }
  struct sockaddr_in loopbackDst{};
  struct sockaddr_in origDstCopy{};
  bool redirected = false;
  if (name != nullptr && namelen >= static_cast<int>(sizeof(sockaddr_in)) &&
      name->sa_family == AF_INET) {
    const struct sockaddr_in *sin =
        reinterpret_cast<const struct sockaddr_in *>(name);
    origDstCopy = *sin;
    int port = ntohs(sin->sin_port);

    // RF Online Server Filter (Zone + Login)
    // - Zone Server: 27000-29000
    // - Login Server: 10001
    // We STRICTLY exclude 80/443 (Web/CashShop) to avoid lag.
    if ((port >= 27000 && port <= 29000) || port == 10001) {
      ApplyClientSocketBdpTuning(s);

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
        g_GameSocket.store(s, std::memory_order_release);
        // Reset legacy flags if overwriting
        g_bHookVerified = false;
        g_bHandshakeSent = true;
      }
    }

    if (auto fn = g_RedirectConnect.load(std::memory_order_acquire)) {
      redirected = fn(s, &origDstCopy, &loopbackDst);
    }
  }

  if (redirected) {
    const int ret = fpConnect(s, reinterpret_cast<const struct sockaddr *>(&loopbackDst),
                              sizeof(loopbackDst));
    const int err = WSAGetLastError();
    if (auto cb = g_NotifyConnectResult.load(std::memory_order_acquire)) {
      cb(s, &origDstCopy, ret, err);
    }
    WSASetLastError(err);
    return ret;
  }

  return fpConnect(s, name, namelen);
}

int WSAAPI HookedRecv(SOCKET s, char *buf, int len, int flags) {
  constexpr int kMaxSwallowRetries = 16;
  for (int attempt = 0; attempt < kMaxSwallowRetries; ++attempt) {
    int result = fpRecv(s, buf, len, flags);
    if (result <= 0)
      return result;

    int modifiedLen = result;
    ProcessBuffer(s, buf, modifiedLen);
    if (modifiedLen > 0)
      return modifiedLen;
  }

  WSASetLastError(WSAEWOULDBLOCK);
  return SOCKET_ERROR;
}

int WSAAPI HookedWSAConnect(SOCKET s, const struct sockaddr *name, int namelen,
                            LPWSABUF lpCallerData, LPWSABUF lpCalleeData,
                            LPQOS lpSQOS, LPQOS lpGQOS) {
  if (t_BridgeBypassDepth > 0) {
    return fpWSAConnect(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS,
                        lpGQOS);
  }
  struct sockaddr_in loopbackDst{};
  struct sockaddr_in origDstCopy{};
  bool redirected = false;
  if (name != nullptr && namelen >= static_cast<int>(sizeof(sockaddr_in)) &&
      name->sa_family == AF_INET) {
    const struct sockaddr_in *sin =
        reinterpret_cast<const struct sockaddr_in *>(name);
    origDstCopy = *sin;
    int port = ntohs(sin->sin_port);

    if ((port >= 27000 && port <= 29000) || port == 10001) {
      ApplyClientSocketBdpTuning(s);

      {
        std::lock_guard<std::mutex> lock(g_AuthSocketsMutex);
        if (std::find(g_AuthenticatedSockets.begin(),
                      g_AuthenticatedSockets.end(), s) ==
            g_AuthenticatedSockets.end()) {
          g_AuthenticatedSockets.push_back(s);
        }
      }

      if (port >= 27000 && port <= 29000) {
        g_GameSocket.store(s, std::memory_order_release);
      }
    }

    if (auto fn = g_RedirectConnect.load(std::memory_order_acquire)) {
      redirected = fn(s, &origDstCopy, &loopbackDst);
    }
  }

  if (redirected) {
    const int ret = fpWSAConnect(
        s, reinterpret_cast<const struct sockaddr *>(&loopbackDst),
        sizeof(loopbackDst), lpCallerData, lpCalleeData, lpSQOS, lpGQOS);
    const int err = WSAGetLastError();
    if (auto cb = g_NotifyConnectResult.load(std::memory_order_acquire)) {
      cb(s, &origDstCopy, ret, err);
    }
    WSASetLastError(err);
    return ret;
  }

  return fpWSAConnect(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS,
                      lpGQOS);
}

int WSAAPI HookedWSARecv(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesRecvd, LPDWORD lpFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {
  constexpr int kMaxSwallowRetries = 16;
  for (int attempt = 0; attempt < kMaxSwallowRetries; ++attempt) {
    int result = fpWSARecv(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd,
                           lpFlags, lpOverlapped, lpCompletionRoutine);
    if (result != 0 || !lpNumberOfBytesRecvd || *lpNumberOfBytesRecvd == 0)
      return result;

    int totalBytes = static_cast<int>(*lpNumberOfBytesRecvd);
    int totalConsumed = 0;

    for (DWORD i = 0; i < dwBufferCount; ++i) {
      if (totalBytes <= 0)
        break;

      int bytesInThisBuf = (totalBytes < static_cast<int>(lpBuffers[i].len))
                               ? totalBytes
                               : static_cast<int>(lpBuffers[i].len);
      if (bytesInThisBuf > 0) {
        int modifiedLen = bytesInThisBuf;
        ProcessBuffer(s, lpBuffers[i].buf, modifiedLen);
        totalConsumed += (bytesInThisBuf - modifiedLen);
      }
      totalBytes -= bytesInThisBuf;
    }

    if (totalConsumed == 0)
      return result;

    *lpNumberOfBytesRecvd -= static_cast<DWORD>(totalConsumed);
    if (*lpNumberOfBytesRecvd > 0)
      return result;

    // Overlapped async completions cannot be retried synchronously in a loop.
    if (lpOverlapped != nullptr)
      return result;
  }

  if (lpNumberOfBytesRecvd)
    *lpNumberOfBytesRecvd = 0;
  WSASetLastError(WSAEWOULDBLOCK);
  return SOCKET_ERROR;
}

int WSAAPI HookedWSASend(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesSent, DWORD dwFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {
  return fpWSASend(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags,
                   lpOverlapped, lpCompletionRoutine);
}

int WSAAPI HookedClosesocket(SOCKET s) {
  if (t_BridgeBypassDepth > 0) {
    return fpClosesocket(s);
  }
  if (auto cb = g_NotifyCloseSocket.load(std::memory_order_acquire)) {
    cb(s);
  }
  if (s == g_GameSocket.load(std::memory_order_acquire)) {
    g_GameSocket.store(INVALID_SOCKET, std::memory_order_release);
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

namespace WinsockBridge {

void SetRedirectConnectObserver(
    bool (*fn)(SOCKET s, const struct sockaddr_in *origDst,
               struct sockaddr_in *outLoopbackDst)) {
  Winsock::g_RedirectConnect.store(fn, std::memory_order_release);
}

void SetNotifyConnectResultObserver(
    void (*fn)(SOCKET s, const struct sockaddr_in *origDst, int connectRet,
               int lastError)) {
  Winsock::g_NotifyConnectResult.store(fn, std::memory_order_release);
}

void SetNotifyCloseSocketObserver(void (*fn)(SOCKET s)) {
  Winsock::g_NotifyCloseSocket.store(fn, std::memory_order_release);
}

void BeginBridgeBypass() { ++Winsock::t_BridgeBypassDepth; }
void EndBridgeBypass() {
  if (Winsock::t_BridgeBypassDepth > 0)
    --Winsock::t_BridgeBypassDepth;
}

int CallOriginalConnect(SOCKET s, const struct sockaddr *name, int namelen) {
  return Winsock::fpConnect ? Winsock::fpConnect(s, name, namelen)
                            : ::connect(s, name, namelen);
}

int CallOriginalCloseSocket(SOCKET s) {
  return Winsock::fpClosesocket ? Winsock::fpClosesocket(s) : ::closesocket(s);
}

} // namespace WinsockBridge
} // namespace Hooks
