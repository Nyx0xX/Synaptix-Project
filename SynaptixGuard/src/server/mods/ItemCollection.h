#pragma once
#include "catalog/ItemCollectionCatalog.h"
#include "protocol/ItemCollectionProtocol.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace Mods {
namespace ItemCollection {

struct EffectOverride {
    bool  enabled = true;
    float scale   = 1.0f;
    float cap     = 0.0f; // 0 = uncapped (native units)
};

struct PolicySnapshot {
    bool        enabled              = false;
    uint8_t     scopeMode            = ItemCollectionProtocol::ScopeCharacter;
    std::string catalogPath          = "Synaptix/Data/ItemCollection.bin";
    bool        requireExactUpgrade  = false;
    bool        allowHigherUpgrade   = true;
    bool        enablePeriodExpiry   = true;
    bool        enableNpcButton      = true;
    bool        allowInactiveRows    = false;
    bool        allowMismatch0002500 = true;
    float       globalStatScale      = 1.0f;
    uint32_t    registerCooldownMs   = 250;
    bool        logOperations        = false;
    std::unordered_map<uint16_t, EffectOverride> effectOverrides;
};

struct CompletionRecord {
    uint64_t completedAtUtc = 0;
    uint64_t expiresAtUtc   = 0; // 0 = permanent
    bool     rewardClaimed  = false;
};

// Exact aggregated totals across all 36 RF 4.55 ItemCollection effect codes (native units).
struct AggregatedStats {
    static constexpr size_t kMaxEffectCode = 64;
    std::array<float, kMaxEffectCode> byCode{};
    uint16_t activeCompletedCount = 0;

    float Get(uint16_t code) const {
        return (code < kMaxEffectCode) ? byCode[code] : 0.0f;
    }
    void Clear() {
        byCode.fill(0.0f);
        activeCompletedCount = 0;
    }
};

// Pure deterministic aggregator (unit-testable without ZoneServer binary).
AggregatedStats ComputeAggregatedStats(
    const ::ItemCollection::Catalog& catalog,
    const std::unordered_map<uint16_t, CompletionRecord>& completed,
    const PolicySnapshot& policy,
    uint64_t nowUtc);

// Lifecycle & hook installation (called from SynaptixExtension::InstallAll)
void Install();
void Shutdown();

// Lua policy bridge (registered as apply_item_collection_policy in LuaManager)
int Lua_ApplyItemCollectionPolicy(lua_State* L);

// Game-socket C2S packet handler (called from shared ClientLineAnalysis chain; returns true = swallowed)
bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType, const uint8_t* body, uint32_t bodyLen);

// Legacy overload matching ItemLock::OnClientPacket(n, pMsgHeader, pMsg) signature for convenience
bool OnClientPacketRaw(unsigned int clientIndex, const void* pMsgHeader, void* pMsg);

// Main-thread periodic tick (drains async DB load queue + runs timed expiry sweep)
void OnMainLoopTick();

// Player lifecycle callbacks (called from Hooks.cpp NetClose / EnterWorld)
void OnPlayerEnterWorld(unsigned int clientIndex, uint32_t charSerial);
void OnPlayerNetClose(void* pPlayer);

// GM command handler (called from unified % dispatcher; checks m_byUserDgr >= 2 internally)
// Supports: %collection status | reset [idx] | complete <idx> | reload
bool HandleGmCommand(void* pPlayer, const char* cmdLine);

// TCP 10005 read-only catalog handler (opcode 1300 -> 1301, license-gated, zero mutations)
// Returns empty vector when licenseAllowed == false or feature disabled.
std::vector<char> HandleTcpCatalogRequest(const uint8_t* reqBody, size_t reqLen, bool licenseAllowed);

// Thread-safe runtime query helpers
bool IsEnabled();
uint32_t GetLoadedCatalogCrc32();
PolicySnapshot GetPolicySnapshot();

} // namespace ItemCollection
} // namespace Mods
