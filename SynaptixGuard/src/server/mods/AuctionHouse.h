#pragma once

#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace Mods {
namespace AuctionHouse {

namespace Detail {

// Per-listing in-flight anti-dupe lock table keyed by dwRegistSerial and
// tagged with owning buyerSerial so completing/rolling back one buyer's
// transaction NEVER clears another buyer's active locks.
class BuyerScopedSerialGuard {
public:
    struct LockEntry {
        uint32_t buyerSerial = 0;
        uint64_t acquiredMs  = 0;
    };

    bool TryAcquire(uint32_t registSerial, uint32_t buyerSerial,
                    uint64_t nowMs, uint64_t ttlMs = 30000ull) {
        if (registSerial == 0u || buyerSerial == 0u) return false;
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_active.find(registSerial);
        if (it != m_active.end()) {
            if (nowMs >= it->second.acquiredMs && (nowMs - it->second.acquiredMs) < ttlMs) {
                return false;
            }
        }
        m_active[registSerial] = LockEntry{ buyerSerial, nowMs };
        return true;
    }

    // Atomically acquires all serials in the batch for buyerSerial; rolls back
    // all newly acquired serials if any single serial conflicts or is invalid.
    bool TryAcquireBatch(uint32_t buyerSerial, const uint32_t* serials, size_t count,
                         uint64_t nowMs, uint64_t ttlMs = 30000ull,
                         uint32_t* outConflictSerial = nullptr) {
        if (buyerSerial == 0u || !serials || count == 0u) return false;
        std::lock_guard<std::mutex> lock(m_mutex);

        for (size_t i = 0; i < count; ++i) {
            const uint32_t s = serials[i];
            if (s == 0u) {
                if (outConflictSerial) *outConflictSerial = 0u;
                return false;
            }
            // Reject duplicate serials within the same batch
            for (size_t j = 0; j < i; ++j) {
                if (serials[j] == s) {
                    if (outConflictSerial) *outConflictSerial = s;
                    return false;
                }
            }
            auto it = m_active.find(s);
            if (it != m_active.end()) {
                if (nowMs >= it->second.acquiredMs && (nowMs - it->second.acquiredMs) < ttlMs) {
                    if (outConflictSerial) *outConflictSerial = s;
                    return false;
                }
            }
        }

        for (size_t i = 0; i < count; ++i) {
            m_active[serials[i]] = LockEntry{ buyerSerial, nowMs };
        }
        return true;
    }

    void Release(uint32_t registSerial) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_active.erase(registSerial);
    }

    size_t ReleaseByBuyer(uint32_t buyerSerial) {
        if (buyerSerial == 0u) return 0u;
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t removed = 0u;
        for (auto it = m_active.begin(); it != m_active.end(); ) {
            if (it->second.buyerSerial == buyerSerial) {
                it = m_active.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

    bool IsLocked(uint32_t registSerial, uint64_t nowMs, uint64_t ttlMs = 30000ull) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_active.find(registSerial);
        if (it == m_active.end()) return false;
        return (nowMs >= it->second.acquiredMs) && ((nowMs - it->second.acquiredMs) < ttlMs);
    }

    size_t SweepExpired(uint64_t nowMs, uint64_t ttlMs = 30000ull) {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t removed = 0u;
        for (auto it = m_active.begin(); it != m_active.end(); ) {
            if (nowMs >= it->second.acquiredMs && (nowMs - it->second.acquiredMs) >= ttlMs) {
                it = m_active.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

    size_t ActiveCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_active.size();
    }

    void Clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_active.clear();
    }

private:
    mutable std::mutex m_mutex;
    std::unordered_map<uint32_t, LockEntry> m_active;
};

} // namespace Detail

// Lifecycle (called from SynaptixExtension::InstallAll / Core shutdown)
void Install();
void Shutdown();

// Lua policy binding: apply_auction_house_policy()
int Lua_ApplyAuctionHousePolicy(lua_State* L);

// Server C2S packet hook (wired into RightClickBuff::Detour_ClientLineAnalysis chain)
// Returns true if packet was consumed/blocked, false to forward to native ZoneServer.
bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* body, uint32_t bodyLen);

// GM command handler (wired into WarSimulationBots::Detour_ProcessCheatCommand chain)
// Handles `%ah ...` commands with internal GM grade validation.
bool HandleGmCommand(void* pPlayer, const char* cmdLine);

// Player session lifecycle & main-thread tick
void OnPlayerEnterWorld(void* pPlayer);
void OnPlayerLeaveWorld(void* pPlayer);
void OnMainLoopTick();

// Control-plane read-only config payload for TCP 10005 Opcode 1500/1501
std::vector<char> BuildSyncConfigPayload();

// Policy status queries
bool IsEnabled();
bool IsCrossRaceEnabled();

} // namespace AuctionHouse
} // namespace Mods
