#include "mods/StatUncap.h"
#include "addresses/RVA.h"
#include "protocol/StatUncapProtocol.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace SynaptixStatUncap {

static uintptr_t g_BaseExe = 0;

// CNetProcess::LoadSendMsg signature in x64:
// int __fastcall LoadSendMsg(void *pNetProcess, unsigned int dwClientIndex, const uint8_t *byType, const char *pMsg, unsigned __int16 wLen)
typedef int(__fastcall *t_LoadSendMsg)(void *pNetProcess, unsigned int dwClientIndex, const uint8_t *byType, const char *pMsg, unsigned __int16 wLen);

static bool SendToClient(uint16_t wClientIndex, const uint8_t byType[2], const void *pMsg, uint16_t wLen) {
    if (!g_BaseExe) return false;
    void *pNetProcess = *(void**)(g_BaseExe + RVA::g_NetProcess);
    if (!pNetProcess || IsBadReadPtr(pNetProcess, 8)) return false;

    t_LoadSendMsg fpLoadSendMsg = (t_LoadSendMsg)(g_BaseExe + RVA::LoadSendMsg_Raw);
    if (!fpLoadSendMsg) return false;

    fpLoadSendMsg(pNetProcess, (unsigned int)wClientIndex, byType, (const char*)pMsg, wLen);
    return true;
}

static std::atomic<uint32_t> g_CachedMaxHP{2000000000};
static std::atomic<uint32_t> g_CachedMaxFP{2000000000};
static std::atomic<uint32_t> g_CachedMaxSP{2000000000};
static std::atomic<uint32_t> g_CachedMaxDP{2000000000};
static std::atomic<uint32_t> g_CachedMaxHit{2000000000};

static uint32_t ReadStatCapFromLua(const char* key, uint32_t defaultCap) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    if (!L_Main) return defaultCap;

    uint32_t result = defaultCap;
    lua_getglobal(L_Main, "StatUncapConfig");
    if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, key);
        if (lua_isnumber(L_Main, -1)) {
            result = (uint32_t)lua_tonumber(L_Main, -1);
        }
        lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
    return result;
}

static void RefreshStatCaps() {
    g_CachedMaxHP.store(ReadStatCapFromLua("MaxHP", 2000000000), std::memory_order_relaxed);
    g_CachedMaxFP.store(ReadStatCapFromLua("MaxFP", 2000000000), std::memory_order_relaxed);
    g_CachedMaxSP.store(ReadStatCapFromLua("MaxSP", 2000000000), std::memory_order_relaxed);
    g_CachedMaxDP.store(ReadStatCapFromLua("MaxDP", 2000000000), std::memory_order_relaxed);
    g_CachedMaxHit.store(ReadStatCapFromLua("MaxSingleHitDamage", 2000000000), std::memory_order_relaxed);
}

uint32_t GetStatCap(const char* key, uint32_t defaultCap) {
    if (!key) return defaultCap;
    if (strcmp(key, "MaxHP") == 0) return g_CachedMaxHP.load(std::memory_order_relaxed);
    if (strcmp(key, "MaxFP") == 0) return g_CachedMaxFP.load(std::memory_order_relaxed);
    if (strcmp(key, "MaxSP") == 0) return g_CachedMaxSP.load(std::memory_order_relaxed);
    if (strcmp(key, "MaxDP") == 0) return g_CachedMaxDP.load(std::memory_order_relaxed);
    if (strcmp(key, "MaxSingleHitDamage") == 0) return g_CachedMaxHit.load(std::memory_order_relaxed);
    return ReadStatCapFromLua(key, defaultCap);
}

// ============================================================================
// PACKET SENDER DETOURS
// ============================================================================

// [11,2] Recover
typedef void(__fastcall *t_SendMsg_Recover)(void *pPlayer);
static t_SendMsg_Recover g_origSendMsg_Recover = nullptr;

static void __fastcall hkSendMsg_Recover(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t hp = ((t_Getter)(g_BaseExe + RVA::GetHP))(pPlayer);
    uint32_t fp = ((t_Getter)(g_BaseExe + RVA::GetFP))(pPlayer);
    uint32_t sp = ((t_Getter)(g_BaseExe + RVA::GetSP))(pPlayer);
    uint32_t dp = ((t_Getter)(g_BaseExe + RVA::GetDP))(pPlayer);

    uint32_t maxHP = GetStatCap("MaxHP", 2000000000);
    uint32_t maxFP = GetStatCap("MaxFP", 2000000000);
    uint32_t maxSP = GetStatCap("MaxSP", 2000000000);
    uint32_t maxDP = GetStatCap("MaxDP", 2000000000);

    if (hp > maxHP) hp = maxHP;
    if (fp > maxFP) fp = maxFP;
    if (sp > maxSP) sp = maxSP;
    if (dp > maxDP) dp = maxDP;

    _recover_zocl_32 sendPkt;
    sendPkt.dwHP = hp;
    sendPkt.dwFP = fp;
    sendPkt.dwST = sp;
    sendPkt.dwDP = dp;

    uint8_t byType[2] = { 11, 2 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [11,3] MaxHFSP
typedef void(__fastcall *t_SendMsg_MaxHFSP)(void *pPlayer);
static t_SendMsg_MaxHFSP g_origSendMsg_MaxHFSP = nullptr;

static void __fastcall hkSendMsg_MaxHFSP(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    // GetMaxHP is at vtable[13] (offset 0x68)
    void **vtable = *(void***)pPlayer;
    typedef uint32_t(__fastcall *t_VirtualGetter)(void*);
    uint32_t maxHP = ((t_VirtualGetter)vtable[13])(pPlayer);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t maxFP = ((t_Getter)(g_BaseExe + RVA::GetMaxFP))(pPlayer);
    uint32_t maxSP = ((t_Getter)(g_BaseExe + RVA::GetMaxSP))(pPlayer);

    uint32_t capHP = GetStatCap("MaxHP", 2000000000);
    uint32_t capFP = GetStatCap("MaxFP", 2000000000);
    uint32_t capSP = GetStatCap("MaxSP", 2000000000);

    if (maxHP > capHP) maxHP = capHP;
    if (maxFP > capFP) maxFP = capFP;
    if (maxSP > capSP) maxSP = capSP;

    _max_hfsp_zocl_32 sendPkt;
    sendPkt.dwMaxHP = maxHP;
    sendPkt.dwMaxFP = maxFP;
    sendPkt.dwMaxST = maxSP;

    uint8_t byType[2] = { 11, 3 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [11,133] AlterMaxDP
typedef void(__fastcall *t_SendMsg_AlterMaxDP)(void *pPlayer);
static t_SendMsg_AlterMaxDP g_origSendMsg_AlterMaxDP = nullptr;

static void __fastcall hkSendMsg_AlterMaxDP(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t maxDP = ((t_Getter)(g_BaseExe + RVA::GetMaxDP))(pPlayer);

    uint32_t capDP = GetStatCap("MaxDP", 2000000000);
    if (maxDP > capDP) maxDP = capDP;

    _max_dp_zocl_32 sendPkt;
    sendPkt.dwMaxDP = maxDP;

    uint8_t byType[2] = { 11, 133 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [11,14] AlterHPInform
typedef void(__fastcall *t_SendMsg_AlterHPInform)(void *pPlayer);
static t_SendMsg_AlterHPInform g_origSendMsg_AlterHPInform = nullptr;

static void __fastcall hkSendMsg_AlterHPInform(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t hp = ((t_Getter)(g_BaseExe + RVA::GetHP))(pPlayer);

    uint32_t capHP = GetStatCap("MaxHP", 2000000000);
    if (hp > capHP) hp = capHP;

    _alter_hp_inform_zocl_32 sendPkt;
    sendPkt.dwHP = hp;

    uint8_t byType[2] = { 11, 14 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [11,12] AlterSPInform
typedef void(__fastcall *t_SendMsg_AlterSPInform)(void *pPlayer);
static t_SendMsg_AlterSPInform g_origSendMsg_AlterSPInform = nullptr;

static void __fastcall hkSendMsg_AlterSPInform(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t sp = ((t_Getter)(g_BaseExe + RVA::GetSP))(pPlayer);

    uint32_t capSP = GetStatCap("MaxSP", 2000000000);
    if (sp > capSP) sp = capSP;

    _alter_sp_inform_zocl_32 sendPkt;
    sendPkt.dwNewSP = sp;

    uint8_t byType[2] = { 11, 12 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [17,13] SetHPInform
typedef void(__fastcall *t_SendMsg_SetHPInform)(void *pPlayer);
static t_SendMsg_SetHPInform g_origSendMsg_SetHPInform = nullptr;

static void __fastcall hkSendMsg_SetHPInform(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t hp = ((t_Getter)(g_BaseExe + RVA::GetHP))(pPlayer);

    uint32_t capHP = GetStatCap("MaxHP", 2000000000);
    if (hp > capHP) hp = capHP;

    _set_hp_inform_zocl_32 sendPkt;
    sendPkt.dwHP = hp;

    uint8_t byType[2] = { 17, 13 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// [17,14] SetSPInform
typedef void(__fastcall *t_SendMsg_SetSPInform)(void *pPlayer);
static t_SendMsg_SetSPInform g_origSendMsg_SetSPInform = nullptr;

static void __fastcall hkSendMsg_SetSPInform(void *pPlayer) {
    if (!pPlayer) return;

    uint16_t wClientIndex = *(uint16_t*)((char*)pPlayer + 0x12);

    typedef uint32_t(__fastcall *t_Getter)(void*);
    uint32_t sp = ((t_Getter)(g_BaseExe + RVA::GetSP))(pPlayer);

    uint32_t capSP = GetStatCap("MaxSP", 2000000000);
    if (sp > capSP) sp = capSP;

    _set_sp_inform_zocl_32 sendPkt;
    sendPkt.dwSP = sp;

    uint8_t byType[2] = { 17, 14 };
    SendToClient(wClientIndex, byType, &sendPkt, sizeof(sendPkt));
}

// ============================================================================
// COMBAT ATTACK RESULT DETOURS (Phase 2)
// ============================================================================

typedef void(__fastcall *t_CircleReport)(void *pObj, const uint8_t *byType, const char *pMsg, unsigned __int16 wLen, bool bSendMe);

static void BroadcastCircle(void *pObj, const uint8_t byType[2], const void *pMsg, uint16_t wLen, bool bSendMe = true) {
    if (!g_BaseExe || !pObj) return;
    t_CircleReport fpCircleReport = (t_CircleReport)(g_BaseExe + RVA::CircleReport);
    if (fpCircleReport) {
        fpCircleReport(pObj, byType, (const char*)pMsg, wLen, bSendMe);
    }
}

// [5,7] Normal Attack Result
typedef void(__fastcall *t_SendMsg_AttackResult_Gen)(void *thisPtr, void *pAt, uint16_t wBulletIndex);
static t_SendMsg_AttackResult_Gen g_origSendMsg_AttackResult_Gen = nullptr;

static void __fastcall hkSendMsg_AttackResult_Gen(void *thisPtr, void *pAt, uint16_t wBulletIndex) {
    if (!thisPtr || !pAt) return;

    void *m_pp = *(void**)pAt;
    uint8_t byAttackPart = m_pp ? *(uint8_t*)((char*)m_pp + 8) : 0;
    uint8_t bCritical = *(uint8_t*)((char*)pAt + 0x10);
    uint8_t bWPActive = *(uint8_t*)((char*)pAt + 0x11);
    int nDamagedNum = *(int*)((char*)pAt + 0x14);
    if (nDamagedNum < 0) nDamagedNum = 0;
    if (nDamagedNum > 32) nDamagedNum = 32;

    uint32_t maxHit = GetStatCap("MaxSingleHitDamage", 2000000000);

    uint8_t buf[sizeof(_attack_gen_result_zocl_header_32) + 32 * sizeof(_attack_dam_list_t_32)];
    _attack_gen_result_zocl_header_32 *hdr = (_attack_gen_result_zocl_header_32*)buf;
    hdr->byAtterID = *(uint8_t*)((char*)thisPtr + 0x11);
    hdr->dwAtterSerial = *(uint32_t*)((char*)thisPtr + 0x14);
    hdr->byAttackPart = byAttackPart;
    hdr->bCritical = bCritical;
    hdr->wBulletIndex = wBulletIndex;
    hdr->bWPActive = bWPActive;
    hdr->byListNum = (uint8_t)nDamagedNum;

    _attack_dam_list_t_32 *pDst = (_attack_dam_list_t_32*)(buf + sizeof(_attack_gen_result_zocl_header_32));
    char *pSrcList = (char*)pAt + 0x18;

    for (int i = 0; i < nDamagedNum; ++i) {
        char *pItem = pSrcList + 24 * i;
        void *pChar = *(void**)pItem;
        pDst[i].byDstID = pChar ? *(uint8_t*)((char*)pChar + 0x11) : 0;
        pDst[i].dwDstSerial = pChar ? *(uint32_t*)((char*)pChar + 0x14) : 0;
        
        int nDam = *(int*)(pItem + 8);
        if (nDam > 0 && (uint32_t)nDam > maxHit) nDam = (int)maxHit;
        pDst[i].dwDamage = (uint32_t)nDam;

        pDst[i].bActive = *(uint8_t*)(pItem + 12);
        int nActDam = *(int*)(pItem + 16);
        if (nActDam > 0 && (uint32_t)nActDam > maxHit) nActDam = (int)maxHit;
        pDst[i].dwActiveDamage = (uint32_t)nActDam;
    }

    uint8_t byType[2] = { 5, 7 };
    uint16_t wLen = (uint16_t)(sizeof(_attack_gen_result_zocl_header_32) + nDamagedNum * sizeof(_attack_dam_list_t_32));
    BroadcastCircle(thisPtr, byType, buf, wLen, true);
}

// [5,8] Skill Attack Result
typedef void(__fastcall *t_SendMsg_AttackResult_Skill)(void *thisPtr, uint8_t byEffectCode, void *pAt, uint16_t wBulletIndex);
static t_SendMsg_AttackResult_Skill g_origSendMsg_AttackResult_Skill = nullptr;

static void __fastcall hkSendMsg_AttackResult_Skill(void *thisPtr, uint8_t byEffectCode, void *pAt, uint16_t wBulletIndex) {
    if (!thisPtr || !pAt) return;

    void *m_pp = *(void**)pAt;
    void *pFld = m_pp ? *(void**)((char*)m_pp + 0x38) : nullptr;
    uint16_t wSkillIndex = pFld ? *(uint16_t*)pFld : 0;
    uint8_t bySkillLv = m_pp ? *(uint8_t*)((char*)m_pp + 0x4C) : 0;
    uint8_t byAttackPart = m_pp ? *(uint8_t*)((char*)m_pp + 0x08) : 0;
    uint8_t bCritical = *(uint8_t*)((char*)pAt + 0x10);
    int16_t zAttackPos[2] = { 0, 0 };
    if (m_pp) {
        float f0 = *(float*)((char*)m_pp + 0x40);
        float f1 = *(float*)((char*)m_pp + 0x48);
        zAttackPos[0] = (int16_t)f0;
        zAttackPos[1] = (int16_t)f1;
    }
    uint8_t bWPActive = *(uint8_t*)((char*)pAt + 0x11);
    int nDamagedNum = *(int*)((char*)pAt + 0x14);
    if (nDamagedNum < 0) nDamagedNum = 0;
    if (nDamagedNum > 32) nDamagedNum = 32;

    uint32_t maxHit = GetStatCap("MaxSingleHitDamage", 2000000000);

    uint8_t buf[sizeof(_attack_skill_result_zocl_header_32) + 32 * sizeof(_attack_dam_list_t_32)];
    _attack_skill_result_zocl_header_32 *hdr = (_attack_skill_result_zocl_header_32*)buf;
    hdr->byAtterID = *(uint8_t*)((char*)thisPtr + 0x11);
    hdr->dwAtterSerial = *(uint32_t*)((char*)thisPtr + 0x14);
    hdr->byEffectCode = byEffectCode;
    hdr->wSkillIndex = wSkillIndex;
    hdr->bySkillLv = bySkillLv;
    hdr->byAttackPart = byAttackPart;
    hdr->wBulletIndex = wBulletIndex;
    hdr->bCritical = bCritical;
    hdr->zAttackPos[0] = zAttackPos[0];
    hdr->zAttackPos[1] = zAttackPos[1];
    hdr->bWPActive = bWPActive;
    hdr->byListNum = (uint8_t)nDamagedNum;

    _attack_dam_list_t_32 *pDst = (_attack_dam_list_t_32*)(buf + sizeof(_attack_skill_result_zocl_header_32));
    char *pSrcList = (char*)pAt + 0x18;

    for (int i = 0; i < nDamagedNum; ++i) {
        char *pItem = pSrcList + 24 * i;
        void *pChar = *(void**)pItem;
        pDst[i].byDstID = pChar ? *(uint8_t*)((char*)pChar + 0x11) : 0;
        pDst[i].dwDstSerial = pChar ? *(uint32_t*)((char*)pChar + 0x14) : 0;
        
        int nDam = *(int*)(pItem + 8);
        if (nDam > 0 && (uint32_t)nDam > maxHit) nDam = (int)maxHit;
        pDst[i].dwDamage = (uint32_t)nDam;

        pDst[i].bActive = *(uint8_t*)(pItem + 12);
        int nActDam = *(int*)(pItem + 16);
        if (nActDam > 0 && (uint32_t)nActDam > maxHit) nActDam = (int)maxHit;
        pDst[i].dwActiveDamage = (uint32_t)nActDam;
    }

    uint8_t byType[2] = { 5, 8 };
    uint16_t wLen = (uint16_t)(sizeof(_attack_skill_result_zocl_header_32) + nDamagedNum * sizeof(_attack_dam_list_t_32));
    BroadcastCircle(thisPtr, byType, buf, wLen, true);
}

// [5,9] Force Attack Result
typedef void(__fastcall *t_SendMsg_AttackResult_Force)(void *thisPtr, void *pAt);
static t_SendMsg_AttackResult_Force g_origSendMsg_AttackResult_Force = nullptr;

static void __fastcall hkSendMsg_AttackResult_Force(void *thisPtr, void *pAt) {
    if (!thisPtr || !pAt) return;

    void *m_pp = *(void**)pAt;
    void *pFld = m_pp ? *(void**)((char*)m_pp + 0x38) : nullptr;
    uint8_t byForceIndex = pFld ? *(uint8_t*)pFld : 0;
    uint8_t byForceLv = m_pp ? *(uint8_t*)((char*)m_pp + 0x4C) : 0;
    int16_t zAreaPos[2] = { 0, 0 };
    if (m_pp) {
        float f0 = *(float*)((char*)m_pp + 0x40);
        float f1 = *(float*)((char*)m_pp + 0x48);
        zAreaPos[0] = (int16_t)f0;
        zAreaPos[1] = (int16_t)f1;
    }
    uint8_t byAttackPart = m_pp ? *(uint8_t*)((char*)m_pp + 0x08) : 0;
    uint8_t bCritical = *(uint8_t*)((char*)pAt + 0x10);
    uint8_t bWPActive = *(uint8_t*)((char*)pAt + 0x11);
    int nDamagedNum = *(int*)((char*)pAt + 0x14);
    if (nDamagedNum < 0) nDamagedNum = 0;
    if (nDamagedNum > 32) nDamagedNum = 32;

    uint32_t maxHit = GetStatCap("MaxSingleHitDamage", 2000000000);

    uint8_t buf[sizeof(_attack_force_result_zocl_header_32) + 32 * sizeof(_attack_dam_list_t_32)];
    _attack_force_result_zocl_header_32 *hdr = (_attack_force_result_zocl_header_32*)buf;
    hdr->byAtterID = *(uint8_t*)((char*)thisPtr + 0x11);
    hdr->dwAtterSerial = *(uint32_t*)((char*)thisPtr + 0x14);
    hdr->byForceIndex = byForceIndex;
    hdr->byForceLv = byForceLv;
    hdr->zAreaPos[0] = zAreaPos[0];
    hdr->zAreaPos[1] = zAreaPos[1];
    hdr->byAttackPart = byAttackPart;
    hdr->bCritical = bCritical;
    hdr->bWPActive = bWPActive;
    hdr->byListNum = (uint8_t)nDamagedNum;

    _attack_dam_list_t_32 *pDst = (_attack_dam_list_t_32*)(buf + sizeof(_attack_force_result_zocl_header_32));
    char *pSrcList = (char*)pAt + 0x18;

    for (int i = 0; i < nDamagedNum; ++i) {
        char *pItem = pSrcList + 24 * i;
        void *pChar = *(void**)pItem;
        pDst[i].byDstID = pChar ? *(uint8_t*)((char*)pChar + 0x11) : 0;
        pDst[i].dwDstSerial = pChar ? *(uint32_t*)((char*)pChar + 0x14) : 0;
        
        int nDam = *(int*)(pItem + 8);
        if (nDam > 0 && (uint32_t)nDam > maxHit) nDam = (int)maxHit;
        pDst[i].dwDamage = (uint32_t)nDam;

        pDst[i].bActive = *(uint8_t*)(pItem + 12);
        int nActDam = *(int*)(pItem + 16);
        if (nActDam > 0 && (uint32_t)nActDam > maxHit) nActDam = (int)maxHit;
        pDst[i].dwActiveDamage = (uint32_t)nActDam;
    }

    uint8_t byType[2] = { 5, 9 };
    uint16_t wLen = (uint16_t)(sizeof(_attack_force_result_zocl_header_32) + nDamagedNum * sizeof(_attack_dam_list_t_32));
    BroadcastCircle(thisPtr, byType, buf, wLen, true);
}

// [5,25] Self-Destruct Attack Result
typedef void(__fastcall *t_SendMsg_AttackResult_SelfDestruction)(void *thisPtr, void *pAt);
static t_SendMsg_AttackResult_SelfDestruction g_origSendMsg_AttackResult_SelfDestruction = nullptr;

static void __fastcall hkSendMsg_AttackResult_SelfDestruction(void *thisPtr, void *pAt) {
    if (!thisPtr || !pAt) return;

    void *m_pp = *(void**)pAt;
    uint8_t byAttackPart = m_pp ? *(uint8_t*)((char*)m_pp + 8) : 0;
    uint8_t bCritical = *(uint8_t*)((char*)pAt + 0x10);
    int nDamagedNum = *(int*)((char*)pAt + 0x14);
    if (nDamagedNum < 0) nDamagedNum = 0;
    if (nDamagedNum > 32) nDamagedNum = 32;

    uint32_t maxHit = GetStatCap("MaxSingleHitDamage", 2000000000);

    uint8_t buf[sizeof(_attack_selfdestruct_result_zocl_header_32) + 32 * sizeof(_attack_dam_list_t_32)];
    _attack_selfdestruct_result_zocl_header_32 *hdr = (_attack_selfdestruct_result_zocl_header_32*)buf;
    hdr->byAtterID = *(uint8_t*)((char*)thisPtr + 0x11);
    hdr->dwAtterSerial = *(uint32_t*)((char*)thisPtr + 0x14);
    hdr->byAttackPart = byAttackPart;
    hdr->wBulletIndex = 0xFFFF;
    hdr->bCritical = bCritical;
    hdr->byListNum = (uint8_t)nDamagedNum;

    _attack_dam_list_t_32 *pDst = (_attack_dam_list_t_32*)(buf + sizeof(_attack_selfdestruct_result_zocl_header_32));
    char *pSrcList = (char*)pAt + 0x18;

    for (int i = 0; i < nDamagedNum; ++i) {
        char *pItem = pSrcList + 24 * i;
        void *pChar = *(void**)pItem;
        pDst[i].byDstID = pChar ? *(uint8_t*)((char*)pChar + 0x11) : 0;
        pDst[i].dwDstSerial = pChar ? *(uint32_t*)((char*)pChar + 0x14) : 0;
        
        int nDam = *(int*)(pItem + 8);
        if (nDam > 0 && (uint32_t)nDam > maxHit) nDam = (int)maxHit;
        pDst[i].dwDamage = (uint32_t)nDam;

        pDst[i].bActive = 0;
        pDst[i].dwActiveDamage = 0;
    }

    uint8_t byType[2] = { 5, 25 };
    uint16_t wLen = (uint16_t)(sizeof(_attack_selfdestruct_result_zocl_header_32) + nDamagedNum * sizeof(_attack_dam_list_t_32));
    BroadcastCircle(thisPtr, byType, buf, wLen, true);
}

// ============================================================================
// INSTALL HOOKS
// ============================================================================

void Install() {
    g_BaseExe = (uintptr_t)GetModuleHandle(NULL);
    if (!g_BaseExe) return;
    RefreshStatCaps();

    // Phase 1 Detours
    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_Recover), (LPVOID)&hkSendMsg_Recover, (LPVOID*)&g_origSendMsg_Recover) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_Recover));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_MaxHFSP), (LPVOID)&hkSendMsg_MaxHFSP, (LPVOID*)&g_origSendMsg_MaxHFSP) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_MaxHFSP));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterMaxDP), (LPVOID)&hkSendMsg_AlterMaxDP, (LPVOID*)&g_origSendMsg_AlterMaxDP) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterMaxDP));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterHPInform), (LPVOID)&hkSendMsg_AlterHPInform, (LPVOID*)&g_origSendMsg_AlterHPInform) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterHPInform));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterSPInform), (LPVOID)&hkSendMsg_AlterSPInform, (LPVOID*)&g_origSendMsg_AlterSPInform) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AlterSPInform));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_SetHPInform), (LPVOID)&hkSendMsg_SetHPInform, (LPVOID*)&g_origSendMsg_SetHPInform) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_SetHPInform));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_SetSPInform), (LPVOID)&hkSendMsg_SetSPInform, (LPVOID*)&g_origSendMsg_SetSPInform) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_SetSPInform));
    }

    // Phase 2 Combat Attack Detours
    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Gen), (LPVOID)&hkSendMsg_AttackResult_Gen, (LPVOID*)&g_origSendMsg_AttackResult_Gen) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Gen));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Skill), (LPVOID)&hkSendMsg_AttackResult_Skill, (LPVOID*)&g_origSendMsg_AttackResult_Skill) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Skill));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Force), (LPVOID)&hkSendMsg_AttackResult_Force, (LPVOID*)&g_origSendMsg_AttackResult_Force) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_Force));
    }

    if (MH_CreateHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_SelfDestruction), (LPVOID)&hkSendMsg_AttackResult_SelfDestruction, (LPVOID*)&g_origSendMsg_AttackResult_SelfDestruction) == MH_OK) {
        MH_EnableHook((LPVOID)(g_BaseExe + RVA::SendMsg_AttackResult_SelfDestruction));
    }

    if (SynaptixCore::IsDebugMode()) {
        SynaptixLog("[StatUncap] Server Stat Uncap packet hooks successfully installed.");
    }
}

} // namespace SynaptixStatUncap
