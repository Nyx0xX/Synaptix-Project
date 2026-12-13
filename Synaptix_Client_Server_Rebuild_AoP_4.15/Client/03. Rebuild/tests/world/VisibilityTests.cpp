#include "TestHarness.h"

#include "core/JobSystem.h"
#include "core/MathTypes.h"
#include "world/EntityStore.h"
#include "world/Visibility.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

using namespace synaptix;
using namespace synaptix::world;

namespace
{
struct Lcg
{
    std::uint32_t state;
    float Next(float low, float high)
    {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * (static_cast<float>((state >> 8) & 0xFFFFu) / 65535.0f);
    }
};

void Populate(EntityStore& store, std::uint32_t count, std::uint32_t seed)
{
    Lcg random{seed};
    for (std::uint32_t i = 0; i < count; ++i)
    {
        SpawnDesc desc;
        desc.kind = EntityKind::Monster;
        desc.netIndex = static_cast<std::uint16_t>(i);
        desc.netSerial = 0x20000 + i;
        desc.position = {random.Next(-1500.0f, 1500.0f), random.Next(0.0f, 30.0f), random.Next(-1500.0f, 1500.0f)};
        desc.radius = random.Next(0.5f, 12.0f);
        desc.flags = (i % 7 == 3) ? EntityFlag::Corpse : EntityFlag::Alive;
        store.Spawn(desc);
    }
}

CullParams MakeParams(float maxDistance)
{
    CullParams params;
    const core::Vec3 eye{500.0f, 400.0f, -900.0f};
    const core::Mat4 view = core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const core::Mat4 projection = core::PerspectiveFovLH(1.0471976f, 16.0f / 9.0f, 1.0f, 5000.0f);
    params.frustum = core::FrustumFromViewProjection(core::Multiply(view, projection));
    params.cameraPosition = eye;
    params.maxDistance = maxDistance;
    return params;
}

std::vector<std::uint32_t> Reference(const EntityStore& store, const CullParams& params)
{
    std::vector<std::uint32_t> result;
    const ConstEntityColumns columns = store.ConstColumns();
    for (std::uint32_t i = 0; i < store.Count(); ++i)
    {
        if ((columns.flags[i] & EntityFlag::Alive) == 0)
        {
            continue;
        }
        const core::Vec3 center{columns.x[i], columns.y[i], columns.z[i]};
        if (params.maxDistance > 0.0f)
        {
            const float dx = center.x - params.cameraPosition.x;
            const float dy = center.y - params.cameraPosition.y;
            const float dz = center.z - params.cameraPosition.z;
            const float reach = params.maxDistance + columns.radius[i];
            if (dx * dx + dy * dy + dz * dz > reach * reach)
            {
                continue;
            }
        }
        if (core::SphereInFrustum(params.frustum, center, columns.radius[i]))
        {
            result.push_back(i);
        }
    }
    return result;
}
} // namespace

SYN_TEST(Visibility, MatchesSingleThreadedReferenceForAnyWorkerCount)
{
    EntityStore store(4000);
    Populate(store, 3000, 1);
    const CullParams params = MakeParams(0.0f);
    const std::vector<std::uint32_t> expected = Reference(store, params);
    SYN_CHECK(expected.size() > 100);
    SYN_CHECK(expected.size() < 2500);

    for (const std::uint32_t workers : {1u, 2u, 8u, 16u})
    {
        core::JobSystem jobs(workers);
        VisibilityCuller culler;
        std::vector<std::uint32_t> visible;
        culler.Cull(store, params, jobs, visible);
        SYN_CHECK(visible == expected);
        SYN_CHECK(std::is_sorted(visible.begin(), visible.end()));
        culler.Cull(store, params, jobs, visible);
        SYN_CHECK(visible == expected);
    }
}

SYN_TEST(Visibility, DeadEntitiesAreExcluded)
{
    EntityStore store(100);
    Populate(store, 100, 2);
    CullParams params;
    params.frustum = core::FrustumFromViewProjection(
        core::Multiply(core::LookAtLH({0, 3000, 0.1f}, {0, 0, 0}, {0, 1, 0}),
                       core::PerspectiveFovLH(1.5f, 1.0f, 1.0f, 10000.0f)));
    core::JobSystem jobs(2);
    VisibilityCuller culler;
    std::vector<std::uint32_t> visible;
    culler.Cull(store, params, jobs, visible);
    const ConstEntityColumns columns = store.ConstColumns();
    SYN_CHECK(!visible.empty());
    for (const std::uint32_t index : visible)
    {
        SYN_CHECK((columns.flags[index] & EntityFlag::Alive) != 0);
    }
    std::uint32_t aliveTotal = 0;
    for (std::uint32_t i = 0; i < store.Count(); ++i)
    {
        aliveTotal += (columns.flags[i] & EntityFlag::Alive) != 0 ? 1u : 0u;
    }
    SYN_CHECK(visible.size() <= aliveTotal);
    SYN_CHECK(visible.size() < store.Count());
}

SYN_TEST(Visibility, DistanceCutoff)
{
    EntityStore store(4000);
    Populate(store, 3000, 3);
    core::JobSystem jobs(4);
    VisibilityCuller culler;
    std::vector<std::uint32_t> unlimited;
    std::vector<std::uint32_t> limited;
    culler.Cull(store, MakeParams(0.0f), jobs, unlimited);
    culler.Cull(store, MakeParams(1200.0f), jobs, limited);
    SYN_CHECK(limited.size() < unlimited.size());
    SYN_CHECK(!limited.empty());
    SYN_CHECK(limited == Reference(store, MakeParams(1200.0f)));
    SYN_CHECK(std::includes(unlimited.begin(), unlimited.end(), limited.begin(), limited.end()));
}

SYN_TEST(Visibility, EmptyStoreAndSingleChunk)
{
    core::JobSystem jobs(2);
    VisibilityCuller culler;
    std::vector<std::uint32_t> visible = {1, 2, 3};
    EntityStore empty(8);
    culler.Cull(empty, MakeParams(0.0f), jobs, visible);
    SYN_CHECK(visible.empty());

    EntityStore small(8);
    Populate(small, 5, 4);
    culler.Cull(small, MakeParams(0.0f), jobs, visible);
    SYN_CHECK(visible == Reference(small, MakeParams(0.0f)));
}

SYN_TEST(Visibility, ResObjectCameraOcclusionCooldownAndDiagonalParity)
{
    // sub_0075F490 (.c:559905): CResObject 150ms throttled ray/frustum & <= 50.0 diagonal check
    const std::array<core::Plane, 6> allInsidePlanes{{
        {1.0f, 0.0f, 0.0f, -100.0f},
        {-1.0f, 0.0f, 0.0f, -100.0f},
        {0.0f, 1.0f, 0.0f, -100.0f},
        {0.0f, -1.0f, 0.0f, -100.0f},
        {0.0f, 0.0f, 1.0f, -100.0f},
        {0.0f, 0.0f, -1.0f, -100.0f},
    }};

    ResObjectVisibilityState state{};
    ResObjectVisibilityInput input{};
    input.nowTimeMs = 200u;
    input.hasLocalBounds = false;
    input.localMin = {-5.0f, -5.0f, -5.0f};
    input.localMax = {5.0f, 5.0f, 5.0f};
    input.worldPosition = {10.0f, 0.0f, 10.0f};
    input.worldScale = 1.0f;
    input.frustumPlanes = allInsidePlanes;
    input.cameraRayResult = 1;
    input.avatarRayResult = 1;
    input.objectKind = 0;

    // Missing local bounds bails before updating timestamp
    SYN_CHECK(!EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.lastCheckTimeMs, 0u);

    // Within 150ms (0x96) cooldown -> throttled false
    input.hasLocalBounds = true;
    input.nowTimeMs = 150u;
    SYN_CHECK(!EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.lastCheckTimeMs, 0u);

    // After 150ms, in frustum, ray checks pass (==1), diagonal sqrt(300) <= 50.0 -> sets 0x1000
    input.nowTimeMs = 151u;
    SYN_CHECK(EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.lastCheckTimeMs, 151u);
    SYN_CHECK_EQ(state.flags & kResObjectVisibilityFlag, kResObjectVisibilityFlag);

    // Ray occlusion mismatch (cameraRayResult != 1 while in frustum) -> clears 0x1000
    input.nowTimeMs = 400u;
    input.cameraRayResult = 0;
    SYN_CHECK(!EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.lastCheckTimeMs, 400u);
    SYN_CHECK_EQ(state.flags & kResObjectVisibilityFlag, 0u);

    // Bounds diagonal > 50.0 (worldScale 4 -> bounds 40x40x40, diag ~69.28 > 50.0) -> false
    input.nowTimeMs = 700u;
    input.cameraRayResult = 1;
    input.worldScale = 4.0f;
    SYN_CHECK(!EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.flags & kResObjectVisibilityFlag, 0u);

    // Kind == 1 with avatarSubState72 == 1 -> blocked even with small diagonal
    input.nowTimeMs = 1000u;
    input.worldScale = 1.0f;
    input.objectKind = 1;
    input.avatarSubState72 = 1;
    SYN_CHECK(!EvaluateResObjectCameraVisibility(state, input));
    SYN_CHECK_EQ(state.flags & kResObjectVisibilityFlag, 0u);
}
