#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::world
{
inline constexpr std::uint32_t kMaxPlanetWarZones = 50u; // sub_8F98C0 (.c:779266) limit

struct PlanetZoneNode
{
    std::uint32_t zoneId = 0;
    std::string zoneName;
    std::array<std::int32_t, 3> gridCell{};
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
    bool loaded = false;
    bool seamlessEnabled = false;
    std::vector<std::uint32_t> neighborZoneIds;
};

struct PlanetStreamStepResult
{
    std::uint32_t activeZoneId = 0;
    std::vector<std::uint32_t> newlyLoadedZones;
    std::vector<std::uint32_t> newlyUnloadedZones;
};

// Seamless multi-zone PlanetWar / CPlanetLevel streaming manager
// (mirrors CPlanetLevel / CPlanetZoneNode sub_8F98C0, sub_8FCD50, sub_903AB0, sub_904250).
class PlanetWarManager
{
public:
    void Reset() noexcept;

    bool RegisterZone(const PlanetZoneNode& zone);
    [[nodiscard]] core::Result<void> LoadSyntheticWldAndPla(std::string_view planetName,
                                                            std::array<std::int32_t, 3> gridDims,
                                                            std::vector<std::uint8_t> cellZoneIds,
                                                            std::array<std::int32_t, 3> plaOrigin,
                                                            float cellSpanUnits = 1000.0f);
    [[nodiscard]] core::Result<void> LoadFromPlanetWarDir(const std::filesystem::path& planetRoot,
                                                          std::string_view planetName);

    [[nodiscard]] std::optional<std::uint32_t> FindZoneAtPosition(const core::Vec3& pos) const noexcept;
    [[nodiscard]] PlanetStreamStepResult StepStreaming(const core::Vec3& viewerPos, float preloadMargin = 150.0f);

    [[nodiscard]] const std::vector<PlanetZoneNode>& Zones() const noexcept { return zones_; }
    [[nodiscard]] std::size_t LoadedZoneCount() const noexcept;
    [[nodiscard]] std::uint32_t ActiveZoneId() const noexcept { return activeZoneId_; }
    [[nodiscard]] const std::array<std::int32_t, 3>& GridDims() const noexcept { return gridDims_; }
    [[nodiscard]] const std::array<std::int32_t, 3>& PlaOrigin() const noexcept { return plaOrigin_; }
    [[nodiscard]] const std::string& PlanetName() const noexcept { return planetName_; }

private:
    std::string planetName_;
    std::array<std::int32_t, 3> gridDims_{};
    std::array<std::int32_t, 3> plaOrigin_{};
    std::vector<std::uint8_t> cellZoneIds_;
    std::vector<PlanetZoneNode> zones_;
    std::uint32_t activeZoneId_ = 0;
};
} // namespace synaptix::world
