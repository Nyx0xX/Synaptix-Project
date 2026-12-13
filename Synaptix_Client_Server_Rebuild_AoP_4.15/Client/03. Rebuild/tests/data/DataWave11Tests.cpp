#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/DataWave11Parity.h"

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

void PushFixedString(std::vector<std::uint8_t>& out, std::string_view text, std::size_t width)
{
    const std::size_t n = std::min(text.size(), width);
    out.insert(out.end(), text.begin(), text.begin() + static_cast<std::ptrdiff_t>(n));
    out.resize(out.size() + (width - n), 0u);
}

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

SYN_TEST(DataWave11, SyntheticQbiTutorialBundleAndPathResolver)
{
    // Build synthetic 2-section .scp binary stream matching sub_428900 (.c:152719)
    std::vector<std::uint8_t> scp;
    PushU32(scp, 2u); // 2 sections

    // Section 0: id=0, name="TutorialStart", 2 nodes (Wait opcode 5 [12B], Ui opcode 19 [8B])
    PushU32(scp, 0u);
    PushFixedString(scp, "TutorialStart", kQbiSectionNameBytes);
    PushU16(scp, 2u);
    PushU8(scp, 5u);
    for (std::uint8_t i = 0; i < 12u; ++i)
    {
        PushU8(scp, i);
    }
    PushU8(scp, 19u);
    for (std::uint8_t i = 0; i < 8u; ++i)
    {
        PushU8(scp, static_cast<std::uint8_t>(0x10u + i));
    }

    // Section 1: id=7, name="CombatIntro", 1 node (Combat opcode 35 [20B])
    PushU32(scp, 7u);
    PushFixedString(scp, "CombatIntro", kQbiSectionNameBytes);
    PushU16(scp, 1u);
    PushU8(scp, 35u);
    for (std::uint8_t i = 0; i < 20u; ++i)
    {
        PushU8(scp, static_cast<std::uint8_t>(0x30u + i));
    }

    const auto parsed = QbiTutorialBundle::Parse(scp);
    SYN_REQUIRE(parsed);
    const QbiTutorialBundle& bundle = parsed.Value();
    SYN_CHECK(bundle.ConsumedExactly());
    SYN_CHECK_EQ(bundle.SectionCount(), static_cast<std::size_t>(2));
    SYN_CHECK_EQ(bundle.TotalNodeCount(), static_cast<std::size_t>(3));

    const QbiTutorialSection* sec0 = bundle.FindSectionByName("TutorialStart");
    SYN_REQUIRE(sec0 != nullptr);
    SYN_CHECK_EQ(sec0->id, 0u);
    SYN_CHECK_EQ(sec0->nodes.size(), static_cast<std::size_t>(2));
    SYN_CHECK_EQ(static_cast<int>(sec0->nodes[0].kind), static_cast<int>(QbiNodeKind::Wait));
    SYN_CHECK_EQ(static_cast<int>(sec0->nodes[1].kind), static_cast<int>(QbiNodeKind::Ui));

    const QbiTutorialSection* sec1 = bundle.FindSectionById(7u);
    SYN_REQUIRE(sec1 != nullptr);
    SYN_CHECK_EQ(sec1->name, "CombatIntro");
    SYN_CHECK_EQ(static_cast<int>(sec1->nodes[0].kind), static_cast<int>(QbiNodeKind::Combat));

    // Verify sub_4A3A70 race/class .scp filename resolver
    SYN_CHECK_EQ(FormatTutorialScriptFilename(0u, 0u).value_or(""), "bw.scp"); // Bellato male Warrior
    SYN_CHECK_EQ(FormatTutorialScriptFilename(1u, 2u).value_or(""), "bf.scp"); // Bellato female Spiritualist
    SYN_CHECK_EQ(FormatTutorialScriptFilename(2u, 1u).value_or(""), "cr.scp"); // Cora male Ranger
    SYN_CHECK_EQ(FormatTutorialScriptFilename(3u, 3u).value_or(""), "cs.scp"); // Cora female Specialist
    SYN_CHECK_EQ(FormatTutorialScriptFilename(4u, 0u).value_or(""), "aw.scp"); // Accretia Warrior
    SYN_CHECK(!FormatTutorialScriptFilename(6u, 0u).has_value());  // Invalid race
    SYN_CHECK(!FormatTutorialScriptFilename(0u, 4u).has_value());  // Invalid baseClass
}

SYN_TEST(DataWave11, ItemField148ByteTag164AndSkillForceEffectQueries)
{
    // 1. sub_462F20: eligible vs ineligible Item.edf table codes & field @148
    std::array<std::uint8_t, 180> row{};
    row[kItemTableCodeOffset] = 6u; // Weapon (eligible via sub_4632C0: 1..10)
    row[148] = 0x78u;
    row[149] = 0x56u;
    row[150] = 0x34u;
    row[151] = 0x12u;
    SYN_CHECK(IsItemTableField148Eligible(6u));
    SYN_CHECK(IsItemTableField148Eligible(0x0Du));  // Potion
    SYN_CHECK(IsItemTableField148Eligible(0x1Bu));  // SiegeKit
    SYN_CHECK(IsItemTableField148Eligible(0x24u));  // Coupon
    SYN_CHECK(!IsItemTableField148Eligible(0u));    // Face (ineligible)
    SYN_CHECK(!IsItemTableField148Eligible(0x0Bu)); // Bullet (ineligible)
    SYN_CHECK(!IsItemTableField148Eligible(0x10u)); // Ore (ineligible)
    SYN_CHECK_EQ(ReadItemTableField148(row), 0x12345678u);

    row[kItemTableCodeOffset] = 0x10u; // Ore -> must return 0
    SYN_CHECK_EQ(ReadItemTableField148(row), 0u);

    // 2. sub_463D90: byte tag array @165 with count @164
    row[kItemByteTagCountOffset] = 3u;
    row[165] = 4u;
    row[166] = 9u;
    row[167] = 12u;
    SYN_CHECK(ItemRowContainsByteTagAt164(row, 4u));
    SYN_CHECK(ItemRowContainsByteTagAt164(row, 12u));
    SYN_CHECK(!ItemRowContainsByteTagAt164(row, 7u));
    const std::array<std::uint8_t, 2> candidates = {7u, 9u};
    SYN_CHECK(ItemRowMatchesAnyByteTagAt164(row, candidates));

    // Oversized count must stay bounds-safe
    row[kItemByteTagCountOffset] = 255u;
    SYN_CHECK(!ItemRowContainsByteTagAt164(row, 0xEEu));

    // 3. sub_466440, sub_4664B0, sub_4667D0, sub_466260
    SkillForceEntry sf;
    sf.group = SkillForceGroup::Force;
    sf.effects[0].effectCode = 4u;
    sf.effects[0].levelFlags = {10u, 20u, 30u, 40u, 50u, 60u, 70u};
    sf.effects[2].effectCode = 3u; // Debuff continuance
    sf.effects[2].levelFlags = {1u, 1u, 2u, 2u, 3u, 3u, 4u};

    SYN_CHECK(SkillForceHasEffectCode(sf, 4u));
    SYN_CHECK(SkillForceHasEffectCode(sf, 3u));
    SYN_CHECK(!SkillForceHasEffectCode(sf, 2u));
    SYN_CHECK_EQ(static_cast<int>(SkillForceContinuanceEffectCode(sf)), 3);

    SYN_CHECK_EQ(ComputeEffectiveSkillForceLevel(SkillForceGroup::ClassSkill, 5u, 2u), static_cast<std::uint8_t>(1u));
    SYN_CHECK_EQ(ComputeEffectiveSkillForceLevel(SkillForceGroup::Force, 5u, 4u), static_cast<std::uint8_t>(7u));
    SYN_CHECK_EQ(ComputeEffectiveSkillForceLevel(SkillForceGroup::Force, 5u, 4u, true), static_cast<std::uint8_t>(5u));

    SYN_CHECK(SkillForceHasEffectLevelFlag(sf, 4u, 3u, 30u));
    SYN_CHECK(!SkillForceHasEffectLevelFlag(sf, 4u, 3u, 40u));
    SYN_CHECK(SkillForceHasEffectLevelFlag(sf, 3u, 7u, 4u));
}

SYN_TEST(DataWave11, LiveInstallAll11TutorialScpBundlesAndSkillForce)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path enPh = *ctx.AssetRoot() / "DataTable" / "en-ph";
    if (!std::filesystem::exists(enPh))
    {
        SYN_SKIP("DataTable/en-ph directory not present in asset root");
        return;
    }

    // Verify all 11 live race/class tutorial .scp bundles parse with 0 leftover bytes
    struct RaceClassPair
    {
        std::uint8_t raceSex;
        std::uint8_t baseClass;
    };
    const std::array<RaceClassPair, 11> validCombos = {{
        {0u, 0u}, {0u, 1u}, {0u, 2u}, {0u, 3u}, // bw, br, bf, bs
        {2u, 0u}, {2u, 1u}, {2u, 2u}, {2u, 3u}, // cw, cr, cf, cs
        {4u, 0u}, {4u, 1u}, {4u, 3u},           // aw, ar, as (Accretia has no Force)
    }};

    for (const RaceClassPair& combo : validCombos)
    {
        const auto loaded = LoadTutorialScriptForAvatar(enPh, combo.raceSex, combo.baseClass);
        SYN_REQUIRE(loaded);
        const QbiTutorialBundle& bundle = loaded.Value()->bundle;
        SYN_CHECK(bundle.ConsumedExactly());
        SYN_CHECK(bundle.SectionCount() >= 8u);
        SYN_CHECK(bundle.TotalNodeCount() >= 400u);
        SYN_CHECK(bundle.FindSectionByName("TutorialStart") != nullptr);
    }

    // Verify live SkillForce.edf continuance buff/debuff classification (sub_466440 / sub_4664B0)
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const auto sfLoaded =
        LoadSkillForceTables(FindFile(dataTable, "SkillForce.edf"), FindFile(enPh, "NDSkillForce.edf"));
    SYN_REQUIRE(sfLoaded);
    std::size_t buffCount = 0;
    std::size_t debuffCount = 0;
    for (std::size_t i = 0; i < sfLoaded.Value()->table.Count(); ++i)
    {
        const std::int8_t code = SkillForceContinuanceEffectCode(sfLoaded.Value()->table.Entry(i));
        if (code == 2)
        {
            ++buffCount;
        }
        else if (code == 3)
        {
            ++debuffCount;
        }
    }
    SYN_CHECK(buffCount > 0u);
    SYN_CHECK(debuffCount > 0u);
}
