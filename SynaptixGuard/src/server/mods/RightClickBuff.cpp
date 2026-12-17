#include "mods/RightClickBuff.h"
#include "mods/AuctionHouse.h"
#include "mods/AutoReconnect.h"
#include "mods/BuffExtension.h"
#include "mods/ItemCollection.h"
#include "mods/ItemLock.h"
#include "mods/NpcBuffer.h"
#include "mods/PartySizeExpansion.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "MinHook.h"
#include "protocol/ModNames.h"
#include "protocol/Protocol.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <windows.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace RightClickBuff {

#pragma pack(push, 1)
struct _MSG_HEADER {
    uint16_t m_wSize;
    uint8_t  m_byType[2];
};
#pragma pack(pop)

struct PolicySnapshot {
    bool Enabled = true;
    bool AllowHelp = true;     // contType 1 (buffs)
    bool AllowHarmful = false; // contType 0 (debuffs)
    bool DefaultAllow = true;
    int  RateLimitPerSec = 5;
    bool LogRemoved = true;
    bool LogDenied = false;
    std::unordered_map<uint16_t, bool> Override;    // [CalcEffectBit] = true | false
    std::unordered_set<uint8_t>  DenyEffectCode;     // [byEffectCode]
    std::unordered_set<uint16_t> DenySkillIndex;    // [wEffectIndex]
};

static PolicySnapshot g_Policy = {};
static std::mutex g_PolicyMutex;

struct PlayerRateLimit {
    DWORD lastResetTick;
    int   count;
};
static PlayerRateLimit s_RateLimits[2532] = {};

// Native function pointer for CNetworkEX::ClientLineAnalysis
typedef char (__fastcall *tClientLineAnalysis)(void *pThis, unsigned int n, _MSG_HEADER *pMsgHeader, void *pMsg);
static tClientLineAnalysis OriginalClientLineAnalysis = nullptr;

// Native function pointer for CCharacter::RemoveSFContEffect
typedef void (__fastcall *tRemoveSFContEffect)(void *pChar, unsigned char byContCode, unsigned short wListIndex, bool bInit, bool bAura);
static tRemoveSFContEffect fnRemoveSFContEffect = nullptr;

#pragma pack(push, 1)
struct _BASE_FLD {
    uint32_t m_dwIndex;
    char     m_strCode[64];
};
#pragma pack(pop)

typedef _BASE_FLD* (__fastcall *tGetRecord)(void *pTbl, int n);
static tGetRecord fnGetRecord = nullptr;

static bool IsCancellable(uint8_t byContType, uint16_t packedCode, uint8_t effectCode, uint16_t skillIndex) {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);

    // 1. Master enable switch
    if (!g_Policy.Enabled)
        return false;

    // 2. Hard floor: Deny lists
    if (g_Policy.DenyEffectCode.count(effectCode) > 0)
        return false;
    if (g_Policy.DenySkillIndex.count(skillIndex) > 0)
        return false;

    // 3. Override table (per CalcEffectBit)
    auto it = g_Policy.Override.find(packedCode);
    if (it != g_Policy.Override.end())
        return it->second;

    // 4. Axis gate (Help vs Harmful)
    if (byContType == 1) {
        if (!g_Policy.AllowHelp) return false;
    } else if (byContType == 0) {
        if (!g_Policy.AllowHarmful) return false;
    }

    // 5. Default allow fallback
    return g_Policy.DefaultAllow;
}

static void HandleCancelRequest(unsigned int n, _MSG_HEADER* pMsgHeader, const _effect_cancel_request_zocl *req) {
    // m_wSize includes the four-byte native message header. Reject truncated
    // packets before reading any payload member (the shared contract is 8 bytes).
    if (!req || !pMsgHeader || n >= 2532 ||
        pMsgHeader->m_wSize != sizeof(_MSG_HEADER) + sizeof(_effect_cancel_request_zocl))
        return;

    uint32_t dwRaw = req->dwRawCode;

    // 1. Sanity checks
    if (req->byContType > 1 || req->byReserved != 0) {
        return;
    }

    // 2. Abuse control: Rate limiter
    if (n < 2532) {
        DWORD now = GetTickCount();
        if (now - s_RateLimits[n].lastResetTick >= 1000) {
            s_RateLimits[n].lastResetTick = now;
            s_RateLimits[n].count = 0;
        }
        int maxRate = 5;
        {
            std::lock_guard<std::mutex> lock(g_PolicyMutex);
            maxRate = g_Policy.RateLimitPerSec;
        }
        if (++s_RateLimits[n].count > maxRate) {
            return;
        }
    }

    // 3. Resolve CPlayer pointer from index n
    uintptr_t baseExe = SynaptixCore::GetExeBase();
    uintptr_t pPlayer = (n < 2532) ? (baseExe + RVA::g_Player + (uintptr_t)n * 0xC6E0) : 0;
    BYTE bOper = (pPlayer && !IsBadReadPtr((void*)pPlayer, 0x1000)) ? *(BYTE*)(pPlayer + 0x751) : 0;

    bool bValid = pPlayer && !IsBadReadPtr((void*)pPlayer, 0x1000) && bOper != 0;

    if (!bValid) {
        return;
    }

    // 4. Scan regular buffs (m_SFCont, offset 0xFC) and aura buffs (m_SFContAura, offset 0x3FC)
    struct ContTarget {
        uint8_t contType;
        bool bAura;
        uintptr_t baseOffset;
    };

    ContTarget targets[] = {
        { req->byContType, false, 0xFC + ((uintptr_t)req->byContType * 0x180) },
        { req->byContType, true,  0x3FC + ((uintptr_t)req->byContType * 0x180) },
        { (uint8_t)(1 - req->byContType), false, 0xFC + ((uintptr_t)(1 - req->byContType) * 0x180) },
        { (uint8_t)(1 - req->byContType), true,  0x3FC + ((uintptr_t)(1 - req->byContType) * 0x180) }
    };

    uint16_t reqIndex = req->wEffectCode & 0xFFF;
    uint8_t  reqEff   = (req->wEffectCode >> 12) & 0xF;

    if (!fnGetRecord) {
        fnGetRecord = (tGetRecord)(baseExe + RVA::GetRecord);
    }

    for (const auto& tgt : targets) {
        uintptr_t baseAddr = pPlayer + tgt.baseOffset;

        for (int slot = 0; slot < 8; ++slot) {
            uintptr_t pSlot = baseAddr + (slot * 0x30);
            uint8_t bExist = *(uint8_t*)pSlot;
            uint8_t sEffectCode = *(uint8_t*)(pSlot + 1);
            uint16_t sEffectIndex = *(uint16_t*)(pSlot + 2);
            uint16_t packed = (uint16_t)(sEffectIndex | ((uint16_t)sEffectCode << 12));

            _BASE_FLD* pFld = nullptr;
            uint32_t parsedCode = 0;
            uint16_t parsedLow16 = 0;

            if (bExist && fnGetRecord && sEffectCode < 4) {
                void* pTbl = (void*)(baseExe + RVA::EffectRecordTables + (uintptr_t)sEffectCode * RVA::RecordDataStride);
                pFld = fnGetRecord(pTbl, (int)sEffectIndex);
                if (pFld && !IsBadReadPtr(pFld, sizeof(_BASE_FLD))) {
                    char recordCode[sizeof(pFld->m_strCode) + 1] = {};
                    memcpy(recordCode, pFld->m_strCode, sizeof(pFld->m_strCode));
                    parsedCode = (uint32_t)strtoul(recordCode, nullptr, 16);
                    parsedLow16 = (uint16_t)parsedCode;
                }
            }

            bool isMatch = false;
            if (bExist) {
                // Direct match for Mount Skill (Skill Index 48, Code AF1F2)
                if (sEffectCode == 0 && sEffectIndex == 48) {
                    if ((dwRaw == 0xAF1F2 && req->wEffectCode == 0xF1F2) ||
                        ((dwRaw == 0 || dwRaw == 48) && req->wEffectCode == 48) ||
                        (dwRaw == 0 && req->wEffectCode == 0xF1F2)) {
                        isMatch = true;
                    }
                }
                // 1. Direct match by full 32-bit code (e.g. 0x000AF002 == 0x000AF002)
                else if (dwRaw != 0 && parsedCode != 0 && parsedCode == dwRaw) {
                    isMatch = true;
                }
                // 2. Match by low 16 bits of parsed hex code (e.g. 0xF002 == 0xF002)
                else if (parsedLow16 != 0 && parsedLow16 == req->wEffectCode) {
                    isMatch = true;
                }
                // 3. Match by low 12-bit code index and high 4-bit effect
                else if (parsedCode != 0 && (parsedCode & 0xFFF) == reqIndex && (reqEff == 0xF || reqEff == ((parsedCode >> 12) & 0xF))) {
                    isMatch = true;
                }
                // 4. Match by server packed code
                else if (packed == req->wEffectCode) {
                    isMatch = true;
                }
                // 5. Match by effect table index directly
                else if (sEffectIndex == reqIndex && (reqEff == 0xF || reqEff == sEffectCode)) {
                    isMatch = true;
                }
            }

            if (isMatch) {
                bool allowed = IsCancellable(tgt.contType, packed, sEffectCode, sEffectIndex);
                bool logResult = false;
                {
                    std::lock_guard<std::mutex> lock(g_PolicyMutex);
                    logResult = allowed ? g_Policy.LogRemoved : g_Policy.LogDenied;
                }
                if (allowed) {
                    if (!fnRemoveSFContEffect) {
                        fnRemoveSFContEffect = (tRemoveSFContEffect)(baseExe + RVA::RemoveSFContEffect);
                    }
                    if (fnRemoveSFContEffect) {
                        fnRemoveSFContEffect((void*)pPlayer, tgt.contType, (unsigned short)slot, false, tgt.bAura);
                    }
                }
                // [Aether] Disabled noisy [RightClickBuff] log on ZoneServer console.
                // if (logResult) {
                //     printf("[RightClickBuff] player=%u type=%u slot=%d aura=%d effect=%u index=%u result=%s exists=%u\n",
                //            n, (unsigned int)tgt.contType, slot, (int)tgt.bAura,
                //            (unsigned int)sEffectCode, (unsigned int)sEffectIndex,
                //            allowed ? "remove" : "denied", (unsigned int)*(uint8_t*)pSlot);
                // }
                (void)logResult;
                return;
            }
        }
    }

    // 5. Scan BuffExtension shadow slots (8..15) if active
    if (Mods::BuffExtension::IsEnabled()) {
        const uint8_t contOrder[2] = {
            req->byContType,
            static_cast<uint8_t>(1u - req->byContType)
        };
        for (uint8_t ct : contOrder) {
            const int maxSlots = (ct == 1)
                ? static_cast<int>(Mods::BuffExtension::GetMaxHelpSlots())
                : static_cast<int>(Mods::BuffExtension::GetMaxDmgSlots());
            const int shadowCount = (maxSlots > 8) ? (maxSlots - 8) : 0;
            for (int shadowIdx = 0; shadowIdx < shadowCount; ++shadowIdx) {
                Mods::BuffExtension::ShadowSlotView sv{};
                if (!Mods::BuffExtension::GetShadowSlot(reinterpret_cast<void*>(pPlayer), ct, shadowIdx, sv)) {
                    continue;
                }
                const uint8_t  sEffectCode  = sv.effectCode;
                const uint16_t sEffectIndex = sv.effectIndex;
                const uint16_t packed       = static_cast<uint16_t>(sEffectIndex | (static_cast<uint16_t>(sEffectCode) << 12));

                uint32_t parsedCode  = 0;
                uint16_t parsedLow16 = 0;
                if (fnGetRecord && sEffectCode < 4) {
                    void* pTbl = reinterpret_cast<void*>(baseExe + RVA::EffectRecordTables + static_cast<uintptr_t>(sEffectCode) * RVA::RecordDataStride);
                    _BASE_FLD* pFld = fnGetRecord(pTbl, static_cast<int>(sEffectIndex));
                    if (pFld && !IsBadReadPtr(pFld, sizeof(_BASE_FLD))) {
                        char recordCode[sizeof(pFld->m_strCode) + 1] = {};
                        memcpy(recordCode, pFld->m_strCode, sizeof(pFld->m_strCode));
                        parsedCode  = static_cast<uint32_t>(strtoul(recordCode, nullptr, 16));
                        parsedLow16 = static_cast<uint16_t>(parsedCode);
                    }
                }

                bool isMatch = false;
                if (dwRaw != 0 && parsedCode != 0 && parsedCode == dwRaw) {
                    isMatch = true;
                } else if (parsedLow16 != 0 && parsedLow16 == req->wEffectCode) {
                    isMatch = true;
                } else if (parsedCode != 0 && (parsedCode & 0xFFFu) == reqIndex && (reqEff == 0xFu || reqEff == ((parsedCode >> 12) & 0xFu))) {
                    isMatch = true;
                } else if (packed == req->wEffectCode) {
                    isMatch = true;
                } else if (sEffectIndex == reqIndex && (reqEff == 0xFu || reqEff == sEffectCode)) {
                    isMatch = true;
                }

                if (isMatch) {
                    if (IsCancellable(ct, packed, sEffectCode, sEffectIndex)) {
                        Mods::BuffExtension::RemoveShadow(reinterpret_cast<void*>(pPlayer), ct, shadowIdx);
                    }
                    return;
                }
            }
        }
    }
}

static char __fastcall Detour_ClientLineAnalysis(void *pThis, unsigned int n, _MSG_HEADER *pMsgHeader, void *pMsg) {
    if (pMsgHeader) {
        const uint8_t t0 = pMsgHeader->m_byType[0];
        const uint8_t t1 = pMsgHeader->m_byType[1];

        // Non-consuming traffic observer for AutoReconnect session tracking
        Mods::AutoReconnect::ObserveClientLinePacket(n, t0, t1);

        if (t0 == 17 && t1 == 110) {
            if (pMsg && Synaptix::LicenseManager::IsModAllowed(ModNames::RightClickBuff)) {
                HandleCancelRequest(n, pMsgHeader, (_effect_cancel_request_zocl*)pMsg);
            }
            return 1;
        }

        if (Mods::ItemLock::OnClientPacket(n, pMsgHeader, pMsg)) {
            return 1;
        }

        if (t0 == 17 && t1 == 115) {
            if (Synaptix::LicenseManager::IsModAllowed(ModNames::NpcBuffer) &&
                Mods::NpcBuffer::OnClientPacket(n, pMsgHeader, pMsg)) {
                return 1;
            }
            return 1;
        }

        if (t0 == 85 && t1 == 18) {
            if (Synaptix::LicenseManager::IsModAllowed(ModNames::ItemCollection)) {
                Mods::ItemCollection::OnClientPacketRaw(n, pMsgHeader, pMsg);
            }
            return 1;
        }
        if (t0 == 3 && (t1 == 1 || t1 == 3 || t1 == 5)) {
            if (Synaptix::LicenseManager::IsModAllowed(ModNames::ItemCollection)) {
                Mods::ItemCollection::OnClientPacketRaw(n, pMsgHeader, pMsg);
            }
        }

        if (t0 == 30 || (t0 == 85 && (t1 == 19 || t1 == 20))) {
            const uint32_t bodyLen = (pMsgHeader->m_wSize >= 4)
                ? static_cast<uint32_t>(pMsgHeader->m_wSize - 4)
                : 0u;
            const uintptr_t baseExe = SynaptixCore::GetExeBase();
            void* pPlr = (baseExe && n < 2532u)
                ? reinterpret_cast<void*>(baseExe + RVA::g_Player + static_cast<uintptr_t>(n) * 0xC6E0u)
                : nullptr;
            if (t0 == 30 || (t0 == 85 && t1 == 19)) {
                if (Synaptix::LicenseManager::IsModAllowed(ModNames::AuctionHouse) &&
                    Mods::AuctionHouse::OnClientPacket(pPlr, t0, t1, reinterpret_cast<const uint8_t*>(pMsg), bodyLen)) {
                    return 1;
                }
                if (t0 == 85 && t1 == 19) {
                    return 1;
                }
            } else if (t0 == 85 && t1 == 20) {
                if (Synaptix::LicenseManager::IsModAllowed(ModNames::PartySizeExpansion)) {
                    Mods::PartySizeExpansion::OnClientPacket(pPlr, t0, t1, reinterpret_cast<const uint8_t*>(pMsg), bodyLen);
                }
                return 1;
            }
        }
    }

    return OriginalClientLineAnalysis(pThis, n, pMsgHeader, pMsg);
}

int Lua_ApplyRightClickBuffPolicy(lua_State* L) {
    std::lock_guard<std::recursive_mutex> luaLock(g_LuaMutex);
    std::lock_guard<std::mutex> policyLock(g_PolicyMutex);

    g_Policy.Override.clear();
    g_Policy.DenyEffectCode.clear();
    g_Policy.DenySkillIndex.clear();

    // Default policy
    g_Policy.Enabled = true;
    g_Policy.AllowHelp = true;
    g_Policy.AllowHarmful = false;
    g_Policy.DefaultAllow = true;
    g_Policy.RateLimitPerSec = 5;
    g_Policy.LogRemoved = true;
    g_Policy.LogDenied = false;

    if (!L) return 0;

    lua_getglobal(L, "System_Mod_RightClickBuff");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return 0;
    }

    lua_getfield(L, -1, "Config");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 2);
        return 0;
    }

    auto readBool = [&](const char* key, bool defaultVal) {
        lua_getfield(L, -1, key);
        bool val = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : defaultVal;
        lua_pop(L, 1);
        return val;
    };

    auto readInt = [&](const char* key, int defaultVal) {
        lua_getfield(L, -1, key);
        int val = lua_isnumber(L, -1) ? (int)lua_tonumber(L, -1) : defaultVal;
        lua_pop(L, 1);
        return val;
    };

    g_Policy.Enabled = readBool("Enabled", true);
    g_Policy.AllowHelp = readBool("AllowHelp", true);
    g_Policy.AllowHarmful = readBool("AllowHarmful", false);
    g_Policy.DefaultAllow = readBool("DefaultAllow", true);
    g_Policy.RateLimitPerSec = readInt("RateLimitPerSec", 5);
    if (g_Policy.RateLimitPerSec < 1) g_Policy.RateLimitPerSec = 1;
    if (g_Policy.RateLimitPerSec > 20) g_Policy.RateLimitPerSec = 20;

    g_Policy.LogRemoved = readBool("LogRemoved", true);
    g_Policy.LogDenied = readBool("LogDenied", false);

    // Read Override table: [packedCode] = bool
    lua_getfield(L, -1, "Override");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_isnumber(L, -2) && lua_isboolean(L, -1)) {
                uint16_t code = (uint16_t)lua_tonumber(L, -2);
                bool allow = lua_toboolean(L, -1) != 0;
                g_Policy.Override[code] = allow;
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    // Read DenyEffectCode table: [effectCode] = true
    lua_getfield(L, -1, "DenyEffectCode");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_isnumber(L, -2)) {
                uint8_t code = (uint8_t)lua_tonumber(L, -2);
                g_Policy.DenyEffectCode.insert(code);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    // Read DenySkillIndex table: [skillIndex] = true
    lua_getfield(L, -1, "DenySkillIndex");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_isnumber(L, -2)) {
                uint16_t idx = (uint16_t)lua_tonumber(L, -2);
                g_Policy.DenySkillIndex.insert(idx);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    lua_pop(L, 2); // pop Config and System_Mod_RightClickBuff

    if (SynaptixCore::IsDebugMode()) {
        printf("[BuffCancel] Policy updated: Enabled=%d AllowHelp=%d AllowHarmful=%d RateLimit=%d/s DeniedSkills=%zu DeniedEffects=%zu\n",
               g_Policy.Enabled, g_Policy.AllowHelp, g_Policy.AllowHarmful, g_Policy.RateLimitPerSec,
               g_Policy.DenySkillIndex.size(), g_Policy.DenyEffectCode.size());
    }

    return 0;
}

void Install() {
    uintptr_t baseExe = SynaptixCore::GetExeBase();

    if (MH_CreateHook((LPVOID)(baseExe + RVA::ClientLineAnalysis), &Detour_ClientLineAnalysis, (LPVOID*)&OriginalClientLineAnalysis) == MH_OK) {
        MH_EnableHook((LPVOID)(baseExe + RVA::ClientLineAnalysis));
        if (SynaptixCore::IsDebugMode()) {
            printf("%-20s %s\n", "[Synaptix::Buff]", "Right-Click Remove Buff Dispatcher Active [17,110].");
        }
    } else {
        printf("%-20s %s\n", "[Synaptix::Buff]", "FAILED to install ClientLineAnalysis hook!");
    }
}

} // namespace RightClickBuff
} // namespace Mods
