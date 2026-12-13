#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <cmath>

namespace synaptix::audio
{
const char* WeatherAudioTypeName(WeatherAudioType type) noexcept
{
    switch (type)
    {
    case WeatherAudioType::Rain: return "Rain";
    case WeatherAudioType::Snow: return "Snow";
    case WeatherAudioType::Wind: return "Wind";
    case WeatherAudioType::Ash: return "Ash";
    case WeatherAudioType::Clear:
    default: return "Clear";
    }
}

void AudioEngine::SetCombatBgmConfig(const CombatBgmConfig& config) noexcept
{
    combatBgmConfig_.engageCrossfadeSec = std::clamp(config.engageCrossfadeSec, 0.02f, 5.0f);
    combatBgmConfig_.outOfCombatCooldownSec = std::clamp(config.outOfCombatCooldownSec, 0.5f, 120.0f);
    combatBgmConfig_.returnCrossfadeSec = std::clamp(config.returnCrossfadeSec, 0.1f, 15.0f);
    combatBgmConfig_.intensityDecayPerSec = std::clamp(config.intensityDecayPerSec, 0.01f, 2.0f);
    combatBgmConfig_.aggroTriggerThreshold = std::clamp(config.aggroTriggerThreshold, 0.05f, 1.0f);
}

void AudioEngine::NotifyCombatIntensity(float intensityDelta, std::uint32_t nearbyHostiles)
{
    if (!std::isfinite(intensityDelta) || intensityDelta <= 0.0f)
    {
        return;
    }
    combatBgm_.intensity = detail::Clamp01(combatBgm_.intensity + intensityDelta);
    combatBgm_.nearbyHostiles = (std::max)(combatBgm_.nearbyHostiles, nearbyHostiles);

    if (combatBgm_.intensity < combatBgmConfig_.aggroTriggerThreshold && !inBattleBgm_)
    {
        return;
    }

    battleHoldRemainingSec_ = combatBgmConfig_.outOfCombatCooldownSec;
    combatBgm_.cooldownRemainingSec = combatBgmConfig_.outOfCombatCooldownSec;
    if (!inBattleBgm_)
    {
        inBattleBgm_ = true;
        currentBgmPath_ = ResolveBattleBgmPath();
        bgmBlend_ = 0.0f;
        bgmFadeRate_ = 1.0f / (std::max)(0.02f, combatBgmConfig_.engageCrossfadeSec);
        combatBgm_.state = CombatBgmState::Engaging;
        combatBgm_.battleCrossfade = 0.0f;
        if (backend_ != nullptr && !assetRoot_.empty() && EffectiveMusicGain() > 0.001f)
        {
            backend_->StartBgm(assetRoot_ / currentBgmPath_, EffectiveMusicGain() * bgmBlend_ * ducking_.currentGain);
        }
    }
    else
    {
        combatBgm_.state = (bgmBlend_ < 0.999f) ? CombatBgmState::Engaging : CombatBgmState::Active;
        combatBgm_.battleCrossfade = bgmBlend_;
    }
}

void AudioEngine::ExitCombatSmoothly(float overrideCooldownSec) noexcept
{
    if (!inBattleBgm_)
    {
        combatBgm_.intensity = 0.0f;
        combatBgm_.nearbyHostiles = 0u;
        combatBgm_.state = CombatBgmState::Calm;
        return;
    }
    const float clamped = (std::max)(0.0f, overrideCooldownSec);
    battleHoldRemainingSec_ = (std::min)(battleHoldRemainingSec_, clamped);
    combatBgm_.cooldownRemainingSec = battleHoldRemainingSec_;
    combatBgm_.nearbyHostiles = 0u;
    combatBgm_.state = CombatBgmState::CoolingDown;
}

void AudioEngine::StepCombatBgm(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    if (inBattleBgm_)
    {
        battleHoldRemainingSec_ = (std::max)(0.0f, battleHoldRemainingSec_ - dtSeconds);
        combatBgm_.cooldownRemainingSec = battleHoldRemainingSec_;
        if (battleHoldRemainingSec_ <= 0.0f)
        {
            inBattleBgm_ = false;
            combatBgm_.state = CombatBgmState::Calm;
            combatBgm_.intensity = 0.0f;
            combatBgm_.cooldownRemainingSec = 0.0f;
            combatBgm_.battleCrossfade = 0.0f;
            combatBgm_.nearbyHostiles = 0u;
            SetZoneBgm(currentMapIndex_, inTownBox_);
            bgmFadeRate_ = 1.0f / (std::max)(0.1f, combatBgmConfig_.returnCrossfadeSec);
        }
        else
        {
            combatBgm_.intensity = (std::max)(0.10f, combatBgm_.intensity - combatBgmConfig_.intensityDecayPerSec * dtSeconds);
            combatBgm_.battleCrossfade = bgmBlend_;
            if (bgmBlend_ < 0.999f)
            {
                combatBgm_.state = CombatBgmState::Engaging;
            }
            else if (battleHoldRemainingSec_ < combatBgmConfig_.outOfCombatCooldownSec * 0.65f)
            {
                combatBgm_.state = CombatBgmState::CoolingDown;
            }
            else
            {
                combatBgm_.state = CombatBgmState::Active;
            }
        }
    }
    else
    {
        combatBgm_.state = CombatBgmState::Calm;
        combatBgm_.battleCrossfade = 0.0f;
        combatBgm_.cooldownRemainingSec = 0.0f;
        combatBgm_.nearbyHostiles = 0u;
        if (combatBgm_.intensity > 0.0f)
        {
            combatBgm_.intensity =
                (std::max)(0.0f, combatBgm_.intensity - combatBgmConfig_.intensityDecayPerSec * dtSeconds);
        }
    }
}

std::uint32_t AudioEngine::ResolveWeatherWaveId(WeatherAudioType type) noexcept
{
    switch (type)
    {
    case WeatherAudioType::Rain: return 0x7F700001u;
    case WeatherAudioType::Snow: return 0x7F700002u;
    case WeatherAudioType::Wind: return 0x7F700003u;
    case WeatherAudioType::Ash: return 0x7F700004u;
    case WeatherAudioType::Clear:
    default: return 0u;
    }
}

float AudioEngine::WeatherZoneMultiplier(WeatherAudioType type, AudioEnvironmentZone zone) noexcept
{
    if (type == WeatherAudioType::Clear)
    {
        return 0.0f;
    }
    switch (zone)
    {
    case AudioEnvironmentZone::Outdoor: return 1.0f;
    case AudioEnvironmentZone::Interior: return 0.28f;
    case AudioEnvironmentZone::Dungeon: return 0.08f;
    case AudioEnvironmentZone::CragMine: return (type == WeatherAudioType::Ash) ? 0.20f : 0.0f;
    default: return 1.0f;
    }
}

void AudioEngine::SetWeatherAudio(WeatherAudioType type, float intensity, float rampSec) noexcept
{
    const float clampedIntensity = (type == WeatherAudioType::Clear) ? 0.0f : detail::Clamp01(intensity);
    const float clampedRamp = (std::max)(0.05f, rampSec);
    weather_.rampRatePerSec = (std::max)(0.1f, 1.0f / clampedRamp);

    if (type == WeatherAudioType::Clear)
    {
        weather_.targetIntensity = 0.0f;
        if (weather_.currentIntensity <= 0.001f)
        {
            weather_.type = WeatherAudioType::Clear;
            weather_.effectiveGain = 0.0f;
            weather_.playing = false;
        }
        return;
    }

    if (type != weather_.type)
    {
        if (weather_.activeWaveId != 0u && backend_ != nullptr)
        {
            (void)backend_->StopVoiceBySoundId(weather_.activeWaveId);
        }
        weather_.activeWaveId = 0u;
        weather_.playing = false;
        weather_.currentIntensity = 0.0f;
        weather_.type = type;
    }
    weather_.targetIntensity = clampedIntensity;
}

void AudioEngine::StepWeatherAmbient(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }

    if (weather_.currentIntensity < weather_.targetIntensity)
    {
        weather_.currentIntensity =
            (std::min)(weather_.targetIntensity, weather_.currentIntensity + weather_.rampRatePerSec * dtSeconds);
    }
    else if (weather_.currentIntensity > weather_.targetIntensity)
    {
        weather_.currentIntensity =
            (std::max)(weather_.targetIntensity, weather_.currentIntensity - weather_.rampRatePerSec * dtSeconds);
    }
    if (weather_.targetIntensity <= 0.001f && weather_.currentIntensity <= 0.001f)
    {
        weather_.type = WeatherAudioType::Clear;
    }

    const float zoneMult = WeatherZoneMultiplier(weather_.type, envZone_);
    const float ambGain = EffectiveAmbientGain();
    weather_.effectiveGain = detail::Clamp01(weather_.currentIntensity * ambGain * zoneMult * screenFadeGain_);

    const std::uint32_t desiredWaveId = ResolveWeatherWaveId(weather_.type);
    if (desiredWaveId == 0u || weather_.effectiveGain <= 0.001f)
    {
        if (weather_.activeWaveId != 0u && backend_ != nullptr)
        {
            (void)backend_->StopVoiceBySoundId(weather_.activeWaveId);
        }
        weather_.activeWaveId = 0u;
        weather_.playing = false;
        return;
    }

    if (weather_.activeWaveId != desiredWaveId)
    {
        if (weather_.activeWaveId != 0u && backend_ != nullptr)
        {
            (void)backend_->StopVoiceBySoundId(weather_.activeWaveId);
        }
        weather_.activeWaveId = desiredWaveId;
        if (ResolveAndCacheSample(desiredWaveId) && backend_ != nullptr && backend_->active)
        {
            if (const auto dit = backend_->decodedCache.find(desiredWaveId); dit != backend_->decodedCache.end())
            {
                const AudioEnvironmentProfile envProfile = ActiveEnvironmentProfile();
                backend_->SubmitSample(desiredWaveId, dit->second, weather_.effectiveGain, 0.0f, /*loop*/ true,
                                       /*isAmbient*/ true, envProfile.lowPassCutoffHz, envProfile.lowPassOneOverQ);
            }
        }
    }
    else if (backend_ != nullptr && backend_->active)
    {
        backend_->UpdateVoiceMix(weather_.activeWaveId, weather_.effectiveGain, 0.0f);
    }
    weather_.playing = true;
}
} // namespace synaptix::audio
