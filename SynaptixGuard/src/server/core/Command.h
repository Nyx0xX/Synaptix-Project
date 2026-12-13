#pragma once
#include <deque>
#include <windows.h> // Required for CRITICAL_SECTION

// =============================================================
// COMMAND STRUCTURES
// =============================================================

enum ECommandType {
  CMD_UNKNOWN = 0,
  CMD_GIVE_CREDITS = 1,
  CMD_KICK_PLAYER = 2,
  CMD_ANNOUNCE = 3,
  CMD_REQUEST_CONTRIBUTORS = 4
};

struct SynaptixCmd {
  ECommandType type;
  unsigned int dwPlayerID; // Or Socket Index / IP Hash
  long long nValue;        // e.g., Amount of Credits
  char sData[64];          // Optional String Data (e.g. for Announce)
};

// =============================================================
// THREAD-SAFE QUEUE (CRITICAL_SECTION Version)
// =============================================================

class CommandQueue {
private:
  std::deque<SynaptixCmd> m_queue;
  CRITICAL_SECTION m_cs;

public:
  CommandQueue() { InitializeCriticalSection(&m_cs); }

  ~CommandQueue() { DeleteCriticalSection(&m_cs); }

  // PRODUCER: Push Command (From Auth Thread / IO Thread)
  void Push(const SynaptixCmd &cmd) {
    EnterCriticalSection(&m_cs);
    m_queue.push_back(cmd);
    LeaveCriticalSection(&m_cs);
  }

  // CONSUMER: Pop Command (From Main/Game Thread)
  bool Pop(SynaptixCmd &outCmd) {
    EnterCriticalSection(&m_cs);
    if (m_queue.empty()) {
      LeaveCriticalSection(&m_cs);
      return false;
    }
    outCmd = m_queue.front();
    m_queue.pop_front();
    LeaveCriticalSection(&m_cs);
    return true;
  }
};

// Global Instance
extern CommandQueue g_SynaptixQueue;
