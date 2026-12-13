#pragma once
#include "core/Globals.h"

// =============================================================
// SYNAPTIX NETWORK HOOKS
// Phase 1C: Packet Intelligence & Network Hooking
// =============================================================
// Strategy: "Digital Tollgate"
// - Hook recv() and send() from ws2_32.dll
// - Safe for Debug/Release servers (OS-level, not C++ runtime)
//
// Future: IOCP Worker Pool for async packet processing
// =============================================================

class SynaptixNetwork {
public:
  static void InstallHooks();
  static void UninstallHooks();

  // Core Processing
  static void ProcessPacket(SOCKET s, char *&buf, int &len);

  // Centralized Initialization/Reloading
  static void ReloadLuaScripts();

  // Connection Info
  static void OnClientConnect(SOCKET s, const char *ip);

  // Stats
  static unsigned long long GetTotalRecv();
  static unsigned long long GetTotalSend();

  // Phase 3: Layer 2 Networking (Deep Packet Injection)
  // ---------------------------------------------------
  static bool InjectPacket(DWORD dwClientIndex, WORD wType, const char *msg,
                           WORD nLen);
  static void Broadcast(const char *msg);
  static void SendToClient(DWORD dwClientIndex, const char *msg);

  // Typedefs using Globals (Optional, but kept for compatibility)
  typedef t_WSARecv t_WSARecv;
  typedef t_WSASend t_WSASend;
};

// Remove SocketInfo redefinition
// Use extern from Globals
