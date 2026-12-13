#include "TestHarness.h"
#include "world/WorldWave9Geometry.h"

#include <array>
#include <cmath>
#include <vector>

namespace synaptix::world::tests
{
namespace
{
[[nodiscard]] bool Near(float a, float b, float eps = 1.0e-3f) noexcept
{
    return std::abs(a - b) <= eps;
}

[[nodiscard]] bool VecNear(const core::Vec3& a, const core::Vec3& b, float eps = 1.0e-3f) noexcept
{
    return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

// Builds a vertical quad face at x = planeX spanning Y in [-halfSpan, +halfSpan], Z in [-halfSpan, +halfSpan]
// with normal = (+1, 0, 0) (facing +X, D3D clockwise winding when viewed from +X).
[[nodiscard]] BspOctreeMesh MakeWallMesh(float planeX, float halfSpan, std::uint8_t flags = 0u)
{
    BspOctreeMesh mesh;
    mesh.vertices = {
        {planeX, -halfSpan, -halfSpan},
        {planeX, +halfSpan, -halfSpan},
        {planeX, +halfSpan, +halfSpan},
        {planeX, -halfSpan, +halfSpan},
    };
    BspOctreeFace face{};
    face.flags = flags;
    face.normal = {1.0f, 0.0f, 0.0f};
    face.d = planeX;
    face.vertexIndices = {0u, 1u, 2u, 3u};
    mesh.faces.push_back(face);
    return mesh;
}
} // namespace

SYN_TEST(Wave9Geometry, BezierCurve3CubicAndArbitraryDegreeEvaluationAndArcLength)
{
    // Linear segment (degree 1): exact length 10.0f
    BezierCurve3 line;
    const std::array<core::Vec3, 2> linePts{{{0.0f, 0.0f, 0.0f}, {6.0f, 8.0f, 0.0f}}};
    SYN_REQUIRE(line.Build(linePts));
    SYN_CHECK_EQ(line.Degree(), std::size_t{1});
    SYN_CHECK(Near(line.TotalLength(), 10.0f, 1.0e-4f));
    SYN_CHECK(VecNear(line.Evaluate(0.5f), {3.0f, 4.0f, 0.0f}, 1.0e-4f));
    SYN_CHECK(VecNear(line.EvaluateTangent(0.25f), {6.0f, 8.0f, 0.0f}, 1.0e-4f));
    SYN_CHECK(VecNear(line.EvaluateAtDistance(5.0f), {3.0f, 4.0f, 0.0f}, 1.0e-3f));

    // Cubic curve (degree 3): Horner evaluator matches direct Bernstein evaluator (sub_8A9820 vs sub_8AA6A0)
    BezierCurve3 cubic;
    const std::array<core::Vec3, 4> cubicPts{{
        {0.0f, 0.0f, 0.0f},
        {0.0f, 10.0f, 0.0f},
        {10.0f, 10.0f, 0.0f},
        {10.0f, 0.0f, 0.0f},
    }};
    SYN_REQUIRE(cubic.Build(cubicPts));
    SYN_CHECK_EQ(cubic.Degree(), std::size_t{3});
    SYN_CHECK(VecNear(cubic.Evaluate(0.0f), cubicPts[0], 1.0e-4f));
    SYN_CHECK(VecNear(cubic.Evaluate(1.0f), cubicPts[3], 1.0e-4f));
    for (float t : {0.1f, 0.25f, 0.5f, 0.75f, 0.9f})
    {
        SYN_CHECK(VecNear(cubic.Evaluate(t), BezierCurve3::EvaluateDirect(cubicPts, t), 1.0e-4f));
    }
    // Symmetric arch at t=0.5 has midpoint (5, 7.5, 0) and purely +X tangent (15, 0, 0)
    SYN_CHECK(VecNear(cubic.Evaluate(0.5f), {5.0f, 7.5f, 0.0f}, 1.0e-4f));
    SYN_CHECK(VecNear(cubic.EvaluateTangent(0.5f), {15.0f, 0.0f, 0.0f}, 1.0e-4f));

    // ArcLength additivity & EvaluateAtDistance midpoint symmetry
    const float halfLen = cubic.ArcLength(0.0f, 0.5f);
    const float secondHalf = cubic.ArcLength(0.5f, 1.0f);
    SYN_CHECK(Near(halfLen, secondHalf, 1.0e-3f));
    SYN_CHECK(Near(halfLen + secondHalf, cubic.TotalLength(), 1.0e-3f));
    SYN_CHECK(VecNear(cubic.EvaluateAtDistance(halfLen), {5.0f, 7.5f, 0.0f}, 1.0e-2f));
}

SYN_TEST(Wave9Geometry, PathSectorRaycastLiftsYAndPicksClosestQuad)
{
    // Two parallel vertical sector walls at x = 20 and x = 40, facing +X (normal = {1, 0, 0})
    const std::vector<core::Vec3> verts{
        {20.0f, 0.0f, -15.0f},
        {20.0f, 0.0f, +15.0f},
        {40.0f, 0.0f, -15.0f},
        {40.0f, 0.0f, +15.0f},
    };
    const std::vector<PathSectorQuad> sectors{
        PathSectorQuad{2u, 3u, 30.0f, {1.0f, 0.0f, 0.0f}, 40.0f},
        PathSectorQuad{0u, 1u, 30.0f, {1.0f, 0.0f, 0.0f}, 20.0f},
    };

    // Ray from +X (60, 0, 0) toward -X (0, 0, 0); +9.0f Y lift keeps hit at Y=9 inside [0, 30]
    core::Vec3 from{60.0f, 0.0f, 0.0f};
    core::Vec3 to{0.0f, 0.0f, 0.0f};
    const PathSectorRaycastResult hit = RaycastPathSectors(verts, sectors, from, to);
    SYN_REQUIRE(hit.hit);
    // Closest wall from x=60 is sector 0 at x=40 (distance 20)
    SYN_CHECK_EQ(hit.sectorIndex, 0);
    SYN_CHECK(VecNear(hit.hitPoint, {40.0f, 9.0f, 0.0f}, 1.0e-3f));
    SYN_CHECK(Near(hit.distance, 20.0f, 1.0e-3f));
    // Verify Y offsets were restored to caller's endpoints (sub_8FEEE0)
    SYN_CHECK(Near(from.y, 0.0f, 1.0e-5f));
    SYN_CHECK(Near(to.y, 0.0f, 1.0e-5f));

    // Ray missing wall height (from.y = 50 -> lifted to 59 > 30)
    core::Vec3 highFrom{60.0f, 50.0f, 0.0f};
    core::Vec3 highTo{0.0f, 50.0f, 0.0f};
    const PathSectorRaycastResult miss = RaycastPathSectors(verts, sectors, highFrom, highTo);
    SYN_CHECK(!miss.hit);
    SYN_CHECK_EQ(miss.sectorIndex, -1);
    SYN_CHECK(Near(highFrom.y, 50.0f, 1.0e-5f));
}

SYN_TEST(Wave9Geometry, FrustumPolygonClippingRespectsBitOrderAndPlanes)
{
    // Axis-aligned unit cube frustum [-1, +1]^3 using dot(n, p) - d >= 0
    const std::array<BspFrustumPlane, 6> planes{{
        {{+1.0f, 0.0f, 0.0f}, -1.0f}, // plane 0 (0x2000): x >= -1
        {{-1.0f, 0.0f, 0.0f}, -1.0f}, // plane 1 (0x1000): x <= +1
        {{0.0f, +1.0f, 0.0f}, -1.0f}, // plane 2 (0x8000): y >= -1
        {{0.0f, -1.0f, 0.0f}, -1.0f}, // plane 3 (0x4000): y <= +1
        {{0.0f, 0.0f, +1.0f}, -1.0f}, // plane 4 (0x0800): z >= -1
        {{0.0f, 0.0f, -1.0f}, -1.0f}, // plane 5 (0x0400): z <= +1
    }};

    // Quad spanning X in [-2, +2], Y in [-2, +2] at Z = 0
    const std::vector<BspClipVertex> quad{
        {{-2.0f, -2.0f, 0.0f}, 0u},
        {{+2.0f, -2.0f, 0.0f}, 0u},
        {{+2.0f, +2.0f, 0.0f}, 0u},
        {{-2.0f, +2.0f, 0.0f}, 0u},
    };
    const std::vector<BspClipVertex> clipped = ClipPolygonAgainstFrustum(quad, planes, kFrustumClipMaskAll);
    SYN_REQUIRE(clipped.size() == std::size_t{4});
    for (const BspClipVertex& v : clipped)
    {
        SYN_CHECK(v.pos.x >= -1.001f && v.pos.x <= 1.001f);
        SYN_CHECK(v.pos.y >= -1.001f && v.pos.y <= 1.001f);
        SYN_CHECK_EQ(v.clipFlags, 0u);
    }

    // Polygon completely outside x > +1 clips to empty
    const std::vector<BspClipVertex> outside{
        {{2.0f, 0.0f, 0.0f}, 0u},
        {{3.0f, 0.0f, 0.0f}, 0u},
        {{3.0f, 1.0f, 0.0f}, 0u},
    };
    SYN_CHECK(ClipPolygonAgainstFrustum(outside, planes, kFrustumClipMaskAll).empty());
}

SYN_TEST(Wave9Geometry, BspRaycastSphereSweepCapsuleSweepScreenPickAndLos)
{
    // 1. RaycastClosestBspFace (sub_8A1E00): ignores 0x40 faces and picks closest solid face
    BspOctreeMesh mesh = MakeWallMesh(10.0f, 20.0f, 0u);
    // Add a closer face at x=15 with flag 0x40 (must be ignored)
    const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({15.0f, -20.0f, -20.0f});
    mesh.vertices.push_back({15.0f, +20.0f, -20.0f});
    mesh.vertices.push_back({15.0f, +20.0f, +20.0f});
    mesh.vertices.push_back({15.0f, -20.0f, +20.0f});
    mesh.faces.push_back(BspOctreeFace{kBspFaceFlagIgnore, {1.0f, 0.0f, 0.0f}, 15.0f,
                                       {base, base + 1u, base + 2u, base + 3u}});

    const BspFaceRaycastResult ray = RaycastClosestBspFace(mesh, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    SYN_REQUIRE(ray.hit);
    SYN_CHECK_EQ(ray.faceIndex, 0);
    SYN_CHECK(VecNear(ray.hitPoint, {10.0f, 0.0f, 0.0f}, 1.0e-3f));
    SYN_CHECK(Near(ray.distance, 20.0f, 1.0e-3f));

    // 2. SweepSphereStopPoint (sub_8A2160): perpendicular ray backs off by exact radius = 3.0f -> x = 13.0f
    const BspSweepResult sphere = SweepSphereStopPoint(mesh, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 3.0f);
    SYN_REQUIRE(sphere.hit);
    SYN_CHECK(VecNear(sphere.hitPoint, {10.0f, 0.0f, 0.0f}, 1.0e-3f));
    SYN_CHECK(VecNear(sphere.stopPoint, {13.0f, 0.0f, 0.0f}, 1.0e-3f));

    // 3. SweepCapsuleMask20Face (sub_8A2570): ignores faces without 0x20, hits 0x20 face and backs off by radius
    SYN_CHECK(!SweepCapsuleMask20Face(mesh, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 2.5f).hit);
    BspOctreeMesh capsuleMesh = MakeWallMesh(10.0f, 20.0f, kBspFaceFlagCapsule);
    const BspSweepResult cap = SweepCapsuleMask20Face(capsuleMesh, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 2.5f);
    SYN_REQUIRE(cap.hit);
    SYN_CHECK_EQ(cap.faceIndex, 0);
    SYN_CHECK(VecNear(cap.stopPoint, {12.5f, 0.0f, 0.0f}, 1.0e-3f));

    // 4. PickScreenRayOnBsp (sub_8A2DC0): camera at (30, 5, 0) looking along -X (row2 = {-1, 0, 0})
    const core::Mat4 invView{{
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        -1.0f, 0.0f, 0.0f, 0.0f,
        30.0f, 5.0f, 0.0f, 1.0f,
    }};
    const BspScreenPickResult pick =
        PickScreenRayOnBsp(mesh, 400.0f, 300.0f, 800.0f, 600.0f, 1.0f, 1.0f, invView);
    SYN_REQUIRE(pick.hit);
    SYN_CHECK_EQ(pick.faceIndex, 0);
    SYN_CHECK(VecNear(pick.point, {10.0f, 5.0f, 0.0f}, 1.0e-2f));
    SYN_CHECK(Near(pick.distance, 20.0f, 1.0e-2f));

    // 5. CheckLineOfSightDist (sub_8A32E0): blocked at 20.0f vs clear returning 1000000.0f
    const BspLosResult losBlocked = CheckLineOfSightDist(mesh, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    SYN_REQUIRE(losBlocked.blocked);
    SYN_CHECK(Near(losBlocked.distance, 20.0f, 1.0e-3f));

    const BspLosResult losClear = CheckLineOfSightDist(mesh, {30.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f});
    SYN_CHECK(!losClear.blocked);
    SYN_CHECK(Near(losClear.distance, kMaxLineOfSightDist, 1.0e-1f));
}
} // namespace synaptix::world::tests
