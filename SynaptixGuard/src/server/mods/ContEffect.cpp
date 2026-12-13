#include "core/Globals.h"
#include "mods/ContEffect.h"
#include "addresses/RVA.h"
#include "lua/LuaManager.h"
#include "lua/Player.h"
#include "core/Core.h"
#include "MinHook.h"
#include <cstdio>
#include <iostream>
#include <mutex>
#include <vector>
#include <ctime>

extern std::recursive_mutex g_LuaMutex;

using namespace Synaptix;

namespace Synaptix {

// Function Pointer Typedefs
typedef void* (__fastcall* _GetRecord)(void* pTable, unsigned short wIndex);
typedef void(__thiscall* _SetEff_Plus)(void* pEP, int nIndex, float fValue, int bApply);
typedef void(__thiscall* _SetEff_Rate)(void* pEP, int nIndex, float fValue, int bApply);
typedef void(__thiscall* _SetEff_State)(void* pEP, int nIndex, int bApply);
typedef void(__fastcall* _RemoveSFContHelpByEffect)(void* pChar, int nCode, int nIndex);

// Native Hook Typedefs
typedef unsigned char(__fastcall* _InsertSFContEffect)(void* pChar, unsigned char byContCode, unsigned char byEffectCode, unsigned int dwEffectIndex, unsigned __int16 wDurSec, unsigned __int8 byLv, bool* pbUpMty, void* pActChar);
typedef void(__fastcall* _UpdateSFCont)(void* pChar);
typedef void(__fastcall* _SFContInsertMessage)(void* pPlayer, unsigned char byContCode, unsigned char bySlotIndex, bool bCheck, void* pActChar);
typedef void(__fastcall* _RemoveSFContEffect)(void* pChar, unsigned char byContCode, unsigned short wListIndex, bool bInit, bool bAura);
typedef void(__fastcall* _SendMsg_AlterContEffectTime)(void* pPlayer, unsigned char byContType);

// Global Pointers
static _InsertSFContEffect OriginalInsertSFContEffect = nullptr;
static _UpdateSFCont OriginalUpdateSFCont = nullptr;
static _SFContInsertMessage OriginalSFContInsertMessage = nullptr;
static _RemoveSFContEffect OriginalRemoveSFContEffect = nullptr;
static _RemoveSFContHelpByEffect OriginalRemoveSFContHelpByEffect = nullptr;
static _SendMsg_AlterContEffectTime OriginalSendMsg_AlterContEffectTime = nullptr;

static _GetRecord fnGetRecord = nullptr;
static _SetEff_Plus fnSetEff_Plus = nullptr;
static _SetEff_Rate fnSetEff_Rate = nullptr;
static _SetEff_State fnSetEff_State = nullptr;

// Static Storage
std::map<void*, ShadowData> SynaptixContEffect::g_ShadowMap;

// Calibration Constants
constexpr uintptr_t OFFSET_CCHARACTER_EP = 0x708;
constexpr uintptr_t OFFSET_CCHARACTER_SFCONT_BASE = 0xFC;
constexpr uintptr_t OFFSET_CCHARACTER_SFCONT_AURA = 0x3FC;
constexpr size_t STRIDE_SFCONT_RECORD = 0x30;

// Internal Helpers
void DispatchPersistence(void* pPlayer, const char* action) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    if (!LuaManager::GetState()) return;
    lua_State* L = LuaManager::GetState();
    lua_getglobal(L, "Synaptix_Hook_Dispatch");
    if (lua_isfunction(L, -1)) {
        lua_pushstring(L, action);
        SynaptixPlayer* pLua = (SynaptixPlayer*)lua_newuserdata(L, sizeof(SynaptixPlayer));
        pLua->m_pPlayer = (CPlayer*)pPlayer;
        luaL_getmetatable(L, SynaptixPlayer::className);
        lua_setmetatable(L, -2);
        if (lua_pcall(L, 2, 0, 0) != 0) lua_pop(L, 1);
    } else lua_pop(L, 1);
}

// ---------------------------------------------------------
// DETOURS
// ---------------------------------------------------------

void __fastcall Detour_RemoveSFContHelpByEffect(void* pChar, int nCode, int nIndex) {
    if (OriginalRemoveSFContHelpByEffect) OriginalRemoveSFContHelpByEffect(pChar, nCode, nIndex);

    // Gate A: Lookup Bridge - Cleanup shadow buffs if the specific effect is removed natively
    auto it = Synaptix::SynaptixContEffect::g_ShadowMap.find(pChar);
    if (it != Synaptix::SynaptixContEffect::g_ShadowMap.end()) {
        for (int i = 0; i < 5; i++) {
            // Help (byContCode = 1)
            if (it->second.h_slots[i].m_bExist && 
                it->second.h_slots[i].m_byEffectCode == (unsigned char)nCode && 
                it->second.h_slots[i].m_wEffectIndex == (unsigned short)nIndex) {
                Synaptix::SynaptixContEffect::RemoveBuff(pChar, 1, i);
            }
            // Harmful (byContCode = 0)
            if (it->second.d_slots[i].m_bExist && 
                it->second.d_slots[i].m_byEffectCode == (unsigned char)nCode && 
                it->second.d_slots[i].m_wEffectIndex == (unsigned short)nIndex) {
                Synaptix::SynaptixContEffect::RemoveBuff(pChar, 0, i);
            }
        }
    }
}

unsigned char __fastcall Detour_InsertSFContEffect(void* pChar, unsigned char byContCode, unsigned char byEffectCode, unsigned int dwEffectIndex, unsigned short wDurSec, unsigned char byLv, bool* pbUpMty, void* pActChar) {
    if (!pChar || !pbUpMty) return 0xFF;

    uintptr_t baseAddr = (uintptr_t)pChar + OFFSET_CCHARACTER_SFCONT_BASE;
    baseAddr += (byContCode * 8 * STRIDE_SFCONT_RECORD);

    // 1. Native Identity Check (0-7): If already exists, let native handle the update/refresh
    for (int i = 0; i < 8; i++) {
        uintptr_t pSlot = baseAddr + (i * STRIDE_SFCONT_RECORD);
        if (*(bool*)pSlot) { // m_bExist
            unsigned char sEffectCode = *(unsigned char*)(pSlot + 1);
            unsigned short sEffectIndex = *(unsigned short*)(pSlot + 2);
            if (sEffectCode == byEffectCode && sEffectIndex == (unsigned short)dwEffectIndex) {
                printf("[B_Native_Refresh] Type:%d Code:%d Index:%d Slot:%d\n", byContCode, byEffectCode, dwEffectIndex, i);
                return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
            }
        }
    }

    // 2. Shadow Identity Check (8-12): If already exists in shadow, refresh it
    if (SynaptixContEffect::AddBuff(pChar, byContCode, byEffectCode, (unsigned short)dwEffectIndex, byLv, wDurSec)) {
        // AddBuff internally handles in-place refresh if it already exists
        // We need to distinguish between Refresh and New for logging purposes
        // Note: AddBuff logic currently returns true if we found a slot (new or refresh)
        // For accurate logging, we'll let AddBuff handle it, but we'll assume shadow path taken
        // [Optimization: AddBuff returns true/false, we log based on internal state if needed]
        // But for now, since we checked native first, any AddBuff success here is Shadow.
        
        // We'll add more granular logging inside AddBuff or here by checking before call.
        // Actually, let's keep it simple as requested.
        return 0; 
    }

    // 3. Fallback to native if space exists (standard path for new buffs)
    bool bNativeHasSpace = false;
    for (int i = 0; i < 8; i++) {
        if (!(*(bool*)(baseAddr + (i * STRIDE_SFCONT_RECORD)))) {
            bNativeHasSpace = true;
            break;
        }
    }

    if (bNativeHasSpace) {
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
    }

    return 0xFF; // Full
}

void __fastcall Detour_RemoveSFContEffect(void* pChar, unsigned char byContCode, unsigned short wListIndex, bool bInit, bool bAura) {
    if (wListIndex < 8) OriginalRemoveSFContEffect(pChar, byContCode, wListIndex, bInit, bAura);
}

void __fastcall Detour_UpdateSFCont(void* pChar) {
    if (OriginalUpdateSFCont) OriginalUpdateSFCont(pChar);
    SynaptixContEffect::UpdateShadowBuffs(pChar);
}

void __fastcall Detour_SFContInsertMessage(void* pPlayer, unsigned char byContCode, unsigned char bySlotIndex, bool bCheck, void* pActChar) {
    if (OriginalSFContInsertMessage) OriginalSFContInsertMessage(pPlayer, byContCode, bySlotIndex, bCheck, pActChar);
}

// ---------------------------------------------------------
// ENGINE IMPLEMENTATION
// ---------------------------------------------------------

void SynaptixContEffect::Install() {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    if (!base) return;

    MH_Initialize();

    fnGetRecord = (_GetRecord)(base + RVA::GetRecord);
    fnSetEff_Plus = (_SetEff_Plus)(base + RVA::SetEff_Plus);
    fnSetEff_Rate = (_SetEff_Rate)(base + RVA::SetEff_Rate);
    fnSetEff_State = (_SetEff_State)(base + RVA::SetEff_State);

    auto Hook = [&](uintptr_t target, LPVOID detour, LPVOID* original) {
        if (MH_CreateHook((LPVOID)target, detour, original) == MH_OK) MH_EnableHook((LPVOID)target);
    };

    Hook(base + RVA::InsertSFContEffect, (LPVOID)&Detour_InsertSFContEffect, (LPVOID*)&OriginalInsertSFContEffect);
    Hook(base + RVA::UpdateSFCont, (LPVOID)&Detour_UpdateSFCont, (LPVOID*)&OriginalUpdateSFCont);
    Hook(base + RVA::SFContInsertMessage, (LPVOID)&Detour_SFContInsertMessage, (LPVOID*)&OriginalSFContInsertMessage);
    Hook(base + RVA::RemoveSFContEffect, (LPVOID)&Detour_RemoveSFContEffect, (LPVOID*)&OriginalRemoveSFContEffect);
    Hook(base + RVA::RemoveSFContHelpByEffect, (LPVOID)&Detour_RemoveSFContHelpByEffect, (LPVOID*)&OriginalRemoveSFContHelpByEffect);

    printf("[Synaptix] ContEffect Mod: Active Runtime Gated Enable.\n");
}

void SynaptixContEffect::OnLogin(void* pPlayer) {
    g_ShadowMap[pPlayer] = ShadowData();
    DispatchPersistence(pPlayer, "OnLogin");
}

void SynaptixContEffect::OnLogout(void* pPlayer) {
    DispatchPersistence(pPlayer, "OnLogout");
    g_ShadowMap.erase(pPlayer);
}

void SynaptixContEffect::UpdateShadowBuffs(void* pPlayer) {
    auto it = g_ShadowMap.find(pPlayer);
    if (it == g_ShadowMap.end()) return;

    unsigned int dwCurSec = (unsigned int)time(NULL); // Simplified for stability test
    auto TickCategory = [&](ShadowBuff* slots, unsigned char type) {
        for (int i = 0; i < 5; i++) {
            if (slots[i].m_bExist) {
                if (dwCurSec - slots[i].m_dwStartSec >= slots[i].m_wDurSec) {
                    SynaptixContEffect::RemoveBuff(pPlayer, type, i);
                }
            }
        }
    };
    TickCategory(it->second.h_slots, 1);
    TickCategory(it->second.d_slots, 0);
}

bool SynaptixContEffect::AddBuff(void* pPlayer, unsigned char byContCode, unsigned char byEffectCode, unsigned short wEffectIndex, unsigned char byLv, unsigned short wDurSec) {
    auto& data = g_ShadowMap[pPlayer];
    ShadowBuff* slots = (byContCode == 1) ? data.h_slots : data.d_slots;
    unsigned int& serial = (byContCode == 1) ? data.h_serial : data.d_serial;

    for (int i = 0; i < 5; i++) {
        if (slots[i].m_bExist && slots[i].m_byEffectCode == byEffectCode && slots[i].m_wEffectIndex == wEffectIndex) {
            printf("[B_Shadow_Refresh] Type:%d Code:%d Index:%d Slot:%d\n", byContCode, byEffectCode, wEffectIndex, i + 8);
            ApplyShadowEffect(pPlayer, &slots[i], false);
            slots[i].m_byLv = byLv;
            slots[i].m_wDurSec = wDurSec;
            slots[i].m_dwStartSec = (unsigned int)time(NULL);
            slots[i].m_dwEffSerial = ++serial;
            ApplyShadowEffect(pPlayer, &slots[i], true);
            return true;
        }
    }

    for (int i = 0; i < 5; i++) {
        if (!slots[i].m_bExist) {
            printf("[B_Shadow_New] Type:%d Code:%d Index:%d Slot:%d\n", byContCode, byEffectCode, wEffectIndex, i + 8);
            slots[i].m_bExist = true;
            slots[i].m_byContCode = byContCode;
            slots[i].m_byEffectCode = byEffectCode;
            slots[i].m_wEffectIndex = wEffectIndex;
            slots[i].m_byLv = byLv;
            slots[i].m_wDurSec = wDurSec;
            slots[i].m_dwStartSec = (unsigned int)time(NULL);
            slots[i].m_dwEffSerial = ++serial;
            ApplyShadowEffect(pPlayer, &slots[i], true);
            return true;
        }
    }

    return false;
}

bool SynaptixContEffect::RemoveBuff(void* pPlayer, unsigned char byContCode, unsigned short wListIndex) {
    if (wListIndex >= 5) return false;
    auto it = g_ShadowMap.find(pPlayer);
    if (it == g_ShadowMap.end()) return false;

    ShadowBuff* pBuff = (byContCode == 1) ? &it->second.h_slots[wListIndex] : &it->second.d_slots[wListIndex];
    if (pBuff->m_bExist) {
        ApplyShadowEffect(pPlayer, pBuff, false);
        pBuff->m_bExist = false;
        return true;
    }
    return false;
}

void* SynaptixContEffect::GetEffectFld(unsigned char byEffectCode, unsigned short wEffectIndex) {
    if (!fnGetRecord) return nullptr;
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    void* pMain = (void*)(*(uintptr_t*)(base + RVA::g_Main));
    if (!pMain) return nullptr;

    // m_tblEffectData is an array of CRecordData objects at 0x950
    // Each CRecordData object is 0x40 bytes in x64
    if (byEffectCode >= 5) return nullptr;
    void* pRecordDataObj = (char*)pMain + 0x950 + (byEffectCode * 0x40);

    // GetRecord is a member function, expecting the object address as 'this'
    return fnGetRecord(pRecordDataObj, wEffectIndex);
}

void SynaptixContEffect::ApplyShadowEffect(void* pPlayer, ShadowBuff* pBuff, bool bApply) {
    if (!pPlayer || !pBuff || !pBuff->m_bExist) return;
    void* pEP = (char*)pPlayer + OFFSET_CCHARACTER_EP;
    void* pRecord = GetEffectFld(pBuff->m_byEffectCode, pBuff->m_wEffectIndex);
    if (!pRecord) return;

    // IDA-Verified Record Modifiers Offsets (RVA 0x11B350)
    // Force (Type 1): 12 * 0x58 + 0x08 + 56 = 0x460
    // Skill (Type 0): 13 * 0x58 + 0x08 + 48 = 0x4B0
    _cont_param_list* pfEffectValue = (pBuff->m_byEffectCode == 1) 
        ? (_cont_param_list*)((char*)pRecord + 0x460) 
        : (_cont_param_list*)((char*)pRecord + 0x4B0);

    for (int i = 0; i < 5; i++) {
        _cont_param_list* p = &pfEffectValue[i];
        if (p->m_nContParamCode == -1) break;
        int mode = bApply ? 1 : 0;
        int lvIdx = (pBuff->m_byLv > 0) ? (int)(pBuff->m_byLv - 1) : 0;
        if (lvIdx > 6) lvIdx = 6;
        float val = p->m_fContValue[lvIdx];
        if (p->m_nContParamCode == 0) fnSetEff_Rate(pEP, p->m_nContParamIndex, val, mode);
        else if (p->m_nContParamCode == 1) fnSetEff_Plus(pEP, p->m_nContParamIndex, val, mode);
        else if (p->m_nContParamCode == 2) fnSetEff_State(pEP, p->m_nContParamIndex, mode);
    }
}

// ---------------------------------------------------------
// LUA API WRAPPERS
// ---------------------------------------------------------

int Lua_AddShadowBuff(lua_State* L) {
    SynaptixPlayer* p = SynaptixPlayer::Check(L, 1);
    unsigned char cont = (unsigned char)luaL_checkinteger(L, 2); // 1 = Help, 0 = Harmful
    unsigned char code = (unsigned char)luaL_checkinteger(L, 3);
    unsigned short sub = (unsigned short)luaL_checkinteger(L, 4);
    unsigned char lv = (unsigned char)luaL_checkinteger(L, 5);
    unsigned short dur = (unsigned short)luaL_checkinteger(L, 6);

    if (p && p->m_pPlayer) {
        bool ok = SynaptixContEffect::AddBuff(p->m_pPlayer, cont, code, sub, lv, dur);
        lua_pushboolean(L, ok);
        return 1;
    }
    return 0;
}

int Lua_RemoveShadowBuff(lua_State* L) {
    SynaptixPlayer* p = SynaptixPlayer::Check(L, 1);
    unsigned char cont = (unsigned char)luaL_checkinteger(L, 2);
    unsigned short slot = (unsigned short)luaL_checkinteger(L, 3);

    if (p && p->m_pPlayer) {
        bool ok = SynaptixContEffect::RemoveBuff(p->m_pPlayer, cont, slot);
        lua_pushboolean(L, ok);
        return 1;
    }
    return 0;
}

int Lua_GetShadowBuffList(lua_State* L) {
    SynaptixPlayer* p = SynaptixPlayer::Check(L, 1);
    if (p && p->m_pPlayer) {
        SynaptixContEffect::GetBuffList(p->m_pPlayer, L);
        return 1;
    }
    return 0;
}

void SynaptixContEffect::GetBuffList(void* pPlayer, lua_State* L) {
    lua_newtable(L);
    auto it = g_ShadowMap.find(pPlayer);
    if (it == g_ShadowMap.end()) return;

    int count = 1;
    auto Pack = [&](ShadowBuff* slots) {
        for (int i = 0; i < 5; i++) {
            if (slots[i].m_bExist) {
                lua_pushinteger(L, count++);
                lua_newtable(L);
                lua_pushinteger(L, slots[i].m_byContCode); lua_setfield(L, -2, "cont");
                lua_pushinteger(L, slots[i].m_byEffectCode); lua_setfield(L, -2, "code");
                lua_pushinteger(L, slots[i].m_wEffectIndex); lua_setfield(L, -2, "idx");
                lua_pushinteger(L, slots[i].m_byLv); lua_setfield(L, -2, "lv");
                lua_settable(L, -3);
            }
        }
    };
    Pack(it->second.h_slots);
    Pack(it->second.d_slots);
}

void SynaptixContEffect::Register(lua_State* L) {
    lua_getglobal(L, "Synaptix");
    lua_newtable(L);

    lua_pushcfunction(L, Lua_AddShadowBuff);
    lua_setfield(L, -2, "Add");

    lua_pushcfunction(L, Lua_RemoveShadowBuff);
    lua_setfield(L, -2, "Remove");

    lua_pushcfunction(L, Lua_GetShadowBuffList);
    lua_setfield(L, -2, "GetList");

    lua_setfield(L, -2, "ContEffect");
    lua_pop(L, 1);
}
} // namespace Synaptix
