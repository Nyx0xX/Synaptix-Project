#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::world
{
// Native R3Engine geometry constants (IDA RF_Online_415.bin.c):
inline constexpr float kPathSectorRayLiftY = 9.0f;           // sub_8FEEE0 (+9.0f Y lift / restore)
inline constexpr float kMaxPathSectorRayDist = 100000.0f;    // sub_8FEEE0 max raycast distance
inline constexpr float kBspFaceRaycastMaxDistSq = 1.0e8f;    // sub_8A1E00 / sub_8A2160 initial bestDistSq
inline constexpr float kScreenPickFarDist = 13660.0f;        // sub_8A2DC0 screen unproject far distance
inline constexpr float kMaxLineOfSightDist = 1000000.0f;     // sub_8A2DC0 / sub_8A32E0 distance cap

// BSP face flags (sub_8A1E00, sub_8A2160, sub_8A2570, sub_8A2DC0, sub_8A32E0):
inline constexpr std::uint8_t kBspFaceFlagCapsule = 0x20u;   // sub_8A2570 capsule collision mask
inline constexpr std::uint8_t kBspFaceFlagIgnore = 0x40u;    // sub_8A1E00 / sub_8A2160 / sub_8A2DC0 / sub_8A32E0 ignore

// Frustum clip flags (sub_8A3CD0, sub_8A3EA0):
inline constexpr std::uint32_t kFrustumClipPlane0 = 0x2000u;
inline constexpr std::uint32_t kFrustumClipPlane1 = 0x1000u;
inline constexpr std::uint32_t kFrustumClipPlane2 = 0x8000u;
inline constexpr std::uint32_t kFrustumClipPlane3 = 0x4000u;
inline constexpr std::uint32_t kFrustumClipPlane4 = 0x0800u;
inline constexpr std::uint32_t kFrustumClipPlane5 = 0x0400u;
inline constexpr std::uint32_t kFrustumClipMaskAll =
    kFrustumClipPlane0 | kFrustumClipPlane1 | kFrustumClipPlane2 | kFrustumClipPlane3 | kFrustumClipPlane4 |
    kFrustumClipPlane5;

// Arbitrary-degree 3D Bezier curve mirroring R3Engine CBezierCurve3
// (sub_8AA720 ctor, sub_8A9820 Evaluate, sub_8A9910 EvaluateTangent, sub_8A9CA0 integral,
//  sub_8AA3C0 BernsteinBasis, sub_8AA6A0 EvaluateBezierDirect).
class BezierCurve3
{
public:
    BezierCurve3() = default;

    // Builds the curve from control points P[0..n] (degree = controlPoints.size() - 1).
    // Returns false if controlPoints is empty.
    [[nodiscard]] bool Build(std::span<const core::Vec3> controlPoints);

    // Evaluates curve position B(t) using Horner-Bernstein form (sub_8A9820).
    [[nodiscard]] core::Vec3 Evaluate(float t) const noexcept;

    // Evaluates first derivative B'(t) using forward differences (sub_8A9910).
    [[nodiscard]] core::Vec3 EvaluateTangent(float t) const noexcept;

    // Computes arc length along [t0, t1] via composite Gauss-Legendre quadrature over |B'(t)|.
    [[nodiscard]] float ArcLength(float t0, float t1) const noexcept;

    // Returns cached total arc length along [0, 1].
    [[nodiscard]] float TotalLength() const noexcept { return totalLength_; }

    // Evaluates curve position at arc-length distance `dist` from t=0 (clamped to [0, TotalLength()]).
    [[nodiscard]] core::Vec3 EvaluateAtDistance(float dist) const noexcept;

    [[nodiscard]] bool Empty() const noexcept { return controlPoints_.empty(); }
    [[nodiscard]] std::size_t Degree() const noexcept
    {
        return controlPoints_.empty() ? 0u : (controlPoints_.size() - 1u);
    }
    [[nodiscard]] std::size_t ControlPointCount() const noexcept { return controlPoints_.size(); }
    [[nodiscard]] std::span<const core::Vec3> ControlPoints() const noexcept { return controlPoints_; }

    // Standalone Bernstein basis B_{i,n}(t) (sub_8AA3C0) and direct evaluator (sub_8AA6A0).
    [[nodiscard]] static float BernsteinBasis(std::uint32_t degree, std::uint32_t index, float t) noexcept;
    [[nodiscard]] static core::Vec3 EvaluateDirect(std::span<const core::Vec3> controlPoints, float t) noexcept;

private:
    std::vector<core::Vec3> controlPoints_;
    std::vector<core::Vec3> firstDiffs_;
    std::vector<std::vector<float>> binomial_;
    float totalLength_ = 0.0f;
};

// Vertical wall quad used by CPathFinder segment-to-sector raycast (sub_8FEEE0).
struct PathSectorQuad
{
    std::uint16_t v0 = 0;
    std::uint16_t v1 = 0;
    float height = 0.0f;
    core::Vec3 normal{};
    float planeD = 0.0f; // Plane: dot(normal, p) - planeD = 0
};

struct PathSectorRaycastResult
{
    bool hit = false;
    std::int32_t sectorIndex = -1;
    core::Vec3 hitPoint{};
    float distance = kMaxPathSectorRayDist;
};

// Mirrors CPathFinder segment-to-sector raycast (sub_8FEEE0):
// lifts segment endpoints +9.0f Y, tests front-to-back intersection against each vertical wall quad
// with 4-edge containment (sub_89F680 + sub_89F4A0), picks closest hit <= 100000.0f, restores Y offsets.
[[nodiscard]] PathSectorRaycastResult RaycastPathSectors(std::span<const core::Vec3> vertices,
                                                         std::span<const PathSectorQuad> sectors,
                                                         core::Vec3& from, core::Vec3& to) noexcept;

// Plane equation matching R3Engine BSP/frustum convention: dot(normal, p) - d >= 0 is inside.
struct BspFrustumPlane
{
    core::Vec3 normal{};
    float d = 0.0f;
};

// Clip vertex matching 16-byte struct in sub_8A3EA0 (xyz + clipFlags).
struct BspClipVertex
{
    core::Vec3 pos{};
    std::uint32_t clipFlags = 0;
};

// Convex BSP/octree polygon face (sub_8A1E00, sub_8A2160, sub_8A2570, sub_8A2DC0, sub_8A32E0).
struct BspOctreeFace
{
    std::uint8_t flags = 0; // bit 0x40 = ignore, bit 0x20 = capsule-collidable
    core::Vec3 normal{};
    float d = 0.0f; // Plane: dot(normal, p) - d = 0
    std::vector<std::uint32_t> vertexIndices;
};

struct BspOctreeMesh
{
    std::vector<core::Vec3> vertices;
    std::vector<BspOctreeFace> faces;
};

struct BspFaceRaycastResult
{
    bool hit = false;
    std::int32_t faceIndex = -1;
    core::Vec3 hitPoint{};
    core::Vec3 planeNormal{};
    float planeD = 0.0f;
    float distance = 0.0f;
};

struct BspSweepResult
{
    bool hit = false;
    std::int32_t faceIndex = -1;
    core::Vec3 stopPoint{};
    core::Vec3 hitPoint{};
};

struct BspScreenPickResult
{
    bool hit = false;
    std::int32_t faceIndex = -1;
    core::Vec3 point{};
    core::Vec3 rayOrigin{};
    float distance = 0.0f;
};

struct BspLosResult
{
    bool blocked = false;
    std::int32_t faceIndex = -1;
    core::Vec3 hitPoint{};
    float distance = kMaxLineOfSightDist;
};

// Computes 6-plane frustum clip flags (sub_8A3CD0): bits 0x2000, 0x1000, 0x8000, 0x4000, 0x0800, 0x0400.
[[nodiscard]] std::uint32_t ComputeFrustumClipFlags(const std::array<BspFrustumPlane, 6>& planes6,
                                                    const core::Vec3& p) noexcept;

// Clips polygon against active frustum planes in IDA order 0x8000..0x0400 (sub_8A3EA0 + sub_8A3DD0).
[[nodiscard]] std::vector<BspClipVertex> ClipPolygonAgainstFrustum(std::span<const BspClipVertex> verts,
                                                                   const std::array<BspFrustumPlane, 6>& planes6,
                                                                   std::uint32_t clipMask = kFrustumClipMaskAll);

// Closest front-to-back face raycast ignoring flag 0x40 (sub_8A1E00).
[[nodiscard]] BspFaceRaycastResult RaycastClosestBspFace(const BspOctreeMesh& mesh, const core::Vec3& from,
                                                         const core::Vec3& to) noexcept;

// Sphere sweep stop-point backed off along normalized ray by radius / dot(rayBackDir, normal) (sub_8A2160).
[[nodiscard]] BspSweepResult SweepSphereStopPoint(const BspOctreeMesh& mesh, const core::Vec3& from,
                                                  const core::Vec3& to, float radius) noexcept;

// Capsule sweep testing only faces with (flags & 0x20) != 0 and backing off by radius / dot(rayBackDir, normal)
// (sub_8A2570).
[[nodiscard]] BspSweepResult SweepCapsuleMask20Face(const BspOctreeMesh& mesh, const core::Vec3& from,
                                                    const core::Vec3& to, float radius) noexcept;

// Screen-to-world BSP pick unprojecting out to 13660.0f using inverse view matrix (sub_8A2DC0).
[[nodiscard]] BspScreenPickResult PickScreenRayOnBsp(const BspOctreeMesh& mesh, float screenX, float screenY,
                                                     float viewW, float viewH, float fovScaleX, float fovScaleY,
                                                     const core::Mat4& invView) noexcept;

// Line-of-sight closest hit distance capped at 1000000.0f, ignoring flag 0x40 (sub_8A32E0).
[[nodiscard]] BspLosResult CheckLineOfSightDist(const BspOctreeMesh& mesh, const core::Vec3& from,
                                                const core::Vec3& to) noexcept;
} // namespace synaptix::world
