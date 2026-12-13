#include "app/CrowdSim.h"

#include <algorithm>
#include <cmath>

namespace synaptix::app
{
namespace
{
constexpr std::uint32_t kSerialBase = 0x10000;
constexpr float kPi = 3.14159265358979f;
constexpr float kMaxDistance = 4000.0f;
constexpr double kSecondsPerFrame = 1.0 / 60.0;

struct KindStyle
{
    float scale;
    std::uint32_t colorRgba;
};

constexpr std::uint32_t Rgba(std::uint32_t r, std::uint32_t g, std::uint32_t b)
{
    return r | (g << 8) | (b << 16) | (0xFFu << 24);
}

constexpr KindStyle kStyles[3] = {{6.0f, Rgba(0x4A, 0xA3, 0xFF)}, {10.0f, Rgba(0xE0, 0x40, 0x40)},
                                  {6.0f, Rgba(0x60, 0xD0, 0x70)}};

world::EntityKind KindFor(std::uint32_t i) noexcept
{
    constexpr world::EntityKind kinds[3] = {world::EntityKind::Player, world::EntityKind::Monster,
                                            world::EntityKind::Npc};
    return kinds[i % 3];
}

float HashUnit(std::uint32_t i) noexcept
{
    const std::uint32_t h = (i * 2654435761u) >> 8;
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}
} // namespace

CrowdSimulation::CrowdSimulation(std::uint32_t count) : store_(std::max<std::uint32_t>(1, std::min(count, kMaxEntities)))
{
    const std::uint32_t total = std::min(count, kMaxEntities);
    ringRadius_.resize(total);
    angleAtStart_.resize(total);
    angularSpeed_.resize(total);
    if (total == 0)
    {
        return;
    }
    const auto rings = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::ceil(std::sqrt(total / 8.0))));
    const std::uint64_t weight = static_cast<std::uint64_t>(rings) * (rings + 1) / 2;
    std::uint32_t assigned = 0;
    for (std::uint32_t ring = 0; ring < rings; ++ring)
    {
        const std::uint32_t inRing =
            ring + 1 == rings ? total - assigned : static_cast<std::uint32_t>(std::uint64_t(total) * (ring + 1) / weight);
        const float radius = kDiscRadius * static_cast<float>(ring + 1) / static_cast<float>(rings);
        for (std::uint32_t j = 0; j < inRing; ++j)
        {
            const std::uint32_t i = assigned + j;
            ringRadius_[i] = radius;
            angleAtStart_[i] = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(inRing) + 0.37f * ring;
            angularSpeed_[i] = (0.03f + 0.12f * HashUnit(i)) * ((i & 1u) != 0 ? 1.0f : -1.0f);

            const KindStyle& style = kStyles[i % 3];
            world::SpawnDesc desc;
            desc.kind = KindFor(i);
            desc.netIndex = static_cast<std::uint16_t>(i & 0xFFFFu);
            desc.netSerial = kSerialBase + i;
            desc.position = {radius * std::cos(angleAtStart_[i]), style.scale * 0.5f,
                             radius * std::sin(angleAtStart_[i])};
            desc.yaw = -angleAtStart_[i];
            desc.radius = style.scale * 0.9f;
            desc.moveSpeed = std::abs(angularSpeed_[i]) * radius;
            desc.flags = world::EntityFlag::Alive | world::EntityFlag::Moving;
            store_.Spawn(desc);
        }
        assigned += inRing;
    }
}

std::size_t CrowdSimulation::ArenaBytesFor(std::uint32_t count) noexcept
{
    return std::max<std::size_t>(1u << 20, static_cast<std::size_t>(std::min(count, kMaxEntities)) *
                                               sizeof(render::ProxyInstance) * 2);
}

void CrowdSimulation::Update(core::JobSystem& jobs, std::uint32_t frameIndex)
{
    const std::uint32_t count = store_.Count();
    if (count == 0)
    {
        return;
    }
    const float time = static_cast<float>(static_cast<double>(frameIndex) * kSecondsPerFrame);
    const world::EntityColumns columns = store_.Columns();
    const float* const radius = ringRadius_.data();
    const float* const start = angleAtStart_.data();
    const float* const speed = angularSpeed_.data();
    jobs.ParallelFor(count, 256,
                     [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                     {
                         for (std::uint32_t d = begin; d < end; ++d)
                         {
                             const std::uint32_t i = columns.netSerial[d] - kSerialBase;
                             const float angle = start[i] + speed[i] * time;
                             const float x = radius[i] * std::cos(angle);
                             const float z = radius[i] * std::sin(angle);
                             columns.x[d] = x;
                             columns.z[d] = z;
                             columns.targetX[d] = x;
                             columns.targetZ[d] = z;
                             columns.yaw[d] = speed[i] >= 0.0f ? -angle : -angle + kPi;
                         }
                     });
}

void CrowdSimulation::BuildVisibility(core::JobSystem& jobs, const core::Mat4& viewProjection,
                                      const core::Vec3& cameraPosition)
{
    const world::ConstEntityColumns columns = store_.ConstColumns();
    grid_.Rebuild(columns.x, columns.z);

    world::CullParams params;
    params.frustum = core::FrustumFromViewProjection(viewProjection);
    params.cameraPosition = cameraPosition;
    params.maxDistance = kMaxDistance;
    culler_.Cull(store_, params, jobs, visible_);
}

std::span<render::ProxyInstance> CrowdSimulation::ExtractInstances(core::FrameArena& arena) const
{
    const std::span<render::ProxyInstance> instances = arena.AllocateArray<render::ProxyInstance>(visible_.size());
    if (instances.empty())
    {
        return instances;
    }
    const world::ConstEntityColumns columns = store_.ConstColumns();
    for (std::size_t i = 0; i < visible_.size(); ++i)
    {
        const std::uint32_t d = visible_[i];
        const KindStyle& style = kStyles[static_cast<std::size_t>(columns.kind[d]) % 3];
        instances[i] = render::ProxyInstance{columns.x[d], columns.y[d], columns.z[d], style.scale, columns.yaw[d],
                                             style.colorRgba};
    }
    return instances;
}
} // namespace synaptix::app
