#pragma once

#include "core/FrameArena.h"
#include "core/JobSystem.h"
#include "core/MathTypes.h"
#include "render/InstancedProxyRenderer.h"
#include "world/EntityStore.h"
#include "world/SpatialGrid.h"
#include "world/Visibility.h"

#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::app
{
// Deterministic stand-in crowd used to exercise the world -> visibility -> extraction -> instanced draw pattern.
// Entities circle the origin on concentric rings inside a disc of radius kDiscRadius; time is derived from the
// frame index so runs are reproducible. The extraction into proxy instances lives here, in app, because world
// and render must not depend on each other.
class CrowdSimulation
{
public:
    static constexpr float kDiscRadius = 600.0f;
    static constexpr std::uint32_t kMaxEntities = 196608;

    explicit CrowdSimulation(std::uint32_t count);

    [[nodiscard]] std::uint32_t Count() const noexcept { return store_.Count(); }
    [[nodiscard]] static std::size_t ArenaBytesFor(std::uint32_t count) noexcept;

    void Update(core::JobSystem& jobs, std::uint32_t frameIndex);
    void BuildVisibility(core::JobSystem& jobs, const core::Mat4& viewProjection, const core::Vec3& cameraPosition);
    [[nodiscard]] std::uint32_t VisibleCount() const noexcept { return static_cast<std::uint32_t>(visible_.size()); }
    [[nodiscard]] std::span<render::ProxyInstance> ExtractInstances(core::FrameArena& arena) const;

private:
    world::EntityStore store_;
    world::SpatialGrid grid_;
    world::VisibilityCuller culler_;
    std::vector<std::uint32_t> visible_;
    std::vector<float> ringRadius_;
    std::vector<float> angleAtStart_;
    std::vector<float> angularSpeed_;
};
} // namespace synaptix::app
