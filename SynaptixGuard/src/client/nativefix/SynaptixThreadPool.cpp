#include "nativefix/SynaptixThreadPool.h"
#include "core/ThreadOptimizer.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "Synchronization.lib")

namespace NativeFix {

namespace {

struct PoolJob {
  SynaptixThreadPool::TaskRangeFn fn = nullptr;
  void *ctx = nullptr;
  uint32_t itemCount = 0;
  uint32_t chunkSize = 64;
  alignas(64) std::atomic<uint32_t> nextIndex{0};
  alignas(64) std::atomic<uint32_t> activeWorkers{0};
  alignas(64) std::atomic<uint32_t> generation{0};
  alignas(64) std::atomic<uint32_t> doneFlag{0};
};

PoolJob g_activeJob;
std::mutex g_computeSpawnMutex;
std::vector<std::thread> g_computeWorkers;
std::atomic<bool> g_computeWorkersSpawned{false};

std::mutex g_assetMutex;
std::condition_variable g_assetCv;
std::condition_variable g_assetDoneCv;
std::deque<SynaptixThreadPool::AsyncJobFn> g_assetQueue;
std::vector<std::thread> g_assetWorkers;
std::atomic<bool> g_assetWorkersSpawned{false};
std::atomic<uint32_t> g_assetActiveCount{0};
std::atomic<bool> g_assetStop{false};

void ExecuteJobChunks(PoolJob &job) {
  const uint32_t total = job.itemCount;
  const uint32_t chunk = (std::max)(1u, job.chunkSize);
  SynaptixThreadPool::TaskRangeFn fn = job.fn;
  void *ctx = job.ctx;
  if (!fn || total == 0u)
    return;

  for (;;) {
    const uint32_t start = job.nextIndex.fetch_add(chunk, std::memory_order_acq_rel);
    if (start >= total)
      break;
    const uint32_t end = (std::min)(total, start + chunk);
    fn(ctx, start, end);
  }
}

void ApplyWorkerThreadAffinity(HANDLE hThread) {
  if (!hThread)
    return;
  const DWORD_PTR mask = Core::ThreadOptimizer::GetWorkerAffinityMask();
  if (mask != 0) {
    SetThreadAffinityMask(hThread, mask);
  }
  SetThreadPriority(hThread, THREAD_PRIORITY_NORMAL);
}

} // namespace

FrameArena::FrameArena() {
  m_buffers[0] = static_cast<uint8_t *>(VirtualAlloc(nullptr, kArenaBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  m_buffers[1] = static_cast<uint8_t *>(VirtualAlloc(nullptr, kArenaBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  if (!m_buffers[0])
    m_buffers[0] = static_cast<uint8_t *>(std::malloc(kArenaBytes));
  if (!m_buffers[1])
    m_buffers[1] = static_cast<uint8_t *>(std::malloc(kArenaBytes));
}

FrameArena::~FrameArena() {
  for (uint8_t *&buf : m_buffers) {
    if (!buf)
      continue;
    if (!VirtualFree(buf, 0, MEM_RELEASE)) {
      std::free(buf);
    }
    buf = nullptr;
  }
}

void FrameArena::Flip(uint32_t frameIndex) {
  m_active = frameIndex & 1u;
  m_offset[m_active].store(0, std::memory_order_release);
}

void *FrameArena::Alloc(size_t bytes, size_t alignment) {
  if (bytes == 0)
    return nullptr;
  const size_t align = (alignment < sizeof(void *)) ? sizeof(void *) : alignment;
  const size_t mask = align - 1u;
  uint8_t *base = m_buffers[m_active];
  if (!base)
    return nullptr;

  size_t cur = m_offset[m_active].load(std::memory_order_relaxed);
  for (;;) {
    const size_t aligned = (cur + mask) & ~mask;
    const size_t next = aligned + bytes;
    if (next > kArenaBytes)
      return nullptr;
    if (m_offset[m_active].compare_exchange_weak(cur, next, std::memory_order_acq_rel,
                                                std::memory_order_relaxed)) {
      return base + aligned;
    }
  }
}

SynaptixThreadPool &SynaptixThreadPool::Get() {
  static SynaptixThreadPool instance;
  return instance;
}

SynaptixThreadPool::~SynaptixThreadPool() {
  Shutdown();
}

bool SynaptixThreadPool::ReadConfigEnabled() {
  wchar_t exePath[MAX_PATH]{};
  if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0)
    return true;
  wchar_t *slash = wcsrchr(exePath, L'\\');
  if (!slash)
    return true;
  *(slash + 1) = L'\0';
  wchar_t cfgPath[MAX_PATH]{};
  swprintf_s(cfgPath, L"%sSynaptix\\war_multicore.cfg", exePath);

  HANDLE hFile = CreateFileW(cfgPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (hFile == INVALID_HANDLE_VALUE)
    return true;

  char buf[32]{};
  DWORD readBytes = 0;
  BOOL ok = ReadFile(hFile, buf, sizeof(buf) - 1, &readBytes, nullptr);
  CloseHandle(hFile);
  if (!ok || readBytes == 0)
    return true;

  for (DWORD i = 0; i < readBytes; ++i) {
    if (buf[i] == '0')
      return false;
    if (buf[i] == '1')
      return true;
  }
  return true;
}

void SynaptixThreadPool::Init(bool forceEnable, bool useConfig) {
  bool expected = false;
  if (!m_initialized.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }

  const bool cfgOn = useConfig ? ReadConfigEnabled() : forceEnable;
  m_stop.store(false, std::memory_order_release);
  g_assetStop.store(false, std::memory_order_release);
  g_computeWorkersSpawned.store(false, std::memory_order_release);
  g_assetWorkersSpawned.store(false, std::memory_order_release);

  SYSTEM_INFO sysInfo{};
  GetSystemInfo(&sysInfo);
  const int logicalCores = static_cast<int>(sysInfo.dwNumberOfProcessors);
  const uint32_t workerCount = static_cast<uint32_t>((std::max)(2, (std::min)(logicalCores - 2, 6)));

  // Stage G: Lazy worker spawning — record desired worker count here without creating
  // OS threads or reserving 4-8 MB of x86 VA space until the first ParallelFor/EnqueueAssetTask.
  if (cfgOn) {
    m_workerCount = workerCount;
    m_enabled.store(true, std::memory_order_release);
    g_activeJob.generation.store(0, std::memory_order_release);
    g_activeJob.doneFlag.store(1, std::memory_order_release);
  } else {
    m_workerCount = 0;
    m_enabled.store(false, std::memory_order_release);
  }
}

void SynaptixThreadPool::Shutdown() {
  if (!m_initialized.exchange(false, std::memory_order_acq_rel))
    return;

  m_stop.store(true, std::memory_order_release);
  g_activeJob.generation.fetch_add(1, std::memory_order_acq_rel);
  WakeByAddressAll(&g_activeJob.generation);

  std::vector<std::thread> computeToJoin;
  {
    std::lock_guard<std::mutex> lock(g_computeSpawnMutex);
    computeToJoin.swap(g_computeWorkers);
    g_computeWorkersSpawned.store(false, std::memory_order_release);
  }
  for (auto &t : computeToJoin) {
    if (t.joinable())
      t.join();
  }

  std::vector<std::thread> assetToJoin;
  {
    std::lock_guard<std::mutex> lock(g_assetMutex);
    g_assetStop.store(true, std::memory_order_release);
    g_assetQueue.clear();
    assetToJoin.swap(g_assetWorkers);
    g_assetWorkersSpawned.store(false, std::memory_order_release);
  }
  g_assetCv.notify_all();
  for (auto &t : assetToJoin) {
    if (t.joinable())
      t.join();
  }

  m_workerCount = 0;
  m_enabled.store(false, std::memory_order_release);
}

void SynaptixThreadPool::WorkerLoop(uint32_t /*workerIdx*/) {
  // Start at generation 0 (reset before workers spawn) so a worker that
  // starts after the first ParallelFor increments generation cannot miss Job 1.
  uint32_t observedGen = 0u;
  for (;;) {
    while (!m_stop.load(std::memory_order_acquire)) {
      const uint32_t curGen = g_activeJob.generation.load(std::memory_order_acquire);
      if (curGen != observedGen) {
        observedGen = curGen;
        break;
      }
      uint32_t expected = observedGen;
      WaitOnAddress(&g_activeJob.generation, &expected, sizeof(expected), INFINITE);
    }

    if (m_stop.load(std::memory_order_acquire))
      break;

    ExecuteJobChunks(g_activeJob);

    if (g_activeJob.activeWorkers.fetch_sub(1, std::memory_order_acq_rel) == 1u) {
      g_activeJob.doneFlag.store(1, std::memory_order_release);
      WakeByAddressAll(&g_activeJob.doneFlag);
    }
  }
}

void SynaptixThreadPool::AssetWorkerLoop() {
  for (;;) {
    AsyncJobFn job;
    {
      std::unique_lock<std::mutex> lock(g_assetMutex);
      g_assetCv.wait(lock, []() {
        return g_assetStop.load(std::memory_order_acquire) || !g_assetQueue.empty();
      });
      if (g_assetStop.load(std::memory_order_acquire) && g_assetQueue.empty())
        break;
      job = std::move(g_assetQueue.front());
      g_assetQueue.pop_front();
      g_assetActiveCount.fetch_add(1, std::memory_order_acq_rel);
    }
    if (job) {
      job();
    }
    {
      std::lock_guard<std::mutex> lock(g_assetMutex);
      if (g_assetActiveCount.fetch_sub(1, std::memory_order_acq_rel) == 1u && g_assetQueue.empty())
        g_assetDoneCv.notify_all();
    }
  }
}

void SynaptixThreadPool::ParallelFor(uint32_t itemCount, uint32_t chunkSize, TaskRangeFn fn, void *ctx) {
  if (!fn || itemCount == 0u)
    return;

  // Inline fast-path when pool disabled or single-chunk workload
  if (!m_enabled.load(std::memory_order_acquire) || m_workerCount == 0u || itemCount <= chunkSize) {
    fn(ctx, 0u, itemCount);
    return;
  }

  // Lazy-spawn compute workers on first actual ParallelFor dispatch
  if (!g_computeWorkersSpawned.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(g_computeSpawnMutex);
    if (!g_computeWorkersSpawned.load(std::memory_order_relaxed)) {
      if (m_stop.load(std::memory_order_acquire) || m_workerCount == 0u) {
        fn(ctx, 0u, itemCount);
        return;
      }
      g_computeWorkers.reserve(m_workerCount);
      for (uint32_t i = 0; i < m_workerCount; ++i) {
        std::thread t(&SynaptixThreadPool::WorkerLoop, this, i);
        ApplyWorkerThreadAffinity(static_cast<HANDLE>(t.native_handle()));
        g_computeWorkers.push_back(std::move(t));
      }
      g_computeWorkersSpawned.store(true, std::memory_order_release);
    }
  }

  g_activeJob.fn = fn;
  g_activeJob.ctx = ctx;
  g_activeJob.itemCount = itemCount;
  g_activeJob.chunkSize = (std::max)(1u, chunkSize);
  g_activeJob.nextIndex.store(0u, std::memory_order_release);
  g_activeJob.doneFlag.store(0u, std::memory_order_release);
  g_activeJob.activeWorkers.store(m_workerCount + 1u, std::memory_order_release);

  g_activeJob.generation.fetch_add(1u, std::memory_order_acq_rel);
  WakeByAddressAll(&g_activeJob.generation);

  ExecuteJobChunks(g_activeJob);

  if (g_activeJob.activeWorkers.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
    g_activeJob.doneFlag.store(1u, std::memory_order_release);
    WakeByAddressAll(&g_activeJob.doneFlag);
  } else {
    for (;;) {
      uint32_t done = g_activeJob.doneFlag.load(std::memory_order_acquire);
      if (done != 0u)
        break;
      WaitOnAddress(&g_activeJob.doneFlag, &done, sizeof(done), INFINITE);
    }
  }
}

bool SynaptixThreadPool::EnqueueAssetTask(AsyncJobFn job) {
  if (!job || !m_initialized.load(std::memory_order_acquire) || g_assetStop.load(std::memory_order_acquire))
    return false;
  {
    std::lock_guard<std::mutex> lock(g_assetMutex);
    if (g_assetStop.load(std::memory_order_acquire) || g_assetQueue.size() >= 1024u)
      return false;
    // Lazy-spawn 2-thread async pre-streamer / DDS XOR unmasking pool on first task
    if (!g_assetWorkersSpawned.load(std::memory_order_relaxed)) {
      g_assetWorkers.reserve(2);
      for (uint32_t i = 0; i < 2; ++i) {
        std::thread t(&SynaptixThreadPool::AssetWorkerLoop, this);
        ApplyWorkerThreadAffinity(static_cast<HANDLE>(t.native_handle()));
        g_assetWorkers.push_back(std::move(t));
      }
      g_assetWorkersSpawned.store(true, std::memory_order_release);
    }
    g_assetQueue.push_back(std::move(job));
  }
  g_assetCv.notify_one();
  return true;
}

void SynaptixThreadPool::DrainBarrier(bool discardPending) {
  if (!m_initialized.load(std::memory_order_acquire))
    return;

  // Ensure compute pool barrier has completed (skip if compute workers were never spawned)
  if (g_computeWorkersSpawned.load(std::memory_order_acquire)) {
    for (;;) {
      uint32_t done = g_activeJob.doneFlag.load(std::memory_order_acquire);
      if (done != 0u || m_workerCount == 0u)
        break;
      WaitOnAddress(&g_activeJob.doneFlag, &done, sizeof(done), 100);
    }
  }

  // Drain pending async asset pre-stream jobs before map teardown frees engine buffers
  if (!g_assetWorkersSpawned.load(std::memory_order_acquire))
    return;
  std::unique_lock<std::mutex> lock(g_assetMutex);
  if (discardPending) {
    g_assetQueue.clear();
  }
  g_assetDoneCv.wait(lock, []() {
    return g_assetQueue.empty() && g_assetActiveCount.load(std::memory_order_acquire) == 0u;
  });
}

} // namespace NativeFix
