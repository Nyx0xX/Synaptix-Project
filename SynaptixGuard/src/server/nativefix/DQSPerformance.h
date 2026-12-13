#pragma once
#include <stdint.h>
#include <windows.h>
#include "core/Extension.h"

/**
 * @class Opt_DQSPerformance
 * @brief Unified Adaptive DQS Performance Suite (Time Budget + Smart Spin)
 */
class Opt_DQSPerformance : public ISynaptixExtension {
public:
    const char* GetName() override { return "Adaptive DQS Engine"; }
    void Install(uintptr_t baseAddr) override;

private:
    static void __fastcall Detour_OnDQSRun(void* pThis);
    static bool __fastcall Detour_PopNode_Front(void* pList, unsigned int* pData);

    // QPC Timers for microsecond precision
    static LARGE_INTEGER g_qpcFreq;
    static LARGE_INTEGER g_qpcStart;
    
    // Adaptive Metrics
    static long long g_TimeBudgetMicroseconds;
    static int g_ProcessedCount;
    static int g_LimitHitCount;
    static DWORD g_LastLogTick;
    static DWORD g_DQSThreadId;
};
