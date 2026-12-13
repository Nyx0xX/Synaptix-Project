#pragma once
#include "core/Globals.h"

// =============================================================
// SYNAPTIX NETWORK HOOKS (ZS.1, ZS.5, ZS.17)
// =============================================================
// - High-RTT socket tuning: TCP_NODELAY=1 + 512 KB SO_SNDBUF/SO_RCVBUF
// - Covers WSAAccept, accept, CNetSocket::Accept_Server (0x3CE790),
//   and CNetSocket::Accept_Client (0x3CEB30)
// - Removes 4 idle PacketWorkerThread zombie threads
// =============================================================

class SynaptixNetwork {
public:
  static void InstallHooks();
  static void UninstallHooks();
  static void ConfigureHighRttSocket(SOCKET s);

  static bool InjectPacket(DWORD dwClientIndex, WORD wType, const char *msg,
                           WORD nLen);
  static void Broadcast(const char *msg);
  static void SendToClient(DWORD dwClientIndex, const char *msg);

  typedef t_WSARecv t_WSARecv;
  typedef t_WSASend t_WSASend;
};
