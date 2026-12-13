#pragma once

#include "assets/MiscAssets.h"
#include "core/MathTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Deterministic timeline evaluators for native RF Online 4.15 .SPT particle and magic-track scripts
// (sub_8C3B10 / sub_8C73D0 / sub_8C8540). Pure CPU math with zero platform dependencies.
namespace synaptix::assets
{
struct ParticleTimelineSample
{
    bool active = false;
    float localTime = 0.0f;
    float normalizedLife = 0.0f;
    float scale = 1.0f;
    float alpha = 1.0f;                      // [0.0f, 1.0f]
    std::array<float, 3> color{1.0f, 1.0f, 1.0f}; // [0.0f, 1.0f] RGB
    float zRotDeg = 0.0f;
    float yRotDeg = 0.0f;
    core::Vec3 localOffset{};
};

// Deterministically evaluates a parsed [Particle] .spt timeline at `elapsedSec` for `(particleIndex, seed)`.
[[nodiscard]] ParticleTimelineSample EvaluateParticleSpt(const ParticleScript& script, float elapsedSec,
                                                         std::uint32_t particleIndex = 0u,
                                                         std::uint32_t seed = 0u) noexcept;

struct MagicTrackActiveSpawn
{
    std::size_t spawnIndex = 0;
    std::uint32_t entityId = 0;
    float ageSec = 0.0f;
    core::Vec3 position{};
    float scale = 1.0f;
    std::array<float, 3> color{1.0f, 1.0f, 1.0f}; // [0.0f, 1.0f] RGB
    float alpha = 1.0f;                           // [0.0f, 1.0f]
    float yAngleDeg = 0.0f;
    bool dynamicLight = false;
};

struct MagicTrackTimelineSample
{
    bool quakeActive = false;
    float quakeIntensity = 0.0f;
    std::vector<MagicTrackActiveSpawn> activeSpawns;
};

// Deterministically evaluates a parsed [MagicTrack] .spt timeline at `elapsedSec`.
// Spawns without an explicit fade-out duration stay active for `defaultDurationSec`.
[[nodiscard]] MagicTrackTimelineSample EvaluateMagicTrackSpt(const MagicTrackScript& script, float elapsedSec,
                                                             float defaultDurationSec = 1.0f);

// Collects indices into `script.spawns` triggered while advancing `(prevElapsedSec, currElapsedSec]`.
// When `prevElapsedSec < 0.0f`, spawns at `time == 0.0f` are also triggered if `currElapsedSec >= 0.0f`.
void CollectMagicTrackSpawnEvents(const MagicTrackScript& script, float prevElapsedSec, float currElapsedSec,
                                  std::vector<std::size_t>& outSpawnIndices);
} // namespace synaptix::assets
