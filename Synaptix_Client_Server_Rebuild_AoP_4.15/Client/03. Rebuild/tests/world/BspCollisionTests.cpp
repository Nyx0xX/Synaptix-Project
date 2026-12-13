#include "TestHarness.h"

#include "assets/MapFiles.h"
#include "world/BspCollision.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;
using namespace synaptix::world;

namespace
{
std::vector<std::uint8_t> ReadBytesFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        return {};
    }
    const std::streamoff sz = in.tellg();
    if (sz <= 0)
    {
        return {};
    }
    std::vector<std::uint8_t> out(static_cast<std::size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(out.data()), sz))
    {
        return {};
    }
    return out;
}
} // namespace

SYN_TEST(WorldCollision, SyntheticFloorStepWallAndSlideMove)
{
    // CCW floor quad looking from +Y at Y = 10, X=[0..200], Z=[0..200], plus a NoCollision quad at Y=50.
    // Separate ramp quad at X=[200..260], Z=[0..200], Y rising from 10 to 18 (walkable step) and shelf at Y=200 (cliff).
    std::vector<core::Vec3> verts{
        {0.0f, 10.0f, 0.0f},     {0.0f, 10.0f, 200.0f},   {200.0f, 10.0f, 200.0f}, {200.0f, 10.0f, 0.0f},
        {0.0f, 50.0f, 0.0f},     {0.0f, 50.0f, 200.0f},   {200.0f, 50.0f, 200.0f}, {200.0f, 50.0f, 0.0f},
        {200.0f, 18.0f, 0.0f},   {200.0f, 18.0f, 200.0f}, {260.0f, 18.0f, 200.0f}, {260.0f, 18.0f, 0.0f},
        {260.0f, 200.0f, 0.0f},  {260.0f, 200.0f, 200.0f},{320.0f, 200.0f, 200.0f},{320.0f, 200.0f, 0.0f},
    };
    std::vector<std::uint32_t> vertIds{
        0, 1, 2, 3,
        4, 5, 6, 7,
        8, 9, 10, 11,
        12, 13, 14, 15,
    };
    std::vector<CollisionFace> faces{
        CollisionFace{{0.0f, 1.0f, 0.0f}, 10.0f, 0, 4, false},
        CollisionFace{{0.0f, 1.0f, 0.0f}, 50.0f, 4, 4, true},  // kR3mLayerNoCollision skipped!
        CollisionFace{{0.0f, 1.0f, 0.0f}, 18.0f, 8, 4, false}, // +8 Y step
        CollisionFace{{0.0f, 1.0f, 0.0f}, 200.0f, 12, 4, false}, // cliff +182 Y
    };
    BspLeaf leaf{};
    leaf.faceStartId = 0;
    leaf.faceNum = 4;
    std::vector<BspLeaf> leaves{leaf};
    std::vector<std::uint32_t> faceIds{0, 1, 2, 3};

    // Wall across Z = 100 blocking forward motion toward +Z (normal = (0, 0, -1), d = -100)
    CollisionWall wall{};
    wall.start = {0.0f, 0.0f, 100.0f};
    wall.end = {200.0f, 0.0f, 100.0f};
    wall.height = 120.0f;
    wall.normal = {0.0f, 0.0f, -1.0f};
    wall.d = -100.0f;

    BspCollision col;
    col.BuildSynthetic(std::move(verts), std::move(vertIds), std::move(faces), {}, std::move(leaves),
                       std::move(faceIds), {wall}, {}, {});

    // Floor query must skip NoCollision face at Y=50 and return Y=10
    SYN_CHECK_EQ(col.GetFirstYpos({100.0f, 0.0f, 50.0f}), 10.0f);
    // Out-of-bounds query returns kNoFloorSentinel (65535.0f)
    SYN_CHECK_EQ(col.GetFirstYpos({-50.0f, 0.0f, -50.0f}), kNoFloorSentinel);

    // Step slope: +8 Y step within kAbleHeight succeeds; +182 Y cliff or void fails
    float steppedY = 0.0f;
    SYN_CHECK(col.TryStepFloorY({195.0f, 10.0f, 50.0f}, {220.0f, 10.0f, 50.0f}, steppedY));
    SYN_CHECK_EQ(steppedY, 18.0f);
    SYN_CHECK(!col.TryStepFloorY({250.0f, 18.0f, 50.0f}, {290.0f, 18.0f, 50.0f}, steppedY));
    SYN_CHECK(!col.TryStepFloorY({100.0f, 10.0f, 50.0f}, {-100.0f, 10.0f, 50.0f}, steppedY));

    // Clear move on same side of wall succeeds
    core::Vec3 pushback{};
    SYN_CHECK(col.CanGoThere({50.0f, 10.0f, 40.0f}, {120.0f, 10.0f, 80.0f}, pushback));

    // Crossing wall at Z = 100 blocks & pushes back to Z <= 100 - kWallPushbackDist
    SYN_CHECK(!col.CanGoThere({100.0f, 10.0f, 50.0f}, {100.0f, 10.0f, 150.0f}, pushback));
    SYN_CHECK(pushback.z < 100.0f);

    // SlideMove diagonal across wall slides along X while remaining at Z < 100 and floor Y = 10
    const core::Vec3 slid = col.SlideMove({80.0f, 10.0f, 50.0f}, {140.0f, 10.0f, 150.0f});
    SYN_CHECK(slid.z < 100.0f);
    SYN_CHECK(slid.x > 100.0f);
    SYN_CHECK_EQ(slid.y, 10.0f);
}

SYN_TEST(WorldCollision, RealLobbyMapBuildsAndQueriesFloor)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path mapDir = *ctx.AssetRoot() / "Map" / "lobby";
    const auto bspBytes = ReadBytesFile(mapDir / "lobby.bsp");
    const auto ebpBytes = ReadBytesFile(mapDir / "lobby.ebp");
    const auto r3mBytes = ReadBytesFile(mapDir / "lobby.r3m");
    SYN_REQUIRE(!bspBytes.empty());
    SYN_REQUIRE(!ebpBytes.empty());
    SYN_REQUIRE(!r3mBytes.empty());

    const auto bsp = ParseBsp(bspBytes);
    const auto ebp = ParseEbp(ebpBytes);
    const auto r3m = ParseR3m(r3mBytes);
    SYN_REQUIRE(bsp);
    SYN_REQUIRE(ebp);
    SYN_REQUIRE(r3m);

    BspCollision col;
    SYN_REQUIRE(col.Build(bsp.Value(), &ebp.Value(), &r3m.Value()));
    SYN_CHECK(col.FaceCount() > 0u);
    SYN_CHECK(col.LeafCount() > 0u);

    // Probe near origin or around vertex centroid to verify real floor height lookup succeeds
    core::Vec3 probePos{};
    if (!bsp.Value().fVertices.empty())
    {
        double sx = 0.0;
        double sz = 0.0;
        for (const core::Vec3& v : bsp.Value().fVertices)
        {
            sx += v.x;
            sz += v.z;
        }
        probePos.x = static_cast<float>(sx / static_cast<double>(bsp.Value().fVertices.size()));
        probePos.z = static_cast<float>(sz / static_cast<double>(bsp.Value().fVertices.size()));
    }
    const float floorAtOrigin = col.GetFirstYpos({0.0f, 0.0f, 0.0f});
    const float floorAtCenter = col.GetFirstYpos(probePos);
    SYN_CHECK(floorAtOrigin != kNoFloorSentinel || floorAtCenter != kNoFloorSentinel);

    const core::Vec3 start{0.0f, floorAtOrigin != kNoFloorSentinel ? floorAtOrigin : 0.0f, 0.0f};
    const core::Vec3 moved = col.SlideMove(start, {start.x + 10.0f, start.y, start.z + 10.0f});
    SYN_CHECK(std::isfinite(moved.x) && std::isfinite(moved.y) && std::isfinite(moved.z));
}
