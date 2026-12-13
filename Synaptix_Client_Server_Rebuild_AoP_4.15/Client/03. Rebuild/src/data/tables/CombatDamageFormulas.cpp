#include "data/tables/CombatDamageFormulas.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synaptix::data
{
namespace
{
constexpr float kMinHitChance = 0.05f;
constexpr float kMaxHitChance = 0.99f;
constexpr float kBaseHitChance = 0.85f;
constexpr float kMaxBlockChance = 0.75f;
constexpr float kBlockMitigationFactor = 0.50f;
constexpr float kMinCritChance = 0.0f;
constexpr float kMaxCritChance = 0.80f;
constexpr std::int32_t kMinAttackDelayMs = 200;

std::int32_t RoundToAtLeastOne(double value) noexcept
{
    if (value <= 1.0)
    {
        return 1;
    }
    return static_cast<std::int32_t>(std::floor(value + 0.5));
}

double ApplyDefenseMitigation(double rawDamage, double effectiveDef) noexcept
{
    if (rawDamage <= 0.0)
    {
        return 0.0;
    }
    if (effectiveDef <= 0.0)
    {
        return rawDamage;
    }
    // Smooth RF-style defense mitigation: subtracts scaled defense with hyperbolic floor so high-def targets
    // heavily reduce low attacks while never producing negative or NaN values.
    const double linearReduced = rawDamage - effectiveDef * 0.55;
    const double ratioMitigated = rawDamage * (rawDamage / (rawDamage + effectiveDef));
    const double blended = (std::max)(linearReduced, ratioMitigated * 0.65);
    return (std::max)(1.0, blended);
}
} // namespace

// ============================================================================
// 1. Elemental Advantage Triangle & Resistance Mitigation
// ============================================================================
CombatElement ToCombatElement(std::int8_t rawElement) noexcept
{
    switch (rawElement)
    {
    case 0:
        return CombatElement::Fire;
    case 1:
        return CombatElement::Water;
    case 2:
        return CombatElement::Terra;
    case 3:
        return CombatElement::Wind;
    default:
        return CombatElement::None;
    }
}

float ComputeElementalAdvantageMultiplier(CombatElement attackerElement, CombatElement defenderElement) noexcept
{
    if (attackerElement == CombatElement::None || defenderElement == CombatElement::None)
    {
        return 1.0f;
    }
    if (attackerElement == defenderElement)
    {
        return 0.90f;
    }
    // RF Online 4.15 elemental cycle: Fire > Wind > Terra > Water > Fire
    const bool advantage =
        (attackerElement == CombatElement::Fire && defenderElement == CombatElement::Wind) ||
        (attackerElement == CombatElement::Wind && defenderElement == CombatElement::Terra) ||
        (attackerElement == CombatElement::Terra && defenderElement == CombatElement::Water) ||
        (attackerElement == CombatElement::Water && defenderElement == CombatElement::Fire);
    if (advantage)
    {
        return 1.25f;
    }
    const bool disadvantage =
        (attackerElement == CombatElement::Wind && defenderElement == CombatElement::Fire) ||
        (attackerElement == CombatElement::Terra && defenderElement == CombatElement::Wind) ||
        (attackerElement == CombatElement::Water && defenderElement == CombatElement::Terra) ||
        (attackerElement == CombatElement::Fire && defenderElement == CombatElement::Water);
    if (disadvantage)
    {
        return 0.75f;
    }
    return 1.0f;
}

float ComputeElementalResistMultiplier(std::int16_t defenderResist) noexcept
{
    const float mult = 1.0f - (static_cast<float>(defenderResist) / 100.0f);
    return std::clamp(mult, 0.10f, 1.50f);
}

// ============================================================================
// 2. Armor Total Defense, Weakest Slot & Weapon Tooltip DPS Preview
// ============================================================================
float ArmorDefenseSlotWeight(std::uint32_t tableCode) noexcept
{
    if (tableCode >= 1 && tableCode <= 5)
    {
        return kArmorDefenseSlotWeights[tableCode]; // flt_A9B39C[1..5]
    }
    return 1.0f;
}

TotalArmorDefensePreview ComputeTotalArmorDefense(const ItemTables& items, std::span<const EquippedArmorPiece> pieces,
                                                  float defenseRateMult, float bonusFavorRatio) noexcept
{
    // Exact 1:1 RF_Online_415 sub_446A00 (L169967..170087):
    //   weightedBaseDef += defFc * defenseRateMult * slotWeight(table)
    //   favorBonusSum   += (favorMult - 1.0f)  [starts at 1.0f]
    //   totalDefFc       = (uint32_t)((favorBonusSum + bonusFavorRatio) * weightedBaseDef / 2.0)
    TotalArmorDefensePreview out;
    const float clampedDefRate = (std::max)(0.0f, defenseRateMult);
    double weightedDef = 0.0;
    double favorSum = 1.0;
    std::uint32_t weakestDef = (std::numeric_limits<std::uint32_t>::max)();
    std::uint8_t weakestSlot = 1;

    for (const EquippedArmorPiece& piece : pieces)
    {
        const bool isArmorOrShield = (piece.tableCode >= 1 && piece.tableCode <= 5) ||
                                     piece.tableCode == 7 || piece.tableCode == 8;
        if (!isArmorOrShield)
        {
            continue;
        }
        const ItemBaseInfo base = items.ReadItemInfo(piece.tableCode, piece.rowIndex);
        if (!base.valid)
        {
            continue;
        }
        const ItemUpgradeBonuses bonuses = EvaluateItemUpgradeBonuses(items, piece.tableCode, piece.dwLv);
        const float weight = ArmorDefenseSlotWeight(piece.tableCode);
        weightedDef += static_cast<double>(base.defFc) * static_cast<double>(clampedDefRate) * static_cast<double>(weight);
        favorSum += static_cast<double>(bonuses.defenseMultiplier) - 1.0;

        for (std::size_t e = 0; e < 4; ++e)
        {
            const std::int32_t sum = static_cast<std::int32_t>(out.totalElemResist[e]) +
                                     static_cast<std::int32_t>(base.elemResist[e]) +
                                     static_cast<std::int32_t>(bonuses.elemResistBonus[e]);
            out.totalElemResist[e] = static_cast<std::int16_t>(std::clamp(sum, -300, 300));
        }

        if (piece.tableCode >= 1 && piece.tableCode <= 5 && base.defFc < weakestDef)
        {
            weakestDef = base.defFc;
            weakestSlot = static_cast<std::uint8_t>(piece.tableCode);
        }
    }

    const double totalMult = (std::max)(0.0, favorSum + static_cast<double>(bonusFavorRatio));
    out.weightedBaseDef = static_cast<float>(weightedDef);
    out.favorBonusSum = static_cast<float>(favorSum);
    out.totalDefFc = static_cast<std::uint32_t>(std::floor((totalMult * weightedDef / 2.0) + 0.5));
    out.weakestArmorSlot = weakestSlot;
    return out;
}

std::uint8_t FindWeakestArmorSlot(const ItemTables& items, std::span<const EquippedArmorPiece> pieces) noexcept
{
    // RF_Online_415 sub_447030 (L170096..170132)
    std::uint8_t weakestSlot = 1;
    std::uint32_t minDef = (std::numeric_limits<std::uint32_t>::max)();
    for (const EquippedArmorPiece& piece : pieces)
    {
        if (piece.tableCode < 1 || piece.tableCode > 5)
        {
            continue;
        }
        const ItemBaseInfo info = items.ReadItemInfo(piece.tableCode, piece.rowIndex);
        if (info.valid && info.defFc < minDef)
        {
            minDef = info.defFc;
            weakestSlot = static_cast<std::uint8_t>(piece.tableCode);
        }
    }
    return weakestSlot;
}

WeaponDpsPreview ComputeWeaponDpsPreview(const ItemTables& items, std::uint32_t weaponRow, std::uint32_t dwLv,
                                         float attackRateMult, float forceRateMult,
                                         std::int32_t attackDelayDeltaMs) noexcept
{
    WeaponDpsPreview out;
    const ItemBaseInfo base = items.ReadItemInfo(6, weaponRow);
    if (!base.valid)
    {
        return out;
    }
    const EffectiveEquipmentStats eff = ComputeEffectiveEquipmentStats(items, 6, weaponRow, dwLv);
    if (!eff.valid)
    {
        return out;
    }

    const float clampedAtk = (std::max)(0.0f, attackRateMult);
    const float clampedForce = (std::max)(0.0f, forceRateMult);
    out.valid = true;
    out.effectiveGaMin = static_cast<std::int32_t>(std::floor(static_cast<double>(eff.gaMin) * clampedAtk + 0.5));
    out.effectiveGaMax = static_cast<std::int32_t>(std::floor(static_cast<double>(eff.gaMax) * clampedAtk + 0.5));
    out.effectiveMaMin = static_cast<std::int32_t>(std::floor(static_cast<double>(eff.maMin) * clampedForce + 0.5));
    out.effectiveMaMax = static_cast<std::int32_t>(std::floor(static_cast<double>(eff.maMax) * clampedForce + 0.5));

    const std::int32_t baseDelay = base.attackDelayMs > 0 ? base.attackDelayMs : 1000;
    out.attackDelayMs = (std::max)(kMinAttackDelayMs, baseDelay + attackDelayDeltaMs);
    out.attacksPerSecond = 1000.0f / static_cast<float>(out.attackDelayMs);
    out.physicalDps = (0.5f * static_cast<float>(out.effectiveGaMin + out.effectiveGaMax)) * out.attacksPerSecond;
    out.forceDps = (0.5f * static_cast<float>(out.effectiveMaMin + out.effectiveMaMax)) * out.attacksPerSecond;
    out.element = ToCombatElement(eff.element);
    return out;
}

// ============================================================================
// 3. Accuracy vs Dodge, Shield Block, Critical Hit & Combat Damage Preview
// ============================================================================
float ComputeHitChance(float attackerAccuracy, float defenderDodge, std::uint8_t attackerLevel,
                       std::uint8_t defenderLevel) noexcept
{
    const float statDelta = (attackerAccuracy - defenderDodge) * 0.005f;
    const float levelDelta = static_cast<float>(static_cast<int>(attackerLevel) - static_cast<int>(defenderLevel)) * 0.01f;
    return std::clamp(kBaseHitChance + statDelta + levelDelta, kMinHitChance, kMaxHitChance);
}

float ComputeShieldBlockChance(bool hasShield, std::uint32_t shieldDefFc, std::uint8_t shieldMasteryPt,
                               float bonusBlockRate) noexcept
{
    if (!hasShield || shieldDefFc == 0)
    {
        return 0.0f;
    }
    const float clampedPt = static_cast<float>(std::clamp<std::uint8_t>(shieldMasteryPt, 1, 99));
    // Base 5% + up to 35% from Shield PT (1..99) + up to 10% from shield DefFc + buff/equipment bonus.
    const float ptContribution = (clampedPt / 99.0f) * 0.35f;
    const float defContribution = std::clamp(static_cast<float>(shieldDefFc) / 2000.0f, 0.0f, 0.10f);
    return std::clamp(0.05f + ptContribution + defContribution + bonusBlockRate, 0.0f, kMaxBlockChance);
}

CriticalHitPreview ComputeCriticalHitPreview(std::int32_t normalMin, std::int32_t normalMax, float critChance,
                                             float critMultiplier) noexcept
{
    CriticalHitPreview out;
    out.critChance = std::clamp(critChance, kMinCritChance, kMaxCritChance);
    out.critMultiplier = (std::max)(1.0f, critMultiplier);
    out.critDamageMin = RoundToAtLeastOne(static_cast<double>((std::max)(1, normalMin)) * out.critMultiplier);
    out.critDamageMax = RoundToAtLeastOne(static_cast<double>((std::max)(1, normalMax)) * out.critMultiplier);
    return out;
}

CombatDamagePreview PreviewCombatDamage(const CombatDamageInput& input) noexcept
{
    CombatDamagePreview out;
    const std::int32_t lo = (std::max)(0, (std::min)(input.attackMin, input.attackMax));
    const std::int32_t hi = (std::max)(lo, (std::max)(input.attackMin, input.attackMax));

    const float elemMult = ComputeElementalAdvantageMultiplier(input.attackerElement, input.defenderElement);
    const float resistMult = (input.attackerElement != CombatElement::None)
                                 ? ComputeElementalResistMultiplier(input.defenderElemResist)
                                 : 1.0f;
    const double atkScale = (std::max)(0.0, static_cast<double>(input.skillMultiplier) *
                                                (1.0 + static_cast<double>(input.attackRateBonus))) *
                            static_cast<double>(elemMult) * static_cast<double>(resistMult);

    const double rawMinD = static_cast<double>(lo) * atkScale;
    const double rawMaxD = static_cast<double>(hi) * atkScale;
    const double effDef = static_cast<double>(input.defenderDefFc) *
                          (std::max)(0.0, 1.0 + static_cast<double>(input.defenderDefRateBonus));

    out.rawMin = static_cast<std::int32_t>(std::floor(rawMinD + 0.5));
    out.rawMax = static_cast<std::int32_t>(std::floor(rawMaxD + 0.5));
    out.mitigatedMin = RoundToAtLeastOne(ApplyDefenseMitigation(rawMinD, effDef));
    out.mitigatedMax = RoundToAtLeastOne(ApplyDefenseMitigation(rawMaxD, effDef));
    out.blockedMin = RoundToAtLeastOne(static_cast<double>(out.mitigatedMin) * kBlockMitigationFactor);
    out.blockedMax = RoundToAtLeastOne(static_cast<double>(out.mitigatedMax) * kBlockMitigationFactor);
    out.elementalMultiplier = elemMult;
    out.resistMultiplier = resistMult;
    out.hitChance = ComputeHitChance(input.attackerAccuracy, input.defenderDodge, input.attackerLevel, input.defenderLevel);
    out.blockChance = ComputeShieldBlockChance(input.defenderHasShield, input.shieldDefFc, input.shieldMasteryPt,
                                               input.shieldBlockBonus);
    out.critical = ComputeCriticalHitPreview(out.mitigatedMin, out.mitigatedMax, input.critChanceBonus,
                                             input.critDamageMultiplier);

    const double avgNormal = 0.5 * static_cast<double>(out.mitigatedMin + out.mitigatedMax);
    const double avgBlocked = 0.5 * static_cast<double>(out.blockedMin + out.blockedMax);
    const double avgCrit = 0.5 * static_cast<double>(out.critical.critDamageMin + out.critical.critDamageMax);
    const double critP = static_cast<double>(out.critical.critChance);
    const double blockP = static_cast<double>(out.blockChance);
    const double unblockedAvg = (1.0 - critP) * avgNormal + critP * avgCrit;
    const double onHitAvg = (1.0 - blockP) * unblockedAvg + blockP * avgBlocked;
    out.expectedDamagePerSwing = static_cast<float>(static_cast<double>(out.hitChance) * onHitAvg);

    const std::int32_t delayMs = (std::max)(kMinAttackDelayMs, input.attackDelayMs > 0 ? input.attackDelayMs : 1000);
    out.expectedDps = out.expectedDamagePerSwing * (1000.0f / static_cast<float>(delayMs));
    return out;
}

// ============================================================================
// 4. Monster Difficulty Con-Color Classifier (RF_Online_415 sub_524A60)
// ============================================================================
std::uint8_t ComputeNativeMonsterDifficultyTier(std::uint32_t monsterLevel, std::uint32_t playerLevel) noexcept
{
    const std::int32_t diff = static_cast<std::int32_t>(monsterLevel) - static_cast<std::int32_t>(playerLevel);
    if (diff <= -4)
    {
        return 0;
    }
    if (diff <= -1)
    {
        return 1;
    }
    if (diff < 5)
    {
        return static_cast<std::uint8_t>(diff + 2);
    }
    return 7;
}

MonsterConInfo ClassifyMonsterDifficulty(std::uint32_t monsterLevel, std::uint32_t playerLevel) noexcept
{
    MonsterConInfo info;
    info.levelDelta = static_cast<std::int32_t>(monsterLevel) - static_cast<std::int32_t>(playerLevel);
    info.nativeTier = ComputeNativeMonsterDifficultyTier(monsterLevel, playerLevel);
    info.isSkullDanger = (info.nativeTier >= 7);

    switch (info.nativeTier)
    {
    case 0:
        info.color = MonsterConColor::Grey;
        info.argbColor = 0xFFA0A0A0u;
        break;
    case 1:
        info.color = MonsterConColor::Green;
        info.argbColor = 0xFF40E040u;
        break;
    case 2:
        info.color = MonsterConColor::White;
        info.argbColor = 0xFFFFFFFFu;
        break;
    case 3:
        info.color = MonsterConColor::Yellow;
        info.argbColor = 0xFFFFE840u;
        break;
    case 4:
        info.color = MonsterConColor::Orange;
        info.argbColor = 0xFFFF9020u;
        break;
    case 5:
        info.color = MonsterConColor::Red;
        info.argbColor = 0xFFFF3030u;
        break;
    default: // Native tiers 6 (+4) and 7 (>= +5 Skull)
        info.color = MonsterConColor::Purple;
        info.argbColor = 0xFFC840FFu;
        break;
    }
    return info;
}

MonsterConInfo ClassifyMonsterDifficulty(const MonsterCharacterEntry& monster, std::uint32_t playerLevel) noexcept
{
    const std::uint32_t effectiveLevel = monster.level > 0 ? monster.level : static_cast<std::uint32_t>(monster.levelByte);
    return ClassifyMonsterDifficulty(effectiveLevel, playerLevel);
}
} // namespace synaptix::data
