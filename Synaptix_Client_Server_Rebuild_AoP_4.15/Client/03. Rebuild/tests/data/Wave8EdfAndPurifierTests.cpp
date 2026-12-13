#include "TestHarness.h"

#include "core/Purifier.h"
#include "data/tables/Wave8EdfTables.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace synaptix;
using namespace synaptix::core;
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

void PushFixedStr(std::vector<std::uint8_t>& out, std::string_view text, std::size_t fixedLen)
{
    const std::size_t start = out.size();
    out.resize(start + fixedLen, 0);
    const std::size_t copyLen = text.size() < fixedLen ? text.size() : fixedLen;
    if (copyLen > 0)
    {
        std::memcpy(out.data() + start, text.data(), copyLen);
    }
}

void PushRecordArray(std::vector<std::uint8_t>& out, std::uint32_t count, std::uint32_t stride,
                     const std::vector<std::uint8_t>& body)
{
    PushU32(out, count);
    PushU32(out, stride);
    out.insert(out.end(), body.begin(), body.end());
}
} // namespace

SYN_TEST(Wave8EdfTables, All11MissingEdfParsersAndValidation)
{
    // 1. BattleDungeon.edf (sub_5CC380)
    {
        std::vector<std::uint8_t> bd;
        PushU32(bd, 1); // count = 1
        PushU32(bd, 7001); // dungeonId
        PushU8(bd, 1);
        PushU8(bd, 2);
        PushU8(bd, 3);
        PushU32(bd, 100);
        PushU32(bd, 200);
        PushU32(bd, 300);
        PushU8(bd, 1); // stageCount = 1
        PushU32(bd, 11);
        PushU32(bd, 22);
        PushU32(bd, 33);
        const std::string_view stageDesc = "Clear Wave 1";
        PushU16(bd, static_cast<std::uint16_t>(stageDesc.size()));
        bd.insert(bd.end(), stageDesc.begin(), stageDesc.end());

        const auto parsed = BattleDungeonTable::Parse(bd);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().Count(), static_cast<std::size_t>(1));
        SYN_CHECK(parsed.Value().FindById(7001).has_value());
        SYN_CHECK_EQ(parsed.Value().Entry(0).stages.size(), static_cast<std::size_t>(1));
        SYN_CHECK_EQ(parsed.Value().Entry(0).stages[0].description, "Clear Wave 1");
        SYN_CHECK(!BattleDungeonTable::Parse(std::span<const std::uint8_t>(bd.data(), 10)).Ok());
    }

    // 2. CasteGrade.edf + NDCasteGrade.edf (sub_5D5920)
    {
        std::vector<std::uint8_t> cg;
        std::vector<std::uint8_t> nd;
        const std::array<std::string_view, 3> names = {"Archon", "Council", "Strike"};
        for (std::size_t g = 0; g < 3; ++g)
        {
            std::vector<std::uint8_t> row(32, 0);
            PushRecordArray(cg, 1, 32, row);
            PushU32(nd, 1);
            PushU32(nd, 32);
            PushFixedStr(nd, names[g], 32);
        }
        const auto parsed = CasteGradeTable::Parse(cg, nd);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().Entry(0, 0).title, "Archon");
        SYN_CHECK_EQ(parsed.Value().Entry(1, 0).title, "Council");
        SYN_CHECK_EQ(parsed.Value().Entry(2, 0).title, "Strike");
    }

    // 3. EventDrop.edf (sub_5D93B0)
    {
        std::vector<std::uint8_t> ed;
        std::vector<std::uint8_t> b0;
        PushU32(b0, 1);
        PushU32(b0, 0xE001u);
        std::vector<std::uint8_t> b1;
        PushU32(b1, 2);
        PushU32(b1, 0xD002u);
        PushRecordArray(ed, 1, 8, b0);
        PushRecordArray(ed, 1, 8, b1);
        const auto parsed = EventDropTable::Parse(ed);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().ScheduleCount(), static_cast<std::size_t>(1));
        SYN_CHECK_EQ(parsed.Value().DropItemCount(), static_cast<std::size_t>(1));
        SYN_CHECK_EQ(parsed.Value().Schedule(0).code, 0xE001u);
    }

    // 4. EventSound.edf (sub_5DA900)
    {
        std::vector<std::uint8_t> es;
        std::vector<std::uint8_t> row;
        PushU32(row, 0);
        PushU32(row, 42);
        PushU32(row, 277001);
        PushRecordArray(es, 1, 12, row);
        const auto parsed = EventSoundTable::Parse(es);
        SYN_REQUIRE(parsed);
        const auto soundId = parsed.Value().FindSoundId(42);
        SYN_REQUIRE(soundId.has_value());
        SYN_CHECK_EQ(*soundId, 277001u);
    }

    // 5..8. ItemGradeUp (4 blocks), ItemRankUp (2 blocks), ItemMagicEnchant (1 block), MinerGradeUp (1 block)
    {
        std::vector<std::uint8_t> row8(8, 0);
        row8[0] = 7;
        std::vector<std::uint8_t> b1, b2, b4;
        PushRecordArray(b1, 1, 8, row8);
        for (int i = 0; i < 2; ++i)
        {
            PushRecordArray(b2, 1, 8, row8);
        }
        for (int i = 0; i < 4; ++i)
        {
            PushRecordArray(b4, 1, 8, row8);
        }
        SYN_CHECK(ItemGradeUpTable::Parse(b4).Ok());
        SYN_CHECK(!ItemGradeUpTable::Parse(b2).Ok());
        SYN_CHECK(ItemRankUpTable::Parse(b2).Ok());
        SYN_CHECK(!ItemRankUpTable::Parse(b1).Ok());
        SYN_CHECK(ItemMagicEnchantTable::Parse(b1).Ok());
        SYN_CHECK(MinerGradeUpTable::Parse(b1).Ok());
    }

    // 9. PatriarchEnchant.edf + NDPatriarchEnchant.edf (sub_5DFE30 / sub_5E0110)
    {
        std::vector<std::uint8_t> pe;
        std::vector<std::uint8_t> b0;
        PushU32(b0, 10); // id
        PushU32(b0, 1);  // group
        PushU32(b0, 2);  // category
        PushU32(b0, 3);  // tier
        PushFixedStr(b0, "RawBuff", 32);
        PushU32(b0, 150); // effectValue
        PushRecordArray(pe, 1, 52, b0);
        std::vector<std::uint8_t> opt(8, 0);
        PushRecordArray(pe, 1, 8, opt);

        std::vector<std::uint8_t> nd;
        PushU32(nd, 1);
        PushU32(nd, 32);
        PushFixedStr(nd, "Archon Blessing", 32);

        const auto parsed = PatriarchEnchantTable::Parse(pe, nd);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().Count(), static_cast<std::size_t>(1));
        SYN_CHECK_EQ(parsed.Value().Entry(0).name, "Archon Blessing");
        SYN_CHECK_EQ(parsed.Value().Entry(0).effectValue, 150u);
    }

    // 10. PERIOD_MISSION.edf + NDPERIOD_MISSION.edf (sub_5E0790)
    {
        std::vector<std::uint8_t> pm;
        std::vector<std::uint8_t> r8;
        PushU32(r8, 5);
        PushU32(r8, 500);
        PushRecordArray(pm, 1, 8, r8);
        PushRecordArray(pm, 1, 8, r8);
        PushRecordArray(pm, 1, 8, r8);

        std::vector<std::uint8_t> nd;
        PushU32(nd, 1); // count
        PushU32(nd, 5); // id
        PushFixedStr(nd, "Weekly Hunt", 64);
        const std::string_view desc = "Defeat 50 monsters in Crag Mine.";
        PushU32(nd, static_cast<std::uint32_t>(desc.size()));
        nd.insert(nd.end(), desc.begin(), desc.end());

        const auto parsed = PeriodMissionTable::Parse(pm, nd);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().MissionCount(), static_cast<std::size_t>(1));
        SYN_CHECK_EQ(parsed.Value().Mission(0).title, "Weekly Hunt");
        SYN_CHECK_EQ(parsed.Value().Mission(0).description, desc);
    }

    // 11. SpecialStore.edf (sub_5E4A40)
    {
        SYN_CHECK(SpecialStoreTable::Parse({}).Ok());
        std::vector<std::uint8_t> ss;
        std::vector<std::uint8_t> row(8, 0);
        PushRecordArray(ss, 1, 8, row);
        const auto parsed = SpecialStoreTable::Parse(ss);
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().Count(), static_cast<std::size_t>(1));
    }
}

SYN_TEST(PurifierTests, ConfigDirectivesProfanityMaskingAndNameValidation)
{
    const std::string_view cfgText =
        "#Dictionary\n"
        "DataTable/badwords.txt\n"
        "#IgnoringLetter\n"
        ".-_!\n"
        "#PurifiedLetter\n"
        "*\n"
        "#PurifyLevel\n"
        "2\n"
        "#InvalidName\n"
        "DataTable/invalidnames.txt\n";

    const PurifierConfig cfg = Purifier::ParseConfigText(cfgText);
    SYN_CHECK_EQ(cfg.dictionaryPath, "DataTable/badwords.txt");
    SYN_CHECK_EQ(cfg.ignoringLetters, " .-_!"); // Leading space prepended per sub_789FC0
    SYN_CHECK_EQ(cfg.purifiedLetter, "*");
    SYN_CHECK_EQ(cfg.purifyLevel, 2);
    SYN_CHECK_EQ(cfg.invalidNamePath, "DataTable/invalidnames.txt");

    Purifier purifier;
    purifier.ApplyConfig(cfg);
    purifier.LoadDictionaryText("badword\nscam\n");
    purifier.LoadInvalidNamesText("GameMaster\nAdmin\n");

    // Clean chat passes unmodified
    const PurifyResult clean = purifier.PurifyText("Hello Bellato squad!");
    SYN_CHECK(!clean.containsProfanity);
    SYN_CHECK_EQ(clean.purifiedText, "Hello Bellato squad!");

    // Obfuscated profanity using ignored spaces/punctuation is caught & masked
    const PurifyResult obf = purifier.PurifyText("Do not B.a-d w_o!r d here");
    SYN_CHECK(obf.containsProfanity);
    SYN_CHECK_EQ(obf.matchCount, 1u);
    SYN_CHECK(obf.purifiedText.find("B.a-d") == std::string::npos);
    SYN_CHECK(obf.purifiedText.find("***") != std::string::npos);

    // Exact sub_78A350 ValidateName return codes (0, 1, 32, 64, 128)
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("")), 64);
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("ThisNameIsDefinitelyWayLongerThanThirtyTwoChars")), 128);
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("SuperGameMaster99")), 32);
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("b_a_d_w_o_r_d")), 1);
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("NovusKnight")), 0);
}
