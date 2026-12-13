#pragma once
#include <condition_variable>
#include <map>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

struct LogEntry {
  std::string fileName;
  std::string message;
};

class SynaptixLogger {
public:
  static void Init();
  static void Shutdown();
  // Default to Synaptix_Async.log if fileName is NULL
  static void AsyncLog(const char *szLog, const char *szFileName = nullptr);

  static void WorkerThread();

private:
  // Concurrency
  static std::queue<LogEntry> m_qLogs;
  static std::mutex m_mutex;
  static std::condition_variable m_cv;
  static bool m_bRunning;
  static std::thread m_worker;
  static std::map<std::string, FILE *> m_fileCache; // [NEW] Cache file pointers
};
