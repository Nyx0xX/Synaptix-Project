#include "core/ThreadOptimizer.h"
#include <atomic>
#include <mmsystem.h>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace Core {
namespace ThreadOptimizer {

static std::atomic<bool> s_bActive{false};
static std::atomic<DWORD> s_mainThreadId{0};
static std::atomic<DWORD_PTR> s_mainCoreMask{0};
static std::atomic<bool> s_osRuntimeInit{false};
static std::atomic<bool> s_timerPeriodActive{false};
static std::atomic<bool> s_dpiSet{false};
static DWORD_PTR s_defaultProcessMask = 0;
static DWORD_PTR s_defaultSystemMask = 0;

void EnableDpiAwareness() {
  if (s_dpiSet.load(std::memory_order_acquire))
    return;

  // Use GetModuleHandleW inside DllMain/early init to avoid LoadLibrary under loader lock.
  HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
  if (!hUser32)
    return;

  using tSetProcessDpiAwarenessContext = BOOL(WINAPI *)(HANDLE);
  auto fnSetContext = reinterpret_cast<tSetProcessDpiAwarenessContext>(
      GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
  if (fnSetContext) {
    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (DPI_AWARENESS_CONTEXT)-4
    fnSetContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    s_dpiSet.store(true, std::memory_order_release);
    return;
  }

  using tSetProcessDPIAware = BOOL(WINAPI *)();
  auto fnLegacy = reinterpret_cast<tSetProcessDPIAware>(
      GetProcAddress(hUser32, "SetProcessDPIAware"));
  if (fnLegacy) {
    fnLegacy();
    s_dpiSet.store(true, std::memory_order_release);
  }
}

void CaptureMainThreadId(DWORD threadId) {
  if (threadId == 0)
    return;
  DWORD prev = s_mainThreadId.exchange(threadId, std::memory_order_acq_rel);
  if (prev != threadId && s_bActive.load(std::memory_order_acquire)) {
    Apply(true);
  }
}

DWORD GetMainThreadId() {
  return s_mainThreadId.load(std::memory_order_acquire);
}

static DWORD_PTR GetPCoreAffinityMask() {
  DWORD length = 0;
  if (!GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length) &&
      GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
    return 0;
  }

  std::vector<BYTE> buffer(length);
  if (!GetLogicalProcessorInformationEx(
          RelationProcessorCore,
          reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
          &length)) {
    return 0;
  }

  BYTE maxEfficiency = 0;
  DWORD offset = 0;
  while (offset < length) {
    auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(
        buffer.data() + offset);
    if (info->Relationship == RelationProcessorCore) {
      if (info->Processor.EfficiencyClass > maxEfficiency) {
        maxEfficiency = info->Processor.EfficiencyClass;
      }
    }
    offset += info->Size;
  }

  if (maxEfficiency == 0) {
    return 0;
  }

  DWORD_PTR pCoreMask = 0;
  offset = 0;
  while (offset < length) {
    auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(
        buffer.data() + offset);
    if (info->Relationship == RelationProcessorCore &&
        info->Processor.EfficiencyClass == maxEfficiency) {
      for (WORD g = 0; g < info->Processor.GroupCount; ++g) {
        pCoreMask |= static_cast<DWORD_PTR>(info->Processor.GroupMask[g].Mask);
      }
    }
    offset += info->Size;
  }

  return pCoreMask;
}

static DWORD_PTR PickSingleMainCoreMask(DWORD_PTR systemMask) {
  DWORD_PTR candidates = GetPCoreAffinityMask() & systemMask;
  if (candidates == 0)
    candidates = systemMask;
  if (candidates == 0)
    return 0;
  // Isolate the lowest set bit so only a single logical core is reserved for RF main thread.
  return candidates & (0 - candidates);
}

void InitOsRuntime() {
  bool expected = false;
  if (!s_osRuntimeInit.compare_exchange_strong(expected, true,
                                               std::memory_order_acq_rel)) {
    return;
  }

  EnableDpiAwareness();

  if (timeBeginPeriod(1) == TIMERR_NOERROR) {
    s_timerPeriodActive.store(true, std::memory_order_release);
  }

  // Enable Low Fragmentation Heap (LFH = 2) on all process heaps.
  DWORD heapCount = GetProcessHeaps(0, nullptr);
  if (heapCount > 0) {
    std::vector<HANDLE> heaps(heapCount + 4, nullptr);
    DWORD actual = GetProcessHeaps(static_cast<DWORD>(heaps.size()), heaps.data());
    ULONG heapFragValue = 2;
    for (DWORD i = 0; i < actual; ++i) {
      if (heaps[i]) {
        HeapSetInformation(heaps[i], HeapCompatibilityInformation,
                           &heapFragValue, sizeof(heapFragValue));
      }
    }
  }
}

void Apply(bool bEnable) {
  InitOsRuntime();

  HANDLE hProcess = GetCurrentProcess();
  if (s_defaultProcessMask == 0) {
    GetProcessAffinityMask(hProcess, &s_defaultProcessMask, &s_defaultSystemMask);
  }

  const DWORD mainTid = s_mainThreadId.load(std::memory_order_acquire);
  HANDLE hMainThread = nullptr;
  bool closeMainHandle = false;
  if (mainTid != 0) {
    hMainThread = OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION,
                             FALSE, mainTid);
    closeMainHandle = (hMainThread != nullptr);
  }

  if (bEnable) {
    SetPriorityClass(hProcess, ABOVE_NORMAL_PRIORITY_CLASS);

    // Pin ONLY the RF main thread (never SetProcessAffinityMask, which would starve workers).
    DWORD_PTR mainMask = PickSingleMainCoreMask(s_defaultSystemMask);
    if (hMainThread) {
      SetThreadPriority(hMainThread, THREAD_PRIORITY_ABOVE_NORMAL);
      if (mainMask != 0) {
        SetThreadAffinityMask(hMainThread, mainMask);
      }
    }
    s_mainCoreMask.store(mainMask, std::memory_order_release);
    s_bActive.store(true, std::memory_order_release);
  } else {
    SetPriorityClass(hProcess, NORMAL_PRIORITY_CLASS);
    if (hMainThread) {
      SetThreadPriority(hMainThread, THREAD_PRIORITY_NORMAL);
      if (s_defaultSystemMask != 0) {
        SetThreadAffinityMask(hMainThread, s_defaultSystemMask);
      }
    }
    s_mainCoreMask.store(0, std::memory_order_release);
    s_bActive.store(false, std::memory_order_release);
  }

  if (closeMainHandle && hMainThread) {
    CloseHandle(hMainThread);
  }
}

bool IsActive() {
  return s_bActive.load(std::memory_order_acquire);
}

DWORD_PTR GetMainThreadAffinityMask() {
  return s_mainCoreMask.load(std::memory_order_acquire);
}

DWORD_PTR GetWorkerAffinityMask() {
  if (s_defaultSystemMask == 0) {
    GetProcessAffinityMask(GetCurrentProcess(), &s_defaultProcessMask,
                           &s_defaultSystemMask);
  }
  const DWORD_PTR mainMask = s_mainCoreMask.load(std::memory_order_acquire);
  const DWORD_PTR workers = s_defaultSystemMask & ~mainMask;
  return (workers != 0) ? workers : s_defaultSystemMask;
}

void Shutdown() {
  if (s_bActive.load(std::memory_order_acquire)) {
    Apply(false);
  }
  if (s_timerPeriodActive.exchange(false, std::memory_order_acq_rel)) {
    timeEndPeriod(1);
  }
}

} // namespace ThreadOptimizer
} // namespace Core
