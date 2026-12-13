#pragma once

#include "data/GameTables.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"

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
// 1. Class Progression Tree, ClassChange (Lv30/40) & ClassInit Validation
// Verified 1:1 against Character.edf B00 (165 rows, 115/115 child links) & RF_Online_415.
// ============================================================================
inline constexpr std::uint8_t kClassChangeFirstLevel = 30;
inline constexpr std::uint8_t kClassChangeSecondLevel = 40;
inline constexpr std::uint8_t kMaxClassGrade = 2; // 0=Base, 1=1st Class (Lv30+), 2=2nd Class (Lv40+)

struct ClassChangeValidation
{
    bool valid = false;
    bool unknownCurrentClass = false;
    bool unknownTargetClass = false;
    bool raceMismatch = false;
    bool levelTooLow = false;
    bool invalidTransition = false;
    std::uint8_t requiredLevel = 0;
    std::uint8_t targetGrade = 0;
};

struct ClassInitValidation
{
    bool valid = false;
    bool unknownCurrentClass = false;
    bool alreadyBaseClass = false;
    bool insufficientFee = false;
    bool missingResetItem = false;
    std::uint32_t targetBaseClassCode = 0xFFFFFFFFu;
    std::string_view targetBaseClassName;
};

[[nodiscard]] std::uint8_t RequiredLevelForClassGrade(std::uint8_t classGrade) noexcept;
[[nodiscard]] const CharacterClassEntry* FindClassByPackedId(const CharacterTables& chars,
                                                             std::uint32_t packedClassId) noexcept;
[[nodiscard]] std::vector<const CharacterClassEntry*> ListNextClasses(const CharacterTables& chars,
                                                                      std::uint32_t currentClassCode);
[[nodiscard]] const CharacterClassEntry* FindBaseClassFor(const CharacterTables& chars,
                                                          const CharacterClassEntry& entry) noexcept;
[[nodiscard]] ClassChangeValidation ValidateClassChange(const CharacterTables& chars, std::uint32_t currentClassCode,
                                                        std::uint32_t targetClassCode,
                                                        std::uint8_t playerLevel) noexcept;
[[nodiscard]] ClassInitValidation ValidateClassInit(const CharacterTables& chars, std::uint32_t currentClassCode,
                                                    std::uint64_t playerMoney, std::uint64_t resetFee = 0,
                                                    bool hasResetItem = true) noexcept;

// ============================================================================
// 2. Quest Prerequisite Evaluator, NPC Quest Giver Filter & Reward Resolver
// Verified 1:1 against Quest.edf B00..B11 (207/207 B01 NPC storeCodes match Store.edf).
// ============================================================================
struct QuestPrerequisiteResult
{
    bool eligible = false;
    bool unknownQuest = false;
    bool alreadyCompleted = false;
    bool alreadyActive = false;
    bool raceMismatch = false;
    bool levelTooLow = false;
    bool levelTooHigh = false;
    bool missingPreviousQuest = false;
    std::uint8_t requiredMinLevel = 0;
    std::uint8_t requiredMaxLevel = 0;
    std::uint32_t missingPrevQuestCode = 0xFFFFFFFFu;
};

struct NpcQuestOffer
{
    std::uint32_t npcStoreCode = 0;
    std::uint32_t questCode = 0;
    std::size_t questIndex = 0;
    std::uint8_t minLevel = 0;
    std::uint8_t maxLevel = 0;
    std::string_view title;
    QuestPrerequisiteResult status{};
};

struct ResolvedQuestRewardItem
{
    std::uint32_t tableCode = 0;
    std::uint32_t itemCode = 0;
    std::uint32_t rowIndex = 0xFFFFFFFFu;
    std::uint32_t count = 0;
    std::uint32_t iconIndex = 0;
    std::uint32_t modelCode = 0;
    std::string_view name;
    bool resolved = false;
};

struct ResolvedQuestRewards
{
    bool valid = false;
    std::uint32_t questCode = 0;
    double exp = 0.0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::uint32_t contribution = 0;
    std::uint32_t pvpPoints = 0;
    std::vector<ResolvedQuestRewardItem> items;
};

[[nodiscard]] QuestPrerequisiteResult EvaluateQuestPrerequisites(
    const QuestTables& quests, std::uint32_t questCode, std::uint8_t playerRace, std::uint8_t playerLevel,
    std::span<const std::uint32_t> completedQuestCodes, std::span<const std::uint32_t> activeQuestCodes = {},
    std::uint32_t requiredPrevQuestCode = 0xFFFFFFFFu, std::uint8_t eventMinLevel = 0,
    std::uint8_t eventMaxLevel = 0) noexcept;

[[nodiscard]] std::vector<NpcQuestOffer> FindQuestsForNpcGiver(
    const QuestTables& quests, std::uint32_t npcStoreCode, std::uint8_t playerRace, std::uint8_t playerLevel,
    std::span<const std::uint32_t> completedQuestCodes = {}, std::span<const std::uint32_t> activeQuestCodes = {},
    bool eligibleOnly = false);

[[nodiscard]] ResolvedQuestRewards ResolveQuestRewards(const QuestTables& quests, std::uint32_t questCode,
                                                       const ItemTables& items,
                                                       const ItemNames* itemNames = nullptr);

// ============================================================================
// 3. Buff / Debuff Stacking & Stat Delta Evaluator
// Verified 1:1 against RF_Online_415 sub_4449F0, sub_444C60, sub_444CE0, sub_445090, sub_4456F0.
// ============================================================================
inline constexpr std::size_t kMaxBuffParamSlots = 72;

struct ActiveBuffInput
{
    const SkillForceEntry* entry = nullptr;
    std::uint8_t masteryLevel = 1; // Clamped 1..7 (7 = GM)
};

struct StackedBuffStatDeltas
{
    // Continuous Rate multipliers (effectKind == 0, sub_444CE0): additive ratios (0.10f = +10%).
    std::array<float, kMaxBuffParamSlots> rateByParam{};
    // Continuous Flat deltas (effectKind == 1, sub_445090): additive flat values.
    std::array<float, kMaxBuffParamSlots> flatByParam{};
    // Continuous State flags (effectKind == 2, sub_4456F0): reference-counted active states.
    std::array<std::int32_t, kMaxBuffParamSlots> stateRefCounts{};

    // Named summary rollups matching sub_444CE0 / sub_445090 / sub_4456F0 slots:
    float meleeAttackRate = 0.0f;    // rate param 0 + 0x20
    float rangeAttackRate = 0.0f;    // rate param 1 + 0x20
    float forceAttackRate = 0.0f;    // rate param 2 + 0x20
    float defenseRate = 0.0f;        // rate param 6 + 0x21
    float maxHpRate = 0.0f;          // rate param 0x15 + 0x3E
    float maxFpRate = 0.0f;          // rate param 0x17
    float maxSpRate = 0.0f;          // rate param 0x18
    float accuracyFlat = 0.0f;       // flat param 4
    float dodgeFlat = 0.0f;          // flat param 5
    float moveSpeedFlat = 0.0f;      // flat param 0x14
    float attackDelayFlat = 0.0f;    // flat param 0x1A
    float allElemResistFlat = 0.0f;  // flat param 0x0C
    std::uint32_t activeEffectCount = 0;

    [[nodiscard]] bool HasState(std::uint8_t stateParam) const noexcept
    {
        return stateParam < kMaxBuffParamSlots && stateRefCounts[stateParam] > 0;
    }
};

void ApplySkillForceBuffDelta(StackedBuffStatDeltas& state, const SkillForceEntry& entry, std::uint8_t masteryLevel,
                              bool apply) noexcept;
[[nodiscard]] StackedBuffStatDeltas EvaluateStackedBuffEffects(std::span<const ActiveBuffInput> activeBuffs);

// ============================================================================
// 4. Currency Exchange Rate & UTS / Patriarch Tax-Rate Calculation Helpers
// Verified 1:1 against CGUIExchangeWindow (sub_664CE0, sub_665140) & PatriarchTaxRateAdjustment (sub_731790).
// ============================================================================
inline constexpr std::uint8_t kMinRaceTaxPercent = 5;
inline constexpr std::uint8_t kMaxRaceTaxPercent = 20;
inline constexpr std::uint8_t kRaceTaxStepPercent = 5;

struct CurrencyExchangeQuote
{
    bool valid = false;
    std::uint64_t goldAmount = 0;
    std::uint64_t dalantAmount = 0;
    std::uint64_t taxOrCommissionDalant = 0;
    std::uint64_t maxBuyableGold = 0;
};

struct UtsTaxBreakdown
{
    bool valid = false;
    std::uint64_t grossTotal = 0;
    std::uint64_t taxAmount = 0;
    std::uint64_t registrationFee = 0;
    std::uint64_t sellerNetProceeds = 0;
    std::uint64_t buyerTotalCost = 0;
};

[[nodiscard]] std::uint64_t ComputeMaxBuyableGold(std::uint64_t playerDalant, std::uint32_t exchangeRate,
                                                  float commissionRate) noexcept;
[[nodiscard]] CurrencyExchangeQuote QuoteBuyGoldWithDalant(std::uint64_t goldAmount, std::uint32_t exchangeRate,
                                                           float commissionRate,
                                                           std::uint64_t playerDalant = 0) noexcept;
[[nodiscard]] CurrencyExchangeQuote QuoteSellGoldForDalant(std::uint64_t goldAmount, std::uint32_t exchangeRate,
                                                           float commissionRate) noexcept;
[[nodiscard]] std::uint8_t ClampAndSnapPatriarchTaxPercent(std::uint32_t rawPercent) noexcept;
[[nodiscard]] UtsTaxBreakdown ComputeUtsTaxBreakdown(std::uint64_t unitPrice, std::uint32_t quantity, float taxRate,
                                                     float registrationFeeRate = 0.0f) noexcept;
} // namespace synaptix::data
