#pragma once
#include "protocol/ItemCollectionProtocol.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ItemCollection {

constexpr char     kCatalogMagic[4]    = {'S', 'Y', 'I', 'C'};
constexpr uint16_t kCatalogFormatVer   = 1;
constexpr uint16_t kMismatch0002500Idx = 2499;

// Entry flags
constexpr uint8_t kEntryFlagActive          = 0x01;
constexpr uint8_t kEntryFlagHasMismatch     = 0x02;
constexpr uint8_t kEntryFlagHasMissing      = 0x04;
constexpr uint8_t kEntryFlagMismatch0002500 = 0x08;

// Effect flags
constexpr uint8_t kEffFlagPercentDisplay = 0x01; // Display as percentage (e.g. +5.00%)
constexpr uint8_t kEffFlagPlusPctPoints  = 0x02; // Stored in percentage points (codes 28, 32, 51)
constexpr uint8_t kEffFlagPartialMau415  = 0x04; // Code 57: MAU frame repair discount in 4.15

// Slot flags
constexpr uint8_t kSlotFlagValidIn415 = 0x01;
constexpr uint8_t kSlotFlagMismatch   = 0x02;

// Talic type sentinel
constexpr uint8_t kTalicNone = 0xFF; // No upgrade requirement (-1)
constexpr uint8_t kTalicAny  = 0;    // Any talic ("00LL")

#pragma pack(push, 1)

struct CatalogHeaderDisk {
    char     magic[4];
    uint16_t version;
    uint16_t flags;
    uint32_t crc32;            // IEEE CRC32 of payload bytes [sizeof(CatalogHeaderDisk)..EOF]
    uint32_t entryCount;
    uint32_t activeCount;
    uint32_t stringPoolOffset;
    uint32_t stringPoolBytes;
    uint32_t reserved;
};
static_assert(sizeof(CatalogHeaderDisk) == 32, "CatalogHeaderDisk must be 32 bytes");

struct EffectDisk {
    uint16_t code;
    uint8_t  flags;
    uint8_t  reserved;
    float    valueNative; // Native server unit (fraction for Rate/Have %, points for Plus/Flat)
};
static_assert(sizeof(EffectDisk) == 8, "EffectDisk must be 8 bytes");

struct SlotDisk {
    uint8_t  tableCode;         // 0..36, 0xFF if unresolved
    uint8_t  talicType;         // 0xFF=none, 0=any, 1..13=talic (TT-1)
    uint16_t itemIndex;         // 0xFFFF if unresolved
    uint8_t  minUpgrade;        // 0..7
    uint8_t  tier;              // 0 if -1, else 1..6 (RF 4.55 star/tier badge)
    uint8_t  itemGrade;         // 0..11 (from AoP 4.15 server .dat)
    uint8_t  slotFlags;         // kSlotFlag*
    uint32_t itemNameStrOffset; // Offset into string pool
};
static_assert(sizeof(SlotDisk) == 12, "SlotDisk must be 12 bytes");

struct CatalogEntryDisk {
    uint16_t   collectionIdx;
    uint32_t   codeNumeric;
    uint8_t    category;
    uint8_t    applyRace;
    uint8_t    raceMask;
    uint8_t    entryFlags;
    int8_t     periodType;
    uint8_t    rewardType;
    uint32_t   periodSeconds;        // Guaranteed 0 when periodType == -1
    uint8_t    rewardItemTable;      // 0xFF if none
    uint16_t   rewardItemIndex;      // 0xFFFF if none
    uint8_t    slotCount;            // 0..6
    uint32_t   nameStrOffset;
    uint32_t   rewardNameStrOffset;
    uint8_t    effCount;             // 0..3
    uint8_t    reserved;
    EffectDisk effects[3];
    SlotDisk   slots[6];
};
static_assert(sizeof(CatalogEntryDisk) == 126, "CatalogEntryDisk must be 126 bytes");

#pragma pack(pop)

// Runtime unpacked view (zero raw string pointers; safe indices)
struct CatalogSlot {
    uint8_t     tableCode  = 0xFF;
    uint16_t    itemIndex  = 0xFFFF;
    uint8_t     talicType  = kTalicNone;
    uint8_t     minUpgrade = 0;
    uint8_t     tier       = 0;
    uint8_t     itemGrade  = 0;
    uint8_t     slotFlags  = 0;
    std::string itemName;

    bool IsValidIn415() const { return (slotFlags & kSlotFlagValidIn415) != 0 && tableCode != 0xFF && itemIndex != 0xFFFF; }
    bool HasUpgradeReq() const { return talicType != kTalicNone && minUpgrade > 0; }
};

struct CatalogEffect {
    uint16_t code        = 0;
    uint8_t  flags       = 0;
    float    valueNative = 0.0f;

    bool IsPercentDisplay() const { return (flags & kEffFlagPercentDisplay) != 0; }
    bool IsPlusPctPoints()  const { return (flags & kEffFlagPlusPctPoints) != 0; }
};

struct CatalogEntry {
    uint16_t collectionIdx   = 0;
    uint32_t codeNumeric     = 0;
    uint8_t  category        = 0;
    uint8_t  applyRace       = 0;
    uint8_t  raceMask        = ItemCollectionProtocol::RaceMaskAll;
    uint8_t  entryFlags      = 0;
    int8_t   periodType      = ItemCollectionProtocol::PeriodPermanent;
    uint8_t  rewardType      = ItemCollectionProtocol::RewardTypeEffect;
    uint32_t periodSeconds   = 0;
    uint8_t  rewardItemTable = 0xFF;
    uint16_t rewardItemIndex = 0xFFFF;
    uint8_t  slotCount       = 0;
    uint8_t  effCount        = 0;
    std::string name;
    std::string rewardItemName;
    std::array<CatalogEffect, 3> effects{};
    std::array<CatalogSlot, 6>   slots{};

    bool IsActive()          const { return (entryFlags & kEntryFlagActive) != 0; }
    bool HasMismatch()       const { return (entryFlags & kEntryFlagHasMismatch) != 0; }
    bool HasMissing()        const { return (entryFlags & kEntryFlagHasMissing) != 0; }
    bool IsMismatch0002500() const { return (entryFlags & kEntryFlagMismatch0002500) != 0; }
    bool IsTimed()           const { return periodType == ItemCollectionProtocol::PeriodDurationSec && periodSeconds > 0; }
    uint8_t FullSlotMask()   const { return slotCount >= 6 ? 0x3Fu : static_cast<uint8_t>((1u << slotCount) - 1u); }
};

// Pure helper metadata & validation functions
uint32_t ComputeCrc32(const uint8_t* data, size_t size);
const char* EffectShortName(uint16_t effCode);
bool IsKnownEffectCode(uint16_t effCode);
bool IsEffectPercentDisplay(uint16_t effCode);
bool IsEffectPlusPctPoints(uint16_t effCode);
std::string FormatEffectText(uint16_t effCode, float valueNative);

// Upgrade-level validation against native ZoneServer m_dwLv bit layout:
// bits [31:28] = max socket count; nibbles [0..6] = talic code (0xF = empty).
uint8_t ExtractUpgradeLevelFromDwLv(uint32_t dwLv);
uint8_t CountTalicInDwLv(uint32_t dwLv, uint8_t talicId);

struct UpgradeCheckPolicy {
    bool requireExactUpgrade = false;
    bool allowHigherUpgrade  = true;
};

ItemCollectionProtocol::RegisterResult ValidateSlotUpgrade(
    uint8_t talicType,
    uint8_t minUpgrade,
    uint32_t itemDwLv,
    const UpgradeCheckPolicy& policy);

// Pure catalog container (thread-safe for read-only concurrent access after Load)
class Catalog {
public:
    bool LoadFromMemory(const uint8_t* bytes, size_t size, std::string* outError = nullptr);
    bool LoadFromFile(const std::string& path, std::string* outError = nullptr);
    void Clear();

    bool IsLoaded() const { return !m_entries.empty(); }
    uint32_t Crc32() const { return m_crc32; }
    uint32_t ActiveCount() const { return m_activeCount; }
    const std::vector<CatalogEntry>& Entries() const { return m_entries; }
    const std::vector<uint8_t>& RawBytes() const { return m_rawBytes; }

    const CatalogEntry* FindByIndex(uint16_t collectionIdx) const;

    // Checks whether an entry is selectable/registerable under server Lua policy.
    bool IsEntryEnabled(const CatalogEntry& entry, bool allowInactiveRows, bool allowMismatch0002500) const;

private:
    uint32_t m_crc32       = 0;
    uint32_t m_activeCount = 0;
    std::vector<CatalogEntry> m_entries;
    std::unordered_map<uint16_t, size_t> m_indexToPos;
    std::vector<uint8_t> m_rawBytes;
};

} // namespace ItemCollection
