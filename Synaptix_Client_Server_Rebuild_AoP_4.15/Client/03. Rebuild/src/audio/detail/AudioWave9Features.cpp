#include "audio/detail/AudioInternal.h"

namespace synaptix::audio
{
// CGP_Tutorial SFX cue triggers (sub_54AA70 .c:316150).
std::uint32_t AudioEngine::ResolveTutorialCueSoundId(TutorialCueKind kind) const noexcept
{
    switch (kind)
    {
    case TutorialCueKind::StepStart: return static_cast<std::uint32_t>(UiSoundId::WindowOpen);
    case TutorialCueKind::ObjectiveHit: return static_cast<std::uint32_t>(UiSoundId::ConfirmOk);
    case TutorialCueKind::StepComplete: return static_cast<std::uint32_t>(UiSoundId::QuestComplete);
    case TutorialCueKind::HintNotice: return static_cast<std::uint32_t>(UiSoundId::EventNotice);
    case TutorialCueKind::TutorialClear: return static_cast<std::uint32_t>(UiSoundId::LevelUpBellato);
    default: return static_cast<std::uint32_t>(UiSoundId::ConfirmOk);
    }
}

bool AudioEngine::PlayTutorialCueSound(TutorialCueKind kind, float nowSec)
{
    const auto id = static_cast<UiSoundId>(ResolveTutorialCueSoundId(kind));
    const bool played = PlayUiSound(id, nowSec);
    if (played && (kind == TutorialCueKind::StepComplete || kind == TutorialCueKind::TutorialClear))
    {
        TriggerBgmDuck(AudioDuckReason::LevelUpFanfare);
    }
    return played;
}

// CChatBubble overhead chat bubble SFX cue trigger (sub_44CB40 .c:173033).
std::uint32_t AudioEngine::ResolveChatBubbleSoundId(bool isWhisperOrParty) const noexcept
{
    return static_cast<std::uint32_t>(isWhisperOrParty ? UiSoundId::MessengerAlert : UiSoundId::TradeOrInvite);
}

bool AudioEngine::PlayChatBubbleSound(bool isWhisperOrParty, const core::Vec3& speakerPos,
                                      const core::Vec3& listenerPos, float nowSec)
{
    if (isWhisperOrParty && muteWhisperChime_)
    {
        return false;
    }
    if (!isWhisperOrParty && muteSocialAlerts_)
    {
        return false;
    }
    return Play3dSoundWithPriority(ResolveChatBubbleSoundId(isWhisperOrParty), speakerPos, listenerPos, nowSec, 0.30f,
                                   VoicePriority::Footstep);
}

// CGroundItem 3D drop & loot highlight SFX cue triggers (sub_46E730 .c:191510).
std::uint32_t AudioEngine::ResolveGroundItemCueSoundId(GroundItemCueKind kind,
                                                       std::uint8_t itemTableCode) const noexcept
{
    switch (kind)
    {
    case GroundItemCueKind::DropUnique: return static_cast<std::uint32_t>(UiSoundId::DropUniqueItem);
    case GroundItemCueKind::DropRareOrGold: return static_cast<std::uint32_t>(UiSoundId::RareLootItem);
    case GroundItemCueKind::LootHighlight: return static_cast<std::uint32_t>(UiSoundId::SlotSelect);
    case GroundItemCueKind::PickupConfirm: return static_cast<std::uint32_t>(UiSoundId::LootItem);
    case GroundItemCueKind::DropStandard:
    default:
        if (itemTableCode == 6u)
        {
            return static_cast<std::uint32_t>(UiSoundId::DropWeapon);
        }
        if ((itemTableCode >= 1u && itemTableCode <= 5u) || itemTableCode == 7u || itemTableCode == 8u)
        {
            return static_cast<std::uint32_t>(UiSoundId::DropArmor);
        }
        if (itemTableCode == 13u || itemTableCode == 17u)
        {
            return static_cast<std::uint32_t>(UiSoundId::DropConsumable);
        }
        if (itemTableCode == 14u)
        {
            return static_cast<std::uint32_t>(UiSoundId::DropForceScroll);
        }
        return static_cast<std::uint32_t>(UiSoundId::DropMiscItem);
    }
}

bool AudioEngine::PlayGroundItemCueSound(GroundItemCueKind kind, std::uint8_t itemTableCode, const core::Vec3& dropPos,
                                         const core::Vec3& listenerPos, float nowSec)
{
    const std::uint32_t id = ResolveGroundItemCueSoundId(kind, itemTableCode);
    if (kind == GroundItemCueKind::LootHighlight || kind == GroundItemCueKind::PickupConfirm)
    {
        return PlayUiSound(static_cast<UiSoundId>(id), nowSec);
    }
    const VoicePriority prio =
        (kind == GroundItemCueKind::DropUnique) ? VoicePriority::Critical : VoicePriority::Combat;
    return Play3dSoundWithPriority(id, dropPos, listenerPos, nowSec, 0.55f, prio);
}

// CSwordTrace dynamic blade swing/sweep SFX cue trigger (sub_8C6270 .c:742784).
// Verified native WaveList.spt Snd/Sweep/* IDs: 276000 Flesh, 276003 Mechanic, 276006 Mutant, 276015 Shell.
std::uint32_t AudioEngine::ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial material,
                                                         std::uint8_t weaponType) const noexcept
{
    std::uint32_t sweepId = 276000u;
    switch (material)
    {
    case SwordTraceSwingMaterial::Mechanic: sweepId = 276003u; break;
    case SwordTraceSwingMaterial::Mutant: sweepId = 276006u; break;
    case SwordTraceSwingMaterial::Shell: sweepId = 276015u; break;
    case SwordTraceSwingMaterial::Flesh:
    default: sweepId = 276000u; break;
    }
    if (waves_.empty() || waves_.contains(sweepId))
    {
        return sweepId;
    }
    return ResolveWeaponSwingSoundId(weaponType);
}

bool AudioEngine::PlaySwordTraceSwingSound(SwordTraceSwingMaterial material, std::uint8_t weaponType,
                                           const core::Vec3& bladePos, const core::Vec3& listenerPos, float nowSec,
                                           float trailVelocity)
{
    const std::uint32_t id = ResolveSwordTraceSwingSoundId(material, weaponType);
    const VoicePriority prio = (trailVelocity >= 1.5f) ? VoicePriority::Skill : VoicePriority::Combat;
    return Play3dSoundWithPriority(id, bladePos, listenerPos, nowSec, 0.45f, prio);
}

// QBI tutorial prompt & UI highlight SFX cue triggers (sub_427D90 .c:152375, sub_424D20 .c:150576).
std::uint32_t AudioEngine::ResolveQbiPromptSoundId(QbiPromptCueKind kind) const noexcept
{
    switch (kind)
    {
    case QbiPromptCueKind::NodeOpen: return static_cast<std::uint32_t>(UiSoundId::WindowOpen);
    case QbiPromptCueKind::TargetPulse: return static_cast<std::uint32_t>(UiSoundId::PartyTargetMark);
    case QbiPromptCueKind::NodeAdvance: return static_cast<std::uint32_t>(UiSoundId::ConfirmOk);
    case QbiPromptCueKind::NodeDismiss: return static_cast<std::uint32_t>(UiSoundId::CancelBack);
    case QbiPromptCueKind::PromptAlert: return static_cast<std::uint32_t>(UiSoundId::EventNotice);
    default: return static_cast<std::uint32_t>(UiSoundId::ConfirmOk);
    }
}

bool AudioEngine::PlayQbiPromptSound(QbiPromptCueKind kind, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveQbiPromptSoundId(kind)), nowSec);
}
} // namespace synaptix::audio
