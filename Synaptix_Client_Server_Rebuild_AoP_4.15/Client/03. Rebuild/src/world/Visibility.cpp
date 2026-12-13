#include "world/Visibility.h"

#include <cmath>

namespace synaptix::world
{
void VisibilityCuller::Cull(const EntityStore& store, const CullParams& params, core::JobSystem& jobs,
                            std::vector<std::uint32_t>& outVisibleDense)
{
    outVisibleDense.clear();
    const std::uint32_t count = store.Count();
    if (count == 0)
    {
        return;
    }
    const std::uint32_t chunkCount = (count + kGrainSize - 1) / kGrainSize;
    if (scratch_.size() < count)
    {
        scratch_.resize(count);
    }
    if (chunkCounts_.size() < chunkCount)
    {
        chunkCounts_.resize(chunkCount);
    }

    const ConstEntityColumns columns = store.ConstColumns();
    const bool limitDistance = params.maxDistance > 0.0f;
    std::uint32_t* const scratch = scratch_.data();
    std::uint32_t* const counts = chunkCounts_.data();

    jobs.ParallelFor(count, kGrainSize,
                     [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                     {
                         std::uint32_t written = 0;
                         for (std::uint32_t i = begin; i < end; ++i)
                         {
                             if ((columns.flags[i] & EntityFlag::Alive) == 0)
                             {
                                 continue;
                             }
                             const core::Vec3 center{columns.x[i], columns.y[i], columns.z[i]};
                             const float radius = columns.radius[i];
                             if (limitDistance)
                             {
                                 const float dx = center.x - params.cameraPosition.x;
                                 const float dy = center.y - params.cameraPosition.y;
                                 const float dz = center.z - params.cameraPosition.z;
                                 const float reach = params.maxDistance + radius;
                                 if (dx * dx + dy * dy + dz * dz > reach * reach)
                                 {
                                     continue;
                                 }
                             }
                             if (core::SphereInFrustum(params.frustum, center, radius))
                             {
                                 scratch[begin + written++] = i;
                             }
                         }
                         counts[begin / kGrainSize] = written;
                     });

    for (std::uint32_t chunk = 0; chunk < chunkCount; ++chunk)
    {
        const std::uint32_t begin = chunk * kGrainSize;
        outVisibleDense.insert(outVisibleDense.end(), scratch + begin, scratch + begin + counts[chunk]);
    }
}

bool ComputeResObjectWorldAabb(bool hasLocalBounds, const core::Vec3& localMin, const core::Vec3& localMax,
                               float localRadius, const core::Vec3& worldPosition, float worldScale,
                               bool useRawLocal, ResObjectWorldAabb& outAabb) noexcept
{
    // sub_0075F8C0 (.c:560027): return 0 if local bounds pointer *(this + 124) is null
    if (!hasLocalBounds)
    {
        return false;
    }

    if (useRawLocal)
    {
        outAabb.min = localMin;
        outAabb.max = localMax;
        outAabb.radius = localRadius;
        return true;
    }

    outAabb.min = {
        localMin.x * worldScale + worldPosition.x,
        localMin.y * worldScale + worldPosition.y,
        localMin.z * worldScale + worldPosition.z,
    };
    outAabb.max = {
        localMax.x * worldScale + worldPosition.x,
        localMax.y * worldScale + worldPosition.y,
        localMax.z * worldScale + worldPosition.z,
    };
    outAabb.radius = localRadius;
    return true;
}

bool TestAabbAgainstFrustumPlanes(const core::Vec3& aabbMin, const core::Vec3& aabbMax,
                                  std::span<const core::Plane, 6> planes) noexcept
{
    // sub_0091D300 (.c:804520): pick n-vertex per plane normal (min when normal > 0, else max) and reject if dot + d > 0
    for (const core::Plane& plane : planes)
    {
        const float px = (0.0f < plane.nx) ? aabbMin.x : aabbMax.x;
        const float py = (0.0f < plane.ny) ? aabbMin.y : aabbMax.y;
        const float pz = (0.0f < plane.nz) ? aabbMin.z : aabbMax.z;
        const float signedDist = plane.nx * px + plane.ny * py + plane.nz * pz + plane.d;
        if (signedDist > 0.0f)
        {
            return false;
        }
    }
    return true;
}

bool EvaluateResObjectCameraVisibility(ResObjectVisibilityState& state,
                                       const ResObjectVisibilityInput& input) noexcept
{
    // sub_0075F490 (.c:559905): extract object world AABB first; bail cleanly if uninitialized
    ResObjectWorldAabb aabb{};
    if (!ComputeResObjectWorldAabb(input.hasLocalBounds, input.localMin, input.localMax, input.localRadius,
                                   input.worldPosition, input.worldScale, false, aabb))
    {
        return false;
    }

    // Throttle evaluation to intervals > 150ms (0x96)
    if (input.nowTimeMs - state.lastCheckTimeMs <= kResObjectVisibilityCooldownMs)
    {
        return false;
    }

    bool visible = false;
    const bool inFrustum = TestAabbAgainstFrustumPlanes(aabb.min, aabb.max, input.frustumPlanes);
    if (inFrustum && (input.cameraRayResult != 1 || input.objectKind == 2 || input.avatarRayResult != 1))
    {
        visible = false;
    }
    else
    {
        const float dx = aabb.max.x - aabb.min.x;
        const float dy = aabb.max.y - aabb.min.y;
        const float dz = aabb.max.z - aabb.min.z;
        const float diagonal = std::sqrt(dx * dx + dy * dy + dz * dz);
        visible = (diagonal <= kResObjectMaxBoundsDiagonal) &&
                  (input.objectKind != 1 || input.avatarSubState72 != 1);
    }

    state.lastCheckTimeMs = input.nowTimeMs;
    if (visible)
    {
        state.flags |= kResObjectVisibilityFlag;
    }
    else
    {
        state.flags &= ~kResObjectVisibilityFlag;
    }
    return visible;
}
} // namespace synaptix::world
