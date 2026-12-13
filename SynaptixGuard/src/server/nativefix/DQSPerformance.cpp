#include "nativefix/DQSPerformance.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include <atomic>
#include <stdio.h>
#include <timeapi.h>
#include <windows.h>

#pragma comment(lib, "winmm.lib")

LARGE_INTEGER Opt_DQSPerformance::g_qpcFreq = {};
LARGE_INTEGER Opt_DQSPerformance::g_qpcStart = {};
HANDLE Opt_DQSPerformance::g_wakeEvent = nullptr;
long long Opt_DQSPerformance::g_TimeBudgetMicroseconds = 2000; // 2ms budget
int Opt_DQSPerformance::g_ProcessedCount = 0;
int Opt_DQSPerformance::g_LimitHitCount = 0;
DWORD Opt_DQSPerformance::g_LastLogTick = 0;
DWORD Opt_DQSPerformance::g_DQSThreadId = 0;

namespace {
std::atomic<bool> g_dqsShuttingDown{false};
}

typedef void(__fastcall *tDQSThread)(void *pv);
static tDQSThread Original_DQSThread = nullptr;

typedef void(__fastcall *tOnDQSRun)(void *pThis);
static tOnDQSRun Original_OnDQSRun = nullptr;

typedef bool(__fastcall *tPopNode)(void *pList, unsigned int *pData);
static tPopNode Original_PopNode = nullptr;

typedef void *(__fastcall *tPushDQSData)(void *pThis,
                                         unsigned int dwAccountSerial,
                                         void *pidWorld,
                                         unsigned char byQryCase,
                                         char *pQryData, int nSize);
static tPushDQSData Original_PushDQSData = nullptr;

void *__fastcall Opt_DQSPerformance::Detour_PushDQSData(
    void *pThis, unsigned int dwAccountSerial, void *pidWorld,
    unsigned char byQryCase, char *pQryData, int nSize) {
  void *res = Original_PushDQSData
                  ? Original_PushDQSData(pThis, dwAccountSerial, pidWorld,
                                         byQryCase, pQryData, nSize)
                  : nullptr;
  if (res && g_wakeEvent) {
    SetEvent(g_wakeEvent);
  }
  return res;
}

void __fastcall Opt_DQSPerformance::Detour_DQSThread(void *pv) {
  if (!pv) {
    return;
  }
  if (!g_wakeEvent) {
    g_wakeEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  }

  g_DQSThreadId = GetCurrentThreadId();
  auto *pbDqsThread = reinterpret_cast<volatile uint8_t *>(
      static_cast<uint8_t *>(pv) + RVA::OFF_CMAIN_BDQSTHREAD);

  // Preserve native DQS log setup if called from thread entry; otherwise Original_OnDQSRun handles work.
  while (*pbDqsThread != 0 && !g_dqsShuttingDown.load(std::memory_order_acquire)) {
    g_ProcessedCount = 0;
    QueryPerformanceCounter(&g_qpcStart);
    if (Original_OnDQSRun) {
      Original_OnDQSRun(pv);
    }
    if (g_ProcessedCount == 0 && g_wakeEvent) {
      WaitForSingleObject(g_wakeEvent, 10);
    }
  }

  if (Original_DQSThread && *pbDqsThread == 0) {
    Original_DQSThread(pv);
  }
}

/**
 * @brief Hook for CMainThread::OnDQSRun (RVA: 0x183330)
 * Drains queued DB queries and uses Win32 Event wakeup instead of Sleep(1) polling.
 */
void __fastcall Opt_DQSPerformance::Detour_OnDQSRun(void *pThis) {
  if (!pThis || !Original_OnDQSRun) {
    return;
  }

  g_DQSThreadId = GetCurrentThreadId();

  g_ProcessedCount = 0;
  QueryPerformanceCounter(&g_qpcStart);

  Original_OnDQSRun(pThis);

  if (g_ProcessedCount == 0 && g_wakeEvent &&
      !g_dqsShuttingDown.load(std::memory_order_acquire)) {
    const DWORD waitRes = WaitForSingleObject(g_wakeEvent, 10);
    if (waitRes == WAIT_OBJECT_0 &&
        !g_dqsShuttingDown.load(std::memory_order_acquire)) {
      // Immediately drain newly pushed work before native DQSThread hits its trailing Sleep(1).
      g_ProcessedCount = 0;
      QueryPerformanceCounter(&g_qpcStart);
      Original_OnDQSRun(pThis);
    }
  }
}

/**
 * @brief Hook for CNetIndexList::PopNode_Front (RVA: 0x48440)
 * Batches QueryPerformanceCounter every 16 items ((g_ProcessedCount & 15) == 0).
 */
bool __fastcall Opt_DQSPerformance::Detour_PopNode_Front(void *pList,
                                                         unsigned int *pData) {
  if (g_DQSThreadId != 0 && GetCurrentThreadId() == g_DQSThreadId) {
    if (g_ProcessedCount > 0 && (g_ProcessedCount & 15) == 0 &&
        g_qpcFreq.QuadPart > 0) {
      LARGE_INTEGER qpcNow;
      QueryPerformanceCounter(&qpcNow);

      const long long elapsedMicroseconds =
          (qpcNow.QuadPart - g_qpcStart.QuadPart) * 1000000LL /
          g_qpcFreq.QuadPart;

      if (elapsedMicroseconds >= g_TimeBudgetMicroseconds) {
        g_LimitHitCount++;
        const DWORD currentTick = GetTickCount();
        if (currentTick - g_LastLogTick > 10000) {
          g_LastLogTick = currentTick;
          if (SynaptixCore::IsDebugMode()) {
            char szLog[256];
            sprintf_s(szLog, sizeof(szLog),
                      "[DQS-ENGINE] Adaptive Constraint: Reached %lld us "
                      "budget. Processed: %d, LimitHits: %d",
                      g_TimeBudgetMicroseconds, g_ProcessedCount,
                      g_LimitHitCount);
            SynaptixLog(szLog);
          }
        }
        return false;
      }
    }

    const bool result =
        Original_PopNode ? Original_PopNode(pList, pData) : false;
    if (result) {
      g_ProcessedCount++;
    }
    return result;
  }

  return Original_PopNode ? Original_PopNode(pList, pData) : false;
}

void Opt_DQSPerformance::Install(uintptr_t baseAddr) {
  if (RVA::OnDQSRun == 0 || RVA::PopNode_Front == 0) {
    SynaptixLog("[DQS-ENGINE] SKIPPED: Missing RVAs for Performance Suite.");
    return;
  }

  g_dqsShuttingDown.store(false, std::memory_order_release);
  timeBeginPeriod(1);
  QueryPerformanceFrequency(&g_qpcFreq);
  if (!g_wakeEvent) {
    g_wakeEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  }

  bool success = true;

  if (MH_CreateHook(reinterpret_cast<LPVOID>(baseAddr + RVA::OnDQSRun),
                    &Detour_OnDQSRun,
                    reinterpret_cast<LPVOID *>(&Original_OnDQSRun)) != MH_OK) {
    SynaptixLog("[DQS-ENGINE] Failed to hook OnDQSRun!");
    success = false;
  }

  if (MH_CreateHook(reinterpret_cast<LPVOID>(baseAddr + RVA::PopNode_Front),
                    &Detour_PopNode_Front,
                    reinterpret_cast<LPVOID *>(&Original_PopNode)) != MH_OK) {
    SynaptixLog("[DQS-ENGINE] Failed to hook PopNode_Front!");
    success = false;
  }

  if (RVA::CMainThread_PushDQSData != 0) {
    if (MH_CreateHook(
            reinterpret_cast<LPVOID>(baseAddr + RVA::CMainThread_PushDQSData),
            &Detour_PushDQSData,
            reinterpret_cast<LPVOID *>(&Original_PushDQSData)) == MH_OK) {
      MH_EnableHook(
          reinterpret_cast<LPVOID>(baseAddr + RVA::CMainThread_PushDQSData));
    }
  }

  if (RVA::CMainThread_DQSThread != 0) {
    if (MH_CreateHook(
            reinterpret_cast<LPVOID>(baseAddr + RVA::CMainThread_DQSThread),
            &Detour_DQSThread,
            reinterpret_cast<LPVOID *>(&Original_DQSThread)) == MH_OK) {
      MH_EnableHook(
          reinterpret_cast<LPVOID>(baseAddr + RVA::CMainThread_DQSThread));
    }
  }

  if (success) {
    MH_EnableHook(reinterpret_cast<LPVOID>(baseAddr + RVA::OnDQSRun));
    MH_EnableHook(reinterpret_cast<LPVOID>(baseAddr + RVA::PopNode_Front));
    if (SynaptixCore::IsDebugMode()) {
      printf("%-20s %s\n", "[Synaptix::Optimize]",
             "DQS Performance Adaptive Mod Enabled (Batched QPC + Event Wakeup)!");
    } else {
      printf("%-20s %s\n", "[Synaptix::Optimize]",
             "Server performance has been accelerated.");
    }
  }
}

void Opt_DQSPerformance::Shutdown() {
  g_dqsShuttingDown.store(true, std::memory_order_release);
  if (g_wakeEvent) {
    SetEvent(g_wakeEvent);
    CloseHandle(g_wakeEvent);
    g_wakeEvent = nullptr;
  }
}
