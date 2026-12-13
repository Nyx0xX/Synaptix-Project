#include "data/tables/DropAndExpFormulas.h"

#include <algorithm>
#include <cmath>

namespace synaptix::data
{
namespace
{
// Base +1..+7 success probabilities for Normal (grade 0) equipment (RF Online 4.15 progression table).
constexpr std::array<float, kMaxUpgradeSlots> kBaseUpgradeSuccess = {
    1.00f, // +0 -> +1
    0.75f, // +1 -> +2
    0.50f, // +2 -> +3
    0.25f, // +3 -> +4
    0.10f, // +4 -> +5
    0.04f, // +5 -> +6
    0.015f // +6 -> +7
};

// Conditional probability (given failure) of talic loss and full item destruction for +1..+7.
constexpr std::array<float, kMaxUpgradeSlots> kFailTalicLossRate = {
    0.00f, // +1 (safe on Normal)
    0.25f, // +2
    0.50f, // +3
    0.65f, // +4
    0.75f, // +5
    0.85f, // +6
    0.90f  // +7
};

constexpr std::array<float, kMaxUpgradeSlots> kFailItemDestroyRate = {
    0.00f, // +1
    0.00f, // +2
    0.15f, // +3
    0.35f, // +4
    0.55f, // +5
    0.75f, // +6
    0.90f  // +7
};

// Catalyst gem tier bonus per filled slot (T0=none, T1..T5).
constexpr std::array<float, 6> kCatalystGemBonus = {
    0.00f, // empty
    0.01f, // T1
    0.025f, // T2
    0.05f, // T3
    0.08f, // T4
    0.12f  // T5
};

// Item grade difficulty multipliers (0=Normal, 1=Intense/TypeB, 2=TypeC, 3+=Relic/Leon).
float GradeSuccessMultiplier(std::uint8_t itemGrade) noexcept
{
    switch (itemGrade)
    {
    case 0:
        return 1.00f;
    case 1:
        return 0.85f;
    case 2:
        return 0.72f;
    default:
        return 0.60f;
    }
}

UpgradeRiskTier ClassifyUpgradeRiskTier(std::uint8_t targetLevel, float effectiveSuccess,
                                        float itemDestroyOnFail) noexcept
{
    if (effectiveSuccess >= 0.999f && itemDestroyOnFail <= 0.0f)
    {
        return UpgradeRiskTier::Safe;
    }
    if (targetLevel <= 2 && itemDestroyOnFail <= 0.0f)
    {
        return UpgradeRiskTier::LowRisk;
    }
    if (targetLevel == 3)
    {
        return UpgradeRiskTier::ModerateRisk;
    }
    if (targetLevel == 4)
    {
        return UpgradeRiskTier::HighRisk;
    }
    return UpgradeRiskTier::ExtremeRisk;
}

std::uint8_t ClampPt(int value) noexcept
{
    return static_cast<std::uint8_t>(std::clamp(value, 1, 99));
}
} // namespace

// ============================================================================
// 1. Level-Up EXP Curve Helper
// ============================================================================
double ComputeFallbackExpForLevel(std::uint32_t level) noexcept
{
    if (level == 0)
    {
        return 0.0;
    }
    const std::uint32_t clamped = (std::min)(level, kMaxCharacterLevel);
    // Smooth exponential approximation anchored to live Character.edf B05 (Lv1=232, Lv10~10k, Lv30~108M, Lv50~28T).
    const double lv = static_cast<double>(clamped);
    return std::floor(160.0 * std::pow(1.45, lv) + 72.0 * lv);
}

double LookupRequiredExpForLevel(std::uint32_t level, std::uint8_t race, const CharacterTables* chars,
                                 const ExpTable* expTable, bool* outUsedFallback) noexcept
{
    if (outUsedFallback != nullptr)
    {
        *outUsedFallback = false;
    }
    if (level == 0 || level > kMaxCharacterLevel)
    {
        return 0.0;
    }

    // 1. Authoritative native lookup: Character.edf B05 (sub_5D9070, L385586).
    if (chars != nullptr && level < chars->ExpCount())
    {
        const CharacterExpEntry& row = chars->Exp(level);
        const double val = (race == 1) ? row.coraExp : (race == 2) ? row.accretiaExp : row.bellatoExp;
        if (val > 0.0)
        {
            return val;
        }
    }

    // 2. Secondary lookup: locale Exp.edf (Lv1..50).
    if (expTable != nullptr)
    {
        if (const ExpTableEntry* row = expTable->FindByLevel(level); row != nullptr)
        {
            const std::uint64_t val = (race == 1) ? row->coraExp : (race == 2) ? row->accretiaExp : row->bellatoExp;
            if (val > 0)
            {
                return static_cast<double>(val);
            }
        }
    }

    // 3. Deterministic analytical fallback when tables are absent.
    if (outUsedFallback != nullptr)
    {
        *outUsedFallback = true;
    }
    return ComputeFallbackExpForLevel(level);
}

LevelUpExpInfo ComputeLevelUpProgress(std::uint32_t level, std::uint8_t race, double currentExp,
                                      const CharacterTables* chars, const ExpTable* expTable) noexcept
{
    LevelUpExpInfo info;
    info.level = level;
    info.currentExp = (std::max)(0.0, currentExp);
    if (level >= kMaxCharacterLevel)
    {
        info.isMaxLevel = true;
        info.progressPercent = 100.0f;
        return info;
    }

    bool fallback = false;
    info.requiredExp = LookupRequiredExpForLevel(level, race, chars, expTable, &fallback);
    info.usedFallbackCurve = fallback;
    if (info.requiredExp <= 0.0)
    {
        info.isMaxLevel = true;
        info.progressPercent = 100.0f;
        return info;
    }

    info.remainingExp = (std::max)(0.0, info.requiredExp - info.currentExp);
    const double pct = (info.currentExp / info.requiredExp) * 100.0;
    info.progressPercent = static_cast<float>(std::clamp(pct, 0.0, 100.0));
    return info;
}

float ComputeLevelExpPercent(double expDelta, std::uint32_t level, std::uint8_t race, const CharacterTables* chars,
                             const ExpTable* expTable) noexcept
{
    const double req = LookupRequiredExpForLevel(level, race, chars, expTable, nullptr);
    if (req <= 0.0 || expDelta <= 0.0)
    {
        return 0.0f;
    }
    return static_cast<float>((expDelta / req) * 100.0); // RF_Online_415 L216430
}

// ============================================================================
// 2. PT Cap by Level & Class (Character.edf B04 + Fallback)
// ============================================================================
CharacterPtCaps LookupPtCaps(std::uint8_t baseClassType, std::uint8_t level, const CharacterTables* chars) noexcept
{
    const std::uint8_t clampedClass = baseClassType < 4 ? baseClassType : 0;
    const std::uint8_t clampedLevel = std::clamp<std::uint8_t>(level, 1, 81);

    CharacterPtCaps caps;
    caps.level = clampedLevel;
    caps.baseClassType = clampedClass;

    if (chars != nullptr)
    {
        if (const CharacterMasteryLimitEntry* row = chars->FindMasteryLimit(clampedClass, clampedLevel);
            row != nullptr)
        {
            caps.melee = row->meleePt;
            caps.range = row->rangePt;
            caps.special = row->specialPt;
            caps.force = row->forcePt;
            caps.shield = row->shieldPt;
            caps.defense = row->defensePt;
            caps.makeWeapon = row->makeWeaponPt;
            caps.makeArmor = row->makeArmorPt;
            caps.makeBullet = row->makeBulletPt;
            caps.fromTable = true;
            return caps;
        }
    }

    // Analytical fallback anchored to Character.edf B04 milestones (Lv1=2..3, Lv30=25..35, Lv40=50..75, Lv50=60..99).
    const int lv = static_cast<int>(clampedLevel);
    const std::uint8_t primaryCap = ClampPt((lv >= 50) ? 99 : (lv * 2));
    const std::uint8_t secondaryCap = ClampPt((lv >= 50) ? 60 : ((lv * 6) / 5 + 1));
    const std::uint8_t standardCap = ClampPt((lv >= 50) ? 99 : ((lv >= 40) ? (60 + (lv - 40) * 4) : lv + 1));

    caps.melee = (clampedClass == 0 || clampedClass == 3) ? primaryCap : secondaryCap;
    caps.range = (clampedClass == 1 || clampedClass == 3) ? primaryCap : secondaryCap;
    caps.special = standardCap;
    caps.force = standardCap;
    caps.shield = (clampedClass == 1) ? secondaryCap : standardCap;
    caps.defense = standardCap;
    caps.makeWeapon = (clampedClass == 3) ? 99 : 1;
    caps.makeArmor = (clampedClass == 3) ? 99 : 1;
    caps.makeBullet = (clampedClass == 3) ? 99 : 1;
    caps.fromTable = false;
    return caps;
}

std::uint8_t LookupPtCapForCategory(std::uint8_t baseClassType, std::uint8_t level, PtCategory category,
                                    const CharacterTables* chars) noexcept
{
    const CharacterPtCaps caps = LookupPtCaps(baseClassType, level, chars);
    switch (category)
    {
    case PtCategory::Melee:
        return caps.melee;
    case PtCategory::Range:
        return caps.range;
    case PtCategory::Special:
        return caps.special;
    case PtCategory::Force:
        return caps.force;
    case PtCategory::Shield:
        return caps.shield;
    case PtCategory::Defense:
        return caps.defense;
    case PtCategory::MakeWeapon:
        return caps.makeWeapon;
    case PtCategory::MakeArmor:
        return caps.makeArmor;
    case PtCategory::MakeBullet:
        return caps.makeBullet;
    default:
        return 1;
    }
}

CharacterPtCaps LookupPtCapsForClassCode(const CharacterTables& chars, std::uint32_t classCode,
                                         std::uint8_t level) noexcept
{
    std::uint8_t baseType = 0;
    if (const std::optional<std::size_t> idx = chars.FindClassByNumericCode(classCode); idx.has_value())
    {
        baseType = chars.Class(*idx).baseClassType;
    }
    return LookupPtCaps(baseType, level, &chars);
}

// ============================================================================
// 3. Party EXP Share & Contribution / PvP Point Gain Estimator
// ============================================================================
float ComputeExpLevelDiffMultiplier(std::uint32_t monsterLevel, std::uint32_t playerLevel) noexcept
{
    const std::int32_t diff = static_cast<std::int32_t>(monsterLevel) - static_cast<std::int32_t>(playerLevel);
    if (diff <= -10)
    {
        return 0.05f;
    }
    if (diff <= -4)
    {
        // Linearly decays from 0.70f at -4 down to 0.15f at -9.
        return std::clamp(0.70f + static_cast<float>(diff + 4) * 0.11f, 0.10f, 0.70f);
    }
    if (diff <= 0)
    {
        return 1.00f;
    }
    if (diff <= 5)
    {
        return 1.00f + static_cast<float>(diff) * 0.04f; // Up to 1.20x for harder monsters
    }
    return 1.20f;
}

PartyExpShareEstimate EstimatePartyExpShare(const PartyExpShareInput& input, std::uint8_t playerRace,
                                            const CharacterTables* chars, const ExpTable* expTable) noexcept
{
    PartyExpShareEstimate out;
    if (!input.inExpShareRange || input.baseMonsterExp <= 0.0)
    {
        return out;
    }

    const std::uint8_t members = std::clamp<std::uint8_t>(input.partyMemberCount, 1, kMaxPartyMembers);
    const std::uint32_t clampedPlayerLvl = (std::max)(1u, input.playerLevel);
    const std::uint32_t clampedTotalLvl = (std::max)(clampedPlayerLvl, input.partyTotalLevel);

    out.levelDiffMultiplier = ComputeExpLevelDiffMultiplier(input.monsterLevel, clampedPlayerLvl);
    // Party synergy bonus: +10% per additional in-range member (1.0x solo .. 1.7x full 8-man party).
    out.partyBonusMultiplier = 1.0f + static_cast<float>(members - 1u) * 0.10f;

    const double rates = (std::max)(0.0, static_cast<double>(input.eventExpRate)) *
                         (std::max)(0.0, static_cast<double>(input.bonusExpRate));
    out.effectivePoolExp =
        input.baseMonsterExp * static_cast<double>(out.partyBonusMultiplier) * rates;

    const double levelRatio =
        (members == 1) ? 1.0 : (static_cast<double>(clampedPlayerLvl) / static_cast<double>(clampedTotalLvl));
    out.playerShareExp = out.effectivePoolExp * levelRatio * static_cast<double>(out.levelDiffMultiplier);
    out.expPercentOfLevel = ComputeLevelExpPercent(out.playerShareExp, clampedPlayerLvl, playerRace, chars, expTable);
    return out;
}

PvpPointGainEstimate EstimatePvpAndContributionGain(std::uint32_t killerLevel, std::uint32_t victimLevel,
                                                    std::uint8_t killerGrade, std::uint8_t victimGrade,
                                                    std::uint32_t dailyKillsOnTarget, bool isChipWar) noexcept
{
    PvpPointGainEstimate out;
    const std::int32_t levelDiff = static_cast<std::int32_t>(victimLevel) - static_cast<std::int32_t>(killerLevel);
    if (levelDiff <= -10)
    {
        // Killing grey/trivial low-level opponents grants 0 PvP/Contribution points.
        out.levelFactor = 0.0f;
        out.diminished = true;
        return out;
    }

    out.levelFactor = std::clamp(1.0f + static_cast<float>(levelDiff) * 0.08f, 0.25f, 1.80f);
    const std::int32_t gradeDiff = static_cast<std::int32_t>(victimGrade) - static_cast<std::int32_t>(killerGrade);
    out.rankFactor = std::clamp(1.0f + static_cast<float>(gradeDiff) * 0.15f, 0.50f, 2.00f);

    // Diminishing returns on repeated kills of the same opponent in one day (anti-feed).
    float repeatMult = 1.0f;
    if (dailyKillsOnTarget >= 5)
    {
        repeatMult = 0.0f;
        out.diminished = true;
    }
    else if (dailyKillsOnTarget > 0)
    {
        repeatMult = 1.0f - static_cast<float>(dailyKillsOnTarget) * 0.20f;
        out.diminished = true;
    }

    const float warMult = isChipWar ? 1.50f : 1.00f;
    const float combined = out.levelFactor * out.rankFactor * repeatMult * warMult;
    out.pvpPointsDelta = static_cast<std::int32_t>(std::floor(100.0f * combined + 0.5f));
    out.contributionPointsDelta = static_cast<std::int32_t>(std::floor(50.0f * combined + 0.5f));
    return out;
}

// ============================================================================
// 4. Item Enhancement Success / Talic Break Risk Table (+1..+7)
// ============================================================================
EnhancementRiskPreview PreviewItemEnhancementRisk(const EnhancementPreviewInput& input,
                                                  const ItemTables* items) noexcept
{
    EnhancementRiskPreview out;
    if (input.talicType >= kTalicTypeCount)
    {
        out.compatibility = TalicCompatResult::Invalid;
        return out;
    }

    DecodedUpgradeSlots slots = DecodeUpgradeBitfield(input.currentDwLv);
    std::uint8_t effectiveGrade = input.itemGrade;
    if (items != nullptr)
    {
        const ItemBaseInfo target = items->ReadItemInfo(input.targetTable, input.targetRow);
        if (!target.valid)
        {
            out.compatibility = TalicCompatResult::Invalid;
            return out;
        }
        if (input.currentDwLv == 0xFFFFFFFFu && target.upgradeSlots > 0)
        {
            slots.maxSlots = static_cast<std::uint8_t>((std::min)(target.upgradeSlots,
                                                                  static_cast<std::uint32_t>(kMaxUpgradeSlots)));
        }
        effectiveGrade = static_cast<std::uint8_t>((std::min)(target.itemGrade, 255u));
        out.compatibility = CheckTalicCompatibility(*items, input.targetTable, input.targetRow, slots, input.talicType);
        if (out.compatibility != TalicCompatResult::Compatible)
        {
            return out;
        }
    }

    out.currentLevel = slots.filledSlots;
    if (slots.maxSlots == 0 || slots.filledSlots >= slots.maxSlots || slots.filledSlots >= kMaxUpgradeSlots)
    {
        return out;
    }

    out.targetLevel = static_cast<std::uint8_t>(slots.filledSlots + 1u);
    const std::size_t idx = static_cast<std::size_t>(out.targetLevel - 1u);
    const float gradeMult = GradeSuccessMultiplier(effectiveGrade);
    out.baseSuccessRate = std::clamp(kBaseUpgradeSuccess[idx] * gradeMult, 0.005f, 1.00f);

    float catalystSum = 0.0f;
    for (const std::uint8_t tier : input.catalystGemTiers)
    {
        const std::size_t clampedTier = (std::min)(static_cast<std::size_t>(tier), kCatalystGemBonus.size() - 1u);
        catalystSum += kCatalystGemBonus[clampedTier];
    }
    out.catalystBonusRate = catalystSum;
    const float maxSuccess = (out.targetLevel == 1 && effectiveGrade == 0) ? 1.00f : 0.95f;
    out.effectiveSuccessRate = std::clamp(out.baseSuccessRate + catalystSum, 0.005f, maxSuccess);

    out.talicLossOnFailRate = (out.effectiveSuccessRate >= 0.999f) ? 0.0f : kFailTalicLossRate[idx];
    out.itemDestroyOnFailRate = (out.effectiveSuccessRate >= 0.999f) ? 0.0f : kFailItemDestroyRate[idx];
    out.riskTier = ClassifyUpgradeRiskTier(out.targetLevel, out.effectiveSuccessRate, out.itemDestroyOnFailRate);

    if (items != nullptr)
    {
        const TalicDefinition def = ReadTalicDefinition(*items, input.talicType);
        if (def.valid)
        {
            const std::uint8_t nextCount =
                static_cast<std::uint8_t>((std::min)(static_cast<int>(slots.CountTalic(input.talicType)) + 1,
                                                     static_cast<int>(kMaxUpgradeSlots)));
            out.nextStatBonusValue = def.levelValues[nextCount - 1u];
        }
    }

    out.canAttempt = true;
    return out;
}
} // namespace synaptix::data
