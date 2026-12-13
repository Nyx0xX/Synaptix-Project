#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::world
{
// Uniform grid on the XZ plane, rebuilt every frame by counting sort. Query results are dense indices into the
// arrays that were passed to Rebuild. No allocation after the first rebuild at the largest size.
class SpatialGrid
{
public:
    explicit SpatialGrid(float cellSize = 64.0f, std::uint32_t maxCellsPerAxis = 256);

    void Rebuild(std::span<const float> x, std::span<const float> z);
    [[nodiscard]] float EffectiveCellSize() const noexcept { return effectiveCellSize_; }

    template <class Visitor>
    void ForEachInRadius(float centerX, float centerZ, float radius, Visitor&& visit) const
    {
        if (cellsX_ == 0 || !(radius >= 0.0f))
        {
            return;
        }
        std::int64_t firstX = 0;
        std::int64_t lastX = 0;
        std::int64_t firstZ = 0;
        std::int64_t lastZ = 0;
        if (!CellRange(centerX - radius, centerX + radius, minX_, cellsX_, firstX, lastX) ||
            !CellRange(centerZ - radius, centerZ + radius, minZ_, cellsZ_, firstZ, lastZ))
        {
            return;
        }
        const float radiusSquared = radius * radius;
        for (std::int64_t cellZ = firstZ; cellZ <= lastZ; ++cellZ)
        {
            for (std::int64_t cellX = firstX; cellX <= lastX; ++cellX)
            {
                const std::size_t cell = static_cast<std::size_t>(cellZ) * cellsX_ + static_cast<std::size_t>(cellX);
                for (std::uint32_t i = cellStart_[cell]; i < cellStart_[cell + 1]; ++i)
                {
                    const float dx = sortedX_[i] - centerX;
                    const float dz = sortedZ_[i] - centerZ;
                    if (dx * dx + dz * dz <= radiusSquared)
                    {
                        visit(sortedIndex_[i]);
                    }
                }
            }
        }
    }

    [[nodiscard]] std::uint32_t QueryRadius(float centerX, float centerZ, float radius,
                                            std::span<std::uint32_t> out) const;

private:
    [[nodiscard]] bool CellRange(float low, float high, float origin, std::size_t cells, std::int64_t& first,
                                 std::int64_t& last) const noexcept
    {
        const float lowCell = std::floor((low - origin) / effectiveCellSize_);
        const float highCell = std::floor((high - origin) / effectiveCellSize_);
        const float lastCell = static_cast<float>(cells - 1);
        if (!(highCell >= 0.0f) || !(lowCell <= lastCell))
        {
            return false;
        }
        first = lowCell < 0.0f ? 0 : static_cast<std::int64_t>(lowCell);
        last = highCell > lastCell ? static_cast<std::int64_t>(cells - 1) : static_cast<std::int64_t>(highCell);
        return true;
    }

    float cellSize_;
    std::uint32_t maxCellsPerAxis_;
    float effectiveCellSize_;
    float minX_ = 0.0f;
    float minZ_ = 0.0f;
    std::size_t cellsX_ = 0;
    std::size_t cellsZ_ = 0;
    std::vector<std::uint32_t> cellStart_;
    std::vector<std::uint32_t> sortedIndex_;
    std::vector<float> sortedX_;
    std::vector<float> sortedZ_;
    std::vector<std::uint32_t> cursor_;
};
} // namespace synaptix::world
