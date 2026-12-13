#include "core/Logger.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

std::deque<LogEntry> SynaptixLogger::m_qLogs;
std::unordered_map<std::string, HANDLE> SynaptixLogger::m_handleCache;
std::mutex SynaptixLogger::m_mutex;
std::condition_variable SynaptixLogger::m_cv;
std::atomic<bool> SynaptixLogger::m_bRunning{false};
std::atomic<uint64_t> SynaptixLogger::m_droppedCount{0};
std::thread SynaptixLogger::m_worker;

void SynaptixLogger::Init() {
  bool expected = false;
  if (!m_bRunning.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
  m_worker = std::thread(WorkerThread);
}

void SynaptixLogger::Shutdown() {
  if (!m_bRunning.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  m_cv.notify_all();
  if (m_worker.joinable()) {
    m_worker.join();
  }
}

uint64_t SynaptixLogger::GetDroppedCount() {
  return m_droppedCount.load(std::memory_order_relaxed);
}

void SynaptixLogger::AsyncLog(const char *szLog, const char *szFileName) {
  if (!szLog) {
    return;
  }
  if (strstr(szLog, "DB fail..")) {
    return;
  }
  if (!m_bRunning.load(std::memory_order_acquire)) {
    Init();
  }

  const char *target = (szFileName && szFileName[0] != '\0')
                           ? szFileName
                           : "Synaptix\\Synaptix_Async.log";
  bool notify = false;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_qLogs.size() >= MAX_QUEUE_ITEMS) {
      m_droppedCount.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    notify = m_qLogs.empty();
    m_qLogs.push_back({std::string(target), std::string(szLog), false});
  }
  if (notify) {
    m_cv.notify_one();
  }
}

void SynaptixLogger::AsyncLogRaw(const char *szFileName, const char *data, size_t len) {
  if (!szFileName || szFileName[0] == '\0' || !data || len == 0) {
    return;
  }
  if (!m_bRunning.load(std::memory_order_acquire)) {
    Init();
  }

  bool notify = false;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_qLogs.size() >= MAX_QUEUE_ITEMS) {
      m_droppedCount.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    notify = m_qLogs.empty();
    m_qLogs.push_back({std::string(szFileName), std::string(data, len), true});
  }
  if (notify) {
    m_cv.notify_one();
  }
}

HANDLE SynaptixLogger::GetOrOpenHandle(const std::string &path) {
  auto it = m_handleCache.find(path);
  if (it != m_handleCache.end() && it->second != INVALID_HANDLE_VALUE) {
    return it->second;
  }

  HANDLE h = CreateFileA(
      path.c_str(),
      FILE_APPEND_DATA,
      FILE_SHARE_READ | FILE_SHARE_WRITE,
      nullptr,
      OPEN_ALWAYS,
      FILE_ATTRIBUTE_NORMAL,
      nullptr);
  if (h != INVALID_HANDLE_VALUE) {
    m_handleCache[path] = h;
  }
  return h;
}

void SynaptixLogger::CloseAllHandles() {
  for (auto &pair : m_handleCache) {
    if (pair.second != INVALID_HANDLE_VALUE) {
      CloseHandle(pair.second);
    }
  }
  m_handleCache.clear();
}

void SynaptixLogger::WorkerThread() {
  auto lastCleanup = std::chrono::steady_clock::now();
  time_t cachedSec = 0;
  char cachedTimeStr[32] = "1970-01-01 00:00:00";

  std::vector<LogEntry> batch;
  batch.reserve(512);
  std::unordered_map<HANDLE, std::string> coalescedWrites;

  while (true) {
    auto nowClock = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::minutes>(nowClock - lastCleanup).count() >= 60) {
      CloseAllHandles();
      lastCleanup = nowClock;
    }

    batch.clear();
    {
      std::unique_lock<std::mutex> lock(m_mutex);
      m_cv.wait_for(lock, std::chrono::milliseconds(250), [] {
        return !m_qLogs.empty() || !m_bRunning.load(std::memory_order_relaxed);
      });

      if (!m_bRunning.load(std::memory_order_acquire) && m_qLogs.empty()) {
        break;
      }

      while (!m_qLogs.empty() && batch.size() < 512) {
        batch.push_back(std::move(m_qLogs.front()));
        m_qLogs.pop_front();
      }
    }

    if (batch.empty()) {
      continue;
    }

    // Cache formatted timestamp once per second across the batch
    const time_t nowSec = time(nullptr);
    if (nowSec != cachedSec) {
      cachedSec = nowSec;
      struct tm tstruct {};
      localtime_s(&tstruct, &nowSec);
      strftime(cachedTimeStr, sizeof(cachedTimeStr), "%Y-%m-%d %H:%M:%S", &tstruct);
    }

    coalescedWrites.clear();
    for (const auto &entry : batch) {
      HANDLE h = GetOrOpenHandle(entry.fileName);
      if (h == INVALID_HANDLE_VALUE) {
        continue;
      }

      std::string &buf = coalescedWrites[h];
      if (entry.preformatted) {
        buf.append(entry.message);
      } else {
        buf.push_back('[');
        buf.append(cachedTimeStr);
        buf.append("] ");
        buf.append(entry.message);
        buf.append("\r\n");
      }

      if (buf.size() >= 65536) {
        DWORD written = 0;
        WriteFile(h, buf.data(), static_cast<DWORD>(buf.size()), &written, nullptr);
        buf.clear();
      }
    }

    for (auto &kv : coalescedWrites) {
      if (!kv.second.empty()) {
        DWORD written = 0;
        WriteFile(kv.first, kv.second.data(), static_cast<DWORD>(kv.second.size()), &written, nullptr);
      }
    }
  }

  CloseAllHandles();
}
