#pragma once
#include <cstddef>
#include <cstdint>

namespace ItemCollectionProtocol {

// ============================================================================
// Native Game-Socket Channel (ALL State Mutations & Live Sync — CTR-009)
// ============================================================================
// [85, 18] = 0x1255. Under <= 100 threshold so client sub_553FA0 routes it
// and server ClientLineAnalysis (0x16EE90) has zero native case 85 handler.
constexpr uint8_t  PacketType0 = 85;
constexpr uint8_t  PacketType1 = 18;
constexpr uint16_t MessageType =
    static_cast<uint16_t>((static_cast<uint16_t>(PacketType1) << 8) | PacketType0);

// TCP 10005 Read-Only Catalog Sync Opcodes (license-gated, zero mutations)
constexpr uint16_t TcpOpcodeCatalogRequest = 1300;
constexpr uint16_t TcpOpcodeCatalogReply   = 1301;
constexpr uint16_t CatalogWireVersion      = 1;
constexpr uint32_t MaxCatalogFrameBytes    = 1024u * 1024u; // 1 MiB ceiling

// Limits & Constants
constexpr uint8_t  MaxSlotsPerCollection   = 6;
constexpr uint8_t  MaxEffectsPerCollection = 3;
constexpr uint16_t MaxSyncEntriesPerChunk  = 96; // 10 + 96*12 = 1162 B (safe inside RF frame)
constexpr uint8_t  MaxStatSnapshotEntries  = 40; // 36 active codes + headroom

// Collection categories (matches RF 4.55 m_nCategory)
constexpr uint8_t CategoryNormal   = 0;
constexpr uint8_t CategorySpecial  = 1;
constexpr uint8_t CategoryEvent    = 2;
constexpr uint8_t CategorySentinel = 99;

// Period types (matches RF 4.55 m_nPeriodType)
constexpr int8_t PeriodPermanent   = -1;
constexpr int8_t PeriodDurationSec = 0;
constexpr int8_t PeriodFixedDate   = 1;
constexpr int8_t PeriodSentinel    = 99;

// Reward types (matches RF 4.55 m_nRewardType)
constexpr uint8_t RewardTypeEffect = 0;
constexpr uint8_t RewardTypeItem   = 1;

// Scope modes (configured via Mod_ItemCollection.lua)
constexpr uint8_t ScopeCharacter   = 0;
constexpr uint8_t ScopeAccountRace = 1;

// Race mask bits (bit 0 = Bellato, bit 1 = Cora, bit 2 = Accretia)
constexpr uint8_t RaceBitBellato  = 0x01;
constexpr uint8_t RaceBitCora     = 0x02;
constexpr uint8_t RaceBitAccretia = 0x04;
constexpr uint8_t RaceMaskAll     = 0x07;

enum class SubOpcode : uint8_t {
    C2S_SyncReq         = 1,
    C2S_RegisterItemReq = 2,
    S2C_FullSyncChunk   = 3,
    S2C_RegisterResult  = 4,
    S2C_StatsSnapshot   = 5,
    S2C_ExpiryNotify    = 6,
    S2C_ConfigPolicy    = 7,
};

enum class RegisterResult : uint8_t {
    Ok                  = 0,
    Disabled            = 1,
    InvalidCollection   = 2,
    InvalidSlot         = 3,
    AlreadyFilled       = 4,
    AlreadyCompleted    = 5,
    ItemNotFound        = 6,
    ItemMismatch        = 7,
    UpgradeTooLow       = 8,
    UpgradeNotExact     = 9,
    TalicMismatch       = 10,
    ItemLocked          = 11,
    BagFullForReward    = 12,
    BusyOrInvalidState  = 13,
    RaceMismatch        = 14,
    InternalError       = 15,
    NotLoadedYet        = 16,
};

enum class CatalogReplyStatus : uint8_t {
    Disabled    = 0,
    UpToDate    = 1,
    FullPayload = 2,
};

// Progress state flags in ProgressEntry::stateFlags
constexpr uint8_t ProgressFlagCompleted     = 0x01;
constexpr uint8_t ProgressFlagExpired       = 0x02;
constexpr uint8_t ProgressFlagRewardClaimed = 0x04;

// Sync chunk flags in FullSyncChunkHeader::flags
constexpr uint8_t SyncFlagResetState = 0x01;
constexpr uint8_t SyncFlagFinalChunk = 0x02;

#pragma pack(push, 1)

// C2S [85,18] SubOpcode::C2S_SyncReq (1 byte)
struct SyncRequest {
    uint8_t subOpcode;
};
static_assert(sizeof(SyncRequest) == 1, "SyncRequest must be 1 byte");

// C2S [85,18] SubOpcode::C2S_RegisterItemReq (8 bytes)
struct RegisterItemRequest {
    uint8_t  subOpcode;
    uint16_t collectionIdx;
    uint8_t  slotIdx;       // 0..5
    uint8_t  bagSlot;       // 0..99
    uint16_t itemSerial;    // Runtime m_wSerial
    uint8_t  flags;         // Reserved (0)
};
static_assert(sizeof(RegisterItemRequest) == 8, "RegisterItemRequest must be 8 bytes");

// S2C [85,18] SubOpcode::S2C_FullSyncChunk (10B header + N * 12B)
struct ProgressEntry {
    uint16_t collectionIdx;
    uint8_t  slotMask;        // Bits 0..5 = registered slots
    uint8_t  stateFlags;      // ProgressFlag*
    uint32_t completedAtUtc;  // Unix seconds (0 if incomplete)
    uint32_t expiresAtUtc;    // Unix seconds (0 if permanent / incomplete)
};
static_assert(sizeof(ProgressEntry) == 12, "ProgressEntry must be 12 bytes");

struct FullSyncChunkHeader {
    uint8_t  subOpcode;
    uint8_t  chunkIndex;
    uint8_t  totalChunks;
    uint8_t  flags;           // SyncFlag*
    uint16_t entryCount;
    uint32_t serverNowUtc;
};
static_assert(sizeof(FullSyncChunkHeader) == 10, "FullSyncChunkHeader must be 10 bytes");

// S2C [85,18] SubOpcode::S2C_RegisterResult (13 bytes)
struct RegisterResultPacket {
    uint8_t  subOpcode;
    uint8_t  result;          // RegisterResult
    uint16_t collectionIdx;
    uint8_t  slotIdx;
    uint8_t  newSlotMask;
    uint8_t  completed;       // 1 if collection just completed
    uint8_t  rewardGranted;   // 1 if reward item granted
    uint32_t expiresAtUtc;    // 0 if permanent or incomplete
    uint8_t  reserved;
};
static_assert(sizeof(RegisterResultPacket) == 13, "RegisterResultPacket must be 13 bytes");

// S2C [85,18] SubOpcode::S2C_StatsSnapshot (4B header + N * 6B)
struct StatTotalEntry {
    uint16_t effCode;
    float    valueNative;     // Server-authoritative applied total (native unit)
};
static_assert(sizeof(StatTotalEntry) == 6, "StatTotalEntry must be 6 bytes");

struct StatsSnapshotHeader {
    uint8_t  subOpcode;
    uint8_t  entryCount;
    uint16_t completedCount;
};
static_assert(sizeof(StatsSnapshotHeader) == 4, "StatsSnapshotHeader must be 4 bytes");

// S2C [85,18] SubOpcode::S2C_ExpiryNotify (7 bytes)
struct ExpiryNotifyPacket {
    uint8_t  subOpcode;
    uint16_t collectionIdx;
    uint32_t serverNowUtc;
};
static_assert(sizeof(ExpiryNotifyPacket) == 7, "ExpiryNotifyPacket must be 7 bytes");

// S2C [85,18] SubOpcode::S2C_ConfigPolicy (10 bytes)
struct ConfigPolicyPacket {
    uint8_t  subOpcode;
    uint8_t  enabled;
    uint8_t  requireExactUpgrade;
    uint8_t  allowHigherUpgrade;
    uint8_t  allowInactiveRows;
    uint8_t  allowMismatch0002500;
    uint8_t  enableNpcButton;
    uint8_t  scopeMode;
    uint16_t reserved;
};
static_assert(sizeof(ConfigPolicyPacket) == 10, "ConfigPolicyPacket must be 10 bytes");

// TCP 10005 Read-Only Catalog Sync Packets
struct TcpCatalogRequest {
    uint16_t version;
    uint16_t flags;
    uint32_t clientCrc32;
};
static_assert(sizeof(TcpCatalogRequest) == 8, "TcpCatalogRequest must be 8 bytes");

struct TcpCatalogReplyHeader {
    uint16_t version;
    uint8_t  status;          // CatalogReplyStatus
    uint8_t  reserved;
    uint32_t crc32;
    uint32_t payloadBytes;
};
static_assert(sizeof(TcpCatalogReplyHeader) == 12, "TcpCatalogReplyHeader must be 12 bytes");

#pragma pack(pop)

inline const char* ResultMessage(RegisterResult r) {
    switch (r) {
        case RegisterResult::Ok:                 return "Item registered into collection.";
        case RegisterResult::Disabled:           return "Item Collection is currently disabled.";
        case RegisterResult::InvalidCollection:  return "Invalid or disabled collection entry.";
        case RegisterResult::InvalidSlot:        return "Invalid collection slot.";
        case RegisterResult::AlreadyFilled:      return "This slot is already registered.";
        case RegisterResult::AlreadyCompleted:   return "This collection is already completed.";
        case RegisterResult::ItemNotFound:       return "Selected item was not found in your bag.";
        case RegisterResult::ItemMismatch:       return "Item does not match this collection slot.";
        case RegisterResult::UpgradeTooLow:      return "Item upgrade level is too low for this slot.";
        case RegisterResult::UpgradeNotExact:    return "Item upgrade level must match the exact requirement.";
        case RegisterResult::TalicMismatch:      return "Item does not contain the required talics.";
        case RegisterResult::ItemLocked:         return "Item is locked/sealed and cannot be registered.";
        case RegisterResult::BagFullForReward:   return "Free at least 1 inventory slot to claim the completion reward.";
        case RegisterResult::BusyOrInvalidState: return "Cannot register items while dead, trading, or busy.";
        case RegisterResult::RaceMismatch:       return "Your race cannot register this collection.";
        case RegisterResult::NotLoadedYet:       return "Collection data is still synchronizing. Try again shortly.";
        default:                                 return "Collection registration failed.";
    }
}

} // namespace ItemCollectionProtocol
