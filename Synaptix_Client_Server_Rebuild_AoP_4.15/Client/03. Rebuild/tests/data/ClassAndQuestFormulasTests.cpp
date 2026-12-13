#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "data/tables/ClassAndQuestFormulas.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
std::string LowerAscii(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::filesystem::path FindFile(const std::filesystem::path& folder, const std::string& name)
{
    std::error_code error;
    const std::string target = LowerAscii(name);
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && LowerAscii(it->path().filename().string()) == target)
        {
            return it->path();
        }
    }
    return {};
}

bool Near(float actual, float expected, float eps = 1e-4f) noexcept
{
    return std::fabs(actual - expected) <= eps;
}
} // namespace

SYN_TEST(ClassAndQuestFormulas, SyntheticBuffStackingExchangeAndUtsTax)
{
    // 1. Class grade level gates
    SYN_CHECK_EQ(RequiredLevelForClassGrade(0), static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(RequiredLevelForClassGrade(1), static_cast<std::uint8_t>(30));
    SYN_CHECK_EQ(RequiredLevelForClassGrade(2), static_cast<std::uint8_t>(40));

    // 2. Buff/Debuff stacking, deduplication, and incremental apply/remove (sub_4449F0..sub_4456F0)
    SkillForceEntry buffAtk;
    buffAtk.group = SkillForceGroup::Force;
    buffAtk.code = 0x1001u;
    buffAtk.effects[0].effectCode = 2; // Continuous
    buffAtk.effects[0].effectKind = 0; // Rate
    buffAtk.effects[0].levelFlags.fill(0); // Melee atk rate
    buffAtk.effects[0].levelValues = {0.05f, 0.08f, 0.10f, 0.12f, 0.15f, 0.18f, 0.25f};
    buffAtk.effects[1].effectCode = 3; // Continuous
    buffAtk.effects[1].effectKind = 1; // Flat
    buffAtk.effects[1].levelFlags.fill(4); // Accuracy
    buffAtk.effects[1].levelValues = {5.0f, 8.0f, 10.0f, 12.0f, 15.0f, 18.0f, 25.0f};

    SkillForceEntry buffAllAndStealth;
    buffAllAndStealth.group = SkillForceGroup::Skill;
    buffAllAndStealth.code = 0x2002u;
    buffAllAndStealth.effects[0].effectCode = 2;
    buffAllAndStealth.effects[0].effectKind = 0;
    buffAllAndStealth.effects[0].levelFlags.fill(0x20); // All-attack rate
    buffAllAndStealth.effects[0].levelValues.fill(0.10f);
    buffAllAndStealth.effects[1].effectCode = 2;
    buffAllAndStealth.effects[1].effectKind = 2; // Ref-counted state
    buffAllAndStealth.effects[1].levelFlags.fill(1); // Stealth state param

    // Duplicate buffAtk (Lv3 + Lv7 GM) must deduplicate and keep Lv7 GM (0.25f + 25.0f)
    const std::array<ActiveBuffInput, 3> stack = {
        ActiveBuffInput{&buffAtk, 3},
        ActiveBuffInput{&buffAtk, 7},
        ActiveBuffInput{&buffAllAndStealth, 1},
    };
    const StackedBuffStatDeltas deltas = EvaluateStackedBuffEffects(stack);
    SYN_CHECK_EQ(deltas.activeEffectCount, 2u);
    SYN_CHECK(Near(deltas.meleeAttackRate, 0.35f)); // 0.25 + 0.10
    SYN_CHECK(Near(deltas.rangeAttackRate, 0.10f));
    SYN_CHECK(Near(deltas.accuracyFlat, 25.0f));
    SYN_CHECK(deltas.HasState(1));
    SYN_CHECK(!deltas.HasState(0));

    // Incremental ref-counted state apply/remove parity
    StackedBuffStatDeltas state;
    ApplySkillForceBuffDelta(state, buffAllAndStealth, 1, true);
    ApplySkillForceBuffDelta(state, buffAllAndStealth, 1, true);
    SYN_CHECK_EQ(state.stateRefCounts[1], 2);
    ApplySkillForceBuffDelta(state, buffAllAndStealth, 1, false);
    SYN_CHECK(state.HasState(1));
    ApplySkillForceBuffDelta(state, buffAllAndStealth, 1, false);
    SYN_CHECK(!state.HasState(1));
    ApplySkillForceBuffDelta(state, buffAllAndStealth, 1, false); // Clamps at 0
    SYN_CHECK_EQ(state.stateRefCounts[1], 0);

    // 3. Currency Exchange quotes (sub_664CE0 / sub_665140)
    SYN_CHECK_EQ(ComputeMaxBuyableGold(210000ull, 1000u, 0.05f), 200ull);
    const CurrencyExchangeQuote buy = QuoteBuyGoldWithDalant(100ull, 1000u, 0.05f, 210000ull);
    SYN_CHECK(buy.valid);
    SYN_CHECK_EQ(buy.dalantAmount, 105000ull);
    SYN_CHECK_EQ(buy.taxOrCommissionDalant, 5000ull);
    SYN_CHECK_EQ(buy.maxBuyableGold, 200ull);

    const CurrencyExchangeQuote sell = QuoteSellGoldForDalant(100ull, 1000u, 0.05f);
    SYN_CHECK(sell.valid);
    SYN_CHECK_EQ(sell.dalantAmount, 95000ull);
    SYN_CHECK_EQ(sell.taxOrCommissionDalant, 5000ull);
    SYN_CHECK(!QuoteBuyGoldWithDalant(100ull, 0u, 0.05f).valid);

    // 4. Patriarch Tax Rate snapping [5..20] step 5 (sub_731790) & UTS Tax Breakdown
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(0), static_cast<std::uint8_t>(5));
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(7), static_cast<std::uint8_t>(5));
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(8), static_cast<std::uint8_t>(10));
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(12), static_cast<std::uint8_t>(10));
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(13), static_cast<std::uint8_t>(15));
    SYN_CHECK_EQ(ClampAndSnapPatriarchTaxPercent(25), static_cast<std::uint8_t>(20));

    const UtsTaxBreakdown uts = ComputeUtsTaxBreakdown(10000ull, 5u, 0.05f, 0.02f);
    SYN_CHECK(uts.valid);
    SYN_CHECK_EQ(uts.grossTotal, 50000ull);
    SYN_CHECK_EQ(uts.taxAmount, 2500ull);
    SYN_CHECK_EQ(uts.registrationFee, 1000ull);
    SYN_CHECK_EQ(uts.sellerNetProceeds, 46500ull);
    SYN_CHECK_EQ(uts.buyerTotalCost, 50000ull);
    SYN_CHECK(!ComputeUtsTaxBreakdown(0ull, 5u, 0.05f).valid);
    SYN_CHECK(!ComputeUtsTaxBreakdown((std::numeric_limits<std::uint64_t>::max)(), 2u, 0.05f).valid);
}

SYN_TEST(ClassAndQuestFormulas, LiveInstallClassTreeQuestsBuffsAndRewards)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    // 1. Live Character.edf B00 Class Progression Tree (165 classes, 115/115 links)
    const auto loadedChar = LoadCharacterTables(FindFile(dataTable, "Character.edf"),
                                                FindFile(enPh, "NDCharacter.edf"));
    SYN_REQUIRE(loadedChar);
    const CharacterTables& chars = loadedChar.Value()->table;
    SYN_REQUIRE(chars.ClassCount() >= 150);

    std::size_t totalChildLinks = 0;
    std::size_t resolvedChildLinks = 0;
    for (std::size_t i = 0; i < chars.ClassCount(); ++i)
    {
        for (const std::uint32_t childPackedId : chars.Class(i).childClassIds)
        {
            if (childPackedId != 0xFFFFFFFFu)
            {
                ++totalChildLinks;
                if (FindClassByPackedId(chars, childPackedId) != nullptr)
                {
                    ++resolvedChildLinks;
                }
            }
        }
    }
    SYN_CHECK(totalChildLinks >= 100u);
    SYN_CHECK_EQ(resolvedChildLinks, totalChildLinks);

    // Bellato Warrior (0: BWB0) -> Myrmidon (1: BWF1, Lv30) -> Berserker (3: BWS1, Lv40)
    const std::vector<const CharacterClassEntry*> bwb0Next = ListNextClasses(chars, 0u);
    SYN_CHECK_EQ(bwb0Next.size(), static_cast<std::size_t>(8));

    const ClassChangeValidation lv29Fail = ValidateClassChange(chars, 0u, 1u, 29);
    SYN_CHECK(!lv29Fail.valid && lv29Fail.levelTooLow);
    SYN_CHECK_EQ(lv29Fail.requiredLevel, static_cast<std::uint8_t>(30));

    const ClassChangeValidation firstOk = ValidateClassChange(chars, 0u, 1u, 30);
    SYN_CHECK(firstOk.valid);

    const ClassChangeValidation skipTierFail = ValidateClassChange(chars, 0u, 3u, 40);
    SYN_CHECK(!skipTierFail.valid && skipTierFail.invalidTransition);

    const ClassChangeValidation lv39Fail = ValidateClassChange(chars, 1u, 3u, 39);
    SYN_CHECK(!lv39Fail.valid && lv39Fail.levelTooLow);
    SYN_CHECK_EQ(lv39Fail.requiredLevel, static_cast<std::uint8_t>(40));

    const ClassChangeValidation secondOk = ValidateClassChange(chars, 1u, 3u, 40);
    SYN_CHECK(secondOk.valid);

    const ClassChangeValidation crossRaceFail = ValidateClassChange(chars, 0u, 61u, 40);
    SYN_CHECK(!crossRaceFail.valid && crossRaceFail.raceMismatch);

    // ClassInit validation
    SYN_CHECK(ValidateClassInit(chars, 0u, 100000ull).alreadyBaseClass);
    const ClassInitValidation initOk = ValidateClassInit(chars, 3u, 100000ull, 50000ull, true);
    SYN_CHECK(initOk.valid);
    SYN_CHECK_EQ(initOk.targetBaseClassCode, 0u);
    SYN_CHECK(ValidateClassInit(chars, 3u, 10000ull, 50000ull, true).insufficientFee);
    SYN_CHECK(ValidateClassInit(chars, 3u, 100000ull, 50000ull, false).missingResetItem);

    // 2. Live Quest.edf + NDQuest.edf + Item.edf + NDItem.edf: NPC Quest Giver, Prereqs & Rewards
    const auto loadedQuests = LoadQuestTables(FindFile(dataTable, "Quest.edf"), FindFile(enPh, "NDQuest.edf"));
    const auto loadedItems = LoadItemTables(FindFile(dataTable, "Item.edf"));
    const auto loadedItemNames = LoadItemNames(FindFile(enPh, "NDItem.edf"));
    SYN_REQUIRE(loadedQuests && loadedItems && loadedItemNames);
    const QuestTables& quests = loadedQuests.Value()->table;
    const ItemTables& items = loadedItems.Value()->tables;
    const ItemNames& itemNames = loadedItemNames.Value()->names;

    // NPC 0x3060 (Bellato): Lv50 eligible (48..56), Lv40 too low, Lv60 too high
    const std::vector<NpcQuestOffer> belOffers50 = FindQuestsForNpcGiver(quests, 0x3060u, 0, 50, {}, {}, true);
    SYN_REQUIRE(!belOffers50.empty());
    SYN_CHECK_EQ(belOffers50[0].questCode, 0x10304500u);
    SYN_CHECK(belOffers50[0].status.eligible);

    const std::vector<NpcQuestOffer> belOffers40 = FindQuestsForNpcGiver(quests, 0x3060u, 0, 40, {}, {}, false);
    SYN_REQUIRE(!belOffers40.empty());
    SYN_CHECK(!belOffers40[0].status.eligible && belOffers40[0].status.levelTooLow);

    const std::vector<NpcQuestOffer> belOffers60 = FindQuestsForNpcGiver(quests, 0x3060u, 0, 60, {}, {}, false);
    SYN_REQUIRE(!belOffers60.empty());
    SYN_CHECK(!belOffers60[0].status.eligible && belOffers60[0].status.levelTooHigh);

    // Cora NPC 0x4060 & Accretia NPC 0x5060
    const std::vector<NpcQuestOffer> coraOffers = FindQuestsForNpcGiver(quests, 0x4060u, 1, 50, {}, {}, true);
    SYN_CHECK(!coraOffers.empty());
    const std::vector<NpcQuestOffer> accOffers = FindQuestsForNpcGiver(quests, 0x5060u, 2, 50, {}, {}, true);
    SYN_CHECK(!accOffers.empty());

    // Prerequisite gates: completed, active, prev-quest
    const std::uint32_t qCode0 = quests.Entry(0).questCode;
    const std::uint32_t qCode1 = quests.Entry(1).questCode;
    const std::array<std::uint32_t, 1> completed = {qCode0};
    const std::array<std::uint32_t, 1> active = {qCode1};
    SYN_CHECK(EvaluateQuestPrerequisites(quests, qCode0, 0, 10, completed).alreadyCompleted);
    SYN_CHECK(EvaluateQuestPrerequisites(quests, qCode1, 0, 10, {}, active).alreadyActive);
    SYN_CHECK(EvaluateQuestPrerequisites(quests, qCode1, 0, 10, {}, {}, qCode0).missingPreviousQuest);
    SYN_CHECK(EvaluateQuestPrerequisites(quests, qCode1, 0, 10, completed, {}, qCode0).eligible);

    // Quest reward resolution (Quest[1]: exp=158, dalant=1558, reward item table 7)
    const ResolvedQuestRewards rewards = ResolveQuestRewards(quests, qCode1, items, &itemNames);
    SYN_REQUIRE(rewards.valid);
    SYN_CHECK(rewards.exp > 0.0 && rewards.dalant > 0u);
    SYN_REQUIRE(!rewards.items.empty());
    SYN_CHECK(rewards.items[0].resolved);
    SYN_CHECK(!rewards.items[0].name.empty());

    // 3. Live SkillForce.edf continuous buff stacking & symmetric removal
    const auto loadedSf = LoadSkillForceTables(FindFile(dataTable, "SkillForce.edf"),
                                               FindFile(enPh, "NDSkillForce.edf"));
    SYN_REQUIRE(loadedSf);
    const SkillForceTables& sf = loadedSf.Value()->table;
    std::vector<ActiveBuffInput> liveBuffs;
    for (std::size_t i = 0; i < sf.Count() && liveBuffs.size() < 4; ++i)
    {
        const SkillForceEntry& e = sf.Entry(i);
        bool hasContinuous = false;
        for (const SkillForceEffectSlot& slot : e.effects)
        {
            if ((slot.effectCode == 2 || slot.effectCode == 3) && slot.effectKind <= 2 &&
                slot.levelFlags[6] < kMaxBuffParamSlots)
            {
                hasContinuous = true;
                break;
            }
        }
        if (hasContinuous)
        {
            liveBuffs.push_back(ActiveBuffInput{&e, 7});
        }
    }
    SYN_REQUIRE(liveBuffs.size() >= 2u);
    StackedBuffStatDeltas liveStacked = EvaluateStackedBuffEffects(liveBuffs);
    SYN_CHECK_EQ(liveStacked.activeEffectCount, static_cast<std::uint32_t>(liveBuffs.size()));

    for (const ActiveBuffInput& b : liveBuffs)
    {
        ApplySkillForceBuffDelta(liveStacked, *b.entry, b.masteryLevel, false);
    }
    SYN_CHECK_EQ(liveStacked.activeEffectCount, 0u);
    SYN_CHECK(Near(liveStacked.meleeAttackRate, 0.0f));
    SYN_CHECK(Near(liveStacked.defenseRate, 0.0f));
}
