#pragma once
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <windows.h>

struct LogEntry {
  std::string fileName;
  std::string message;
  bool preformatted = false;
};

class SynaptixLogger {
public:
  static constexpr size_t MAX_QUEUE_ITEMS = 16384;

  static void Init();
  static void Shutdown();

  // Default to Synaptix\Synaptix_Async.log if fileName is NULL; prepends timestamp + CRLF.
  static void AsyncLog(const char *szLog, const char *szFileName = nullptr);

  // Enqueues an already-formatted line (including CRLF / raw bytes) directly to persistent HANDLE.
  static void AsyncLogRaw(const char *szFileName, const char *data, size_t len);

  static uint64_t GetDroppedCount();
  static void WorkerThread();

private:
  static HANDLE GetOrOpenHandle(const std::string &path);
  static void CloseAllHandles();

  static std::deque<LogEntry> m_qLogs;
  static std::mutex m_mutex;
  static std::condition_variable m_cv;
  static std::atomic<bool> m_bRunning;
  static std::atomic<uint64_t> m_droppedCount;
  static std::thread m_worker;
  static std::unordered_map<std::string, HANDLE> m_handleCache;
};
