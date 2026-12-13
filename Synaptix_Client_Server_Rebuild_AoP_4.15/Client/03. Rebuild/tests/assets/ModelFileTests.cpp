#include "TestHarness.h"

#include "assets/DdsFile.h"
#include "assets/ModelFiles.h"
#include "assets/RfsArchive.h"
#include "data/DataTestSupport.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

namespace
{
using Bytes = std::vector<std::uint8_t>;

void PutF(Bytes& out, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, 4);
    test::Put32(out, bits);
}

template <class Parse>
int AcceptedPrefixes(const Bytes& valid, Parse parse)
{
    int accepted = 0;
    for (std::size_t length = 0; length < valid.size(); ++length)
    {
        accepted += parse(std::span<const std::uint8_t>(valid.data(), length)) ? 1 : 0;
    }
    Bytes longer = valid;
    longer.push_back(0);
    return accepted + (parse(std::span<const std::uint8_t>(longer)) ? 1 : 0);
}

void PutRecord(Bytes& out, const std::string& name, const std::string& parent, std::uint16_t vertices, std::uint16_t triangles,
               std::uint16_t weights, std::uint32_t flag)
{
    const std::size_t start = out.size();
    test::PutFixed(out, name, 100);
    test::PutFixed(out, parent, 100);
    for (int m = 0; m < 48; ++m)
    {
        PutF(out, static_cast<float>(m));
    }
    test::Put16(out, vertices);
    test::Put16(out, triangles);
    test::Put16(out, weights);
    test::PutFixed(out, "tex.dds", 100);
    test::PutFixed(out, "", 100);
    for (float f : {1.0f, 2.0f, 3.0f, -1.0f, -2.0f, -3.0f})
    {
        PutF(out, f);
    }
    out.resize(start + 642, 0);
    test::Put32(out, flag);
    out.resize(start + kObjectRecordBytes, 0);
}

void PutLegacyGeometry(Bytes& out)
{
    for (int v = 0; v < 3; ++v)
    {
        for (float f : {static_cast<float>(v), 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})
        {
            PutF(out, f);
        }
    }
    for (std::uint32_t i : {0u, 1u, 2u})
    {
        test::Put32(out, i);
    }
    for (int c = 0; c < 3; ++c)
    {
        PutF(out, 0.0f);
        PutF(out, 0.0f);
        PutF(out, 1.0f);
    }
    for (int c = 0; c < 3; ++c)
    {
        PutF(out, 0.25f * static_cast<float>(c));
        PutF(out, 0.5f);
        PutF(out, 0.0f);
    }
    test::Put32(out, 0);
}

Bytes LegacyMesh(bool compact)
{
    Bytes out;
    test::Put16(out, 1);
    PutRecord(out, "body", "NULL", 3, 1, 1, compact ? 1u : 0u);
    PutLegacyGeometry(out);
    if (compact)
    {
        test::Put32(out, 2);
        test::PutFixed(out, "Bip01", 100);
        test::PutFixed(out, "Bip01 Spine", 100);
        test::Put32(out, 1);
        test::Put32(out, 2);
        test::Put32(out, 1);
        test::Put32(out, 0);
        test::Put32(out, static_cast<std::uint32_t>(-1));
        test::Put32(out, static_cast<std::uint32_t>(-1));
        for (float w : {0.75f, 0.25f, 0.0f, 0.0f})
        {
            PutF(out, w);
        }
    }
    else
    {
        test::Put32(out, 1);
        test::Put32(out, 2);
        test::PutFixed(out, "Bip01 Spine", 100);
        test::PutFixed(out, "Bip01", 100);
        test::PutFixed(out, "", 100);
        test::PutFixed(out, "", 100);
        for (float w : {0.75f, 0.25f, 0.0f, 0.0f})
        {
            PutF(out, w);
        }
    }
    return out;
}

Bytes Mesh08(std::uint32_t groupNames = 2, std::uint16_t badIndex = 0, std::uint16_t indexCount = 3)
{
    Bytes out;
    test::PutText(out, "MESH08");
    test::Put16(out, 1);
    PutRecord(out, "body", "NULL", 99, 99, 5, 0);
    test::Put16(out, 3);
    for (int v = 0; v < 3; ++v)
    {
        for (float f : {static_cast<float>(v), 1.0f, 2.0f, 0.6f, 0.3f, 0.0f})
        {
            PutF(out, f);
        }
        for (std::uint16_t b : {std::uint16_t(1), std::uint16_t(0), std::uint16_t(0), std::uint16_t(0)})
        {
            test::Put16(out, b);
        }
        for (float f : {0.0f, 1.0f, 0.0f, 0.5f, 0.25f, 0.0f, 0.0f, 0.0f})
        {
            PutF(out, f);
        }
    }
    test::Put16(out, indexCount);
    for (std::uint16_t i = 0; i < indexCount; ++i)
    {
        test::Put16(out, i == 2 && badIndex != 0 ? badIndex : i);
    }
    test::Put16(out, 1);
    test::Put32(out, groupNames);
    for (int n = 0; n < 4; ++n)
    {
        test::PutFixed(out, n == 0 ? "Bip01" : n == 1 ? "Bip01 Spine" : "", 100);
    }
    return out;
}
} // namespace

SYN_TEST(Rfs, DirectoryAndLookup)
{
    Bytes file;
    test::Put32(file, 2);
    const std::size_t dataStart = 4 + 2 * kRfsEntryBytes;
    test::PutFixed(file, "A.ANI", kRfsNameBytes);
    test::Put32(file, static_cast<std::uint32_t>(dataStart));
    test::Put32(file, 3);
    Bytes odd = {'B', 'A', 'D', 0xB5, 0x03, 0, 0};
    odd.resize(kRfsNameBytes, 0);
    file.insert(file.end(), odd.begin(), odd.end());
    test::Put32(file, static_cast<std::uint32_t>(dataStart + 3));
    test::Put32(file, 1);
    file.insert(file.end(), {1, 2, 3, 4});
    const auto archive = RfsArchive::FromBytes(file);
    SYN_REQUIRE(archive);
    SYN_CHECK_EQ(archive.Value().EntryCount(), std::size_t(2));
    SYN_CHECK_EQ(archive.Value().Entry(1).name, std::string_view("BAD"));
    SYN_CHECK(archive.Value().Entry(1).nameTruncated);
    SYN_CHECK(!archive.Value().Entry(0).nameTruncated);
    SYN_CHECK_EQ(*archive.Value().Find("a.ani"), std::size_t(0));
    SYN_CHECK_EQ(archive.Value().Data(0).size(), std::size_t(3));
    SYN_CHECK_EQ(archive.Value().Data(1)[0], std::uint8_t(4));
    Bytes outside = file;
    outside[4 + kRfsNameBytes + 4] = 9;
    SYN_CHECK(!RfsArchive::FromBytes(outside));
    Bytes bigDirectory = file;
    bigDirectory[0] = 200;
    SYN_CHECK(!RfsArchive::FromBytes(bigDirectory));
    SYN_CHECK(!RfsArchive::FromBytes({}));
}

SYN_TEST(Dds, PlainLockedAndSizes)
{
    Bytes file(128, 0);
    std::memcpy(file.data(), "DDS ", 4);
    file[4] = 124;
    file[12] = 8;
    file[16] = 8;
    file[28] = 4;
    file[80] = 4;
    std::memcpy(file.data() + 84, "DXT1", 4);
    file.resize(128 + 32 + 8 + 8 + 8, 0x11); // 8x8 DXT1: 4 blocks + 1 + 1 + 1
    const auto plain = InspectDds(file);
    SYN_REQUIRE(plain);
    SYN_CHECK(!plain.Value().wasLocked);
    SYN_CHECK_EQ(plain.Value().expectedDataBytes, std::size_t(56));
    Bytes locked = file;
    UnlockDdsHeader(std::span<std::uint8_t, kDdsHeaderBytes>(locked.data(), kDdsHeaderBytes));
    const auto unlocked = InspectDds(locked);
    SYN_REQUIRE(unlocked);
    SYN_CHECK(unlocked.Value().wasLocked);
    SYN_CHECK(UnlockedCopy(locked) == file);
    SYN_CHECK(UnlockedCopy(file) == file);
    Bytes shortBody = file;
    shortBody.pop_back();
    SYN_CHECK(!InspectDds(shortBody));
    Bytes badSize = file;
    badSize[4] = 120;
    SYN_CHECK(!InspectDds(badSize));
    Bytes rgb(128, 0);
    std::memcpy(rgb.data(), "DDS ", 4);
    rgb[4] = 124;
    rgb[12] = 2;
    rgb[16] = 3;
    rgb[80] = 0x40;
    rgb[88] = 16;
    rgb.resize(128 + 12, 0);
    const auto rgb16 = InspectDds(rgb);
    SYN_REQUIRE(rgb16);
    SYN_CHECK_EQ(rgb16.Value().expectedDataBytes, std::size_t(12));
    SYN_CHECK(!InspectDds(Bytes(100, 0)));
}

SYN_TEST(Mesh, LegacyCompactAndExpandedWeights)
{
    for (bool compact : {true, false})
    {
        const Bytes file = LegacyMesh(compact);
        const auto mesh = ParseMesh(file);
        SYN_REQUIRE(mesh);
        const MeshObject& object = mesh.Value().objects[0];
        SYN_CHECK(!mesh.Value().mesh08);
        SYN_CHECK(object.skinned);
        SYN_CHECK_EQ(object.vertices.size(), std::size_t(3));
        SYN_CHECK_EQ(object.indices[2], 2u);
        SYN_CHECK_EQ(object.vertices[1].position.x, 1.0f);
        SYN_CHECK_EQ(object.vertices[2].u, 0.5f);
        SYN_CHECK_EQ(object.vertices[2].normal.z, 1.0f);
        SYN_CHECK_EQ(object.unweightedVertexCount, 2u);
        SYN_CHECK_EQ(object.vertices[1].weight[0], 0.75f);
        SYN_CHECK_EQ(object.boneNames[object.vertices[1].bone[0]], std::string("Bip01 Spine"));
        SYN_CHECK_EQ(object.boneNames[object.vertices[1].bone[1]], std::string("Bip01"));
        SYN_CHECK_EQ(object.record.boundsMin.z, -3.0f);
        SYN_CHECK_EQ(AcceptedPrefixes(file, [](auto s) { return ParseMesh(s).Ok(); }), 0);
    }
    Bytes badVertex = LegacyMesh(true);
    badVertex[badVertex.size() - 40] = 7; // weight record vertex index
    SYN_CHECK(!ParseMesh(badVertex));
    Bytes badBone = LegacyMesh(true);
    badBone[badBone.size() - 32] = 5; // first dictionary index
    SYN_CHECK(!ParseMesh(badBone));
    Bytes emptyDictionary;
    test::Put16(emptyDictionary, 1);
    PutRecord(emptyDictionary, "body", "NULL", 3, 1, 1, 1);
    PutLegacyGeometry(emptyDictionary);
    test::Put32(emptyDictionary, 0); // flag set, dictionary 0: nothing more is read (:810289)
    SYN_CHECK(ParseMesh(emptyDictionary).Ok());
    Bytes empty;
    test::Put16(empty, 0);
    const auto none = ParseMesh(empty);
    SYN_REQUIRE(!none);
    SYN_CHECK(none.GetError().message.starts_with(kEmptyMeshError));
}

SYN_TEST(Mesh, Mesh08SkinAndValidation)
{
    const Bytes file = Mesh08();
    const auto mesh = ParseMesh(file);
    SYN_REQUIRE(mesh);
    const MeshObject& object = mesh.Value().objects[0];
    SYN_CHECK(mesh.Value().mesh08);
    SYN_CHECK_EQ(object.vertices.size(), std::size_t(3));
    SYN_CHECK_EQ(object.boneNames.size(), std::size_t(2));
    SYN_CHECK_EQ(object.vertices[0].bone[0], std::uint16_t(1));
    SYN_CHECK(std::abs(object.vertices[0].weight[3] - 0.1f) < 1e-5f);
    SYN_CHECK_EQ(object.vertices[2].u, 0.5f);
    SYN_CHECK_EQ(object.invalidInfluenceCount, 0u);
    SYN_CHECK_EQ(AcceptedPrefixes(file, [](auto s) { return ParseMesh(s).Ok(); }), 0);
    SYN_CHECK(!ParseMesh(Mesh08(5)));
    SYN_CHECK(!ParseMesh(Mesh08(2, 9)));
    SYN_CHECK(!ParseMesh(Mesh08(2, 0, 2)));
    const auto oneName = ParseMesh(Mesh08(1));
    SYN_REQUIRE(oneName);
    SYN_CHECK(oneName.Value().objects[0].invalidInfluenceCount > 0);
}

SYN_TEST(Skeleton, ParentsAndBbx)
{
    Bytes file;
    test::Put16(file, 3);
    for (const auto& [name, parent] : {std::pair{"Bip01", "NULL"}, std::pair{"Bip01 Spine", "Bip01"}, std::pair{"Orphan", "Missing"}})
    {
        PutRecord(file, name, parent, 3, 1, 0, 0);
        PutLegacyGeometry(file);
    }
    const auto skeleton = ParseSkeleton(file);
    SYN_REQUIRE(skeleton);
    SYN_CHECK_EQ(skeleton.Value().bones[0].parent, -1);
    SYN_CHECK_EQ(skeleton.Value().bones[1].parent, 0);
    SYN_CHECK_EQ(skeleton.Value().bones[2].parent, -1);
    SYN_CHECK_EQ(skeleton.Value().unresolvedParentCount, 1u);
    SYN_CHECK_EQ(skeleton.Value().bones[1].record.localMatrix[0], 16.0f);
    SYN_CHECK_EQ(AcceptedPrefixes(file, [](auto s) { return ParseSkeleton(s).Ok(); }), 0);

    Bytes box;
    test::PutFixed(box, "box", 256);
    for (float f : {1.0f, 2.0f, 3.0f, -1.0f, -2.0f, -3.0f})
    {
        PutF(box, f);
    }
    const auto bbx = ParseBbx(box);
    SYN_REQUIRE(bbx);
    SYN_CHECK_EQ(bbx.Value().min.y, -2.0f);
    box.push_back(0);
    SYN_CHECK(!ParseBbx(box));
}

SYN_TEST(Animation, AllKeyKindsAndCursor)
{
    Bytes file;
    test::Put16(file, 1);
    test::PutFixed(file, "Bip01", 100);
    test::Put16(file, 1);
    test::Put16(file, 320);
    file.insert(file.end(), 36, 0);
    test::Put16(file, 2);
    for (std::uint32_t tick : {0u, 160u})
    {
        for (float f : {0.0f, 0.0f, 0.0f, 1.0f})
        {
            PutF(file, f);
        }
        test::Put32(file, tick);
    }
    for (int kind = 0; kind < 2; ++kind)
    {
        test::Put16(file, 1);
        for (float f : {1.0f, 2.0f, 3.0f})
        {
            PutF(file, f);
        }
        test::Put32(file, 0);
    }
    test::Put16(file, 1);
    PutF(file, 0.5f);
    test::Put32(file, 160);
    const auto ani = ParseAnimation(file);
    SYN_REQUIRE(ani);
    const AnimationTrack& track = ani.Value().tracks[0];
    SYN_CHECK_EQ(track.maxTick, std::uint16_t(320));
    SYN_CHECK_EQ(track.rotation.size(), std::size_t(2));
    SYN_CHECK_EQ(track.rotation[1].tick, 160u);
    SYN_CHECK_EQ(track.position[0].z, 3.0f);
    SYN_CHECK_EQ(track.scale.size(), std::size_t(1));
    SYN_CHECK_EQ(track.alpha[0].value, 0.5f);
    SYN_CHECK_EQ(AcceptedPrefixes(file, [](auto s) { return ParseAnimation(s).Ok(); }), 0);
    Bytes cursor = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'A', 'C', 'O', 'N'};
    const auto riff = ParseAnimation(cursor);
    SYN_REQUIRE(!riff);
    SYN_CHECK(riff.GetError().message.starts_with(kCursorAnimationError));
}
