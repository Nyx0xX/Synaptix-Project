#include "assets/SkeletalPose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace synaptix::assets
{
namespace
{
core::Vec3 TransformPoint(const core::Mat4& m, const core::Vec3& p) noexcept
{
    return {
        p.x * m.m[0] + p.y * m.m[4] + p.z * m.m[8] + m.m[12],
        p.x * m.m[1] + p.y * m.m[5] + p.z * m.m[9] + m.m[13],
        p.x * m.m[2] + p.y * m.m[6] + p.z * m.m[10] + m.m[14],
    };
}

void ExpandBounds(core::Vec3& bMin, core::Vec3& bMax, const core::Vec3& p, bool& initialized) noexcept
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
    {
        return;
    }
    if (!initialized)
    {
        bMin = p;
        bMax = p;
        initialized = true;
        return;
    }
    bMin.x = (std::min)(bMin.x, p.x);
    bMin.y = (std::min)(bMin.y, p.y);
    bMin.z = (std::min)(bMin.z, p.z);
    bMax.x = (std::max)(bMax.x, p.x);
    bMax.y = (std::max)(bMax.y, p.y);
    bMax.z = (std::max)(bMax.z, p.z);
}

void ExpandTransformedBox(core::Vec3& outMin, core::Vec3& outMax, const core::Vec3& boxMin, const core::Vec3& boxMax,
                          const core::Mat4& xform, bool& initialized) noexcept
{
    const std::array<float, 2> xs{boxMin.x, boxMax.x};
    const std::array<float, 2> ys{boxMin.y, boxMax.y};
    const std::array<float, 2> zs{boxMin.z, boxMax.z};
    for (const float x : xs)
    {
        for (const float y : ys)
        {
            for (const float z : zs)
            {
                ExpandBounds(outMin, outMax, TransformPoint(xform, {x, y, z}), initialized);
            }
        }
    }
}

void NormalizeMinMax(core::Vec3& a, core::Vec3& b) noexcept
{
    const core::Vec3 lo{(std::min)(a.x, b.x), (std::min)(a.y, b.y), (std::min)(a.z, b.z)};
    const core::Vec3 hi{(std::max)(a.x, b.x), (std::max)(a.y, b.y), (std::max)(a.z, b.z)};
    a = lo;
    b = hi;
}

bool HasNonZeroBounds(const core::Vec3& lo, const core::Vec3& hi) noexcept
{
    return std::fabs(lo.x) > 1e-5f || std::fabs(lo.y) > 1e-5f || std::fabs(lo.z) > 1e-5f ||
           std::fabs(hi.x) > 1e-5f || std::fabs(hi.y) > 1e-5f || std::fabs(hi.z) > 1e-5f;
}
} // namespace

// Matches native sub_919C10 / sub_924380 (.BBX load) + sub_919F60 (.BN bone bounds fallback) + Y/Z swap (.c:736455).
EntityBoundsSample EvaluateEntityBoundsAtTick(const BoundingBoxFile* bbx, const Skeleton* skeleton,
                                              const AnimationFile* anim, float tick, bool convertMaxZUpToD3dYUp,
                                              const core::Mat4* worldTransform)
{
    EntityBoundsSample out{};
    core::Vec3 curMin{};
    core::Vec3 curMax{};
    bool initialized = false;

    const bool hasSkeleton = (skeleton != nullptr && !skeleton->bones.empty());
    const bool hasAnim = (hasSkeleton && anim != nullptr && !anim->tracks.empty());

    if (bbx != nullptr)
    {
        core::Vec3 rawMin = bbx->min;
        core::Vec3 rawMax = bbx->max;
        NormalizeMinMax(rawMin, rawMax);
        out.fromBbx = true;

        if (hasAnim)
        {
            const BoundSkeleton boundSkel = BuildBoundSkeleton(*skeleton);
            const BoundAnimation boundAnim = BindAnimationToSkeleton(*skeleton, *anim);
            std::vector<core::Mat4> scratchWorld(skeleton->bones.size());
            std::vector<core::Mat4> boneSkins(skeleton->bones.size());
            EvaluateSkeletonSkinMatrices(boundSkel, anim, &boundAnim, tick, scratchWorld, boneSkins);

            std::size_t rootIdx = 0;
            for (std::size_t i = 0; i < skeleton->bones.size(); ++i)
            {
                if (skeleton->bones[i].parent < 0)
                {
                    rootIdx = i;
                    break;
                }
            }
            ExpandTransformedBox(curMin, curMax, rawMin, rawMax, boneSkins[rootIdx], initialized);
            out.animated = true;
        }
        else
        {
            ExpandBounds(curMin, curMax, rawMin, initialized);
            ExpandBounds(curMin, curMax, rawMax, initialized);
        }
    }
    else if (hasSkeleton)
    {
        const BoundSkeleton boundSkel = BuildBoundSkeleton(*skeleton);
        std::vector<core::Mat4> scratchWorld(skeleton->bones.size());
        std::vector<core::Mat4> boneSkins(skeleton->bones.size());
        if (hasAnim)
        {
            const BoundAnimation boundAnim = BindAnimationToSkeleton(*skeleton, *anim);
            EvaluateSkeletonSkinMatrices(boundSkel, anim, &boundAnim, tick, scratchWorld, boneSkins);
            out.animated = true;
        }
        else
        {
            EvaluateSkeletonSkinMatrices(boundSkel, nullptr, nullptr, 0.0f, scratchWorld, boneSkins);
        }

        for (std::size_t i = 0; i < skeleton->bones.size(); ++i)
        {
            const ObjectRecord& rec = skeleton->bones[i].record;
            if (HasNonZeroBounds(rec.boundsMin, rec.boundsMax))
            {
                core::Vec3 lo = rec.boundsMin;
                core::Vec3 hi = rec.boundsMax;
                NormalizeMinMax(lo, hi);
                ExpandTransformedBox(curMin, curMax, lo, hi, boneSkins[i], initialized);
            }
            const core::Vec3 boneOrigin{scratchWorld[i].m[12], scratchWorld[i].m[13], scratchWorld[i].m[14]};
            ExpandBounds(curMin, curMax, boneOrigin, initialized);
        }
    }

    if (!initialized)
    {
        return out;
    }

    if (convertMaxZUpToD3dYUp)
    {
        curMin = {curMin.x, curMin.z, curMin.y};
        curMax = {curMax.x, curMax.z, curMax.y};
        NormalizeMinMax(curMin, curMax);
    }

    if (worldTransform != nullptr)
    {
        core::Vec3 worldMin{};
        core::Vec3 worldMax{};
        bool worldInit = false;
        ExpandTransformedBox(worldMin, worldMax, curMin, curMax, *worldTransform, worldInit);
        if (worldInit)
        {
            curMin = worldMin;
            curMax = worldMax;
        }
    }

    out.min = curMin;
    out.max = curMax;
    out.center = {
        0.5f * (curMin.x + curMax.x),
        0.5f * (curMin.y + curMax.y),
        0.5f * (curMin.z + curMax.z),
    };
    out.extents = {
        0.5f * (curMax.x - curMin.x),
        0.5f * (curMax.y - curMin.y),
        0.5f * (curMax.z - curMin.z),
    };
    out.radius = std::sqrt(out.extents.x * out.extents.x + out.extents.y * out.extents.y +
                           out.extents.z * out.extents.z);
    out.valid = true;
    return out;
}

bool IntersectRayEntityBounds(const core::Vec3& rayOrigin, const core::Vec3& rayDir, const EntityBoundsSample& bounds,
                              float& outHitDistance) noexcept
{
    outHitDistance = 0.0f;
    if (!bounds.valid)
    {
        return false;
    }

    float tMin = 0.0f;
    float tMax = (std::numeric_limits<float>::max)();

    const std::array<float, 3> origin{rayOrigin.x, rayOrigin.y, rayOrigin.z};
    const std::array<float, 3> dir{rayDir.x, rayDir.y, rayDir.z};
    const std::array<float, 3> bMin{bounds.min.x, bounds.min.y, bounds.min.z};
    const std::array<float, 3> bMax{bounds.max.x, bounds.max.y, bounds.max.z};

    for (std::size_t axis = 0; axis < 3u; ++axis)
    {
        if (std::fabs(dir[axis]) <= 1e-7f)
        {
            if (origin[axis] < bMin[axis] || origin[axis] > bMax[axis])
            {
                return false;
            }
            continue;
        }
        const float invD = 1.0f / dir[axis];
        float t0 = (bMin[axis] - origin[axis]) * invD;
        float t1 = (bMax[axis] - origin[axis]) * invD;
        if (t0 > t1)
        {
            std::swap(t0, t1);
        }
        tMin = (std::max)(tMin, t0);
        tMax = (std::min)(tMax, t1);
        if (tMax < tMin)
        {
            return false;
        }
    }

    outHitDistance = tMin;
    return true;
}
} // namespace synaptix::assets
