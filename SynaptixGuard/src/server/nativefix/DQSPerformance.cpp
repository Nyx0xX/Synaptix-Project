#include "nativefix/DQSPerformance.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Globals.h"
#include "core/Core.h"
#include <windows.h>
#include <timeapi.h>
#include <stdio.h>

#pragma comment(lib, "winmm.lib")

// --- Static Initialization ---
LARGE_INTEGER Opt_DQSPerformance::g_qpcFreq;
LARGE_INTEGER Opt_DQSPerformance::g_qpcStart;
long long Opt_DQSPerformance::g_TimeBudgetMicroseconds = 2000; // 2ms Default Budget
int Opt_DQSPerformance::g_ProcessedCount = 0;
int Opt_DQSPerformance::g_LimitHitCount = 0;
DWORD Opt_DQSPerformance::g_LastLogTick = 0;

DWORD Opt_DQSPerformance::g_DQSThreadId = 0;

typedef void(__fastcall *tOnDQSRun)(void* pThis);
static tOnDQSRun Original_OnDQSRun = nullptr;

typedef bool(__fastcall *tPopNode)(void* pList, unsigned int* pData);
static tPopNode Original_PopNode = nullptr;

/**
 * @brief Hook for CMainThread::OnDQSRun (RVA: 0x183330)
 * Replaces deaf/blind Sleep with a Smart Yield. 
 */
void __fastcall Opt_DQSPerformance::Detour_OnDQSRun(void* pThis) {
    if (!pThis) return;

    // Constantly record the current DQS Consumer Thread ID 
    g_DQSThreadId = GetCurrentThreadId();

    // Reset cycle metrics
    g_ProcessedCount = 0;
    QueryPerformanceCounter(&g_qpcStart);
    
    // Drain Queue
    Original_OnDQSRun(pThis);

    // [CPU ZEN OPTIMIZATION] - SAFE IDLE SPIN
    // Only yield CPU context completely if queue was totally empty.
    // If we processed items, let the OS schedule normally (fast spin mode).
    if (g_ProcessedCount == 0) {
        Sleep(1); 
    } else {
        // Prevent 100% Core lockup if not sleeping, optional yield
        // Sleep(0) instructs OS to switch context but keep thread ready.
        Sleep(0);
    }
}

/**
 * @brief Hook for CNetIndexList::PopNode_Front (RVA: 0x48440)
 * Uses high-precision Adaptive Time Budget draining.
 */
bool __fastcall Opt_DQSPerformance::Detour_PopNode_Front(void* pList, unsigned int* pData) {
    // SECURITY: PopNode_Front is a generic method used by MANY data structures in RFF.
    // We MUST ONLY throttle the actual DQS Consumer thread to avoid breaking logic (like network sockets).
    if (g_DQSThreadId != 0 && GetCurrentThreadId() == g_DQSThreadId) {
        // Check budget ONLY if we have processed at least 1 item
        if (g_ProcessedCount > 0) {
            LARGE_INTEGER qpcNow;
            QueryPerformanceCounter(&qpcNow);
            
            // Calculate microseconds safely
            long long elapsedMicroseconds = (qpcNow.QuadPart - g_qpcStart.QuadPart) * 1000000 / g_qpcFreq.QuadPart;
            
            if (elapsedMicroseconds >= g_TimeBudgetMicroseconds) {
                // Adaptive Logging (Rate Limited)
                g_LimitHitCount++;
                DWORD currentTick = GetTickCount();
                if (currentTick - g_LastLogTick > 10000) { // Log each 10 seconds if budget consistently hit
                    g_LastLogTick = currentTick;
                    if (SynaptixCore::IsDebugMode()) {
                        char szLog[256];
                        sprintf_s(szLog, sizeof(szLog), "[DQS-ENGINE] Adaptive Constraint: Reached %lld us budget. Processed: %d, LimitHits: %d", 
                                  g_TimeBudgetMicroseconds, g_ProcessedCount, g_LimitHitCount);
                        SynaptixLog(szLog);
                    }
                }
                
                // Breaking the drain allows OnDQSRun to return and breathe
                return false;
            }
        }

        // Call underlying native code to pop element from Data List
        bool result = Original_PopNode ? Original_PopNode(pList, pData) : false;
        if (result) {
            g_ProcessedCount++;
        }
        
        return result;
    }

    // Default fast-path for OTHER generic lists and network threads
    return Original_PopNode ? Original_PopNode(pList, pData) : false;
}

void Opt_DQSPerformance::Install(uintptr_t baseAddr) {
    if (RVA::OnDQSRun == 0 || RVA::PopNode_Front == 0) {
        SynaptixLog("[DQS-ENGINE] SKIPPED: Missing RVAs for Performance Suite.");
        return;
    }

    // Initialize High-Precision Timers
    timeBeginPeriod(1);
    QueryPerformanceFrequency(&g_qpcFreq);

    bool success = true;
    
    // [HOOK 1] Main DQS Loop (Resets & Sleep)
    if (MH_CreateHook((LPVOID)(baseAddr + RVA::OnDQSRun), &Detour_OnDQSRun, (LPVOID*)&Original_OnDQSRun) != MH_OK) {
        SynaptixLog("[DQS-ENGINE] Failed to hook OnDQSRun!");
        success = false;
    }

    // [HOOK 2] DQS Queue Popping (Throttling)
    if (MH_CreateHook((LPVOID)(baseAddr + RVA::PopNode_Front), &Detour_PopNode_Front, (LPVOID*)&Original_PopNode) != MH_OK) {
        SynaptixLog("[DQS-ENGINE] Failed to hook PopNode_Front!");
        success = false;
    }

    if (success) {
        MH_EnableHook((LPVOID)(baseAddr + RVA::OnDQSRun));
        MH_EnableHook((LPVOID)(baseAddr + RVA::PopNode_Front));
        if (SynaptixCore::IsDebugMode()) {
            printf("%-20s %s\n", "[Synaptix::Optimize]", "DQS Performance Adaptive Mod Enabled!");
        } else {
            printf("%-20s %s\n", "[Synaptix::Optimize]", "Server performance has been accelerated.");
        }
    }
}
