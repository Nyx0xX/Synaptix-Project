#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace NativeFix {

// Double-buffered 8 MB per-frame arena (reset in O(1) on frame flip).
class FrameArena {
public:
  static constexpr size_t kArenaBytes = 8u * 1024u * 1024u;

  FrameArena();
  ~FrameArena();

  FrameArena(const FrameArena &) = delete;
  FrameArena &operator=(const FrameArena &) = delete;

  void Flip(uint32_t frameIndex);
  void *Alloc(size_t bytes, size_t alignment = 16);

  template <typename T>
  T *AllocArray(size_t count) {
    if (count == 0)
      return nullptr;
    return static_cast<T *>(Alloc(sizeof(T) * count, alignof(T) < 16 ? 16 : alignof(T)));
  }

  size_t CurrentUsed() const {
    return m_offset[m_active].load(std::memory_order_relaxed);
  }
  uint32_t ActiveBufferIndex() const { return m_active; }

private:
  uint8_t *m_buffers[2]{};
  std::atomic<size_t> m_offset[2]{};
  uint32_t m_active = 0;
};

// Persistent lock-free worker pool pinned away from RF main thread core mask (~mainCoreMask),
// plus WaitOnAddress generation barriers, double-buffered FrameArena, and 2-thread async I/O queue.
class SynaptixThreadPool {
public:
  using TaskRangeFn = void (*)(void *ctx, uint32_t startIdx, uint32_t endIdx);
  using AsyncJobFn = std::function<void()>;

  static SynaptixThreadPool &Get();

  // Reads Synaptix\war_multicore.cfg ("1" enabled / "0" disabled).
  static bool ReadConfigEnabled();

  void Init(bool forceEnable = false, bool useConfig = true);
  void Shutdown();

  bool IsMulticoreEnabled() const { return m_enabled.load(std::memory_order_acquire); }
  uint32_t WorkerCount() const { return m_workerCount; }

  FrameArena &Arena() { return m_arena; }

  // Dispatches [0, itemCount) in chunks of chunkSize across workers + caller, returning
  // after WaitOnAddress completes the barrier.
  void ParallelFor(uint32_t itemCount, uint32_t chunkSize, TaskRangeFn fn, void *ctx);

  template <typename Fn>
  void ParallelForLambda(uint32_t itemCount, uint32_t chunkSize, Fn &&fn) {
    struct Wrapper {
      Fn &ref;
    } wrapper{fn};
    ParallelFor(
        itemCount, chunkSize,
        [](void *raw, uint32_t s, uint32_t e) {
          static_cast<Wrapper *>(raw)->ref(s, e);
        },
        &wrapper);
  }

  // Enqueues an off-thread asset pre-stream / DDS decode task onto the 2-thread async queue.
  bool EnqueueAssetTask(AsyncJobFn job);

  // Synchronization barrier called on map-unload (sub_8CFC40) and Shutdown.
  void DrainBarrier(bool discardPending = false);

private:
  SynaptixThreadPool() = default;
  ~SynaptixThreadPool();

  SynaptixThreadPool(const SynaptixThreadPool &) = delete;
  SynaptixThreadPool &operator=(const SynaptixThreadPool &) = delete;

  void WorkerLoop(uint32_t workerIdx);
  void AssetWorkerLoop();

  FrameArena m_arena;
  std::atomic<bool> m_initialized{false};
  std::atomic<bool> m_enabled{false};
  std::atomic<bool> m_stop{false};
  uint32_t m_workerCount = 0;
};

} // namespace NativeFix
