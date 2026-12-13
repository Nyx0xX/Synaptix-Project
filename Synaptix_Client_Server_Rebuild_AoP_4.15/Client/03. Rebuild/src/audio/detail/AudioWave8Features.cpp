#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <cmath>

namespace synaptix::audio
{
// EventSound.edf runtime sound cue registry & dispatch (sub_5DA900 .c:386240, sub_5DAA80 .c:288219).
void AudioEngine::RegisterEventSoundCue(const EventSoundCueEntry& entry)
{
    EventSoundCueEntry normalized = entry;
    normalized.volumeScale = std::clamp(normalized.volumeScale, 0.0f, 2.0f);
    if (!normalized.relativePath.empty())
    {
        normalized.relativePath = detail::NormalizeRelativeAssetPath(normalized.relativePath);
        if (normalized.soundId == 0u && !normalized.relativePath.empty())
        {
            normalized.soundId = detail::HashAmbientPathId(normalized.relativePath);
        }
        if (normalized.soundId != 0u && !waves_.contains(normalized.soundId))
        {
            RegisterWave(normalized.soundId, normalized.relativePath, false);
        }
    }
    eventSoundCues_[normalized.eventCode] = std::move(normalized);
}

void AudioEngine::LoadEventSoundCues(std::span<const EventSoundCueEntry> entries)
{
    eventSoundCues_.clear();
    eventSoundCues_.reserve(entries.size());
    for (const EventSoundCueEntry& e : entries)
    {
        RegisterEventSoundCue(e);
    }
}

void AudioEngine::ClearEventSoundCues() noexcept { eventSoundCues_.clear(); }

std::optional<EventSoundCueEntry> AudioEngine::FindEventSoundCue(std::uint32_t eventCode) const
{
    const auto it = eventSoundCues_.find(eventCode);
    if (it == eventSoundCues_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

bool AudioEngine::DispatchEventSoundCue(std::uint32_t eventCode, float nowSec, bool localFullVolume)
{
    const auto it = eventSoundCues_.find(eventCode);
    if (it == eventSoundCues_.end())
    {
        return false;
    }
    const EventSoundCueEntry& cue = it->second;
    if (cue.soundId == 0u || cue.volumeScale <= 0.001f)
    {
        return false;
    }

    // Native L288231..L288234: local/foreground cue plays 2D (sub_8A6580); remote/non-local attenuates 3D (sub_8A7670).
    bool played = false;
    if (!localFullVolume || cue.is3d)
    {
        played = Play3dSoundWithPriority(cue.soundId, listenerPos_, listenerPos_, nowSec, 0.85f, VoicePriority::Skill);
    }
    else
    {
        played = PlayUiSound(static_cast<UiSoundId>(cue.soundId), nowSec);
    }
    if (played && cue.duckBgm)
    {
        TriggerBgmDuck(AudioDuckReason::BossSms);
    }
    return played;
}

bool AudioEngine::DispatchEventSoundCue3d(std::uint32_t eventCode, const core::Vec3& pos,
                                          const core::Vec3& listenerPos, float nowSec)
{
    const auto it = eventSoundCues_.find(eventCode);
    if (it == eventSoundCues_.end())
    {
        return false;
    }
    const EventSoundCueEntry& cue = it->second;
    if (cue.soundId == 0u || cue.volumeScale <= 0.001f)
    {
        return false;
    }
    const bool played = Play3dSoundWithPriority(cue.soundId, pos, listenerPos, nowSec, 0.85f, VoicePriority::Skill);
    if (played && cue.duckBgm)
    {
        TriggerBgmDuck(AudioDuckReason::BossSms);
    }
    return played;
}

// RTMovie .cam cutscene sound cue hooks (sub_8BEF40 .c:738487, sub_8BE550 .c:737868, sub_8BD3D0 .c:737032).
void AudioEngine::LoadMovieSoundCues(std::span<const MovieSoundCue> cues)
{
    ClearMovieSoundCues();
    movieSoundCues_.reserve(cues.size());
    for (const MovieSoundCue& raw : cues)
    {
        MovieSoundCue cue = raw;
        cue.fired = false;
        // Native sub_8BEF40 L738492..L738493: default wav_dist to 200.0f when omitted/zero.
        if (!(cue.wavDist > 0.0f))
        {
            cue.wavDist = 200.0f;
        }
        if (!cue.wavPath.empty())
        {
            cue.wavPath = detail::NormalizeRelativeAssetPath(cue.wavPath);
            if (cue.soundId == 0u && !cue.wavPath.empty())
            {
                cue.soundId = detail::HashAmbientPathId(cue.wavPath);
            }
            if (cue.soundId != 0u && !waves_.contains(cue.soundId))
            {
                RegisterWave(cue.soundId, cue.wavPath, cue.loopWhileInRange);
            }
        }
        if (cue.soundId != 0u)
        {
            movieSoundCues_.push_back(std::move(cue));
        }
    }
    std::stable_sort(movieSoundCues_.begin(), movieSoundCues_.end(),
                     [](const MovieSoundCue& a, const MovieSoundCue& b) noexcept
                     { return a.triggerFrame < b.triggerFrame; });
}

void AudioEngine::ResetMovieSoundCues() noexcept
{
    if (backend_ != nullptr)
    {
        for (const auto& [soundId, isActive] : activeMovieLoopIds_)
        {
            if (isActive)
            {
                (void)backend_->StopVoiceBySoundId(soundId);
            }
        }
    }
    activeMovieLoopIds_.clear();
    for (MovieSoundCue& cue : movieSoundCues_)
    {
        cue.fired = false;
    }
}

void AudioEngine::ClearMovieSoundCues() noexcept
{
    ResetMovieSoundCues();
    movieSoundCues_.clear();
}

std::uint32_t AudioEngine::FiredMovieSoundCueCount() const noexcept
{
    std::uint32_t count = 0u;
    for (const MovieSoundCue& cue : movieSoundCues_)
    {
        if (cue.fired)
        {
            ++count;
        }
    }
    return count;
}

std::uint32_t AudioEngine::StepMovieSoundCues(float movieFrame30Fps, const core::Vec3& listenerPos, float nowSec)
{
    if (!std::isfinite(movieFrame30Fps) || movieSoundCues_.empty())
    {
        return 0u;
    }
    const float sfxGain = EffectiveSfxGain();
    std::uint32_t triggeredOrActive = 0u;

    for (MovieSoundCue& cue : movieSoundCues_)
    {
        if (movieFrame30Fps < cue.triggerFrame)
        {
            continue;
        }

        // Actor-attached continuous cutscene wav (sub_8BE550 L737868..L737896: start in wav_dist, stop outside).
        if (cue.loopWhileInRange)
        {
            const float dx = cue.position.x - listenerPos.x;
            const float dy = cue.position.y - listenerPos.y;
            const float dz = cue.position.z - listenerPos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float atten =
                cue.is3d ? detail::ComputeAmbientAttenuation(dist, cue.wavDist, cue.wavDist * 0.25f) : 1.0f;
            const float gain = detail::Clamp01(atten * sfxGain * screenFadeGain_);
            bool& loopActive = activeMovieLoopIds_[cue.soundId];

            if (gain > 0.001f)
            {
                const float pan = cue.is3d ? ComputeStereoPan(listenerPos, listenerRight_, cue.position) : 0.0f;
                if (!loopActive)
                {
                    loopActive = true;
                    cue.fired = true;
                    TouchCache(cue.soundId);
                    lastTriggeredSoundId_ = cue.soundId;
                    ++voicesTriggered_;
                    if (ResolveAndCacheSample(cue.soundId) && backend_ != nullptr && backend_->active)
                    {
                        if (const auto dit = backend_->decodedCache.find(cue.soundId);
                            dit != backend_->decodedCache.end())
                        {
                            backend_->SubmitSample(cue.soundId, dit->second, gain, pan, /*loop*/ true);
                        }
                    }
                }
                else if (backend_ != nullptr && backend_->active)
                {
                    backend_->UpdateVoiceMix(cue.soundId, gain, pan);
                }
                ++triggeredOrActive;
            }
            else if (loopActive)
            {
                loopActive = false;
                if (backend_ != nullptr)
                {
                    (void)backend_->StopVoiceBySoundId(cue.soundId);
                }
            }
            continue;
        }

        // One-shot *frame cutscene wav cue (sub_8BD3D0 L737032).
        if (cue.fired)
        {
            continue;
        }
        cue.fired = true;
        if (sfxGain <= 0.001f)
        {
            continue;
        }
        bool played = false;
        if (cue.is3d)
        {
            const float dx = cue.position.x - listenerPos.x;
            const float dy = cue.position.y - listenerPos.y;
            const float dz = cue.position.z - listenerPos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist < cue.wavDist)
            {
                played = Play3dSoundWithPriority(cue.soundId, cue.position, listenerPos, nowSec, 1.0f,
                                                 VoicePriority::Critical);
            }
        }
        else
        {
            played = PlayUiSound(static_cast<UiSoundId>(cue.soundId), nowSec);
        }
        if (played)
        {
            ++triggeredOrActive;
        }
    }
    return triggeredOrActive;
}

std::uint32_t AudioEngine::StepMovieSoundCuesAtTime(float movieTimeSec, const core::Vec3& listenerPos, float nowSec)
{
    // Native sub_8BE550 L737904: RTMovie timeline runs at 30.0 FPS.
    return StepMovieSoundCues(movieTimeSec * 30.0f, listenerPos, nowSec);
}
} // namespace synaptix::audio
