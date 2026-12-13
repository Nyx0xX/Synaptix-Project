#include "TestHarness.h"

#include "assets/Wave11AssetLoaders.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

namespace
{
using Bytes = std::vector<std::uint8_t>;

void WriteFileBytes(const std::filesystem::path& p, const Bytes& data)
{
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

void WriteTextFile(const std::filesystem::path& p, const std::string& text)
{
    Bytes b(text.begin(), text.end());
    WriteFileBytes(p, b);
}

template <class T>
void AppendPod(Bytes& dst, const T& val)
{
    const auto* raw = reinterpret_cast<const std::uint8_t*>(&val);
    dst.insert(dst.end(), raw, raw + sizeof(T));
}

Bytes BuildMinimalValidBsp()
{
    std::array<Bytes, kBspDirectoryCount> sec{};
    // Entry 0: 1 plane normal (0, 1, 0)
    AppendPod(sec[0], core::Vec3{0.0f, 1.0f, 0.0f});
    // Entry 2: unused node 0 + root node 1 pointing to leaf 0
    BspNode n0{};
    BspNode n1{};
    n1.normalId = 0u;
    n1.front = -1;
    n1.back = -1;
    AppendPod(sec[2], n0);
    AppendPod(sec[2], n1);
    // Entry 3: leaf 0
    BspLeaf leaf0{};
    AppendPod(sec[3], leaf0);

    Bytes out;
    AppendPod(out, kBspVersion);
    std::uint32_t cursor = static_cast<std::uint32_t>(kBspHeaderBytes);
    for (std::size_t i = 0; i < kBspDirectoryCount; ++i)
    {
        DirectoryEntry de{};
        de.size = static_cast<std::uint32_t>(sec[i].size());
        de.storedOffset = de.size != 0u ? cursor : 0u;
        cursor += de.size;
        AppendPod(out, de);
    }
    for (const Bytes& s : sec)
    {
        out.insert(out.end(), s.begin(), s.end());
    }
    return out;
}

Bytes BuildMinimalValidEbp()
{
    Bytes out;
    AppendPod(out, kEbpVersion);
    for (std::size_t i = 0; i < kEbpDirectoryCount; ++i)
    {
        DirectoryEntry de{};
        AppendPod(out, de);
    }
    return out;
}

Bytes BuildMinimalValidR3e()
{
    std::array<Bytes, kR3eDirectoryCount> sec{};
    R3eCompHeader ch{};
    ch.type = 1u;
    AppendPod(sec[0], ch);

    Bytes out;
    AppendPod(out, kR3eVersion);
    const std::uint32_t identity = 0x1234u;
    AppendPod(out, identity);
    std::uint32_t cursor = static_cast<std::uint32_t>(kR3eHeaderBytes);
    for (std::size_t i = 0; i < kR3eDirectoryCount; ++i)
    {
        DirectoryEntry de{};
        de.size = static_cast<std::uint32_t>(sec[i].size());
        de.storedOffset = de.size != 0u ? cursor : 0u;
        cursor += de.size;
        AppendPod(out, de);
    }
    for (const Bytes& s : sec)
    {
        out.insert(out.end(), s.begin(), s.end());
    }
    return out;
}
} // namespace

SYN_TEST(Wave11Assets, TrapActionAnimSlotTableMatchesNativeSub45C790)
{
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x80000000u), 0);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x50000000u), 1);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x50000001u), 2);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x90000005u), 3);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x90000006u), 4);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x10000000u), 5);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x10000001u), 6);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x10000002u), 7);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x20000001u), 8);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x30000001u), 9);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x30000002u), 9);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0x60000001u), 10);
    SYN_CHECK_EQ(ResolveTrapActionAnimSlot(0xFFFFFFFFu), -1);
    SYN_CHECK_EQ(ComposeTrapAnimKey(0x25u, 8u, 2u), 0x00002582u);
}

SYN_TEST(Wave11Assets, PlanetZoneSectorLoaderLoadsBspEbpAndMstSlice)
{
    const std::filesystem::path tmp = ctx.TempDir();
    const std::filesystem::path zoneDir = tmp / "planetwar" / "Novus" / "Crag";
    const std::filesystem::path secDir = zoneDir / "Sec01";
    const std::filesystem::path texDir = zoneDir / "tex";

    WriteFileBytes(secDir / "Sec01.bsp", BuildMinimalValidBsp());
    WriteFileBytes(secDir / "Sec01.ebp", BuildMinimalValidEbp());
    WriteTextFile(texDir / "MainMaterial.mst", "*MATERIAL_NUM 2\n{\n  rock_0 0\n  sand_1 1\n}\n");
    WriteTextFile(texDir / "rock_0.mst", "light_map TRUE\nlayer_num 1\nlayer 0\n{\n  type 1\n  map_name rock.dds\n  alpha 255\n  color 255 255 255\n}\n");
    WriteTextFile(texDir / "sand_1.mst", "light_map FALSE\nlayer_num 1\nlayer 0\n{\n  type 1\n  map_name sand.dds\n  alpha 255\n  color 255 255 255\n}\n");

    // Load full material range
    const auto full = LoadPlanetZoneSector(tmp, "Novus", "Crag", "Sec01");
    SYN_REQUIRE(full);
    SYN_CHECK(full.Value().hasEbp);
    SYN_CHECK(full.Value().hasMainMaterial);
    SYN_CHECK_EQ(full.Value().materials.size(), std::size_t(2));
    SYN_CHECK_EQ(full.Value().materials[0].layers[0].mapName, std::string("rock.dds"));
    SYN_CHECK_EQ(full.Value().materials[1].layers[0].mapName, std::string("sand.dds"));

    // Load restricted material range [1..1] matching sub_8FC4F0 [start..end]
    const auto slice = LoadPlanetZoneSector(tmp, "Novus", "Crag", "Sec01", 1u, 1u);
    SYN_REQUIRE(slice);
    SYN_REQUIRE(slice.Value().materials.size() == std::size_t(1));
    SYN_CHECK_EQ(slice.Value().materials[0].layers[0].mapName, std::string("sand.dds"));
}

SYN_TEST(Wave11Assets, PlanetLevelSkyLoaderPrefersSky2ThenFallsBackToSky)
{
    const std::filesystem::path tmp = ctx.TempDir();

    // 1. Neither file exists -> clean found=false
    const auto missing = LoadPlanetLevelSky(tmp, "Novus");
    SYN_REQUIRE(missing);
    SYN_CHECK(!missing.Value().found);

    // 2. Only fallback sky/Novussky.r3e exists -> usesSky2 == false
    const PlanetSkyPaths paths = ResolvePlanetSkyPaths(tmp, "Novus");
    WriteFileBytes(paths.skyPath, BuildMinimalValidR3e());
    const auto fallback = LoadPlanetLevelSky(tmp, "Novus");
    SYN_REQUIRE(fallback);
    SYN_CHECK(fallback.Value().found);
    SYN_CHECK(!fallback.Value().usesSky2);
    SYN_CHECK_EQ(fallback.Value().skyEntity.identity, 0x1234u);

    // 3. Once sky2/Novussky2.r3e exists -> preferred with usesSky2 == true (sub_8FA610)
    WriteFileBytes(paths.sky2Path, BuildMinimalValidR3e());
    const auto primary = LoadPlanetLevelSky(tmp, "Novus");
    SYN_REQUIRE(primary);
    SYN_CHECK(primary.Value().found);
    SYN_CHECK(primary.Value().usesSky2);
}

SYN_TEST(Wave11Assets, RecallIniParserMatchesNativeSub755F70)
{
    // Synthetic whitespace-delimited triples testing bounds (<8, <82), first-entry-wins, and <256 path cap.
    const std::string longPath(256u, 'x');
    const std::string sample =
        "0\t5\t.\\Chef\\Eff\\Recall00\\Recall_lv01.EFF\n"
        "0\t5\t.\\Chef\\Eff\\Recall00\\DUPLICATE_IGNORED.EFF\n"
        "7 80 .\\Chef\\Eff\\75LV_Animus\\SISIS_FLARE.EFF\n"
        "8 5 .\\Chef\\Eff\\OUT_OF_RANGE_TYPE.EFF\n"
        "1 82 .\\Chef\\Eff\\OUT_OF_RANGE_LEVEL.EFF\n"
        "-1 5 .\\Chef\\Eff\\NEGATIVE_TYPE.EFF\n"
        "2 10 " +
        longPath + "\n";
    const Bytes sampleBytes(sample.begin(), sample.end());

    const auto parsed = ParseRecallIni(sampleBytes);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().entries.size(), std::size_t(2));
    SYN_CHECK_EQ(parsed.Value().Find(0u, 5u), std::string_view(".\\Chef\\Eff\\Recall00\\Recall_lv01.EFF"));
    SYN_CHECK_EQ(parsed.Value().Find(7u, 80u), std::string_view(".\\Chef\\Eff\\75LV_Animus\\SISIS_FLARE.EFF"));
    SYN_CHECK(parsed.Value().Find(2u, 10u).empty());
    SYN_CHECK(parsed.Value().Find(8u, 5u).empty());

    // Load from temp root + verify real RF 4.15 Chef/recall.ini when install directory is present.
    const std::filesystem::path tmp = ctx.TempDir();
    WriteTextFile(tmp / "Chef" / "recall.ini", sample);
    const auto fromDisk = LoadRecallIni(tmp);
    SYN_REQUIRE(fromDisk);
    SYN_CHECK_EQ(fromDisk.Value().entries.size(), std::size_t(2));

    const std::filesystem::path installRoot = "D:/Coding Zone/Synaptix_Project/RFO_AoP_415/Client";
    std::error_code ec;
    if (std::filesystem::is_regular_file(installRoot / "Chef" / "recall.ini", ec) && !ec)
    {
        const auto nativeRecall = LoadRecallIni(installRoot);
        SYN_REQUIRE(nativeRecall);
        SYN_CHECK_EQ(nativeRecall.Value().entries.size(), std::size_t(128));
        SYN_CHECK_EQ(nativeRecall.Value().Find(0u, 5u), std::string_view(".\\Chef\\Eff\\Recall00\\Recall_lv01.EFF"));
        SYN_CHECK_EQ(nativeRecall.Value().Find(7u, 80u),
                     std::string_view(".\\Chef\\Eff\\75LV_Animus\\SISIS_FLARE.EFF"));
    }
}

SYN_TEST(Wave11Assets, GradeEffectLoaderMatchesNativeSub779E50OffBBABEC)
{
    // Exact native off_BBABEC[0..3] ordering: Bgrade, Agrade, Cgrade, Dgrade.
    SYN_CHECK_EQ(kGradeEffectRelativePaths[0], std::string_view("Chef/GradeEffect/Bgrade.mst"));
    SYN_CHECK_EQ(kGradeEffectRelativePaths[1], std::string_view("Chef/GradeEffect/Agrade.mst"));
    SYN_CHECK_EQ(kGradeEffectRelativePaths[2], std::string_view("Chef/GradeEffect/Cgrade.mst"));
    SYN_CHECK_EQ(kGradeEffectRelativePaths[3], std::string_view("Chef/GradeEffect/Dgrade.mst"));

    const std::filesystem::path tmp = ctx.TempDir();
    WriteTextFile(tmp / "Chef" / "GradeEffect" / "Bgrade.mst",
                  ";comment\nlayer 0\n{\n  map_name .\\Chef\\GradeEffect\\Bgrade.dds\n  uv_scroll_u 1\n}\n");
    WriteTextFile(tmp / "Chef" / "GradeEffect" / "Cgrade.mst",
                  "layer 0\n{\n  map_name .\\Chef\\GradeEffect\\Cgrade.dds\n  uv_scale 0.5\n}\n");

    const auto partial = LoadGradeEffectMaterials(tmp);
    SYN_REQUIRE(partial);
    SYN_CHECK_EQ(partial.Value().loadedCount, std::size_t(2));
    SYN_CHECK(partial.Value().slots[0].loaded);
    SYN_CHECK(!partial.Value().slots[1].loaded);
    SYN_CHECK(partial.Value().slots[2].loaded);
    SYN_CHECK(!partial.Value().slots[3].loaded);
    SYN_CHECK_EQ(partial.Value().slots[0].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Bgrade.dds"));
    SYN_CHECK_EQ(partial.Value().slots[2].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Cgrade.dds"));

    const std::filesystem::path installRoot = "D:/Coding Zone/Synaptix_Project/RFO_AoP_415/Client";
    std::error_code ec;
    if (std::filesystem::is_regular_file(installRoot / "Chef" / "GradeEffect" / "Bgrade.mst", ec) && !ec)
    {
        const auto nativeGrades = LoadGradeEffectMaterials(installRoot);
        SYN_REQUIRE(nativeGrades);
        SYN_CHECK_EQ(nativeGrades.Value().loadedCount, std::size_t(4));
        SYN_CHECK_EQ(nativeGrades.Value().slots[0].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Bgrade.dds"));
        SYN_CHECK_EQ(nativeGrades.Value().slots[1].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Agrade.dds"));
        SYN_CHECK_EQ(nativeGrades.Value().slots[2].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Cgrade.dds"));
        SYN_CHECK_EQ(nativeGrades.Value().slots[3].layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Dgrade.dds"));
    }
}
