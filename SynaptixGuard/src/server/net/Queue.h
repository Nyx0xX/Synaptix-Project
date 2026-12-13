#pragma once
#include <queue>
#include <windows.h>

// =============================================================
// THREAD-SAFE QUEUE
// =============================================================
// Bridges the Network Thread (Port 10005) and Game Thread.

template <typename T> class ThreadSafeQueue {
private:
  std::queue<T> m_Queue;
  CRITICAL_SECTION m_CS;

public:
  ThreadSafeQueue() { InitializeCriticalSection(&m_CS); }

  ~ThreadSafeQueue() { DeleteCriticalSection(&m_CS); }

  void Push(const T &item) {
    EnterCriticalSection(&m_CS);
    m_Queue.push(item);
    LeaveCriticalSection(&m_CS);
  }

  bool Pop(T &item) {
    EnterCriticalSection(&m_CS);
    if (m_Queue.empty()) {
      LeaveCriticalSection(&m_CS);
      return false;
    }
    item = m_Queue.front();
    m_Queue.pop();
    LeaveCriticalSection(&m_CS);
    return true;
  }

  bool Empty() {
    EnterCriticalSection(&m_CS);
    bool empty = m_Queue.empty();
    LeaveCriticalSection(&m_CS);
    return empty;
  }

  void Clear() {
    EnterCriticalSection(&m_CS);
    while (!m_Queue.empty())
      m_Queue.pop();
    LeaveCriticalSection(&m_CS);
  }
};
