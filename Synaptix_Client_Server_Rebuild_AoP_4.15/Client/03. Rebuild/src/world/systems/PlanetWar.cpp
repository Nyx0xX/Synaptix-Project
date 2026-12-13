#include "world/PlanetWar.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace synaptix::world
{
void PlanetWarManager::Reset() noexcept
{
    planetName_.clear();
    gridDims_ = {};
    plaOrigin_ = {};
    cellZoneIds_.clear();
    zones_.clear();
    activeZoneId_ = 0u;
}

bool PlanetWarManager::RegisterZone(const PlanetZoneNode& zone)
{
    if (zone.zoneId == 0u || zones_.size() >= kMaxPlanetWarZones)
    {
        return false;
    }
    for (PlanetZoneNode& existing : zones_)
    {
        if (existing.zoneId == zone.zoneId)
        {
            existing = zone;
            return true;
        }
    }
    zones_.push_back(zone);
    return true;
}

core::Result<void> PlanetWarManager::LoadSyntheticWldAndPla(std::string_view planetName,
                                                            std::array<std::int32_t, 3> gridDims,
                                                            std::vector<std::uint8_t> cellZoneIds,
                                                            std::array<std::int32_t, 3> plaOrigin,
                                                            float cellSpanUnits)
{
    if (gridDims[0] <= 0 || gridDims[1] <= 0 || gridDims[2] <= 0)
    {
        return core::MakeError("PlanetWar grid dimensions must be positive");
    }
    const std::size_t expectedCells = static_cast<std::size_t>(gridDims[0]) * static_cast<std::size_t>(gridDims[1]) *
                                      static_cast<std::size_t>(gridDims[2]);
    if (cellZoneIds.size() != expectedCells)
    {
        return core::MakeError("PlanetWar cell count does not match grid dimensions");
    }

    Reset();
    planetName_.assign(planetName);
    gridDims_ = gridDims;
    plaOrigin_ = plaOrigin;
    cellZoneIds_ = std::move(cellZoneIds);

    const float span = std::max(10.0f, cellSpanUnits);
    for (std::int32_t gz = 0; gz < gridDims[2]; ++gz)
    {
        for (std::int32_t gy = 0; gy < gridDims[1]; ++gy)
        {
            for (std::int32_t gx = 0; gx < gridDims[0]; ++gx)
            {
                const std::size_t idx =
                    static_cast<std::size_t>((gz * gridDims[1] + gy) * gridDims[0] + gx);
                const std::uint8_t zid = cellZoneIds_[idx];
                if (zid == 0u)
                {
                    continue;
                }
                const float minX = static_cast<float>(plaOrigin[0]) + static_cast<float>(gx) * span;
                const float minY = static_cast<float>(plaOrigin[1]) + static_cast<float>(gy) * span;
                const float minZ = static_cast<float>(plaOrigin[2]) + static_cast<float>(gz) * span;
                PlanetZoneNode node{};
                node.zoneId = zid;
                node.zoneName = planetName_ + "_Z" + std::to_string(zid);
                node.gridCell = {gx, gy, gz};
                node.boundsMin = {minX, minY, minZ};
                node.boundsMax = {minX + span, minY + span, minZ + span};
                node.seamlessEnabled = true;
                (void)RegisterZone(node);
            }
        }
    }

    // Populate adjacency for immediate grid neighbors (sub_903AB0 / sub_904250)
    for (PlanetZoneNode& a : zones_)
    {
        for (const PlanetZoneNode& b : zones_)
        {
            if (a.zoneId == b.zoneId)
            {
                continue;
            }
            const std::int32_t dx = std::abs(a.gridCell[0] - b.gridCell[0]);
            const std::int32_t dy = std::abs(a.gridCell[1] - b.gridCell[1]);
            const std::int32_t dz = std::abs(a.gridCell[2] - b.gridCell[2]);
            if (dx <= 1 && dy <= 1 && dz <= 1)
            {
                a.neighborZoneIds.push_back(b.zoneId);
            }
        }
    }
    return {};
}

core::Result<void> PlanetWarManager::LoadFromPlanetWarDir(const std::filesystem::path& planetRoot,
                                                          std::string_view planetName)
{
    // Mirrors CPlanetLevel .wld (sub_8F98C0) + .Pla (sub_8FCD50) text parser
    const std::filesystem::path baseDir = planetRoot / std::string(planetName);
    const std::filesystem::path wldPath = baseDir / (std::string(planetName) + ".wld");
    const std::filesystem::path plaPath = baseDir / (std::string(planetName) + ".Pla");

    std::ifstream wldFile(wldPath);
    if (!wldFile.is_open())
    {
        return core::MakeError("PlanetWar .wld file not found");
    }
    std::string headerName;
    if (!(wldFile >> headerName) || headerName != planetName)
    {
        return core::MakeError("PlanetWar .wld header mismatch");
    }
    std::array<std::int32_t, 3> dims{};
    if (!(wldFile >> dims[0] >> dims[1] >> dims[2]) || dims[0] <= 0 || dims[1] <= 0 || dims[2] <= 0)
    {
        return core::MakeError("Invalid PlanetWar .wld grid dimensions");
    }
    const std::size_t cellCount =
        static_cast<std::size_t>(dims[0]) * static_cast<std::size_t>(dims[1]) * static_cast<std::size_t>(dims[2]);
    std::vector<std::uint8_t> cells(cellCount, 0u);
    for (std::size_t i = 0; i < cellCount; ++i)
    {
        int val = 0;
        if (!(wldFile >> val))
        {
            return core::MakeError("Truncated PlanetWar .wld cell table");
        }
        cells[i] = static_cast<std::uint8_t>(std::clamp(val, 0, 255));
    }

    std::array<std::int32_t, 3> origin{};
    std::ifstream plaFile(plaPath);
    if (plaFile.is_open())
    {
        (void)(plaFile >> origin[0] >> origin[1] >> origin[2]);
    }
    return LoadSyntheticWldAndPla(planetName, dims, std::move(cells), origin, 1000.0f);
}

std::optional<std::uint32_t> PlanetWarManager::FindZoneAtPosition(const core::Vec3& pos) const noexcept
{
    for (const PlanetZoneNode& zone : zones_)
    {
        if (pos.x >= zone.boundsMin.x && pos.x <= zone.boundsMax.x &&
            pos.y >= zone.boundsMin.y && pos.y <= zone.boundsMax.y &&
            pos.z >= zone.boundsMin.z && pos.z <= zone.boundsMax.z)
        {
            return zone.zoneId;
        }
    }
    return std::nullopt;
}

PlanetStreamStepResult PlanetWarManager::StepStreaming(const core::Vec3& viewerPos, float preloadMargin)
{
    PlanetStreamStepResult res{};
    const auto activeOpt = FindZoneAtPosition(viewerPos);
    if (activeOpt.has_value())
    {
        activeZoneId_ = *activeOpt;
    }
    res.activeZoneId = activeZoneId_;

    const float margin = std::max(0.0f, preloadMargin);
    for (PlanetZoneNode& zone : zones_)
    {
        const bool withinBounds =
            (viewerPos.x >= zone.boundsMin.x - margin && viewerPos.x <= zone.boundsMax.x + margin &&
             viewerPos.y >= zone.boundsMin.y - margin && viewerPos.y <= zone.boundsMax.y + margin &&
             viewerPos.z >= zone.boundsMin.z - margin && viewerPos.z <= zone.boundsMax.z + margin);
        const bool isActiveOrNeighbor =
            (zone.zoneId == activeZoneId_) ||
            std::any_of(zones_.begin(), zones_.end(),
                        [&](const PlanetZoneNode& active)
                        {
                            return active.zoneId == activeZoneId_ &&
                                   std::find(active.neighborZoneIds.begin(), active.neighborZoneIds.end(),
                                             zone.zoneId) != active.neighborZoneIds.end();
                        });
        const bool shouldLoad = withinBounds || isActiveOrNeighbor;
        if (shouldLoad && !zone.loaded)
        {
            zone.loaded = true;
            res.newlyLoadedZones.push_back(zone.zoneId);
        }
        else if (!shouldLoad && zone.loaded)
        {
            zone.loaded = false;
            res.newlyUnloadedZones.push_back(zone.zoneId);
        }
    }
    return res;
}

std::size_t PlanetWarManager::LoadedZoneCount() const noexcept
{
    std::size_t count = 0u;
    for (const PlanetZoneNode& z : zones_)
    {
        if (z.loaded)
        {
            ++count;
        }
    }
    return count;
}
} // namespace synaptix::world
