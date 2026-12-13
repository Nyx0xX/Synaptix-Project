#pragma once

#include "core/JobSystem.h"
#include "core/MathTypes.h"
#include "world/EntityStore.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::world
{
struct CullParams
{
    core::Frustum frustum;
    core::Vec3 cameraPosition;
    float maxDistance = 0.0f;
};

// An entity is visible when it is alive, its bounding sphere intersects the frustum and, when maxDistance > 0,
// the sphere is not entirely beyond maxDistance from the camera. The output is ascending dense indices and does
// not depend on the worker count. The scratch buffers are reused between calls.
class VisibilityCuller
{
public:
    static constexpr std::uint32_t kGrainSize = 256;

    void Cull(const EntityStore& store, const CullParams& params, core::JobSystem& jobs,
              std::vector<std::uint32_t>& outVisibleDense);

private:
    std::vector<std::uint32_t> scratch_;
    std::vector<std::uint32_t> chunkCounts_;
};

// ---------------------------------------------------------------------------
// CResObject camera occlusion & <= 50.0f bounds visibility check
// (sub_0075F490 .c:559905, sub_0075F8C0 .c:560027, sub_0091D300 .c:804520)
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t kResObjectVisibilityCooldownMs = 150u; // 0x96 (sub_0075F490 .c:559925)
inline constexpr float kResObjectMaxBoundsDiagonal = 50.0f;           // sub_0075F490 .c:559939
inline constexpr std::uint32_t kResObjectVisibilityFlag = 0x1000u;    // 4096 (sub_0075F490 .c:559944, 559949)

struct ResObjectWorldAabb
{
    core::Vec3 min{};
    core::Vec3 max{};
    float radius = 0.0f;
};

struct ResObjectVisibilityState
{
    std::uint32_t lastCheckTimeMs = 0; // this+244 (DWORD[61])
    std::uint32_t flags = 0;           // modified via vtable+52 / +56 with 0x1000
};

struct ResObjectVisibilityInput
{
    std::uint32_t nowTimeMs = 0;
    bool hasLocalBounds = false;
    core::Vec3 localMin{};
    core::Vec3 localMax{};
    float localRadius = 0.0f;
    core::Vec3 worldPosition{};
    float worldScale = 1.0f;
    std::array<core::Plane, 6> frustumPlanes{};
    std::int32_t cameraRayResult = 0;   // sub_005C3370 return value (1 == match)
    std::int32_t avatarRayResult = 0;   // sub_005C3340 return value (1 == match)
    std::int32_t objectKind = 0;        // sub_00407050 (this[146])
    std::int32_t avatarSubState72 = 0;  // sub_0045E1D0 (*(_DWORD*)(this[1140] + 72))
};

// sub_0075F8C0 (.c:560027): compute scaled+translated world AABB (or raw local bounds when useRawLocal is true)
[[nodiscard]] bool ComputeResObjectWorldAabb(bool hasLocalBounds, const core::Vec3& localMin,
                                             const core::Vec3& localMax, float localRadius,
                                             const core::Vec3& worldPosition, float worldScale,
                                             bool useRawLocal, ResObjectWorldAabb& outAabb) noexcept;

// sub_0091D300 (.c:804520): test AABB against 6 frustum planes
[[nodiscard]] bool TestAabbAgainstFrustumPlanes(const core::Vec3& aabbMin, const core::Vec3& aabbMax,
                                                std::span<const core::Plane, 6> planes) noexcept;

// sub_0075F490 (.c:559905): throttled (150ms) ray/frustum visibility & <= 50.0 diagonal flag update
[[nodiscard]] bool EvaluateResObjectCameraVisibility(ResObjectVisibilityState& state,
                                                     const ResObjectVisibilityInput& input) noexcept;
} // namespace synaptix::world
