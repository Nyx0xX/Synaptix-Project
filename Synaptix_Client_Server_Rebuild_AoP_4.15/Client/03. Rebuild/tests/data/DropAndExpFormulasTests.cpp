#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/DropAndExpFormulas.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>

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

SYN_TEST(DropAndExpFormulas, SyntheticExpPtPartyPvpAndUpgradeRisk)
{
    // 1. Fallback EXP curve monotonicity & level progress
    const double lv1Exp = LookupRequiredExpForLevel(1, 0);
    const double lv30Exp = LookupRequiredExpForLevel(30, 0);
    SYN_CHECK(lv1Exp > 0.0 && lv30Exp > lv1Exp * 100.0);

    const LevelUpExpInfo half = ComputeLevelUpProgress(10, 0, LookupRequiredExpForLevel(10, 0) * 0.5);
    SYN_CHECK(half.usedFallbackCurve && !half.isMaxLevel);
    SYN_CHECK(Near(half.progressPercent, 50.0f, 0.05f));
    SYN_CHECK(ComputeLevelUpProgress(kMaxCharacterLevel, 0, 0.0).isMaxLevel);

    // 2. Fallback PT caps by class & level
    const CharacterPtCaps war50 = LookupPtCaps(0, 50);
    const CharacterPtCaps rng50 = LookupPtCaps(1, 50);
    const CharacterPtCaps spec1 = LookupPtCaps(3, 1);
    SYN_CHECK(!war50.fromTable);
    SYN_CHECK_EQ(war50.melee, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(rng50.range, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(war50.makeWeapon, static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(spec1.makeWeapon, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(LookupPtCapForCategory(3, 1, PtCategory::MakeArmor), static_cast<std::uint8_t>(99));

    // 3. Party EXP share & level-diff penalty
    PartyExpShareInput solo;
    solo.baseMonsterExp = 1000.0;
    solo.monsterLevel = 30;
    solo.playerLevel = 30;
    solo.partyMemberCount = 1;
    solo.partyTotalLevel = 30;
    const PartyExpShareEstimate soloEst = EstimatePartyExpShare(solo);
    SYN_CHECK(Near(soloEst.levelDiffMultiplier, 1.0f));
    SYN_CHECK(Near(soloEst.partyBonusMultiplier, 1.0f));
    SYN_CHECK(std::fabs(soloEst.playerShareExp - 1000.0) < 1e-3);

    PartyExpShareInput duo = solo;
    duo.partyMemberCount = 2;
    duo.partyTotalLevel = 60;
    const PartyExpShareEstimate duoEst = EstimatePartyExpShare(duo);
    SYN_CHECK(Near(duoEst.partyBonusMultiplier, 1.10f));
    SYN_CHECK(std::fabs(duoEst.effectivePoolExp - 1100.0) < 1e-3);
    SYN_CHECK(std::fabs(duoEst.playerShareExp - 550.0) < 1e-3);

    PartyExpShareInput outOfRange = duo;
    outOfRange.inExpShareRange = false;
    SYN_CHECK(EstimatePartyExpShare(outOfRange).playerShareExp == 0.0);

    SYN_CHECK(ComputeExpLevelDiffMultiplier(20, 35) < 0.10f);
    SYN_CHECK(ComputeExpLevelDiffMultiplier(35, 30) > 1.10f);

    // 4. PvP & Contribution gain estimator (chip war boost, diminishing returns, grey target 0)
    const PvpPointGainEstimate even = EstimatePvpAndContributionGain(45, 45, 2, 2, 0, false);
    const PvpPointGainEstimate cw = EstimatePvpAndContributionGain(45, 45, 2, 2, 0, true);
    const PvpPointGainEstimate repeat = EstimatePvpAndContributionGain(45, 45, 2, 2, 2, false);
    const PvpPointGainEstimate capped = EstimatePvpAndContributionGain(45, 45, 2, 2, 5, false);
    const PvpPointGainEstimate grey = EstimatePvpAndContributionGain(50, 35, 2, 0, 0, false);
    SYN_CHECK_EQ(even.pvpPointsDelta, 100);
    SYN_CHECK_EQ(even.contributionPointsDelta, 50);
    SYN_CHECK_EQ(cw.pvpPointsDelta, 150);
    SYN_CHECK(repeat.diminished && repeat.pvpPointsDelta < even.pvpPointsDelta);
    SYN_CHECK_EQ(capped.pvpPointsDelta, 0);
    SYN_CHECK_EQ(grey.pvpPointsDelta, 0);

    // 5. Item Enhancement Success / Talic Break Risk Table (+1..+7 + catalysts)
    EnhancementPreviewInput up1;
    up1.currentDwLv = 0x7FFFFFFFu; // 7 empty slots
    up1.talicType = 0; // Keen
    up1.itemGrade = 0; // Normal
    const EnhancementRiskPreview r1 = PreviewItemEnhancementRisk(up1);
    SYN_CHECK(r1.canAttempt);
    SYN_CHECK_EQ(r1.targetLevel, static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(static_cast<int>(r1.riskTier), static_cast<int>(UpgradeRiskTier::Safe));
    SYN_CHECK(Near(r1.effectiveSuccessRate, 1.0f));
    SYN_CHECK(Near(r1.itemDestroyOnFailRate, 0.0f));

    // +3 -> +4 HighRisk, catalysts increase success chance
    DecodedUpgradeSlots slots3;
    slots3.maxSlots = 7;
    slots3.filledSlots = 3;
    slots3.talics[0] = 0;
    slots3.talics[1] = 0;
    slots3.talics[2] = 0;
    EnhancementPreviewInput up4 = up1;
    up4.currentDwLv = EncodeUpgradeBitfield(slots3);
    const EnhancementRiskPreview r4Plain = PreviewItemEnhancementRisk(up4);
    up4.catalystGemTiers = {4, 4, 4, 4}; // 4x T4 catalysts
    const EnhancementRiskPreview r4Gem = PreviewItemEnhancementRisk(up4);
    SYN_CHECK(r4Plain.canAttempt && r4Gem.canAttempt);
    SYN_CHECK_EQ(r4Plain.targetLevel, static_cast<std::uint8_t>(4));
    SYN_CHECK_EQ(static_cast<int>(r4Plain.riskTier), static_cast<int>(UpgradeRiskTier::HighRisk));
    SYN_CHECK(r4Plain.itemDestroyOnFailRate > 0.0f);
    SYN_CHECK(r4Gem.effectiveSuccessRate > r4Plain.effectiveSuccessRate + 0.20f);

    // Full +7 slots cannot attempt further upgrade
    DecodedUpgradeSlots slots7;
    slots7.maxSlots = 7;
    slots7.filledSlots = 7;
    slots7.talics.fill(0);
    EnhancementPreviewInput upFull = up1;
    upFull.currentDwLv = EncodeUpgradeBitfield(slots7);
    SYN_CHECK(!PreviewItemEnhancementRisk(upFull).canAttempt);
}

SYN_TEST(DropAndExpFormulas, LiveInstallExpPtCapsAndTalicUpgradePreview)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedChars = LoadCharacterTables(FindFile(dataTable, "Character.edf"),
                                                 FindFile(enPh, "NDCharacter.edf"));
    const auto loadedExp = LoadExpTable(FindFile(enPh, "Exp.edf"));
    const auto loadedItems = LoadItemTables(FindFile(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedChars && loadedExp && loadedItems);
    const CharacterTables& chars = loadedChars.Value()->table;
    const ExpTable& expTable = loadedExp.Value()->table;
    const ItemTables& items = loadedItems.Value()->tables;

    // 1. Live Character.edf B05 EXP table (sub_5D9070) & Exp.edf
    bool usedFallback = true;
    const double lv1 = LookupRequiredExpForLevel(1, 0, &chars, &expTable, &usedFallback);
    SYN_CHECK(!usedFallback);
    SYN_CHECK(std::fabs(lv1 - 232.0) < 1e-3);
    const double lv30 = LookupRequiredExpForLevel(30, 0, &chars, &expTable, &usedFallback);
    SYN_CHECK(!usedFallback && lv30 > 100000000.0);

    // Exp.edf standalone lookup
    const double expOnlyLv1 = LookupRequiredExpForLevel(1, 0, nullptr, &expTable, &usedFallback);
    SYN_CHECK(!usedFallback && std::fabs(expOnlyLv1 - 30.0) < 1e-3);

    // 2. Live Character.edf B04 PT Caps (324 rows = 4 base classes x 81 levels)
    SYN_CHECK_EQ(chars.MasteryLimitCount(), static_cast<std::size_t>(324));
    const CharacterPtCaps war30 = LookupPtCaps(0, 30, &chars);
    const CharacterPtCaps rng30 = LookupPtCaps(1, 30, &chars);
    const CharacterPtCaps spec30 = LookupPtCaps(3, 30, &chars);
    SYN_CHECK(war30.fromTable && rng30.fromTable && spec30.fromTable);
    SYN_CHECK_EQ(war30.melee, static_cast<std::uint8_t>(35));
    SYN_CHECK_EQ(war30.range, static_cast<std::uint8_t>(25));
    SYN_CHECK_EQ(rng30.range, static_cast<std::uint8_t>(35));
    SYN_CHECK_EQ(rng30.shield, static_cast<std::uint8_t>(20));
    SYN_CHECK_EQ(spec30.makeWeapon, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(spec30.makeArmor, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(spec30.makeBullet, static_cast<std::uint8_t>(99));

    const CharacterPtCaps byClass = LookupPtCapsForClassCode(chars, 3u, 50); // Berserker (Warrior baseClassType 0)
    SYN_CHECK(byClass.fromTable);
    SYN_CHECK_EQ(byClass.melee, static_cast<std::uint8_t>(99));
    SYN_CHECK_EQ(byClass.range, static_cast<std::uint8_t>(60));

    // 3. Live Item.edf +1..+7 Keen/Favor/Grace/Mercy enhancement preview & compatibility check
    EnhancementPreviewInput keenWeapon;
    keenWeapon.targetTable = 6;
    keenWeapon.targetRow = 50;
    keenWeapon.currentDwLv = 0x7FFFFFFFu;
    keenWeapon.talicType = 0; // Keen
    const EnhancementRiskPreview keen1 = PreviewItemEnhancementRisk(keenWeapon, &items);
    SYN_CHECK(keen1.canAttempt);
    SYN_CHECK(Near(keen1.nextStatBonusValue, 0.05f));

    // Favor on Weapon must be rejected as IncompatibleSlot
    EnhancementPreviewInput favorOnWeapon = keenWeapon;
    favorOnWeapon.talicType = 5; // Favor
    const EnhancementRiskPreview badCompat = PreviewItemEnhancementRisk(favorOnWeapon, &items);
    SYN_CHECK(!badCompat.canAttempt);
    SYN_CHECK_EQ(static_cast<int>(badCompat.compatibility), static_cast<int>(TalicCompatResult::IncompatibleSlot));

    // +6 -> +7 Favor on Upper Armor T01[100] -> nextStatBonusValue == 2.0f (+200% def), ExtremeRisk
    DecodedUpgradeSlots favor6;
    favor6.maxSlots = 7;
    favor6.filledSlots = 6;
    for (std::size_t i = 0; i < 6; ++i)
    {
        favor6.talics[i] = 5;
    }
    EnhancementPreviewInput favorArmor7;
    favorArmor7.targetTable = 1;
    favorArmor7.targetRow = 100;
    favorArmor7.currentDwLv = EncodeUpgradeBitfield(favor6);
    favorArmor7.talicType = 5;
    const EnhancementRiskPreview f7 = PreviewItemEnhancementRisk(favorArmor7, &items);
    SYN_CHECK(f7.canAttempt);
    SYN_CHECK_EQ(f7.targetLevel, static_cast<std::uint8_t>(7));
    SYN_CHECK_EQ(static_cast<int>(f7.riskTier), static_cast<int>(UpgradeRiskTier::ExtremeRisk));
    SYN_CHECK(Near(f7.nextStatBonusValue, 2.0f));
}
