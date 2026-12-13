#include "data/tables/ClassAndQuestFormulas.h"

#include "data/tables/GameplayFormulas.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace synaptix::data
{
namespace
{
constexpr std::uint32_t kInvalidId = 0xFFFFFFFFu;
constexpr double kExchangeScale = 1000000.0;
constexpr std::uint64_t kExchangeScaleInt = 1000000ull;

bool ContainsCode(std::span<const std::uint32_t> list, std::uint32_t code) noexcept
{
    for (const std::uint32_t v : list)
    {
        if (v == code)
        {
            return true;
        }
    }
    return false;
}

bool QuestAllowedForRace(const QuestTables& quests, const QuestEntry& entry, std::uint8_t playerRace) noexcept
{
    if (playerRace >= 3)
    {
        return false;
    }
    if (entry.race <= 2 && entry.race != playerRace)
    {
        return false;
    }
    // Also honor Quest.edf B09..B11 race quest order membership if quest belongs exclusively to another race's order.
    bool inOwnOrder = false;
    bool inOtherOrder = false;
    for (std::size_t r = 0; r < kQuestRaceOrderBlocks; ++r)
    {
        const std::span<const std::uint32_t> order = quests.RaceQuestOrder(r);
        if (ContainsCode(order, entry.id))
        {
            if (r == playerRace)
            {
                inOwnOrder = true;
            }
            else
            {
                inOtherOrder = true;
            }
        }
    }
    if (inOtherOrder && !inOwnOrder)
    {
        return false;
    }
    return true;
}

void UpdateRollupSummaries(StackedBuffStatDeltas& state) noexcept
{
    const float allAtk = state.rateByParam[0x20];
    state.meleeAttackRate = state.rateByParam[0] + allAtk;
    state.rangeAttackRate = state.rateByParam[1] + allAtk;
    state.forceAttackRate = state.rateByParam[2] + allAtk;
    state.defenseRate = state.rateByParam[6] + state.rateByParam[0x21];
    state.maxHpRate = state.rateByParam[0x15] + state.rateByParam[0x3E];
    state.maxFpRate = state.rateByParam[0x17];
    state.maxSpRate = state.rateByParam[0x18];
    state.accuracyFlat = state.flatByParam[4];
    state.dodgeFlat = state.flatByParam[5];
    state.moveSpeedFlat = state.flatByParam[0x14];
    state.attackDelayFlat = state.flatByParam[0x1A];
    state.allElemResistFlat = state.flatByParam[0x0C];
}
} // namespace

// ============================================================================
// 1. Class Progression Tree, ClassChange & ClassInit Validation
// ============================================================================
std::uint8_t RequiredLevelForClassGrade(std::uint8_t classGrade) noexcept
{
    if (classGrade == 1)
    {
        return kClassChangeFirstLevel;
    }
    if (classGrade == 2)
    {
        return kClassChangeSecondLevel;
    }
    return 1;
}

const CharacterClassEntry* FindClassByPackedId(const CharacterTables& chars, std::uint32_t packedClassId) noexcept
{
    if (packedClassId == kInvalidId)
    {
        return nullptr;
    }
    const std::size_t count = chars.ClassCount();
    for (std::size_t i = 0; i < count; ++i)
    {
        const CharacterClassEntry& entry = chars.Class(i);
        if (entry.icon == packedClassId)
        {
            return &entry;
        }
    }
    return nullptr;
}

std::vector<const CharacterClassEntry*> ListNextClasses(const CharacterTables& chars, std::uint32_t currentClassCode)
{
    std::vector<const CharacterClassEntry*> next;
    const std::optional<std::size_t> idx = chars.FindClassByNumericCode(currentClassCode);
    if (!idx.has_value())
    {
        return next;
    }
    const CharacterClassEntry& cur = chars.Class(*idx);
    for (const std::uint32_t childPackedId : cur.childClassIds)
    {
        if (childPackedId == kInvalidId)
        {
            continue;
        }
        if (const CharacterClassEntry* child = FindClassByPackedId(chars, childPackedId); child != nullptr)
        {
            next.push_back(child);
        }
    }
    return next;
}

const CharacterClassEntry* FindBaseClassFor(const CharacterTables& chars, const CharacterClassEntry& entry) noexcept
{
    if (entry.classGrade == 0)
    {
        return &entry;
    }
    const std::size_t count = chars.ClassCount();
    for (std::size_t i = 0; i < count; ++i)
    {
        const CharacterClassEntry& candidate = chars.Class(i);
        if (candidate.classGrade == 0 && candidate.race == entry.race &&
            candidate.baseClassType == entry.baseClassType)
        {
            return &candidate;
        }
    }
    return nullptr;
}

ClassChangeValidation ValidateClassChange(const CharacterTables& chars, std::uint32_t currentClassCode,
                                          std::uint32_t targetClassCode, std::uint8_t playerLevel) noexcept
{
    ClassChangeValidation res;
    const std::optional<std::size_t> curIdx = chars.FindClassByNumericCode(currentClassCode);
    if (!curIdx.has_value())
    {
        res.unknownCurrentClass = true;
        return res;
    }
    const std::optional<std::size_t> dstIdx = chars.FindClassByNumericCode(targetClassCode);
    if (!dstIdx.has_value())
    {
        res.unknownTargetClass = true;
        return res;
    }

    const CharacterClassEntry& cur = chars.Class(*curIdx);
    const CharacterClassEntry& dst = chars.Class(*dstIdx);
    res.targetGrade = dst.classGrade;
    res.requiredLevel = RequiredLevelForClassGrade(dst.classGrade);

    if (cur.race != 0xFF && dst.race != 0xFF && cur.race != dst.race)
    {
        res.raceMismatch = true;
        return res;
    }

    if (cur.classGrade >= kMaxClassGrade || dst.classGrade != static_cast<std::uint8_t>(cur.classGrade + 1u))
    {
        res.invalidTransition = true;
        return res;
    }

    bool linked = false;
    for (const std::uint32_t childPackedId : cur.childClassIds)
    {
        if (childPackedId != kInvalidId && childPackedId == dst.icon)
        {
            linked = true;
            break;
        }
    }
    if (!linked)
    {
        res.invalidTransition = true;
        return res;
    }

    if (playerLevel < res.requiredLevel)
    {
        res.levelTooLow = true;
        return res;
    }

    res.valid = true;
    return res;
}

ClassInitValidation ValidateClassInit(const CharacterTables& chars, std::uint32_t currentClassCode,
                                      std::uint64_t playerMoney, std::uint64_t resetFee, bool hasResetItem) noexcept
{
    ClassInitValidation res;
    const std::optional<std::size_t> curIdx = chars.FindClassByNumericCode(currentClassCode);
    if (!curIdx.has_value())
    {
        res.unknownCurrentClass = true;
        return res;
    }
    const CharacterClassEntry& cur = chars.Class(*curIdx);
    if (cur.classGrade == 0)
    {
        res.alreadyBaseClass = true;
        return res;
    }
    const CharacterClassEntry* base = FindBaseClassFor(chars, cur);
    if (base == nullptr)
    {
        res.unknownCurrentClass = true;
        return res;
    }
    res.targetBaseClassCode = base->code;
    res.targetBaseClassName = base->name;

    if (!hasResetItem)
    {
        res.missingResetItem = true;
        return res;
    }
    if (playerMoney < resetFee)
    {
        res.insufficientFee = true;
        return res;
    }

    res.valid = true;
    return res;
}

// ============================================================================
// 2. Quest Prerequisite Evaluator, NPC Quest Giver Filter & Reward Resolver
// ============================================================================
QuestPrerequisiteResult EvaluateQuestPrerequisites(const QuestTables& quests, std::uint32_t questCode,
                                                   std::uint8_t playerRace, std::uint8_t playerLevel,
                                                   std::span<const std::uint32_t> completedQuestCodes,
                                                   std::span<const std::uint32_t> activeQuestCodes,
                                                   std::uint32_t requiredPrevQuestCode, std::uint8_t eventMinLevel,
                                                   std::uint8_t eventMaxLevel) noexcept
{
    QuestPrerequisiteResult res;
    const std::optional<std::size_t> qIdx = quests.FindByCode(questCode);
    if (!qIdx.has_value())
    {
        res.unknownQuest = true;
        return res;
    }
    const QuestEntry& entry = quests.Entry(*qIdx);
    res.requiredMinLevel = (std::max)(entry.limitLevel, eventMinLevel);
    res.requiredMaxLevel = eventMaxLevel;

    if (ContainsCode(completedQuestCodes, questCode))
    {
        res.alreadyCompleted = true;
        return res;
    }
    if (ContainsCode(activeQuestCodes, questCode))
    {
        res.alreadyActive = true;
        return res;
    }
    if (!QuestAllowedForRace(quests, entry, playerRace))
    {
        res.raceMismatch = true;
        return res;
    }
    if (res.requiredMinLevel > 0 && playerLevel < res.requiredMinLevel)
    {
        res.levelTooLow = true;
        return res;
    }
    if (res.requiredMaxLevel > 0 && playerLevel > res.requiredMaxLevel)
    {
        res.levelTooHigh = true;
        return res;
    }
    if (requiredPrevQuestCode != kInvalidId && !ContainsCode(completedQuestCodes, requiredPrevQuestCode))
    {
        res.missingPreviousQuest = true;
        res.missingPrevQuestCode = requiredPrevQuestCode;
        return res;
    }

    res.eligible = true;
    return res;
}

std::vector<NpcQuestOffer> FindQuestsForNpcGiver(const QuestTables& quests, std::uint32_t npcStoreCode,
                                                 std::uint8_t playerRace, std::uint8_t playerLevel,
                                                 std::span<const std::uint32_t> completedQuestCodes,
                                                 std::span<const std::uint32_t> activeQuestCodes, bool eligibleOnly)
{
    std::vector<NpcQuestOffer> offers;
    if (playerRace >= 3)
    {
        return offers;
    }

    // Quest.edf B01 holds NPC talk quest events (207/207 match Store.edf::storeCode).
    const std::size_t eventCount = quests.EventCount(1);
    for (std::size_t i = 0; i < eventCount; ++i)
    {
        const QuestEventEntry& ev = quests.Event(1, i);
        if (ev.eventCode != npcStoreCode)
        {
            continue;
        }
        const std::uint32_t qCode = ev.raceQuestCodes[playerRace];
        if (qCode == 0 || qCode == kInvalidId)
        {
            continue;
        }
        const std::optional<std::size_t> qIdx = quests.FindByCode(qCode);
        if (!qIdx.has_value())
        {
            continue;
        }

        const std::uint8_t minLvl = ev.raceMinLevels[playerRace];
        const std::uint8_t maxLvl = ev.raceMaxLevels[playerRace];
        const QuestPrerequisiteResult status = EvaluateQuestPrerequisites(
            quests, qCode, playerRace, playerLevel, completedQuestCodes, activeQuestCodes, kInvalidId, minLvl, maxLvl);
        if (eligibleOnly && !status.eligible)
        {
            continue;
        }

        NpcQuestOffer offer;
        offer.npcStoreCode = npcStoreCode;
        offer.questCode = qCode;
        offer.questIndex = *qIdx;
        offer.minLevel = minLvl;
        offer.maxLevel = maxLvl;
        offer.title = quests.Entry(*qIdx).title;
        offer.status = status;
        offers.push_back(offer);
    }
    return offers;
}

ResolvedQuestRewards ResolveQuestRewards(const QuestTables& quests, std::uint32_t questCode, const ItemTables& items,
                                         const ItemNames* itemNames)
{
    ResolvedQuestRewards res;
    const std::optional<std::size_t> qIdx = quests.FindByCode(questCode);
    if (!qIdx.has_value())
    {
        return res;
    }

    const QuestEntry& entry = quests.Entry(*qIdx);
    res.valid = true;
    res.questCode = entry.questCode;
    res.exp = entry.rewardExp;
    res.dalant = entry.rewardDalant;
    res.gold = entry.rewardGold;
    res.contribution = entry.rewardContribution;
    res.pvpPoints = entry.rewardPvp;

    for (const QuestRewardItem& reward : entry.rewardItems)
    {
        if (!reward.Valid())
        {
            continue;
        }
        ResolvedQuestRewardItem out;
        out.tableCode = reward.tableCode;
        out.itemCode = reward.itemCode;
        out.count = reward.count;
        if (const std::optional<std::uint32_t> row = items.FindRowByCode(reward.tableCode, reward.itemCode);
            row.has_value())
        {
            const ItemBaseInfo info = items.ReadItemInfo(reward.tableCode, *row);
            out.rowIndex = *row;
            out.iconIndex = info.iconIndex;
            out.modelCode = info.modelCode;
            out.resolved = info.valid;
            if (itemNames != nullptr)
            {
                out.name = itemNames->Name(reward.tableCode, *row);
            }
        }
        res.items.push_back(out);
    }
    return res;
}

// ============================================================================
// 3. Buff / Debuff Stacking & Stat Delta Evaluator (sub_4449F0..sub_4456F0)
// ============================================================================
void ApplySkillForceBuffDelta(StackedBuffStatDeltas& state, const SkillForceEntry& entry, std::uint8_t masteryLevel,
                              bool apply) noexcept
{
    const std::uint8_t lvl = ClampSkillForceMastery(masteryLevel, 0);
    const std::size_t lvlIdx = static_cast<std::size_t>(lvl - 1u);
    const float sign = apply ? 1.0f : -1.0f;
    const std::int32_t refDelta = apply ? 1 : -1;

    bool appliedAny = false;
    for (std::size_t s = 0; s < kSkillForceEffectSlotCount; ++s)
    {
        const SkillForceEffectSlot& slot = entry.effects[s];
        // RF_Online_415 sub_4449F0: effectCode 2 or 3 are continuous buff/debuff modifiers.
        if (slot.effectCode != 2 && slot.effectCode != 3)
        {
            continue;
        }
        const std::uint8_t paramId = slot.levelFlags[lvlIdx];
        if (paramId >= kMaxBuffParamSlots)
        {
            continue;
        }
        const float value = slot.levelValues[lvlIdx];
        switch (slot.effectKind)
        {
        case 0: // Rate (sub_444CE0)
            state.rateByParam[paramId] += sign * value;
            appliedAny = true;
            break;
        case 1: // Flat/Plus (sub_445090)
            state.flatByParam[paramId] += sign * value;
            appliedAny = true;
            break;
        case 2: // Ref-counted State flag (sub_4456F0)
            state.stateRefCounts[paramId] += refDelta;
            if (state.stateRefCounts[paramId] < 0)
            {
                state.stateRefCounts[paramId] = 0;
            }
            appliedAny = true;
            break;
        default:
            break;
        }
    }

    if (appliedAny)
    {
        if (apply)
        {
            ++state.activeEffectCount;
        }
        else if (state.activeEffectCount > 0)
        {
            --state.activeEffectCount;
        }
    }
    UpdateRollupSummaries(state);
}

StackedBuffStatDeltas EvaluateStackedBuffEffects(std::span<const ActiveBuffInput> activeBuffs)
{
    // Deduplicate identical (group, code) buffs, keeping the highest mastery level (no self-stacking).
    std::unordered_map<std::uint64_t, ActiveBuffInput> deduped;
    deduped.reserve(activeBuffs.size());
    for (const ActiveBuffInput& input : activeBuffs)
    {
        if (input.entry == nullptr)
        {
            continue;
        }
        const std::uint64_t key =
            (static_cast<std::uint64_t>(static_cast<std::uint8_t>(input.entry->group)) << 32) | input.entry->code;
        const std::uint8_t clampedLvl = ClampSkillForceMastery(input.masteryLevel, 0);
        auto it = deduped.find(key);
        if (it == deduped.end())
        {
            deduped.emplace(key, ActiveBuffInput{input.entry, clampedLvl});
        }
        else if (clampedLvl > it->second.masteryLevel)
        {
            it->second.masteryLevel = clampedLvl;
        }
    }

    StackedBuffStatDeltas state;
    for (const auto& [key, buff] : deduped)
    {
        (void)key;
        ApplySkillForceBuffDelta(state, *buff.entry, buff.masteryLevel, true);
    }
    return state;
}

// ============================================================================
// 4. Currency Exchange Rate & UTS / Patriarch Tax-Rate Calculation Helpers
// ============================================================================
namespace
{
std::uint64_t RateToMicroUnits(float rate) noexcept
{
    const double clamped = std::clamp(static_cast<double>(rate), 0.0, 0.99);
    return static_cast<std::uint64_t>(std::llround(clamped * kExchangeScale));
}

std::uint64_t MultiplyByMicroUnits(std::uint64_t amount, std::uint64_t microUnits) noexcept
{
    if (amount == 0 || microUnits == 0)
    {
        return 0;
    }
    if (amount <= (std::numeric_limits<std::uint64_t>::max)() / microUnits)
    {
        return (amount * microUnits) / kExchangeScaleInt;
    }
    const double scaled = static_cast<double>(amount) * (static_cast<double>(microUnits) / kExchangeScale);
    return static_cast<std::uint64_t>(std::floor(scaled));
}
} // namespace

std::uint64_t ComputeMaxBuyableGold(std::uint64_t playerDalant, std::uint32_t exchangeRate,
                                    float commissionRate) noexcept
{
    if (exchangeRate == 0 || playerDalant == 0)
    {
        return 0;
    }
    const std::uint64_t factor = kExchangeScaleInt + RateToMicroUnits(commissionRate);
    const std::uint64_t rate64 = static_cast<std::uint64_t>(exchangeRate);
    if (playerDalant <= (std::numeric_limits<std::uint64_t>::max)() / kExchangeScaleInt &&
        rate64 <= (std::numeric_limits<std::uint64_t>::max)() / factor)
    {
        return (playerDalant * kExchangeScaleInt) / (rate64 * factor); // Exact integer sub_664CE0
    }
    const double denom = static_cast<double>(exchangeRate) * (static_cast<double>(factor) / kExchangeScale);
    return denom > 0.0 ? static_cast<std::uint64_t>(static_cast<double>(playerDalant) / denom) : 0;
}

CurrencyExchangeQuote QuoteBuyGoldWithDalant(std::uint64_t goldAmount, std::uint32_t exchangeRate,
                                             float commissionRate, std::uint64_t playerDalant) noexcept
{
    CurrencyExchangeQuote quote;
    if (exchangeRate == 0)
    {
        return quote;
    }
    const std::uint64_t factor = kExchangeScaleInt + RateToMicroUnits(commissionRate);
    const std::uint64_t baseDalant = goldAmount * static_cast<std::uint64_t>(exchangeRate);
    // Exact native sub_665140 integer formula (L452256): (gold * rate * ((1 + comm) * 1e6)) / 1e6
    const std::uint64_t totalDalant = MultiplyByMicroUnits(baseDalant, factor);

    quote.valid = goldAmount > 0;
    quote.goldAmount = goldAmount;
    quote.dalantAmount = totalDalant;
    quote.taxOrCommissionDalant = totalDalant >= baseDalant ? (totalDalant - baseDalant) : 0;
    quote.maxBuyableGold = ComputeMaxBuyableGold(playerDalant, exchangeRate, commissionRate);
    return quote;
}

CurrencyExchangeQuote QuoteSellGoldForDalant(std::uint64_t goldAmount, std::uint32_t exchangeRate,
                                             float commissionRate) noexcept
{
    CurrencyExchangeQuote quote;
    if (exchangeRate == 0)
    {
        return quote;
    }
    const std::uint64_t commMicro = RateToMicroUnits(commissionRate);
    const std::uint64_t factor = kExchangeScaleInt >= commMicro ? (kExchangeScaleInt - commMicro) : 0;
    const std::uint64_t baseDalant = goldAmount * static_cast<std::uint64_t>(exchangeRate);
    // Exact native sub_665140 integer formula (L452245): (gold * rate * ((1 - comm) * 1e6)) / 1e6
    const std::uint64_t proceedsDalant = MultiplyByMicroUnits(baseDalant, factor);

    quote.valid = goldAmount > 0;
    quote.goldAmount = goldAmount;
    quote.dalantAmount = proceedsDalant;
    quote.taxOrCommissionDalant = baseDalant >= proceedsDalant ? (baseDalant - proceedsDalant) : 0;
    return quote;
}

std::uint8_t ClampAndSnapPatriarchTaxPercent(std::uint32_t rawPercent) noexcept
{
    // RF_Online_415 PatriarchTaxRateAdjustmentContainer (sub_731790 L538351/538475): range [5..20], step 5.
    const std::uint32_t clamped = std::clamp<std::uint32_t>(rawPercent, kMinRaceTaxPercent, kMaxRaceTaxPercent);
    const std::uint32_t rem = clamped % kRaceTaxStepPercent;
    if (rem == 0)
    {
        return static_cast<std::uint8_t>(clamped);
    }
    const std::uint32_t snapped = (rem <= 2u) ? (clamped - rem) : (clamped + (kRaceTaxStepPercent - rem));
    return static_cast<std::uint8_t>(std::clamp<std::uint32_t>(snapped, kMinRaceTaxPercent, kMaxRaceTaxPercent));
}

UtsTaxBreakdown ComputeUtsTaxBreakdown(std::uint64_t unitPrice, std::uint32_t quantity, float taxRate,
                                       float registrationFeeRate) noexcept
{
    UtsTaxBreakdown out;
    if (unitPrice == 0 || quantity == 0)
    {
        return out;
    }
    if (unitPrice > (std::numeric_limits<std::uint64_t>::max)() / static_cast<std::uint64_t>(quantity))
    {
        return out;
    }

    const std::uint64_t gross = unitPrice * static_cast<std::uint64_t>(quantity);
    const std::uint64_t tax = MultiplyByMicroUnits(gross, RateToMicroUnits(taxRate));
    const std::uint64_t regFee = MultiplyByMicroUnits(gross, RateToMicroUnits(registrationFeeRate));
    const std::uint64_t totalDeduct = tax + regFee;

    out.valid = true;
    out.grossTotal = gross;
    out.taxAmount = tax;
    out.registrationFee = regFee;
    out.sellerNetProceeds = gross >= totalDeduct ? (gross - totalDeduct) : 0;
    out.buyerTotalCost = gross;
    return out;
}
} // namespace synaptix::data
