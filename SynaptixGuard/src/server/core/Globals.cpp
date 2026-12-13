#include "core/Globals.h"

// =============================================================
// GLOBAL VARIABLE ALLOCATION
// =============================================================

// Original Function Pointers
t_recv fpRecv = nullptr;
t_send fpSend = nullptr;
t_WSARecv fpWSARecv = nullptr;
t_WSASend fpWSASend = nullptr;
t_WSAAccept fpWSAAccept = nullptr;
t_accept fpAccept = nullptr;
t_ReadFile fpReadFile = nullptr;
t_closesocket fpCloseSocket = nullptr;

// Data Structures
std::map<SOCKET, SocketInfo> g_SocketInfoMap;
std::deque<PacketData *> g_PacketQueue;

// [CONTROL PLANE] Global Command Queue
#include "core/Command.h"
CommandQueue g_SynaptixQueue;

// Synchronization
CRITICAL_SECTION g_QueueCS;

// State Flags
bool g_WorkerRunning = false;
HANDLE g_WorkerThreads[4] = {NULL};
