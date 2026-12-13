#include "TestHarness.h"

#include "data/EdfContainer.h"
#include "data/RecordArray.h"
#include "data/tables/QbiAndNpcRules.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
void PushU8(std::vector<std::uint8_t>& out, std::uint8_t v)
{
    out.push_back(v);
}

void PushU16(std::vector<std::uint8_t>& out, std::uint16_t v)
{
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
}

void PushU32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    for (int shift = 0; shift < 32; shift += 8)
    {
        out.push_back(static_cast<std::uint8_t>((v >> shift) & 0xFFu));
    }
}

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

SYN_TEST(QbiAndNpcRules, BinaryQbiScriptAll10ProcessorNodeKinds)
{
    std::vector<std::uint8_t> stream;

    // 1. Opcode 0: QBI_MESSAGE_DATA (variable-length with 1 stage line)
    PushU8(stream, 0);    // opcode 0
    PushU8(stream, 2);    // subType
    PushU16(stream, 105); // messageId
    PushU32(stream, 9001);
    PushU8(stream, 1);
    PushU8(stream, 0);
    PushU8(stream, 1);
    PushU32(stream, 10);
    PushU32(stream, 20);
    PushU32(stream, 30);
    PushU8(stream, 1); // 1 line
    PushU32(stream, 1);
    PushU32(stream, 2);
    PushU32(stream, 3);
    const std::string_view text = "Welcome to Novus HQ!";
    PushU16(stream, static_cast<std::uint16_t>(text.size()));
    stream.insert(stream.end(), text.begin(), text.end());

    // 2. Fixed-size representative opcodes for every remaining processor node kind (4..46)
    struct FixedNodeSpec
    {
        std::uint8_t opcode;
        std::uint8_t size;
    };
    const std::array<FixedNodeSpec, 10> fixedNodes = {{
        {4u, 16u},  // QBI_MESSAGE_DATA fixed
        {5u, 12u},  // QBI_WAIT_DATA
        {7u, 20u},  // QBI_MOVE_DATA
        {10u, 24u}, // QBI_CREATION_DATA
        {15u, 20u}, // QBI_POSITION_DATA
        {20u, 8u},  // QBI_UI_DATA
        {24u, 12u}, // QBI_UI_EQUIP_DATA
        {30u, 20u}, // QBI_CURSOR_DATA
        {37u, 20u}, // QBI_COMBAT_DATA
        {42u, 12u}, // QBI_ITEM_DATA
    }};
    for (const FixedNodeSpec& spec : fixedNodes)
    {
        PushU8(stream, spec.opcode);
        for (std::uint8_t b = 0; b < spec.size; ++b)
        {
            PushU8(stream, static_cast<std::uint8_t>(spec.opcode + b));
        }
    }

    const auto parsed = QbiScript::Parse(stream);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().NodeCount(), static_cast<std::size_t>(11));

    const QbiNode& msgNode = parsed.Value().Node(0);
    SYN_CHECK(msgNode.hasVariableMessage);
    SYN_CHECK_EQ(static_cast<int>(msgNode.kind), static_cast<int>(QbiNodeKind::Message));
    SYN_CHECK_EQ(msgNode.message.messageId, static_cast<std::uint16_t>(105));
    SYN_REQUIRE(msgNode.message.lines.size() == 1u);
    SYN_CHECK_EQ(msgNode.message.lines[0].text, "Welcome to Novus HQ!");

    SYN_CHECK_EQ(static_cast<int>(parsed.Value().Node(2).kind), static_cast<int>(QbiNodeKind::Wait));
    SYN_CHECK_EQ(parsed.Value().Node(2).rawDataSize, static_cast<std::uint8_t>(12));
    SYN_CHECK_EQ(static_cast<int>(parsed.Value().Node(4).kind), static_cast<int>(QbiNodeKind::Creation));
    SYN_CHECK_EQ(parsed.Value().Node(4).rawDataSize, static_cast<std::uint8_t>(24));
    SYN_CHECK_EQ(static_cast<int>(parsed.Value().Node(6).kind), static_cast<int>(QbiNodeKind::Ui));
    SYN_CHECK_EQ(parsed.Value().Node(6).rawDataSize, static_cast<std::uint8_t>(8));
    SYN_CHECK_EQ(static_cast<int>(parsed.Value().Node(10).kind), static_cast<int>(QbiNodeKind::Item));
    SYN_CHECK_EQ(parsed.Value().Node(10).rawDataSize, static_cast<std::uint8_t>(12));

    // Malformed / unknown opcode (>= 47) & truncated stream must fail cleanly
    const std::array<std::uint8_t, 4> badOp = {47, 0, 0, 0};
    SYN_CHECK(!QbiScript::Parse(badOp).Ok());
    const std::array<std::uint8_t, 5> truncUi = {20, 1, 2, 3, 4}; // Needs 8B payload
    SYN_CHECK(!QbiScript::Parse(truncUi).Ok());
}

SYN_TEST(QbiAndNpcRules, SyntheticNpc3x5PrerequisiteEvaluator)
{
    NpcPrerequisiteRuleSet rules;
    rules.valid = true;
    rules.npcStoreCode = 0x3060u;

    // Group 0: Level > 48 && Level < 56 && PvPGrade+1 > 4 && inGuild && Race == 0 (Bellato)
    NpcPrereqGroup& g0 = rules.groups[0];
    g0.active = true;
    g0.primaryQuestCode = 0x10304500u;
    g0.conditions[0] = NpcPrereqCondition{0, 2, 48, 0};  // level > 48
    g0.conditions[1] = NpcPrereqCondition{0, 1, 56, 0};  // level < 56
    g0.conditions[2] = NpcPrereqCondition{1, 2, 4, 0};   // pvpGrade + 1 > 4 (i.e. grade >= 4)
    g0.conditions[3] = NpcPrereqCondition{5, 0, 0, 0};   // must be in guild
    g0.conditions[4] = NpcPrereqCondition{11, 0, 0, 0};  // Bellato (race == 0)

    // Group 1: Equipped item slot 6 == 0xAA01 && Inventory item (17, 0xBB02, count >= 3)
    NpcPrereqGroup& g1 = rules.groups[1];
    g1.active = true;
    g1.primaryQuestCode = 0x20001000u;
    g1.conditions[0] = NpcPrereqCondition{7, 6, 0xAA01u, 0};
    g1.conditions[1] = NpcPrereqCondition{8, 17, 0xBB02u, 3};

    NpcPrereqPlayerContext player;
    player.level = 50;
    player.pvpGrade = 4; // 4 + 1 = 5 > 4
    player.inGuild = true;
    player.race = 0;

    const NpcPrereqEvalResult passG0 = EvaluateNpcPrerequisiteRuleSet(rules, player);
    SYN_CHECK(passG0.passed);
    SYN_CHECK_EQ(passG0.matchedGroupIndex, 0);
    SYN_CHECK_EQ(passG0.matchedQuestCode, 0x10304500u);

    // Wrong race fails Group 0; without Group 1 items, overall fails
    player.race = 1;
    const NpcPrereqEvalResult failBoth = EvaluateNpcPrerequisiteRuleSet(rules, player);
    SYN_CHECK(!failBoth.passed);

    // Equipping & carrying Group 1 items matches Group 1
    const std::array<NpcEquippedSlotRef, 1> eq = {NpcEquippedSlotRef{6, 0xAA01u}};
    const std::array<InventoryItemStack, 1> inv = {InventoryItemStack{17, 0xBB02u, 5}};
    player.equippedItems = eq;
    player.inventoryItems = inv;
    const NpcPrereqEvalResult passG1 = EvaluateNpcPrerequisiteRuleSet(rules, player);
    SYN_CHECK(passG1.passed);
    SYN_CHECK_EQ(passG1.matchedGroupIndex, 1);
    SYN_CHECK_EQ(passG1.matchedQuestCode, 0x20001000u);

    // Reserved condition type 6 denies unconditionally (sub_462320 case 6)
    SYN_CHECK(!EvaluateNpcPrereqCondition(NpcPrereqCondition{6, 0, 0, 0}, player));
}

SYN_TEST(QbiAndNpcRules, LiveInstallQuestB01NpcRuleEvaluation)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const auto edf = LoadEdf(FindFile(dataTable, "Quest.edf"));
    SYN_REQUIRE(edf);
    const RecordArrayWalk walk = WalkRecordArrays(edf.Value().payload);
    SYN_REQUIRE(walk.consumedExactly && walk.blocks.size() >= 2 && walk.blocks[1].count > 0);

    // Parse live Quest.edf B01[0] (NPC 0x3060: level > 48, level < 56, pvpGrade+1 > 4)
    const NpcPrerequisiteRuleSet row0 = ParseNpcPrerequisiteRuleSet(walk.blocks[1].Row(0));
    SYN_REQUIRE(row0.valid);
    SYN_CHECK_EQ(row0.npcStoreCode, 0x3060u);

    NpcPrereqPlayerContext lowPlayer;
    lowPlayer.level = 45;
    lowPlayer.pvpGrade = 5;
    SYN_CHECK(!EvaluateNpcPrerequisiteRuleSet(row0, lowPlayer).passed);

    NpcPrereqPlayerContext okPlayer;
    okPlayer.level = 50;
    okPlayer.pvpGrade = 5; // 5 + 1 = 6 > 4
    const NpcPrereqEvalResult ok = EvaluateNpcPrerequisiteRuleSet(row0, okPlayer);
    SYN_CHECK(ok.passed);
    SYN_CHECK_EQ(ok.matchedQuestCode, 0x10304500u);
}
