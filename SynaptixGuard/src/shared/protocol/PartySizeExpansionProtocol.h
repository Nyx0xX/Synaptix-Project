#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace PartySizeExpansionProtocol {

// Canonical mod identifier (mirrors ModNames::PartySizeExpansion once wired in Wave 2).
inline constexpr const char* ModName = "PartySizeExpansion";

// Capacity bounds.
inline constexpr uint8_t NativeMaxMembers      = 8;
inline constexpr uint8_t ExpandedMaxMembers    = 12;
inline constexpr uint8_t NativeMaxOtherSlots   = NativeMaxMembers - 1;    // 7
inline constexpr uint8_t ExpandedMaxOtherSlots = ExpandedMaxMembers - 1;  // 11
inline constexpr uint8_t ExpDivisorTableSize   = 8;
inline constexpr uint8_t NativeExpNotifyCap    = 8;
inline constexpr uint8_t ClientProtocolVersion = 1;

// Native RF game-socket sidecar packet: [85, 20] = 0x1455
// Under <= 100 threshold so native client sub_897B40 routes it through sub_553FA0.
// Verified collision-free in ZoneServer ClientLineAnalysis (0x16EE90) and client sub_554000.
inline constexpr uint8_t  PacketType0 = 85;
inline constexpr uint8_t  PacketType1 = 20;
inline constexpr uint16_t MessageType =
    static_cast<uint16_t>((static_cast<uint16_t>(PacketType1) << 8) | PacketType0);

// TCP 10005 read-only control-plane config opcodes (Contract Freeze v1 #173).
inline constexpr uint16_t ControlOpcodeConfigRequest = 1600;
inline constexpr uint16_t ControlOpcodeConfigReply   = 1601;

// Native RF Type-16 party wire constants.
inline constexpr uint8_t NativePartyMainType     = 16;
inline constexpr uint8_t NativeJoinerResultSub   = 7;
inline constexpr size_t  JoinerListEntrySize     = 23;
inline constexpr size_t  JoinerResultHeaderSize  = 2;
inline constexpr size_t  JoinerResultMax12Bytes  =
    JoinerResultHeaderSize + ExpandedMaxOtherSlots * JoinerListEntrySize; // 255 bytes

enum class SubOpcode : uint8_t {
    C2S_ClientCapHello = 1,
    S2C_ConfigSync     = 2,
};

enum ConfigFlags : uint8_t {
    FlagNone             = 0,
    FlagModEnabled       = 1 << 0,
    FlagAllowGuild8Plus  = 1 << 1,
};

#pragma pack(push, 1)

// C2S [85, 20] subOpcode = 1: client advertises 12-member UI/slot capability on world enter.
struct ClientCapHello {
    uint8_t subOpcode;            // SubOpcode::C2S_ClientCapHello (1)
    uint8_t protocolVersion;      // ClientProtocolVersion (1)
    uint8_t maxSupportedMembers;  // 8..12 (12 for patched client)
    uint8_t flags;                // Reserved (0)
};
static_assert(sizeof(ClientCapHello) == 4, "ClientCapHello must be 4 bytes");

// S2C [85, 20] subOpcode = 2: server pushes active party capacity policy on game channel.
struct ConfigSync {
    uint8_t subOpcode;            // SubOpcode::S2C_ConfigSync (2)
    uint8_t maxPartyMembers;      // 8..12
    uint8_t requireClientCap;     // 1 = cap unpatched clients at 8, 0 = allow regardless
    uint8_t flags;                // ConfigFlags bitmask
};
static_assert(sizeof(ConfigSync) == 4, "ConfigSync must be 4 bytes");

// TCP 10005 opcode 1601 read-only config reply payload.
struct ControlConfigReply {
    uint8_t enabled;              // 0 or 1
    uint8_t maxPartyMembers;      // 8..12
    uint8_t requireClientCap;     // 0 or 1
    uint8_t flags;                // ConfigFlags bitmask
};
static_assert(sizeof(ControlConfigReply) == 4, "ControlConfigReply must be 4 bytes");

// Native [16, 7] _party_join_joiner_result_zocl::_list (exact 23-byte 4.15 stride).
struct PartyJoinerListEntry {
    uint16_t wIndex;
    uint32_t dwSerial;
    char     wszAvatorName[17];
};
static_assert(sizeof(PartyJoinerListEntry) == 23, "PartyJoinerListEntry must be 23 bytes");

// Expanded [16, 7] wire payload supporting up to 11 other members (12 total).
struct PartyJoinerResult12 {
    uint8_t              byLootShareMode;
    uint8_t              byListNum;
    PartyJoinerListEntry List[ExpandedMaxOtherSlots];
};
static_assert(sizeof(PartyJoinerResult12) == 255, "PartyJoinerResult12 must be 255 bytes");

#pragma pack(pop)

// ============================================================================
// Pure Domain Helpers (shared by Server, Client, and Unit Tests)
// ============================================================================

inline constexpr uint8_t ClampPartyCapacity(uint8_t requested) noexcept {
    if (requested < NativeMaxMembers) return NativeMaxMembers;
    if (requested > ExpandedMaxMembers) return ExpandedMaxMembers;
    return requested;
}

inline constexpr uint8_t MaxOtherSlotsFor(uint8_t partyCap) noexcept {
    const uint8_t clamped = ClampPartyCapacity(partyCap);
    return static_cast<uint8_t>(clamped - 1);
}

// Clamps party count (1..12) to a safe index into CPlayer::s_fExpDivUnderParty_Kill[8] (0..7).
// Locked Design Decision #2: parties of 8, 9, 10, 11, 12 share the native 8-member divisor (index 7).
inline constexpr uint8_t ClampExpDivisorIndex(uint8_t partyCount) noexcept {
    if (partyCount <= 1) return 0;
    if (partyCount >= ExpDivisorTableSize) return ExpDivisorTableSize - 1;
    return static_cast<uint8_t>(partyCount - 1);
}

// Computes effective capacity for a join operation considering client capability gating.
inline constexpr uint8_t EffectivePartyCap(uint8_t configuredMax,
                                           bool requireClientCap,
                                           bool joinerCapable,
                                           uint8_t joinerMaxSupported,
                                           bool allExistingCapable) noexcept {
    const uint8_t cap = ClampPartyCapacity(configuredMax);
    if (!requireClientCap) return cap;
    if (!joinerCapable || !allExistingCapable) return NativeMaxMembers;
    const uint8_t clientCap = ClampPartyCapacity(joinerMaxSupported);
    return (clientCap < cap) ? clientCap : cap;
}

// Exact wire byte size for [16, 7] given byListNum (0..11). Returns 0 on invalid count.
inline constexpr uint16_t ComputeJoinerResultPayloadSize(uint8_t byListNum) noexcept {
    if (byListNum > ExpandedMaxOtherSlots) return 0;
    return static_cast<uint16_t>(JoinerResultHeaderSize +
                                 static_cast<size_t>(byListNum) * JoinerListEntrySize);
}

// Validates a C2S ClientCapHello body buffer.
inline bool ParseClientCapHello(const uint8_t* data, uint32_t len, ClientCapHello& out) noexcept {
    if (!data || len != sizeof(ClientCapHello)) return false;
    std::memcpy(&out, data, sizeof(ClientCapHello));
    if (out.subOpcode != static_cast<uint8_t>(SubOpcode::C2S_ClientCapHello)) return false;
    if (out.protocolVersion == 0) return false;
    return true;
}

// Validates an S2C ConfigSync body buffer.
inline bool ParseConfigSync(const uint8_t* data, uint32_t len, ConfigSync& out) noexcept {
    if (!data || len != sizeof(ConfigSync)) return false;
    std::memcpy(&out, data, sizeof(ConfigSync));
    if (out.subOpcode != static_cast<uint8_t>(SubOpcode::S2C_ConfigSync)) return false;
    out.maxPartyMembers = ClampPartyCapacity(out.maxPartyMembers);
    return true;
}

// Validates a TCP 10005 ControlConfigReply body buffer.
inline bool ParseControlConfigReply(const uint8_t* data, uint32_t len, ControlConfigReply& out) noexcept {
    if (!data || len != sizeof(ControlConfigReply)) return false;
    std::memcpy(&out, data, sizeof(ControlConfigReply));
    out.maxPartyMembers = ClampPartyCapacity(out.maxPartyMembers);
    return true;
}

// Contiguous, null-terminated pointer slot container (slots[0..MaxCap-1] + sentinel nullptr).
// Used directly by ZoneServer's CPartyPlayer sidecar and verified by PartySizeExpansionTests.h.
template <typename TPtr, size_t MaxCap = ExpandedMaxMembers>
struct ContiguousPartySlots {
    TPtr slots[MaxCap + 1] = {};

    void Clear() noexcept {
        for (size_t i = 0; i <= MaxCap; ++i) {
            slots[i] = nullptr;
        }
    }

    uint8_t Count(uint8_t limit = static_cast<uint8_t>(MaxCap)) const noexcept {
        const size_t cap = (limit <= MaxCap) ? static_cast<size_t>(limit) : MaxCap;
        uint8_t n = 0;
        for (size_t i = 0; i < cap; ++i) {
            if (!slots[i]) break;
            ++n;
        }
        return n;
    }

    int FindIndex(TPtr member, uint8_t limit = static_cast<uint8_t>(MaxCap)) const noexcept {
        if (!member) return -1;
        const size_t cap = (limit <= MaxCap) ? static_cast<size_t>(limit) : MaxCap;
        for (size_t i = 0; i < cap; ++i) {
            if (!slots[i]) break;
            if (slots[i] == member) return static_cast<int>(i);
        }
        return -1;
    }

    bool Contains(TPtr member, uint8_t limit = static_cast<uint8_t>(MaxCap)) const noexcept {
        return FindIndex(member, limit) >= 0;
    }

    // Inserts member at the first empty slot < effectiveCap; rejects duplicates or full party.
    bool Insert(TPtr member, uint8_t effectiveCap) noexcept {
        if (!member) return false;
        const size_t cap = (effectiveCap <= MaxCap) ? static_cast<size_t>(effectiveCap) : MaxCap;
        for (size_t i = 0; i < cap; ++i) {
            if (slots[i] == member) return false;
            if (!slots[i]) {
                slots[i] = member;
                slots[i + 1] = nullptr;
                return true;
            }
        }
        return false;
    }

    // Removes member and compacts remaining entries left while preserving relative order.
    // Returns true if removed.
    bool Remove(TPtr member, uint8_t limit = static_cast<uint8_t>(MaxCap)) noexcept {
        const int idx = FindIndex(member, limit);
        if (idx < 0) return false;
        const size_t cap = (limit <= MaxCap) ? static_cast<size_t>(limit) : MaxCap;
        for (size_t i = static_cast<size_t>(idx); i + 1 < cap; ++i) {
            slots[i] = slots[i + 1];
            if (!slots[i]) break;
        }
        slots[cap - 1] = nullptr;
        slots[MaxCap] = nullptr;
        return true;
    }

    // Computes next Turn-loot author after currentAuthor (wrapping back to slots[0]).
    // Mirrors native CPartyPlayer::SetNextLootAuthor semantics across up to limit slots.
    TPtr ComputeNextLootAuthor(TPtr currentAuthor, uint8_t limit = static_cast<uint8_t>(MaxCap)) const noexcept {
        const uint8_t count = Count(limit);
        if (count == 0) return nullptr;
        const int idx = FindIndex(currentAuthor, limit);
        if (idx < 0) return slots[0];
        const size_t next = (static_cast<size_t>(idx) + 1) % static_cast<size_t>(count);
        return slots[next];
    }

    // Promotes newBoss to slot 0, moving former slot 0 to newBoss's old index (or shifting).
    // Preserves contiguous non-null invariant. Returns false if newBoss is not a member.
    bool PromoteToSlotZero(TPtr newBoss, uint8_t limit = static_cast<uint8_t>(MaxCap)) noexcept {
        const int idx = FindIndex(newBoss, limit);
        if (idx < 0) return false;
        if (idx == 0) return true;
        const TPtr oldBoss = slots[0];
        slots[0] = newBoss;
        slots[idx] = oldBoss;
        return true;
    }
};

// Bounded spill storage for CPartyModeKillMonsterExpNotify entries 8..11 (main-thread only).
template <typename TPlayerPtr, size_t SpillCap = (ExpandedMaxMembers - NativeExpNotifyCap)>
struct ExpNotifySpillState {
    struct Entry {
        TPlayerPtr player;
        float      exp;
    };

    const void* owner = nullptr;
    uint8_t     count = 0;
    Entry       entries[SpillCap] = {};

    void Reset(const void* newOwner = nullptr) noexcept {
        owner = newOwner;
        count = 0;
    }

    bool TryPush(const void* notifyObj, TPlayerPtr player, float exp) noexcept {
        if (!notifyObj || !player) return false;
        if (owner != notifyObj) {
            owner = notifyObj;
            count = 0;
        }
        if (count >= SpillCap) return false;
        entries[count++] = {player, exp};
        return true;
    }

    bool Matches(const void* notifyObj) const noexcept {
        return notifyObj && owner == notifyObj && count > 0;
    }
};

} // namespace PartySizeExpansionProtocol
