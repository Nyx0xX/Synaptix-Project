#pragma once
#include "core/Globals.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Synaptix {

template <typename T, size_t Capacity>
class BoundedMpscQueue {
public:
  static_assert(Capacity > 0, "BoundedMpscQueue capacity must be positive");

  static constexpr size_t GetCapacity() { return Capacity; }

  bool TryPush(const T &item) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (count_ >= Capacity) {
      overflowCount_.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    ring_[tail_] = item;
    tail_ = (tail_ + 1) % Capacity;
    ++count_;
    approxCount_.store(count_, std::memory_order_release);
    return true;
  }

  bool TryPush(T &&item) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (count_ >= Capacity) {
      overflowCount_.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    ring_[tail_] = std::move(item);
    tail_ = (tail_ + 1) % Capacity;
    ++count_;
    approxCount_.store(count_, std::memory_order_release);
    return true;
  }

  bool TryPop(T &out) {
    if (approxCount_.load(std::memory_order_acquire) == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (count_ == 0) {
      return false;
    }
    out = std::move(ring_[head_]);
    ring_[head_] = T{};
    head_ = (head_ + 1) % Capacity;
    --count_;
    approxCount_.store(count_, std::memory_order_release);
    return true;
  }

  template <typename Container>
  size_t Drain(Container &out, size_t maxItems = Capacity) {
    if (approxCount_.load(std::memory_order_acquire) == 0) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    size_t drained = 0;
    while (count_ > 0 && drained < maxItems) {
      out.push_back(std::move(ring_[head_]));
      ring_[head_] = T{};
      head_ = (head_ + 1) % Capacity;
      --count_;
      ++drained;
    }
    approxCount_.store(count_, std::memory_order_release);
    return drained;
  }

  size_t Size() const {
    return approxCount_.load(std::memory_order_acquire);
  }

  bool Empty() const {
    return approxCount_.load(std::memory_order_acquire) == 0;
  }

  uint64_t OverflowCount() const {
    return overflowCount_.load(std::memory_order_relaxed);
  }

  void Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < Capacity; ++i) {
      ring_[i] = T{};
    }
    head_ = 0;
    tail_ = 0;
    count_ = 0;
    approxCount_.store(0, std::memory_order_release);
  }

private:
  std::array<T, Capacity> ring_{};
  size_t head_ = 0;
  size_t tail_ = 0;
  size_t count_ = 0;
  std::atomic<size_t> approxCount_{0};
  std::atomic<uint64_t> overflowCount_{0};
  mutable std::mutex mutex_;
};

} // namespace Synaptix

class SynaptixCore {
public:
  using AsyncDbTaskFn = std::function<void(void * /*SQLHDBC*/)>;
  using NetLoopOverrideFn = void(__fastcall *)(void *pNetProcess,
                                               void(__fastcall *orig)(void *));

  // Global Player Registry (for Ghost/Proxy logic)
  static std::vector<void *> g_PlayerList;
  static void AddPlayer(void *pPlayer);
  static void RemovePlayer(void *pPlayer);
  static void *GetPlayerBySerial(unsigned int dwSerial);

  // Core Functionality
  static void Start();
  static void Install();
  static int Native_GetLevel(void *pPlayer);
  static int GetMinLevel_3rdClass();
  static int GetMinLevel_MasterSkill();
  static void ResolveRates(); // Dynamic Resolution of Rate Globals
  static void DeployDatabaseConfig(); // Synchronous Data Source setup
  static int GetCoreMode();     // Checks Synaptix.CoreMode (1=Release, 2=Dev)
  static bool IsDebugMode();    // Wrapper for CoreMode == 2
  static void SetDebugMode(bool enable);
  static void SetGlobalRate(const char *type, float value); // Setter for Lua
  static void ReapplyRates(); // Re-apply cached rates (Post-Native Call)

  // Shared Async ODBC DB Worker + Bounded MPSC Queue (ZS.2 / ZS.8)
  static void StartAsyncDbWorker();
  static void ShutdownAsyncDbWorker();
  static bool SubmitAsyncDbTask(AsyncDbTaskFn task);
  static uint64_t GetAsyncDbOverflowCount();
  static void ResetAsyncDbConnection();

  // Main-Loop Tick & Hoisted Timestamp (ZS.5)
  static void OnMainLoopTick();
  static uint32_t GetTickUnixTime();
  static void SetTickUnixTime(uint32_t nowSec);
  static void SetNetLoopOverride(NetLoopOverrideFn fn);

  // Memory Bounds
  static uintptr_t GetExeBase();
  static uintptr_t GetExeEnd();

  // Session Token (from Command Line /synx:)
  static void SetSessionToken(const char *token);
  static const char *GetSessionToken();
  static void ClearSessionToken();

  // Lazy Initialization
  static void SetupTriggerHook();
  
  // File Path Utilities
  static std::string GetAbsoluteFilePath(const std::string& relativePath);
};
