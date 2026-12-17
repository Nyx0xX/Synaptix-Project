#include "net/Network.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "nativefix/DQSPerformance.h"
#include "nativefix/ZoneEngine.h"
#include <cstdint>
#include <set>
#include <string>
#include <vector>

extern void SynaptixLog(const char *msg);

namespace {

constexpr int kHighRttSockBufBytes = 512 * 1024; // 524,288 bytes (512 KB)
constexpr size_t kOffCNetSocketArr = 0x18;       // CNetSocket::m_Socket
constexpr size_t kOffCNetEventArr = 0x20;        // CNetSocket::m_Event
constexpr size_t kSocketStride = 0x98;           // sizeof(_socket)
constexpr long kFDEventsReadWriteClose = FD_READ | FD_WRITE | FD_CLOSE; // 0x23

using tAcceptClient = char(__fastcall *)(void *pNetSocket,
                                         uint32_t dwSocketIndex);
using tAcceptServer = uint32_t(__fastcall *)(void *pNetSocket);

static tAcceptClient Original_AcceptClient = nullptr;
static tAcceptServer Original_AcceptServer = nullptr;

static std::set<SOCKET> g_ClientSockets;
static CRITICAL_SECTION g_SocketCS;
static bool g_SocketCSInit = false;

namespace SynaptixNetworkBridgeState {
using TranslateAcceptedFn = bool (*)(SOCKET acceptedSock, struct sockaddr *addr,
                                     int *addrlen);
using CloseSocketObserverFn = void (*)(SOCKET s);
static std::atomic<TranslateAcceptedFn> g_TranslateAccepted{nullptr};
static std::atomic<CloseSocketObserverFn> g_CloseSocketObserver{nullptr};
} // namespace SynaptixNetworkBridgeState

static void RegisterClientSocket(SOCKET s) {
  if (!g_SocketCSInit) {
    return;
  }
  EnterCriticalSection(&g_SocketCS);
  g_ClientSockets.insert(s);
  LeaveCriticalSection(&g_SocketCS);
}

static void UnregisterClientSocket(SOCKET s) {
  if (!g_SocketCSInit) {
    return;
  }
  EnterCriticalSection(&g_SocketCS);
  g_ClientSockets.erase(s);
  LeaveCriticalSection(&g_SocketCS);
}

static int WSAAPI Detour_closesocket(SOCKET s) {
  if (auto fn = SynaptixNetworkBridgeState::g_CloseSocketObserver.load(
          std::memory_order_acquire)) {
    fn(s);
  }
  UnregisterClientSocket(s);
  return fpCloseSocket ? fpCloseSocket(s) : closesocket(s);
}

static SOCKET WSAAPI Detour_accept(SOCKET s, struct sockaddr *addr,
                                   int *addrlen) {
  SOCKET client = fpAccept ? fpAccept(s, addr, addrlen) : INVALID_SOCKET;
  if (client != INVALID_SOCKET) {
    if (auto fn = SynaptixNetworkBridgeState::g_TranslateAccepted.load(
            std::memory_order_acquire)) {
      fn(client, addr, addrlen);
    }
    RegisterClientSocket(client);
    SynaptixNetwork::ConfigureHighRttSocket(client);
  }
  return client;
}

static char __fastcall Detour_CNetSocket_Accept_Client(void *pNetSocket,
                                                       uint32_t dwSocketIndex) {
  const char ok = Original_AcceptClient
                      ? Original_AcceptClient(pNetSocket, dwSocketIndex)
                      : 0;
  if (ok && pNetSocket && dwSocketIndex < 5120u) {
    auto *base = static_cast<uint8_t *>(pNetSocket);
    auto *sockArr = *reinterpret_cast<uint8_t **>(base + kOffCNetSocketArr);
    if (sockArr) {
      SOCKET s = *reinterpret_cast<SOCKET *>(
          sockArr + static_cast<size_t>(dwSocketIndex) * kSocketStride);
      SynaptixNetwork::ConfigureHighRttSocket(s);
    }
  }
  return ok;
}

static uint32_t __fastcall Detour_CNetSocket_Accept_Server(void *pNetSocket) {
  const uint32_t idx = Original_AcceptServer ? Original_AcceptServer(pNetSocket)
                                             : 0xFFFFFFFFu;
  if (idx != 0xFFFFFFFFu && pNetSocket && idx < 5120u) {
    auto *base = static_cast<uint8_t *>(pNetSocket);
    auto *sockArr = *reinterpret_cast<uint8_t **>(base + kOffCNetSocketArr);
    auto **evtArr = *reinterpret_cast<HANDLE **>(base + kOffCNetEventArr);
    if (sockArr) {
      SOCKET s = *reinterpret_cast<SOCKET *>(
          sockArr + static_cast<size_t>(idx) * kSocketStride);
      SynaptixNetwork::ConfigureHighRttSocket(s);
      if (s != INVALID_SOCKET && evtArr && evtArr[idx]) {
        // Arm FD_WRITE alongside FD_READ | FD_CLOSE so NetEventThread recovers
        // blocked sends immediately without waiting for timer backoff.
        WSAEventSelect(s, static_cast<WSAEVENT>(evtArr[idx]),
                       kFDEventsReadWriteClose);
      }
    }
  }
  return idx;
}

} // namespace

void SynaptixNetwork::ConfigureHighRttSocket(SOCKET s) {
  if (s == INVALID_SOCKET) {
    return;
  }
  const int nodelay = 1;
  const int bufSize = kHighRttSockBufBytes;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
             reinterpret_cast<const char *>(&nodelay), sizeof(nodelay));
  setsockopt(s, SOL_SOCKET, SO_SNDBUF,
             reinterpret_cast<const char *>(&bufSize), sizeof(bufSize));
  setsockopt(s, SOL_SOCKET, SO_RCVBUF,
             reinterpret_cast<const char *>(&bufSize), sizeof(bufSize));
}

SOCKET WSAAPI Detour_WSAAccept(SOCKET s, struct sockaddr *addr, LPINT addrlen,
                               LPCONDITIONPROC lpfnCondition,
                               DWORD_PTR dwCallbackData) {
  SOCKET client = fpWSAAccept
                      ? fpWSAAccept(s, addr, addrlen, lpfnCondition, dwCallbackData)
                      : INVALID_SOCKET;
  if (client != INVALID_SOCKET) {
    if (auto fn = SynaptixNetworkBridgeState::g_TranslateAccepted.load(
            std::memory_order_acquire)) {
      fn(client, addr, addrlen);
    }
    RegisterClientSocket(client);
    SynaptixNetwork::ConfigureHighRttSocket(client);
  }
  return client;
}

void SynaptixNetwork::InstallHooks() {
  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog("Installing Network Hooks (512KB Socket Tuning, Zero Zombie Threads)...");
  }

  if (!g_SocketCSInit) {
    InitializeCriticalSectionAndSpinCount(&g_SocketCS, 4000);
    g_SocketCSInit = true;
  }

  // ZS.5: PacketWorkerThread[0..3] zombie threads deleted (no CreateThread polling 4000x/s).
  g_WorkerRunning = false;

  HMODULE hWs2 = GetModuleHandleA("ws2_32.dll");
  if (!hWs2) {
    hWs2 = LoadLibraryA("ws2_32.dll");
  }

  if (hWs2) {
    FARPROC pAccept = GetProcAddress(hWs2, "accept");
    if (pAccept &&
        MH_CreateHook(reinterpret_cast<LPVOID>(pAccept),
                      reinterpret_cast<LPVOID>(&Detour_accept),
                      reinterpret_cast<LPVOID *>(&fpAccept)) == MH_OK) {
      MH_EnableHook(reinterpret_cast<LPVOID>(pAccept));
    }

    FARPROC pWSAAccept = GetProcAddress(hWs2, "WSAAccept");
    if (pWSAAccept &&
        MH_CreateHook(reinterpret_cast<LPVOID>(pWSAAccept),
                      reinterpret_cast<LPVOID>(&Detour_WSAAccept),
                      reinterpret_cast<LPVOID *>(&fpWSAAccept)) == MH_OK) {
      MH_EnableHook(reinterpret_cast<LPVOID>(pWSAAccept));
    }

    FARPROC pCloseSocket = GetProcAddress(hWs2, "closesocket");
    if (pCloseSocket &&
        MH_CreateHook(reinterpret_cast<LPVOID>(pCloseSocket),
                      reinterpret_cast<LPVOID>(&Detour_closesocket),
                      reinterpret_cast<LPVOID *>(&fpCloseSocket)) == MH_OK) {
      MH_EnableHook(reinterpret_cast<LPVOID>(pCloseSocket));
    }
  }

  const uintptr_t baseExe = SynaptixCore::GetExeBase();
  if (baseExe) {
    if (RVA::CNetSocket_Accept_Client != 0) {
      LPVOID target = reinterpret_cast<LPVOID>(baseExe + RVA::CNetSocket_Accept_Client);
      if (MH_CreateHook(target,
                        reinterpret_cast<LPVOID>(&Detour_CNetSocket_Accept_Client),
                        reinterpret_cast<LPVOID *>(&Original_AcceptClient)) == MH_OK) {
        MH_EnableHook(target);
      }
    }
    if (RVA::CNetSocket_Accept_Server != 0) {
      LPVOID target = reinterpret_cast<LPVOID>(baseExe + RVA::CNetSocket_Accept_Server);
      if (MH_CreateHook(target,
                        reinterpret_cast<LPVOID>(&Detour_CNetSocket_Accept_Server),
                        reinterpret_cast<LPVOID *>(&Original_AcceptServer)) == MH_OK) {
        MH_EnableHook(target);
      }
    }
  }

  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog("Network Socket Acceleration Active (TCP_NODELAY=1 + 512KB Buffers).");
  }
}

void SynaptixNetwork::UninstallHooks() {
  SynaptixNetworkBridgeState::g_TranslateAccepted.store(
      nullptr, std::memory_order_release);
  SynaptixNetworkBridgeState::g_CloseSocketObserver.store(
      nullptr, std::memory_order_release);
  g_WorkerRunning = false;
  ZoneEngine::Shutdown();
  Opt_DQSPerformance::Shutdown();
  if (g_SocketCSInit) {
    DeleteCriticalSection(&g_SocketCS);
    g_SocketCSInit = false;
  }
}

typedef int(__fastcall *t_LoadSendMsgWrapper)(void *pThis, DWORD dwClientIndex,
                                              WORD wType, const char *szMsg,
                                              WORD nLen);

bool SynaptixNetwork::InjectPacket(DWORD dwClientIndex, WORD wType,
                                   const char *msg, WORD nLen) {
  const uintptr_t baseExe = SynaptixCore::GetExeBase();
  if (!baseExe) {
    return false;
  }

  void *pProcess = *reinterpret_cast<void **>(baseExe + RVA::g_NetProcess);
  if (!pProcess || reinterpret_cast<uintptr_t>(pProcess) < 0x10000ULL) {
    if (SynaptixCore::IsDebugMode()) {
      SynaptixLog("Inject Fail: g_NetProcess invalid (Static RVA)");
    }
    return false;
  }

  auto fpLoadSendMsgWrapper = reinterpret_cast<t_LoadSendMsgWrapper>(
      baseExe + RVA::LoadSendMsg_Wrapper);
  if (!fpLoadSendMsgWrapper) {
    if (SynaptixCore::IsDebugMode()) {
      SynaptixLog("Inject Fail: LoadSendMsg invalid");
    }
    return false;
  }

  fpLoadSendMsgWrapper(pProcess, dwClientIndex, wType, msg, nLen);
  return true;
}

void SynaptixNetwork::Broadcast(const char *msg) {
  if (!msg) {
    return;
  }
  char buf[512];
  sprintf_s(buf, "%-20s Broadcast Requested: %s", "[Synaptix::Net]", msg);
  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog(buf);
  }
}

void SynaptixNetwork::SendToClient(DWORD dwClientIndex, const char *msg) {
  if (!msg) {
    return;
  }
  InjectPacket(dwClientIndex, 0x1102, msg, static_cast<WORD>(strlen(msg) + 1));
}

namespace SynaptixNetworkBridge {

void SetTranslateAcceptedObserver(
    bool (*fn)(SOCKET acceptedSock, struct sockaddr *addr, int *addrlen)) {
  SynaptixNetworkBridgeState::g_TranslateAccepted.store(
      fn, std::memory_order_release);
}

void SetCloseSocketObserver(void (*fn)(SOCKET s)) {
  SynaptixNetworkBridgeState::g_CloseSocketObserver.store(
      fn, std::memory_order_release);
}

int CallOriginalCloseSocket(SOCKET s) {
  return fpCloseSocket ? fpCloseSocket(s) : ::closesocket(s);
}

} // namespace SynaptixNetworkBridge
