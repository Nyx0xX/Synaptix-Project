#include <Windows.h>
#include <atomic>
#include <mutex>
#include <stdio.h>
#include "mods/MoneyLimit.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"

// Globals from SynaptixCore/Hooks
extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

static std::atomic<unsigned int> g_CachedMaxDalant{2000000000};
static std::atomic<unsigned int> g_CachedMaxGold{500000};

// Function signatures from pseudo-code verified by user
// bool __fastcall CanAddMoneyForMaxLimMoney(unsigned __int64 ui64AddMoney, unsigned __int64 ui64HasMoney)
typedef bool(__fastcall *tCanAddMoney)(unsigned __int64 ui64Add, unsigned __int64 ui64Has);

tCanAddMoney fpCanAddMoney = nullptr;
tCanAddMoney fpCanAddGold = nullptr;

// Helper to get limit from Lua config
static unsigned int GetLimitFromLua(const char* field, unsigned int nativeDefault) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    if (!L_Main) return nativeDefault;

    unsigned int result = nativeDefault;
    
    // Get _G.PlayerLimitConfig
    lua_getglobal(L_Main, "PlayerLimitConfig");
    if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, field);
        if (lua_isnumber(L_Main, -1)) {
            result = (unsigned int)lua_tonumber(L_Main, -1);
        }
        lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);

    return result;
}

static void RefreshMoneyCaps() {
    g_CachedMaxDalant.store(GetLimitFromLua("MaxDalant", 2000000000), std::memory_order_relaxed);
    g_CachedMaxGold.store(GetLimitFromLua("MaxGold", 500000), std::memory_order_relaxed);
}

// Detour implementation: Check against cached Lua Config
bool __fastcall hkCanAddMoney(unsigned __int64 ui64Add, unsigned __int64 ui64Has) {
    unsigned int limit = g_CachedMaxDalant.load(std::memory_order_relaxed);
    
    if (ui64Add > (unsigned __int64)limit) return false;
    if (ui64Has <= (unsigned __int64)limit) {
        return ui64Add <= ((unsigned __int64)limit - ui64Has);
    }
    return false;
}

bool __fastcall hkCanAddGold(unsigned __int64 ui64Add, unsigned __int64 ui64Has) {
    unsigned int limit = g_CachedMaxGold.load(std::memory_order_relaxed);

    if (ui64Add > (unsigned __int64)limit) return false;
    if (ui64Has <= (unsigned __int64)limit) {
        return ui64Add <= ((unsigned __int64)limit - ui64Has);
    }
    return false;
}

// ------------------------------------------------------------------------------------
// Memory Patcher: Hunts down 2 Billion Constants inside specific Functions!
// ------------------------------------------------------------------------------------
static void PatchFunctionConstant(uintptr_t funcStart, size_t scanLimit, DWORD oldVal, DWORD newVal) {
    if (funcStart == 0) return;
    
    BYTE* pMem = (BYTE*)funcStart;
    int patchCount = 0;
    
    for (size_t i = 0; i < scanLimit - 4; ++i) {
        // Read 4 bytes safely
        if (*(DWORD*)(pMem + i) == oldVal) {
            DWORD oldProtect;
            if (VirtualProtect(pMem + i, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *(DWORD*)(pMem + i) = newVal;
                VirtualProtect(pMem + i, 4, oldProtect, &oldProtect);
                patchCount++;
                i += 3; // Skip next 3 bytes since we already evaluated them
            }
        }
    }
    
    // Clean production console: Suppress debug byte-patch logging
    // printf("[Synaptix] Byte-Patch: Found %d instances of %u at 0x%llX. Replaced with %u.\n", 
    //        patchCount, oldVal, (unsigned long long)funcStart, newVal);
}

// ------------------------------------------------------------------------------------
// Global Memory Double Patcher: Hunts down highly specific Float/Double constants!
// Uses VirtualQuery to safely scan only committed memory pages to prevent crashes.
// ------------------------------------------------------------------------------------
static void PatchGlobalDoubleConstant(uintptr_t scanStart, size_t scanLimit, double oldVal, double newVal) {
    if (scanStart == 0) return;
    
    // Read raw bits mapped from IEEE-754 format
    UINT64 oldValBits = *(UINT64*)&oldVal;
    UINT64 newValBits = *(UINT64*)&newVal;
    
    int patchCount = 0;
    uintptr_t currentAddr = scanStart;
    uintptr_t endAddr = scanStart + scanLimit;
    MEMORY_BASIC_INFORMATION mbi;

    while (currentAddr < endAddr && VirtualQuery((LPCVOID)currentAddr, &mbi, sizeof(mbi))) {
        // Only scan committed pages that are readable (bypass guard pages or no-access pages)
        if (mbi.State == MEM_COMMIT && 
            (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) &&
            !(mbi.Protect & PAGE_GUARD)) 
        {
            BYTE* pMem = (BYTE*)mbi.BaseAddress;
            size_t regionSize = mbi.RegionSize;
            
            // Adjust bounds if the region overflows our scanLimit
            if ((uintptr_t)pMem + regionSize > endAddr) {
                regionSize = endAddr - (uintptr_t)pMem;
            }

            for (size_t i = 0; i < regionSize - 8; i += 8) {
                if (*(UINT64*)(pMem + i) == oldValBits) {
                    DWORD oldProtect;
                    if (VirtualProtect(pMem + i, 8, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                        *(UINT64*)(pMem + i) = newValBits;
                        VirtualProtect(pMem + i, 8, oldProtect, &oldProtect);
                        patchCount++;
                    }
                }
            }
        }
        currentAddr = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    }
    
    // Clean production console: Suppress debug double-patch logging
    // printf("[Synaptix] Byte-Patch: Found %d instances of double %.1f. Replaced with %.1f.\n", 
    //        patchCount, oldVal, newVal);
}

void SynaptixMoneyLimit::Install() {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    bool hookOK = true;

    // 1. MinHook for in-game transaction validations
    if (MH_CreateHook((LPVOID)(base + RVA::CanAddMoneyForMaxLimMoney), &hkCanAddMoney, (LPVOID *)&fpCanAddMoney) != MH_OK) {
        hookOK = false;
    }
    if (MH_CreateHook((LPVOID)(base + RVA::CanAddMoneyForMaxLimGold), &hkCanAddGold, (LPVOID *)&fpCanAddGold) != MH_OK) {
        hookOK = false;
    }
    
    // 2. The Hacker Way: Dynamic Assembly Byte-Patching
    // We scan the specific RVA regions for the hardcoded 2B and 500K clamps and overwrite them!
    RefreshMoneyCaps();
    unsigned int maxDalant = g_CachedMaxDalant.load(std::memory_order_relaxed);
    unsigned int maxGold = g_CachedMaxGold.load(std::memory_order_relaxed);


    
    // Patch CUserDB::DataValidCheckRevise (Massive 576-line function, ~20KB buffer)
    PatchFunctionConstant(base + RVA::DataValidCheckRevise, 20000, 2000000000, maxDalant);
    PatchFunctionConstant(base + RVA::DataValidCheckRevise, 20000, 500000, maxGold);
    
    // Patch CPlayer::AddDalant (~1KB buffer)
    PatchFunctionConstant(base + RVA::AddDalant, 1000, 2000000000, maxDalant);
    
    // Patch CPlayer::dev_dalant (~1KB buffer)
    PatchFunctionConstant(base + RVA::dev_dalant, 1000, 2000000000, maxDalant);
    
    // Patch CPlayer::AddGold (~1KB buffer)
    PatchFunctionConstant(base + RVA::AddGold, 1000, 500000, maxGold);
    
    // Patch CPlayer::dev_gold (~1KB buffer)
    PatchFunctionConstant(base + RVA::dev_gold, 1000, 500000, maxGold);

    // Patch CUserDB::Reged_Char_Complete (~5KB buffer). Clamps Lobby UI display.
    PatchFunctionConstant(base + RVA::Reged_Char_Complete, 5000, 2000000000, maxDalant);
    PatchFunctionConstant(base + RVA::Reged_Char_Complete, 5000, 500000, maxGold);
    
    // Patch Bank Limits (Already static pointers, we just rewrite them)
    DWORD oldProtect;
    if (VirtualProtect((LPVOID)(base + RVA::BankDalantMax), 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        *(DWORD*)(base + RVA::BankDalantMax) = maxDalant;
        VirtualProtect((LPVOID)(base + RVA::BankDalantMax), 4, oldProtect, &oldProtect);
    }
    if (VirtualProtect((LPVOID)(base + RVA::BankGoldMax), 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        *(DWORD*)(base + RVA::BankGoldMax) = maxGold;
        VirtualProtect((LPVOID)(base + RVA::BankGoldMax), 4, oldProtect, &oldProtect);
    }

    if (hookOK && MH_EnableHook(MH_ALL_HOOKS) == MH_OK) {
        if (SynaptixCore::IsDebugMode()) {
            printf("%-20s %s\n", "[Synaptix::Mods]", "PlayerMoneyLimit applied successfully.");
        }
    } else {
        printf("[Synaptix] PlayerMoneyLimit: FAILED to install transaction hooks.\n");
    }
}
