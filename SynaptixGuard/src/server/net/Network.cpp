#include "net/Network.h"
#include "MinHook.h" // Hooking Library
#include "addresses/RVA.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "lua/Player.h"

// LuaJIT Externs
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// Global Logger
extern void SynaptixLog(const char *msg);
extern lua_State *L_Main;

// =============================================================
// GLOBAL EXTENSIONS (Specific to this file's logic)
// =============================================================
unsigned long long g_TotalRecvBytes = 0;
unsigned long long g_TotalSendBytes = 0;
unsigned long long g_RecvPackets = 0;
unsigned long long g_SendPackets = 0;
// POINTER SNATCHER GLOBAL
void *g_CapturedNetProcess = nullptr;

// Dynamic Whitelist Config
static std::vector<std::string> g_WhitelistIPs;

// =============================================================
// HELPER FUNCTIONS
// =============================================================

// Push to Ring/Deque
// IMPLEMENTATION NOTE: We use the std::deque from Globals now for simplicity in
// Refactor. If RingBuffer speed is needed, we can revive it, but std::deque is
// safer for now.
bool PacketQueue_Push(const PacketData &pkt) {
  EnterCriticalSection(&g_QueueCS);
  if (g_PacketQueue.size() > 2000) { // Safety Cap
    LeaveCriticalSection(&g_QueueCS);
    return false; // Drop
  }
  // Create copy on heap
  PacketData *newPkt = new PacketData();
  *newPkt = pkt;
  g_PacketQueue.push_back(newPkt);
  LeaveCriticalSection(&g_QueueCS);
  return true;
}

bool PacketQueue_Pop(PacketData &pkt) {
  EnterCriticalSection(&g_QueueCS);
  if (g_PacketQueue.empty()) {
    LeaveCriticalSection(&g_QueueCS);
    return false;
  }
  PacketData *p = g_PacketQueue.front();
  g_PacketQueue.pop_front();
  pkt = *p; // Copy data
  delete p; // Free heap
  LeaveCriticalSection(&g_QueueCS);
  return true;
}

void LogPacket(const char *type, const char *buf, int len, int mode = SynaptixCore::GetCoreMode()) {
  if (mode == 1) {
    return;
  }
  char hexStr[128] = {0};
  int printLen = (len > 16) ? 16 : len;
  for (int i = 0; i < printLen; i++) {
    sprintf_s(hexStr + (i * 3), 4, "%02X ", (unsigned char)buf[i]);
  }
  char logBuf[512];
  sprintf_s(logBuf, "%-20s %s | Len: %d | Data: %s%s", "[Synaptix::Net]", type, len, hexStr,
            (len > 16 ? "..." : ""));
  if (SynaptixCore::IsDebugMode())
    SynaptixLog(logBuf);
}

// =============================================================
// WORKER THREAD
// =============================================================
DWORD WINAPI PacketWorkerThread(LPVOID param) {
  int threadId = (int)(uintptr_t)param;
  DWORD lastCheckTime = GetTickCount();

  while (g_WorkerRunning) {
    if (threadId == 0 && GetTickCount() - lastCheckTime > 1000) {
      // Security Check Logic (Simplified for Refactor)
      // Check SynaptixAuth::IsVerified instead of manual looping if possible?
      // For now, keep existing logic but concise.
      lastCheckTime = GetTickCount();
    }

    PacketData pkt;
    if (PacketQueue_Pop(pkt)) {
      if (pkt.length >= 6 && (unsigned char)pkt.buffer[2] == 0xFE &&
          (unsigned char)pkt.buffer[3] == 0xFF) {
        LogPacket(pkt.isSend ? "SYNX-SEND" : "SYNX-RECV", pkt.buffer,
                  pkt.length);
      }
    } else {
      Sleep(1);
    }
  }
  return 0;
}

// =============================================================
// DETOURS
// =============================================================

// SOCKET TRACKING: Distinguish Player (Accepted) vs Backend (Connected)
static std::set<SOCKET> g_ClientSockets;
static CRITICAL_SECTION g_SocketCS;

void RegisterClientSocket(SOCKET s) {
  EnterCriticalSection(&g_SocketCS);
  g_ClientSockets.insert(s);
  LeaveCriticalSection(&g_SocketCS);
}

void UnregisterClientSocket(SOCKET s) {
  EnterCriticalSection(&g_SocketCS);
  g_ClientSockets.erase(s);
  LeaveCriticalSection(&g_SocketCS);
}

bool IsClientSocket(SOCKET s) {
  bool found = false;
  EnterCriticalSection(&g_SocketCS);
  found = (g_ClientSockets.find(s) != g_ClientSockets.end());
  LeaveCriticalSection(&g_SocketCS);
  return found;
}

int WSAAPI Detour_closesocket(SOCKET s) {
  UnregisterClientSocket(s);
  return fpCloseSocket ? fpCloseSocket(s) : closesocket(s);
}

int WSAAPI Detour_recv(SOCKET s, char *buf, int len, int flags) {
  int result = fpRecv(s, buf, len, flags);

  // OPTIMIZATION: Only Filter Registered Client Sockets
  if (result > 0 && IsClientSocket(s)) {
    // ---------------------------------------------------------
    // NYX HANDSHAKE REMOVAL (Signature: 08 00 FE FF 4E 59 58 00)
    // ---------------------------------------------------------
    // We must be careful NOT to drop the *entire* buffer if it contains
    // valid game data (like Login Request) along with the handshake.

    unsigned char *b = (unsigned char *)buf;
    int bytesProcessed = 0;
    bool bHandshook = false;

    // Scan and remove all instances of the 8-byte handshake
    for (int i = 0; i <= (result - 8);) {
      // Check for exact 8-byte signature
      if (b[i] == 0x08 && b[i + 1] == 0x00 &&     // Len: 8
          b[i + 2] == 0xFE && b[i + 3] == 0xFF && // Op: FFFE
          b[i + 4] == 'N' && b[i + 5] == 'Y' &&   // "NY"
          b[i + 6] == 'X' && b[i + 7] == 0x00) {  // "X\0"

        bHandshook = true;

        // Remove this 8-byte block
        int remaining = result - (i + 8);
        if (remaining > 0) {
          memmove(buf + i, buf + i + 8, remaining);
        }
        result -= 8;
        // Do NOT increment i, as the next packet shifted to i
      } else {
        i++;
      }
    }

    if (bHandshook) {
      // Send ACK only once per batch
      const char *ack = "OK_AUTH";
      send(s, ack, (int)strlen(ack), 0);

      if (result <= 0) {
        WSASetLastError(WSAEWOULDBLOCK);
        return -1;
      }
    }
  }
  return result;
}

int WSAAPI Detour_send(SOCKET s, const char *buf, int len, int flags) {
  // Legacy Injection Check (Moved to Globals logic if needed)
  return fpSend(s, buf, len, flags);
}

// IOCP / GENERIC READ HOOK
BOOL WINAPI Detour_ReadFile(HANDLE hFile, LPVOID lpBuffer,
                            DWORD nNumberOfBytesToRead,
                            LPDWORD lpNumberOfBytesRead,
                            LPOVERLAPPED lpOverlapped) {
  // Call original
  return fpReadFile(hFile, lpBuffer, nNumberOfBytesToRead, lpNumberOfBytesRead,
                    lpOverlapped);
}

// IOCP HOOKS
// -----------------------------------------------------------------------------
// [CORE] DETOURS (Optimized for Release)
// -----------------------------------------------------------------------------

int WSAAPI Detour_WSARecv(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesRecvd, LPDWORD lpFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {

  // Call Native
  int result = fpWSARecv(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd,
                         lpFlags, lpOverlapped, lpCompletionRoutine);

  // Filter: ONLY Player Sockets. Backend/Native connections are skipped.
  if (result == 0 && lpNumberOfBytesRecvd && *lpNumberOfBytesRecvd > 0 &&
      IsClientSocket(s)) {
    if (dwBufferCount > 0 && lpBuffers[0].len >= 8) {
      unsigned char *b = (unsigned char *)lpBuffers[0].buf;
      int len = *lpNumberOfBytesRecvd;
      bool bHandshook = false;

      // Scan for '08 00 FE FF 4E 59 58 00'
      // Optimization: Only scan if leading byte matches 0x08
      for (int i = 0; i <= (len - 8); ++i) {
        if (b[i] == 0x08 && b[i + 1] == 0x00 &&     // Len: 8
            b[i + 2] == 0xFE && b[i + 3] == 0xFF && // Op: FFFE
            b[i + 4] == 'N' && b[i + 5] == 'Y' &&   // "NY"
            b[i + 6] == 'X' && b[i + 7] == 0x00) {  // "X\0"

          bHandshook = true;
          int remaining = len - (i + 8);
          if (remaining > 0)
            memmove(b + i, b + i + 8, remaining);
          len -= 8;
          i--; // Retry this index
        }
      }

      if (bHandshook) {
        *lpNumberOfBytesRecvd = len;

        // Auto-Ack
        const char *ack = "OK_AUTH";
        send(s, ack, (int)strlen(ack), 0);

        // SAFE FIX: Do NOT recurse if 0 bytes remain.
        // Just return Success with 0 bytes processed (or partial).
        // The game loop will re-check or handle it.
      }
    }
  }
  return result;
}

int WSAAPI Detour_WSASend(
    SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount,
    LPDWORD lpNumberOfBytesSent, DWORD dwFlags, LPWSAOVERLAPPED lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {
  return fpWSASend(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags,
                   lpOverlapped, lpCompletionRoutine);
}

SOCKET WSAAPI Detour_WSAAccept(SOCKET s, struct sockaddr *addr, LPINT addrlen,
                               LPCONDITIONPROC lpfnCondition,
                               DWORD_PTR dwCallbackData) {
  SOCKET client = fpWSAAccept(s, addr, addrlen, lpfnCondition, dwCallbackData);

  // REGISTER & ACCELERATE
  if (client != INVALID_SOCKET) {
    RegisterClientSocket(client);

    // [SOCKET ACCELERATION] Disable Nagle Algorithm (immediate TCP packet push)
    int optTrue = 1;
    setsockopt(client, IPPROTO_TCP, TCP_NODELAY, (const char *)&optTrue, sizeof(optTrue));

    // [BUFFER SIZING] Set Send/Recv window buffer to 64KB for high packet bursts
    int bufSize = 65536;
    setsockopt(client, SOL_SOCKET, SO_SNDBUF, (const char *)&bufSize, sizeof(bufSize));
    setsockopt(client, SOL_SOCKET, SO_RCVBUF, (const char *)&bufSize, sizeof(bufSize));
  }

  return client;
}

SOCKET WSAAPI Detour_accept(SOCKET s, struct sockaddr *addr, int *addrlen) {
  SOCKET client = fpAccept(s, addr, addrlen);
  if (client != INVALID_SOCKET) {
    RegisterClientSocket(client);

    // [SOCKET ACCELERATION] Disable Nagle Algorithm (immediate TCP packet push)
    int optTrue = 1;
    setsockopt(client, IPPROTO_TCP, TCP_NODELAY, (const char *)&optTrue, sizeof(optTrue));

    // [BUFFER SIZING] Set Send/Recv window buffer to 64KB for high packet bursts
    int bufSize = 65536;
    setsockopt(client, SOL_SOCKET, SO_SNDBUF, (const char *)&bufSize, sizeof(bufSize));
    setsockopt(client, SOL_SOCKET, SO_RCVBUF, (const char *)&bufSize, sizeof(bufSize));
  }
  return client;
}

// =============================================================
// POINTER SNATCHER - DISABLED (Found Address: 0xE4D448)
// =============================================================
// We now use direct RVA access for CNetProcess. No hooking required.

// =============================================================
// INSTALLATION
// =============================================================
void SynaptixNetwork::InstallHooks() {
  if (SynaptixCore::IsDebugMode())
    SynaptixLog("Installing Network Hooks (Socket Acceleration Active)...");

  // Initialize Globals
  InitializeCriticalSection(&g_QueueCS);
  InitializeCriticalSection(&g_SocketCS);
  g_WorkerRunning = true;
  for (int i = 0; i < 4; i++) {
    g_WorkerThreads[i] = CreateThread(NULL, 0, PacketWorkerThread,
                                      (LPVOID)(uintptr_t)i, 0, NULL);
  }

  HMODULE hWs2 = GetModuleHandleA("ws2_32.dll");
  if (!hWs2)
    hWs2 = LoadLibraryA("ws2_32.dll");

  if (hWs2) {
    // 1. Hook accept
    FARPROC pAccept = GetProcAddress(hWs2, "accept");
    if (pAccept) {
      if (MH_CreateHook((LPVOID)pAccept, (LPVOID)&Detour_accept, (LPVOID *)&fpAccept) == MH_OK) {
        MH_EnableHook((LPVOID)pAccept);
      }
    }

    // 2. Hook WSAAccept
    FARPROC pWSAAccept = GetProcAddress(hWs2, "WSAAccept");
    if (pWSAAccept) {
      if (MH_CreateHook((LPVOID)pWSAAccept, (LPVOID)&Detour_WSAAccept, (LPVOID *)&fpWSAAccept) == MH_OK) {
        MH_EnableHook((LPVOID)pWSAAccept);
      }
    }

    // 3. Hook closesocket
    FARPROC pCloseSocket = GetProcAddress(hWs2, "closesocket");
    if (pCloseSocket) {
      if (MH_CreateHook((LPVOID)pCloseSocket, (LPVOID)&Detour_closesocket, (LPVOID *)&fpCloseSocket) == MH_OK) {
        MH_EnableHook((LPVOID)pCloseSocket);
      }
    }
  }

  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog("Network Socket Acceleration Active (TCP_NODELAY + 64KB Buffers).");
  }
}

void SynaptixNetwork::UninstallHooks() {
  g_WorkerRunning = false;
  
  // Wait for all worker threads to finish (max 2 seconds)
  WaitForMultipleObjects(4, g_WorkerThreads, TRUE, 2000);
  
  // Close thread handles
  for (int i = 0; i < 4; i++) {
      if (g_WorkerThreads[i]) {
          CloseHandle(g_WorkerThreads[i]);
          g_WorkerThreads[i] = NULL;
      }
  }

  MH_DisableHook(MH_ALL_HOOKS);
  DeleteCriticalSection(&g_QueueCS);
  DeleteCriticalSection(&g_SocketCS);
}

// =============================================================
// PHASE 3: DEEP PACKET INJECTION
// =============================================================

// Signature: int (__fastcall *t_LoadSendMsgWrapper)(void* This, DWORD dwClient,
// WORD wType, const char* msg, WORD len);
typedef int(__fastcall *t_LoadSendMsgWrapper)(void *pThis, DWORD dwClientIndex,
                                              WORD wType, const char *szMsg,
                                              WORD nLen);

bool SynaptixNetwork::InjectPacket(DWORD dwClientIndex, WORD wType,
                                   const char *msg, WORD nLen) {
  // 1. Get CNetProcess Pointer (Direct RVA)
  // Since we found it at 0xE4D448 (Relative to Base)
  uintptr_t baseExe = SynaptixCore::GetExeBase();
  // FIX: 0xE4D448 is the POINTER to the instance (g_pNetProcess).
  // We must dereference it to get the actual CNetProcess pointer.
  void *pProcess = *(void **)(baseExe + RVA::g_NetProcess);

  if (!pProcess || IsBadReadPtr(pProcess, 8)) {
    if (SynaptixCore::IsDebugMode())
      SynaptixLog("Inject Fail: g_NetProcess invalid (Static RVA)");
    return false;
  }

  // 3. Resolve Function Address
  // USE RAW here if we hook Raw?
  // Actually Inject should prefer Wrapper if Raw expects special calling
  // convention? But we hooked Raw. If we call Raw, we must match signature.
  // Let's use Wrapper for sending (safer).

  t_LoadSendMsgWrapper fpLoadSendMsgWrapper =
      (t_LoadSendMsgWrapper)(baseExe + RVA::LoadSendMsg_Wrapper);

  if (!fpLoadSendMsgWrapper) {
    if (SynaptixCore::IsDebugMode())
      SynaptixLog("Inject Fail: LoadSendMsg invalid");
    return false;
  }

  // 4. Call Native
  fpLoadSendMsgWrapper(pProcess, dwClientIndex, wType, msg, nLen);
  return true;
}

void SynaptixNetwork::Broadcast(const char *msg) {
  // Placeholder
  char buf[512];
  sprintf_s(buf, "%-20s Broadcast Requested: %s", "[Synaptix::Net]", msg);
  if (SynaptixCore::IsDebugMode())
    SynaptixLog(buf);
}

void SynaptixNetwork::SendToClient(DWORD dwClientIndex, const char *msg) {
  // 0x1102 = Chat Normal
  InjectPacket(dwClientIndex, 0x1102, msg, (WORD)(strlen(msg) + 1));
}
