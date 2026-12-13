#include "mods/MasterSkillForce.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "hooks/Patches.h"
#include "core/Logger.h"
#include "core/Core.h"

namespace Mods {
namespace MasterSkills {

// [INTERNAL TYPES]
typedef void* (__fastcall* tGetRecord)(void* pTable, int nIndex);
static tGetRecord OriginalGetRecord = (tGetRecord)(RVA::GetRecord + (uintptr_t)GetModuleHandle(NULL));

typedef char(__fastcall* tIsSFActableByClass)(void* pThis, unsigned char byEffectCode, void* pSFFld);
static tIsSFActableByClass OriginalIsSFActableByClass = nullptr;

typedef bool(__fastcall* tIsDelay)(void* pThis, unsigned char byCode, unsigned short wIndex, unsigned char byMastery);
static tIsDelay OriginalIsDelay = nullptr;

typedef void(__fastcall* tSetDelay)(void* pThis, unsigned char byCode, unsigned short wIndex, unsigned char byMastery, unsigned int dwDelayTime, unsigned int dwDurTime);
static tSetDelay OriginalSetDelay = nullptr;

// [DYNAMIC LOGIC]
// Ultra Dynamic Decoupler: Detects Tier (m_nLv) and redirects Mastery for Master Skills
unsigned char GetTierAdjustedMastery(unsigned char byCode, unsigned short wIndex, unsigned char byMastery) {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    uintptr_t g_Main = base + RVA::g_Main;
    uintptr_t pTable = g_Main + RVA::g_Main_Table_Offset + (byCode * 0x20);

    void* pRecord = OriginalGetRecord((void*)pTable, wIndex);
    if (!pRecord) return byMastery;

    int nTier = *(int*)((uintptr_t)pRecord + RVA::FLD_Lv_Offset);

    // Only redirect Tier 3 (Master) to Slot 150+ to avoid collision with 'spoofed' Category 1
    if (nTier == 3) {
        if (SynaptixCore::IsDebugMode()) {
            printf("[Mod::MasterSkills] REDIRECT: Code=%d Index=%d | Core Mastery: %d -> %d (Tier=%d)\n", 
                byCode, wIndex, byMastery, byMastery + 150, nTier);
        }
        return byMastery + 150;
    }

    return byMastery;
}

// [HOOK] IsDelay (RVA: 0x5EE70)
bool __fastcall Detour_IsDelay(void* pThis, unsigned char byCode, unsigned short wIndex, unsigned char byMastery) {
    unsigned char effectiveMastery = GetTierAdjustedMastery(byCode, wIndex, byMastery);
    return OriginalIsDelay(pThis, byCode, wIndex, effectiveMastery);
}

// [HOOK] SetDelay (RVA: 0x5EA80)
void __fastcall Detour_SetDelay(void* pThis, unsigned char byCode, unsigned short wIndex, unsigned char byMastery, unsigned int dwDelayTime, unsigned int dwDurTime) {
    unsigned char effectiveMastery = GetTierAdjustedMastery(byCode, wIndex, byMastery);
    OriginalSetDelay(pThis, byCode, wIndex, effectiveMastery, dwDelayTime, dwDurTime);
}

// [HOOK] IsSFActableByClass (RVA: 0x70170)
char __fastcall Detour_IsSFActableByClass(void* pThis, unsigned char byEffectCode, void* pSFFld) {
    // 1. Get Character Context
    unsigned char* pActiveGrade = (unsigned char*)((uintptr_t)pThis + 0x754);
    unsigned char dbGrade = *(unsigned char*)((uintptr_t)pThis + 0x7C4); 
    int level = SynaptixCore::Native_GetLevel(pThis);
    
    // 2. Resolve Authorization Requirements (Dynamic from Lua)
    int requiredLevel = SynaptixCore::GetMinLevel_MasterSkill();
    bool isEvolutionAuthorized = (level >= requiredLevel && dbGrade == 3);

    // 3. Grade Synchronization (Sync RAM with DB for high-level characters)
    if (isEvolutionAuthorized && *pActiveGrade < 3) {
        *pActiveGrade = 3;
    }

    // 4. Native Validation
    char result = OriginalIsSFActableByClass(pThis, byEffectCode, pSFFld);
    
    // 5. Bypass Logic: Only grant bypass if the character is truly authorized (Level + Job)
    if (result == 0 && isEvolutionAuthorized) {
        return 1; 
    }

    return result;
}

void Install() {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    if (!base) return;

    if (SynaptixCore::IsDebugMode()) {
        SynaptixLog(" [Mod::MasterSkills] Initializing Dynamic Authorization (V7)...");
    }

    // 1. Cooldown Decoupler Hooks
    MH_CreateHook((LPVOID)(base + RVA::IsDelay), &Detour_IsDelay, (LPVOID *)&OriginalIsDelay);
    MH_EnableHook((LPVOID)(base + RVA::IsDelay));

    MH_CreateHook((LPVOID)(base + RVA::SetDelay), &Detour_SetDelay, (LPVOID *)&OriginalSetDelay);
    MH_EnableHook((LPVOID)(base + RVA::SetDelay));

    // 2. Class Validation Hook
    MH_CreateHook((LPVOID)(base + RVA::IsSFActableByClass), &Detour_IsSFActableByClass, (LPVOID *)&OriginalIsSFActableByClass);
    MH_EnableHook((LPVOID)(base + RVA::IsSFActableByClass));

    if (SynaptixCore::IsDebugMode()) {
        SynaptixLog(" [Mod::MasterSkills] Clean Deployment Successful.");
    }
}

} // namespace MasterSkills
} // namespace Mods
