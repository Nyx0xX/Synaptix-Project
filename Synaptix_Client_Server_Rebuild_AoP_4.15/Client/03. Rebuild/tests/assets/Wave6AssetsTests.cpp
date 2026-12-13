#include "TestHarness.h"

#include "assets/MapFiles.h"
#include "core/File.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

SYN_TEST(Wave6Assets, SurfaceMaterialQuerySyntheticFloorWaterAndFallback)
{
    BspFile bsp{};
    // 3 horizontal quads (4 verts each = 12 verts):
    //   Quad 0: stone floor at y = 0, XZ in [-50..50]
    //   Quad 1: water plane at y = 4, XZ in [-50..50]
    //   Quad 2: grass patch at y = 1, XZ in [60..120]
    bsp.fVertices = {
        {-50.0f, 0.0f, -50.0f}, {50.0f, 0.0f, -50.0f}, {50.0f, 0.0f, 50.0f}, {-50.0f, 0.0f, 50.0f},
        {-50.0f, 4.0f, -50.0f}, {50.0f, 4.0f, -50.0f}, {50.0f, 4.0f, 50.0f}, {-50.0f, 4.0f, 50.0f},
        {60.0f, 1.0f, -40.0f},  {120.0f, 1.0f, -40.0f}, {120.0f, 1.0f, 40.0f}, {60.0f, 1.0f, 40.0f},
    };
    bsp.vertexIds = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    bsp.faces = {BspFace{4u, 0u}, BspFace{4u, 4u}, BspFace{4u, 8u}};
    bsp.faceIds = {0u, 1u, 2u};

    BspMatGroup mgStone{};
    mgStone.faceStartId = 0u;
    mgStone.faceNum = 1u;
    mgStone.mtlId = 0;
    mgStone.bbMin = {-50, 0, -50};
    mgStone.bbMax = {50, 0, 50};

    BspMatGroup mgWater{};
    mgWater.faceStartId = 1u;
    mgWater.faceNum = 1u;
    mgWater.mtlId = 1;
    mgWater.bbMin = {-50, 4, -50};
    mgWater.bbMax = {50, 4, 50};

    BspMatGroup mgGrass{};
    mgGrass.faceStartId = 2u;
    mgGrass.faceNum = 1u;
    mgGrass.mtlId = 2;
    mgGrass.bbMin = {60, 1, -40};
    mgGrass.bbMax = {120, 1, 40};

    bsp.matGroups = {mgStone, mgWater, mgGrass};

    R3mFile r3m{};
    R3mMaterial mStone{};
    mStone.name = "stone_floor";
    R3mLayer lStone{};
    lStone.surface = 1;
    mStone.layers.push_back(lStone);

    R3mMaterial mWater{};
    mWater.name = "water_pool";
    R3mLayer lWater{};
    lWater.surface = 2;
    lWater.flags = kR3mLayerWater | kR3mLayerNoCollision;
    mWater.layers.push_back(lWater);

    R3mMaterial mGrass{};
    mGrass.name = "grass_field";
    R3mLayer lGrass{};
    lGrass.surface = 3;
    mGrass.layers.push_back(lGrass);
    r3m.materials = {mStone, mWater, mGrass};

    R3tFile r3t{};
    r3t.entries.push_back(R3tEntry{"stone01.dds", 0u, 0u, {}});
    r3t.entries.push_back(R3tEntry{"water01.dds", 0u, 0u, {}});
    r3t.entries.push_back(R3tEntry{"grass01.dds", 0u, 0u, {}});

    // Standing above water plane -> selects water surface at y = 4
    const SurfaceMaterialHit waterHit = QuerySurfaceMaterialAtPoint(bsp, &r3m, &r3t, {0.0f, 10.0f, 0.0f}, 25.0f);
    SYN_REQUIRE(waterHit.found);
    SYN_CHECK(waterHit.isWater);
    SYN_CHECK(waterHit.isNoCollision);
    SYN_CHECK_EQ(waterHit.materialName, std::string_view("water_pool"));
    SYN_CHECK_EQ(waterHit.textureName, std::string_view("water01.dds"));
    SYN_CHECK(std::fabs(waterHit.surfaceY - 4.0f) < 1e-4f);

    // Querying near riverbed with tight maxStepUp -> selects stone floor at y = 0
    const SurfaceMaterialHit stoneHit = QuerySurfaceMaterialAtPoint(bsp, &r3m, &r3t, {5.0f, 1.0f, -5.0f}, 1.0f);
    SYN_REQUIRE(stoneHit.found);
    SYN_CHECK(!stoneHit.isWater);
    SYN_CHECK_EQ(stoneHit.materialName, std::string_view("stone_floor"));
    SYN_CHECK_EQ(stoneHit.textureName, std::string_view("stone01.dds"));
    SYN_CHECK(std::fabs(stoneHit.surfaceY) < 1e-4f);

    // Querying over grass patch
    const SurfaceMaterialHit grassHit = QuerySurfaceMaterialAtPoint(bsp, &r3m, &r3t, {90.0f, 5.0f, 0.0f});
    SYN_REQUIRE(grassHit.found);
    SYN_CHECK_EQ(grassHit.materialName, std::string_view("grass_field"));
    SYN_CHECK_EQ(grassHit.textureName, std::string_view("grass01.dds"));
    SYN_CHECK(std::fabs(grassHit.surfaceY - 1.0f) < 1e-4f);
}

SYN_TEST(Wave6Assets, LobbyCameraSequenceMultiTrackAndCrossfade)
{
    CamFile cam{};
    cam.startFrame = 0u;
    cam.endFrame = 30u;

    const auto makeTrack = [](std::string name, float fov, core::Vec3 p0, core::Vec3 p1, core::Vec3 target)
    {
        CamTrack t{};
        t.name = std::move(name);
        t.fov = fov;
        t.tdist = 50.0f;

        CamNode eye{};
        eye.quat = {0.0f, 0.0f, 0.0f, 1.0f};
        eye.posKeys.push_back(BspPosKey{0.0f, {p0.x, p0.y, p0.z}});
        eye.posKeys.push_back(BspPosKey{30.0f, {p1.x, p1.y, p1.z}});

        CamNode tgt{};
        tgt.quat = {0.0f, 0.0f, 0.0f, 1.0f};
        tgt.pos = target;

        t.nodes = {eye, tgt};
        return t;
    };

    cam.cameras.push_back(makeTrack("c_01_01", 0.9f, {0.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 100.0f}));
    cam.cameras.push_back(
        makeTrack("c_ex01", 1.1f, {100.0f, 10.0f, 0.0f}, {100.0f, 40.0f, 0.0f}, {100.0f, 10.0f, 100.0f}));

    SYN_CHECK_EQ(FindCamTrackIndexByName(cam, "C_01_01"), 0);
    SYN_CHECK_EQ(FindCamTrackIndexByName(cam, "c_ex01"), 1);
    SYN_CHECK_EQ(FindCamTrackIndexByName(cam, "missing"), -1);

    const std::vector<CamSequenceSegment> segs = BuildCamSequenceSegments(cam, {}, 30.0f);
    SYN_REQUIRE(segs.size() == std::size_t(2));
    SYN_CHECK(std::fabs(segs[0].durationSec - 1.0f) < 1e-4f);
    SYN_CHECK(std::fabs(segs[1].durationSec - 1.0f) < 1e-4f);

    // Mid first segment (no blend)
    const CamSequenceSample sMid0 = SampleLobbyCameraSequence(cam, 0.5f, {}, 30.0f, true, 0.2f);
    SYN_REQUIRE(sMid0.valid);
    SYN_CHECK_EQ(sMid0.segmentIndex, std::size_t(0));
    SYN_CHECK(std::fabs(sMid0.pose.position.x - 15.0f) < 1e-3f);

    // End of first segment blends smoothly toward second segment start (x = 100)
    const CamSequenceSample sBlend = SampleLobbyCameraSequence(cam, 0.9f, {}, 30.0f, true, 0.2f);
    SYN_REQUIRE(sBlend.valid);
    SYN_CHECK_EQ(sBlend.segmentIndex, std::size_t(0));
    SYN_CHECK(sBlend.pose.position.x > 40.0f && sBlend.pose.position.x < 90.0f);

    // Mid second segment
    const CamSequenceSample sMid1 = SampleLobbyCameraSequence(cam, 1.5f, {}, 30.0f, true, 0.2f);
    SYN_REQUIRE(sMid1.valid);
    SYN_CHECK_EQ(sMid1.segmentIndex, std::size_t(1));
    SYN_CHECK(std::fabs(sMid1.pose.position.y - 25.0f) < 1e-3f);

    // Looping wraps back to segment 0 at t = 2.5s
    const CamSequenceSample sWrap = SampleLobbyCameraSequence(cam, 2.5f, {}, 30.0f, true, 0.0f);
    SYN_REQUIRE(sWrap.valid);
    SYN_CHECK_EQ(sWrap.segmentIndex, std::size_t(0));
    SYN_CHECK(std::fabs(sWrap.pose.position.x - 15.0f) < 1e-3f);

    // Non-looping clamps at end of last segment
    const CamSequenceSample sClamp = SampleLobbyCameraSequence(cam, 10.0f, {}, 30.0f, false, 0.0f);
    SYN_REQUIRE(sClamp.valid);
    SYN_CHECK_EQ(sClamp.segmentIndex, std::size_t(1));
    SYN_CHECK(std::fabs(sClamp.pose.position.y - 40.0f) < 1e-3f);
}

SYN_TEST(Wave6Assets, LiveInstallBspR3mSurfaceMaterialAndLobbyCam)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // 1. Live BSP -> R3M -> R3T surface material query on real shipped maps
    for (const char* mapSub : {"accretia/accretia", "NeutralC/NeutralC"})
    {
        const auto bspBytes = core::ReadFile(root / "Map" / (std::string(mapSub) + ".bsp"));
        const auto r3mBytes = core::ReadFile(root / "Map" / (std::string(mapSub) + ".r3m"));
        const auto r3tBytes = core::ReadFile(root / "Map" / (std::string(mapSub) + ".r3t"));
        SYN_REQUIRE(bspBytes && r3mBytes && r3tBytes);

        const auto bsp = ParseBsp(bspBytes.Value());
        const auto r3m = ParseR3m(r3mBytes.Value());
        const auto r3t = ParseR3t(r3tBytes.Value());
        SYN_REQUIRE(bsp && r3m && r3t);

        // Pick the centroid of the first valid horizontal triangle in the map
        core::Vec3 probe{};
        bool foundProbe = false;
        for (const BspMatGroup& mg : bsp.Value().matGroups)
        {
            if (mg.mtlId < 0 || mg.faceNum == 0u || mg.faceStartId >= bsp.Value().faceIds.size())
            {
                continue;
            }
            const std::uint32_t faceId = bsp.Value().faceIds[mg.faceStartId];
            if (faceId >= bsp.Value().faces.size())
            {
                continue;
            }
            const BspFace& face = bsp.Value().faces[faceId];
            if (face.vertexCount < 3u || face.vertexStartId + 3u > bsp.Value().vertexIds.size())
            {
                continue;
            }
            const core::Vec3& v0 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 0u]];
            const core::Vec3& v1 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 1u]];
            const core::Vec3& v2 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 2u]];
            const float areaXZ = std::fabs((v2.x - v0.x) * (v1.z - v0.z) - (v2.z - v0.z) * (v1.x - v0.x));
            if (areaXZ > 1.0f)
            {
                probe = {(v0.x + v1.x + v2.x) / 3.0f, (v0.y + v1.y + v2.y) / 3.0f + 5.0f,
                         (v0.z + v1.z + v2.z) / 3.0f};
                foundProbe = true;
                break;
            }
        }
        SYN_REQUIRE(foundProbe);

        const SurfaceMaterialHit hit = QuerySurfaceMaterialAtPoint(bsp.Value(), &r3m.Value(), &r3t.Value(), probe);
        SYN_REQUIRE(hit.found);
        SYN_CHECK(!hit.materialName.empty());
        SYN_CHECK(std::isfinite(hit.surfaceY));
        ctx.Note(std::format("{} surface at ({:.1f},{:.1f},{:.1f}): mat='{}' tex='{}' y={:.1f}", mapSub, probe.x,
                             probe.y, probe.z, hit.materialName, hit.textureName, hit.surfaceY));
    }

    // 2. Live Map/lobby/lobby.cam multi-camera sequence evaluation
    const auto camBytes = core::ReadFile(root / "Map" / "lobby" / "lobby.cam");
    SYN_REQUIRE(camBytes);
    const auto cam = ParseCam(camBytes.Value());
    SYN_REQUIRE(cam);
    SYN_CHECK_EQ(cam.Value().cameras.size(), std::size_t(24));
    SYN_CHECK(FindCamTrackIndexByName(cam.Value(), "c_01_01") >= 0);
    SYN_CHECK(FindCamTrackIndexByName(cam.Value(), "c_ex01") >= 0);

    const std::vector<CamSequenceSegment> allSegs = BuildCamSequenceSegments(cam.Value(), {}, kDefaultCamFps);
    SYN_CHECK(allSegs.size() >= 20u);

    const std::array<std::string_view, 4> lobbyOrder{"c_01_01", "c_02_01", "c_ex01", "c_ex02"};
    for (const float t : {0.0f, 15.0f, 49.9f, 75.0f, 125.0f, 500.0f})
    {
        const CamSequenceSample s = SampleLobbyCameraSequence(cam.Value(), t, lobbyOrder, kDefaultCamFps, true, 0.35f);
        SYN_REQUIRE(s.valid);
        SYN_CHECK(s.pose.valid);
        SYN_CHECK(s.pose.fov > 0.1f && s.pose.fov < 3.1f);
        SYN_CHECK(std::isfinite(s.pose.position.x) && std::isfinite(s.pose.position.y) &&
                  std::isfinite(s.pose.position.z));
        SYN_CHECK(std::isfinite(s.pose.target.x) && std::isfinite(s.pose.target.y) && std::isfinite(s.pose.target.z));
    }
}
