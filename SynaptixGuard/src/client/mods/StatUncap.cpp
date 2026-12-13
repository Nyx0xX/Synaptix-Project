#include "mods/StatUncap.h"
#include "protocol/StatUncapProtocol.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <windows.h>
#include <cstdio>

namespace Mods {

// ============================================================================
// TYPEDEFS & FUNCTION POINTERS
// ============================================================================

// Engine UI Text Setter
typedef int(__thiscall *t_SetTextControl)(char *pCtrl, const char *str);
static const uintptr_t ADDR_SET_TEXT_CTRL = 0x006180F0;

// Player State & Utility
typedef bool(__thiscall *t_Sub4090B0)(void *thisPtr, unsigned char a2);
typedef DWORD(__thiscall *t_Sub44ED20)(void *pObj, const char *name);
static const uintptr_t ADDR_IS_PLAYER_READY = 0x004090B0;
static const uintptr_t ADDR_NOTIFY_STAT_CHG = 0x0044ED20;
static const uintptr_t ADDR_G_PLAYER_PTR    = 0x027BB9A0;

// Ready Setters
typedef int(__thiscall *t_Setter)(void *thisPtr, uint32_t val);
static const uintptr_t ADDR_SET_MAX_HP = 0x00419840;
static const uintptr_t ADDR_SET_MAX_FP = 0x00419A00;
static const uintptr_t ADDR_SET_MAX_SP = 0x00419BA0;
static const uintptr_t ADDR_SET_HP     = 0x00419920;
static const uintptr_t ADDR_SET_FP     = 0x00419AD0;
static const uintptr_t ADDR_SET_SP     = 0x00419C80;
static const uintptr_t ADDR_SET_MAX_DP = 0x00419DA0;
static const uintptr_t ADDR_SET_DP     = 0x00419E70;

// Fallback Setters (Pre-Ready)
typedef void*(__thiscall *t_Fallback)(void *thisPtr, uint32_t val);
static const uintptr_t ADDR_FB_MAX_HP = 0x005848E0;
static const uintptr_t ADDR_FB_MAX_FP = 0x00584910;
static const uintptr_t ADDR_FB_MAX_SP = 0x00584940;
static const uintptr_t ADDR_FB_HP     = 0x00584770;
static const uintptr_t ADDR_FB_FP     = 0x005847A0;
static const uintptr_t ADDR_FB_SP     = 0x005847D0;
static const uintptr_t ADDR_FB_DP     = 0x00584800;
static const uintptr_t ADDR_FB_MAX_DP = 0x005849E0;

static inline void* GetLocalPlayer() {
    void **ppPlayer = (void**)ADDR_G_PLAYER_PTR;
    if (!ppPlayer) return nullptr;
    void *pPlayer = *ppPlayer;
    if ((uintptr_t)pPlayer < 0x10000) return nullptr;
    return pPlayer;
}

static inline bool IsPlayerReady(void *pPlayer) {
    if (!pPlayer) return false;
    return ((t_Sub4090B0)ADDR_IS_PLAYER_READY)(pPlayer, 0);
}

// Trampoline originals
static void *g_origSub638890 = nullptr;
static void *g_origSub6388F0 = nullptr;
static void *g_origSub584830 = nullptr;
static void *g_origSub584690 = nullptr;
static void *g_origSub584970 = nullptr;
static void *g_origSub585590 = nullptr;
static void *g_origSub585530 = nullptr;
static void *g_origSub57F9A0 = nullptr;
static void *g_origSub57F9D0 = nullptr;

// ============================================================================
// UI TEXT BUFFER HARDENING (Stack Overflow Fixes)
// ============================================================================

// Physical Attack Min-Max (0x00638890)
static int __fastcall hkFormatPhysAttack(char *thisPtr, void * /*edx*/, int minAtk, int maxAtk) {
    char szBuffer[64];
    sprintf_s(szBuffer, sizeof(szBuffer), "%d - %d", minAtk, maxAtk);
    return ((t_SetTextControl)ADDR_SET_TEXT_CTRL)(thisPtr + 5340, szBuffer);
}

// Force Attack Min-Max (0x006388F0)
static int __fastcall hkFormatForceAttack(char *thisPtr, void * /*edx*/, int minAtk, int maxAtk) {
    char szBuffer[64];
    sprintf_s(szBuffer, sizeof(szBuffer), "%d - %d", minAtk, maxAtk);
    return ((t_SetTextControl)ADDR_SET_TEXT_CTRL)(thisPtr + 5452, szBuffer);
}

// ============================================================================
// 32-BIT PACKET UNPACKERS
// ============================================================================

// [11,3] MaxHFSP Unpacker (0x00584830)
static DWORD __stdcall hkUnpackMaxHFSP(const _max_hfsp_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    if (IsPlayerReady(pPlayer)) {
        ((t_Setter)ADDR_SET_MAX_HP)(pPlayer, pPkt->dwMaxHP);
        ((t_Setter)ADDR_SET_MAX_FP)(pPlayer, pPkt->dwMaxFP);
        ((t_Setter)ADDR_SET_MAX_SP)(pPlayer, pPkt->dwMaxST);
    } else {
        ((t_Fallback)ADDR_FB_MAX_HP)(pPlayer, pPkt->dwMaxHP);
        ((t_Fallback)ADDR_FB_MAX_FP)(pPlayer, pPkt->dwMaxFP);
        ((t_Fallback)ADDR_FB_MAX_SP)(pPlayer, pPkt->dwMaxST);
    }
    return ((t_Sub44ED20)ADDR_NOTIFY_STAT_CHG)(pPlayer, "Max HP/FP/SP");
}

// [11,2] Recover Unpacker (0x00584690)
static DWORD __stdcall hkUnpackRecover(const _recover_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    if (IsPlayerReady(pPlayer)) {
        ((t_Setter)ADDR_SET_HP)(pPlayer, pPkt->dwHP);
        ((t_Setter)ADDR_SET_FP)(pPlayer, pPkt->dwFP);
        ((t_Setter)ADDR_SET_SP)(pPlayer, pPkt->dwST);
        ((t_Setter)ADDR_SET_DP)(pPlayer, pPkt->dwDP);
    } else {
        ((t_Fallback)ADDR_FB_HP)(pPlayer, pPkt->dwHP);
        ((t_Fallback)ADDR_FB_FP)(pPlayer, pPkt->dwFP);
        ((t_Fallback)ADDR_FB_SP)(pPlayer, pPkt->dwST);
        ((t_Fallback)ADDR_FB_DP)(pPlayer, pPkt->dwDP);
    }
    return ((t_Sub44ED20)ADDR_NOTIFY_STAT_CHG)(pPlayer, "Recover");
}

// [11,133] AlterMaxDP Unpacker (0x00584970)
static DWORD __stdcall hkUnpackMaxDP(const _max_dp_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    if (IsPlayerReady(pPlayer)) {
        ((t_Setter)ADDR_SET_MAX_DP)(pPlayer, pPkt->dwMaxDP);
    } else {
        ((t_Fallback)ADDR_FB_MAX_DP)(pPlayer, pPkt->dwMaxDP);
    }
    return ((t_Sub44ED20)ADDR_NOTIFY_STAT_CHG)(pPlayer, "Max DP");
}

// [11,14] AlterHPInform Unpacker (0x00585590)
static int __stdcall hkUnpackAlterHP(const _alter_hp_inform_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    ((t_Setter)ADDR_SET_HP)(pPlayer, pPkt->dwHP);
    return 1;
}

// [11,12] AlterSPInform Unpacker (0x00585530)
static int __stdcall hkUnpackAlterSP(const _alter_sp_inform_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    ((t_Setter)ADDR_SET_SP)(pPlayer, pPkt->dwNewSP);
    return 1;
}

// [17,13] SetHPInform Unpacker (0x0057F9A0)
static int __stdcall hkUnpackSetHP(const _set_hp_inform_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    ((t_Setter)ADDR_SET_HP)(pPlayer, pPkt->dwHP);
    return 1;
}

// [17,14] SetSPInform Unpacker (0x0057F9D0)
static int __stdcall hkUnpackSetSP(const _set_sp_inform_zocl_32 *pPkt) {
    void *pPlayer = GetLocalPlayer();
    if (!pPlayer || !pPkt) return 0;

    ((t_Setter)ADDR_SET_SP)(pPlayer, pPkt->dwSP);
    return 1;
}

// ============================================================================
// COMBAT DAMAGE 32-BIT PACKET UNPACKERS & SENTINEL HOOKS (Phase 2)
// ============================================================================

static int g_currentPacketStride = 10;
static void *g_origAnalysisServerPacket = nullptr;
static void *g_origSub582570 = nullptr;
static void *g_origSub5818D0 = nullptr;

typedef char(__thiscall *t_AnalysisServerPacket)(void *thisPtr, const uint8_t *pHeader, const uint8_t *pMsgBody);
typedef int(__thiscall *t_Sub582570)(void *thisPtr, unsigned char byCount, const void *pDamList, int bWPActive);
typedef void*(__thiscall *t_Sub5818D0)(void *thisPtr);

static char __fastcall hkAnalysisServerPacket(void *thisPtr, void * /*edx*/, const uint8_t *pHeader, const uint8_t *pMsgBody) {
    if (!pHeader || !pMsgBody || !g_origAnalysisServerPacket) {
        return ((t_AnalysisServerPacket)g_origAnalysisServerPacket)(thisPtr, pHeader, pMsgBody);
    }

    uint16_t wSize = *(uint16_t*)pHeader;
    uint8_t byType0 = pHeader[2];
    uint8_t byType1 = pHeader[3];

    int prevStride = g_currentPacketStride;

    if (byType0 == 5) {
        if (byType1 == 7) { // [5,7] Normal Attack
            if (wSize >= 4 + sizeof(_attack_gen_result_zocl_header_32)) {
                uint8_t byListNum = pMsgBody[10];
                size_t expected32 = sizeof(_attack_gen_result_zocl_header_32) + byListNum * sizeof(_attack_dam_list_t_32) + 4;
                if (wSize == expected32) {
                    g_currentPacketStride = 14;
                }
            }
        } else if (byType1 == 8) { // [5,8] Skill Attack
            if (wSize >= 4 + sizeof(_attack_skill_result_zocl_header_32)) {
                uint8_t byListNum = pMsgBody[18];
                size_t expected32 = sizeof(_attack_skill_result_zocl_header_32) + byListNum * sizeof(_attack_dam_list_t_32) + 4;
                if (wSize == expected32) {
                    g_currentPacketStride = 14;
                }
            }
        } else if (byType1 == 9) { // [5,9] Force Attack
            if (wSize >= 4 + sizeof(_attack_force_result_zocl_header_32)) {
                uint8_t byListNum = pMsgBody[14];
                size_t expected32 = sizeof(_attack_force_result_zocl_header_32) + byListNum * sizeof(_attack_dam_list_t_32) + 4;
                if (wSize == expected32) {
                    g_currentPacketStride = 14;
                }
            }
        } else if (byType1 == 25) { // [5,25] Self-Destruct Attack
            if (wSize >= 4 + sizeof(_attack_selfdestruct_result_zocl_header_32)) {
                uint8_t byListNum = pMsgBody[9];
                size_t expected32 = sizeof(_attack_selfdestruct_result_zocl_header_32) + byListNum * sizeof(_attack_dam_list_t_32) + 4;
                if (wSize == expected32) {
                    g_currentPacketStride = 14;
                }
            }
        }
    }

    char res = ((t_AnalysisServerPacket)g_origAnalysisServerPacket)(thisPtr, pHeader, pMsgBody);
    g_currentPacketStride = prevStride;
    return res;
}

static int __fastcall hkSub582570(void *thisPtr, void * /*edx*/, unsigned char byCount, const void *pDamList, int bWPActive) {
    if (g_currentPacketStride != 14 || !pDamList || !thisPtr) {
        return ((t_Sub582570)g_origSub582570)(thisPtr, byCount, pDamList, bWPActive);
    }

    *(uint32_t*)((char*)thisPtr + 828) = bWPActive;

    const _attack_dam_list_t_32 *pList32 = (const _attack_dam_list_t_32*)pDamList;
    void *pPlayer = GetLocalPlayer();

    for (uint8_t i = 0; i < byCount; ++i) {
        const _attack_dam_list_t_32 &item = pList32[i];
        uint8_t byDstID = item.byDstID;
        uint32_t dwDstSerial = item.dwDstSerial;
        uint32_t dwDamage = item.dwDamage;
        uint8_t bActive = item.bActive;
        uint32_t dwActiveDamage = item.dwActiveDamage;

        // 1. Camera shake & reaction if local player is hit
        if ((byDstID == 15 || byDstID == 0) && pPlayer) {
            typedef BOOL(__thiscall *t_IsPlayerSerial)(void*, uint32_t);
            if (((t_IsPlayerSerial)0x0046F8B0)(pPlayer, dwDstSerial)) {
                typedef void(__thiscall *t_PlayerAction)(void*);
                ((t_PlayerAction)0x0040AE10)(pPlayer);
                typedef BOOL(__thiscall *t_PlayerCheck)(void*);
                if (!((t_PlayerCheck)0x00425630)(pPlayer)) {
                    ((t_PlayerAction)0x00410370)(pPlayer);
                }
                void **ppCamera = (void**)0x027BB99C;
                if (ppCamera && *ppCamera) {
                    typedef void*(__thiscall *t_GetCamContext)(void*, int);
                    void *v5 = ((t_GetCamContext)0x007D5630)(*ppCamera, 1);
                    if (v5) {
                        void **vftable = *(void***)v5;
                        typedef void(__thiscall *t_CamShake)(void*);
                        ((t_CamShake)vftable[36])(v5); // 0x90
                    }
                }
            }
        }

        // 2. Setup internal target slot via sub_582360
        uint8_t currentCount = *(uint8_t*)((char*)thisPtr + 44);
        if (currentCount >= 32) {
            break;
        }
        char *pSlot = (char*)thisPtr + 48 + 24 * currentCount;
        typedef void*(__thiscall *t_Sub582360)(void*, uint8_t, uint32_t);
        ((t_Sub582360)0x00582360)(pSlot, byDstID, dwDstSerial);

        // Store 32-bit damage (offset 60)
        if (byDstID != 15 && byDstID != 0 && dwDamage == 1) {
            *(uint32_t*)(pSlot + 12) = 0;
        } else {
            *(uint32_t*)(pSlot + 12) = dwDamage;
        }
        *(uint8_t*)((char*)thisPtr + 44) = currentCount + 1;

        // 3. Active weapon proc damage (offset 64 & 68)
        if (*(uint32_t*)((char*)thisPtr + 828) == 1) {
            *(uint32_t*)((char*)thisPtr + 64 + 24 * currentCount) = bActive;
            if (bActive == 1 && dwActiveDamage > 0) {
                *(uint32_t*)((char*)thisPtr + 68 + 24 * currentCount) = dwActiveDamage;
            }
        }
    }

    return byCount;
}

static void* __fastcall hkSub5818D0(void *thisPtr, void * /*edx*/) {
    if (!thisPtr) return nullptr;

    *(uint32_t*)thisPtr = 1; // Assume miss (bMiss = 1)
    uint8_t count = *(uint8_t*)((char*)thisPtr + 44);

    for (uint8_t i = 0; i < count; ++i) {
        uint32_t *pDam = (uint32_t*)((char*)thisPtr + 24 * i + 60);
        if (g_currentPacketStride == 14) {
            if (*pDam == 0xFFFFFFFF) {
                *pDam = 0;
            }
        } else {
            if (*pDam == 0xFFFF || *pDam == 0xFFFFFFFF) {
                *pDam = 0;
            }
        }
        if (*pDam > 0) {
            *(uint32_t*)thisPtr = 0; // Successful hit! bMiss = 0
        }
    }
    return thisPtr;
}

static bool ApplyPatch(uintptr_t address, const void* patchData, size_t patchSize) {
    DWORD oldProtect;
    if (!VirtualProtect((LPVOID)address, patchSize, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    memcpy((void*)address, patchData, patchSize);
    VirtualProtect((LPVOID)address, patchSize, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)address, patchSize);
    return true;
}

// ============================================================================
// INITIALIZATION
// ============================================================================

void ModStatUncap::Init() {
    // 1. UI Attack Text formatting buffers (Anti-Crash)
    if (MH_CreateHook((LPVOID)0x00638890, (LPVOID)&hkFormatPhysAttack, &g_origSub638890) == MH_OK) {
        MH_EnableHook((LPVOID)0x00638890);
    }

    if (MH_CreateHook((LPVOID)0x006388F0, (LPVOID)&hkFormatForceAttack, &g_origSub6388F0) == MH_OK) {
        MH_EnableHook((LPVOID)0x006388F0);
    }

    // 2. 32-bit Packet Unpackers (Phase 1)
    if (MH_CreateHook((LPVOID)0x00584830, (LPVOID)&hkUnpackMaxHFSP, &g_origSub584830) == MH_OK) {
        MH_EnableHook((LPVOID)0x00584830);
    }

    if (MH_CreateHook((LPVOID)0x00584690, (LPVOID)&hkUnpackRecover, &g_origSub584690) == MH_OK) {
        MH_EnableHook((LPVOID)0x00584690);
    }

    if (MH_CreateHook((LPVOID)0x00584970, (LPVOID)&hkUnpackMaxDP, &g_origSub584970) == MH_OK) {
        MH_EnableHook((LPVOID)0x00584970);
    }

    if (MH_CreateHook((LPVOID)0x00585590, (LPVOID)&hkUnpackAlterHP, &g_origSub585590) == MH_OK) {
        MH_EnableHook((LPVOID)0x00585590);
    }

    if (MH_CreateHook((LPVOID)0x00585530, (LPVOID)&hkUnpackAlterSP, &g_origSub585530) == MH_OK) {
        MH_EnableHook((LPVOID)0x00585530);
    }

    if (MH_CreateHook((LPVOID)0x0057F9A0, (LPVOID)&hkUnpackSetHP, &g_origSub57F9A0) == MH_OK) {
        MH_EnableHook((LPVOID)0x0057F9A0);
    }

    if (MH_CreateHook((LPVOID)0x0057F9D0, (LPVOID)&hkUnpackSetSP, &g_origSub57F9D0) == MH_OK) {
        MH_EnableHook((LPVOID)0x0057F9D0);
    }

    // 3. Combat 32-bit Wire & Sentinel Hooks (Phase 2)
    if (MH_CreateHook((LPVOID)0x00582780, (LPVOID)&hkAnalysisServerPacket, &g_origAnalysisServerPacket) == MH_OK) {
        MH_EnableHook((LPVOID)0x00582780);
    }

    if (MH_CreateHook((LPVOID)0x00582570, (LPVOID)&hkSub582570, &g_origSub582570) == MH_OK) {
        MH_EnableHook((LPVOID)0x00582570);
    }

    if (MH_CreateHook((LPVOID)0x005818D0, (LPVOID)&hkSub5818D0, &g_origSub5818D0) == MH_OK) {
        MH_EnableHook((LPVOID)0x005818D0);
    }

    // 4. Combat Byte Patches for 32-bit Damage Floaters & Accumulators
    // 4a. sub_581CA0 @ 0x00581D98: mov ecx, dword ptr [edx+ecx+3Ch] ; nop (Floater text)
    const uint8_t patchFloater[5] = { 0x8B, 0x4C, 0x0A, 0x3C, 0x90 };
    ApplyPatch(0x00581D98, patchFloater, sizeof(patchFloater));

    // 4b. sub_581F20 @ 0x00582004: mov edx, dword ptr [ecx+eax+3Ch] ; nop ; cmp edx, 0xFFFFFFFE (Block sentinel)
    const uint8_t patchBlockSentinel[11] = { 0x8B, 0x54, 0x01, 0x3C, 0x90, 0x81, 0xFA, 0xFE, 0xFF, 0xFF, 0xFF };
    ApplyPatch(0x00582004, patchBlockSentinel, sizeof(patchBlockSentinel));

    // 4c. sub_581F20 @ 0x00582048: mov ecx, dword ptr [edx+ecx+3Ch] ; nop (Damage accumulator)
    const uint8_t patchDamAccum[5] = { 0x8B, 0x4C, 0x0A, 0x3C, 0x90 };
    ApplyPatch(0x00582048, patchDamAccum, sizeof(patchDamAccum));

    // 4d. sub_581F20 @ 0x00582121: mov edx, dword ptr [ecx+eax+44h] ; nop (Active damage accumulator)
    const uint8_t patchActiveDam[5] = { 0x8B, 0x54, 0x01, 0x44, 0x90 };
    ApplyPatch(0x00582121, patchActiveDam, sizeof(patchActiveDam));
}

} // namespace Mods
