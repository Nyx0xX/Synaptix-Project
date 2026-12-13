#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <cmath>

namespace synaptix::audio
{
// 1:1 CGUIOptionWindow volume & mute profile binding (sub_6D9440 / sub_6DB900).
void AudioEngine::ApplyOptionAudioProfile(const OptionAudioProfile& profile) noexcept
{
    SetMasterVolume(profile.masterVolume);
    SetMusicVolume(profile.bgmVolume);
    SetSfxVolume(profile.sfxVolume);
    SetAmbientVolume(profile.ambientVolume);
    SetMuted(profile.masterMuted);
    SetMusicMuted(profile.bgmMuted);
    SetSfxMuted(profile.sfxMuted);
    SetAmbientMuted(profile.ambientMuted);
    muteWhisperChime_ = profile.muteWhisperChime;
    muteSocialAlerts_ = profile.muteSocialAlerts;
}

OptionAudioProfile AudioEngine::ExportOptionAudioProfile() const noexcept
{
    OptionAudioProfile out{};
    out.masterVolume = masterVol_;
    out.bgmVolume = musicVol_;
    out.sfxVolume = sfxVol_;
    out.ambientVolume = ambientVol_;
    out.masterMuted = muted_;
    out.bgmMuted = musicMuted_;
    out.sfxMuted = sfxMuted_;
    out.ambientMuted = ambientMuted_;
    out.muteWhisperChime = muteWhisperChime_;
    out.muteSocialAlerts = muteSocialAlerts_;
    return out;
}

// Smooth loading/screen-fade audio ducking aligned with DrawFadeScreen (sub_89CF40) & CGUILoadingWindow (sub_73A5D0).
void AudioEngine::SetScreenFadeDucking(float fadeAlpha) noexcept
{
    if (!std::isfinite(fadeAlpha))
    {
        return;
    }
    const float clamped = detail::Clamp01(fadeAlpha);
    screenFadeGain_ = detail::Clamp01(1.0f - 0.85f * clamped);
    RefreshLiveBgmVolume();
    if (weather_.activeWaveId != 0u)
    {
        const float zoneMult = WeatherZoneMultiplier(weather_.type, envZone_);
        weather_.effectiveGain =
            detail::Clamp01(weather_.currentIntensity * EffectiveAmbientGain() * zoneMult * screenFadeGain_);
        if (backend_ != nullptr && backend_->active)
        {
            backend_->UpdateVoiceMix(weather_.activeWaveId, weather_.effectiveGain, 0.0f);
        }
    }
}

void AudioEngine::BeginLoadingScreenDuck(float holdSec) noexcept
{
    TriggerBgmDuck(0.15f, (std::max)(0.25f, holdSec), 0.25f, 0.90f, AudioDuckReason::LoadingScreenFade);
}

void AudioEngine::EndLoadingScreenDuck() noexcept
{
    if (ducking_.reason == AudioDuckReason::LoadingScreenFade)
    {
        ClearBgmDuck();
    }
    SetScreenFadeDucking(0.0f);
}

// 1:1 UI/Social notification SFX ID routing verified against sub_646030 (L438949), sub_45E070 (L182352), sub_8A73C0.
std::uint32_t AudioEngine::ResolveSocialNotificationSoundId(SocialNotificationSound kind) const noexcept
{
    switch (kind)
    {
    case SocialNotificationSound::WhisperChime:
        return static_cast<std::uint32_t>(UiSoundId::MessengerAlert); // 0x29DEF6 (sub_646030 L438949)
    case SocialNotificationSound::PartyAlert:
        return static_cast<std::uint32_t>(UiSoundId::TradeOrInvite);  // 0x42A75 (sub_8A73C0)
    case SocialNotificationSound::GuildAlert:
        return static_cast<std::uint32_t>(UiSoundId::GmNotice);       // 0x42A76 (sub_8A73C0)
    case SocialNotificationSound::RaceOrderAlert:
        return static_cast<std::uint32_t>(UiSoundId::EventNoticeAlt); // 2744058 EventMessage_01.wav
    case SocialNotificationSound::BriefingAlert:
        return static_cast<std::uint32_t>(UiSoundId::BriefingNotice); // 0x42A80 (sub_8A73C0)
    case SocialNotificationSound::EmotionMark:
        return static_cast<std::uint32_t>(UiSoundId::EmotionMark);    // 277095 (sub_45E070 L182352)
    case SocialNotificationSound::MonsterMark:
        return static_cast<std::uint32_t>(UiSoundId::MonsterMark);    // 277096 (sub_45E070 L182352)
    default:
        return static_cast<std::uint32_t>(UiSoundId::TradeOrInvite);
    }
}

bool AudioEngine::PlaySocialNotificationSound(SocialNotificationSound kind, float nowSec)
{
    if (kind == SocialNotificationSound::WhisperChime && muteWhisperChime_)
    {
        return false;
    }
    if ((kind == SocialNotificationSound::PartyAlert || kind == SocialNotificationSound::GuildAlert ||
         kind == SocialNotificationSound::RaceOrderAlert || kind == SocialNotificationSound::BriefingAlert) &&
        muteSocialAlerts_)
    {
        return false;
    }
    const auto id = static_cast<UiSoundId>(ResolveSocialNotificationSoundId(kind));
    const bool played = PlayUiSound(id, nowSec);
    if (played && kind == SocialNotificationSound::RaceOrderAlert)
    {
        TriggerBgmDuck(AudioDuckReason::PatriarchBroadcast);
    }
    return played;
}

// 1:1 native RF Online 4.15 Emote/Gesture SFX ID formula verified in sub_789000 (RF_Online_415.bin.c:577356):
//   soundId = 2742000 + 15 * emoteIdx + 3 * raceSexCode + variant
//   raceSexCode: 0=BellatoM, 1=BellatoF, 2=CoraM, 3=CoraF, 4=Accretia; emoteIdx: 0..16 (slot 7 is blank -> maps to 8).
std::uint32_t AudioEngine::ResolveEmoteSoundId(std::uint8_t raceSexCode, std::uint8_t emoteIndex,
                                               std::uint8_t variant) const noexcept
{
    const std::uint32_t raceSex = static_cast<std::uint32_t>(raceSexCode % 5u);
    std::uint32_t emote = static_cast<std::uint32_t>(emoteIndex % 17u);
    if (emote == 7u)
    {
        emote = 8u; // Native WaveList.spt Emotion_08 slot points to snd/black.wav; map to real Emotion_09.wav
    }
    const std::uint32_t var = static_cast<std::uint32_t>(variant & 1u);
    return 2742000u + 15u * emote + 3u * raceSex + var;
}

bool AudioEngine::PlayEmoteSound(std::uint8_t raceSexCode, std::uint8_t emoteIndex, float nowSec,
                                 std::uint8_t variant)
{
    const std::uint32_t soundId = ResolveEmoteSoundId(raceSexCode, emoteIndex, variant);
    return PlayUiSound(static_cast<UiSoundId>(soundId), nowSec);
}

bool AudioEngine::PlayEmoteSound(std::uint8_t raceSexCode, std::uint8_t emoteIndex, const core::Vec3& pos,
                                 const core::Vec3& listenerPos, float nowSec, std::uint8_t variant)
{
    const std::uint32_t soundId = ResolveEmoteSoundId(raceSexCode, emoteIndex, variant);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.90f, VoicePriority::Combat);
}
} // namespace synaptix::audio
