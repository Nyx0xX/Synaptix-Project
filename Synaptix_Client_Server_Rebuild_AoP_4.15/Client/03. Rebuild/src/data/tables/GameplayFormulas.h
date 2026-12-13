#pragma once

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/MapTable.h"
#include "data/StringTable.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// +1..+7 Talic / Upgrade Bitfield & Stat Scaling (RF_Online_415.bin 0x464E80..0x465810)
// Verified 1:1 against Item.edf T17 (Resource) rows 20..33 and IDA decompile.
// ============================================================================
inline constexpr std::uint8_t kMaxUpgradeSlots = 7;
inline constexpr std::uint8_t kEmptyTalicSlot = 0x0Fu;
inline constexpr std::uint8_t kTalicTypeCount = 14;
inline constexpr std::uint32_t kTalicResourceTable = 17;
inline constexpr std::uint32_t kTalicResourceRowBase = 20; // T17 rows 20..33 = talic types 0..13
inline constexpr std::uint8_t kElementalTalicFirstType = 7; // Sacred Fire (row 27)
inline constexpr std::uint8_t kElementalTalicLastType = 10; // Glory (row 30)

struct TalicDefinition
{
    bool valid = false;
    std::uint8_t talicType = 0;                          // 0..13
    std::uint32_t resourceRow = 0;                       // 20..33 in Item.edf T17
    std::uint32_t itemCode = 0;                          // @4 dwCode
    std::uint8_t statKind = 0;                           // @234 (1=Keen..14=Restoration)
    std::array<std::uint8_t, 10> slotLimits{};           // @224..233 (sub_4654F0)
    std::array<float, kMaxUpgradeSlots> levelValues{};   // @236..263 (+1..+7 float values, sub_465520)
};

struct DecodedUpgradeSlots
{
    std::uint8_t maxSlots = 0; // 0..7
    std::uint8_t filledSlots = 0;
    std::array<std::uint8_t, kMaxUpgradeSlots> talics{
        kEmptyTalicSlot, kEmptyTalicSlot, kEmptyTalicSlot, kEmptyTalicSlot,
        kEmptyTalicSlot, kEmptyTalicSlot, kEmptyTalicSlot};

    [[nodiscard]] std::uint8_t CountTalic(std::uint8_t talicType) const noexcept;
    [[nodiscard]] bool HasElementalTalic() const noexcept;
};

// Return codes match RF_Online_415 sub_4652F0 exactly.
enum class TalicCompatResult : std::uint8_t
{
    Invalid = 0,
    IncompatibleSlot = 1,
    DuplicateElemental = 2,
    Compatible = 3,
};

struct ItemUpgradeBonuses
{
    std::uint8_t maxSlots = 0;
    std::uint8_t filledSlots = 0;
    float attackBonusRatio = 0.0f;          // Kind 1 (Keen, sub_465520 @+72): 0.05..2.0 (mult = 1 + ratio)
    float destructionBonus = 0.0f;          // Kind 2 (Destruction): 0.1..1.0
    float darknessBonus = 0.0f;             // Kind 3 (Darkness): 2.0..50.0
    float chaosBonus = 0.0f;                // Kind 4 (Chaos, sub_465520 @+80): 10.0..50.0
    std::uint8_t rangeBonus = 0;            // Kind 5 (Hatred, sub_465520 @+84): 10..100
    float defenseMultiplier = 1.0f;         // Kind 6 (Favor, sub_465520 @+76): 1.05..3.0
    float wisdomBonus = 0.0f;               // Kind 7 (Wisdom): 10.0..50.0
    std::int8_t weaponElement = -1;         // Kind 8..11 on Weapon (sub_465520 @+85): 0=Fire..3=Wind, -1=none
    std::array<std::int16_t, 4> elemResistBonus{}; // Kind 8..11 on Armor/Shield/Cloak (sub_465520 @+86..93)
    float accuracyBonus = 0.0f;             // Kind 12 (Grace, sub_465520 @+100): 10.0..100.0
    float dodgeBonus = 0.0f;                // Kind 13 (Mercy, sub_465520 @+96): 10.0..100.0
};

struct EffectiveEquipmentStats
{
    bool valid = false;
    std::uint8_t maxSlots = 0;
    std::uint8_t upgradeLevel = 0;
    std::int32_t gaMin = 0;
    std::int32_t gaMax = 0;
    std::int32_t maMin = 0;
    std::int32_t maMax = 0;
    std::uint32_t defFc = 0;
    float range = 0.0f;
    std::int8_t element = -1;
    std::array<std::int16_t, 4> elemResist{};
    float accuracyBonus = 0.0f;
    float dodgeBonus = 0.0f;
    float chaosBonus = 0.0f;
    ItemUpgradeBonuses bonuses{};
};

[[nodiscard]] TalicDefinition ReadTalicDefinition(const ItemTables& items, std::uint8_t talicType) noexcept;
[[nodiscard]] DecodedUpgradeSlots DecodeUpgradeBitfield(std::uint32_t dwLv) noexcept;
[[nodiscard]] std::uint32_t EncodeUpgradeBitfield(const DecodedUpgradeSlots& slots) noexcept;
[[nodiscard]] TalicCompatResult CheckTalicCompatibility(const ItemTables& items, std::uint32_t targetTable,
                                                        std::uint32_t targetRow, const DecodedUpgradeSlots& current,
                                                        std::uint8_t talicType) noexcept;
[[nodiscard]] ItemUpgradeBonuses EvaluateItemUpgradeBonuses(const ItemTables& items, std::uint32_t targetTable,
                                                            std::uint32_t dwLv) noexcept;
[[nodiscard]] EffectiveEquipmentStats ComputeEffectiveEquipmentStats(const ItemTables& items, std::uint32_t table,
                                                                     std::uint32_t row, std::uint32_t dwLv) noexcept;

// ============================================================================
// ItemSetEffect.edf Active Set-Bonus Aggregation
// ============================================================================
struct AggregatedSetEffect
{
    std::uint32_t effectCode = 0;
    float totalValue = 0.0f;
    std::uint32_t sourceCount = 0;
};

[[nodiscard]] std::vector<AggregatedSetEffect> AggregateActiveSetBonuses(
    const ItemSetEffectTable& sets, std::span<const ItemSetMemberRef> equippedItems);

// ============================================================================
// Skill/Force PT/GM Mastery (1..7, GM = 7) Lookup (sub_466260, sub_4662C0, sub_466700, sub_466780)
// ============================================================================
inline constexpr std::uint8_t kMinSkillForceMastery = 1;
inline constexpr std::uint8_t kMaxSkillForceMastery = 7;

struct EvaluatedSkillForce
{
    std::uint8_t effectiveLevel = kMinSkillForceMastery; // Clamped 1..7 (7 = GM)
    std::uint8_t masteryTier = 0;                        // 0=Basic (1-3), 1=Expert (4-6), 2=Elite/GM (7)
    bool isGm = false;
    std::uint32_t durationMs = 0;
    std::uint8_t primaryEffectCode = 0xFF;
    float primaryEffectValue = 0.0f;
    std::array<float, kSkillForceEffectSlotCount> slotValues{};
};

[[nodiscard]] std::uint8_t ClampSkillForceMastery(std::uint8_t baseLevel, std::uint8_t bonusLevel = 0) noexcept;
[[nodiscard]] std::uint8_t SkillForceMasteryTier(std::uint8_t effectiveLevel) noexcept;
[[nodiscard]] EvaluatedSkillForce EvaluateSkillForceAtMastery(const SkillForceEntry& entry, std::uint8_t baseLevel,
                                                              std::uint8_t bonusLevel = 0) noexcept;

// ============================================================================
// Recipe, Combine, Ore Cutting & Upgrade Validation Helpers
// ============================================================================
struct InventoryItemStack
{
    std::uint32_t tableCode = 0;
    std::uint32_t itemCode = 0;
    std::uint32_t count = 0;
};

struct RecipeValidationResult
{
    bool valid = false;
    bool invalidRecipe = false;
    bool raceMismatch = false;
    bool insufficientFee = false;
    bool missingIngredient = false;
    std::uint32_t missingTable = 0xFFFFFFFFu;
    std::uint32_t missingItemCode = 0;
    std::uint32_t missingCount = 0;
    std::uint64_t requiredFee = 0;
};

struct OreCuttingValidationResult
{
    bool valid = false;
    bool invalidOre = false;
    bool notProcessable = false;
    bool invalidQuantity = false;
    bool insufficientFee = false;
    double processCost = 0.0;
};

struct UpgradeValidationResult
{
    bool valid = false;
    bool slotsFull = false;
    TalicCompatResult compatibility = TalicCompatResult::Invalid;
    std::uint32_t resultingDwLv = 0xFFFFFFFFu;
};

[[nodiscard]] RecipeValidationResult ValidateItemRecipe(const ItemRecipeEntry& recipe,
                                                        std::span<const InventoryItemStack> inventory,
                                                        std::uint8_t raceSex, std::uint64_t playerMoney) noexcept;
[[nodiscard]] RecipeValidationResult ValidateItemCombineRow(const ItemCombineTable& combine, std::uint32_t recipeIndex,
                                                            std::span<const InventoryItemStack> inventory,
                                                            std::uint8_t raceSex, std::uint64_t playerMoney) noexcept;
[[nodiscard]] OreCuttingValidationResult ValidateOreCutting(const ItemTables& items, std::uint32_t oreRow,
                                                            std::uint8_t quantity, std::uint64_t playerMoney,
                                                            const StorePriceContext& ctx = {}) noexcept;
[[nodiscard]] UpgradeValidationResult ValidateItemUpgrade(const ItemTables& items, std::uint32_t targetTable,
                                                          std::uint32_t targetRow, std::uint32_t currentDwLv,
                                                          std::uint8_t talicType) noexcept;

// ============================================================================
// Map / NDMap Area, Mine, Portal, Minimap/WorldMap Detail-Point & RLE Grid Helpers
// Verified against RF_Online_415 sub_75C490 / sub_74A8C0 and live Map.edf + NDMap.edf.
// ============================================================================
struct MapAreaMarker
{
    std::uint32_t areaIndex = 0; // @0
    std::uint32_t left = 0;      // @4
    std::uint32_t top = 0;       // @8
    std::uint32_t right = 0;     // @12
    std::uint32_t bottom = 0;    // @16
    std::string_view name;       // NDMap records84Names[i] (fallback @20 char[64])
};

struct MapMineRegion
{
    std::array<float, 3> bboxMin{}; // @8 float[3]
    std::array<float, 3> bboxMax{}; // @20 float[3]
};

struct MapDetailPoint
{
    std::uint32_t argbColor = 0; // values[0] | 0xFF000000 (sub_74A8C0)
    std::uint32_t x = 0;         // values[1]
    std::uint32_t y = 0;         // values[2]
    std::uint32_t subIndex = 0;  // values[3]
    std::string_view label;      // NDMap localized point label
};

[[nodiscard]] std::vector<MapAreaMarker> DecodeMapAreaMarkers(const MapEntry& map);
[[nodiscard]] std::vector<MapMineRegion> DecodeMapMineRegions(const MapEntry& map);
[[nodiscard]] std::optional<MapPortalInfo> FindMapPortalByCode(const MapTable& maps, std::size_t mapIndex,
                                                               std::string_view portalCode) noexcept;
[[nodiscard]] const MapArea* FindMapAreaByName(const MapTable& maps, std::size_t blockWhich,
                                               std::string_view areaName) noexcept;
[[nodiscard]] std::vector<MapDetailPoint> ListMapDetailPoints(const MapTable& maps, std::size_t blockWhich,
                                                              std::string_view areaName);
[[nodiscard]] std::vector<std::uint8_t> DecodeMapRegionGridRle(std::span<const std::uint8_t> blob,
                                                               std::size_t maxCells = 1048576);
} // namespace synaptix::data
