#pragma once
// ============================================================================
// SYNAPTIX SERVER MOD: NPC BUFFER (ZoneServer x64)
// ============================================================================
// Authoritative [17, 115] C2S request handler and [17, 116] S2C responder.
// Invoked from RightClickBuff::Detour_ClientLineAnalysis without installing a
// duplicate MinHook detour on CNetworkEX::ClientLineAnalysis (RVA 0x16EE90).

#include "protocol/NpcBufferProtocol.h"
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

struct lua_State;

namespace Mods {
namespace NpcBuffer {

// Initialize native ZoneServer function pointers and default buff catalog.
void Install();

// Called from ClientLineAnalysis dispatcher (RightClickBuff.cpp).
// Returns true if packet [17, 115] was consumed, false to forward natively.
bool OnClientPacket(unsigned int clientIndex, const void* pMsgHeader, void* pMsg);

// Reads System_Mod_NpcBuffer.Config (fallback: Mod_NpcBuffer) under g_LuaMutex.
int Lua_ApplyNpcBufferPolicy(lua_State* L);

// Optional GM command handler (%npcbuff / %npcbuffer reload).
int Lua_NpcBufferCommand(lua_State* L);

// Native GM cheat-command entrypoint (%npcbuff status|reload|open).
// Returns true if command was matched as %npcbuff/%npcbuffer (enforces userDgr >= minGmGrade).
bool HandleGmCommand(void* pPlayer, const char* cmdLine);

// Pushes a catalog reply directly to a player (GM %npcbuff test helper).
bool HandleGmTestOpen(void* pPlayer);

// ── Pure Policy / Validation Helpers (Unit-Testable Without ZoneServer) ─────
namespace Detail {

struct BuffEntry {
    std::string name;
    uint8_t     effectCode = NpcBufferProtocol::EffectCodeForce; // 0=Skill, 1=Force, 2=ClassSkill
    uint16_t    effectIndex = 0;
    uint8_t     level = NpcBufferProtocol::DefaultBuffLevel;     // 1..7
    uint32_t    cost = 5000;
    uint8_t     raceMask = 0; // 0 = derive from Force/Skill/ClassSkill m_strUsableRace
};

struct PolicySnapshot {
    bool     enabled            = true;
    uint32_t buttonId           = NpcBufferProtocol::ButtonId; // 156
    float    maxDistance        = 60.0f;
    int      rateLimitPerSec    = 3;
    bool     requireNpcClass    = true;
    bool     requirePremium     = false;
    int      minLevel           = 1;
    bool     chargeEnabled      = true;
    NpcBufferProtocol::Currency currency = NpcBufferProtocol::Currency::Race;
    uint32_t defaultCost        = 5000;
    bool     blockInCombat      = true;
    uint8_t  defaultLevel       = NpcBufferProtocol::DefaultBuffLevel;
    bool     allowSlashCommand  = false;
    bool     requireGmForSlash  = true;
    uint8_t  minGmGrade         = 2;
    bool     logPurchases       = false;
    std::unordered_set<std::string> npcCodes; // Optional extra NPC code whitelist
    std::vector<BuffEntry> buffs;
};

struct RateBucket {
    uint32_t windowStartMs = 0;
    int      count = 0;
};

// Default 4.15 catalog using verified Force.dat & ClassSkill.dat indices.
inline std::vector<BuffEntry> BuildDefaultCatalog() {
    using namespace NpcBufferProtocol;
    return {
        // Bellato (Race 0) — Force.dat (byEffectCode = 1)
        { "Agility",      EffectCodeForce,      18, DefaultBuffLevel, 5000,  RaceBitBellato  }, // 7106
        { "Velocity",     EffectCodeForce,      17, DefaultBuffLevel, 5000,  RaceBitBellato  }, // 7105
        { "Aegis",        EffectCodeForce,      19, DefaultBuffLevel, 10000, RaceBitBellato  }, // 7107
        // Cora (Race 1) — Force.dat (byEffectCode = 1)
        { "Celerity",     EffectCodeForce,      0,  DefaultBuffLevel, 5000,  RaceBitCora     }, // 8000
        { "Velocity",     EffectCodeForce,      5,  DefaultBuffLevel, 5000,  RaceBitCora     }, // 8005
        { "Acuity",       EffectCodeForce,      6,  DefaultBuffLevel, 10000, RaceBitCora     }, // 8006
        // Accretia (Race 2) — ClassSkill.dat (byEffectCode = 2)
        { "Nimble Joint", EffectCodeClassSkill, 471, DefaultBuffLevel, 5000, RaceBitAccretia }, // 4F1EF
    };
}

// Parse RF Online 8-char usable-race mask (e.g. "11000000"=Bellato, "00110000"=Cora,
// "00001000"=Accretia, "11111000"=All).
inline uint8_t ParseUsableRaceMask(const char* usableRaceStr) {
    if (!usableRaceStr) return 0;
    uint8_t mask = 0;
    if (usableRaceStr[0] == '1' || usableRaceStr[1] == '1') {
        mask |= NpcBufferProtocol::RaceBitBellato;
    }
    if (usableRaceStr[2] != '\0' && (usableRaceStr[2] == '1' || usableRaceStr[3] == '1')) {
        mask |= NpcBufferProtocol::RaceBitCora;
    }
    if (usableRaceStr[0] != '\0' && usableRaceStr[1] != '\0' &&
        usableRaceStr[2] != '\0' && usableRaceStr[3] != '\0' &&
        usableRaceStr[4] == '1') {
        mask |= NpcBufferProtocol::RaceBitAccretia;
    }
    return mask;
}

inline NpcBufferProtocol::Currency ParseCurrencyMode(const char* mode) {
    if (!mode || !mode[0]) return NpcBufferProtocol::Currency::Race;
    auto eqNoCase = [](const char* a, const char* b) {
        while (*a && *b) {
            char ca = (*a >= 'A' && *a <= 'Z') ? static_cast<char>(*a + 32) : *a;
            char cb = (*b >= 'A' && *b <= 'Z') ? static_cast<char>(*b + 32) : *b;
            if (ca != cb) return false;
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    };
    if (eqNoCase(mode, "free") || eqNoCase(mode, "none")) {
        return NpcBufferProtocol::Currency::Free;
    }
    if (eqNoCase(mode, "race") || eqNoCase(mode, "racial") || eqNoCase(mode, "dalant") ||
        eqNoCase(mode, "disena") || eqNoCase(mode, "cp")) {
        return NpcBufferProtocol::Currency::Race;
    }
    if (eqNoCase(mode, "gold")) {
        return NpcBufferProtocol::Currency::Gold;
    }
    if (eqNoCase(mode, "pvpcash") || eqNoCase(mode, "pvp") || eqNoCase(mode, "pvp_cash")) {
        return NpcBufferProtocol::Currency::PvpCash;
    }
    if (eqNoCase(mode, "cash") || eqNoCase(mode, "cashcoin") || eqNoCase(mode, "cash_coin")) {
        return NpcBufferProtocol::Currency::CashUnsupported;
    }
    return NpcBufferProtocol::Currency::Race;
}

inline bool ConsumeRateToken(RateBucket& bucket, uint32_t nowMs, int maxPerSec) {
    const int limit = (maxPerSec < 1) ? 1 : ((maxPerSec > 20) ? 20 : maxPerSec);
    if (bucket.windowStartMs == 0 || (nowMs - bucket.windowStartMs) >= 1000u) {
        bucket.windowStartMs = nowMs;
        bucket.count = 0;
    }
    if (bucket.count >= limit) {
        return false;
    }
    ++bucket.count;
    return true;
}

inline const BuffEntry* FindBuffByKey(const std::vector<BuffEntry>& list, uint16_t buffKey) {
    const uint8_t  code = NpcBufferProtocol::UnpackEffectCode(buffKey);
    const uint16_t idx  = NpcBufferProtocol::UnpackEffectIndex(buffKey);
    for (const auto& entry : list) {
        if (entry.effectCode == code && entry.effectIndex == idx) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace Detail

} // namespace NpcBuffer
} // namespace Mods
