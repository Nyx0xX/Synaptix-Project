#pragma once
#include "protocol/BuffExtensionProtocol.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

struct lua_State;

namespace Mods {
namespace BuffExtension {

// Read-only view of a single shadow slot exposed for RightClickBuff & diagnostics.
struct ShadowSlotView {
    uint8_t  contCode     = 0; // 0 = Harmful (DCF), 1 = Help (HCF)
    uint8_t  shadowIndex  = 0; // 0..7 (logical slot 8..15)
    uint8_t  effectCode   = 0; // 0 = Skill, 1 = Force
    uint16_t effectIndex  = 0;
    uint8_t  level        = 0; // 1..7 (1-based)
    uint16_t remainingSec = 0;
};

// Pure header-only binary-matched structs and slot decision logic.
// Kept free of Win32 / MinHook / Lua dependencies so ServerTests can exercise
// every slot, refresh, FIFO eviction, expiry, and persistence invariant headlessly.
namespace Detail {

constexpr size_t kMaxPlayers       = 2532;
constexpr uint16_t kMountSkillIdx  = 48; // Class 2 Ride Mount (AF1F2) — stays in native slots

// Exact 48-byte layout of native ZoneServer `_sf_continous` (verified from x64 ASM & .h).
struct alignas(4) NativeSFCont {
    uint8_t  m_bExist;            // +0x00
    uint8_t  m_byEffectCode;      // +0x01
    uint16_t m_wEffectIndex;      // +0x02
    uint8_t  m_byLv;              // +0x04 (1-based: 1..7)
    uint8_t  m_pad05[3];          // +0x05..0x07
    uint32_t m_dwStartSec;        // +0x08
    uint16_t m_wDurSec;           // +0x0C
    uint16_t m_pad0E;             // +0x0E
    uint32_t m_dwEffSerial;       // +0x10
    int32_t  m_nCumulCounter;     // +0x14
    uint32_t m_dwPlayerSerial;    // +0x18
    char     m_wszPlayerName[17]; // +0x1C..0x2C
    uint8_t  m_pad2D[3];          // +0x2D..0x2F
};

static_assert(sizeof(NativeSFCont) == 0x30, "NativeSFCont must match 48-byte _sf_continous");
static_assert(offsetof(NativeSFCont, m_byEffectCode) == 0x01, "m_byEffectCode offset mismatch");
static_assert(offsetof(NativeSFCont, m_wEffectIndex) == 0x02, "m_wEffectIndex offset mismatch");
static_assert(offsetof(NativeSFCont, m_byLv) == 0x04, "m_byLv offset mismatch");
static_assert(offsetof(NativeSFCont, m_dwStartSec) == 0x08, "m_dwStartSec offset mismatch");
static_assert(offsetof(NativeSFCont, m_wDurSec) == 0x0C, "m_wDurSec offset mismatch");
static_assert(offsetof(NativeSFCont, m_dwEffSerial) == 0x10, "m_dwEffSerial offset mismatch");
static_assert(offsetof(NativeSFCont, m_nCumulCounter) == 0x14, "m_nCumulCounter offset mismatch");
static_assert(offsetof(NativeSFCont, m_dwPlayerSerial) == 0x18, "m_dwPlayerSerial offset mismatch");
static_assert(offsetof(NativeSFCont, m_wszPlayerName) == 0x1C, "m_wszPlayerName offset mismatch");

struct ContParamEntry {
    int32_t m_nContParamCode;  // -1 = end, 0 = Rate, 1 = Plus, 2 = State
    int32_t m_nContParamIndex;
    float   m_fContValue[7];
};

static_assert(sizeof(ContParamEntry) == 0x24, "ContParamEntry must match 36-byte _cont_param_list");

struct PolicySnapshot {
    bool    enabled        = false;
    uint8_t maxHelpSlots   = BuffExtensionProtocol::NativeSlotCount;
    uint8_t maxDmgSlots    = BuffExtensionProtocol::NativeSlotCount;
    int32_t minPlayerLevel = 1;
    bool    persist        = true;
    bool    logExpansion   = false;

    uint8_t ShadowCapacity(uint8_t contCode) const {
        if (!enabled || contCode > 1) {
            return 0;
        }
        const uint8_t limit = (contCode == BuffExtensionProtocol::ContCodeHelp)
                                  ? BuffExtensionProtocol::ClampSlotLimit(maxHelpSlots)
                                  : BuffExtensionProtocol::ClampSlotLimit(maxDmgSlots);
        return static_cast<uint8_t>(limit - BuffExtensionProtocol::NativeSlotCount);
    }
};

struct ShadowPlayerState {
    uint32_t     charSerial = 0;
    NativeSFCont slots[2][BuffExtensionProtocol::MaxShadowSlots]{};
    uint8_t      activeCount[2]{};
    bool         dbLoaded = false;

    void ClearAll() {
        charSerial = 0;
        std::memset(slots, 0, sizeof(slots));
        activeCount[0] = 0;
        activeCount[1] = 0;
        dbLoaded = false;
    }

    void Recount(uint8_t contCode) {
        if (contCode > 1) return;
        uint8_t cnt = 0;
        for (uint8_t i = 0; i < BuffExtensionProtocol::MaxShadowSlots; ++i) {
            if (slots[contCode][i].m_bExist != 0) {
                ++cnt;
            }
        }
        activeCount[contCode] = cnt;
    }

    uint8_t TotalActive() const {
        return static_cast<uint8_t>(activeCount[0] + activeCount[1]);
    }
};

struct PersistedRow {
    uint8_t  contCode    = 0;
    uint8_t  slotIndex   = 0;
    uint8_t  effectCode  = 0;
    uint16_t effectIndex = 0;
    uint8_t  level       = 1;
    uint16_t leftSec     = 0;
};

enum class InsertAction : uint8_t {
    DelegateNative = 0, // Let native InsertSFContEffect handle normally
    Reject,             // Return rejectCode directly (11 = higher lv active, 0xF3 = >10% left)
    InsertShadow,       // Write into free shadow slot `targetSlot`
    RefreshShadow,      // Revert & re-apply existing shadow slot `targetSlot`
    EvictShadowInsert,  // Evict oldest shadow slot `targetSlot` and insert into it
    EvictNativeDelegate // Evict oldest native slot `targetSlot`, then delegate to native insert
};

struct InsertDecision {
    InsertAction action         = InsertAction::DelegateNative;
    uint8_t      targetSlot     = 0;
    uint8_t      rejectCode     = 0;
    bool         suppressUpMty  = false; // Mirrors native *pbUpMty = 0 when evicted buff has >10% left
};

inline uint16_t ComputeRemainingSec(const NativeSFCont& slot, uint32_t curSec) {
    if (!slot.m_bExist || slot.m_wDurSec == 0) {
        return 0;
    }
    const uint32_t elapsed = curSec - slot.m_dwStartSec;
    if (elapsed >= static_cast<uint32_t>(slot.m_wDurSec)) {
        return 0;
    }
    return static_cast<uint16_t>(static_cast<uint32_t>(slot.m_wDurSec) - elapsed);
}

inline bool IsShadowEligible(
    uint8_t contCode,
    uint8_t effectCode,
    uint16_t effectIndex,
    uint8_t level,
    bool isAuraSkill,
    bool isCumulative,
    int32_t playerLevel,
    const PolicySnapshot& policy) {
    if (!policy.enabled || contCode > 1) {
        return false;
    }
    if (policy.ShadowCapacity(contCode) == 0) {
        return false;
    }
    if (playerLevel < policy.minPlayerLevel) {
        return false;
    }
    // Only Skill (0) and Force (1) overflow into shadow slots.
    // ClassSkill (2), BulletItemEffect / Nuclear AfterEffect (3), Auras, Cumulative buffs,
    // and Ride Mount (AF1F2, skill idx 48) always stay in native storage.
    if (effectCode != BuffExtensionProtocol::EffectCodeSkill &&
        effectCode != BuffExtensionProtocol::EffectCodeForce) {
        return false;
    }
    if (level < 1 || level > 7) {
        return false;
    }
    if (isAuraSkill || isCumulative) {
        return false;
    }
    if (effectCode == BuffExtensionProtocol::EffectCodeSkill && effectIndex == kMountSkillIdx) {
        return false;
    }
    return true;
}

inline bool IsProtectedNativeSlot(const NativeSFCont& slot, int32_t afterEffectIdx) {
    if (!slot.m_bExist) {
        return false;
    }
    if (slot.m_byEffectCode == BuffExtensionProtocol::EffectCodeSkill &&
        slot.m_wEffectIndex == kMountSkillIdx) {
        return true;
    }
    if (afterEffectIdx >= 0 &&
        slot.m_byEffectCode == BuffExtensionProtocol::EffectCodeBullet &&
        static_cast<int32_t>(slot.m_wEffectIndex) == afterEffectIdx) {
        return true;
    }
    return false;
}

inline InsertDecision EvaluateInsert(
    const NativeSFCont nativeSlots[BuffExtensionProtocol::NativeSlotCount],
    const NativeSFCont shadowSlots[BuffExtensionProtocol::MaxShadowSlots],
    uint8_t shadowCap,
    uint8_t effectCode,
    uint16_t effectIndex,
    uint8_t level,
    uint16_t durSec,
    uint32_t curSec,
    int32_t afterEffectIdx) {
    InsertDecision out{};

    // 1. If already active in native slots 0..7, let native handle refresh/reject.
    for (uint8_t i = 0; i < BuffExtensionProtocol::NativeSlotCount; ++i) {
        if (nativeSlots[i].m_bExist &&
            nativeSlots[i].m_byEffectCode == effectCode &&
            nativeSlots[i].m_wEffectIndex == effectIndex) {
            out.action = InsertAction::DelegateNative;
            return out;
        }
    }

    // 2. If already active in shadow slots 0..MaxShadowSlots-1, mirror native duplicate rules.
    for (uint8_t i = 0; i < BuffExtensionProtocol::MaxShadowSlots; ++i) {
        if (shadowSlots[i].m_bExist &&
            shadowSlots[i].m_byEffectCode == effectCode &&
            shadowSlots[i].m_wEffectIndex == effectIndex) {
            if (shadowSlots[i].m_byLv > level) {
                out.action     = InsertAction::Reject;
                out.rejectCode = 11; // Higher level already active
                return out;
            }
            const uint16_t leftSec = ComputeRemainingSec(shadowSlots[i], curSec);
            if (shadowSlots[i].m_byLv == level && durSec > 0 &&
                (static_cast<float>(leftSec) / static_cast<float>(durSec)) > 0.1f) {
                out.action     = InsertAction::Reject;
                out.rejectCode = static_cast<uint8_t>(-13); // 0xF3: >10% duration remaining
                return out;
            }
            out.action     = InsertAction::RefreshShadow;
            out.targetSlot = i;
            return out;
        }
    }

    // 3. If any native slot 0..7 is empty, always prefer native storage.
    for (uint8_t i = 0; i < BuffExtensionProtocol::NativeSlotCount; ++i) {
        if (!nativeSlots[i].m_bExist) {
            out.action = InsertAction::DelegateNative;
            return out;
        }
    }

    // 4. Native 0..7 are full. If no shadow capacity is configured, delegate to native FIFO.
    if (shadowCap == 0) {
        out.action = InsertAction::DelegateNative;
        return out;
    }
    if (shadowCap > BuffExtensionProtocol::MaxShadowSlots) {
        shadowCap = BuffExtensionProtocol::MaxShadowSlots;
    }

    // 5. Find first free shadow slot.
    for (uint8_t i = 0; i < shadowCap; ++i) {
        if (!shadowSlots[i].m_bExist) {
            out.action     = InsertAction::InsertShadow;
            out.targetSlot = i;
            return out;
        }
    }

    // 6. All (8 + shadowCap) slots are full: global FIFO eviction by lowest m_dwEffSerial
    //    (skipping protected Nuclear AfterEffect and Ride Mount native slots).
    bool     foundVictim   = false;
    bool     victimIsShadow = true;
    uint8_t  victimSlot    = 0;
    uint32_t oldestSerial  = 0xFFFFFFFFu;
    const NativeSFCont* victimPtr = nullptr;

    for (uint8_t i = 0; i < BuffExtensionProtocol::NativeSlotCount; ++i) {
        if (!nativeSlots[i].m_bExist || IsProtectedNativeSlot(nativeSlots[i], afterEffectIdx)) {
            continue;
        }
        if (!foundVictim || nativeSlots[i].m_dwEffSerial < oldestSerial) {
            foundVictim    = true;
            victimIsShadow = false;
            victimSlot     = i;
            oldestSerial   = nativeSlots[i].m_dwEffSerial;
            victimPtr      = &nativeSlots[i];
        }
    }

    for (uint8_t i = 0; i < shadowCap; ++i) {
        if (!shadowSlots[i].m_bExist) {
            continue;
        }
        if (!foundVictim || shadowSlots[i].m_dwEffSerial < oldestSerial) {
            foundVictim    = true;
            victimIsShadow = true;
            victimSlot     = i;
            oldestSerial   = shadowSlots[i].m_dwEffSerial;
            victimPtr      = &shadowSlots[i];
        }
    }

    if (!foundVictim || !victimPtr) {
        out.action = InsertAction::DelegateNative;
        return out;
    }

    if (victimPtr->m_wDurSec > 0 && durSec > 0) {
        const uint16_t leftSec = ComputeRemainingSec(*victimPtr, curSec);
        if ((static_cast<float>(leftSec) / static_cast<float>(durSec)) > 0.1f) {
            out.suppressUpMty = true;
        }
    }

    out.action     = victimIsShadow ? InsertAction::EvictShadowInsert : InsertAction::EvictNativeDelegate;
    out.targetSlot = victimSlot;
    return out;
}

inline size_t CollectPersistSnapshot(
    const ShadowPlayerState& state,
    uint32_t curSec,
    PersistedRow outRows[BuffExtensionProtocol::MaxShadowSlots * 2]) {
    size_t count = 0;
    for (uint8_t c = 0; c < 2; ++c) {
        for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
            const NativeSFCont& slot = state.slots[c][s];
            if (!slot.m_bExist) continue;
            if (slot.m_byEffectCode != BuffExtensionProtocol::EffectCodeSkill &&
                slot.m_byEffectCode != BuffExtensionProtocol::EffectCodeForce) {
                continue;
            }
            if (slot.m_byLv < 1 || slot.m_byLv > 7) continue;
            const uint16_t leftSec = ComputeRemainingSec(slot, curSec);
            if (leftSec == 0) continue;

            PersistedRow& row = outRows[count++];
            row.contCode    = c;
            row.slotIndex   = s;
            row.effectCode  = slot.m_byEffectCode;
            row.effectIndex = slot.m_wEffectIndex;
            row.level       = slot.m_byLv;
            row.leftSec     = leftSec;
        }
    }
    return count;
}

inline bool IsPersistedRowValidForRestore(
    const PersistedRow& row,
    const PolicySnapshot& policy,
    const NativeSFCont nativeSlots[BuffExtensionProtocol::NativeSlotCount],
    const NativeSFCont shadowSlots[BuffExtensionProtocol::MaxShadowSlots]) {
    if (row.contCode > 1) return false;
    const uint8_t shadowCap = policy.ShadowCapacity(row.contCode);
    if (shadowCap == 0 || row.slotIndex >= shadowCap) return false;
    if (row.effectCode != BuffExtensionProtocol::EffectCodeSkill &&
        row.effectCode != BuffExtensionProtocol::EffectCodeForce) {
        return false;
    }
    if (row.level < 1 || row.level > 7 || row.leftSec == 0) return false;
    if (row.effectCode == BuffExtensionProtocol::EffectCodeSkill &&
        row.effectIndex == kMountSkillIdx) {
        return false;
    }
    if (shadowSlots[row.slotIndex].m_bExist) return false;

    for (uint8_t i = 0; i < BuffExtensionProtocol::NativeSlotCount; ++i) {
        if (nativeSlots[i].m_bExist &&
            nativeSlots[i].m_byEffectCode == row.effectCode &&
            nativeSlots[i].m_wEffectIndex == row.effectIndex) {
            return false;
        }
    }
    for (uint8_t i = 0; i < BuffExtensionProtocol::MaxShadowSlots; ++i) {
        if (shadowSlots[i].m_bExist &&
            shadowSlots[i].m_byEffectCode == row.effectCode &&
            shadowSlots[i].m_wEffectIndex == row.effectIndex) {
            return false;
        }
    }
    return true;
}

} // namespace Detail

// Lifecycle & wiring entry points (called from Extension.cpp, Core.cpp, Hooks.cpp, LuaManager.cpp)
void Install();
void Shutdown();
void OnMainLoopTick();
void OnPlayerNetClose(void* pPlayer);
int  Lua_ApplyBuffExtensionPolicy(lua_State* L);

// GM command handler (`%buffext status|info|clear|reload`), wired into unified GM dispatcher
bool HandleGmCommand(void* pPlayer, const char* cmdLine);

// Control-plane query helpers (TCP 10005 opcode 1700 -> 1701)
bool    IsEnabled();
uint8_t GetMaxHelpSlots();
uint8_t GetMaxDmgSlots();

// RightClickBuff integration API (slots 0..7 map to logical shadow slots 8..15)
bool GetShadowSlot(void* pPlayer, uint8_t contCode, int shadowIdx, ShadowSlotView& outView);
bool RemoveShadow(void* pPlayer, uint8_t contCode, int shadowIdx);

} // namespace BuffExtension
} // namespace Mods
