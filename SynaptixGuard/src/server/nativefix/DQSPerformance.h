#pragma once
#include <stdint.h>
#include <windows.h>
#include "core/Extension.h"

/**
 * @class Opt_DQSPerformance
 * @brief Unified Adaptive DQS Performance Suite (Batched QPC + Event Wakeup)
 */
class Opt_DQSPerformance : public ISynaptixExtension {
public:
  const char *GetName() override { return "Adaptive DQS Engine"; }
  void Install(uintptr_t baseAddr) override;
  static void Shutdown();

private:
  static void __fastcall Detour_DQSThread(void *pv);
  static void __fastcall Detour_OnDQSRun(void *pThis);
  static bool __fastcall Detour_PopNode_Front(void *pList, unsigned int *pData);
  static void *__fastcall Detour_PushDQSData(void *pThis,
                                             unsigned int dwAccountSerial,
                                             void *pidWorld,
                                             unsigned char byQryCase,
                                             char *pQryData, int nSize);

  static LARGE_INTEGER g_qpcFreq;
  static LARGE_INTEGER g_qpcStart;
  static HANDLE g_wakeEvent;

  static long long g_TimeBudgetMicroseconds;
  static int g_ProcessedCount;
  static int g_LimitHitCount;
  static DWORD g_LastLogTick;
  static DWORD g_DQSThreadId;
};
