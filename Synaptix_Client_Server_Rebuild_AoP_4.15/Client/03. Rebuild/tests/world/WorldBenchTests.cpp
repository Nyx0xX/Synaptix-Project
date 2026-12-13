#include "TestHarness.h"

#include "app/CrowdSim.h"
#include "core/Clock.h"
#include "core/JobSystem.h"
#include "core/MathTypes.h"
#include "world/EntityStore.h"
#include "world/SpatialGrid.h"
#include "world/Visibility.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace synaptix;
using namespace synaptix::world;

namespace
{
struct Lcg
{
    std::uint32_t state;
    std::uint32_t NextInt()
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    float Next(float low, float high) { return low + (high - low) * (static_cast<float>(NextInt() & 0xFFFFu) / 65535.0f); }
};

double MicrosecondsSince(std::uint64_t start)
{
    return static_cast<double>(core::Clock::NowNanoseconds() - start) * 1e-3;
}

double Median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

void RunBenchmark(synaptix::test::TestContext& ctx, std::uint32_t count)
{
    constexpr std::uint32_t kLookups = 1000000;
    EntityStore store(count);
    Lcg random{1234};
    for (std::uint32_t i = 0; i < count; ++i)
    {
        SpawnDesc desc;
        desc.kind = static_cast<EntityKind>(i % 3);
        desc.netIndex = static_cast<std::uint16_t>(i);
        desc.netSerial = 0x10000 + i;
        const float angle = random.Next(0.0f, 6.2831853f);
        const float radius = 600.0f * std::sqrt(random.Next(0.0f, 1.0f));
        desc.position = {radius * std::cos(angle), 3.0f, radius * std::sin(angle)};
        desc.radius = 5.0f;
        store.Spawn(desc);
    }

    std::vector<std::uint32_t> order(4096);
    for (std::uint32_t& value : order)
    {
        value = random.NextInt() % count;
    }

    std::uint64_t checksum = 0;
    std::uint64_t start = core::Clock::NowNanoseconds();
    for (std::uint32_t i = 0; i < kLookups; ++i)
    {
        const std::uint32_t entity = order[i & 4095];
        checksum += store.FindBySerial(static_cast<EntityKind>(entity % 3), 0x10000 + entity).slot;
    }
    const double serialNs = static_cast<double>(core::Clock::NowNanoseconds() - start) / kLookups;

    start = core::Clock::NowNanoseconds();
    for (std::uint32_t i = 0; i < kLookups; ++i)
    {
        const std::uint32_t entity = order[i & 4095];
        checksum += store.FindByIndex(static_cast<EntityKind>(entity % 3), static_cast<std::uint16_t>(entity)).slot;
    }
    const double indexNs = static_cast<double>(core::Clock::NowNanoseconds() - start) / kLookups;

    const ConstEntityColumns columns = store.ConstColumns();
    SpatialGrid grid(64.0f, 256);
    grid.Rebuild(columns.x, columns.z);
    std::vector<double> rebuildTimes;
    for (int i = 0; i < 100; ++i)
    {
        start = core::Clock::NowNanoseconds();
        grid.Rebuild(columns.x, columns.z);
        rebuildTimes.push_back(MicrosecondsSince(start));
    }

    std::uint64_t found = 0;
    start = core::Clock::NowNanoseconds();
    for (int q = 0; q < 1000; ++q)
    {
        grid.ForEachInRadius(random.Next(-600.0f, 600.0f), random.Next(-600.0f, 600.0f), 100.0f,
                             [&](std::uint32_t) { ++found; });
    }
    const double queryUs = MicrosecondsSince(start) / 1000.0;

    core::JobSystem jobs;
    world::VisibilityCuller culler;
    world::CullParams params;
    const core::Vec3 eye{500.0f, 400.0f, -900.0f};
    params.frustum = core::FrustumFromViewProjection(
        core::Multiply(core::LookAtLH(eye, {0, 0, 0}, {0, 1, 0}), core::PerspectiveFovLH(1.0471976f, 1.78f, 1.0f, 5000.0f)));
    params.cameraPosition = eye;
    params.maxDistance = 4000.0f;
    std::vector<std::uint32_t> visible;
    for (int i = 0; i < 20; ++i)
    {
        culler.Cull(store, params, jobs, visible);
    }
    std::vector<double> cullTimes;
    for (int i = 0; i < 200; ++i)
    {
        start = core::Clock::NowNanoseconds();
        culler.Cull(store, params, jobs, visible);
        cullTimes.push_back(MicrosecondsSince(start));
    }

    app::CrowdSimulation crowd(count);
    std::vector<double> updateTimes;
    for (std::uint32_t i = 0; i < 200; ++i)
    {
        start = core::Clock::NowNanoseconds();
        crowd.Update(jobs, i);
        updateTimes.push_back(MicrosecondsSince(start));
    }

    char line[320];
    std::snprintf(line, sizeof(line),
                  "N=%u findBySerial=%.1f ns findByIndex=%.1f ns gridRebuild=%.1f us radiusQuery=%.2f us cull=%.1f us "
                  "(visible %zu) columnUpdate=%.1f us [workers=%u, checksum %llu/%llu]",
                  count, serialNs, indexNs, Median(rebuildTimes), queryUs, Median(cullTimes), visible.size(),
                  Median(updateTimes), jobs.WorkerCount(), static_cast<unsigned long long>(checksum),
                  static_cast<unsigned long long>(found));
    ctx.Note(line);

#ifdef NDEBUG
    SYN_CHECK(serialNs < 100.0);
    SYN_CHECK(indexNs < 20.0);
    if (count >= 2500)
    {
        SYN_CHECK(queryUs < 200.0);
        SYN_CHECK(Median(cullTimes) < 1500.0);
    }
#endif
}
} // namespace

SYN_TEST(WorldBench, Entities500)
{
    RunBenchmark(ctx, 500);
}

SYN_TEST(WorldBench, Entities1000)
{
    RunBenchmark(ctx, 1000);
}

SYN_TEST(WorldBench, Entities2500)
{
    RunBenchmark(ctx, 2500);
}
