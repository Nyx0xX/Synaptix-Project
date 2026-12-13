#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"
#include "data/RecordArray.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace synaptix::data
{
inline constexpr std::uint32_t kItemTableCount = 46;
inline constexpr std::uint32_t kItemDefinitionTableCount = 44; // Tables 0..43 share ITEM_DATA base header; 44..45 are recipes.
inline constexpr std::size_t kItemBaseHeaderMinBytes = 136;      // Through dwDescID (@132..135)
inline constexpr std::size_t kItemModelCodeOffset = 72;          // m_dwModel (RF_Online_415 sub_4154E0)
inline constexpr std::size_t kItemIconIndexOffset = 76;          // m_dwIconID / m_nIconIDX (RF_Online_415 sub_468910)
inline constexpr std::uint16_t kItemFirstCode = 0xF100;
inline constexpr std::uint16_t kItemMetadataCode = 0xF12F;
inline constexpr std::size_t kItemSectionHeaderSize = 10;
inline constexpr std::size_t kItemMetadataBytes = kItemTableCount * 2 * sizeof(std::uint32_t);

// Verified 1:1 ITEM_DATA base + category-specific fields (RF_Online_415.bin + live Item.edf).
struct ItemBaseInfo
{
    bool valid = false;
    std::uint32_t index = 0;               // @0 dwIndex
    std::uint32_t code = 0;                // @4 dwCode (sub_4628E0)
    std::uint32_t modelCode = 0;           // @72 m_dwModel (sub_4154E0)
    std::uint32_t iconIndex = 0;           // @76 m_dwIconID (sub_468910)
    std::uint8_t civilMask = 0;            // Bitmask packed from @80..84 m_szCivil[5] (BM,BF,CM,CF,Acc)
    std::array<std::uint8_t, 5> civilFlags{}; // Raw @80..84 m_szCivil[5]
    std::uint8_t tableCode = 0;            // @88 byTableCode (sub_40FE40)
    std::uint8_t money = 0;                // @89 byMoney (currency type: 0=Dalant/Disena/CP, 1=Gold, ...)
    std::uint32_t stdPrice = 0;            // @92 m_nStdPrice
    std::uint32_t pvpPrice = 0;            // @96 PvPPrice
    std::uint32_t goldPoint = 0;           // @100 GoldPoint
    std::uint32_t procPoint = 0;           // @104 ProcPoint
    std::uint32_t killPoint = 0;           // @108 KillPoint
    std::uint32_t storePrice = 0;          // @112 StorePrice
    std::uint32_t descId = 0xFFFFFFFFu;    // @132 dwDescID (0xFFFFFFFF = none)
    std::uint32_t itemGrade = 0;           // @152 Armor/Shield/Cloak/Weapon itemGrade (sub_462B50)
    std::uint32_t upgradeSlots = 0;        // @160 Armor/Shield/Cloak/Weapon upgradeSlots
    std::uint32_t durUnit = 0;             // Durability/ammo across all tables (sub_462C00)
    std::uint8_t levelLimit = 0;           // Level limit across all tables (sub_462D30)
    std::uint32_t delayMs = 0;             // @156 Potion delayMs
    std::int32_t attackDelayMs = 0;        // Attack delay (sub_463B40: Armor/Weapon @180, Tower @212, Siege @232, UnitArms/Shoulder @224)
    std::uint32_t defFc = 0;               // @216 Armor/Shield/Cloak m_nDefFc; @204 GuardTower
    std::int32_t weaponType = -1;          // @216 Weapon weaponType (sub_463C00: 0=Knife, 2=Axe, 9=Staff, ...)
    std::int32_t subType = 0;              // @220 Weapon subType
    std::uint32_t classLim = 0;            // @224 Weapon classLim
    float range = 0.0f;                    // Range (sub_463A20: Weapon @228, Siege @224, UnitArms/Shoulder @220, Tower/Trap @168)
    std::int32_t gaMin = 0;                // @232 Weapon/UnitArms m_nGAattackMin; @192 GuardTower
    std::int32_t gaMax = 0;                // @236 Weapon/UnitArms m_nGAattackMax; @196 GuardTower
    std::int32_t maMin = 0;                // @240 Weapon m_nMAattackMin
    std::int32_t maMax = 0;                // @244 Weapon m_nMAattackMax
    std::int8_t element = -1;              // @248 Weapon element (sub_464F20: -1 = none)
    std::array<std::int16_t, 4> elemResist{}; // Fire/Water/Terra/Wind resist (sub_464E80: Armor/Shield/Cloak @220, Ring/Amulet @216)
    std::uint32_t maxHp = 0;               // @168 UnitKey, @160 GuardTower
    std::uint32_t timeLimitSec = 0;        // @156 BattleDungeon time limit
};

// Specialized 1:1 Item.edf category structs (verified against RF_Online_415.bin 0x462000..0x465800 + live Item.edf).
struct OreItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t stdPrice = 0;
    std::uint8_t oreGrade = 0;     // @152
    std::uint8_t oreColor = 0;     // @153
    std::uint32_t processPrice = 0; // @156
    std::uint8_t oreType = 0;      // @160
};

struct UnitKeyItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t frameIndex = 0;  // @152
    float scaleX = 1.0f;           // @156
    float scaleZ = 1.0f;           // @160
    std::uint32_t height = 0;      // @164
    std::uint32_t maxHp = 0;       // @168 (sub_462C00)
    std::uint32_t unitClass = 0;   // @172
    std::array<std::uint32_t, 7> defaultParts{}; // @176..203 (Head, Upper, Lower, Arms, Shoulder, Back, Bullet)
};

struct BattleDungeonItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t dungeonType = 0;     // @152
    std::uint32_t timeLimitSec = 0;    // @156
    std::uint32_t gateMode = 0;        // @160
    std::uint32_t killTargetCount = 0; // @168
    std::uint32_t expReward = 0;       // @176
};

struct GuardTowerItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t towerClass = 0;    // @152
    std::uint32_t maxHp = 0;         // @160
    std::uint8_t levelLimit = 0;     // @164 (sub_462D30)
    float range = 0.0f;              // @168
    std::uint32_t gaMin = 0;         // @192
    std::uint32_t gaMax = 0;         // @196
    std::uint32_t defFc = 0;         // @204
    std::uint32_t attackDelayMs = 0; // @212
};

struct SiegeKitItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t durUnit = 0;       // @168 (sub_462C00)
    std::uint8_t levelLimit = 0;     // @172 (sub_462D30)
    float minRange = 0.0f;           // @220 (sub_463B00)
    float maxRange = 0.0f;           // @224 (sub_463A20)
    std::int32_t attackDelayMs = 0;  // @232 (sub_463B40; negative = faster attack in siege mode)
};

struct UnitPartItemInfo
{
    bool valid = false;
    std::uint32_t table = 0;         // 37..43 (UnitHead..UnitBullet)
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t stdPrice = 0;
    std::uint8_t partSlot = 0xFF;    // @152 (sub_463EC0: 0=Head..6=Bullet)
    std::uint32_t defFc = 0;         // @164 (UnitHead/Upper/Lower/Back)
    std::array<std::int16_t, 4> elemResist{}; // @168..175 (UnitUpper/Lower Fire/Water/Terra/Wind)
    std::uint8_t reqLevel = 0;       // @200
    std::uint32_t durability = 0;    // @220 for UnitBack(42)/UnitBullet(43) (sub_462C00)
    float range = 0.0f;              // @220 for UnitArms(40)/UnitShoulder(41) (sub_463A20)
    std::int32_t attackDelayMs = 0;  // @224 for UnitArms(40)/UnitShoulder(41) (sub_463B40)
    std::uint32_t gaMin = 0;         // @232 for UnitArms(40)/UnitShoulder(41)
    std::uint32_t gaMax = 0;         // @236 for UnitArms(40)/UnitShoulder(41)
};

// Item.edf T17 Resource / Talic / Upgrade material (sub_463530, sub_4635B0, sub_4635F0).
struct ResourceUpgradeEffect
{
    std::uint8_t effectCode = 0xFF;
    float valueA = 0.0f;
    float valueB = 0.0f;
};

struct ResourceItemInfo
{
    bool valid = false;
    std::uint32_t index = 0;
    std::uint32_t code = 0;
    std::uint32_t modelCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t stdPrice = 0;
    bool isTalic = false;                            // sub_463530: (code >> 8) == 0xD3000B
    std::uint8_t upgradeEffectCount = 0;             // @152 (sub_4635B0)
    std::array<ResourceUpgradeEffect, 10> effects{}; // @156..275 (10 x 12B, sub_4635F0)
};

// 1:1 Store Buy/Sell/Repair/OreCutting price formulas (RF_Online_415 sub_463F20..sub_464730).
struct StorePriceContext
{
    float taxRate = 0.0f;              // Race tax rate (e.g. 0.05f = 5%) -> sub_4642E0 / sub_464120
    float buyExchangeRate = 1.0f;      // sub_41E3F0 / 10000.0
    float sellRateBonus = 0.0f;        // sub_4641B0: (1.0 + sellRateBonus) * 10000
    float oreSellRate = 1.0f;          // sub_464170 / 10000.0
    std::uint32_t storeRate = 1;       // sub_4B82E0 store price multiplier
    std::uint32_t mineTaxPermille = 0; // sub_464420 (ore processing tax / 1000.0)
    std::uint8_t buyerRaceSex = 0;     // 0..4 (BM, BF, CM, CF, Acc)
    bool isGoldCurrency = false;       // true => skip Dalant/Disena/CP exchange rate
};

[[nodiscard]] std::uint64_t ComputeStoreBuyPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                                 const StorePriceContext& ctx = {}) noexcept;
[[nodiscard]] std::uint64_t ComputeStoreSellPrice(const ItemBaseInfo& item, std::uint32_t table, std::uint8_t quantity,
                                                  float durabilityRatio = 1.0f,
                                                  const StorePriceContext& ctx = {}) noexcept;
[[nodiscard]] std::uint64_t ComputeStoreRepairOrUnitPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                                          const StorePriceContext& ctx = {}) noexcept;
[[nodiscard]] double ComputeOreProcessPrice(const OreItemInfo& ore, std::uint8_t quantity,
                                            const StorePriceContext& ctx = {}) noexcept;
[[nodiscard]] bool IsProcessableOre(const OreItemInfo& ore) noexcept;
[[nodiscard]] std::uint64_t ComputeSpecialCurrencyPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                                        const StorePriceContext& ctx = {}) noexcept;

inline constexpr std::array<std::string_view, kItemTableCount> kItemTableNames = {
    "Face",      "Upper",        "Lower",      "Gauntlet",     "Shoe",         "Helmet",         "Weapon",
    "Shield",    "Cloak",        "Ring",       "Amulet",       "Bullet",       "MakeTool",       "Potion",
    "Bag",       "Battery",      "Ore",        "Resource",     "Force",        "UnitKey",        "Booty",
    "Map",       "Town",         "BattleDungeon", "Animus",    "GuardTower",   "Trap",           "SiegeKit",
    "Ticket",    "Event",        "Recovery",   "Box",          "Firecracker",  "UnmannedMiner",  "Radar",
    "NPCLink",   "Coupon",       "UnitHead",   "UnitUpper",    "UnitLower",    "UnitArms",       "UnitShoulder",
    "UnitBack",  "UnitBullet",   "ItemMakeData", "ItemCombineData"};

// Item.edf. Normally coded sections {u16 code, u32 length, u32 offset}; when the payload does not start with a
// known code, the native client's fallback of 46 sequential record arrays is accepted. The tables are views into
// the payload passed to Parse: the payload must outlive this object (LoadItemTables owns both).
class ItemTables
{
public:
    [[nodiscard]] static core::Result<ItemTables> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::uint32_t TableCount() const noexcept { return kItemTableCount; }
    [[nodiscard]] bool HasTable(std::uint32_t index) const noexcept { return index < kItemTableCount && present_[index]; }
    [[nodiscard]] RecordArrayView Table(std::uint32_t index) const noexcept
    {
        return HasTable(index) ? tables_[index] : RecordArrayView{};
    }
    [[nodiscard]] std::span<const std::uint8_t> Row(std::uint32_t table, std::uint32_t row) const noexcept
    {
        return Table(table).Row(row);
    }
    [[nodiscard]] std::uint32_t IconIndex(std::uint32_t table, std::uint32_t row) const noexcept;
    [[nodiscard]] std::uint32_t ModelCode(std::uint32_t table, std::uint32_t row) const noexcept;
    [[nodiscard]] ItemBaseInfo ReadItemInfo(std::uint32_t table, std::uint32_t row) const noexcept;
    [[nodiscard]] OreItemInfo ReadOreInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] ResourceItemInfo ReadResourceInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] UnitKeyItemInfo ReadUnitKeyInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] BattleDungeonItemInfo ReadBattleDungeonInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] GuardTowerItemInfo ReadGuardTowerInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] SiegeKitItemInfo ReadSiegeKitInfo(std::uint32_t row) const noexcept;
    [[nodiscard]] UnitPartItemInfo ReadUnitPartInfo(std::uint32_t table, std::uint32_t row) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> FindRowByCode(std::uint32_t table, std::uint32_t code) const noexcept;
    [[nodiscard]] bool UsedSequentialFallback() const noexcept { return sequentialFallback_; }
    [[nodiscard]] bool HasMetadata() const noexcept { return hasMetadata_; }
    [[nodiscard]] std::uint32_t MetadataStart(std::uint32_t table) const noexcept
    {
        return table < kItemTableCount ? metadataStart_[table] : 0;
    }
    [[nodiscard]] std::uint32_t MetadataCount(std::uint32_t table) const noexcept
    {
        return table < kItemTableCount ? metadataCount_[table] : 0;
    }
    [[nodiscard]] std::size_t UnknownSectionCount() const noexcept { return unknownSections_; }
    [[nodiscard]] std::size_t ConsumedBytes() const noexcept { return consumedBytes_; }

private:
    std::array<RecordArrayView, kItemTableCount> tables_{};
    std::array<bool, kItemTableCount> present_{};
    std::array<std::uint32_t, kItemTableCount> metadataStart_{};
    std::array<std::uint32_t, kItemTableCount> metadataCount_{};
    bool sequentialFallback_ = false;
    bool hasMetadata_ = false;
    std::size_t unknownSections_ = 0;
    std::size_t consumedBytes_ = 0;
};

struct LoadedItemTables
{
    EdfDecoded edf;
    ItemTables tables;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemTables>> LoadItemTables(const std::filesystem::path& path);
} // namespace synaptix::data
