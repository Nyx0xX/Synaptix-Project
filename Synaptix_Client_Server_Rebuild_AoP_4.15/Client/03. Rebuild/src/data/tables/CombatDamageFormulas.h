#pragma once

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/GameplayFormulas.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace synaptix::data
{
// ============================================================================
// 1. Elemental Advantage Triangle & Resistance Mitigation
// Verified 1:1 element indices against Item.edf T17 rows 27..30 (sub_464F20 / sub_465520):
//   0 = Fire, 1 = Water, 2 = Terra (Earth), 3 = Wind, -1 = None/Neutral
//   Cycle: Fire > Wind > Terra > Water > Fire
// ============================================================================
enum class CombatElement : std::int8_t
{
    None = -1,
    Fire = 0,
    Water = 1,
    Terra = 2,
    Wind = 3,
};

[[nodiscard]] CombatElement ToCombatElement(std::int8_t rawElement) noexcept;
[[nodiscard]] float ComputeElementalAdvantageMultiplier(CombatElement attackerElement,
                                                        CombatElement defenderElement) noexcept;
[[nodiscard]] float ComputeElementalResistMultiplier(std::int16_t defenderResist) noexcept;

// ============================================================================
// 2. Armor Total Defense, Weakest Slot & Weapon Tooltip DPS Preview
// Verified 1:1 against RF_Online_415 sub_446A00 (flt_A9B39C[1..5]) & sub_447030.
// ============================================================================
// Native armor slot weights flt_A9B39C[1..5] (Upper, Lower, Gauntlet, Shoe, Helmet; sum == 1.0f).
inline constexpr std::array<float, 6> kArmorDefenseSlotWeights = {
    0.0f,  // 0: unused
    0.23f, // 1: Upper
    0.22f, // 2: Lower
    0.18f, // 3: Gauntlet
    0.17f, // 4: Shoe
    0.20f, // 5: Helmet
};

struct EquippedArmorPiece
{
    std::uint32_t tableCode = 0; // 1..5 Armor, 7 Shield, 8 Cloak
    std::uint32_t rowIndex = 0;
    std::uint32_t dwLv = 0xFFFFFFFFu;
};

struct TotalArmorDefensePreview
{
    std::uint32_t totalDefFc = 0;
    float weightedBaseDef = 0.0f;
    float favorBonusSum = 1.0f;
    std::uint8_t weakestArmorSlot = 1; // 1..5 (sub_447030)
    std::array<std::int16_t, 4> totalElemResist{};
};

struct WeaponDpsPreview
{
    bool valid = false;
    std::int32_t effectiveGaMin = 0;
    std::int32_t effectiveGaMax = 0;
    std::int32_t effectiveMaMin = 0;
    std::int32_t effectiveMaMax = 0;
    std::int32_t attackDelayMs = 1000;
    float attacksPerSecond = 1.0f;
    float physicalDps = 0.0f;
    float forceDps = 0.0f;
    CombatElement element = CombatElement::None;
};

[[nodiscard]] float ArmorDefenseSlotWeight(std::uint32_t tableCode) noexcept;
[[nodiscard]] TotalArmorDefensePreview ComputeTotalArmorDefense(const ItemTables& items,
                                                                std::span<const EquippedArmorPiece> pieces,
                                                                float defenseRateMult = 1.0f,
                                                                float bonusFavorRatio = 0.0f) noexcept;
[[nodiscard]] std::uint8_t FindWeakestArmorSlot(const ItemTables& items,
                                                std::span<const EquippedArmorPiece> pieces) noexcept;
[[nodiscard]] WeaponDpsPreview ComputeWeaponDpsPreview(const ItemTables& items, std::uint32_t weaponRow,
                                                       std::uint32_t dwLv = 0xFFFFFFFFu,
                                                       float attackRateMult = 1.0f,
                                                       float forceRateMult = 1.0f,
                                                       std::int32_t attackDelayDeltaMs = 0) noexcept;

// ============================================================================
// 3. Accuracy vs Dodge, Shield Block, Critical Hit & Combat Damage Preview
// ============================================================================
struct CombatDamageInput
{
    std::int32_t attackMin = 0;
    std::int32_t attackMax = 0;
    float skillMultiplier = 1.0f;
    float attackRateBonus = 0.0f; // e.g. +0.20f = +20%
    std::uint32_t defenderDefFc = 0;
    float defenderDefRateBonus = 0.0f;
    CombatElement attackerElement = CombatElement::None;
    CombatElement defenderElement = CombatElement::None;
    std::int16_t defenderElemResist = 0; // Resist for attackerElement
    float attackerAccuracy = 0.0f;
    float defenderDodge = 0.0f;
    std::uint8_t attackerLevel = 1;
    std::uint8_t defenderLevel = 1;
    bool defenderHasShield = false;
    std::uint32_t shieldDefFc = 0;
    std::uint8_t shieldMasteryPt = 1; // 1..99
    float shieldBlockBonus = 0.0f;
    float critChanceBonus = 0.0f; // Base + buff crit rate (0.05f = 5%)
    float critDamageMultiplier = 1.5f;
    std::int32_t attackDelayMs = 1000;
};

struct CriticalHitPreview
{
    float critChance = 0.0f;
    float critMultiplier = 1.5f;
    std::int32_t critDamageMin = 1;
    std::int32_t critDamageMax = 1;
};

struct CombatDamagePreview
{
    std::int32_t rawMin = 0;
    std::int32_t rawMax = 0;
    std::int32_t mitigatedMin = 1;
    std::int32_t mitigatedMax = 1;
    std::int32_t blockedMin = 1;
    std::int32_t blockedMax = 1;
    float elementalMultiplier = 1.0f;
    float resistMultiplier = 1.0f;
    float hitChance = 0.85f;
    float blockChance = 0.0f;
    CriticalHitPreview critical{};
    float expectedDamagePerSwing = 0.0f;
    float expectedDps = 0.0f;
};

[[nodiscard]] float ComputeHitChance(float attackerAccuracy, float defenderDodge, std::uint8_t attackerLevel = 1,
                                     std::uint8_t defenderLevel = 1) noexcept;
[[nodiscard]] float ComputeShieldBlockChance(bool hasShield, std::uint32_t shieldDefFc, std::uint8_t shieldMasteryPt,
                                             float bonusBlockRate = 0.0f) noexcept;
[[nodiscard]] CriticalHitPreview ComputeCriticalHitPreview(std::int32_t normalMin, std::int32_t normalMax,
                                                           float critChance,
                                                           float critMultiplier = 1.5f) noexcept;
[[nodiscard]] CombatDamagePreview PreviewCombatDamage(const CombatDamageInput& input) noexcept;

// ============================================================================
// 4. Monster Difficulty Con-Color Classifier (RF_Online_415 sub_524A60, L296711)
// Native tiers: <=-4 -> 0 (Grey), -3..-1 -> 1 (Green), 0 -> 2 (White),
//   +1 -> 3 (Yellow), +2 -> 4 (Orange), +3 -> 5 (Red), +4 -> 6 (Purple), >=+5 -> 7 (Purple/Skull).
// ============================================================================
enum class MonsterConColor : std::uint8_t
{
    Grey = 0,
    Green = 1,
    White = 2,
    Yellow = 3,
    Orange = 4,
    Red = 5,
    Purple = 6,
};

struct MonsterConInfo
{
    MonsterConColor color = MonsterConColor::White;
    std::uint8_t nativeTier = 2; // Exact sub_524A60 return value (0..7)
    std::int32_t levelDelta = 0; // monsterLevel - playerLevel
    std::uint32_t argbColor = 0xFFFFFFFFu;
    bool isSkullDanger = false;  // true when nativeTier == 7 (diff >= +5)
};

[[nodiscard]] std::uint8_t ComputeNativeMonsterDifficultyTier(std::uint32_t monsterLevel,
                                                            std::uint32_t playerLevel) noexcept;
[[nodiscard]] MonsterConInfo ClassifyMonsterDifficulty(std::uint32_t monsterLevel,
                                                       std::uint32_t playerLevel) noexcept;
[[nodiscard]] MonsterConInfo ClassifyMonsterDifficulty(const MonsterCharacterEntry& monster,
                                                       std::uint32_t playerLevel) noexcept;
} // namespace synaptix::data
