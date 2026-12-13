#include "core/ThreadOptimizer.h"
#include <windows.h>
#include <vector>

namespace Core {
namespace ThreadOptimizer {

static bool s_bActive = false;
static DWORD_PTR s_defaultProcessMask = 0;
static DWORD_PTR s_defaultSystemMask = 0;

static DWORD_PTR GetPCoreAffinityMask() {
  DWORD length = 0;
  if (!GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length) &&
      GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
    return 0;
  }

  std::vector<BYTE> buffer(length);
  if (!GetLogicalProcessorInformationEx(RelationProcessorCore,
                                        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
                                        &length)) {
    return 0;
  }

  // Pass 1: Determine maximum efficiency class (P-Cores have highest value on hybrid CPUs)
  BYTE maxEfficiency = 0;
  DWORD offset = 0;
  while (offset < length) {
    auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
    if (info->Relationship == RelationProcessorCore) {
      if (info->Processor.EfficiencyClass > maxEfficiency) {
        maxEfficiency = info->Processor.EfficiencyClass;
      }
    }
    offset += info->Size;
  }

  // If no hybrid cores detected (all EfficiencyClass == 0), don't restrict mask
  if (maxEfficiency == 0) {
    return 0;
  }

  // Pass 2: Build mask of logical processors belonging to P-Cores
  DWORD_PTR pCoreMask = 0;
  offset = 0;
  while (offset < length) {
    auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
    if (info->Relationship == RelationProcessorCore && info->Processor.EfficiencyClass == maxEfficiency) {
      for (WORD g = 0; g < info->Processor.GroupCount; ++g) {
        pCoreMask |= static_cast<DWORD_PTR>(info->Processor.GroupMask[g].Mask);
      }
    }
    offset += info->Size;
  }

  return pCoreMask;
}

void Apply(bool bEnable) {
  HANDLE hProcess = GetCurrentProcess();

  if (s_defaultProcessMask == 0) {
    GetProcessAffinityMask(hProcess, &s_defaultProcessMask, &s_defaultSystemMask);
  }

  if (bEnable) {
    // 1. Elevate Process Priority to Above Normal
    SetPriorityClass(hProcess, ABOVE_NORMAL_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

    // 2. Lock Affinity to P-Cores on hybrid CPUs (Intel 12th/13th/14th Gen)
    DWORD_PTR pCoreMask = GetPCoreAffinityMask();
    if (pCoreMask != 0) {
      SetProcessAffinityMask(hProcess, pCoreMask);
    }

    s_bActive = true;
  } else {
    // Revert to Normal Priority and system default affinity
    SetPriorityClass(hProcess, NORMAL_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);

    if (s_defaultSystemMask != 0) {
      SetProcessAffinityMask(hProcess, s_defaultSystemMask);
    }

    s_bActive = false;
  }
}

bool IsActive() {
  return s_bActive;
}

} // namespace ThreadOptimizer
} // namespace Core
