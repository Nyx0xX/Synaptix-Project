#include "TestHarness.h"

#include "world/SpatialGrid.h"

#include <algorithm>
#include <cstdint>
#include <vector>

using synaptix::world::SpatialGrid;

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

std::vector<std::uint32_t> BruteForce(const std::vector<float>& x, const std::vector<float>& z, float cx, float cz,
                                      float radius)
{
    std::vector<std::uint32_t> result;
    const float radiusSquared = radius * radius;
    for (std::uint32_t i = 0; i < x.size(); ++i)
    {
        const float dx = x[i] - cx;
        const float dz = z[i] - cz;
        if (dx * dx + dz * dz <= radiusSquared)
        {
            result.push_back(i);
        }
    }
    return result;
}

std::vector<std::uint32_t> GridQuery(const SpatialGrid& grid, float cx, float cz, float radius)
{
    std::vector<std::uint32_t> result;
    grid.ForEachInRadius(cx, cz, radius, [&](std::uint32_t index) { result.push_back(index); });
    std::sort(result.begin(), result.end());
    return result;
}

int CountMismatches(SpatialGrid& grid, const std::vector<float>& x, const std::vector<float>& z, Lcg& random,
                    int queries, float extent, float maxRadius)
{
    grid.Rebuild(x, z);
    int mismatches = 0;
    for (int q = 0; q < queries; ++q)
    {
        const float cx = random.Next(-extent, extent);
        const float cz = random.Next(-extent, extent);
        const float radius = random.Next(0.0f, maxRadius);
        if (GridQuery(grid, cx, cz, radius) != BruteForce(x, z, cx, cz, radius))
        {
            ++mismatches;
        }
    }
    return mismatches;
}
} // namespace

SYN_TEST(SpatialGrid, MatchesBruteForceOnRandomPoints)
{
    Lcg random{42};
    std::vector<float> x(3000);
    std::vector<float> z(3000);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        x[i] = random.Next(-500.0f, 500.0f);
        z[i] = random.Next(-500.0f, 500.0f);
    }
    SpatialGrid grid(64.0f, 256);
    SYN_CHECK_EQ(CountMismatches(grid, x, z, random, 200, 600.0f, 150.0f), 0);
    SYN_CHECK_EQ(grid.EffectiveCellSize(), 64.0f);
}

SYN_TEST(SpatialGrid, EmptyInput)
{
    SpatialGrid grid;
    grid.Rebuild({}, {});
    std::uint32_t buffer[4];
    SYN_CHECK_EQ(grid.QueryRadius(0.0f, 0.0f, 100.0f, buffer), 0u);
    bool visited = false;
    grid.ForEachInRadius(0.0f, 0.0f, 1e9f, [&](std::uint32_t) { visited = true; });
    SYN_CHECK(!visited);
}

SYN_TEST(SpatialGrid, SinglePoint)
{
    SpatialGrid grid;
    const std::vector<float> x = {-123.5f};
    const std::vector<float> z = {77.25f};
    grid.Rebuild(x, z);
    std::uint32_t buffer[4];
    SYN_CHECK_EQ(grid.QueryRadius(-123.5f, 77.25f, 0.0f, buffer), 1u);
    SYN_CHECK_EQ(buffer[0], 0u);
    SYN_CHECK_EQ(grid.QueryRadius(-100.0f, 77.25f, 10.0f, buffer), 0u);
    SYN_CHECK_EQ(grid.QueryRadius(-100.0f, 77.25f, 30.0f, buffer), 1u);
    SYN_CHECK_EQ(grid.QueryRadius(5000.0f, 5000.0f, 10.0f, buffer), 0u);
    SYN_CHECK_EQ(grid.QueryRadius(0.0f, 0.0f, -1.0f, buffer), 0u);
}

SYN_TEST(SpatialGrid, IdenticalPoints)
{
    SpatialGrid grid;
    const std::vector<float> x(50, 10.0f);
    const std::vector<float> z(50, -20.0f);
    grid.Rebuild(x, z);
    std::vector<std::uint32_t> out(100);
    SYN_CHECK_EQ(grid.QueryRadius(10.0f, -20.0f, 0.0f, out), 50u);
    SYN_CHECK_EQ(grid.QueryRadius(10.0f, -20.0f, 5.0f, std::span<std::uint32_t>(out.data(), 20)), 20u);
    SYN_CHECK_EQ(grid.QueryRadius(50.0f, -20.0f, 5.0f, out), 0u);
}

SYN_TEST(SpatialGrid, NegativeCoordinatesOnly)
{
    Lcg random{7};
    std::vector<float> x(500);
    std::vector<float> z(500);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        x[i] = random.Next(-2000.0f, -1000.0f);
        z[i] = random.Next(-300.0f, -10.0f);
    }
    SpatialGrid grid(32.0f, 256);
    SYN_CHECK_EQ(CountMismatches(grid, x, z, random, 100, 2200.0f, 200.0f), 0);
}

SYN_TEST(SpatialGrid, ExtentLargerThanMaxCellsGrowsTheCells)
{
    Lcg random{99};
    std::vector<float> x(2000);
    std::vector<float> z(2000);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        x[i] = random.Next(-5000.0f, 5000.0f);
        z[i] = random.Next(-5000.0f, 5000.0f);
    }
    SpatialGrid grid(1.0f, 8);
    SYN_CHECK_EQ(CountMismatches(grid, x, z, random, 100, 5500.0f, 800.0f), 0);
    SYN_CHECK(grid.EffectiveCellSize() > 1000.0f);

    SpatialGrid single(1.0f, 1);
    SYN_CHECK_EQ(CountMismatches(single, x, z, random, 20, 5500.0f, 800.0f), 0);
}

SYN_TEST(SpatialGrid, RebuildCanBeRepeatedWithDifferentSizes)
{
    Lcg random{5};
    SpatialGrid grid;
    for (const std::size_t count : {100u, 10u, 1000u, 0u, 300u})
    {
        std::vector<float> x(count);
        std::vector<float> z(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            x[i] = random.Next(-100.0f, 100.0f);
            z[i] = random.Next(-100.0f, 100.0f);
        }
        SYN_CHECK_EQ(CountMismatches(grid, x, z, random, 20, 150.0f, 50.0f), 0);
    }
}
