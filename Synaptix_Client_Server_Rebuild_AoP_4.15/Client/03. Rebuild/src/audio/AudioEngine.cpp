#include "audio/detail/AudioInternal.h"

#include "core/EngineConfig.h"

#include <algorithm>
#include <cmath>

namespace synaptix::audio
{
AudioEngine::AudioEngine(std::filesystem::path assetRoot) noexcept
    : assetRoot_(std::move(assetRoot)), backend_(std::make_unique<XAudio2Backend>())
{
    activeVoices_.reserve(kMaxConcurrentVoices);
    backend_->Initialize();
    if (!assetRoot_.empty())
    {
        try
        {
            (void)LoadInstallSoundLists();
        }
        catch (...)
        {
        }
    }
}

AudioEngine::~AudioEngine() = default;

bool AudioEngine::IsXAudio2Active() const noexcept { return backend_ != nullptr && backend_->active; }

std::uint32_t AudioEngine::MasteringChannels() const noexcept
{
    return (backend_ != nullptr) ? backend_->masteringChannels : 2u;
}

bool AudioEngine::IsBgmVoicePlaying() const noexcept { return backend_ != nullptr && backend_->bgmPlaying; }

std::uint32_t AudioEngine::DecodedBgmBytes() const noexcept
{
    return (backend_ != nullptr) ? static_cast<std::uint32_t>(backend_->bgmPcm.pcm.size()) : 0u;
}

void AudioEngine::SetListenerPose(const core::Vec3& pos, const core::Vec3& right) noexcept
{
    listenerPos_ = pos;
    listenerRight_ = right;
}

float AudioEngine::ComputeStereoPan(const core::Vec3& listenerPos, const core::Vec3& listenerRight,
                                    const core::Vec3& soundPos) noexcept
{
    const float dx = soundPos.x - listenerPos.x;
    const float dy = soundPos.y - listenerPos.y;
    const float dz = soundPos.z - listenerPos.z;
    const float lenSq = dx * dx + dy * dy + dz * dz;
    if (lenSq <= 1e-6f)
    {
        return 0.0f;
    }
    const float invLen = 1.0f / std::sqrt(lenSq);
    const float rLenSq = listenerRight.x * listenerRight.x + listenerRight.y * listenerRight.y +
                         listenerRight.z * listenerRight.z;
    if (rLenSq <= 1e-6f)
    {
        return 0.0f;
    }
    const float invRLen = 1.0f / std::sqrt(rLenSq);
    const float dot =
        (dx * listenerRight.x + dy * listenerRight.y + dz * listenerRight.z) * (invLen * invRLen);
    return std::clamp(dot, -1.0f, 1.0f);
}

void AudioEngine::SetAssetRoot(std::filesystem::path root)
{
    assetRoot_ = std::move(root);
    discoveredBgms_.clear();
    if (!assetRoot_.empty())
    {
        std::error_code ec;
        const bool hasWaveList = std::filesystem::exists(assetRoot_ / "Snd" / "waveList.spt", ec);
        ec.clear();
        const bool hasBgmList = std::filesystem::exists(assetRoot_ / "Snd" / "BGMList.spt", ec);
        ec.clear();
        const bool hasBgmDir = std::filesystem::is_directory(assetRoot_ / "Snd" / "BGM", ec);
        if (hasWaveList || hasBgmList || hasBgmDir)
        {
            (void)LoadInstallSoundLists();
        }
    }
}

void AudioEngine::SetMuted(bool muted) noexcept
{
    muted_ = muted;
    RefreshLiveBgmVolume();
    if (EffectiveAmbientGain() <= 0.001f && backend_ != nullptr && backend_->active)
    {
        for (const ActiveVoice& v : activeVoices_)
        {
            if (v.isAmbient)
            {
                backend_->UpdateVoiceMix(v.soundId, 0.0f, 0.0f);
            }
        }
    }
}

void AudioEngine::SetMusicMuted(bool muted) noexcept
{
    musicMuted_ = muted;
    RefreshLiveBgmVolume();
}

void AudioEngine::SetSfxMuted(bool muted) noexcept { sfxMuted_ = muted; }

void AudioEngine::SetAmbientMuted(bool muted) noexcept
{
    ambientMuted_ = muted;
    if (EffectiveAmbientGain() <= 0.001f && backend_ != nullptr && backend_->active)
    {
        for (const ActiveVoice& v : activeVoices_)
        {
            if (v.isAmbient)
            {
                backend_->UpdateVoiceMix(v.soundId, 0.0f, 0.0f);
            }
        }
    }
}

void AudioEngine::SetMasterVolume(float vol) noexcept
{
    masterVol_ = detail::Clamp01(vol);
    RefreshLiveBgmVolume();
}

void AudioEngine::SetMusicVolume(float vol) noexcept
{
    musicVol_ = detail::Clamp01(vol);
    RefreshLiveBgmVolume();
}

void AudioEngine::SetSfxVolume(float vol) noexcept { sfxVol_ = detail::Clamp01(vol); }

void AudioEngine::SetAmbientVolume(float vol) noexcept
{
    ambientVol_ = detail::Clamp01(vol);
    if (backend_ != nullptr && backend_->active)
    {
        const float ambGain = EffectiveAmbientGain();
        for (const ActiveVoice& v : activeVoices_)
        {
            if (v.isAmbient)
            {
                backend_->UpdateVoiceMix(v.soundId, detail::Clamp01(ambGain), 0.0f);
            }
        }
    }
}

float AudioEngine::EffectiveMusicGain() const noexcept
{
    if (muted_ || musicMuted_ || !deviceAvailable_)
    {
        return 0.0f;
    }
    return detail::Clamp01(masterVol_ * musicVol_);
}

float AudioEngine::EffectiveSfxGain() const noexcept
{
    if (muted_ || sfxMuted_ || !deviceAvailable_)
    {
        return 0.0f;
    }
    return detail::Clamp01(masterVol_ * sfxVol_);
}

float AudioEngine::EffectiveAmbientGain() const noexcept
{
    if (muted_ || ambientMuted_ || !deviceAvailable_)
    {
        return 0.0f;
    }
    return detail::Clamp01(masterVol_ * ambientVol_);
}

void AudioEngine::ApplyEngineConfig(const core::EngineConfig& config) noexcept
{
    SetMusicVolume(static_cast<float>(config.musicVolume));
    SetSfxVolume(static_cast<float>(config.soundVolume));
    SetAmbientVolume(static_cast<float>(config.ambientVolume));
    SetMusicMuted(!config.musicEnabled);
    SetSfxMuted(!config.soundEnabled);
    SetAmbientMuted(!config.soundEnabled);
}

void AudioEngine::ExportAudioConfig(core::EngineConfig& outConfig) const noexcept
{
    outConfig.musicEnabled = !musicMuted_;
    outConfig.soundEnabled = !sfxMuted_;
    outConfig.musicVolume = static_cast<double>(musicVol_);
    outConfig.soundVolume = static_cast<double>(sfxVol_);
    outConfig.ambientVolume = static_cast<double>(ambientVol_);
}

void AudioEngine::TouchCache(std::uint32_t id)
{
    const auto it = std::find(lruCache_.begin(), lruCache_.end(), id);
    if (it != lruCache_.end())
    {
        lruCache_.erase(it);
    }
    else if (lruCache_.size() >= kMaxSampleCacheEntries)
    {
        const std::uint32_t evicted = lruCache_.front();
        lruCache_.pop_front();
        if (backend_ != nullptr)
        {
            (void)backend_->StopVoiceBySoundId(evicted);
            backend_->decodedCache.erase(evicted);
        }
    }
    lruCache_.push_back(id);
}

bool AudioEngine::ResolveAndCacheSample(std::uint32_t id)
{
    const auto it = waves_.find(id);
    if (it == waves_.end())
    {
        return false;
    }
    if (!it->second.existsOnDisk && !assetRoot_.empty())
    {
        std::error_code ec;
        const std::filesystem::path full = assetRoot_ / it->second.path;
        it->second.existsOnDisk = std::filesystem::exists(full, ec);
        if (it->second.existsOnDisk && backend_ != nullptr && !backend_->decodedCache.contains(id))
        {
            if (auto decoded = detail::DecodeWavFile(full); decoded)
            {
                backend_->decodedCache.emplace(id, std::move(*decoded));
            }
        }
    }
    TouchCache(id);
    return assetRoot_.empty() || it->second.existsOnDisk;
}

void AudioEngine::PlayTitleBgm()
{
    inBattleBgm_ = false;
    activeMusicZoneId_ = -1;
    battleHoldRemainingSec_ = 0.0f;
    combatBgm_ = CombatBgmStatus{};
    currentBgmPath_ = ResolveTitleBgmPath();
    targetBgmPath_.clear();
    bgmBlend_ = 1.0f;
    bgmFadeRate_ = 0.0f;
    if (backend_ != nullptr && !assetRoot_.empty() && EffectiveMusicGain() > 0.001f)
    {
        backend_->StartBgm(assetRoot_ / currentBgmPath_, EffectiveMusicGain() * ducking_.currentGain);
    }
}

void AudioEngine::SetZoneBgm(std::uint16_t mapIndex, bool inTownBox)
{
    currentMapIndex_ = mapIndex;
    inTownBox_ = inTownBox;
    if (activeMusicZoneId_ == -1)
    {
        SetEnvironmentZone(ClassifyEnvironmentZone(mapIndex, false, {}));
    }
    if (inBattleBgm_)
    {
        return;
    }
    const std::string nextPath = ResolveZoneBgmPath(mapIndex, inTownBox);
    if (nextPath != currentBgmPath_)
    {
        currentBgmPath_ = nextPath;
        bgmBlend_ = 0.0f;
        bgmFadeRate_ = 1.0f / 1.5f;
        if (backend_ != nullptr && !assetRoot_.empty() && EffectiveMusicGain() > 0.001f)
        {
            backend_->StartBgm(assetRoot_ / currentBgmPath_, EffectiveMusicGain() * bgmBlend_ * ducking_.currentGain);
        }
    }
}

void AudioEngine::NotifyCombatAction()
{
    NotifyCombatIntensity(0.55f, 1u);
}

float AudioEngine::ComputeSpatialAttenuation(const core::Vec3& emitter, const core::Vec3& listener) noexcept
{
    const float dx = emitter.x - listener.x;
    const float dy = emitter.y - listener.y;
    const float dz = emitter.z - listener.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist <= kAudioFullGainDist)
    {
        return 1.0f;
    }
    if (!(dist < kAudioZeroGainDist))
    {
        return 0.0f;
    }
    const float invDistRatio = kAudioFullGainDist / dist;
    const float invSquare = invDistRatio * invDistRatio;
    const float t = (dist - kAudioFullGainDist) / (kAudioZeroGainDist - kAudioFullGainDist);
    const float smoothWindow = 1.0f - t * t;
    return detail::Clamp01(invSquare * smoothWindow * smoothWindow);
}

bool AudioEngine::PlayUiSound(UiSoundId id, float nowSec)
{
    const std::uint32_t rawId = static_cast<std::uint32_t>(id);
    const float sfxGain = EffectiveSfxGain();
    if (sfxGain <= 0.001f)
    {
        return false;
    }
    const auto lastIt = lastPlayedAtSec_.find(rawId);
    if (lastIt != lastPlayedAtSec_.end() && (nowSec - lastIt->second) < 0.05f)
    {
        ++voicesCulledByDuplicate_;
        return false;
    }
    if (activeVoices_.size() >= kMaxConcurrentVoices)
    {
        std::size_t victimIdx = activeVoices_.size();
        for (std::size_t i = 0; i < activeVoices_.size(); ++i)
        {
            const ActiveVoice& candidate = activeVoices_[i];
            if (candidate.priority >= VoicePriority::Critical)
            {
                continue;
            }
            if (victimIdx == activeVoices_.size())
            {
                victimIdx = i;
                continue;
            }
            const ActiveVoice& best = activeVoices_[victimIdx];
            const bool lowerPrio = candidate.priority < best.priority;
            const bool samePrio = candidate.priority == best.priority;
            const bool quieter = candidate.gain < (best.gain - 1e-4f);
            const bool sameGain = std::abs(candidate.gain - best.gain) <= 1e-4f;
            const bool farther = candidate.distance > (best.distance + 1e-3f);
            const bool sameDist = std::abs(candidate.distance - best.distance) <= 1e-3f;
            const bool older = candidate.startedAtSec < best.startedAtSec;
            if (lowerPrio || (samePrio && (quieter || (sameGain && (farther || (sameDist && older))))))
            {
                victimIdx = i;
            }
        }
        if (victimIdx == activeVoices_.size())
        {
            ++voicesCulledByCap_;
            return false;
        }
        const std::uint32_t stolenSoundId = activeVoices_[victimIdx].soundId;
        activeVoices_[victimIdx] = activeVoices_.back();
        activeVoices_.pop_back();
        if (backend_ != nullptr && backend_->active)
        {
            backend_->StealOldestVoice(stolenSoundId);
        }
        ++voicesStolen_;
    }
    TouchCache(rawId);
    lastPlayedAtSec_[rawId] = nowSec;
    lastStereoPan_ = 0.0f;
    const bool waveLoop = IsWaveLooping(rawId);
    if (ResolveAndCacheSample(rawId) && backend_ != nullptr && backend_->active)
    {
        if (const auto dit = backend_->decodedCache.find(rawId); dit != backend_->decodedCache.end())
        {
            backend_->SubmitSample(rawId, dit->second, sfxGain, 0.0f, waveLoop);
        }
    }
    activeVoices_.push_back(
        ActiveVoice{rawId, sfxGain, 0.25f, false, true, waveLoop, false, 0.0f, nowSec, VoicePriority::Critical});
    lastTriggeredSoundId_ = rawId;
    ++voicesTriggered_;
    return true;
}

bool AudioEngine::Play3dSound(std::uint32_t soundId, const core::Vec3& emitterPos, const core::Vec3& listenerPos,
                              float nowSec, float durationSec, bool highPriority)
{
    return Play3dSoundWithPriority(soundId, emitterPos, listenerPos, nowSec, durationSec,
                                   highPriority ? VoicePriority::Critical : VoicePriority::Combat);
}

bool AudioEngine::Play3dSoundWithPriority(std::uint32_t soundId, const core::Vec3& emitterPos,
                                          const core::Vec3& listenerPos, float nowSec, float durationSec,
                                          VoicePriority priority)
{
    const float sfxGain = EffectiveSfxGain();
    if (sfxGain <= 0.001f)
    {
        return false;
    }
    const float dx = emitterPos.x - listenerPos.x;
    const float dy = emitterPos.y - listenerPos.y;
    const float dz = emitterPos.z - listenerPos.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float atten = ComputeSpatialAttenuation(emitterPos, listenerPos);
    if (atten <= 0.001f)
    {
        ++voicesCulledByDistance_;
        return false;
    }
    const auto lastIt = lastPlayedAtSec_.find(soundId);
    if (lastIt != lastPlayedAtSec_.end() && (nowSec - lastIt->second) < kDuplicateSuppressSec)
    {
        ++voicesCulledByDuplicate_;
        return false;
    }
    const float gain = detail::Clamp01(atten * sfxGain);
    if (activeVoices_.size() >= kMaxConcurrentVoices)
    {
        std::size_t victimIdx = activeVoices_.size();
        for (std::size_t i = 0; i < activeVoices_.size(); ++i)
        {
            const ActiveVoice& candidate = activeVoices_[i];
            const bool strictlyLowerPriority = candidate.priority < priority;
            const bool samePriorityStealable =
                (candidate.priority == priority) && (priority < VoicePriority::Critical) && candidate.is3d &&
                (dist < candidate.distance || gain > candidate.gain + 1e-4f);
            if (!strictlyLowerPriority && !samePriorityStealable)
            {
                continue;
            }
            if (victimIdx == activeVoices_.size())
            {
                victimIdx = i;
                continue;
            }
            const ActiveVoice& best = activeVoices_[victimIdx];
            const bool lowerPrio = candidate.priority < best.priority;
            const bool samePrio = candidate.priority == best.priority;
            const bool quieter = candidate.gain < (best.gain - 1e-4f);
            const bool sameGain = std::abs(candidate.gain - best.gain) <= 1e-4f;
            const bool farther = candidate.distance > (best.distance + 1e-3f);
            const bool sameDist = std::abs(candidate.distance - best.distance) <= 1e-3f;
            const bool older = candidate.startedAtSec < best.startedAtSec;
            if (lowerPrio || (samePrio && (quieter || (sameGain && (farther || (sameDist && older))))))
            {
                victimIdx = i;
            }
        }
        if (victimIdx == activeVoices_.size())
        {
            ++voicesCulledByCap_;
            return false;
        }
        const std::uint32_t stolenSoundId = activeVoices_[victimIdx].soundId;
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
    const float mixHeadroom =
        1.0f / std::sqrt(static_cast<float>(std::max<std::size_t>(1u, activeVoices_.size() + 1u)));
    const float submitGain = detail::Clamp01(gain * mixHeadroom);
    lastStereoPan_ = ComputeStereoPan(listenerPos, listenerRight_, emitterPos);
    const bool waveLoop = IsWaveLooping(soundId);
    if (ResolveAndCacheSample(soundId) && backend_ != nullptr && backend_->active)
    {
        if (const auto dit = backend_->decodedCache.find(soundId); dit != backend_->decodedCache.end())
        {
            backend_->SubmitSample(soundId, dit->second, submitGain, lastStereoPan_, waveLoop);
        }
    }
    const bool isHighPriority = priority >= VoicePriority::Skill;
    activeVoices_.push_back(ActiveVoice{soundId, gain, std::max(0.05f, durationSec), true, isHighPriority, waveLoop,
                                        false, dist, nowSec, priority});
    lastTriggeredSoundId_ = soundId;
    ++voicesTriggered_;
    return true;
}

std::uint32_t AudioEngine::ActiveVoiceCountAtPriority(VoicePriority priority) const noexcept
{
    std::uint32_t count = 0;
    for (const ActiveVoice& v : activeVoices_)
    {
        if (v.priority == priority)
        {
            ++count;
        }
    }
    return count;
}

void AudioEngine::Step(float dtSeconds)
{
    if (backend_ != nullptr && backend_->active)
    {
        backend_->ReapFinishedVoices();
    }
    if (dtSeconds <= 0.0f)
    {
        return;
    }

    if (bgmFadeRate_ > 0.0f && bgmBlend_ < 1.0f)
    {
        bgmBlend_ = (std::min)(1.0f, bgmBlend_ + bgmFadeRate_ * dtSeconds);
        RefreshLiveBgmVolume();
    }

    StepBgmDucking(dtSeconds);
    StepCombatBgm(dtSeconds);
    StepWeatherAmbient(dtSeconds);

    for (std::size_t i = 0; i < activeVoices_.size();)
    {
        activeVoices_[i].remainingSec -= dtSeconds;
        if (activeVoices_[i].remainingSec <= 0.0f)
        {
            if (activeVoices_[i].loop && backend_ != nullptr)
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
}

AudioMetrics AudioEngine::Metrics() const noexcept
{
    return AudioMetrics{voicesTriggered_,
                        voicesCulledByCap_,
                        voicesCulledByDuplicate_,
                        voicesCulledByDistance_,
                        voicesStolen_,
                        static_cast<std::uint32_t>(activeVoices_.size()),
                        static_cast<std::uint32_t>(lruCache_.size())};
}
} // namespace synaptix::audio
