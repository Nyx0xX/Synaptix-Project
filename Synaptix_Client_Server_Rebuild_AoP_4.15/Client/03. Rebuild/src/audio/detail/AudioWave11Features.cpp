#include "audio/detail/AudioInternal.h"

namespace synaptix::audio
{
// 1:1 CNpc action-to-sound-slot dispatcher (sub_460DB0 .c:183832..L183898 & sub_460F30 .c:183901..L183912).
NpcActionSoundSlot AudioEngine::ResolveNpcActionSoundSlot(std::uint32_t npcModelCode, std::uint32_t actionId,
                                                          bool combatMode) const noexcept
{
    NpcActionSoundSlot out{};
    if (actionId == 0xFFFFFFFFu)
    {
        return out;
    }

    std::int32_t slot = -1;
    if (actionId > 0x20000001u)
    {
        switch (actionId)
        {
        case 0x50000000u: slot = 10; break;
        case 0x50000001u: slot = 11; break;
        case 0x60000001u: slot = combatMode ? 15 : 14; break;
        default: return out;
        }
    }
    else
    {
        switch (actionId)
        {
        case 0x20000001u: slot = 9; break;
        case 0x10000000u: slot = combatMode ? 4 : 0; break;
        case 0x10000001u: slot = combatMode ? 5 : 1; break;
        case 0x10000002u: slot = combatMode ? 6 : 2; break;
        default: return out;
        }
    }

    // Native sub_460F30 L183910: packed slot key = ((npcModelCode & 0xFFFFF) << 8) | (16 * slot).
    const std::uint32_t packedKey =
        ((npcModelCode & 0xFFFFFu) << 8u) | (16u * static_cast<std::uint32_t>(slot));
    out.slot = slot;
    out.packedSlotKey = packedKey;
    // Native sub_460DB0 L183892: 0x50000001u (1342177281) sets loop flag = 1, all others = 0.
    out.loop = (actionId == 0x50000001u);
    out.valid = true;

    if (waves_.contains(packedKey))
    {
        out.soundId = packedKey;
    }
    else if (slot == 9)
    {
        out.soundId = ResolveFootstepSoundId(FootstepSurface::Dirt, false);
    }
    else if (slot == 10 || slot == 11)
    {
        out.soundId = ResolveMonsterVoiceSoundId(npcModelCode, 3u); // Die
    }
    else if (slot == 14 || slot == 15)
    {
        out.soundId = combatMode ? ResolveMonsterVoiceSoundId(npcModelCode, 1u)
                                 : static_cast<std::uint32_t>(UiSoundId::TradeOrInvite);
    }
    else
    {
        out.soundId = combatMode ? ResolveMonsterVoiceSoundId(npcModelCode, 0u)
                                 : static_cast<std::uint32_t>(UiSoundId::ButtonClick);
    }
    return out;
}

bool AudioEngine::PlayNpcActionSound(std::uint32_t npcModelCode, std::uint32_t actionId, bool combatMode,
                                     const core::Vec3& npcPos, const core::Vec3& listenerPos, float nowSec)
{
    const NpcActionSoundSlot resolved = ResolveNpcActionSoundSlot(npcModelCode, actionId, combatMode);
    if (!resolved.valid || resolved.soundId == 0u)
    {
        return false;
    }
    VoicePriority prio = VoicePriority::Combat;
    if (resolved.slot == 9)
    {
        prio = VoicePriority::Footstep;
    }
    else if (resolved.slot == 10 || resolved.slot == 11)
    {
        prio = VoicePriority::Critical;
    }
    const float durationSec = resolved.loop ? 1.0f : 0.60f;
    return Play3dSoundWithPriority(resolved.soundId, npcPos, listenerPos, nowSec, durationSec, prio);
}

// 1:1 CTrap action-state SFX triggers (sub_45BA30 .c:181019..L181048 & sub_450680 .c:175033).
TrapActionAudioCue AudioEngine::ResolveTrapActionAudioCue(std::uint32_t actionId) const noexcept
{
    TrapActionAudioCue cue{};
    cue.nextActionId = actionId;
    switch (actionId)
    {
    case 0x20000001u: // 536870913 -> trap armed/active (state 4)
        cue.nextActionId = 0x20000001u;
        cue.trapState = 4u;
        cue.soundId = 0x300F09B0u; // WaveList.spt -> Snd/Cskill/FindTrap/FindTrap_00.wav
        cue.matched = true;
        break;
    case 0x30000002u: // 805306370 -> trap triggered/fire -> transitions to 0x30000001 (805306369, state 1)
        cue.nextActionId = 0x30000001u;
        cue.trapState = 1u;
        cue.soundId = 0x300F09A0u; // WaveList.spt -> Snd/Cskill/FindTrap/findtrap_01.wav
        cue.matched = true;
        break;
    case 0x40000002u: // 1073741826 -> trap disarmed/expire -> transitions to 0x40000001 (1073741825, state 0)
        cue.nextActionId = 0x40000001u;
        cue.trapState = 0u;
        cue.soundId = 0x300F0C50u; // WaveList.spt -> Snd/Cskill/FindTrap/FindTrap_00.wav
        cue.matched = true;
        break;
    default:
        break;
    }
    return cue;
}

bool AudioEngine::PlayTrapActionSound(std::uint32_t actionId, const core::Vec3& trapPos, const core::Vec3& listenerPos,
                                      float nowSec, TrapActionAudioCue* outCue)
{
    const TrapActionAudioCue cue = ResolveTrapActionAudioCue(actionId);
    if (outCue != nullptr)
    {
        *outCue = cue;
    }
    if (!cue.matched || cue.soundId == 0u)
    {
        return false;
    }
    const VoicePriority prio = (actionId == 0x30000002u) ? VoicePriority::Skill : VoicePriority::Combat;
    return Play3dSoundWithPriority(cue.soundId, trapPos, listenerPos, nowSec, 0.70f, prio);
}
} // namespace synaptix::audio
