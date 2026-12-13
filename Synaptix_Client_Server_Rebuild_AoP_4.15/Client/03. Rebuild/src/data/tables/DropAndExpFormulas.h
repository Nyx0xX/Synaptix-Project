#pragma once

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/GameplayFormulas.h"

#include <array>
#include <cstdint>

namespace synaptix::data
{
// ============================================================================
// 1. Level-Up EXP Curve Helper (RF_Online_415 sub_5D9070: Character.edf B05 + Exp.edf + Fallback)
// ============================================================================
inline constexpr std::uint32_t kMaxCharacterLevel = 80;

struct LevelUpExpInfo
{
    std::uint32_t level = 1;
    double requiredExp = 0.0;
    double currentExp = 0.0;
    double remainingExp = 0.0;
    float progressPercent = 0.0f;
    bool isMaxLevel = false;
    bool usedFallbackCurve = false;
};

[[nodiscard]] double ComputeFallbackExpForLevel(std::uint32_t level) noexcept;
[[nodiscard]] double LookupRequiredExpForLevel(std::uint32_t level, std::uint8_t race = 0,
                                               const CharacterTables* chars = nullptr,
                                               const ExpTable* expTable = nullptr,
                                               bool* outUsedFallback = nullptr) noexcept;
[[nodiscard]] LevelUpExpInfo ComputeLevelUpProgress(std::uint32_t level, std::uint8_t race, double currentExp,
                                                    const CharacterTables* chars = nullptr,
                                                    const ExpTable* expTable = nullptr) noexcept;
[[nodiscard]] float ComputeLevelExpPercent(double expDelta, std::uint32_t level, std::uint8_t race = 0,
                                           const CharacterTables* chars = nullptr,
                                           const ExpTable* expTable = nullptr) noexcept;

// ============================================================================
// 2. PT Cap by Level & Class (Character.edf B04: 4 base classes x 81 levels + Fallback)
// ============================================================================
enum class PtCategory : std::uint8_t
{
    Melee = 0,
    Range = 1,
    Special = 2,
    Force = 3,
    Shield = 4,
    Defense = 5,
    MakeWeapon = 6,
    MakeArmor = 7,
    MakeBullet = 8,
};

struct CharacterPtCaps
{
    std::uint8_t level = 1;
    std::uint8_t baseClassType = 0; // 0=Warrior, 1=Ranger, 2=Spiritualist, 3=Specialist
    std::uint8_t melee = 1;
    std::uint8_t range = 1;
    std::uint8_t special = 1;
    std::uint8_t force = 1;
    std::uint8_t shield = 1;
    std::uint8_t defense = 1;
    std::uint8_t makeWeapon = 1;
    std::uint8_t makeArmor = 1;
    std::uint8_t makeBullet = 1;
    bool fromTable = false;
};

[[nodiscard]] CharacterPtCaps LookupPtCaps(std::uint8_t baseClassType, std::uint8_t level,
                                           const CharacterTables* chars = nullptr) noexcept;
[[nodiscard]] std::uint8_t LookupPtCapForCategory(std::uint8_t baseClassType, std::uint8_t level, PtCategory category,
                                                  const CharacterTables* chars = nullptr) noexcept;
[[nodiscard]] CharacterPtCaps LookupPtCapsForClassCode(const CharacterTables& chars, std::uint32_t classCode,
                                                       std::uint8_t level) noexcept;

// ============================================================================
// 3. Party EXP Share & Contribution / PvP Point Gain Estimator
// ============================================================================
inline constexpr std::uint8_t kMaxPartyMembers = 8;

struct PartyExpShareInput
{
    double baseMonsterExp = 0.0;
    std::uint32_t monsterLevel = 1;
    std::uint32_t playerLevel = 1;
    std::uint8_t partyMemberCount = 1;  // 1..8
    std::uint32_t partyTotalLevel = 1;  // Sum of levels of in-range party members
    float eventExpRate = 1.0f;          // Server / event EXP multiplier
    float bonusExpRate = 1.0f;          // Premium / PC-Bang / potion multiplier
    bool inExpShareRange = true;
};

struct PartyExpShareEstimate
{
    double effectivePoolExp = 0.0;
    double playerShareExp = 0.0;
    float levelDiffMultiplier = 1.0f;
    float partyBonusMultiplier = 1.0f;
    float expPercentOfLevel = 0.0f;
};

struct PvpPointGainEstimate
{
    std::int32_t pvpPointsDelta = 0;
    std::int32_t contributionPointsDelta = 0;
    float levelFactor = 1.0f;
    float rankFactor = 1.0f;
    bool diminished = false;
};

[[nodiscard]] float ComputeExpLevelDiffMultiplier(std::uint32_t monsterLevel, std::uint32_t playerLevel) noexcept;
[[nodiscard]] PartyExpShareEstimate EstimatePartyExpShare(const PartyExpShareInput& input,
                                                          std::uint8_t playerRace = 0,
                                                          const CharacterTables* chars = nullptr,
                                                          const ExpTable* expTable = nullptr) noexcept;
[[nodiscard]] PvpPointGainEstimate EstimatePvpAndContributionGain(std::uint32_t killerLevel, std::uint32_t victimLevel,
                                                                  std::uint8_t killerGrade = 0,
                                                                  std::uint8_t victimGrade = 0,
                                                                  std::uint32_t dailyKillsOnTarget = 0,
                                                                  bool isChipWar = false) noexcept;

// ============================================================================
// 4. Item Enhancement Success / Talic Break Risk Table (+1..+7 Upgrade Window Preview)
// Grounded in Item.edf T17 rows 20..33 (Keen/Favor/Grace/Mercy/Elemental) & sub_4652F0/465520.
// ============================================================================
enum class UpgradeRiskTier : std::uint8_t
{
    Safe = 0,
    LowRisk = 1,
    ModerateRisk = 2,
    HighRisk = 3,
    ExtremeRisk = 4,
};

struct EnhancementPreviewInput
{
    std::uint32_t targetTable = 6;               // 1..8 (Armor/Weapon/Shield/Cloak)
    std::uint32_t targetRow = 0;
    std::uint32_t currentDwLv = 0x7FFFFFFFu;     // Current upgrade bitfield
    std::uint8_t talicType = 0;                  // 0=Keen, 5=Favor, 11=Grace, 12=Mercy, ...
    std::uint8_t itemGrade = 0;                  // 0=Normal, 1=Intense/TypeB, 2=TypeC, 3+=Relic/Leon
    std::array<std::uint8_t, 4> catalystGemTiers{}; // Up to 4 catalyst gems (0=empty, 1..5=T1..T5)
};

struct EnhancementRiskPreview
{
    bool canAttempt = false;
    std::uint8_t currentLevel = 0;
    std::uint8_t targetLevel = 0;
    UpgradeRiskTier riskTier = UpgradeRiskTier::Safe;
    float baseSuccessRate = 0.0f;
    float catalystBonusRate = 0.0f;
    float effectiveSuccessRate = 0.0f;
    float talicLossOnFailRate = 0.0f;
    float itemDestroyOnFailRate = 0.0f;
    float nextStatBonusValue = 0.0f;
    TalicCompatResult compatibility = TalicCompatResult::Compatible;
};

[[nodiscard]] EnhancementRiskPreview PreviewItemEnhancementRisk(const EnhancementPreviewInput& input,
                                                                const ItemTables* items = nullptr) noexcept;
} // namespace synaptix::data
