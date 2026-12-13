#include "TestHarness.h"

#include "assets/DdsFile.h"
#include "assets/EffectTimelineEvaluator.h"
#include "assets/MapFiles.h"
#include "assets/MiscAssets.h"
#include "assets/ModelFiles.h"
#include "assets/MstMaterialParser.h"
#include "assets/RfsArchive.h"
#include "core/File.h"
#include "core/Text.h"
#include "data/DataTestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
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

void PutF32(Bytes& out, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, 4);
    test::Put32(out, bits);
}

template <class T>
void PutPod(Bytes& out, const T& value)
{
    const auto* raw = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), raw, raw + sizeof(T));
}

Bytes MakePlainDds(std::uint32_t w, std::uint32_t h)
{
    Bytes dds(128, 0);
    std::memcpy(dds.data(), "DDS ", 4);
    dds[4] = 124;
    std::memcpy(dds.data() + 12, &h, 4);
    std::memcpy(dds.data() + 16, &w, 4);
    std::uint32_t mips = 1;
    std::memcpy(dds.data() + 28, &mips, 4);
    std::uint32_t pflags = 0x4u;
    std::memcpy(dds.data() + 80, &pflags, 4);
    std::memcpy(dds.data() + 84, "DXT1", 4);
    const std::size_t blocks = std::max<std::size_t>(1, (w + 3) / 4) * std::max<std::size_t>(1, (h + 3) / 4);
    dds.resize(128 + blocks * 8, 0x55);
    return dds;
}

Bytes BuildSyntheticBsp(bool nonCanonicalOffsets)
{
    std::array<Bytes, kBspDirectoryCount> sec;

    // Entry 0: 1 plane normal (12 B)
    PutF32(sec[0], 0.0f);
    PutF32(sec[0], 1.0f);
    PutF32(sec[0], 0.0f);

    // Entry 1: CFaceId (face 0)
    test::Put32(sec[1], 0u);

    // Entry 2: Node 0 (unused) + Node 1 (root pointing to leaf 0)
    BspNode n0{};
    BspNode n1{};
    n1.normalId = 0;
    n1.d = 0.0f;
    n1.front = -1; // leaf 0
    n1.back = -1;  // leaf 0
    PutPod(sec[2], n0);
    PutPod(sec[2], n1);

    // Entry 3: Leaf 0
    BspLeaf leaf{};
    leaf.type = 0;
    leaf.faceNum = 1;
    leaf.faceStartId = 0;
    leaf.matGroupNum = 1;
    leaf.matGroupStartId = 0;
    PutPod(sec[3], leaf);

    // Entry 4: MatListInLeaf
    test::Put16(sec[4], 0);

    // Entry 5: 1 animated object with 1 pos key
    BspAniObject obj{};
    obj.frames = 30;
    obj.posCount = 1;
    obj.posOffset = 0;
    PutPod(sec[5], obj);

    // Entry 6: Track (16 B pos key)
    BspPosKey pk{0.0f, {1.0f, 2.0f, 3.0f}};
    PutPod(sec[6], pk);

    // Entry 45: FVertex (3 vertices) & Entry 46: VertexColor (3 x u32)
    for (int i = 0; i < 3; ++i)
    {
        PutF32(sec[45], static_cast<float>(i));
        PutF32(sec[45], 0.0f);
        PutF32(sec[45], static_cast<float>(i * 2));
        test::Put32(sec[46], 0xFFFFFFFFu);
    }

    // Entry 47 UV, Entry 48 LgtUV, Entry 51 VertexId (3 items)
    for (std::uint32_t i = 0; i < 3; ++i)
    {
        PutF32(sec[47], static_cast<float>(i) * 0.5f);
        PutF32(sec[47], 0.25f);
        test::Put16(sec[48], static_cast<std::uint16_t>(i * 100));
        test::Put16(sec[48], 16384);
        test::Put32(sec[51], i);
    }

    // Entry 49 Face, Entry 50 FaceId
    BspFace face{3, 0};
    PutPod(sec[49], face);
    test::Put32(sec[50], 0u);

    // Entry 52 ReadMatGroup
    BspMatGroup mg{};
    mg.attr = 0x2000;
    mg.faceNum = 1;
    mg.faceStartId = 0;
    mg.mtlId = 0;
    mg.lgtId = 0;
    mg.objectId = 1;
    PutPod(sec[52], mg);

    Bytes out;
    test::Put32(out, kBspVersion);
    std::uint32_t seqPos = static_cast<std::uint32_t>(kBspHeaderBytes);
    for (std::size_t i = 0; i < kBspDirectoryCount; ++i)
    {
        const std::uint32_t sz = static_cast<std::uint32_t>(sec[i].size());
        const std::uint32_t storedOff = (nonCanonicalOffsets && sz != 0) ? 999999u : seqPos;
        test::Put32(out, storedOff);
        test::Put32(out, sz);
        seqPos += sz;
    }
    for (const Bytes& s : sec)
    {
        out.insert(out.end(), s.begin(), s.end());
    }
    return out;
}

Bytes BuildSyntheticEbp()
{
    std::array<Bytes, kEbpDirectoryCount> sec;
    // 0: 2 CFVertex
    PutF32(sec[0], 0.0f); PutF32(sec[0], 0.0f); PutF32(sec[0], 0.0f);
    PutF32(sec[0], 10.0f); PutF32(sec[0], 0.0f); PutF32(sec[0], 0.0f);
    // 1: 1 CFLine
    EbpCollisionLine line{1, 0, 1, 50.0f, 0, 0};
    PutPod(sec[1], line);
    // 2: CFLineId
    test::Put16(sec[2], 0);
    // 3: CFLeaf
    EbpLeafSpan cfLeaf{0, 1};
    PutPod(sec[3], cfLeaf);
    // 4: EntityList (84 B)
    sec[4].resize(84, 0);
    sec[4][0] = 0;
    sec[4][1] = 1;
    std::memcpy(sec[4].data() + 2, "tree.r3e", 8);
    // 5: EntityID -> placement 0
    test::Put16(sec[5], 0);
    // 6: LeafEntityList
    EbpLeafSpan leafEnt{0, 1};
    PutPod(sec[6], leafEnt);
    // 7: SoundEntityID -> soundPlacement 0
    test::Put16(sec[7], 0);
    // 8: LeafSoundEntityList
    EbpSoundLeafSpan leafSnd{0, 1};
    PutPod(sec[8], leafSnd);
    // 27: placement
    EbpEntityPlacement pl{};
    pl.entityDefId = 0;
    pl.scale = 1.0f;
    PutPod(sec[27], pl);
    // 28: sound name (64 B)
    test::PutFixed(sec[28], "wind.wav", 64);
    // 29: sound placement
    EbpSoundPlacement sp{};
    sp.soundDefId = 0;
    PutPod(sec[29], sp);

    Bytes out;
    test::Put32(out, kEbpVersion);
    std::uint32_t seqPos = static_cast<std::uint32_t>(kEbpHeaderBytes);
    for (std::size_t i = 0; i < kEbpDirectoryCount; ++i)
    {
        const std::uint32_t sz = static_cast<std::uint32_t>(sec[i].size());
        test::Put32(out, seqPos);
        test::Put32(out, sz);
        seqPos += sz;
    }
    for (const Bytes& s : sec)
    {
        out.insert(out.end(), s.begin(), s.end());
    }
    return out;
}
} // namespace

SYN_TEST(MapFiles, BspSequentialScheduleAndValidation)
{
    const Bytes canonical = BuildSyntheticBsp(false);
    const auto parsed = ParseBsp(canonical);
    SYN_REQUIRE(parsed);
    SYN_CHECK(parsed.Value().hasCanonicalOffsets);
    SYN_CHECK_EQ(parsed.Value().planes.size(), std::size_t(1));
    SYN_CHECK_EQ(parsed.Value().nodes.size(), std::size_t(2));
    SYN_CHECK_EQ(parsed.Value().leaves.size(), std::size_t(1));
    SYN_CHECK_EQ(parsed.Value().matGroups.size(), std::size_t(1));

    // Must succeed even when header stored offsets are bogus/overlapping (Dungeon00 behavior).
    const Bytes nonCanonical = BuildSyntheticBsp(true);
    const auto parsed2 = ParseBsp(nonCanonical);
    SYN_REQUIRE(parsed2);
    SYN_CHECK(!parsed2.Value().hasCanonicalOffsets);
    SYN_CHECK_EQ(parsed2.Value().fVertices.size(), std::size_t(3));

    // Negative tests: bad version, truncated, out-of-range plane normalId
    Bytes badVer = canonical;
    badVer[0] = 38;
    SYN_CHECK(!ParseBsp(badVer));
    Bytes truncated = canonical;
    truncated.pop_back();
    SYN_CHECK(!ParseBsp(truncated));
    Bytes badNode = canonical;
    badNode[kBspHeaderBytes + 12 + 4 + 24] = 9; // node 1 normalId = 9 (>= 1)
    SYN_CHECK(!ParseBsp(badNode));
}

SYN_TEST(MapFiles, EbpAndR3mAndR3tAndR3xAndR3eAndCamAndSpt)
{
    // EBP
    const Bytes ebpBytes = BuildSyntheticEbp();
    const auto ebp = ParseEbp(ebpBytes);
    SYN_REQUIRE(ebp);
    SYN_CHECK_EQ(ebp.Value().entityDefs[0].name, std::string("tree.r3e"));
    SYN_CHECK_EQ(ebp.Value().soundNames[0], std::string("wind.wav"));
    Bytes badEbp = ebpBytes;
    badEbp.pop_back();
    SYN_CHECK(!ParseEbp(badEbp));

    // R3M
    Bytes r3mBytes;
    PutF32(r3mBytes, 1.1f);
    test::Put32(r3mBytes, 1);
    test::Put32(r3mBytes, 1);
    test::Put32(r3mBytes, kR3mFlagLightmap);
    test::Put32(r3mBytes, static_cast<std::uint32_t>(-1));
    PutF32(r3mBytes, 1.0f);
    test::PutFixed(r3mBytes, "stone_wall", 128);
    R3mLayer layer{};
    layer.surface = 0;
    PutPod(r3mBytes, layer);
    const auto r3m = ParseR3m(r3mBytes);
    SYN_REQUIRE(r3m);
    SYN_CHECK_EQ(r3m.Value().materials[0].name, std::string("stone_wall"));
    Bytes badR3m = r3mBytes;
    badR3m.pop_back();
    SYN_CHECK(!ParseR3m(badR3m));

    // R3T named (with locked DDS) + lightmap (nameless)
    Bytes dds = MakePlainDds(4, 4);
    Bytes lockedDds = dds;
    UnlockDdsHeader(std::span<std::uint8_t, kDdsHeaderBytes>(lockedDds.data(), kDdsHeaderBytes));

    Bytes r3tNamed;
    PutF32(r3tNamed, 1.2f);
    test::Put32(r3tNamed, 1);
    test::PutFixed(r3tNamed, "stone.dds", 128);
    test::Put32(r3tNamed, static_cast<std::uint32_t>(lockedDds.size()));
    r3tNamed.insert(r3tNamed.end(), lockedDds.begin(), lockedDds.end());
    const auto r3t = ParseR3t(r3tNamed);
    SYN_REQUIRE(r3t);
    SYN_CHECK(r3t.Value().hasNameTable);
    SYN_CHECK_EQ(r3t.Value().entries[0].name, std::string("stone.dds"));
    SYN_CHECK(r3t.Value().entries[0].dds.wasLocked);
    SYN_CHECK_EQ(r3t.Value().Slice(r3tNamed, 0).size(), lockedDds.size());

    Bytes r3tLgt;
    PutF32(r3tLgt, 1.1f);
    test::Put32(r3tLgt, 1);
    test::Put32(r3tLgt, static_cast<std::uint32_t>(dds.size()));
    r3tLgt.insert(r3tLgt.end(), dds.begin(), dds.end());
    const auto lgt = ParseR3t(r3tLgt);
    SYN_REQUIRE(lgt);
    SYN_CHECK(!lgt.Value().hasNameTable);
    SYN_CHECK(!lgt.Value().entries[0].dds.wasLocked);
    const auto emptyR3t = ParseR3t({});
    SYN_REQUIRE(!emptyR3t);
    SYN_CHECK(emptyR3t.GetError().message.starts_with(kEmptyR3tError));

    // R3X
    Bytes r3xBytes(kR3xSizeFull, 0);
    const float v11 = 1.1f;
    std::memcpy(r3xBytes.data(), &v11, 4);
    std::uint32_t r3xFlag = 0x05;
    std::memcpy(r3xBytes.data() + 4, &r3xFlag, 4);
    const auto r3x = ParseR3x(r3xBytes);
    SYN_REQUIRE(r3x);
    SYN_CHECK_EQ(r3x.Value().flag, 0x05u);
    r3xBytes.push_back(0);
    SYN_CHECK(!ParseR3x(r3xBytes));

    // R3E (22-byte MatGroup, 88-byte Object)
    std::array<Bytes, kR3eDirectoryCount> r3eSec;
    R3eCompHeader ch{};
    ch.type = 0x8000;
    ch.scale = 127.0f;
    ch.uvMin = 0.0f;
    ch.uvMax = 1.0f;
    PutPod(r3eSec[0], ch);
    for (int i = 0; i < 3; ++i)
    {
        r3eSec[1].push_back(static_cast<std::uint8_t>(i * 10));
        r3eSec[1].push_back(0);
        r3eSec[1].push_back(0);
        test::Put32(r3eSec[2], 0xFFFFFFFFu);
        test::Put16(r3eSec[3], 0);
        test::Put16(r3eSec[3], 0);
        test::Put16(r3eSec[6], static_cast<std::uint16_t>(i));
    }
    BspFace r3eFace{3, 0};
    PutPod(r3eSec[4], r3eFace);
    test::Put16(r3eSec[5], 0);
    R3eMatGroup r3eMg{1, 0, 0, 0, {}, {}};
    PutPod(r3eSec[7], r3eMg);
    Bytes r3eBytes;
    test::Put32(r3eBytes, kR3eVersion);
    test::Put32(r3eBytes, 0);
    std::uint32_t r3eOff = static_cast<std::uint32_t>(kR3eHeaderBytes);
    for (const Bytes& s : r3eSec)
    {
        test::Put32(r3eBytes, r3eOff);
        test::Put32(r3eBytes, static_cast<std::uint32_t>(s.size()));
        r3eOff += static_cast<std::uint32_t>(s.size());
    }
    for (const Bytes& s : r3eSec) r3eBytes.insert(r3eBytes.end(), s.begin(), s.end());
    const auto r3e = ParseR3e(r3eBytes);
    SYN_REQUIRE(r3e);
    SYN_CHECK_EQ(r3e.Value().vertices.size(), std::size_t(3));
    SYN_CHECK(std::fabs(r3e.Value().vertices[1].x - 10.0f) < 1e-4f);
    r3eBytes.pop_back();
    SYN_CHECK(!ParseR3e(r3eBytes));

    // CAM
    Bytes camBytes;
    PutF32(camBytes, 1.2f);
    test::Put32(camBytes, 1);
    test::Put32(camBytes, 0);
    test::Put32(camBytes, 100);
    test::PutFixed(camBytes, "IntroCam", 64);
    PutF32(camBytes, 0.9f);
    PutF32(camBytes, 100.0f);
    test::Put32(camBytes, 1);
    for (int i = 0; i < 16 + 3 + 4; ++i) PutF32(camBytes, 0.0f);
    test::Put32(camBytes, 1); // posCount
    test::Put32(camBytes, 0); // rotCount
    BspPosKey cpk{0.0f, {1.0f, 2.0f, 3.0f}};
    PutPod(camBytes, cpk);
    test::Put32(camBytes, 1); // dummyCount
    test::PutFixed(camBytes, "Dummy01", 64);
    test::PutFixed(camBytes, "NULL", 64);
    for (int i = 0; i < 16 + 3 + 4; ++i) PutF32(camBytes, 0.0f);
    test::Put32(camBytes, 0);
    test::Put32(camBytes, 0);
    const auto cam = ParseCam(camBytes);
    SYN_REQUIRE(cam);
    SYN_CHECK_EQ(cam.Value().cameras[0].name, std::string("IntroCam"));
    SYN_CHECK_EQ(cam.Value().dummies[0].objectName, std::string("Dummy01"));
    camBytes.pop_back();
    SYN_CHECK(!ParseCam(camBytes));

    // MapHelperSpt
    const std::string extText =
        "; comment\n"
        "script_begin\n"
        "[HelperObjectBegin]\n"
        "*town_zone -10 -20 -30 10 20 30\n"
        "  -music\n"
        "  -id 7\n"
        "  -fog_color 10 20 30\n"
        "  -fog_start 100.5\n"
        "  -fog_end 900.5\n"
        "  -node_tm 1 0 0 0 0 1 0 0 0 0 1 0 5 6 7 1\n"
        "[HelperObjectEnd]\n"
        "script_end\n";
    const auto spt = ParseMapHelperSpt(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(extText.data()), extText.size()));
    SYN_REQUIRE(spt);
    SYN_REQUIRE(spt.Value().records.size() == std::size_t(1));
    SYN_CHECK_EQ(spt.Value().records[0].name, std::string("town_zone"));
    SYN_CHECK((spt.Value().records[0].flags & kMapHelperMusic) != 0);
    SYN_CHECK_EQ(spt.Value().records[0].id, 7);
    SYN_CHECK_EQ(spt.Value().records[0].transform[12], 5.0f);
}

SYN_TEST(MiscAssets, SprSoundEffectAndEff)
{
    // SPR (native 1.1f + Synaptix radar 1)
    for (bool radar : {false, true})
    {
        Bytes sprBytes;
        if (radar)
        {
            test::Put32(sprBytes, 1);
        }
        else
        {
            PutF32(sprBytes, 1.1f);
        }
        test::Put32(sprBytes, 1);
        test::Put32(sprBytes, 1);
        test::Put32(sprBytes, 21); // A8R8G8B8
        test::Put32(sprBytes, 2);
        test::Put32(sprBytes, 2);
        test::Put32(sprBytes, 2);
        test::Put32(sprBytes, 2);
        test::Put32(sprBytes, 16);
        sprBytes.resize(sprBytes.size() + 16, 0xCC);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        SYN_CHECK_EQ(spr.Value().synaptixRadarFormat, radar);
        SYN_CHECK_EQ(spr.Value().FramePixels(sprBytes, 0, 0).size(), std::size_t(16));
        sprBytes.pop_back();
        SYN_CHECK(!ParseSpr(sprBytes));
    }

    // WaveList & BGMList
    const std::string waveText =
        "; header\n"
        "[WaveList]\n"
        "=======\n"
        "100 .\\Snd\\Force\\cast.wav\n"
        "0x6F00000F .\\Snd\\Loop.wav loop ; trailing\n";
    const auto wave = ParseWaveListSpt(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(waveText.data()), waveText.size()));
    SYN_REQUIRE(wave);
    SYN_REQUIRE(wave.Value().entries.size() == std::size_t(2));
    SYN_CHECK_EQ(wave.Value().entries[0].id, 100u);
    SYN_CHECK(!wave.Value().entries[0].loop);
    SYN_CHECK_EQ(wave.Value().entries[1].id, 0x6F00000Fu);
    SYN_CHECK(wave.Value().entries[1].loop);
    SYN_CHECK(wave.Value().FindFirst(0x6F00000Fu) != nullptr);

    // EFF
    Bytes effBytes(176, 0);
    effBytes[0] = 176;
    effBytes[2] = 2;
    std::memcpy(effBytes.data() + 3, "SILVER.DDS", 10);
    const auto eff = ParseEffFile(effBytes);
    SYN_REQUIRE(eff);
    SYN_CHECK_EQ(eff.Value().recordStride, std::uint16_t(176));
    SYN_CHECK_EQ(eff.Value().records[0].texture0, std::string("SILVER.DDS"));
    effBytes.pop_back();
    SYN_CHECK(!ParseEffFile(effBytes));
}

namespace
{
Bytes BuildSyntheticRfs(const std::vector<std::pair<std::string, Bytes>>& entries)
{
    Bytes out;
    test::Put32(out, static_cast<std::uint32_t>(entries.size()));
    std::uint32_t offset = static_cast<std::uint32_t>(4u + entries.size() * kRfsEntryBytes);
    for (const auto& [name, payload] : entries)
    {
        test::PutFixed(out, name, kRfsNameBytes);
        test::Put32(out, offset);
        test::Put32(out, static_cast<std::uint32_t>(payload.size()));
        offset += static_cast<std::uint32_t>(payload.size());
    }
    for (const auto& [name, payload] : entries)
    {
        (void)name;
        out.insert(out.end(), payload.begin(), payload.end());
    }
    return out;
}

Bytes BuildSingleFrameSpr(std::uint32_t format, std::uint32_t xs, std::uint32_t ys, std::uint32_t xl, std::uint32_t yl,
                          const Bytes& pixels)
{
    Bytes out;
    PutF32(out, 1.1f);
    test::Put32(out, 1u); // actionCount
    test::Put32(out, 1u); // frameCount
    test::Put32(out, format);
    test::Put32(out, xs);
    test::Put32(out, ys);
    test::Put32(out, xl);
    test::Put32(out, yl);
    test::Put32(out, static_cast<std::uint32_t>(pixels.size()));
    out.insert(out.end(), pixels.begin(), pixels.end());
    return out;
}

void WriteBytesFile(const std::filesystem::path& path, const Bytes& data)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}
} // namespace

SYN_TEST(MiscAssets, RfsArchiveHashIndexParityAndMove)
{
    const Bytes rfsBytes = BuildSyntheticRfs({
        {"Hero_Body.MSH", {0x11, 0x22}},
        {"Weapon_Sword.DDS", {0x33, 0x44, 0x55}},
        {"hero_body.msh", {0x99}}, // duplicate case variant: index 0 must still win
        {"Idle_Loop.ANI", {0x66}},
    });

    auto parsed = RfsArchive::FromBytes(rfsBytes);
    SYN_REQUIRE(parsed);

    const RfsArchive& arch = parsed.Value();
    SYN_CHECK_EQ(arch.EntryCount(), std::size_t(4));
    SYN_CHECK_EQ(arch.Find("HERO_BODY.msh").value_or(999u), std::size_t(0));
    SYN_CHECK_EQ(arch.Find("hero_body.MSH").value_or(999u), std::size_t(0));
    SYN_CHECK_EQ(arch.Find("weapon_sword.dds").value_or(999u), std::size_t(1));
    SYN_CHECK_EQ(arch.Find("IDLE_LOOP.ANI").value_or(999u), std::size_t(3));
    SYN_CHECK(!arch.Find("nonexistent.msh").has_value());

    // Verify movability preserves O(1) index
    RfsArchive movedCtor(std::move(parsed).TakeValue());
    SYN_CHECK_EQ(movedCtor.Find("HERO_BODY.MSH").value_or(999u), std::size_t(0));
    SYN_CHECK_EQ(movedCtor.Find("weapon_sword.dds").value_or(999u), std::size_t(1));

    RfsArchive movedAssign;
    movedAssign = std::move(movedCtor);
    SYN_CHECK_EQ(movedAssign.Find("idle_loop.ani").value_or(999u), std::size_t(3));
    SYN_CHECK_EQ(movedAssign.Data(0).size(), std::size_t(2));

    // Verify RfsArchive::Open() builds index cleanly on mapped file
    const std::filesystem::path rfsPath = ctx.TempDir() / "test_index.rfs";
    WriteBytesFile(rfsPath, rfsBytes);
    auto opened = RfsArchive::Open(rfsPath);
    SYN_REQUIRE(opened);
    SYN_CHECK_EQ(opened.Value().Find("hero_body.msh").value_or(999u), std::size_t(0));
    SYN_CHECK_EQ(opened.Value().Find("WEAPON_SWORD.dds").value_or(999u), std::size_t(1));
}

SYN_TEST(MiscAssets, DecodeSprFrameToRgba8AllFormats)
{
    // 1. Format 21 (A8R8G8B8): BGRA = (0x10, 0x20, 0x30, 0x80) -> RGBA = (0x30, 0x20, 0x10, 0x80)
    {
        const Bytes sprBytes = BuildSingleFrameSpr(21u, 1u, 1u, 1u, 1u, {0x10u, 0x20u, 0x30u, 0x80u});
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().width, 1u);
        SYN_CHECK_EQ(decoded.Value().height, 1u);
        SYN_CHECK_EQ(decoded.Value().displayWidth, 1u);
        SYN_CHECK_EQ(decoded.Value().displayHeight, 1u);
        SYN_REQUIRE(decoded.Value().rgba8.size() == std::size_t(4));
        SYN_CHECK_EQ(decoded.Value().rgba8[0], std::uint8_t(0x30));
        SYN_CHECK_EQ(decoded.Value().rgba8[1], std::uint8_t(0x20));
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(0x10));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(0x80));
        SYN_CHECK(!DecodeSprFrameToRgba8(spr.Value(), sprBytes, 1, 0));
        SYN_CHECK(!DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 1));
    }

    // 2. Format 22 (X8R8G8B8): alpha forced to 255
    {
        const Bytes sprBytes = BuildSingleFrameSpr(22u, 1u, 1u, 1u, 1u, {0x05u, 0x0Au, 0x0Fu, 0x00u});
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().rgba8[0], std::uint8_t(0x0F));
        SYN_CHECK_EQ(decoded.Value().rgba8[1], std::uint8_t(0x0A));
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(0x05));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(0xFF));
    }

    // 3. Format 23 (D3DFMT_R5G6B5): pure red (0xF800) and pure green (0x07E0)
    {
        Bytes px;
        test::Put16(px, 0xF800u);
        test::Put16(px, 0x07E0u);
        const Bytes sprBytes = BuildSingleFrameSpr(23u, 2u, 1u, 2u, 1u, px);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_REQUIRE(decoded.Value().rgba8.size() == std::size_t(8));
        SYN_CHECK_EQ(decoded.Value().rgba8[0], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[1], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[4], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[5], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[6], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[7], std::uint8_t(255));
    }

    // 4. Format 25 (A1R5G5B5): alpha=1 blue + alpha=0 red
    {
        Bytes px;
        test::Put16(px, 0x801Fu); // A=1, R=0, G=0, B=31
        test::Put16(px, 0x7C00u); // A=0, R=31, G=0, B=0
        const Bytes sprBytes = BuildSingleFrameSpr(25u, 2u, 1u, 2u, 1u, px);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[4], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[7], std::uint8_t(0));
    }

    // 5. Format 26 (A4R4G4B4): 0x8F04 -> R=255, G=0, B=68, A=136
    {
        Bytes px;
        test::Put16(px, 0x8F04u);
        const Bytes sprBytes = BuildSingleFrameSpr(26u, 1u, 1u, 1u, 1u, px);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().rgba8[0], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[1], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(68));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(136));
    }

    // 6. DXT1 (4x4 punch-through alpha: c0 <= c1 -> code 3 is transparent black)
    {
        Bytes blk;
        test::Put16(blk, 0x001Fu); // c0 = blue (0, 0, 255)
        test::Put16(blk, 0xF800u); // c1 = red  (255, 0, 0), c0 < c1
        // pixel 0=code0 (blue), pixel 1=code1 (red), pixel 2=code2 (mid), pixel 3=code3 (transparent)
        test::Put32(blk, 0x000000E4u); // 0b11_10_01_00
        const Bytes sprBytes = BuildSingleFrameSpr(MakeFourCC('D', 'X', 'T', '1'), 3u, 2u, 4u, 4u, blk);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().width, 4u);
        SYN_CHECK_EQ(decoded.Value().height, 4u);
        SYN_CHECK_EQ(decoded.Value().displayWidth, 3u);
        SYN_CHECK_EQ(decoded.Value().displayHeight, 2u);
        SYN_REQUIRE(decoded.Value().rgba8.size() == std::size_t(64));
        SYN_CHECK_EQ(decoded.Value().rgba8[2], std::uint8_t(255));  // pixel 0 blue
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[4], std::uint8_t(255));  // pixel 1 red
        SYN_CHECK_EQ(decoded.Value().rgba8[15], std::uint8_t(0));   // pixel 3 transparent
    }

    // 7. DXT3 (4x4 explicit 4-bit alpha + 4-color RGB)
    {
        Bytes blk;
        // Alpha: pixel 0 = 0x0 (0), pixel 1 = 0xF (255), rest 0x8 (136)
        blk.push_back(0xF0u);
        for (int i = 0; i < 7; ++i) blk.push_back(0x88u);
        test::Put16(blk, 0xFFFFu); // white
        test::Put16(blk, 0x0000u); // black
        test::Put32(blk, 0x00000000u);
        const Bytes sprBytes = BuildSingleFrameSpr(MakeFourCC('D', 'X', 'T', '3'), 4u, 4u, 4u, 4u, blk);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().rgba8[0], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(0));
        SYN_CHECK_EQ(decoded.Value().rgba8[7], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[11], std::uint8_t(136));
    }

    // 8. DXT5 (4x4 interpolated alpha: a0=0, a1=255 -> code6=0, code7=255, code0=0, code1=255)
    {
        Bytes blk;
        blk.push_back(200u); // a0
        blk.push_back(100u); // a1 (a0 > a1 -> 8-level interpolation)
        // pixel 0 -> index 0 (200), pixel 1 -> index 1 (100), rest 0
        blk.push_back(0x08u); // bits 0..2 = 0, bits 3..5 = 1
        for (int i = 0; i < 5; ++i) blk.push_back(0x00u);
        test::Put16(blk, 0x07E0u); // green
        test::Put16(blk, 0x07E0u);
        test::Put32(blk, 0x00000000u);
        const Bytes sprBytes = BuildSingleFrameSpr(MakeFourCC('D', 'X', 'T', '5'), 4u, 4u, 4u, 4u, blk);
        const auto spr = ParseSpr(sprBytes);
        SYN_REQUIRE(spr);
        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), sprBytes, 0, 0);
        SYN_REQUIRE(decoded);
        SYN_CHECK_EQ(decoded.Value().rgba8[1], std::uint8_t(255));
        SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(200));
        SYN_CHECK_EQ(decoded.Value().rgba8[7], std::uint8_t(100));
    }
}

SYN_TEST(MiscAssets, ResolveSpriteImagePathFallbackOrder)
{
    const std::filesystem::path root = ctx.TempDir();
    const Bytes dummy = {0x01u};

    WriteBytesFile(root / "SpriteImage" / "en-ph" / "a.spr", dummy);
    WriteBytesFile(root / "SpriteImage" / "common" / "common" / "a.spr", dummy);
    WriteBytesFile(root / "SpriteImage" / "common" / "a.spr", dummy);
    WriteBytesFile(root / "SpriteImage" / "a.spr", dummy);

    WriteBytesFile(root / "SpriteImage" / "common" / "common" / "b.spr", dummy);
    WriteBytesFile(root / "SpriteImage" / "common" / "b.spr", dummy);

    WriteBytesFile(root / "SpriteImage" / "common" / "Map" / "c.spr", dummy);
    WriteBytesFile(root / "SpriteImage" / "d.spr", dummy);

    SYN_CHECK_EQ(ResolveSpriteImagePath(root, "a.spr"), root / "SpriteImage" / "en-ph" / "a.spr");
    SYN_CHECK_EQ(ResolveSpriteImagePath(root, "b.spr"), root / "SpriteImage" / "common" / "common" / "b.spr");
    SYN_CHECK_EQ(ResolveSpriteImagePath(root, "Map\\c.spr"), root / "SpriteImage" / "common" / "Map" / "c.spr");
    SYN_CHECK_EQ(ResolveSpriteImagePath(root, "./d.spr"), root / "SpriteImage" / "d.spr");
    SYN_CHECK(ResolveSpriteImagePath(root, "missing.spr").empty());
    SYN_CHECK(ResolveSpriteImagePath({}, "a.spr").empty());
}

SYN_TEST(MiscAssets, InstallSprDecodeResolveAndRfsParity)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // Verify native fallback resolution and RGBA8 decoding across real install .SPR sheets.
    const std::array<std::string_view, 5> spriteNames = {
        "main.spr",
        "login.spr",
        "inventory.spr",
        "item.spr",
        "Map/Cor_Field.spr",
    };

    for (std::string_view relName : spriteNames)
    {
        const std::filesystem::path resolved = ResolveSpriteImagePath(root, relName);
        SYN_REQUIRE(!resolved.empty());
        const auto bytes = core::ReadFile(resolved);
        SYN_REQUIRE(bytes);
        const auto spr = ParseSpr(bytes.Value());
        SYN_REQUIRE(spr);
        SYN_REQUIRE(!spr.Value().actions.empty() && !spr.Value().actions[0].frames.empty());

        const auto decoded = DecodeSprFrameToRgba8(spr.Value(), bytes.Value(), 0, 0);
        SYN_REQUIRE(decoded);
        const SprFrame& f0 = spr.Value().actions[0].frames[0];
        SYN_CHECK_EQ(decoded.Value().width, f0.xl);
        SYN_CHECK_EQ(decoded.Value().height, f0.yl);
        SYN_CHECK_EQ(decoded.Value().displayWidth, f0.xs);
        SYN_CHECK_EQ(decoded.Value().displayHeight, f0.ys);
        SYN_CHECK_EQ(decoded.Value().rgba8.size(),
                     static_cast<std::size_t>(f0.xl) * static_cast<std::size_t>(f0.yl) * 4u);

        // Verify at least one non-zero pixel byte was decoded.
        const bool hasNonZero = std::any_of(decoded.Value().rgba8.begin(), decoded.Value().rgba8.end(),
                                            [](std::uint8_t b) { return b != 0u; });
        SYN_CHECK(hasNonZero);
    }

    // Also decode format 23 (D3DFMT_R5G6B5) frame in real main.spr (action 0, frame 11).
    {
        const std::filesystem::path mainPath = ResolveSpriteImagePath(root, "main.spr");
        SYN_REQUIRE(!mainPath.empty());
        const auto bytes = core::ReadFile(mainPath);
        SYN_REQUIRE(bytes);
        const auto spr = ParseSpr(bytes.Value());
        SYN_REQUIRE(spr);
        if (!spr.Value().actions.empty() && spr.Value().actions[0].frames.size() > 11u)
        {
            const auto decoded = DecodeSprFrameToRgba8(spr.Value(), bytes.Value(), 0, 11);
            SYN_REQUIRE(decoded);
            SYN_CHECK_EQ(decoded.Value().rgba8[3], std::uint8_t(255));
        }
    }

    // Verify O(1) RfsArchive::Find parity against first-match linear scan on a real install .RFS archive.
    std::filesystem::path sampleRfs;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(root / "Character", ec), end; !ec && it != end;
         it.increment(ec))
    {
        if (it->is_regular_file(ec) && core::EqualsIgnoreCaseAscii(it->path().extension().string(), ".rfs"))
        {
            sampleRfs = it->path();
            break;
        }
    }
    SYN_REQUIRE(!sampleRfs.empty());
    const auto rfs = RfsArchive::Open(sampleRfs);
    SYN_REQUIRE(rfs);
    SYN_REQUIRE(rfs.Value().EntryCount() > 0u);
    for (std::size_t i = 0; i < rfs.Value().EntryCount(); ++i)
    {
        const std::string_view name = rfs.Value().Entry(i).name;
        std::size_t expectedFirst = i;
        for (std::size_t j = 0; j < i; ++j)
        {
            if (EqualsIgnoreAsciiCase(rfs.Value().Entry(j).name, name))
            {
                expectedFirst = j;
                break;
            }
        }
        SYN_CHECK_EQ(rfs.Value().Find(name).value_or(999999u), expectedFirst);
        SYN_CHECK_EQ(rfs.Value().Find(core::ToLowerAscii(name)).value_or(999999u), expectedFirst);
    }
}

SYN_TEST(MiscAssets, EffectLookupRegistrySyntheticAndInstall)
{
    // Synthetic registry load from temporary directory
    {
        const std::filesystem::path tmpRoot = ctx.TempDir();
        const std::string effTxt =
            "1 .\\Chef\\Eff\\Sword.eff 2\n"
            "1 .\\Chef\\Eff\\DuplicateIgnored.eff 9\n"
            "42 .\\Chef\\Eff\\Staff.eff 0\n";
        const std::string magicSpt =
            "[MagcicSptList]\n"
            "10 \\\\Force\\\\Fireball.spt ; fire\n"
            "0xFFFFFFFF \\\\Force\\\\None.spt\n";
        const std::string entitySpt =
            "[EffectEntityList]\n"
            "7 .\\effect\\fx\\spark.r3e\n"
            "8 .\\effect\\fx\\nova.spt\n";

        WriteBytesFile(tmpRoot / "Chef" / "EffectFileList.txt",
                       Bytes(effTxt.begin(), effTxt.end()));
        WriteBytesFile(tmpRoot / "Effect" / "MagicSptList.spt",
                       Bytes(magicSpt.begin(), magicSpt.end()));
        WriteBytesFile(tmpRoot / "Effect" / "EffectEntityList.spt",
                       Bytes(entitySpt.begin(), entitySpt.end()));

        const auto regRes = EffectLookupRegistry::Load(tmpRoot);
        SYN_REQUIRE(regRes);
        const EffectLookupRegistry& reg = regRes.Value();
        SYN_CHECK_EQ(reg.EffectCount(), std::size_t(2));
        SYN_CHECK_EQ(reg.MagicTrackCount(), std::size_t(2));
        SYN_CHECK_EQ(reg.EffectEntityCount(), std::size_t(2));

        // First-entry-wins on duplicate ID 1
        SYN_CHECK_EQ(std::string(reg.FindEffectPath(1u).value_or("")), std::string(".\\Chef\\Eff\\Sword.eff"));
        SYN_CHECK_EQ(reg.FindEffectFlag(1u).value_or(999u), 2u);
        SYN_CHECK_EQ(std::string(reg.FindEffectPath(42u).value_or("")), std::string(".\\Chef\\Eff\\Staff.eff"));
        SYN_CHECK(!reg.FindEffectPath(9999u).has_value());

        SYN_CHECK_EQ(std::string(reg.FindMagicTrackPath(10u).value_or("")), std::string("\\\\force\\\\fireball.spt"));
        SYN_CHECK_EQ(std::string(reg.FindMagicTrackPath(0xFFFFFFFFu).value_or("")), std::string("\\\\force\\\\none.spt"));
        SYN_CHECK(!reg.FindMagicTrackPath(11u).has_value());

        SYN_CHECK_EQ(std::string(reg.FindEffectEntityPath(7u).value_or("")), std::string(".\\effect\\fx\\spark.r3e"));
        SYN_CHECK_EQ(std::string(reg.FindEffectEntityPath(8u).value_or("")), std::string(".\\effect\\fx\\nova.spt"));
        SYN_CHECK(!reg.FindEffectEntityPath(9u).has_value());

        SYN_CHECK(!EffectLookupRegistry::Load({}).Ok());
    }

    // Live install validation (skipped if --assets not provided)
    if (ctx.AssetRoot().has_value())
    {
        const auto installReg = EffectLookupRegistry::Load(*ctx.AssetRoot());
        SYN_REQUIRE(installReg);
        const EffectLookupRegistry& reg = installReg.Value();
        SYN_CHECK(reg.EffectCount() > 100u);
        SYN_CHECK(reg.MagicTrackCount() > 100u);
        SYN_CHECK(reg.EffectEntityCount() > 100u);
        SYN_CHECK(reg.FindEffectPath(1u).has_value());
        SYN_CHECK(reg.FindMagicTrackPath(1u).has_value());
        SYN_CHECK(reg.FindEffectEntityPath(1u).has_value());
    }
}

SYN_TEST(MapFiles, R3mLayerAnimAndFlags)
{
    R3mLayer layer{};
    layer.flags = kR3mLayerUvScrollU | kR3mLayerUvScrollV | kR3mLayerUvRotate | kR3mLayerUvScale |
                  kR3mLayerAniAlphaFlicker | kR3mLayerAniTexFrame;
    layer.scrollU = 128;            // 0.5 / sec
    layer.scrollV = -64;            // -0.25 / sec
    layer.rotate = 256;             // 1.0 rad / sec
    layer.scaleStart = 256;         // 1.0
    layer.scaleEnd = 512;           // 2.0
    layer.scaleSpeed = 128;         // 0.5 cycles / sec -> peak at t=1.0s
    layer.alphaFlicker = 128;       // 0.5 cycles / sec -> peak at t=1.0s
    layer.alphaFlickerRange = 0x40FFu; // start ~0.25, end 1.0
    layer.aniTexFrame = 4 * 256;    // 4 frames
    layer.aniTexSpeed = 2 * 256;    // 2 fps

    const R3mLayerAnimSample s0 = EvaluateR3mLayerAnim(layer, 0.0f);
    SYN_CHECK(std::fabs(s0.offsetU) < 1e-4f);
    SYN_CHECK(std::fabs(s0.scale - 1.0f) < 1e-4f);
    SYN_CHECK(std::fabs(s0.alphaMultiplier - (64.0f / 255.0f)) < 1e-3f);
    SYN_CHECK_EQ(s0.frameIndex, 0u);

    const R3mLayerAnimSample s1 = EvaluateR3mLayerAnim(layer, 1.0f);
    SYN_CHECK(std::fabs(s1.offsetU - 0.5f) < 1e-4f);
    SYN_CHECK(std::fabs(s1.offsetV + 0.25f) < 1e-4f);
    SYN_CHECK(std::fabs(s1.rotationRad - 1.0f) < 1e-4f);
    SYN_CHECK(std::fabs(s1.scale - 2.0f) < 1e-3f);
    SYN_CHECK(std::fabs(s1.alphaMultiplier - 1.0f) < 1e-3f);
    SYN_CHECK_EQ(s1.frameIndex, 2u);
}

SYN_TEST(MapFiles, BspAniObjectAndCamTrackEvaluation)
{
    // Build a 2-object parent->child hierarchy with position, rotation, and scale keys
    Bytes track;
    BspPosKey p0{0.0f, {0.0f, 0.0f, 0.0f}};
    BspPosKey p1{10.0f, {20.0f, 0.0f, 0.0f}};
    const std::uint32_t posOff = static_cast<std::uint32_t>(track.size());
    PutPod(track, p0);
    PutPod(track, p1);

    constexpr float kHalfSqrt2 = 0.70710678f;
    BspRotKey r0{0.0f, {0.0f, 0.0f, 0.0f, 1.0f}};
    BspRotKey r1{10.0f, {0.0f, 0.0f, kHalfSqrt2, kHalfSqrt2}};
    const std::uint32_t rotOff = static_cast<std::uint32_t>(track.size());
    PutPod(track, r0);
    PutPod(track, r1);

    BspScaleKey s0{0.0f, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    BspScaleKey s1{10.0f, {3.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    const std::uint32_t scaleOff = static_cast<std::uint32_t>(track.size());
    PutPod(track, s0);
    PutPod(track, s1);

    BspAniObject parent{};
    parent.frames = 10;
    parent.posCount = 2;
    parent.posOffset = posOff;
    parent.rotCount = 2;
    parent.rotOffset = rotOff;
    parent.scaleCount = 2;
    parent.scaleOffset = scaleOff;

    BspAniObject child{};
    child.parent = 1; // 1-based index -> parent object 0
    child.pos = {0.0f, 5.0f, 0.0f};

    const std::array<BspAniObject, 2> objs = {parent, child};
    const core::Mat4 midParent = EvaluateBspAniObjectWorld(objs, track, 0, 5.0f);
    SYN_CHECK(std::fabs(midParent.m[12] - 10.0f) < 1e-3f);
    SYN_CHECK(std::fabs(midParent.m[0] - (2.0f * kHalfSqrt2)) < 1e-3f);
    const core::Mat4 midChild = EvaluateBspAniObjectWorld(objs, track, 1, 5.0f);
    SYN_CHECK(std::fabs(midChild.m[12] - (10.0f - 10.0f * kHalfSqrt2)) < 1e-2f);
    SYN_CHECK(std::fabs(midChild.m[13] - (5.0f * kHalfSqrt2)) < 1e-2f);

    // CamFile 2-node camera + target track evaluation
    CamFile cam{};
    cam.startFrame = 0;
    cam.endFrame = 20;
    CamTrack ct{};
    ct.name = "LobbyCam";
    ct.fov = 0.85f;
    ct.tdist = 50.0f;
    CamNode eye{};
    eye.quat = {0.0f, 0.0f, 0.0f, 1.0f};
    eye.posKeys = {{0.0f, {0.0f, 10.0f, 0.0f}}, {20.0f, {40.0f, 10.0f, 0.0f}}};
    CamNode tgt{};
    tgt.quat = {0.0f, 0.0f, 0.0f, 1.0f};
    tgt.posKeys = {{0.0f, {0.0f, 10.0f, 100.0f}}, {20.0f, {40.0f, 10.0f, 100.0f}}};
    ct.nodes.push_back(eye);
    ct.nodes.push_back(tgt);
    cam.cameras.push_back(ct);

    const CamPoseSample pose = EvaluateCamTrack(cam, 0, 10.0f);
    SYN_REQUIRE(pose.valid);
    SYN_CHECK(std::fabs(pose.position.x - 20.0f) < 1e-3f);
    SYN_CHECK(std::fabs(pose.target.x - 20.0f) < 1e-3f);
    SYN_CHECK(std::fabs(pose.target.z - 100.0f) < 1e-3f);
    SYN_CHECK(std::fabs(pose.fov - 0.85f) < 1e-4f);
    SYN_CHECK(!EvaluateCamTrack(cam, 5, 0.0f).valid);
}

SYN_TEST(MapFiles, MapHelperContainsPointAndFlags)
{
    const std::string extText =
        "script_begin\n"
        "*hq_room -10 -10 -10 10 10 10\n"
        "  -music\n"
        "  -fog_color 16 32 48\n"
        "  -interior\n"
        "  -node_tm 1 0 0 0 0 1 0 0 0 0 1 0 100 50 -20 1\n"
        "script_end\n";
    const auto spt = ParseMapHelperSpt(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(extText.data()), extText.size()));
    SYN_REQUIRE(spt);
    SYN_REQUIRE(spt.Value().records.size() == std::size_t(1));

    const MapHelperRecord& rec = spt.Value().records[0];
    // Verify 1:1 native bit positions from sub_8F4050 (music=1, fog=2, interior=4) and 0xFFRRGGBB packing
    SYN_CHECK_EQ(rec.flags, 0x7u);
    SYN_CHECK_EQ(rec.fogColor, 0xFF102030u);
    SYN_CHECK(rec.ContainsPoint({100.0f, 50.0f, -20.0f}));
    SYN_CHECK(rec.ContainsPoint({109.5f, 40.5f, -10.5f}));
    SYN_CHECK(!rec.ContainsPoint({115.0f, 50.0f, -20.0f}));
    SYN_CHECK(!rec.ContainsPoint({0.0f, 0.0f, 0.0f}));
}

SYN_TEST(MapFiles, RpkLookupAndEdgeCases)
{
    // Build a minimal valid v1.0 RPK with root "." -> dir "map" -> files "a.r3e" (3 B) and "empty.txt" (0 B)
    // Nodes: 0=".", 1="map", 2="a.r3e", 3="empty.txt"
    Bytes rpkBytes;
    PutF32(rpkBytes, 1.0f);
    test::Put32(rpkBytes, 4u);
    // sortedIndices: [0, 1, 2, 3]
    for (std::uint32_t i = 0; i < 4u; ++i) test::Put32(rpkBytes, i);
    // dataOffsets: dir=-1, dir=-1, file0=0, file1=3
    test::Put32(rpkBytes, static_cast<std::uint32_t>(-1));
    test::Put32(rpkBytes, static_cast<std::uint32_t>(-1));
    test::Put32(rpkBytes, 0u);
    test::Put32(rpkBytes, 3u);
    // 4 x 64-byte nodes
    const auto putNode = [&](std::string_view name, std::uint16_t childCount, std::uint32_t childStart)
    {
        test::PutFixed(rpkBytes, name, 52);
        test::Put32(rpkBytes, 0u);
        test::Put16(rpkBytes, static_cast<std::uint16_t>(name.size()));
        test::Put16(rpkBytes, childCount);
        test::Put32(rpkBytes, childStart);
    };
    putNode(".", 1u, 1u);        // child is sortedIndices[1] = 1 ("map")
    putNode("Map", 2u, 2u);      // children are sortedIndices[2..3] = 2, 3
    putNode("A.R3E", 0u, 0u);
    putNode("Empty.TXT", 0u, 0u);
    // Data payload (3 bytes for a.r3e, 0 bytes for empty.txt)
    rpkBytes.push_back(0xAAu);
    rpkBytes.push_back(0xBBu);
    rpkBytes.push_back(0xCCu);

    const auto parsed = ParseRpk(rpkBytes);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().files.size(), std::size_t(2));

    const RpkEntry* a = parsed.Value().Find("./Map\\A.r3e");
    SYN_REQUIRE(a != nullptr);
    SYN_CHECK_EQ(a->size, std::size_t(3));
    const auto aData = parsed.Value().Slice(rpkBytes, *a);
    SYN_REQUIRE(aData.size() == std::size_t(3));
    SYN_CHECK_EQ(aData[0], std::uint8_t(0xAA));

    const RpkEntry* empty = parsed.Value().Find("MAP/empty.txt");
    SYN_REQUIRE(empty != nullptr);
    SYN_CHECK_EQ(empty->size, std::size_t(0));
    SYN_CHECK(parsed.Value().Find("map/missing.r3e") == nullptr);
}

SYN_TEST(MapFiles, BspLeafPointQueryAndFrustumVisibility)
{
    // Build a 2-leaf BSP split along X = 0 (leaf 0 on X < 0, leaf 1 on X >= 0)
    BspFile bsp{};
    bsp.planes.push_back({1.0f, 0.0f, 0.0f});
    BspNode unusedNode{};
    BspNode root{};
    root.normalId = 0u;
    root.d = 0.0f;
    root.front = -2; // leaf 1 (X >= 0)
    root.back = -1;  // leaf 0 (X < 0)
    root.bbMin = {-100, -100, -100};
    root.bbMax = {100, 100, 100};
    bsp.nodes = {unusedNode, root};

    BspLeaf leaf0{};
    leaf0.bbMin = {-100, -50, -50};
    leaf0.bbMax = {0, 50, 50};
    BspLeaf leaf1{};
    leaf1.bbMin = {0, -50, -50};
    leaf1.bbMax = {100, 50, 50};
    bsp.leaves = {leaf0, leaf1};

    SYN_CHECK_EQ(FindBspLeaf(bsp, {25.0f, 0.0f, 0.0f}), 1);
    // When X < 0 hits leaf 0, native sub_8E3330 treats leaf 0 as solid and falls back to secondary (leaf 1).
    SYN_CHECK_EQ(FindBspLeaf(bsp, {-25.0f, 0.0f, 0.0f}), 1);

    // Frustum looking from (50, 0, -200) toward (50, 0, 0) should see leaf 1 in front-to-back order.
    const core::Mat4 view = core::LookAtLH({50.0f, 0.0f, -200.0f}, {50.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const core::Mat4 proj = core::PerspectiveFovLH(0.8f, 1.0f, 1.0f, 1000.0f);
    const core::Frustum frustum = core::FrustumFromViewProjection(core::Multiply(view, proj));
    std::vector<std::uint16_t> visible;
    CollectVisibleBspLeaves(bsp, {50.0f, 0.0f, -200.0f}, frustum, visible);
    SYN_REQUIRE(!visible.empty());
    SYN_CHECK_EQ(visible.front(), std::uint16_t(1));

    // Camera looking away from the BSP bounds should cull all leaves.
    const core::Mat4 awayView = core::LookAtLH({0.0f, 0.0f, -200.0f}, {0.0f, 0.0f, -400.0f}, {0.0f, 1.0f, 0.0f});
    const core::Frustum awayFrustum = core::FrustumFromViewProjection(core::Multiply(awayView, proj));
    CollectVisibleBspLeaves(bsp, {0.0f, 0.0f, -200.0f}, awayFrustum, visible);
    SYN_CHECK(visible.empty());
}

SYN_TEST(MiscAssets, Wave2MagicTrackParticleEffAndChefRegistries)
{
    // 1. MagicTrack full fields (pos xyz, scale, color, alpha, appear/disappear, y_angle, dynamic_light, quake)
    {
        const std::string mtText =
            "[MagicTrack]\n"
            "create_type 10\n"
            "quake_time 0.75\n"
            "quake_density 2.5\n"
            "time 0.25\n"
            "entity_id 9011257\n"
            "pos xyz 1.5 30.5 -2.0\n"
            "color 100 250 200\n"
            "scale 0.7\n"
            "alpha 0.85\n"
            "alpha_apear 0.1\n"
            "alpha_dispear 0.4\n"
            "y_angle 45.0\n"
            "dynamic_light 1\n";
        const auto mt = ParseMagicTrackSpt(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(mtText.data()), mtText.size()));
        SYN_REQUIRE(mt);
        SYN_CHECK_EQ(mt.Value().createType, 10u);
        SYN_CHECK(std::fabs(mt.Value().quakeTime - 0.75f) < 1e-4f);
        SYN_CHECK(std::fabs(mt.Value().quakeDensity - 2.5f) < 1e-4f);
        SYN_REQUIRE(mt.Value().spawns.size() == std::size_t(1));
        const MagicTrackSpawn& sp = mt.Value().spawns[0];
        SYN_CHECK_EQ(sp.entityId, 9011257u);
        SYN_CHECK(std::fabs(sp.position.y - 30.5f) < 1e-4f);
        SYN_CHECK(std::fabs(sp.scale - 0.7f) < 1e-4f);
        SYN_CHECK_EQ(sp.color[0], std::uint8_t(100));
        SYN_CHECK_EQ(sp.color[1], std::uint8_t(250));
        SYN_CHECK_EQ(sp.color[2], std::uint8_t(200));
        SYN_CHECK(std::fabs(sp.alpha - 0.85f) < 1e-4f);
        SYN_CHECK(std::fabs(sp.alphaAppear - 0.1f) < 1e-4f);
        SYN_CHECK(std::fabs(sp.alphaDisappear - 0.4f) < 1e-4f);
        SYN_CHECK(std::fabs(sp.yAngleDeg - 45.0f) < 1e-4f);
        SYN_CHECK(sp.dynamicLight);
    }

    // 2. ParticleScript azirang_* heat-shimmer + [light] block + no_billboard / z_front
    {
        const std::string pText =
            "[Particle]\n"
            "entity_file wave02.r3e\n"
            "num 5\n"
            "live_time 9\n"
            "no_billboard\n"
            "z_front -0.5\n"
            "azirang_pos 1 2 3\n"
            "azirang_width 20\n"
            "azirang_height 24\n"
            "azirang_amplitude 2.0\n"
            "azirang_variance 18.0\n"
            "azirang_time 1.5\n"
            "[light]\n"
            "lightcolor 1.0 0.5 0.25\n"
            "radius 85.0\n"
            "[endlight]\n";
        const auto ps = ParseParticleSpt(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(pText.data()), pText.size()));
        SYN_REQUIRE(ps);
        SYN_CHECK(ps.Value().noBillboard);
        SYN_CHECK(std::fabs(ps.Value().zFront + 0.5f) < 1e-4f);
        SYN_CHECK_EQ(ps.Value().azirangWidth, 20u);
        SYN_CHECK_EQ(ps.Value().azirangHeight, 24u);
        SYN_CHECK(std::fabs(ps.Value().azirangAmplitude - 2.0f) < 1e-4f);
        SYN_CHECK(ps.Value().hasLight);
        SYN_CHECK(std::fabs(ps.Value().lightRadius - 85.0f) < 1e-4f);
    }

    // 3. LevelDummy lookup helpers
    {
        const std::string ldText =
            "[LevelDummyListBegin]\n"
            "2 170d0 -180.0 -44.0 606.0\n"
            "5 portal_a 10.0 20.0 30.0\n"
            "2 spawn_b 1.0 2.0 3.0\n";
        const auto ld = ParseLevelDummySpt(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(ldText.data()), ldText.size()));
        SYN_REQUIRE(ld);
        const LevelDummyEntry* byName = FindLevelDummyByName(ld.Value(), "PORTAL_A");
        SYN_REQUIRE(byName != nullptr);
        SYN_CHECK_EQ(byName->type, 5u);
        const auto type2 = FindLevelDummiesByType(ld.Value(), 2u);
        SYN_CHECK_EQ(type2.size(), std::size_t(2));
    }

    // 4. EFF 176-byte particle/node/ribbon metadata (sub_90F320)
    {
        Bytes effBytes(176, 0);
        effBytes[0] = 176;
        effBytes[2] = 2;
        std::memcpy(effBytes.data() + 3, "SILVER.DDS", 10);
        const float uvU = 0.25f;
        const float uvV = -0.5f;
        std::memcpy(effBytes.data() + 71, &uvU, 4);
        std::memcpy(effBytes.data() + 75, &uvV, 4);
        const float offX = -2.8f, offY = 2.2f, offZ = 0.6f;
        const std::uint32_t pid = 1725u;
        std::memcpy(effBytes.data() + 84, &offX, 4);
        std::memcpy(effBytes.data() + 88, &offY, 4);
        std::memcpy(effBytes.data() + 92, &offZ, 4);
        std::memcpy(effBytes.data() + 96, &pid, 4);
        std::memcpy(effBytes.data() + 152, "WING_L1", 7);
        const std::uint32_t ribbonId = 77u;
        std::memcpy(effBytes.data() + 172, &ribbonId, 4);

        const auto eff = ParseEffFile(effBytes);
        SYN_REQUIRE(eff);
        const EffRecord& r = eff.Value().records[0];
        SYN_CHECK(std::fabs(r.uvScrollU - 0.25f) < 1e-4f);
        SYN_CHECK(std::fabs(r.uvScrollV + 0.5f) < 1e-4f);
        SYN_CHECK_EQ(r.particleSlots[0].particleId, 1725u);
        SYN_CHECK(std::fabs(r.particleSlots[0].localOffset.x + 2.8f) < 1e-4f);
        SYN_CHECK_EQ(r.nodeName, std::string("WING_L1"));
        SYN_CHECK_EQ(r.ribbonOrExtraId, 77u);
    }

    // 5. Mount/creature key helpers + synthetic loose/RFS asset resolver
    {
        SYN_CHECK_EQ(ExtractMonsterModelKey(0x00023100u), 0x0000231u);
        SYN_CHECK_EQ(ComposeMonsterAnimKey(0x12u, 3u, 1u), 0x00012031u);
        SYN_CHECK_EQ(ComposeMountModelId(4u, 11u), 0x0048000Bu);
        SYN_CHECK_EQ(PlayerSkeletonFilenameForRace(0u), std::string_view("BELMALE.BN"));
        SYN_CHECK_EQ(PlayerSkeletonFilenameForRace(4u), std::string_view("ACCRETIA.BN"));

        const std::filesystem::path tmp = ctx.TempDir();
        WriteBytesFile(tmp / "Character" / "Player" / "BELMALE.BN", {0x01u, 0x02u});
        const Bytes rfs = BuildSyntheticRfs({{"YOUNGFLEM.MSH", {0xAAu, 0xBBu}}});
        WriteBytesFile(tmp / "Character" / "Monster" / "YZMONM.RFS", rfs);

        const ResolvedAssetLocation loose = ResolveCharacterOrMountAsset(tmp, "./Character\\Player", "BELMALE.BN");
        SYN_REQUIRE(loose.found);
        SYN_CHECK(!loose.fromArchive);

        const ResolvedAssetLocation archived =
            ResolveCharacterOrMountAsset(tmp, "Character/Monster", "youngflem.msh");
        SYN_REQUIRE(archived.found);
        SYN_CHECK(archived.fromArchive);
        SYN_CHECK_EQ(archived.archiveEntryName, std::string("YOUNGFLEM.MSH"));
    }

    // 6. Live install checks for Chef/ItemEffectList.txt, Chef/Particle.INI, and GRDHOVER_011 .EFF (ID 1153)
    if (ctx.AssetRoot().has_value())
    {
        const std::filesystem::path root = *ctx.AssetRoot();
        const auto reg = EffectLookupRegistry::Load(root);
        SYN_REQUIRE(reg);
        SYN_CHECK(reg.Value().ItemEffectCount() > 10u);
        SYN_CHECK(reg.Value().ChefParticleCount() > 100u);
        SYN_CHECK(reg.Value().FindChefParticlePath(1720u).has_value());

        if (const auto effRel = reg.Value().FindEffectPath(1153u); effRel.has_value())
        {
            std::string rel(*effRel);
            std::replace(rel.begin(), rel.end(), '\\', '/');
            while (rel.starts_with("./")) rel.erase(0, 2);
            const auto effBytes = core::ReadFile(root / rel);
            SYN_REQUIRE(effBytes);
            const auto eff = ParseEffFile(effBytes.Value());
            SYN_REQUIRE(eff);
            std::size_t activeSlots = 0;
            for (const EffRecord& rec : eff.Value().records)
            {
                for (const EffParticleSlot& slot : rec.particleSlots)
                {
                    if (slot.particleId != 0u) ++activeSlots;
                }
            }
            SYN_CHECK(activeSlots >= 13u);
        }

        // Verify live loose skeleton resolution (BELMALE.BN)
        const ResolvedAssetLocation belMale =
            ResolveCharacterOrMountAsset(root, "Character/Player/Bone", PlayerSkeletonFilenameForRace(0u));
        SYN_CHECK(belMale.found);
    }
}

SYN_TEST(MapFiles, Wave3BspVisibilityBitsetMstParserAndMesh08WeightNorm)
{
    // 1. BSP/EBP visibility bitsets (sub_8E2130 / sub_8E2F10 / sub_8E3220)
    {
        BspFile bsp{};
        bsp.planes.push_back({1.0f, 0.0f, 0.0f});
        BspNode unused{};
        BspNode root{};
        root.normalId = 0u;
        root.d = 0.0f;
        root.front = -2; // leaf 1 (X >= 0)
        root.back = -3;  // leaf 2 (X < 0)
        root.bbMin = {-100, -50, -50};
        root.bbMax = {100, 50, 50};
        bsp.nodes = {unused, root};

        BspLeaf leaf0{};
        leaf0.bbMin = {-10, -10, -10};
        leaf0.bbMax = {10, 10, 10};
        BspLeaf leaf1{};
        leaf1.matGroupStartId = 0u;
        leaf1.matGroupNum = 2u;
        leaf1.bbMin = {10, -40, -40};
        leaf1.bbMax = {90, 40, 40};
        BspLeaf leaf2{};
        leaf2.matGroupStartId = 2u;
        leaf2.matGroupNum = 1u;
        leaf2.bbMin = {-90, -40, -40};
        leaf2.bbMax = {-10, 40, 40};
        bsp.leaves = {leaf0, leaf1, leaf2};
        bsp.matListInLeaf = {0u, 2u, 1u};
        bsp.matGroups.resize(3u);

        EbpFile ebp{};
        ebp.placements.resize(2u);
        ebp.entityIds = {1u, 0u};
        ebp.leafEntities = {EbpLeafSpan{0u, 0u}, EbpLeafSpan{0u, 1u}, EbpLeafSpan{1u, 1u}};

        const core::Mat4 view = core::LookAtLH({60.0f, 0.0f, -150.0f}, {60.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        const core::Mat4 proj = core::PerspectiveFovLH(0.6f, 1.0f, 1.0f, 500.0f);
        const core::Frustum frustum = core::FrustumFromViewProjection(core::Multiply(view, proj));

        BspVisibilityBitset vis{};
        BuildBspVisibilityBitset(bsp, &ebp, {60.0f, 0.0f, -150.0f}, frustum, vis);
        SYN_CHECK(!vis.IsLeafVisible(0u));
        SYN_CHECK(vis.IsLeafVisible(1u));
        SYN_CHECK(!vis.IsLeafVisible(2u));
        SYN_CHECK(vis.IsMatGroupVisible(0u));
        SYN_CHECK(!vis.IsMatGroupVisible(1u));
        SYN_CHECK(vis.IsMatGroupVisible(2u));
        SYN_CHECK_EQ(vis.visibleMatGroupCount, std::size_t(2));
        SYN_CHECK(!vis.IsEntityPlacementVisible(0u));
        SYN_CHECK(vis.IsEntityPlacementVisible(1u));
        SYN_CHECK_EQ(vis.visibleEntityCount, std::size_t(1));
    }

    // 2. Native .MST MainMaterial.mst & per-material <name>.mst (sub_8F2930 / sub_8F24A0 / sub_8F1960)
    {
        const std::string mainMstText =
            "; comment line\n"
            "*MATERIAL_NUM 2\n"
            "{\n"
            "  a_0\t0\n"
            "  water_1\t1\n"
            "}\n"
            "*FOG_START 200.0\n"
            "*FOG_END 14000.0\n"
            "*FOG_COLOR 148 71 2\n"
            "*FOG_RANGE TRUE\n";
        const auto mainMst = ParseMainMaterialMst(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(mainMstText.data()), mainMstText.size()));
        SYN_REQUIRE(mainMst);
        SYN_REQUIRE(mainMst.Value().materials.size() == std::size_t(2));
        SYN_CHECK_EQ(mainMst.Value().materials[0].name, std::string("a_0"));
        SYN_CHECK_EQ(mainMst.Value().materials[1].index, 1);
        SYN_CHECK(mainMst.Value().hasFog);
        SYN_CHECK(mainMst.Value().fogRange);
        SYN_CHECK_EQ(mainMst.Value().fogColor[0], std::uint8_t(148));

        const std::string matMstText =
            "; material test\n"
            "light_map TRUE\n"
            "texture_splatting\n"
            "no_collision\n"
            "detail_texture det.dds\n"
            "detail_texture_scale 4.5\n"
            "layer_num 1\n"
            "layer 0\n"
            "{\n"
            "  type 3\n"
            "  map_name plume.dds org_file_day 1029461597 ; inline comment\n"
            "  alpha 200\n"
            "  color 128 64 32\n"
            "  uv_scroll_u -.5\n"
            "  uv_scroll_v 0.25\n"
            "  ani_alpha_flicker 1.0\n"
            "  ani_tex_frame 4\n"
            "  ani_tex_speed 8\n"
            "  alpha_sort TRUE\n"
            "  zwrite\n"
            "  tex_clamp\n"
            "  specular_flikering_scale 0.75\n"
            "  specular_flikering_speed 3.5\n"
            "}\n";
        const auto mat = ParseMaterialMst(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(matMstText.data()), matMstText.size()));
        SYN_REQUIRE(mat);
        SYN_CHECK((mat.Value().flags & kMstFlagLightMap) != 0u);
        SYN_CHECK((mat.Value().flags & kMstFlagTextureSplatting) != 0u);
        SYN_CHECK((mat.Value().flags & kMstFlagDetailTexture) != 0u);
        SYN_CHECK_EQ(mat.Value().detailTextureName, std::string("det.dds"));
        SYN_CHECK(std::fabs(mat.Value().detailScale - 4.5f) < 1e-4f);
        SYN_REQUIRE(mat.Value().layers.size() == std::size_t(1));
        const MstLayer& l0 = mat.Value().layers[0];
        SYN_CHECK_EQ(l0.mapName, std::string("plume.dds"));
        SYN_CHECK_EQ(l0.orgFileDay, 1029461597u);
        SYN_CHECK_EQ(l0.params.argb, 0xC8804020u);
        SYN_CHECK((l0.params.flags & kR3mLayerNoCollision) != 0u);
        SYN_CHECK((l0.params.flags & kR3mLayerTexClamp) != 0u);
        SYN_CHECK((l0.params.alphaType & kR3mAlphaSort) != 0u);
        SYN_CHECK((l0.params.alphaType & kR3mAlphaZWrite) != 0u);
        SYN_CHECK_EQ(l0.params.alphaFlickerRange, std::uint16_t(255));
        SYN_CHECK(std::fabs(l0.specularFlickerScale - 0.75f) < 1e-4f);
        const R3mLayerAnimSample sample = EvaluateR3mLayerAnim(l0.params, 0.5f);
        SYN_CHECK(std::fabs(sample.offsetU + 0.25f) < 1e-2f);
        SYN_CHECK(std::fabs(sample.offsetV - 0.125f) < 1e-2f);
        SYN_CHECK(std::fabs(sample.alphaMultiplier - 1.0f) < 1e-2f);

        // GradeEffect-style .mst omitting layer_num/light_map
        const std::string gradeText =
            "layer 0\n{\n  type 3\n  map_name .\\Chef\\GradeEffect\\Agrade.dds ;comment\n  alpha 100\n  color 255 255 255\n}\n";
        const auto grade = ParseMaterialMst(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(gradeText.data()), gradeText.size()));
        SYN_REQUIRE(grade);
        SYN_REQUIRE(grade.Value().layers.size() == std::size_t(1));
        SYN_CHECK_EQ(grade.Value().layers[0].mapName, std::string(".\\Chef\\GradeEffect\\Agrade.dds"));
    }

    // 3. MESH08 bone-weight normalization for overflow, negative, and zero-weight edge cases
    {
        Bytes msh;
        const char magic[6] = {'M', 'E', 'S', 'H', '0', '8'};
        msh.insert(msh.end(), magic, magic + 6);
        test::Put16(msh, 1u); // 1 object

        // 650-byte ObjectRecord (weightCount = 3 at offset 396)
        const std::size_t recStart = msh.size();
        msh.resize(recStart + kObjectRecordBytes, 0u);
        std::memcpy(msh.data() + recStart, "SkinTest", 8);
        const std::uint16_t weightCount = 3u;
        std::memcpy(msh.data() + recStart + 396, &weightCount, 2);

        // 3 MESH08 vertices (52 B each)
        test::Put16(msh, 3u);
        const auto pushMesh08Vert = [&](float w0, float w1, float w2)
        {
            const std::size_t vs = msh.size();
            msh.resize(vs + kMesh08VertexBytes, 0u);
            std::memcpy(msh.data() + vs + 12, &w0, 4);
            std::memcpy(msh.data() + vs + 16, &w1, 4);
            std::memcpy(msh.data() + vs + 20, &w2, 4);
        };
        pushMesh08Vert(0.8f, 0.8f, 0.4f);  // sum = 2.0 > 1.01 -> renormalized to (0.4, 0.4, 0.2, 0)
        pushMesh08Vert(-0.5f, 0.0f, 0.0f); // negative -> clamped to 0, falls back cleanly (w3=1 or {1,0,0,0})
        pushMesh08Vert(0.25f, 0.25f, 0.0f); // sum3 = 0.5 -> w3 = 0.5

        // 3 indices (1 triangle)
        test::Put16(msh, 3u);
        test::Put16(msh, 0u);
        test::Put16(msh, 1u);
        test::Put16(msh, 2u);

        // 1 bone group (404 B) with 1 bone name
        test::Put16(msh, 1u);
        const std::size_t gs = msh.size();
        msh.resize(gs + kMesh08GroupBytes, 0u);
        const std::uint32_t boneCount = 1u;
        std::memcpy(msh.data() + gs, &boneCount, 4);
        std::memcpy(msh.data() + gs + 4, "Bip01", 5);

        const auto parsed = ParseMesh(msh);
        SYN_REQUIRE(parsed);
        SYN_REQUIRE(parsed.Value().objects.size() == std::size_t(1));
        const MeshObject& obj = parsed.Value().objects[0];
        SYN_REQUIRE(obj.vertices.size() == std::size_t(3));
        for (const SkinnedVertex& v : obj.vertices)
        {
            float sum = 0.0f;
            for (const float w : v.weight)
            {
                SYN_CHECK(std::isfinite(w) && w >= 0.0f);
                sum += w;
            }
            SYN_CHECK(std::fabs(sum - 1.0f) < 1e-4f);
        }
        SYN_CHECK(std::fabs(obj.vertices[0].weight[0] - 0.4f) < 1e-4f);
        SYN_CHECK(std::fabs(obj.vertices[0].weight[2] - 0.2f) < 1e-4f);
        SYN_CHECK(std::fabs(obj.vertices[2].weight[3] - 0.5f) < 1e-4f);
    }
}

SYN_TEST(MiscAssets, Wave4EffectTimelinesSprSequencesBspEbpQueriesAndModelLoader)
{
    // 1. Deterministic Particle .SPT timeline evaluation (sub_8C3B10 / sub_8C73D0)
    {
        const std::string pText =
            "[Particle]\n"
            "entity_file aura.r3e\n"
            "num 4\n"
            "live_time 2.0\n"
            "time_speed 1.0\n"
            "gravity 0 -10 0\n"
            "start_power 2 10 0\n"
            "start_scale 1.0\n"
            "start_color 0 100 200\n"
            "start_alpha 0\n"
            "start_zrot rand(10,50)\n"
            "time 1.0\n"
            "  alpha 255\n"
            "  scale 3.0\n"
            "  color 255 200 100\n"
            "time 2.0\n"
            "  alpha 0\n"
            "  scale 1.0\n";
        const auto parsed = ParseParticleSpt(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(pText.data()), pText.size()));
        SYN_REQUIRE(parsed);
        SYN_CHECK_EQ(parsed.Value().keyframes.size(), std::size_t(2));

        const ParticleTimelineSample midA = EvaluateParticleSpt(parsed.Value(), 0.5f, 0u, 42u);
        const ParticleTimelineSample midB = EvaluateParticleSpt(parsed.Value(), 0.5f, 0u, 42u);
        SYN_CHECK(midA.active);
        SYN_CHECK(std::fabs(midA.scale - 2.0f) < 1e-4f);
        SYN_CHECK(std::fabs(midA.alpha - 0.5f) < 1e-3f);
        SYN_CHECK(std::fabs(midA.zRotDeg - midB.zRotDeg) < 1e-6f); // deterministic PRNG
        SYN_CHECK(midA.zRotDeg >= 10.0f && midA.zRotDeg <= 50.0f);
        // Kinematics at t=0.5: x = 2*0.5 = 1.0, y = 10*0.5 - 0.5*10*0.25 = 3.75
        SYN_CHECK(std::fabs(midA.localOffset.x - 1.0f) < 1e-4f);
        SYN_CHECK(std::fabs(midA.localOffset.y - 3.75f) < 1e-4f);

        const ParticleTimelineSample expired = EvaluateParticleSpt(parsed.Value(), 2.5f, 0u, 42u);
        SYN_CHECK(!expired.active);
    }

    // 2. Deterministic MagicTrack .SPT timeline & spawn event triggers
    {
        const std::string mtText =
            "[MagicTrack]\n"
            "create_type 10\n"
            "quake_time 1.0\n"
            "quake_density 4.0\n"
            "time 0.0\n"
            "entity_id 9011256\n"
            "pos xyz 1 2 3\n"
            "scale 1.25\n"
            "alpha 1.0\n"
            "alpha_apear 0.2\n"
            "alpha_dispear 0.8\n"
            "time 0.5\n"
            "entity_id 9011257\n"
            "pos xyz 4 5 6\n";
        const auto mt = ParseMagicTrackSpt(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(mtText.data()), mtText.size()));
        SYN_REQUIRE(mt);

        const MagicTrackTimelineSample s0 = EvaluateMagicTrackSpt(mt.Value(), 0.1f);
        SYN_CHECK(s0.quakeActive);
        SYN_CHECK(std::fabs(s0.quakeIntensity - 3.6f) < 1e-3f);
        SYN_REQUIRE(s0.activeSpawns.size() == std::size_t(1));
        SYN_CHECK_EQ(s0.activeSpawns[0].entityId, 9011256u);
        SYN_CHECK(std::fabs(s0.activeSpawns[0].alpha - 0.5f) < 1e-3f);

        std::vector<std::size_t> triggered;
        CollectMagicTrackSpawnEvents(mt.Value(), -0.01f, 0.25f, triggered);
        SYN_REQUIRE(triggered.size() == std::size_t(1));
        SYN_CHECK_EQ(triggered[0], std::size_t(0));
        CollectMagicTrackSpawnEvents(mt.Value(), 0.25f, 0.75f, triggered);
        SYN_REQUIRE(triggered.size() == std::size_t(1));
        SYN_CHECK_EQ(triggered[0], std::size_t(1));
    }

    // 3. SPR per-action sequence ranges and frame sampling (sub_8B80F0)
    {
        SprFile spr{};
        spr.actions.resize(2u);
        spr.actions[0].frames.resize(3u);
        spr.actions[1].frames.resize(5u);

        const std::vector<SprActionSequenceInfo> seq = BuildSprActionSequences(spr, 10.0f);
        SYN_REQUIRE(seq.size() == std::size_t(2));
        SYN_CHECK_EQ(seq[0].firstGlobalFrameIndex, std::size_t(0));
        SYN_CHECK_EQ(seq[0].frameCount, std::size_t(3));
        SYN_CHECK(std::fabs(seq[0].totalDurationSec - 0.3f) < 1e-4f);
        SYN_CHECK_EQ(seq[1].firstGlobalFrameIndex, std::size_t(3));
        SYN_CHECK_EQ(seq[1].frameCount, std::size_t(5));

        const SprSampledFrame loopSample = SampleSprActionFrame(spr, 1u, 0.65f, 10.0f, true);
        SYN_CHECK(loopSample.valid);
        SYN_CHECK_EQ(loopSample.frameIndex, std::size_t(1));
        SYN_CHECK_EQ(loopSample.globalFrameIndex, std::size_t(4));

        const SprSampledFrame clampSample = SampleSprActionFrame(spr, 0u, 9.0f, 10.0f, false);
        SYN_CHECK(clampSample.valid);
        SYN_CHECK_EQ(clampSample.frameIndex, std::size_t(2));
    }

    // 4. BSP leaf lighting/ambient + EBP entity fade (sub_8E3720) + EBP sphere/box sound volumes
    {
        BspFile bsp{};
        bsp.leaves.resize(2u);
        bsp.leaves[1].type = 2u;
        bsp.leaves[1].matGroupStartId = 0u;
        bsp.leaves[1].matGroupNum = 2u;
        bsp.matListInLeaf = {0u, 1u};
        bsp.matGroups.resize(2u);
        bsp.matGroups[0].lgtId = 7;
        bsp.matGroups[0].faceStartId = 0u;
        bsp.matGroups[0].faceNum = 1u;
        bsp.matGroups[1].lgtId = 3;
        bsp.matGroups[1].faceStartId = 0u;
        bsp.matGroups[1].faceNum = 0u;
        bsp.faceIds = {0u};
        bsp.faces = {BspFace{2u, 0u}};
        bsp.vertexIds = {0u, 1u};
        bsp.vertexColors = {0xFFFF0000u, 0xFF00FF00u}; // avg R=0.5, G=0.5, B=0.0

        const BspLeafLightingInfo light = QueryBspLeafLighting(bsp, 1);
        SYN_CHECK_EQ(light.leafIndex, 1);
        SYN_REQUIRE(light.lightmapIds.size() == std::size_t(2));
        SYN_CHECK_EQ(light.lightmapIds[0], std::int16_t(3));
        SYN_CHECK_EQ(light.lightmapIds[1], std::int16_t(7));
        SYN_CHECK(std::fabs(light.averageVertexAmbient.x - 0.5f) < 1e-3f);
        SYN_CHECK(std::fabs(light.averageVertexAmbient.y - 0.5f) < 1e-3f);
        SYN_CHECK(std::fabs(light.averageVertexAmbient.z) < 1e-3f);

        EbpFile ebp{};
        EbpEntityDef def{};
        def.fadeStart = 100.0f;
        def.fadeEnd = 200.0f;
        ebp.entityDefs.push_back(def);
        EbpEntityPlacement pl{};
        pl.entityDefId = 0u;
        pl.pos = {150.0f, 0.0f, 0.0f};
        ebp.placements.push_back(pl);
        ebp.entityIds = {0u};
        ebp.leafEntities = {EbpLeafSpan{0u, 0u}, EbpLeafSpan{0u, 1u}};

        std::vector<EbpEntityFadeSample> entities;
        QueryEbpLeafEntities(ebp, 1, {0.0f, 0.0f, 0.0f}, entities);
        SYN_REQUIRE(entities.size() == std::size_t(1));
        SYN_CHECK(std::fabs(entities[0].alpha - 0.5f) < 1e-3f);

        ebp.soundNames = {"wind.wav", "room.wav"};
        EbpSoundPlacement sphereSnd{};
        sphereSnd.soundDefId = 0u;
        sphereSnd.flag = kEbpSoundVolumeSphere;
        sphereSnd.pos = {0.0f, 0.0f, 0.0f};
        sphereSnd.scale = 50.0f;
        sphereSnd.attn = 150.0f;
        EbpSoundPlacement boxSnd{};
        boxSnd.soundDefId = 1u;
        boxSnd.flag = kEbpSoundVolumeBox;
        boxSnd.pos = {100.0f, 0.0f, 0.0f};
        boxSnd.boxScale = {200.0f, 100.0f, 100.0f};
        boxSnd.boxAttn = 0.5f;
        ebp.soundPlacements = {sphereSnd, boxSnd};

        std::vector<EbpSoundVolumeSample> sounds;
        QueryEbpSoundVolumesAtPoint(ebp, -1, {100.0f, 0.0f, 0.0f}, sounds);
        SYN_REQUIRE(sounds.size() == std::size_t(2));
        SYN_CHECK_EQ(sounds[0].soundName, std::string_view("room.wav"));
        SYN_CHECK(std::fabs(sounds[0].attenuation - 1.0f) < 1e-4f);
        SYN_CHECK_EQ(sounds[1].soundName, std::string_view("wind.wav"));
        SYN_CHECK(std::fabs(sounds[1].attenuation - 0.5f) < 1e-3f);
    }

    // 5. All 7 model categories directory map & LoadResolvedAssetBytes (loose + RFS)
    {
        SYN_CHECK_EQ(GetModelAssetDirs(ModelAssetCategory::Mau).meshDir, std::string_view("Character/Unit/Mesh"));
        SYN_CHECK_EQ(GetModelAssetDirs(ModelAssetCategory::Mount).boneDir, std::string_view("Item/Mount/Bone"));

        const std::filesystem::path tmp = ctx.TempDir();
        WriteBytesFile(tmp / "Item" / "Mount" / "Bone" / "MANTA.BN", {0x11u, 0x22u, 0x33u});
        WriteBytesFile(tmp / "Character" / "GuardTower" / "Mesh" / "GTM.RFS",
                       BuildSyntheticRfs({{"GT01.MSH", {0x44u, 0x55u}}}));

        const ResolvedAssetLocation looseLoc =
            ResolveCharacterOrMountAsset(tmp, GetModelAssetDirs(ModelAssetCategory::Mount).boneDir, "MANTA.BN");
        const auto looseBytes = LoadResolvedAssetBytes(looseLoc);
        SYN_REQUIRE(looseBytes);
        SYN_CHECK_EQ(looseBytes.Value().size(), std::size_t(3));

        const ResolvedAssetLocation rfsLoc =
            ResolveCharacterOrMountAsset(tmp, GetModelAssetDirs(ModelAssetCategory::GuardTower).meshDir, "gt01.msh");
        const auto rfsBytes = LoadResolvedAssetBytes(rfsLoc);
        SYN_REQUIRE(rfsBytes);
        SYN_REQUIRE(rfsBytes.Value().size() == std::size_t(2));
        SYN_CHECK_EQ(rfsBytes.Value()[0], std::uint8_t(0x44));
    }
}
