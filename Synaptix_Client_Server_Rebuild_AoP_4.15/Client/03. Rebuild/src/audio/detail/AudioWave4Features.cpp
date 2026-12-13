#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synaptix::audio
{
void AudioEngine::RefreshLiveBgmVolume() noexcept
{
    if (backend_ != nullptr && backend_->bgmPlaying)
    {
        backend_->UpdateBgmVolume(EffectiveMusicGain() * bgmBlend_ * ducking_.currentGain * screenFadeGain_);
    }
}

void AudioEngine::TriggerBgmDuck(AudioDuckReason reason) noexcept
{
    switch (reason)
    {
    case AudioDuckReason::BossSms:
        TriggerBgmDuck(0.30f, 2.5f, 0.15f, 1.2f, reason);
        break;
    case AudioDuckReason::NuclearWarning:
        TriggerBgmDuck(0.18f, 4.5f, 0.10f, 1.8f, reason);
        break;
    case AudioDuckReason::PatriarchBroadcast:
        TriggerBgmDuck(0.25f, 3.5f, 0.15f, 1.5f, reason);
        break;
    case AudioDuckReason::LevelUpFanfare:
        TriggerBgmDuck(0.35f, 2.2f, 0.12f, 1.0f, reason);
        break;
    case AudioDuckReason::LoadingScreenFade:
        TriggerBgmDuck(0.15f, 3.0f, 0.25f, 0.90f, reason);
        break;
    case AudioDuckReason::None:
        ClearBgmDuck();
        break;
    default:
        TriggerBgmDuck(0.35f, 2.0f, 0.15f, 1.0f, reason);
        break;
    }
}

void AudioEngine::TriggerBgmDuck(float targetGain, float holdSec, float attackSec, float releaseSec,
                                 AudioDuckReason reason) noexcept
{
    const float clampedTarget = std::clamp(targetGain, 0.05f, 1.0f);
    const float clampedHold = (std::max)(0.05f, holdSec);
    const float clampedAttack = (std::max)(0.01f, attackSec);
    const float clampedRelease = (std::max)(0.05f, releaseSec);

    if (ducking_.active && ducking_.holdRemainingSec > 0.0f)
    {
        if (clampedTarget < ducking_.targetGain)
        {
            ducking_.targetGain = clampedTarget;
            ducking_.reason = reason;
        }
        ducking_.holdRemainingSec = (std::max)(ducking_.holdRemainingSec, clampedHold);
        ducking_.attackRatePerSec = (std::max)(ducking_.attackRatePerSec, (1.0f - clampedTarget) / clampedAttack);
        ducking_.releaseRatePerSec = (std::min)(ducking_.releaseRatePerSec, (1.0f - clampedTarget) / clampedRelease);
    }
    else
    {
        ducking_.reason = reason;
        ducking_.targetGain = clampedTarget;
        ducking_.holdRemainingSec = clampedHold;
        ducking_.attackRatePerSec = (std::max)(0.5f, (1.0f - clampedTarget) / clampedAttack);
        ducking_.releaseRatePerSec = (std::max)(0.1f, (1.0f - clampedTarget) / clampedRelease);
        ducking_.active = true;
    }
}

void AudioEngine::ClearBgmDuck() noexcept
{
    ducking_.holdRemainingSec = 0.0f;
    ducking_.targetGain = 1.0f;
    if (ducking_.currentGain >= 0.9999f)
    {
        ducking_.currentGain = 1.0f;
        ducking_.reason = AudioDuckReason::None;
        ducking_.active = false;
    }
    RefreshLiveBgmVolume();
}

void AudioEngine::StepBgmDucking(float dtSeconds) noexcept
{
    if (!ducking_.active || dtSeconds <= 0.0f)
    {
        return;
    }
    const float prevGain = ducking_.currentGain;
    float releaseDt = dtSeconds;
    if (ducking_.holdRemainingSec > 0.0f)
    {
        const float holdDt = (std::min)(ducking_.holdRemainingSec, dtSeconds);
        ducking_.holdRemainingSec -= holdDt;
        releaseDt = dtSeconds - holdDt;
        if (ducking_.currentGain > ducking_.targetGain)
        {
            ducking_.currentGain =
                (std::max)(ducking_.targetGain, ducking_.currentGain - ducking_.attackRatePerSec * holdDt);
        }
        else if (ducking_.currentGain < ducking_.targetGain)
        {
            ducking_.currentGain =
                (std::min)(ducking_.targetGain, ducking_.currentGain + ducking_.releaseRatePerSec * holdDt);
        }
    }
    if (ducking_.holdRemainingSec <= 0.0f && releaseDt > 0.0f)
    {
        ducking_.currentGain = (std::min)(1.0f, ducking_.currentGain + ducking_.releaseRatePerSec * releaseDt);
        if (ducking_.currentGain >= 0.9999f)
        {
            ducking_.currentGain = 1.0f;
            ducking_.targetGain = 1.0f;
            ducking_.reason = AudioDuckReason::None;
            ducking_.active = false;
        }
    }
    if (std::abs(ducking_.currentGain - prevGain) > 1e-5f)
    {
        RefreshLiveBgmVolume();
    }
}

AudioEnvironmentProfile AudioEngine::GetEnvironmentProfile(AudioEnvironmentZone zone) noexcept
{
    switch (zone)
    {
    case AudioEnvironmentZone::Interior:
        return AudioEnvironmentProfile{AudioEnvironmentZone::Interior, 4800.0f, 1.05f, 1.25f, 0.30f, 0.92f, 0.85f};
    case AudioEnvironmentZone::Dungeon:
        return AudioEnvironmentProfile{AudioEnvironmentZone::Dungeon, 3200.0f, 0.85f, 0.85f, 0.65f, 1.05f, 1.85f};
    case AudioEnvironmentZone::CragMine:
        return AudioEnvironmentProfile{AudioEnvironmentZone::CragMine, 2400.0f, 0.75f, 0.72f, 0.80f, 1.12f, 2.40f};
    case AudioEnvironmentZone::Outdoor:
    default:
        return AudioEnvironmentProfile{AudioEnvironmentZone::Outdoor, 22000.0f, 1.0f, 1.0f, 0.05f, 1.0f, 0.35f};
    }
}

AudioEnvironmentZone AudioEngine::ClassifyEnvironmentZone(std::uint16_t mapIndex, bool isInterior,
                                                          std::string_view zoneName) noexcept
{
    if (!zoneName.empty())
    {
        if (detail::ContainsAsciiCaseInsensitive(zoneName, "crag") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "mine") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "holystone"))
        {
            return AudioEnvironmentZone::CragMine;
        }
        if (detail::ContainsAsciiCaseInsensitive(zoneName, "dungeon") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "cave") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "bd_"))
        {
            return AudioEnvironmentZone::Dungeon;
        }
        if (isInterior || detail::ContainsAsciiCaseInsensitive(zoneName, "interior") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "indoor") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "room") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "bank") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "shop") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "house") ||
            detail::ContainsAsciiCaseInsensitive(zoneName, "hq"))
        {
            return AudioEnvironmentZone::Interior;
        }
    }
    if (isInterior)
    {
        return AudioEnvironmentZone::Interior;
    }
    if (mapIndex == 8u)
    {
        return AudioEnvironmentZone::CragMine;
    }
    if (mapIndex >= 10u)
    {
        return AudioEnvironmentZone::Dungeon;
    }
    return AudioEnvironmentZone::Outdoor;
}

void AudioEngine::SetEnvironmentZone(AudioEnvironmentZone zone) noexcept
{
    if (envZone_ == zone)
    {
        return;
    }
    envZone_ = zone;
    if (backend_ != nullptr && backend_->active)
    {
        const AudioEnvironmentProfile profile = GetEnvironmentProfile(envZone_);
        backend_->ApplyAmbientFilter(profile.lowPassCutoffHz, profile.lowPassOneOverQ);
    }
}

AudioEnvironmentProfile AudioEngine::ActiveEnvironmentProfile() const noexcept
{
    return GetEnvironmentProfile(envZone_);
}

float AudioEngine::ComputeEnvironmentalAttenuation(const AmbientEmitter& emitter, const core::Vec3& listenerPos,
                                                   const AudioEnvironmentProfile& profile) noexcept
{
    const float base = ComputeAmbientEmitterAttenuation(emitter, listenerPos);
    if (base <= 0.0f)
    {
        return 0.0f;
    }
    const float shaped = (std::abs(profile.rolloffScale - 1.0f) <= 1e-4f)
                             ? base
                             : std::pow(detail::Clamp01(base), (std::max)(0.25f, profile.rolloffScale));
    return detail::Clamp01(shaped * profile.ambientGainScale);
}

std::uint32_t AudioEngine::ResolveLevelUpSoundId(std::uint8_t raceCode) const noexcept
{
    if (raceCode == 1u)
    {
        return static_cast<std::uint32_t>(UiSoundId::LevelUpCora);
    }
    if (raceCode == 2u)
    {
        return static_cast<std::uint32_t>(UiSoundId::LevelUpAccretia);
    }
    return static_cast<std::uint32_t>(UiSoundId::LevelUpBellato);
}

std::uint32_t AudioEngine::ResolveClassChangeSoundId(std::uint8_t raceCode) const noexcept
{
    if (raceCode == 1u)
    {
        return static_cast<std::uint32_t>(UiSoundId::ClassChangeCora);
    }
    if (raceCode == 2u)
    {
        return static_cast<std::uint32_t>(UiSoundId::ClassChangeAccretia);
    }
    return static_cast<std::uint32_t>(UiSoundId::ClassChangeBellato);
}

std::uint32_t AudioEngine::ResolveQuestCompleteSoundId() const noexcept
{
    return static_cast<std::uint32_t>(UiSoundId::QuestComplete);
}

std::uint32_t AudioEngine::ResolveGuildWarSoundId(std::uint8_t phase) const noexcept
{
    static constexpr std::array<std::uint32_t, 4> kGuildWarIds = {
        static_cast<std::uint32_t>(UiSoundId::GuildWarStart),
        static_cast<std::uint32_t>(UiSoundId::GuildWarScore),
        static_cast<std::uint32_t>(UiSoundId::GuildWarEnd),
        static_cast<std::uint32_t>(UiSoundId::GuildWarAlert),
    };
    return kGuildWarIds[phase % kGuildWarIds.size()];
}

std::uint32_t AudioEngine::ResolveSiegeModeSoundId(std::uint8_t phase) const noexcept
{
    static constexpr std::array<std::uint32_t, 3> kSiegeModeIds = {
        static_cast<std::uint32_t>(UiSoundId::SiegeModeEnter),
        static_cast<std::uint32_t>(UiSoundId::SiegeModeAttack),
        static_cast<std::uint32_t>(UiSoundId::SiegeModeExit),
    };
    return kSiegeModeIds[phase % kSiegeModeIds.size()];
}

std::uint32_t AudioEngine::ResolveAutoMineSoundId(std::uint8_t phase) const noexcept
{
    static constexpr std::array<std::uint32_t, 4> kAutoMineIds = {
        static_cast<std::uint32_t>(UiSoundId::AutoMineDrill),
        static_cast<std::uint32_t>(UiSoundId::AutoMineExtract),
        static_cast<std::uint32_t>(UiSoundId::LootItem),
        static_cast<std::uint32_t>(UiSoundId::ActionDenied),
    };
    return kAutoMineIds[phase % kAutoMineIds.size()];
}

std::uint32_t AudioEngine::ResolveCashShopSoundId(bool success) const noexcept
{
    return static_cast<std::uint32_t>(success ? UiSoundId::CashShopSuccess : UiSoundId::ActionDenied);
}

std::uint32_t AudioEngine::ResolveExchangeSoundId(bool success) const noexcept
{
    return static_cast<std::uint32_t>(success ? UiSoundId::ExchangeSuccess : UiSoundId::ActionDenied);
}

bool AudioEngine::PlayBossSmsSound(float nowSec)
{
    const bool played = PlayUiSound(UiSoundId::EventNotice, nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::BossSms);
    }
    return played;
}

bool AudioEngine::PlayPatriarchBroadcastSound(float nowSec)
{
    const bool played = PlayUiSound(UiSoundId::EventNoticeAlt, nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::PatriarchBroadcast);
    }
    return played;
}

bool AudioEngine::PlayClassChangeSound(std::uint8_t raceCode, float nowSec)
{
    const auto id = static_cast<UiSoundId>(ResolveClassChangeSoundId(raceCode));
    const bool played = PlayUiSound(id, nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::LevelUpFanfare);
    }
    return played;
}

bool AudioEngine::PlayQuestCompleteSound(float nowSec)
{
    const bool played = PlayUiSound(UiSoundId::QuestComplete, nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::LevelUpFanfare);
    }
    return played;
}

bool AudioEngine::PlayGuildWarSound(std::uint8_t phase, float nowSec)
{
    const auto id = static_cast<UiSoundId>(ResolveGuildWarSoundId(phase));
    const bool played = PlayUiSound(id, nowSec);
    if (played && (phase == 0u || phase == 2u))
    {
        TriggerBgmDuck(AudioDuckReason::PatriarchBroadcast);
    }
    return played;
}

bool AudioEngine::PlaySiegeModeSound(std::uint8_t phase, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveSiegeModeSoundId(phase)), nowSec);
}

bool AudioEngine::PlaySiegeModeSound(std::uint8_t phase, const core::Vec3& pos, const core::Vec3& listenerPos,
                                     float nowSec)
{
    return Play3dSoundWithPriority(ResolveSiegeModeSoundId(phase), pos, listenerPos, nowSec, 0.70f,
                                   VoicePriority::Skill);
}

bool AudioEngine::PlayAutoMineSound(std::uint8_t phase, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveAutoMineSoundId(phase)), nowSec);
}

bool AudioEngine::PlayAutoMineSound(std::uint8_t phase, const core::Vec3& pos, const core::Vec3& listenerPos,
                                    float nowSec)
{
    return Play3dSoundWithPriority(ResolveAutoMineSoundId(phase), pos, listenerPos, nowSec, 0.55f,
                                   VoicePriority::Combat);
}

bool AudioEngine::PlayCashShopSound(bool success, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveCashShopSoundId(success)), nowSec);
}

bool AudioEngine::PlayExchangeSound(bool success, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveExchangeSoundId(success)), nowSec);
}
} // namespace synaptix::audio
