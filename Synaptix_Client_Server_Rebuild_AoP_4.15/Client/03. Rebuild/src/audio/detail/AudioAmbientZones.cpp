#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace synaptix::audio
{
void AudioEngine::SetWorldTimeOfDay(float hour24) noexcept
{
    if (!std::isfinite(hour24))
    {
        return;
    }
    float wrapped = std::fmod(hour24, 24.0f);
    if (wrapped < 0.0f)
    {
        wrapped += 24.0f;
    }
    worldHour24_ = wrapped;
}

bool AudioEngine::IsNightTime() const noexcept
{
    return worldHour24_ < 6.0f || worldHour24_ >= 18.0f;
}

float AudioEngine::AmbientDayBlend() const noexcept
{
    if (worldHour24_ >= 6.5f && worldHour24_ <= 17.5f)
    {
        return 1.0f;
    }
    if (worldHour24_ >= 5.5f && worldHour24_ < 6.5f)
    {
        return detail::Clamp01(worldHour24_ - 5.5f);
    }
    if (worldHour24_ > 17.5f && worldHour24_ <= 18.5f)
    {
        return detail::Clamp01(18.5f - worldHour24_);
    }
    return 0.0f;
}

bool AudioEngine::UpdateMapMusicZoneFromRecords(std::span<const MapMusicZoneDesc> zones)
{
    const MapMusicZoneDesc* matched = nullptr;
    for (const MapMusicZoneDesc& z : zones)
    {
        if (z.containsPlayer)
        {
            matched = &z;
            break;
        }
    }

    if (matched == nullptr)
    {
        SetEnvironmentZone(ClassifyEnvironmentZone(currentMapIndex_, false, {}));
        if (activeMusicZoneId_ == -1)
        {
            return false;
        }
        activeMusicZoneId_ = -1;
        if (inBattleBgm_)
        {
            return false;
        }
        const std::string fallbackPath = ResolveZoneBgmPath(currentMapIndex_, inTownBox_);
        if (fallbackPath != currentBgmPath_)
        {
            currentBgmPath_ = fallbackPath;
            bgmBlend_ = 0.0f;
            bgmFadeRate_ = 1.0f / 2.0f;
            if (backend_ != nullptr && !assetRoot_.empty() && EffectiveMusicGain() > 0.001f)
            {
                backend_->StartBgm(assetRoot_ / currentBgmPath_,
                                   EffectiveMusicGain() * bgmBlend_ * ducking_.currentGain);
            }
            return true;
        }
        return false;
    }

    SetEnvironmentZone(ClassifyEnvironmentZone(currentMapIndex_, matched->isInterior, matched->zoneName));
    const bool zoneChanged = (activeMusicZoneId_ != matched->musicId);
    activeMusicZoneId_ = matched->musicId;
    if (inBattleBgm_)
    {
        return false;
    }

    std::string nextPath;
    if (matched->musicId >= 0)
    {
        const auto bgmIt = bgms_.find(static_cast<std::uint32_t>(matched->musicId));
        if (bgmIt != bgms_.end() && (assetRoot_.empty() || AssetFileExists(bgmIt->second)))
        {
            nextPath = bgmIt->second;
        }
    }
    if (nextPath.empty())
    {
        if (matched->musicId <= 0)
        {
            nextPath = ResolveZoneBgmPath(currentMapIndex_, /*inTownBox*/ true);
        }
        else
        {
            const std::uint16_t zoneMapIdx = static_cast<std::uint16_t>(matched->musicId);
            nextPath = ResolveZoneBgmPath(zoneMapIdx, matched->isInterior);
        }
    }

    if (nextPath != currentBgmPath_)
    {
        currentBgmPath_ = nextPath;
        bgmBlend_ = 0.0f;
        bgmFadeRate_ = 1.0f / 2.0f; // Smooth 2.0s crossfade across MapHelper Music zone boundaries
        if (backend_ != nullptr && !assetRoot_.empty() && EffectiveMusicGain() > 0.001f)
        {
            backend_->StartBgm(assetRoot_ / currentBgmPath_, EffectiveMusicGain() * bgmBlend_ * ducking_.currentGain);
        }
        return true;
    }
    return zoneChanged;
}

std::vector<AmbientEmitter> AudioEngine::LoadAmbientEmittersFromEbpDescriptors(
    std::span<const EbpSoundSourceDesc> placements, std::span<const std::string> soundNames)
{
    std::vector<AmbientEmitter> out;
    out.reserve(placements.size());
    for (const EbpSoundSourceDesc& sp : placements)
    {
        if (sp.soundDefId >= soundNames.size() || soundNames[sp.soundDefId].empty())
        {
            continue;
        }
        const std::string normalizedPath = detail::NormalizeRelativeAssetPath(soundNames[sp.soundDefId]);
        if (normalizedPath.empty())
        {
            continue;
        }
        const std::uint32_t soundId = detail::HashAmbientPathId(normalizedPath);
        const bool isPeriodic = sp.eventTime > 0u;
        if (!waves_.contains(soundId))
        {
            RegisterWave(soundId, normalizedPath, !isPeriodic);
        }

        AmbientEmitter emitter{};
        emitter.soundId = soundId;
        emitter.position = core::Vec3{sp.pos[0], sp.pos[1], sp.pos[2]};
        emitter.radius = (sp.scale > 0.0f) ? sp.scale : 150.0f;
        emitter.loop = !isPeriodic;
        emitter.innerRadius = (sp.attn > 0.0f) ? sp.attn : 0.0f;
        emitter.isBox = (sp.flag & 1u) == 0u; // Native sub_8E5840: (flag & 1) != 0 -> sphere, else box
        emitter.boxHalfExtents =
            core::Vec3{std::abs(sp.boxScale[0]), std::abs(sp.boxScale[1]), std::abs(sp.boxScale[2])};
        emitter.boxAttn = detail::Clamp01(sp.boxAttn);
        emitter.boxRotX = sp.boxRotX;
        emitter.boxRotY = sp.boxRotY;
        emitter.eventIntervalSec = static_cast<float>(sp.eventTime);
        emitter.relativePath = normalizedPath;
        if ((sp.flag & 0x10u) != 0u)
        {
            emitter.timeOfDay = AmbientTimeOfDay::DayOnly;
        }
        else if ((sp.flag & 0x20u) != 0u)
        {
            emitter.timeOfDay = AmbientTimeOfDay::NightOnly;
        }
        else
        {
            emitter.timeOfDay = AmbientTimeOfDay::Always;
        }
        out.push_back(std::move(emitter));
    }
    return out;
}

float AudioEngine::ComputeAmbientEmitterAttenuation(const AmbientEmitter& emitter,
                                                    const core::Vec3& listenerPos) noexcept
{
    const float dx = listenerPos.x - emitter.position.x;
    const float dy = listenerPos.y - emitter.position.y;
    const float dz = listenerPos.z - emitter.position.z;

    if (!emitter.isBox)
    {
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        return detail::ComputeAmbientAttenuation(dist, emitter.radius, emitter.innerRadius);
    }

    // Native sub_902D70 oriented box attenuation: inverse-rotate listener delta into unit box [-1, 1]^3.
    const float cosY = std::cos(-emitter.boxRotY);
    const float sinY = std::sin(-emitter.boxRotY);
    const float rx = dx * cosY - dz * sinY;
    const float rz0 = dx * sinY + dz * cosY;

    const float cosX = std::cos(-emitter.boxRotX);
    const float sinX = std::sin(-emitter.boxRotX);
    const float ry = dy * cosX - rz0 * sinX;
    const float rz = dy * sinX + rz0 * cosX;

    const float fallbackHalf = (emitter.radius > 0.0f) ? emitter.radius : kAudioZeroGainDist;
    const float hx = (emitter.boxHalfExtents.x > 1e-4f) ? emitter.boxHalfExtents.x : fallbackHalf;
    const float hy = (emitter.boxHalfExtents.y > 1e-4f) ? emitter.boxHalfExtents.y : fallbackHalf;
    const float hz = (emitter.boxHalfExtents.z > 1e-4f) ? emitter.boxHalfExtents.z : fallbackHalf;

    const std::array<float, 3> local{rx / hx, ry / hy, rz / hz};
    for (const float c : local)
    {
        if (c > 1.0f || c < -1.0f)
        {
            return 0.0f;
        }
    }
    const float innerFrac = detail::Clamp01(emitter.boxAttn);
    if (innerFrac >= 0.9999f)
    {
        return 1.0f;
    }
    float atten = 1.0f;
    const float denom = 1.0f - innerFrac;
    for (const float c : local)
    {
        const float absC = std::abs(c);
        if (absC > innerFrac)
        {
            const float axisAtten = detail::Clamp01((1.0f - absC) / denom);
            atten = std::min(atten, axisAtten);
        }
    }
    return atten;
}

std::uint32_t AudioEngine::UpdateAmbientEmitters(std::span<const AmbientEmitter> emitters,
                                                 const core::Vec3& listenerPos, float nowSec)
{
    const float ambGain = EffectiveAmbientGain();
    if (ambGain <= 0.001f)
    {
        for (std::size_t i = 0; i < activeVoices_.size();)
        {
            if (activeVoices_[i].isAmbient)
            {
                if (backend_ != nullptr)
                {
                    (void)backend_->StopVoiceBySoundId(activeVoices_[i].soundId);
                }
                activeVoices_[i] = activeVoices_.back();
                activeVoices_.pop_back();
            }
            else
            {
                ++i;
            }
        }
        return 0u;
    }

    const float dayBlend = AmbientDayBlend();
    const AudioEnvironmentProfile envProfile = ActiveEnvironmentProfile();

    struct Candidate
    {
        const AmbientEmitter* emitter = nullptr;
        std::uint32_t resolvedId = 0;
        float dist = 0.0f;
        float atten = 0.0f;
    };

    std::unordered_map<std::uint32_t, Candidate> nearestById;
    nearestById.reserve(emitters.size());
    for (const AmbientEmitter& emitter : emitters)
    {
        float timeWeight = 1.0f;
        if (emitter.timeOfDay == AmbientTimeOfDay::DayOnly)
        {
            timeWeight = dayBlend;
        }
        else if (emitter.timeOfDay == AmbientTimeOfDay::NightOnly)
        {
            timeWeight = 1.0f - dayBlend;
        }
        if (timeWeight <= 0.001f)
        {
            continue;
        }
        const float atten = ComputeEnvironmentalAttenuation(emitter, listenerPos, envProfile) * timeWeight;
        if (atten <= 0.001f)
        {
            continue;
        }
        const float dx = emitter.position.x - listenerPos.x;
        const float dy = emitter.position.y - listenerPos.y;
        const float dz = emitter.position.z - listenerPos.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

        std::uint32_t resolvedId = emitter.soundId;
        if (!emitter.relativePath.empty())
        {
            const std::string normalizedPath = detail::NormalizeRelativeAssetPath(emitter.relativePath);
            if (resolvedId == 0u)
            {
                resolvedId = detail::HashAmbientPathId(normalizedPath);
            }
            if (!waves_.contains(resolvedId))
            {
                RegisterWave(resolvedId, normalizedPath, emitter.loop && emitter.eventIntervalSec <= 0.0f);
            }
        }

        const auto it = nearestById.find(resolvedId);
        if (it == nearestById.end() || dist < it->second.dist)
        {
            nearestById[resolvedId] = Candidate{&emitter, resolvedId, dist, atten};
        }
    }

    std::vector<Candidate> candidates;
    candidates.reserve(nearestById.size());
    for (const auto& [id, cand] : nearestById)
    {
        (void)id;
        candidates.push_back(cand);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) noexcept
              {
                  if (a.dist != b.dist)
                  {
                      return a.dist < b.dist;
                  }
                  return a.resolvedId < b.resolvedId;
              });

    // Stop previously active ambient voices that moved out of range.
    std::unordered_set<std::uint32_t> activeAmbientIds;
    for (std::size_t i = 0; i < activeVoices_.size();)
    {
        ActiveVoice& voice = activeVoices_[i];
        if (!voice.isAmbient)
        {
            ++i;
            continue;
        }
        const auto candIt = nearestById.find(voice.soundId);
        if (candIt == nearestById.end())
        {
            if (backend_ != nullptr)
            {
                (void)backend_->StopVoiceBySoundId(voice.soundId);
            }
            activeVoices_[i] = activeVoices_.back();
            activeVoices_.pop_back();
            continue;
        }
        const Candidate& cand = candIt->second;
        voice.distance = cand.dist;
        voice.gain = detail::Clamp01(cand.atten * ambGain);
        if (cand.emitter->eventIntervalSec <= 0.0f)
        {
            voice.remainingSec = 1.0f;
        }
        const float mixHeadroom =
            1.0f / std::sqrt(static_cast<float>(std::max<std::size_t>(1u, activeVoices_.size())));
        const float pan = ComputeStereoPan(listenerPos, listenerRight_, cand.emitter->position);
        lastStereoPan_ = pan;
        if (backend_ != nullptr && backend_->active)
        {
            backend_->UpdateVoiceMix(voice.soundId, detail::Clamp01(voice.gain * mixHeadroom), pan);
        }
        activeAmbientIds.insert(voice.soundId);
        ++i;
    }

    // Activate nearest in-range ambient emitters within polyphony cap.
    for (const Candidate& cand : candidates)
    {
        const AmbientEmitter& emitter = *cand.emitter;
        const std::uint32_t soundId = cand.resolvedId;
        if (activeAmbientIds.contains(soundId))
        {
            continue;
        }
        if (emitter.eventIntervalSec > 0.0f)
        {
            const auto lastIt = lastPlayedAtSec_.find(soundId);
            if (lastIt != lastPlayedAtSec_.end() && (nowSec - lastIt->second) < emitter.eventIntervalSec)
            {
                continue;
            }
        }
        if (activeVoices_.size() >= kMaxConcurrentVoices)
        {
            std::size_t victimIdx = activeVoices_.size();
            for (std::size_t i = 0; i < activeVoices_.size(); ++i)
            {
                const ActiveVoice& existing = activeVoices_[i];
                if (existing.priority > VoicePriority::Ambient || !existing.is3d || cand.dist >= existing.distance)
                {
                    continue;
                }
                if (victimIdx == activeVoices_.size() || existing.distance > activeVoices_[victimIdx].distance)
                {
                    victimIdx = i;
                }
            }
            if (victimIdx == activeVoices_.size())
            {
                ++voicesCulledByCap_;
                continue;
            }
            const std::uint32_t stolenSoundId = activeVoices_[victimIdx].soundId;
            if (activeVoices_[victimIdx].isAmbient)
            {
                activeAmbientIds.erase(stolenSoundId);
            }
            activeVoices_[victimIdx] = activeVoices_.back();
            activeVoices_.pop_back();
            if (backend_ != nullptr && backend_->active)
            {
                backend_->StealOldestVoice(stolenSoundId);
            }
            ++voicesStolen_;
        }

        TouchCache(soundId);
        lastPlayedAtSec_[soundId] = nowSec;
        const float gain = detail::Clamp01(cand.atten * ambGain);
        const float mixHeadroom =
            1.0f / std::sqrt(static_cast<float>(std::max<std::size_t>(1u, activeVoices_.size() + 1u)));
        const float submitGain = detail::Clamp01(gain * mixHeadroom);
        const float pan = ComputeStereoPan(listenerPos, listenerRight_, emitter.position);
        lastStereoPan_ = pan;
        const bool isPeriodicEvent = emitter.eventIntervalSec > 0.0f;
        const bool shouldLoop = !isPeriodicEvent && (emitter.loop || IsWaveLooping(soundId));
        if (ResolveAndCacheSample(soundId) && backend_ != nullptr && backend_->active)
        {
            if (const auto dit = backend_->decodedCache.find(soundId); dit != backend_->decodedCache.end())
            {
                backend_->SubmitSample(soundId, dit->second, submitGain, pan, shouldLoop, /*isAmbient*/ true,
                                       envProfile.lowPassCutoffHz, envProfile.lowPassOneOverQ);
            }
        }
        const float durationSec = isPeriodicEvent ? std::clamp(emitter.eventIntervalSec, 0.1f, 1.0f) : 1.0f;
        activeVoices_.push_back(ActiveVoice{soundId, gain, durationSec, true, false, shouldLoop, true, cand.dist,
                                            nowSec, VoicePriority::Ambient});
        activeAmbientIds.insert(soundId);
        lastTriggeredSoundId_ = soundId;
        ++voicesTriggered_;
    }

    return static_cast<std::uint32_t>(activeAmbientIds.size());
}
} // namespace synaptix::audio
