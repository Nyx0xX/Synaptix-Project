#include "TestHarness.h"

#include "data/StringTable.h"
#include "data/tables/RaceClassAndChatCommands.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
std::filesystem::path FindFile(const std::filesystem::path& dir, std::string_view name)
{
    std::string target(name);
    std::transform(target.begin(), target.end(), target.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& entry : std::filesystem::directory_iterator(dir))
    {
        std::string cur = entry.path().filename().string();
        std::transform(cur.begin(), cur.end(), cur.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (cur == target)
        {
            return entry.path();
        }
    }
    return dir / name;
}
} // namespace

SYN_TEST(RaceClassAndChatCommands, GetRaceClassNameMasterySkillAndForceRaceRules)
{
    // Category 0: Mastery categories 0..8 (NDLanguage 0x346..0x34E)
    const auto m0 = GetRaceClassName(0, 0, 0);
    SYN_REQUIRE(m0.has_value());
    SYN_CHECK_EQ(*m0, "Close range skill");

    const auto m8 = GetRaceClassName(0, 8, 2);
    SYN_REQUIRE(m8.has_value());
    SYN_CHECK_EQ(*m8, "Ammo Production");
    SYN_CHECK(!GetRaceClassName(0, 9, 0).has_value());

    // Category 1: Skill class-tier (group 0..2 x tier 0..3 -> "%s %s skill")
    const auto s0 = GetRaceClassName(1, 0, 0); // Close Range + Low level
    SYN_REQUIRE(s0.has_value());
    SYN_CHECK_EQ(*s0, "Close Range Low level skill");

    const auto s11 = GetRaceClassName(1, 11, 2); // Class (group 2) + Master (tier 3)
    SYN_REQUIRE(s11.has_value());
    SYN_CHECK_EQ(*s11, "Class Master skill");
    SYN_CHECK(!GetRaceClassName(1, 12, 0).has_value()); // group 3 is null in native table

    // Category 2: Race-filtered Force class-tier (sub_5C37E0 + sub_415160)
    // Bellato (race 0, raceSex 0/1): Dark (group 0) denied, Holy (group 1) -> "Dark/Holy.", Fire (group 2) -> "Fire"
    SYN_CHECK(!GetAvatarClassName(2, 0, 0).has_value());
    SYN_CHECK(!GetAvatarClassName(2, 3, 1).has_value());
    const auto belHoly = GetAvatarClassName(2, 4, 1); // Bellato female, group 1 (Holy) -> 0, tier 0
    SYN_REQUIRE(belHoly.has_value());
    SYN_CHECK_EQ(*belHoly, "Dark/Holy. Low level skill");

    const auto belAirMaster = GetAvatarClassName(2, 23, 0); // group 5 (Air) -> 4, tier 3 (Master)
    SYN_REQUIRE(belAirMaster.has_value());
    SYN_CHECK_EQ(*belAirMaster, "Air. Master skill");
    SYN_CHECK(!GetAvatarClassName(2, 24, 0).has_value()); // group 6 -> 5 out of range

    // Cora (race 1, raceSex 2/3): Dark (group 0) allowed, Holy (group 1) denied, Fire (group 2) -> "Fire"
    const auto coraDark = GetAvatarClassName(2, 2, 2); // Cora male, group 0 (Dark), tier 2 (High level)
    SYN_REQUIRE(coraDark.has_value());
    SYN_CHECK_EQ(*coraDark, "Dark/Holy. High level skill");
    SYN_CHECK(!GetAvatarClassName(2, 4, 3).has_value()); // Holy denied for Cora

    const auto coraFire = GetAvatarClassName(2, 9, 3); // group 2 (Fire) -> 1, tier 1 (Mid Level)
    SYN_REQUIRE(coraFire.has_value());
    SYN_CHECK_EQ(*coraFire, "Fire Mid Level skill");

    // Accretia (race 2, raceSex 4): all Force groups denied
    SYN_CHECK(!GetAvatarClassName(2, 0, 4).has_value());
    SYN_CHECK(!GetAvatarClassName(2, 8, 4).has_value());
}

SYN_TEST(RaceClassAndChatCommands, ChatCommandIniSyntheticParseAndMatch)
{
    constexpr std::string_view kSampleIni =
        "; Header comment\n"
        "[INFO]\n"
        "MAX_ACTION_TYPE = 1 ; chat + gestures\n"
        "\n"
        "[ACTION_TYPE1]\n"
        "MAX_COMMAND = 4\n"
        "\n"
        "[ACTION_TYPE1_COMMAND1]\n"
        "MAX_COMMAND_PART = 2\n"
        "COMMAND_PART1 = \"/p\"\n"
        "COMMAND_PART2 = \"/party\"\n"
        "\n"
        "[ACTION_TYPE1_COMMAND2]\n"
        "MAX_COMMAND_PART = 1\n"
        "COMMAND_PART1 = \"$notice\"\n"
        "\n"
        "[ACTION_TYPE1_COMMAND3]\n"
        "MAX_COMMAND_PART = 1\n"
        "COMMAND_PART1 = \"/\"\n"
        "\n"
        "[ACTION_TYPE1_COMMAND4]\n"
        "MAX_COMMAND_PART = 1\n"
        "COMMAND_PART1 = \"'\"\n";

    auto parsed = ChatCommandTable::ParseIni(kSampleIni);
    SYN_REQUIRE(parsed);
    ChatCommandTable& table = parsed.Value();
    SYN_CHECK_EQ(table.MaxActionType(), 1u);
    SYN_CHECK_EQ(table.MaxChatCommand(), 4u);

    const auto partyId = table.FindCommandId(ChatActionType::Chat, "/party");
    SYN_REQUIRE(partyId.has_value());
    SYN_CHECK_EQ(*partyId, 1u);

    // Register gesture slash commands (actionType = 1, "/%s")
    const std::array<std::string_view, 3> gestures = {"bow", "", "dance"};
    SYN_CHECK_EQ(table.RegisterGestureCommands(gestures), static_cast<std::size_t>(2));
    const auto danceId = table.FindCommandId(ChatActionType::Gesture, "/dance");
    SYN_REQUIRE(danceId.has_value());
    SYN_CHECK_EQ(*danceId, 2u);

    // Longest-prefix + boundary matching
    const auto mParty = table.MatchInputLine("/party move to crag mine");
    SYN_REQUIRE(mParty.has_value());
    SYN_CHECK_EQ(mParty->commandId, 1u);
    SYN_CHECK_EQ(mParty->remainder, "move to crag mine");

    // "/partytime" does NOT falsely match "/party" -> falls back to "/" whisper prefix
    const auto mWhisper = table.MatchInputLine("/partytime hi");
    SYN_REQUIRE(mWhisper.has_value());
    SYN_CHECK_EQ(mWhisper->commandId, 3u);
    SYN_CHECK_EQ(mWhisper->remainder, "partytime hi");

    // Gesture slash command beats single-char "/"
    const auto mGesture = table.MatchInputLine("/bow");
    SYN_REQUIRE(mGesture.has_value());
    SYN_CHECK_EQ(static_cast<int>(mGesture->actionType), static_cast<int>(ChatActionType::Gesture));
    SYN_CHECK_EQ(mGesture->commandId, 0u);

    // Reply-last-whisper "'" matches immediately
    const auto mReply = table.MatchInputLine("'thanks!");
    SYN_REQUIRE(mReply.has_value());
    SYN_CHECK_EQ(mReply->commandId, 4u);
    SYN_CHECK_EQ(mReply->remainder, "thanks!");

    // Plain message falls through to Normal (commandId 0)
    const auto mNormal = table.MatchInputLine("hello novus");
    SYN_REQUIRE(mNormal.has_value());
    SYN_CHECK_EQ(mNormal->commandId, 0u);
    SYN_CHECK_EQ(mNormal->remainder, "hello novus");

    // Missing [ACTION_TYPE1] MAX_COMMAND must fail with native error semantics
    SYN_CHECK(!ChatCommandTable::ParseIni("[INFO]\nMAX_ACTION_TYPE=1\n").Ok());
}

SYN_TEST(RaceClassAndChatCommands, LiveInstallNdLanguageAndChatCommandIni)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path enPh = *ctx.AssetRoot() / "DataTable" / "en-ph";
    if (!std::filesystem::exists(enPh))
    {
        SYN_SKIP("DataTable/en-ph directory not present in asset root");
        return;
    }

    // 1. Live NDLanguage.edf resolution via GetRaceClassName (sub_5C37E0)
    const auto lang = LoadStringTable(FindFile(enPh, "NDLanguage.edf"));
    SYN_REQUIRE(lang);
    const StringTable& st = lang.Value()->table;

    const auto mastery = GetRaceClassName(0, 3, 0, &st);
    SYN_REQUIRE(mastery.has_value());
    SYN_CHECK_EQ(*mastery, "Force skill");

    const auto skill = GetRaceClassName(1, 5, 0, &st); // Ranged (1) + Mid Level (1)
    SYN_REQUIRE(skill.has_value());
    SYN_CHECK_EQ(*skill, "Ranged Mid Level skill");

    const auto force = GetRaceClassName(2, 14, 1, &st); // Cora: group 3 (Aqua -> mapped 2), tier 2 (High level)
    SYN_REQUIRE(force.has_value());
    SYN_CHECK_EQ(*force, "Aqua High level skill");

    // 2. Live ChatCommand.ini load (sub_4388D0: 20 commands in [ACTION_TYPE1])
    const auto chatCmds = ChatCommandTable::LoadFromFile(FindFile(enPh, "ChatCommand.ini"));
    SYN_REQUIRE(chatCmds);
    const ChatCommandTable& tbl = chatCmds.Value();
    SYN_CHECK_EQ(tbl.MaxChatCommand(), 20u);

    const auto mOrder = tbl.MatchInputLine("/order attack chip!");
    SYN_REQUIRE(mOrder.has_value());
    SYN_CHECK_EQ(mOrder->commandId, static_cast<std::uint32_t>(ChatCommandId::RaceOrder));
    SYN_CHECK_EQ(mOrder->remainder, "attack chip!");

    const auto mTrade = tbl.MatchInputLine("/sell +5 relic");
    SYN_REQUIRE(mTrade.has_value());
    SYN_CHECK_EQ(mTrade->commandId, static_cast<std::uint32_t>(ChatCommandId::Trade));
    SYN_CHECK_EQ(mTrade->remainder, "+5 relic");

    const auto mGmNotice = tbl.MatchInputLine("$notice maintenance in 5m");
    SYN_REQUIRE(mGmNotice.has_value());
    SYN_CHECK_EQ(mGmNotice->commandId, static_cast<std::uint32_t>(ChatCommandId::GmNotice));
    SYN_CHECK_EQ(mGmNotice->remainder, "maintenance in 5m");
}
