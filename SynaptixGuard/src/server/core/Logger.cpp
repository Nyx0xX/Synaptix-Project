#include "core/Logger.h"
#include <chrono> // [NEW] Housekeeping
#include <ctime>
#include <set> // [NEW] Smart Flush
#include <stdio.h>
#include <vector>

// Static Members
std::queue<LogEntry> SynaptixLogger::m_qLogs;
std::map<std::string, FILE *> SynaptixLogger::m_fileCache;
std::mutex SynaptixLogger::m_mutex;
std::condition_variable SynaptixLogger::m_cv;
bool SynaptixLogger::m_bRunning = false;
std::thread SynaptixLogger::m_worker;

void SynaptixLogger::Init() {
  m_bRunning = true;
  m_worker = std::thread(WorkerThread);
  // SynaptixLog (Native wrapper) can't be used inside here if we are replacing
  // it recursively? Safe to use printf or our own internal log
  // printf("[SYNAPTIX] Async Logger Thread Started.\n");
}

void SynaptixLogger::Shutdown() {
  m_bRunning = false;
  m_cv.notify_all();
  if (m_worker.joinable()) {
    m_worker.join();
  }
}

void SynaptixLogger::AsyncLog(const char *szLog, const char *szFileName) {
  if (!szLog)
    return;

  // Filter Trash (Optimization 1)
  if (strstr(szLog, "DB fail.."))
    return;

  std::string fileTarget =
      szFileName ? szFileName : "Synaptix\\Synaptix_Async.log";

  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_qLogs.push({fileTarget, std::string(szLog)});
  }
  m_cv.notify_one();
}

void SynaptixLogger::WorkerThread() {
  // printf("[LOGGER] Multi-File Worker Thread Started.\n");
  auto lastCleanup =
      std::chrono::steady_clock::now(); // [NEW] Housekeeping Timer

  while (m_bRunning) {
    // [NEW] Housekeeping (Every 60 Mins)
    auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::minutes>(now - lastCleanup)
            .count() > 60) {
      // printf("[LOGGER] Performing Cache Cleanup (Closing %llu files)...\n",
      // m_fileCache.size());
      for (auto const &pair : m_fileCache) {
        if (pair.second)
          fclose(pair.second);
      }
      m_fileCache.clear();
      lastCleanup = now;
    }

    std::vector<LogEntry> batch;

    {
      std::unique_lock<std::mutex> lock(m_mutex);
      m_cv.wait(lock, [] { return !m_qLogs.empty() || !m_bRunning; });

      if (!m_bRunning && m_qLogs.empty())
        break;

      // Batch Pop
      int count = 0;
      while (!m_qLogs.empty() && count < 1000) {
        batch.push_back(m_qLogs.front());
        m_qLogs.pop();
        count++;
      }
    }

    // Process Batch
    if (!batch.empty()) {
      std::set<FILE *> filesTouched; // [NEW] Smart Flush Set

      for (const auto &entry : batch) {
        // 1. Get/Open File Pointer
        FILE *fp = nullptr;
        auto it = m_fileCache.find(entry.fileName);
        if (it == m_fileCache.end()) {
          // Not opened yet, open it
          fopen_s(&fp, entry.fileName.c_str(), "a+");
          if (fp) {
            m_fileCache[entry.fileName] = fp;
          } else {
            printf("[LOGGER] Failed to open: %s\n", entry.fileName.c_str());
            continue; // Skip write
          }
        } else {
          fp = it->second;
        }

        // 2. Prepare Time
        time_t now = time(0);
        struct tm tstruct;
        char buf[80];
        localtime_s(&tstruct, &now);
        strftime(buf, sizeof(buf), "%Y-%m-%d %X", &tstruct);

        // 3. Write
        fprintf(fp, "[%s] %s\n", buf, entry.message.c_str());

        // 4. Mark Touched
        filesTouched.insert(fp);
      }

      // 5. Smart Flush (Only touched files)
      for (FILE *fp : filesTouched) {
        if (fp)
          fflush(fp);
      }
    }
  }

  // Cleanup on Shutdown
  for (auto const &pair : m_fileCache) {
    FILE *fp = pair.second;
    if (fp)
      fclose(fp);
  }
  m_fileCache.clear();
}
