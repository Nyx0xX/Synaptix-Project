#include "world/SpatialGrid.h"

namespace synaptix::world
{
SpatialGrid::SpatialGrid(float cellSize, std::uint32_t maxCellsPerAxis)
    : cellSize_(cellSize > 0.0f ? cellSize : 64.0f), maxCellsPerAxis_(std::max<std::uint32_t>(maxCellsPerAxis, 1)),
      effectiveCellSize_(cellSize_)
{
}

void SpatialGrid::Rebuild(std::span<const float> x, std::span<const float> z)
{
    const std::size_t count = std::min(x.size(), z.size());
    if (count == 0)
    {
        cellsX_ = 0;
        cellsZ_ = 0;
        cellStart_.assign(1, 0);
        sortedIndex_.clear();
        sortedX_.clear();
        sortedZ_.clear();
        effectiveCellSize_ = cellSize_;
        return;
    }

    float maxX = x[0];
    float maxZ = z[0];
    minX_ = x[0];
    minZ_ = z[0];
    for (std::size_t i = 1; i < count; ++i)
    {
        minX_ = std::min(minX_, x[i]);
        maxX = std::max(maxX, x[i]);
        minZ_ = std::min(minZ_, z[i]);
        maxZ = std::max(maxZ, z[i]);
    }
    const float extent = std::max(maxX - minX_, maxZ - minZ_);

    float cell = cellSize_;
    if (extent / cell >= static_cast<float>(maxCellsPerAxis_))
    {
        cell = maxCellsPerAxis_ > 1 ? extent / static_cast<float>(maxCellsPerAxis_ - 1) * 1.0001f : extent * 2.0f + 1.0f;
    }
    effectiveCellSize_ = cell;

    const auto cellsFor = [cell, this](float span) -> std::size_t
    {
        const std::size_t cells = static_cast<std::size_t>(std::floor(span / cell)) + 1;
        return std::min<std::size_t>(cells, maxCellsPerAxis_);
    };
    cellsX_ = cellsFor(maxX - minX_);
    cellsZ_ = cellsFor(maxZ - minZ_);

    const auto cellOf = [&](float px, float pz) -> std::size_t
    {
        const auto axis = [cell](float value, float origin, std::size_t cells) -> std::size_t
        {
            const float scaled = std::floor((value - origin) / cell);
            if (!(scaled > 0.0f))
            {
                return 0;
            }
            return std::min<std::size_t>(static_cast<std::size_t>(scaled), cells - 1);
        };
        return axis(pz, minZ_, cellsZ_) * cellsX_ + axis(px, minX_, cellsX_);
    };

    const std::size_t cellCount = cellsX_ * cellsZ_;
    cellStart_.assign(cellCount + 1, 0);
    for (std::size_t i = 0; i < count; ++i)
    {
        ++cellStart_[cellOf(x[i], z[i]) + 1];
    }
    for (std::size_t c = 0; c < cellCount; ++c)
    {
        cellStart_[c + 1] += cellStart_[c];
    }
    cursor_.assign(cellStart_.begin(), cellStart_.end() - 1);
    sortedIndex_.resize(count);
    sortedX_.resize(count);
    sortedZ_.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t position = cursor_[cellOf(x[i], z[i])]++;
        sortedIndex_[position] = static_cast<std::uint32_t>(i);
        sortedX_[position] = x[i];
        sortedZ_[position] = z[i];
    }
}

std::uint32_t SpatialGrid::QueryRadius(float centerX, float centerZ, float radius, std::span<std::uint32_t> out) const
{
    std::uint32_t written = 0;
    if (out.empty())
    {
        return 0;
    }
    ForEachInRadius(centerX, centerZ, radius,
                    [&](std::uint32_t index)
                    {
                        if (written < out.size())
                        {
                            out[written++] = index;
                        }
                    });
    return written;
}
} // namespace synaptix::world
