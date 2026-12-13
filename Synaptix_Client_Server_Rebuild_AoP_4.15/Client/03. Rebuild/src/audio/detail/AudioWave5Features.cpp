#include "audio/detail/AudioInternal.h"

namespace synaptix::audio
{
const char* FootstepSurfaceName(FootstepSurface surface) noexcept
{
    switch (surface)
    {
    case FootstepSurface::Dirt: return "Dirt";
    case FootstepSurface::Stone: return "Stone";
    case FootstepSurface::Metal: return "Metal";
    case FootstepSurface::Water: return "Water";
    case FootstepSurface::Grass: return "Grass";
    default: return "Dirt";
    }
}

const char* EnvironmentZoneName(AudioEnvironmentZone zone) noexcept
{
    switch (zone)
    {
    case AudioEnvironmentZone::Outdoor: return "Outdoor";
    case AudioEnvironmentZone::Interior: return "Interior";
    case AudioEnvironmentZone::Dungeon: return "Dungeon";
    case AudioEnvironmentZone::CragMine: return "CragMine";
    default: return "Outdoor";
    }
}

FootstepSurface AudioEngine::ClassifyFootstepSurface(std::string_view materialOrTextureName, std::uint16_t mapIndex,
                                                     bool inWater, AudioEnvironmentZone envZone) noexcept
{
    if (inWater)
    {
        return FootstepSurface::Water;
    }
    if (!materialOrTextureName.empty())
    {
        if (detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "water") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "river") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "lake") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "pond") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "swamp") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "stream") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "puddle") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "sea"))
        {
            return FootstepSurface::Water;
        }
        if (detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "metal") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "steel") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "iron") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "grate") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "plate") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "ship") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "deck") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "bridge") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "platform") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "tech") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "accretia"))
        {
            return FootstepSurface::Metal;
        }
        if (detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "grass") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "moss") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "leaf") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "lawn") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "forest") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "meadow") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "turf") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "foliage") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "field"))
        {
            return FootstepSurface::Grass;
        }
        if (detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "stone") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "rock") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "brick") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "cobble") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "marble") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "tile") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "concrete") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "slate") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "cliff") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "cave") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "mine") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "dungeon") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "ruin"))
        {
            return FootstepSurface::Stone;
        }
        if (detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "dirt") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "soil") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "sand") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "mud") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "gravel") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "earth") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "dust") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "desert") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "sette") ||
            detail::ContainsAsciiCaseInsensitive(materialOrTextureName, "ground"))
        {
            return FootstepSurface::Dirt;
        }
    }

    if (envZone == AudioEnvironmentZone::CragMine || envZone == AudioEnvironmentZone::Dungeon)
    {
        return FootstepSurface::Stone;
    }
    if (envZone == AudioEnvironmentZone::Interior || mapIndex == 2u || mapIndex == 8u || mapIndex == 9u)
    {
        return FootstepSurface::Metal;
    }
    if (mapIndex == 0u || mapIndex == 1u || mapIndex == 3u || mapIndex == 4u)
    {
        return FootstepSurface::Grass;
    }
    return FootstepSurface::Dirt;
}

std::uint32_t AudioEngine::ResolveFootstepSoundId(FootstepSurface surface, bool running) const noexcept
{
    switch (surface)
    {
    case FootstepSurface::Stone: return running ? 277013u : 277003u;
    case FootstepSurface::Metal: return running ? 277014u : 277006u;
    case FootstepSurface::Water: return running ? 277078u : 277090u;
    case FootstepSurface::Grass: return running ? 277011u : 277009u;
    case FootstepSurface::Dirt:
    default: return running ? 277012u : 277000u;
    }
}

bool AudioEngine::PlaySurfaceFootstepSound(FootstepSurface surface, bool running, const core::Vec3& pos,
                                           const core::Vec3& listenerPos, float nowSec)
{
    lastFootstepSurface_ = surface;
    return Play3dSoundWithPriority(ResolveFootstepSoundId(surface, running), pos, listenerPos, nowSec, 0.25f,
                                   VoicePriority::Footstep);
}

bool AudioEngine::PlayFootstepForMaterial(std::string_view materialOrTextureName, bool running, bool inWater,
                                          const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec)
{
    const FootstepSurface surface = ClassifyFootstepSurface(materialOrTextureName, currentMapIndex_, inWater, envZone_);
    return PlaySurfaceFootstepSound(surface, running, pos, listenerPos, nowSec);
}

AudioStats AudioEngine::Stats() const noexcept
{
    AudioStats stats{};
    stats.activeVoices = static_cast<std::uint32_t>(activeVoices_.size());
    stats.voicesStolen = voicesStolen_;
    const std::size_t slashPos = currentBgmPath_.find_last_of("/\\");
    stats.bgmTrackName = (slashPos == std::string::npos) ? currentBgmPath_ : currentBgmPath_.substr(slashPos + 1u);
    stats.duckGain = ducking_.currentGain;
    stats.envZone = envZone_;
    stats.xaudioReady = IsXAudio2Active();
    stats.lastFootstepSurface = lastFootstepSurface_;
    stats.combatBgmState = combatBgm_.state;
    stats.combatIntensity = combatBgm_.intensity;
    stats.weatherType = weather_.type;
    stats.weatherGain = weather_.effectiveGain;
    return stats;
}
} // namespace synaptix::audio
