#pragma once

// 1. Enforce Winsock2 Priority
// (WIN32_LEAN_AND_MEAN and _WINSOCKAPI_ are now defined in .vcxproj)

#pragma warning(push)
#pragma warning(disable : 4005) // Supress macro redefinition warnings
#include <winsock2.h>           // MUST BE FIRST
#pragma warning(pop)

#include <windows.h>
#include <ws2tcpip.h>

// 2. Standard C++ Headers
#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstring>

// 3. Helper Libraries
#include <stdio.h>

// 4. Lua Includes (Using JIT)
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// 5. Defines
#define MAX_PACKET_SIZE 8192

// =============================================================
// TYPEDEFS (Winsock Functions)
// =============================================================
typedef int(WSAAPI *t_recv)(SOCKET, char *, int, int);
typedef int(WSAAPI *t_send)(SOCKET, const char *, int, int);
// READFILE (Kernel32)
typedef BOOL(WINAPI *t_ReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef int(WSAAPI *t_WSARecv)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD,
                               LPWSAOVERLAPPED,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int(WSAAPI *t_WSASend)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD,
                               LPWSAOVERLAPPED,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef SOCKET(WSAAPI *t_WSAAccept)(SOCKET, struct sockaddr *, LPINT,
                                    LPCONDITIONPROC, DWORD_PTR);
typedef SOCKET(WSAAPI *t_accept)(SOCKET, struct sockaddr *, int *);

// =============================================================
// STRUCTURES
// =============================================================
struct SocketInfo {
  DWORD connectTime;
  bool verified;
  bool echoSent; // [PIGGYBACKING] Has the Handshake Echo been merged?
  std::string ip;
};

struct PacketData {
  SOCKET s;
  char buffer[4096];
  int length;
  bool isSend; // true = send/WSASend, false = recv/WSARecv
};

// =============================================================
// GLOBAL EXTERNS
// =============================================================

// Original Function Pointers
extern t_recv fpRecv;
extern t_send fpSend;
extern t_WSARecv fpWSARecv;
extern t_WSASend fpWSASend;
extern t_WSAAccept fpWSAAccept;
extern t_accept fpAccept;
extern t_ReadFile fpReadFile;

// NEW: CloseSocket for cleanup
typedef int(WSAAPI *t_closesocket)(SOCKET);
extern t_closesocket fpCloseSocket;

// Data Structures
extern std::map<SOCKET, SocketInfo> g_SocketInfoMap;
extern std::deque<PacketData *> g_PacketQueue;

// Synchronization
extern CRITICAL_SECTION g_QueueCS;

// State Flags
extern bool g_WorkerRunning;
extern HANDLE g_WorkerThreads[4];

// Hook Function Prototypes (implemented in SynaptixNetwork.cpp)
SOCKET WSAAPI Detour_WSAAccept(SOCKET s, struct sockaddr *addr, LPINT addrlen,
                               LPCONDITIONPROC lpfnCondition,
                               DWORD_PTR dwCallbackData);

// Logging Helper (from SynaptixCore.cpp usually, but good to have declared)
extern void SynaptixLog(const char *msg);
