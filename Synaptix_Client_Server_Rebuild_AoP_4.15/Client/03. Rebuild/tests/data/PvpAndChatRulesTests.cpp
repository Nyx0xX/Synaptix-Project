#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/StringTable.h"
#include "data/tables/PvpAndChatRules.h"

#include <algorithm>
#include <array>
#include <cctype>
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
} // namespace

SYN_TEST(PvpAndChatRules, SyntheticGradesTooltipsChatAndTargetability)
{
    // 1. PvP Rank / Grade (sub_419760 / sub_451A10: grade / 16 when rankMode >= 3)
    SYN_CHECK_EQ(ComputeEffectivePvpGrade(5, 32, 0), static_cast<std::uint8_t>(5));
    SYN_CHECK_EQ(ComputeEffectivePvpGrade(0, 48, 3), static_cast<std::uint8_t>(3)); // 48 / 16 == 3
    SYN_CHECK_EQ(ComputeEffectivePvpGrade(99, 80, 0), static_cast<std::uint8_t>(7));

    const PvpRankGradeInfo bel0 = ResolvePvpRankGrade(0, 0);
    const PvpRankGradeInfo cor7 = ResolvePvpRankGrade(7, 1);
    const PvpRankGradeInfo acc7 = ResolvePvpRankGrade(7, 2);
    SYN_CHECK_EQ(bel0.title, "Singles");
    SYN_CHECK_EQ(bel0.badgeIconId, 1u);
    SYN_CHECK_EQ(cor7.title, "8Knot");
    SYN_CHECK_EQ(cor7.badgeIconId, 16u);
    SYN_CHECK_EQ(acc7.title, "Legion");
    SYN_CHECK_EQ(acc7.badgeIconId, 24u);

    // 2. Monster Elemental Weakness & Tooltip fallback (sub_64E580)
    SYN_CHECK_EQ(static_cast<int>(FindWeaknessElement(CombatElement::Fire)), static_cast<int>(CombatElement::Water));
    SYN_CHECK_EQ(static_cast<int>(FindWeaknessElement(CombatElement::Water)), static_cast<int>(CombatElement::Terra));
    SYN_CHECK_EQ(static_cast<int>(FindWeaknessElement(CombatElement::Terra)), static_cast<int>(CombatElement::Wind));
    SYN_CHECK_EQ(static_cast<int>(FindWeaknessElement(CombatElement::Wind)), static_cast<int>(CombatElement::Fire));
    SYN_CHECK_EQ(MonsterGradeLocaleId(2), 0x0701); // Pit boss
    SYN_CHECK_EQ(MonsterSpeciesLocaleId(0), 0x0D3B); // Beast Type
    SYN_CHECK_EQ(CombatElementLocaleId(CombatElement::Fire), 65);

    MonsterCharacterEntry mob;
    mob.id = 42;
    mob.level = 50;
    mob.mobGrade = 2; // Pit boss
    mob.raceOrGrade = 5; // Mechanic
    mob.attribute = 0; // Fire
    const MonsterTooltipInfo tip = BuildMonsterTooltipInfo(mob);
    SYN_CHECK_EQ(tip.gradeLabel, "Pit boss");
    SYN_CHECK_EQ(tip.speciesLabel, "Mechanic");
    SYN_CHECK_EQ(tip.elementLabel, "Fire");
    SYN_CHECK_EQ(tip.weaknessLabel, "Aqua");

    // 3. Chat channel eligibility & cooldowns (sub_434560 / sub_434490 / sub_434700 / sub_434D10)
    ChatEligibilityContext mapCtx;
    mapCtx.message = "LFG Crag Mine";
    mapCtx.participatingInMapChat = false;
    const ChatEligibilityResult mapDenied = CheckChatChannelEligibility(ChatChannelKind::Map, mapCtx);
    SYN_CHECK(!mapDenied.allowed && mapDenied.errorStringId == 0x0807);
    mapCtx.participatingInMapChat = true;
    SYN_CHECK(CheckChatChannelEligibility(ChatChannelKind::Map, mapCtx).allowed);
    mapCtx.elapsedSinceLastMsgMs = 1000; // < 3000ms cooldown
    const ChatEligibilityResult mapCd = CheckChatChannelEligibility(ChatChannelKind::Map, mapCtx);
    SYN_CHECK(!mapCd.allowed && mapCd.onCooldown && mapCd.cooldownRemainingMs == 2000u);

    // /order: requires patriarchRole == 3 and <= 48 bytes (sub_434490)
    ChatEligibilityContext orderCtx;
    orderCtx.message = "Push middle chip now!";
    orderCtx.patriarchRole = 1;
    SYN_CHECK_EQ(CheckChatChannelEligibility(ChatChannelKind::RaceOrder, orderCtx).errorStringId, 0x0795);
    orderCtx.patriarchRole = 3;
    SYN_CHECK(CheckChatChannelEligibility(ChatChannelKind::RaceOrder, orderCtx).allowed);
    orderCtx.message = "This race leader order message is definitely longer than forty eight bytes!";
    SYN_CHECK_EQ(CheckChatChannelEligibility(ChatChannelKind::RaceOrder, orderCtx).errorStringId, 0x0794);

    // /notice: requires inGuild && (guildGrade == 3 || 4) (sub_434700)
    ChatEligibilityContext noticeCtx;
    noticeCtx.message = "Guild war at 20:00";
    SYN_CHECK_EQ(CheckChatChannelEligibility(ChatChannelKind::GuildNotice, noticeCtx).errorStringId, 0x080E);
    noticeCtx.inGuild = true;
    noticeCtx.guildGrade = 1;
    SYN_CHECK_EQ(CheckChatChannelEligibility(ChatChannelKind::GuildNotice, noticeCtx).errorStringId, 0x080F);
    noticeCtx.guildGrade = 4;
    SYN_CHECK(CheckChatChannelEligibility(ChatChannelKind::GuildNotice, noticeCtx).allowed);

    // /reprimand: requires authority + sanctionType 1..3 + target (sub_434D10)
    ChatEligibilityContext repCtx;
    repCtx.message = "Spam";
    repCtx.hasSanctionAuthority = true;
    repCtx.sanctionType = 4; // Invalid (> 3)
    repCtx.targetName = "Griefer";
    SYN_CHECK_EQ(CheckChatChannelEligibility(ChatChannelKind::Reprimand, repCtx).errorStringId, 0x0C08);
    repCtx.sanctionType = 2;
    SYN_CHECK(CheckChatChannelEligibility(ChatChannelKind::Reprimand, repCtx).allowed);

    // 4. Safe-Zone & Chaos PvP Targetability (sub_451490 / sub_451540)
    PvpTargetabilityInput pvp;
    pvp.attackerRace = 0;
    pvp.targetRace = 1;
    SYN_CHECK(EvaluatePvpTargetability(pvp).canAttack);

    // Non-player always targetable even in safe zone
    PvpTargetabilityInput monsterTarget = pvp;
    monsterTarget.targetIsPlayer = false;
    monsterTarget.attackerInSafeZone = true;
    SYN_CHECK(EvaluatePvpTargetability(monsterTarget).canAttack);

    // Safe zone protects players
    PvpTargetabilityInput safePvp = pvp;
    safePvp.targetInSafeZone = true;
    SYN_CHECK(!EvaluatePvpTargetability(safePvp).canAttack);
    SYN_CHECK_EQ(static_cast<int>(EvaluatePvpTargetability(safePvp).reason),
                 static_cast<int>(PvpTargetDenyReason::SafeZoneProtected));

    // Chaos attacker (mode 1) cannot attack Normal target (mode 0) -> NDLanguage 0x013B
    PvpTargetabilityInput chaosVsNormal = pvp;
    chaosVsNormal.attackerChaosMode = 1;
    chaosVsNormal.targetChaosMode = 0;
    const PvpTargetabilityResult chaosDeny = EvaluatePvpTargetability(chaosVsNormal);
    SYN_CHECK(!chaosDeny.canAttack);
    SYN_CHECK_EQ(static_cast<int>(chaosDeny.reason), static_cast<int>(PvpTargetDenyReason::ChaosCannotAttackNormal));
    SYN_CHECK_EQ(chaosDeny.errorStringId, 0x013B);

    // Chaos vs Chaos same-race IS allowed; normal same-race is blocked
    PvpTargetabilityInput chaosVsChaos = chaosVsNormal;
    chaosVsChaos.targetRace = 0;
    chaosVsChaos.targetChaosMode = 1;
    SYN_CHECK(EvaluatePvpTargetability(chaosVsChaos).canAttack);

    PvpTargetabilityInput sameRaceNormal = pvp;
    sameRaceNormal.targetRace = 0;
    SYN_CHECK_EQ(static_cast<int>(EvaluatePvpTargetability(sameRaceNormal).reason),
                 static_cast<int>(PvpTargetDenyReason::SameRaceFriendly));
}

SYN_TEST(PvpAndChatRules, LiveInstallGradesLocaleAndDebuffTooltip)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedChars = LoadCharacterTables(FindFile(dataTable, "Character.edf"),
                                                 FindFile(enPh, "NDCharacter.edf"));
    const auto loadedSf = LoadSkillForceTables(FindFile(dataTable, "SkillForce.edf"),
                                               FindFile(enPh, "NDSkillForce.edf"));
    const auto loadedStrings = LoadStringTable(FindFile(enPh, "NDLanguage.edf"));
    SYN_REQUIRE(loadedChars && loadedSf && loadedStrings);
    const CharacterTables& chars = loadedChars.Value()->table;
    const SkillForceTables& sf = loadedSf.Value()->table;
    const StringTable& strings = loadedStrings.Value()->table;

    // 1. Live Character.edf B01 PvP rank titles & badge icon IDs (1..24)
    SYN_CHECK_EQ(chars.GradeCount(), static_cast<std::size_t>(8));
    const PvpRankGradeInfo belMax = ResolvePvpRankGrade(7, 0, &chars);
    const PvpRankGradeInfo corMax = ResolvePvpRankGrade(7, 1, &chars);
    const PvpRankGradeInfo accMax = ResolvePvpRankGrade(7, 2, &chars);
    SYN_CHECK(belMax.fromTable && corMax.fromTable && accMax.fromTable);
    SYN_CHECK_EQ(belMax.badgeIconId, 8u);
    SYN_CHECK_EQ(corMax.badgeIconId, 16u);
    SYN_CHECK_EQ(accMax.badgeIconId, 24u);
    SYN_CHECK_EQ(belMax.title, "Maximus");
    SYN_CHECK_EQ(corMax.title, "8Knot");
    SYN_CHECK_EQ(accMax.title, "Legion");

    // 2. Live NDLanguage.edf + SkillForce.edf monster tooltip & debuff resolution
    SYN_REQUIRE(chars.MonsterCount() > 100u && sf.Count(SkillForceGroup::Force) > 0u);
    const SkillForceEntry& force0 = sf.Entry(SkillForceGroup::Force, 0);
    const std::array<ActiveMonsterDebuffRef, 1> debuffs = {
        ActiveMonsterDebuffRef{SkillForceGroup::Force, force0.code, 7, 12.5f},
    };
    const MonsterTooltipInfo tip = BuildMonsterTooltipInfo(chars.Monster(100), debuffs, &sf, &strings);
    SYN_CHECK(!tip.gradeLabel.empty() && !tip.speciesLabel.empty());
    SYN_REQUIRE(tip.activeDebuffs.size() == 1u);
    SYN_CHECK(tip.activeDebuffs[0].resolved);
    SYN_CHECK_EQ(tip.activeDebuffs[0].name, force0.name);

    // 3. Verify live NDLanguage error strings referenced by sub_434490/434560/434700/434D10/451490
    SYN_CHECK(!LookupLocaleString(strings, 0x013B).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x0794).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x0795).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x0807).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x080E).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x080F).empty());
    SYN_CHECK(!LookupLocaleString(strings, 0x0C08).empty());
}
