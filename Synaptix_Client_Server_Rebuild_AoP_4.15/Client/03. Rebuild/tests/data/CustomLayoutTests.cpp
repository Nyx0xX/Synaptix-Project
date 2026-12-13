#include "TestHarness.h"

#include "DataTestSupport.h"
#include "data/LocaleTexts.h"
#include "data/MapTable.h"
#include "data/ResourceTable.h"

#include <cstring>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
using Bytes = std::vector<std::uint8_t>;

// Every strict prefix and the payload plus one byte must be rejected.
template <class Parse>
int CountAcceptedMalformed(const Bytes& valid, Parse parse)
{
    int accepted = 0;
    for (std::size_t length = 0; length < valid.size(); ++length)
    {
        accepted += parse(std::span<const std::uint8_t>(valid.data(), length)) ? 1 : 0;
    }
    Bytes longer = valid;
    longer.push_back(0);
    accepted += parse(std::span<const std::uint8_t>(longer)) ? 1 : 0;
    return accepted;
}

void PutLengthText(Bytes& out, const std::string& text)
{
    test::Put32(out, static_cast<std::uint32_t>(text.size()));
    test::PutText(out, text);
}

Bytes BuildResource()
{
    Bytes p;
    for (std::size_t g = 0; g < kResourceGroupCount; ++g)
    {
        const bool used = g == 1;
        test::Put32(p, used ? 1 : 0);
        if (used)
        {
            const float scale = 1.5f;
            std::uint8_t raw[4];
            std::memcpy(raw, &scale, 4);
            p.insert(p.end(), raw, raw + 4);
            test::PutFixed(p, ".\\CHARACTER\\MONSTER\\BONE\\", 128);
            test::PutFixed(p, "ABEL.BN", 64);
            test::PutFixed(p, "ABEL.BBX", 64);
        }
        test::Put32(p, used ? 1 : 0);
        if (used)
        {
            test::Put32(p, 0xF7);
            test::Put32(p, static_cast<std::uint32_t>(-1));
            test::PutFixed(p, ".\\MESH\\", 128);
            test::PutFixed(p, "ABEL.MSH", 64);
            test::PutFixed(p, ".\\TEX\\", 128);
        }
        test::Put32(p, used ? 1 : 0);
        if (used)
        {
            test::Put32(p, 0xF70E0);
            p.push_back(3);
            p.insert(p.end(), 3, 0);
            test::PutFixed(p, ".\\ANI\\", 128);
            test::PutFixed(p, "ABEL_IDLE.ANI", 64);
            p.push_back(2);
            p.insert(p.end(), 3, 0);
            for (std::uint32_t i = 0; i < 10; ++i)
            {
                test::Put32(p, i + 100);
            }
        }
    }
    return p;
}

struct MapPair
{
    Bytes m;
    Bytes n;
};

MapPair BuildMap()
{
    MapPair d;
    test::Put32(d.m, 1);
    test::Put32(d.n, 1);
    test::Put32(d.m, 7);
    test::PutFixed(d.m, "NeutralB", 32);
    test::PutFixed(d.n, "Bellato HQ", 64);
    test::PutFixed(d.m, ".\\map\\NeutralB\\NeutralB.BSP", 128);
    test::PutFixed(d.m, "Bel_Field.spr", 128);
    test::Put16(d.m, 180);
    test::Put32(d.m, 2);
    for (std::uint8_t extra : {std::uint8_t(0), std::uint8_t(2)})
    {
        Bytes record(kMapPortalStride, 0x11);
        record[kMapPortalExtraCountOffset] = extra;
        d.m.insert(d.m.end(), record.begin(), record.end());
    }
    test::PutFixed(d.n, "Gate A", 64);
    test::PutFixed(d.n, "Gate B", 64);
    d.m.insert(d.m.end(), 16, 0x22); // portal 1 extra: 8 * 2
    test::Put32(d.m, 1);
    d.m.insert(d.m.end(), kMapRecord96Stride, 0x33);
    test::Put32(d.m, 1);
    d.m.insert(d.m.end(), kMapRecord84Stride, 0x44);
    test::PutFixed(d.n, "Spot", 64);
    d.m.insert(d.m.end(), kMapTailBytes, 0x55);
    for (int block = 0; block < 2; ++block)
    {
        test::Put32(d.m, block == 0 ? 1 : 0);
        test::Put32(d.n, block == 0 ? 1 : 0);
        if (block == 0)
        {
            test::Put32(d.m, 3);
            test::Put32(d.m, 4);
            PutLengthText(d.m, "Area");
            test::Put32(d.m, 1);
            for (std::uint32_t v = 1; v <= 4; ++v)
            {
                test::Put32(d.m, v);
            }
            PutLengthText(d.n, "Sub text");
            PutLengthText(d.m, "blob");
        }
    }
    return d;
}

Bytes BuildUiHelp()
{
    Bytes p;
    test::Put32(p, 1);
    for (std::uint32_t v = 0; v < 3; ++v)
    {
        test::Put32(p, v + 1);
    }
    p.push_back(2);
    for (const std::string text : {"First", ""})
    {
        p.insert(p.end(), 12, 0x7);
        test::Put16(p, static_cast<std::uint16_t>(text.size()));
        test::PutText(p, text);
    }
    test::Put32(p, 0);
    return p;
}
} // namespace

SYN_TEST(ResourceTable, ParsesFieldsAndRequiresExactPayload)
{
    const Bytes payload = BuildResource();
    const auto parsed = ResourceTable::Parse(payload);
    SYN_REQUIRE(parsed);
    const ResourceTable& table = parsed.Value();
    SYN_CHECK_EQ(table.BoneCount(ResourceGroup::Monster), std::size_t(1));
    SYN_CHECK_EQ(table.MeshCount(ResourceGroup::Player), std::size_t(0));
    const ResourceBone bone = table.Bone(ResourceGroup::Monster, 0);
    SYN_CHECK_EQ(bone.scale, 1.5f);
    SYN_CHECK_EQ(bone.boneFile, std::string_view("ABEL.BN"));
    SYN_CHECK_EQ(bone.boxFile, std::string_view("ABEL.BBX"));
    const ResourceMesh mesh = table.Mesh(ResourceGroup::Monster, 0);
    SYN_CHECK_EQ(mesh.id, 0xF7u);
    SYN_CHECK_EQ(mesh.link, -1);
    SYN_CHECK_EQ(mesh.textureDirectory, std::string_view(".\\TEX\\"));
    const ResourceAni ani = table.Ani(ResourceGroup::Monster, 0);
    SYN_CHECK_EQ(ani.flag, std::uint8_t(3));
    SYN_CHECK_EQ(ani.linkCount, std::uint8_t(2));
    SYN_CHECK_EQ(ani.links[9], 109u);
    SYN_CHECK_EQ(ani.aniFile, std::string_view("ABEL_IDLE.ANI"));
    SYN_CHECK(table.Ani(ResourceGroup::Monster, 1).aniFile.empty());
    SYN_CHECK_EQ(ResourceGroupName(ResourceGroup::Force), std::string_view("Force"));
    SYN_CHECK_EQ(CountAcceptedMalformed(payload, [](auto s) { return ResourceTable::Parse(s).Ok(); }), 0);

    Bytes huge;
    test::Put32(huge, 0xFFFFFFFFu);
    huge.insert(huge.end(), 64, 0);
    SYN_CHECK(!ResourceTable::Parse(huge));
}

SYN_TEST(MapTable, ParsesLockStepAndRequiresBothExact)
{
    const MapPair d = BuildMap();
    const auto parsed = MapTable::Parse(d.m, d.n);
    SYN_REQUIRE(parsed);
    const MapTable& table = parsed.Value();
    SYN_REQUIRE(table.MapCount() == 1);
    const MapEntry& map = table.Map(0);
    SYN_CHECK_EQ(map.index, 7u);
    SYN_CHECK_EQ(map.code, std::string_view("NeutralB"));
    SYN_CHECK_EQ(map.name, std::string_view("Bellato HQ"));
    SYN_CHECK_EQ(map.word, std::uint16_t(180));
    SYN_REQUIRE(map.portals.size() == 2);
    SYN_CHECK(map.portals[0].extra.empty());
    SYN_CHECK_EQ(map.portals[1].extra.size(), std::size_t(16));
    SYN_CHECK_EQ(map.portals[1].name, std::string_view("Gate B"));
    SYN_CHECK_EQ(map.records96Count, 1u);
    SYN_REQUIRE(map.records84Names.size() == 1);
    SYN_CHECK_EQ(map.records84Names[0], std::string_view("Spot"));
    SYN_CHECK_EQ(map.tail.size(), kMapTailBytes);
    SYN_CHECK_EQ(*table.FindByCode("neutralb"), std::size_t(0));
    SYN_CHECK(!table.FindByCode("NeutralA").has_value());
    const MapAreaBlock& areas = table.AreaBlock(0);
    SYN_REQUIRE(areas.areas.size() == 1);
    SYN_CHECK_EQ(areas.areas[0].name, std::string_view("Area"));
    SYN_REQUIRE(areas.areas[0].subs.size() == 1);
    SYN_CHECK_EQ(areas.areas[0].subs[0].values[3], 4u);
    SYN_CHECK_EQ(areas.areas[0].subs[0].text, std::string_view("Sub text"));
    SYN_CHECK_EQ(areas.areas[0].blob.size(), std::size_t(4));
    SYN_CHECK(table.AreaBlock(1).areas.empty());

    SYN_CHECK_EQ(CountAcceptedMalformed(d.m, [&](auto s) { return MapTable::Parse(s, d.n).Ok(); }), 0);
    SYN_CHECK_EQ(CountAcceptedMalformed(d.n, [&](auto s) { return MapTable::Parse(d.m, s).Ok(); }), 0);
    MapPair counts = BuildMap();
    counts.n[0] = 2;
    SYN_CHECK(!MapTable::Parse(counts.m, counts.n));
}

SYN_TEST(LocaleTexts, StoreAndQuestTexts)
{
    Bytes store;
    test::Put32(store, 2);
    for (std::uint32_t i = 0; i < 2; ++i)
    {
        test::Put32(store, i);
        test::PutFixed(store, "WEAPON", 64);
        test::PutFixed(store, i == 0 ? "Green Eye" : "Blue", 64);
        PutLengthText(store, i == 0 ? std::string("Hello\0", 6) : std::string());
    }
    const auto rows = ParseStoreTexts(store);
    SYN_REQUIRE(rows);
    SYN_REQUIRE(rows.Value().size() == 2);
    SYN_CHECK_EQ(rows.Value()[0].name, std::string_view("Green Eye"));
    SYN_CHECK_EQ(rows.Value()[0].text, std::string_view("Hello"));
    SYN_CHECK(rows.Value()[1].text.empty());
    SYN_CHECK_EQ(CountAcceptedMalformed(store, [](auto s) { return ParseStoreTexts(s).Ok(); }), 0);

    Bytes quest;
    test::Put32(quest, 1);
    test::Put32(quest, 32);
    test::PutFixed(quest, "Quest Item", 32);
    test::Put32(quest, 2);
    test::Put32(quest, 16);
    for (std::uint32_t length : {3u, 0u})
    {
        test::Put32(quest, 1);
        test::Put32(quest, 2);
        test::Put32(quest, length);
        test::Put32(quest, 0);
    }
    test::PutText(quest, "abc");
    const auto parsed = ParseQuestTexts(quest);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().itemNames[0], std::string_view("Quest Item"));
    SYN_CHECK_EQ(parsed.Value().entryTexts[0], std::string_view("abc"));
    SYN_CHECK(parsed.Value().entryTexts[1].empty());
    SYN_CHECK_EQ(CountAcceptedMalformed(quest, [](auto s) { return ParseQuestTexts(s).Ok(); }), 0);
}

SYN_TEST(LocaleTexts, EventShipAndMonsterMessages)
{
    Bytes ship;
    for (std::uint32_t block = 0; block < 3; ++block)
    {
        test::Put32(ship, 1);
        test::Put32(ship, 64);
        test::PutFixed(ship, "Ship " + std::to_string(block), 64);
    }
    test::PutRecordArray(ship, 1, 20);
    test::Put32(ship, 1);
    PutLengthText(ship, "Depart");
    test::Put32(ship, 42);
    const auto parsed = ParseEventShipTexts(ship);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().names[2][0], std::string_view("Ship 2"));
    SYN_CHECK_EQ(parsed.Value().texts[0].text, std::string_view("Depart"));
    SYN_CHECK_EQ(parsed.Value().texts[0].value, 42u);
    SYN_CHECK_EQ(CountAcceptedMalformed(ship, [](auto s) { return ParseEventShipTexts(s).Ok(); }), 0);
    Bytes zeroLength = ship;
    zeroLength.resize(zeroLength.size() - 14);
    test::Put32(zeroLength, 0);
    test::Put32(zeroLength, 42);
    SYN_CHECK(!ParseEventShipTexts(zeroLength));

    Bytes monster;
    test::Put32(monster, 1);
    test::Put32(monster, 88);
    Bytes row(88, 0);
    row[4] = 2;
    row[8] = 3;
    row[84] = 2;
    monster.insert(monster.end(), row.begin(), row.end());
    test::PutText(monster, "hiyou");
    const auto messages = ParseMonsterMessages(monster);
    SYN_REQUIRE(messages);
    SYN_REQUIRE(messages.Value().messages[0].size() == 2);
    SYN_CHECK_EQ(messages.Value().messages[0][1], std::string_view("you"));
    SYN_CHECK_EQ(CountAcceptedMalformed(monster, [](auto s) { return ParseMonsterMessages(s).Ok(); }), 0);
    Bytes tooMany = monster;
    tooMany[8 + 84] = 11;
    SYN_CHECK(!ParseMonsterMessages(tooMany));
}

SYN_TEST(LocaleTexts, UiHelpSlotsUntilEnd)
{
    const Bytes payload = BuildUiHelp();
    const auto parsed = ParseUiHelp(payload);
    SYN_REQUIRE(parsed);
    SYN_REQUIRE(parsed.Value().slots.size() == 2);
    SYN_REQUIRE(parsed.Value().slots[0].size() == 1);
    SYN_CHECK_EQ(parsed.Value().slots[0][0].values[2], 3u);
    SYN_CHECK_EQ(parsed.Value().slots[0][0].entries[0].text, std::string_view("First"));
    SYN_CHECK(parsed.Value().slots[1].empty());
    int accepted = 0;
    for (std::size_t length = 0; length < payload.size(); ++length)
    {
        // A prefix that ends exactly on a slot boundary is a valid shorter file.
        const bool boundary = length == payload.size() - 4;
        const bool ok = ParseUiHelp(std::span<const std::uint8_t>(payload.data(), length)).Ok();
        accepted += ok != boundary ? 1 : 0;
    }
    SYN_CHECK_EQ(accepted, 0);
}
