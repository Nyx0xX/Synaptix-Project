#include "TestHarness.h"

#include "assets/Wave8AssetParity.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

namespace
{
std::span<const std::uint8_t> AsBytes(const std::string& s) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}
} // namespace

SYN_TEST(Wave8Assets, BspPointLightSamplerMapTableParityAndTodSync)
{
    // 1. Exact barycentric lightmap UV & vertex-color sampler + 0.65*rgb + 25.5 bake (sub_8A0EF0 / sub_89F770 / sub_89FEB0)
    BspFile bsp{};
    bsp.fVertices = {
        {0.0f, 0.0f, 0.0f},
        {100.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 100.0f},
    };
    bsp.vertexColors = {0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu};
    bsp.vertexIds = {0u, 1u, 2u};
    bsp.lgtUvs = {{0, 0}, {32767, 0}, {0, 32767}};
    bsp.faces = {BspFace{3u, 0u}};
    bsp.faceIds = {0u};
    BspMatGroup mg{};
    mg.faceStartId = 0u;
    mg.faceNum = 1u;
    mg.lgtId = 4;
    mg.bbMin = {0, -1, 0};
    mg.bbMax = {100, 1, 100};
    bsp.matGroups = {mg};

    // Probe at centroid (33.33, 45, 33.33): misses probeHeight=30, hits on sub_8E1DB0 2x retry (60)!
    const BspPointLightSample hit = SampleBspPointLight(bsp, {100.0f / 3.0f, 45.0f, 100.0f / 3.0f}, 30.0f, true);
    SYN_REQUIRE(hit.hit);
    SYN_CHECK_EQ(hit.lightmapId, std::int16_t(4));
    SYN_CHECK(std::fabs(hit.lightmapUv[0] - (1.0f / 3.0f)) < 1e-2f);
    SYN_CHECK(std::fabs(hit.lightmapUv[1] - (1.0f / 3.0f)) < 1e-2f);
    // Raw vertex color at centroid: R=85, G=85, B=85 -> baked = floor(85*0.65 + 25.5) = 80 (0x50)
    SYN_CHECK_EQ((hit.bakedEntityArgb >> 16u) & 0xFFu, 80u);
    SYN_CHECK_EQ((hit.bakedEntityArgb >> 8u) & 0xFFu, 80u);
    SYN_CHECK_EQ(hit.bakedEntityArgb & 0xFFu, 80u);

    // 2. MapTable parity & TOD clock sync (sub_75A130 / sub_75A510)
    bsp.nodes.resize(5u);
    bsp.leaves.resize(3u);
    EbpFile ebp{};
    ebp.cfLeaves.resize(3u);
    ebp.leafEntities.resize(3u);
    SYN_CHECK(ValidateBspMapTableParity(bsp, &ebp, 3u, 5u).valid);
    SYN_CHECK(!ValidateBspMapTableParity(bsp, &ebp, 4u, 5u).valid);
    ebp.leafEntities.resize(2u);
    SYN_CHECK(!ValidateBspMapTableParity(bsp, &ebp, 3u, 5u).valid);

    // 12:00:00 -> 0.5f; +6 hours (21,600,000 ms) -> 0.75f
    SYN_CHECK(std::fabs(ComputeZoneTimeOfDayNormalized(12u, 0u, 0u, 0u, 1.0) - 0.5f) < 1e-4f);
    SYN_CHECK(std::fabs(ComputeZoneTimeOfDayNormalized(12u, 0u, 0u, 21600000u, 1.0) - 0.75f) < 1e-4f);
}

SYN_TEST(Wave8Assets, RtMovieActorAndCueOrchestration)
{
    const std::string scriptText =
        "; RTMovie synthetic cutscene\n"
        "camera c_01_01\n"
        "actor Hero dummy_hero Bip01 0 100\n"
        "effect1 10 1001 Hero 0 5 0\n"
        "sound 25 2744001\n"
        "effect2 40 2002 Hero\n"
        "cameracut 50 c_02_01\n";
    auto scriptRes = ParseRtMovieScript(AsBytes(scriptText));
    SYN_REQUIRE(scriptRes);
    RtMovieScript script = std::move(scriptRes).TakeValue();
    SYN_CHECK_EQ(script.actors.size(), std::size_t(1));
    SYN_CHECK_EQ(script.cues.size(), std::size_t(4));

    CamFile cam{};
    cam.startFrame = 0u;
    cam.endFrame = 100u;
    CamTrack c1{};
    c1.name = "c_01_01";
    c1.fov = 0.9f;
    CamNode c1n{};
    c1n.quat = {0, 0, 0, 1};
    c1n.pos = {10.0f, 20.0f, 30.0f};
    c1.nodes.push_back(c1n);
    CamTrack c2 = c1;
    c2.name = "c_02_01";
    c2.nodes[0].pos = {99.0f, 20.0f, 30.0f};
    cam.cameras = {c1, c2};

    CamDummy d{};
    d.objectName = "dummy_hero";
    d.quat = {0, 0, 0, 1};
    d.posKeys = {BspPosKey{0.0f, {0.0f, 0.0f, 0.0f}}, BspPosKey{100.0f, {100.0f, 0.0f, 0.0f}}};
    cam.dummies.push_back(d);

    BindRtMovieActorsToCam(script, cam);
    SYN_CHECK_EQ(script.actors[0].dummyIndex, 0);

    const RtMovieFrameState s1 = StepRtMovieOrchestration(script, cam, 0.0f, 30.0f);
    SYN_REQUIRE(s1.activeActors.size() == std::size_t(1));
    SYN_CHECK(std::fabs(s1.activeActors[0].position.x - 30.0f) < 1e-3f);
    SYN_CHECK_EQ(s1.triggeredCueIndices.size(), std::size_t(2)); // effect1@10 & sound@25
    SYN_CHECK(std::fabs(s1.cameraPose.position.x - 10.0f) < 1e-3f);

    const RtMovieFrameState s2 = StepRtMovieOrchestration(script, cam, 30.0f, 60.0f);
    SYN_CHECK_EQ(s2.triggeredCueIndices.size(), std::size_t(2)); // effect2@40 & cameracut@50
    SYN_CHECK(std::fabs(s2.cameraPose.position.x - 99.0f) < 1e-3f); // switched to c_02_01
}

SYN_TEST(Wave8Assets, ParticleEntityIniMeshEffectAndEffectMaterialParsers)
{
    // 1. PARTICLE_INFO (sub_8F5EE0)
    const std::string pIni =
        "[PARTICLE_INFO]\nMAXPARTICLE=2\n"
        "[PARTICLE0]\nINDEX=101\nPARTICLE=flame.spt\nSCALEX=1.5\nSCALEY=2.0\nSCALEZ=1.5\nABSAXIS=0\n"
        "[PARTICLE1]\nINDEX=102\nPARTICLE=NULL\n";
    const auto pList = ParseParticleInfoIni(AsBytes(pIni));
    SYN_REQUIRE(pList);
    SYN_REQUIRE(pList.Value().size() == std::size_t(1));
    SYN_CHECK_EQ(pList.Value()[0].index, 101u);
    SYN_CHECK(!pList.Value()[0].absAxis);
    SYN_CHECK(std::fabs(pList.Value()[0].scale.y - 2.0f) < 1e-4f);

    // 2. ENTITY_INFO (sub_8F6240 / sub_755570)
    const std::string eIni =
        "[ENTITY_INFO]\nMAXENTITY=1\n"
        "[ENTITY0]\nINDEX=55\nENTITY=aura.r3e\nSCALEX=2.0\nROTY=90.0\nABSAXIS=1\n";
    const auto eList = ParseEntityInfoIni(AsBytes(eIni));
    SYN_REQUIRE(eList);
    SYN_REQUIRE(eList.Value().size() == std::size_t(1));
    SYN_CHECK_EQ(eList.Value()[0].index, 55u);
    SYN_CHECK(std::fabs(eList.Value()[0].rotationDeg.y - 90.0f) < 1e-4f);

    // 3. MeshEffect script (sub_913AC0) & binary EFFECTEXPORTDATA1 (sub_9137B0 / sub_915180)
    const std::string meScript =
        "EFFECT SwordGlow {\n"
        "  SETOBJECT(Blade01)\n"
        "  SETTEXTUREPATH(./Chef/Tex/)\n"
        "  SETTEXTURE1(glow.dds)\n"
        "  SETTEXTUREENVEFF(TRUE)\n"
        "  SETTEXTUREWAVEFF1(SCROLL, TRUE)\n"
        "  SETBLENDFACTOR(5, 2)\n"
        "  SETGLASSEFFECT(TRUE)\n"
        "}\n";
    const auto me = ParseMeshEffectScript(AsBytes(meScript));
    SYN_REQUIRE(me);
    SYN_REQUIRE(me.Value().size() == std::size_t(1));
    SYN_CHECK_EQ(me.Value()[0].objectName, std::string("Blade01"));
    SYN_CHECK(me.Value()[0].envEffect && me.Value()[0].glassEffect && me.Value()[0].wave1Enabled);
    SYN_CHECK_EQ(me.Value()[0].wave1Mode, MeshEffectWaveMode::Scroll);
    SYN_CHECK_EQ(me.Value()[0].blendSrc, 5u);

    std::vector<std::uint8_t> bin;
    const std::string magic = "EFFECTEXPORTDATA1";
    bin.insert(bin.end(), magic.begin(), magic.end());
    const std::uint32_t cnt = 1u;
    const auto appendPod = [&](const auto& v)
    {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
        bin.insert(bin.end(), p, p + sizeof(v));
    };
    appendPod(cnt);
    const std::size_t recStart = bin.size();
    bin.resize(recStart + 32u + 32u + 64u + 64u + 12u, 0u);
    std::memcpy(bin.data() + recStart, "BinGlow", 7u);
    std::memcpy(bin.data() + recStart + 32u, "Mesh01", 6u);
    std::memcpy(bin.data() + recStart + 64u, "t1.dds", 6u);
    bin[recStart + 192u] = 0x11u; // envEffect + wave1Enabled
    bin[recStart + 193u] = static_cast<std::uint8_t>(MeshEffectWaveMode::EnvWave);
    const std::uint32_t bSrc = 5u, bDst = 6u;
    std::memcpy(bin.data() + recStart + 196u, &bSrc, 4u);
    std::memcpy(bin.data() + recStart + 200u, &bDst, 4u);
    const auto meBin = ParseMeshEffectExportBinary(bin);
    SYN_REQUIRE(meBin);
    SYN_REQUIRE(meBin.Value().size() == std::size_t(1));
    SYN_CHECK_EQ(meBin.Value()[0].effectName, std::string("BinGlow"));
    SYN_CHECK_EQ(meBin.Value()[0].wave1Mode, MeshEffectWaveMode::EnvWave);

    // 4. CEffectEntityMaterial UV scroll/scale (sub_778E10 / sub_778F50)
    const std::string matTxt =
        "layer 0 { map_name fx.dds uv_scroll_u 0.5 uv_scroll_v -0.25 uv_scale_start 1.0 uv_scale_end 2.0 uv_scale_speed 1.0 }\n";
    const auto layers = ParseEffectEntityMaterialScript(AsBytes(matTxt));
    SYN_REQUIRE(layers);
    SYN_REQUIRE(layers.Value().size() == std::size_t(1));
    const EffectEntityUvSample uv = EvaluateEffectEntityMaterialUv(layers.Value()[0], 0.5f);
    SYN_CHECK(std::fabs(uv.offsetU - 0.25f) < 1e-4f);
    SYN_CHECK(std::fabs(uv.offsetV + 0.125f) < 1e-4f);
    SYN_CHECK(std::fabs(uv.scale - 2.0f) < 1e-4f);
}

SYN_TEST(Wave8Assets, TriangleTbnCrossSkeletonBlendParentsAndCrossFade)
{
    // 1. Per-triangle & per-vertex TBN basis (sub_923AD0)
    const TriangleTbnBasis tbn =
        ComputeTriangleTbnBasis({0, 0, 0}, {0, 0}, {1, 0, 0}, {1, 0}, {0, 1, 0}, {0, 1});
    SYN_REQUIRE(tbn.valid);
    SYN_CHECK(std::fabs(tbn.tangent.x - 1.0f) < 1e-4f);
    SYN_CHECK(std::fabs(tbn.bitangent.y - 1.0f) < 1e-4f);
    SYN_CHECK(std::fabs(tbn.normal.z - 1.0f) < 1e-4f);

    MeshObject mesh{};
    mesh.vertices.resize(3u);
    mesh.vertices[0].position = {0, 0, 0};
    mesh.vertices[0].u = 0;
    mesh.vertices[0].v = 0;
    mesh.vertices[1].position = {1, 0, 0};
    mesh.vertices[1].u = 1;
    mesh.vertices[1].v = 0;
    mesh.vertices[2].position = {0, 1, 0};
    mesh.vertices[2].u = 0;
    mesh.vertices[2].v = 1;
    mesh.indices = {0u, 1u, 2u};
    const auto vTbn = ComputeMeshVertexTbnBases(mesh);
    SYN_REQUIRE(vTbn.size() == std::size_t(3));
    SYN_CHECK(vTbn[0].valid && std::fabs(vTbn[0].tangent.x - 1.0f) < 1e-4f);

    // 2. Cross-skeleton FindBlendParent (sub_924030 / sub_924EF0)
    Skeleton src{};
    src.bones.resize(3u);
    src.bones[0].record.name = "Bip01";
    src.bones[0].parent = -1;
    src.bones[1].record.name = "Bip01_Spine";
    src.bones[1].parent = 0;
    src.bones[2].record.name = "Wing_Custom";
    src.bones[2].parent = 1;

    Skeleton dst{};
    dst.bones.resize(2u);
    dst.bones[0].record.name = "bip01";
    dst.bones[0].parent = -1;
    dst.bones[1].record.name = "bip01_spine";
    dst.bones[1].parent = 0;

    const CrossSkeletonMapping map = ResolveCrossSkeletonBlendParents(src, dst);
    SYN_CHECK_EQ(map.exactMatches, std::size_t(2));
    SYN_CHECK_EQ(map.ancestorFallbacks, std::size_t(1));
    SYN_CHECK_EQ(map.targetBoneForSource[2], 1); // Wing_Custom -> Bip01_Spine

    // 3. 0.2s animation cross-fade (sub_91A3B0)
    AnimationCrossFadeState fade{};
    fade.BeginCrossFade(320.0f);
    SYN_CHECK(fade.active);
    SYN_CHECK(std::fabs(fade.BlendAlpha()) < 1e-4f);
    fade.Step(0.1f);
    SYN_CHECK(fade.active);
    SYN_CHECK(std::fabs(fade.BlendAlpha() - 0.5f) < 1e-4f);
    fade.Step(0.15f);
    SYN_CHECK(!fade.active);
    SYN_CHECK(std::fabs(fade.BlendAlpha() - 1.0f) < 1e-4f);
}
