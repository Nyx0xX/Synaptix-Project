#include "world/WorldWave9Geometry.h"

#include <algorithm>
#include <cmath>

namespace synaptix::world
{
namespace
{
[[nodiscard]] inline core::Vec3 Add(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

[[nodiscard]] inline core::Vec3 Sub(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] inline core::Vec3 Scale(const core::Vec3& v, float s) noexcept
{
    return {v.x * s, v.y * s, v.z * s};
}

[[nodiscard]] inline float Dot(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Mirrors sub_89F470(result, out, normal): out = cross(normal, edge).
[[nodiscard]] inline core::Vec3 Cross(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] inline float LengthSq(const core::Vec3& v) noexcept
{
    return Dot(v, v);
}

[[nodiscard]] inline float Length(const core::Vec3& v) noexcept
{
    return std::sqrt(LengthSq(v));
}

// Mirrors sub_89F4A0(vA, vB, point, normal):
// edge = vA - vB; c = cross(normal, edge); return dot(point - vB, c) <= 0.0f.
[[nodiscard]] inline bool PointOnInsideOfEdge(const core::Vec3& vA, const core::Vec3& vB, const core::Vec3& point,
                                              const core::Vec3& normal) noexcept
{
    const core::Vec3 edge = Sub(vA, vB);
    const core::Vec3 c = Cross(normal, edge);
    return Dot(Sub(point, vB), c) <= 0.0f;
}

// Mirrors sub_89F680(from, to, outHit, normal, planeD):
// front-to-back segment-plane intersection (from on >=0 side, to on <0 side; or from <0 and to == 0).
[[nodiscard]] inline bool IntersectSegmentPlaneFrontToBack(const core::Vec3& from, const core::Vec3& to,
                                                           const core::Vec3& normal, float planeD,
                                                           core::Vec3& outHit) noexcept
{
    const float d0 = Dot(from, normal) - planeD;
    const float d1 = Dot(to, normal) - planeD;
    if (d0 < 0.0f && d1 > 0.0f)
    {
        return false;
    }
    if (d0 >= 0.0f)
    {
        if (d1 >= 0.0f)
        {
            return false;
        }
    }
    else if (d1 < 0.0f)
    {
        return false;
    }

    const float denom = d0 - d1;
    if (std::abs(denom) <= 1.0e-8f)
    {
        return false;
    }
    const float t = d0 / denom;
    outHit = Add(from, Scale(Sub(to, from), t));
    return true;
}

// Mirrors sub_89F5A0(from, to, outHit, normal, planeD):
// returns -1 when segment crosses plane with t > 0.0f, 1 when t <= 0.0f, 0 when no crossing.
[[nodiscard]] inline int IntersectSegmentPlaneTwoSided(const core::Vec3& from, const core::Vec3& to,
                                                       const core::Vec3& normal, float planeD,
                                                       core::Vec3& outHit) noexcept
{
    const float d0 = Dot(from, normal) - planeD;
    const float d1 = Dot(to, normal) - planeD;
    if ((d0 > 0.0f && d1 > 0.0f) || (d0 < 0.0f && d1 < 0.0f))
    {
        return 0;
    }
    const float denom = d0 - d1;
    if (std::abs(denom) <= 1.0e-8f)
    {
        return 0;
    }
    const float t = d0 / denom;
    outHit = Add(from, Scale(Sub(to, from), t));
    return (t > 0.0f) ? -1 : 1;
}

// Mirrors convex face edge containment loop in sub_8A1E00 / sub_8A2160 / sub_8A2570 / sub_8A2DC0 / sub_8A32E0.
[[nodiscard]] inline bool PointInBspFace(const BspOctreeMesh& mesh, const BspOctreeFace& face,
                                         const core::Vec3& point) noexcept
{
    const std::size_t n = face.vertexIndices.size();
    if (n < 3u)
    {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::uint32_t idxA = face.vertexIndices[i];
        const std::uint32_t idxB = face.vertexIndices[(i + 1u) % n];
        if (idxA >= mesh.vertices.size() || idxB >= mesh.vertices.size())
        {
            return false;
        }
        if (!PointOnInsideOfEdge(mesh.vertices[idxA], mesh.vertices[idxB], point, face.normal))
        {
            return false;
        }
    }
    return true;
}

// Mirrors sub_8A3DD0(plane, outPos, vStart, vEnd, planes6):
// intersects edge [vStart, vEnd] with `plane` and computes new 6-plane clip flags via sub_8A3CD0.
[[nodiscard]] inline BspClipVertex ClipEdgeAgainstPlane(const BspFrustumPlane& plane, const core::Vec3& vStart,
                                                        const core::Vec3& vEnd,
                                                        const std::array<BspFrustumPlane, 6>& planes6) noexcept
{
    BspClipVertex out{};
    const float d0 = Dot(vStart, plane.normal) - plane.d;
    const float d1 = Dot(vEnd, plane.normal) - plane.d;
    const float denom = d0 - d1;
    const float t = (std::abs(denom) > 1.0e-8f) ? (d0 / denom) : 0.0f;
    out.pos = Add(vStart, Scale(Sub(vEnd, vStart), t));
    out.clipFlags = ComputeFrustumClipFlags(planes6, out.pos);
    return out;
}

// Mirrors backoff math at tail of sub_8A2160 and sub_8A2570:
// dir = normalize(from - to); stop = hit + dir * (radius / dot(normal, dir)).
[[nodiscard]] inline core::Vec3 ComputeSweepBackoffStop(const core::Vec3& from, const core::Vec3& to,
                                                        const core::Vec3& hitPoint, const core::Vec3& faceNormal,
                                                        float radius) noexcept
{
    const core::Vec3 backVec = Sub(from, to);
    const float len = Length(backVec);
    if (len <= 1.0e-8f)
    {
        return hitPoint;
    }
    const core::Vec3 backDir = Scale(backVec, 1.0f / len);
    const float denom = Dot(faceNormal, backDir);
    if (std::abs(denom) <= 1.0e-6f)
    {
        return hitPoint;
    }
    const float backoff = radius / denom;
    return Add(hitPoint, Scale(backDir, backoff));
}

[[nodiscard]] double FactorialDouble(std::uint32_t n) noexcept
{
    double result = 1.0;
    for (std::uint32_t i = 2u; i <= n; ++i)
    {
        result *= static_cast<double>(i);
    }
    return result;
}
} // namespace

// ============================================================================
// BezierCurve3 (CBezierCurve3: sub_8AA720, sub_8A9820, sub_8A9910, sub_8A9CA0,
//               sub_8AA3C0, sub_8AA6A0)
// ============================================================================

bool BezierCurve3::Build(std::span<const core::Vec3> controlPoints)
{
    controlPoints_.clear();
    firstDiffs_.clear();
    binomial_.clear();
    totalLength_ = 0.0f;

    if (controlPoints.empty())
    {
        return false;
    }

    controlPoints_.assign(controlPoints.begin(), controlPoints.end());
    const std::size_t count = controlPoints_.size();
    const std::size_t degree = count - 1u;

    // 1st forward differences D1[i] = P[i+1] - P[i] (sub_8AA720).
    if (degree > 0u)
    {
        firstDiffs_.resize(degree);
        for (std::size_t i = 0; i < degree; ++i)
        {
            firstDiffs_[i] = Sub(controlPoints_[i + 1u], controlPoints_[i]);
        }
    }

    // Pascal's triangle binomial table C(n, k) for n = 0..degree (sub_8AA720).
    binomial_.assign(count, std::vector<float>(count, 0.0f));
    binomial_[0][0] = 1.0f;
    for (std::size_t n = 1u; n < count; ++n)
    {
        binomial_[n][0] = 1.0f;
        binomial_[n][n] = 1.0f;
        for (std::size_t k = 1u; k < n; ++k)
        {
            binomial_[n][k] = binomial_[n - 1u][k - 1u] + binomial_[n - 1u][k];
        }
    }

    totalLength_ = ArcLength(0.0f, 1.0f);
    return true;
}

core::Vec3 BezierCurve3::Evaluate(float t) const noexcept
{
    // Mirrors CBezierCurve3::GetPosition (sub_8A9820).
    if (controlPoints_.empty())
    {
        return {};
    }
    const std::size_t degree = controlPoints_.size() - 1u;
    if (degree == 0u)
    {
        return controlPoints_[0];
    }

    const float oneMinusT = 1.0f - t;
    float tPow = t;
    core::Vec3 result = Scale(controlPoints_[0], oneMinusT);
    for (std::size_t i = 1u; i < degree; ++i)
    {
        const float coeff = binomial_[degree][i] * tPow;
        result = Scale(Add(result, Scale(controlPoints_[i], coeff)), oneMinusT);
        tPow *= t;
    }
    result = Add(result, Scale(controlPoints_[degree], tPow));
    return result;
}

core::Vec3 BezierCurve3::EvaluateTangent(float t) const noexcept
{
    // Mirrors CBezierCurve3::GetFirstDerivative (sub_8A9910).
    if (controlPoints_.size() < 2u)
    {
        return {};
    }
    const std::size_t degree = controlPoints_.size() - 1u;
    if (degree == 1u)
    {
        return firstDiffs_[0];
    }

    const std::size_t derivDegree = degree - 1u;
    const float oneMinusT = 1.0f - t;
    float tPow = t;
    core::Vec3 result = Scale(firstDiffs_[0], oneMinusT);
    for (std::size_t i = 1u; i < derivDegree; ++i)
    {
        const float coeff = binomial_[derivDegree][i] * tPow;
        result = Scale(Add(result, Scale(firstDiffs_[i], coeff)), oneMinusT);
        tPow *= t;
    }
    result = Add(result, Scale(firstDiffs_[derivDegree], tPow));
    return Scale(result, static_cast<float>(degree));
}

float BezierCurve3::ArcLength(float t0, float t1) const noexcept
{
    // Arc length integral of |B'(t)| dt (paired with CBezierCurve3 integral helpers sub_8A9CA0).
    if (controlPoints_.size() < 2u || t0 == t1)
    {
        return 0.0f;
    }

    const float sign = (t1 < t0) ? -1.0f : 1.0f;
    const float lo = std::min(t0, t1);
    const float hi = std::max(t0, t1);

    // Composite 5-point Gauss-Legendre quadrature over 16 subintervals.
    static constexpr double kNodes[5] = {
        -0.9061798459386640, -0.5384693101056831, 0.0, 0.5384693101056831, 0.9061798459386640};
    static constexpr double kWeights[5] = {
        0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891};
    static constexpr int kSubIntervals = 16;

    const double step = static_cast<double>(hi - lo) / static_cast<double>(kSubIntervals);
    double total = 0.0;
    for (int s = 0; s < kSubIntervals; ++s)
    {
        const double a = static_cast<double>(lo) + step * static_cast<double>(s);
        const double mid = a + 0.5 * step;
        const double half = 0.5 * step;
        double subSum = 0.0;
        for (int k = 0; k < 5; ++k)
        {
            const float sampleT = static_cast<float>(mid + half * kNodes[k]);
            subSum += kWeights[k] * static_cast<double>(Length(EvaluateTangent(sampleT)));
        }
        total += half * subSum;
    }
    return sign * static_cast<float>(total);
}

core::Vec3 BezierCurve3::EvaluateAtDistance(float dist) const noexcept
{
    if (controlPoints_.empty())
    {
        return {};
    }
    if (controlPoints_.size() == 1u || totalLength_ <= 1.0e-7f || dist <= 0.0f)
    {
        return controlPoints_.front();
    }
    if (dist >= totalLength_)
    {
        return controlPoints_.back();
    }

    // Solve ArcLength(0, t) = dist via safeguarded Newton-Raphson + bisection.
    float lo = 0.0f;
    float hi = 1.0f;
    float t = std::clamp(dist / totalLength_, 0.0f, 1.0f);
    for (int iter = 0; iter < 24; ++iter)
    {
        const float current = ArcLength(0.0f, t);
        const float err = current - dist;
        if (std::abs(err) <= 1.0e-5f * totalLength_)
        {
            break;
        }
        if (err < 0.0f)
        {
            lo = t;
        }
        else
        {
            hi = t;
        }

        const float speed = Length(EvaluateTangent(t));
        float nextT = 0.5f * (lo + hi);
        if (speed > 1.0e-6f)
        {
            const float newtonT = t - err / speed;
            if (newtonT > lo && newtonT < hi)
            {
                nextT = newtonT;
            }
        }
        t = nextT;
    }
    return Evaluate(t);
}

float BezierCurve3::BernsteinBasis(std::uint32_t degree, std::uint32_t index, float t) noexcept
{
    // Mirrors sub_8AA3C0(degree, index, t).
    if (index > degree)
    {
        return 0.0f;
    }
    const double binom =
        FactorialDouble(degree) / (FactorialDouble(index) * FactorialDouble(degree - index));
    const double tPow = std::pow(static_cast<double>(t), static_cast<double>(index));
    const double oneMinusTPow =
        std::pow(1.0 - static_cast<double>(t), static_cast<double>(degree - index));
    return static_cast<float>(binom * tPow * oneMinusTPow);
}

core::Vec3 BezierCurve3::EvaluateDirect(std::span<const core::Vec3> controlPoints, float t) noexcept
{
    // Mirrors sub_8AA6A0(out, controlPoints, count, t).
    if (controlPoints.empty())
    {
        return {};
    }
    const std::uint32_t degree = static_cast<std::uint32_t>(controlPoints.size() - 1u);
    core::Vec3 sum{};
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(controlPoints.size()); ++i)
    {
        const float b = BernsteinBasis(degree, i, t);
        sum.x += controlPoints[i].x * b;
        sum.y += controlPoints[i].y * b;
        sum.z += controlPoints[i].z * b;
    }
    return sum;
}

// ============================================================================
// CPathFinder segment-to-sector raycast (sub_8FEEE0)
// ============================================================================

PathSectorRaycastResult RaycastPathSectors(std::span<const core::Vec3> vertices,
                                           std::span<const PathSectorQuad> sectors,
                                           core::Vec3& from, core::Vec3& to) noexcept
{
    // Mirrors CPathFinder::sub_8FEEE0: lift both endpoints +9.0f Y, raycast wall quads, restore -9.0f Y.
    PathSectorRaycastResult result{};
    result.distance = kMaxPathSectorRayDist;

    from.y += kPathSectorRayLiftY;
    to.y += kPathSectorRayLiftY;

    for (std::size_t i = 0; i < sectors.size(); ++i)
    {
        const PathSectorQuad& sector = sectors[i];
        if (sector.v0 >= vertices.size() || sector.v1 >= vertices.size())
        {
            continue;
        }

        core::Vec3 hit{};
        if (!IntersectSegmentPlaneFrontToBack(from, to, sector.normal, sector.planeD, hit))
        {
            continue;
        }

        const core::Vec3 p0 = vertices[sector.v0];
        const core::Vec3 p1{p0.x, p0.y + sector.height, p0.z};
        const core::Vec3 p3 = vertices[sector.v1];
        const core::Vec3 p2{p3.x, p3.y + sector.height, p3.z};

        // 4-edge check mirroring sub_8FEEE0 calls to sub_89F4A0:
        // (p0,p1), (p1,p2), (p2,p3), (p3,p0).
        if (!PointOnInsideOfEdge(p0, p1, hit, sector.normal) ||
            !PointOnInsideOfEdge(p1, p2, hit, sector.normal) ||
            !PointOnInsideOfEdge(p2, p3, hit, sector.normal) ||
            !PointOnInsideOfEdge(p3, p0, hit, sector.normal))
        {
            continue;
        }

        const float dist = Length(Sub(hit, from));
        if (dist <= kMaxPathSectorRayDist && (!result.hit || dist < result.distance))
        {
            result.hit = true;
            result.sectorIndex = static_cast<std::int32_t>(i);
            result.hitPoint = hit;
            result.distance = dist;
        }
    }

    from.y -= kPathSectorRayLiftY;
    to.y -= kPathSectorRayLiftY;
    return result;
}

// ============================================================================
// BSP/Octree collision math helpers
// (sub_8A3CD0, sub_8A3DD0, sub_8A3EA0, sub_8A1E00, sub_8A2160, sub_8A2570,
//  sub_8A2DC0, sub_8A32E0)
// ============================================================================

std::uint32_t ComputeFrustumClipFlags(const std::array<BspFrustumPlane, 6>& planes6,
                                      const core::Vec3& p) noexcept
{
    // Mirrors sub_8A3CD0 exact plane-index to clip-bit mapping.
    std::uint32_t flags = 0u;
    if (Dot(planes6[0].normal, p) - planes6[0].d < 0.0f)
    {
        flags |= kFrustumClipPlane0;
    }
    if (Dot(planes6[1].normal, p) - planes6[1].d < 0.0f)
    {
        flags |= kFrustumClipPlane1;
    }
    if (Dot(planes6[2].normal, p) - planes6[2].d < 0.0f)
    {
        flags |= kFrustumClipPlane2;
    }
    if (Dot(planes6[3].normal, p) - planes6[3].d < 0.0f)
    {
        flags |= kFrustumClipPlane3;
    }
    if (Dot(planes6[4].normal, p) - planes6[4].d < 0.0f)
    {
        flags |= kFrustumClipPlane4;
    }
    if (Dot(planes6[5].normal, p) - planes6[5].d < 0.0f)
    {
        flags |= kFrustumClipPlane5;
    }
    return flags;
}

std::vector<BspClipVertex> ClipPolygonAgainstFrustum(std::span<const BspClipVertex> verts,
                                                     const std::array<BspFrustumPlane, 6>& planes6,
                                                     std::uint32_t clipMask)
{
    // Mirrors sub_8A3EA0: clips in exact bit order 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400.
    std::vector<BspClipVertex> current(verts.begin(), verts.end());
    for (BspClipVertex& v : current)
    {
        v.clipFlags = ComputeFrustumClipFlags(planes6, v.pos);
    }

    struct ClipPass
    {
        std::uint32_t bit;
        std::size_t planeIndex;
    };
    static constexpr std::array<ClipPass, 6> kPasses{{
        {kFrustumClipPlane2, 2u}, // 0x8000 -> planes6[2] (a3 + 8)
        {kFrustumClipPlane3, 3u}, // 0x4000 -> planes6[3] (a3 + 12)
        {kFrustumClipPlane0, 0u}, // 0x2000 -> planes6[0] (a3 + 0)
        {kFrustumClipPlane1, 1u}, // 0x1000 -> planes6[1] (a3 + 4)
        {kFrustumClipPlane4, 4u}, // 0x0800 -> planes6[4] (a3 + 16)
        {kFrustumClipPlane5, 5u}, // 0x0400 -> planes6[5] (a3 + 20)
    }};

    std::vector<BspClipVertex> next;
    for (const ClipPass& pass : kPasses)
    {
        if ((clipMask & pass.bit) == 0u)
        {
            continue;
        }
        next.clear();
        const std::size_t n = current.size();
        if (n == 0u)
        {
            break;
        }
        next.reserve(n + 2u);
        for (std::size_t i = 0; i < n; ++i)
        {
            const BspClipVertex& prev = current[(i == 0u) ? (n - 1u) : (i - 1u)];
            const BspClipVertex& curr = current[i];
            if ((prev.clipFlags & pass.bit) == 0u)
            {
                next.push_back(prev);
            }
            if (((curr.clipFlags ^ prev.clipFlags) & pass.bit) != 0u)
            {
                next.push_back(ClipEdgeAgainstPlane(planes6[pass.planeIndex], curr.pos, prev.pos, planes6));
            }
        }
        current.swap(next);
    }

    return current;
}

BspFaceRaycastResult RaycastClosestBspFace(const BspOctreeMesh& mesh, const core::Vec3& from,
                                           const core::Vec3& to) noexcept
{
    // Mirrors sub_8A1E00: ignores faces with (flags & 0x40) != 0, returns closest hit + plane + faceIndex.
    BspFaceRaycastResult result{};
    float bestDistSq = kBspFaceRaycastMaxDistSq;

    for (std::size_t i = 0; i < mesh.faces.size(); ++i)
    {
        const BspOctreeFace& face = mesh.faces[i];
        if ((face.flags & kBspFaceFlagIgnore) != 0u)
        {
            continue;
        }

        core::Vec3 hit{};
        if (!IntersectSegmentPlaneFrontToBack(from, to, face.normal, face.d, hit))
        {
            continue;
        }
        if (!PointInBspFace(mesh, face, hit))
        {
            continue;
        }

        const float distSq = LengthSq(Sub(hit, from));
        if (distSq < bestDistSq)
        {
            bestDistSq = distSq;
            result.hit = true;
            result.faceIndex = static_cast<std::int32_t>(i);
            result.hitPoint = hit;
            result.planeNormal = face.normal;
            result.planeD = face.d;
            result.distance = std::sqrt(distSq);
        }
    }

    return result;
}

BspSweepResult SweepSphereStopPoint(const BspOctreeMesh& mesh, const core::Vec3& from,
                                    const core::Vec3& to, float radius) noexcept
{
    // Mirrors sub_8A2160: closest non-0x40 face hit backed off along normalized (from - to) by radius / dot(dir, n).
    BspSweepResult result{};
    const BspFaceRaycastResult ray = RaycastClosestBspFace(mesh, from, to);
    if (!ray.hit)
    {
        return result;
    }

    result.hit = true;
    result.faceIndex = ray.faceIndex;
    result.hitPoint = ray.hitPoint;
    result.stopPoint = ComputeSweepBackoffStop(from, to, ray.hitPoint, ray.planeNormal, radius);
    return result;
}

BspSweepResult SweepCapsuleMask20Face(const BspOctreeMesh& mesh, const core::Vec3& from,
                                      const core::Vec3& to, float radius) noexcept
{
    // Mirrors sub_8A2570: tests only faces with (flags & 0x20) != 0 using two-sided plane crossing (sub_89F5A0 == -1)
    // and backs off hit point along normalized (from - to) by radius / dot(dir, normal).
    BspSweepResult result{};
    for (std::size_t i = 0; i < mesh.faces.size(); ++i)
    {
        const BspOctreeFace& face = mesh.faces[i];
        if ((face.flags & kBspFaceFlagCapsule) == 0u)
        {
            continue;
        }

        core::Vec3 hit{};
        if (IntersectSegmentPlaneTwoSided(from, to, face.normal, face.d, hit) != -1)
        {
            continue;
        }
        if (!PointInBspFace(mesh, face, hit))
        {
            continue;
        }

        result.hit = true;
        result.faceIndex = static_cast<std::int32_t>(i);
        result.hitPoint = hit;
        result.stopPoint = ComputeSweepBackoffStop(from, to, hit, face.normal, radius);
        return result;
    }

    return result;
}

BspScreenPickResult PickScreenRayOnBsp(const BspOctreeMesh& mesh, float screenX, float screenY,
                                       float viewW, float viewH, float fovScaleX, float fovScaleY,
                                       const core::Mat4& invView) noexcept
{
    // Mirrors sub_8A2DC0: unproject screen point out to 13660.0f via invView, pick closest non-0x40 face.
    BspScreenPickResult result{};
    const core::Vec3 rayOrigin{invView.m[12], invView.m[13], invView.m[14]};
    result.rayOrigin = rayOrigin;

    if (viewW <= 0.0f || viewH <= 0.0f || std::abs(fovScaleX) <= 1.0e-8f || std::abs(fovScaleY) <= 1.0e-8f)
    {
        result.point = rayOrigin;
        return result;
    }

    const float ndcX = ((screenX * 2.0f / viewW) - 1.0f) / fovScaleX;
    const float ndcY = -((screenY * 2.0f / viewH) - 1.0f) / fovScaleY;
    const float localX = ndcX * kScreenPickFarDist;
    const float localY = ndcY * kScreenPickFarDist;
    const float localZ = kScreenPickFarDist;

    const core::Vec3 rayEnd{
        invView.m[0] * localX + invView.m[4] * localY + invView.m[8] * localZ + rayOrigin.x,
        invView.m[1] * localX + invView.m[5] * localY + invView.m[9] * localZ + rayOrigin.y,
        invView.m[2] * localX + invView.m[6] * localY + invView.m[10] * localZ + rayOrigin.z,
    };

    float bestDist = kMaxLineOfSightDist;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i)
    {
        const BspOctreeFace& face = mesh.faces[i];
        if ((face.flags & kBspFaceFlagIgnore) != 0u)
        {
            continue;
        }

        core::Vec3 hit{};
        if (!IntersectSegmentPlaneFrontToBack(rayOrigin, rayEnd, face.normal, face.d, hit))
        {
            continue;
        }
        if (!PointInBspFace(mesh, face, hit))
        {
            continue;
        }

        const float dist = Length(Sub(hit, rayOrigin));
        if (dist < bestDist)
        {
            bestDist = dist;
            result.hit = true;
            result.faceIndex = static_cast<std::int32_t>(i);
            result.point = hit;
            result.distance = dist;
        }
    }

    if (!result.hit)
    {
        // Mirrors sub_8A2DC0 LABEL_22 miss fallback: far XZ with Y clamped to rayOrigin.y.
        result.point = {rayEnd.x, rayOrigin.y, rayEnd.z};
        result.distance = Length(Sub(rayEnd, rayOrigin));
    }

    return result;
}

BspLosResult CheckLineOfSightDist(const BspOctreeMesh& mesh, const core::Vec3& from,
                                  const core::Vec3& to) noexcept
{
    // Mirrors sub_8A32E0: closest non-0x40 face hit distance capped at 1000000.0f.
    BspLosResult result{};
    result.distance = kMaxLineOfSightDist;

    for (std::size_t i = 0; i < mesh.faces.size(); ++i)
    {
        const BspOctreeFace& face = mesh.faces[i];
        if ((face.flags & kBspFaceFlagIgnore) != 0u)
        {
            continue;
        }

        core::Vec3 hit{};
        if (!IntersectSegmentPlaneFrontToBack(from, to, face.normal, face.d, hit))
        {
            continue;
        }
        if (!PointInBspFace(mesh, face, hit))
        {
            continue;
        }

        const float dist = Length(Sub(hit, from));
        if (dist < result.distance)
        {
            result.blocked = true;
            result.faceIndex = static_cast<std::int32_t>(i);
            result.hitPoint = hit;
            result.distance = dist;
        }
    }

    return result;
}
} // namespace synaptix::world
