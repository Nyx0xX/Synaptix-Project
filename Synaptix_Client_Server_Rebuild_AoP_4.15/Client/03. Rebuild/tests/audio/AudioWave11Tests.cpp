#include "TestHarness.h"

#include "audio/AudioEngine.h"

#include <array>
#include <cstdint>

namespace synaptix::audio::tests
{
SYN_TEST(AudioEngine, Wave11NpcActionSlotDispatcherAndTrapActionStateSfx)
{
    // 1. CNpc action-to-sound-slot dispatcher (sub_460DB0 .c:183832 & sub_460F30 .c:183901)
    {
        AudioEngine engine;
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};
        const core::Vec3 pos{20.0f, 0.0f, 0.0f};

        // Invalid / unknown action IDs rejected cleanly
        SYN_CHECK(!engine.ResolveNpcActionSoundSlot(12u, 0xFFFFFFFFu, false).valid);
        SYN_CHECK(!engine.ResolveNpcActionSoundSlot(12u, 0x99999999u, false).valid);
        SYN_CHECK(!engine.PlayNpcActionSound(12u, 0xFFFFFFFFu, false, pos, ear, 1.0f));

        // Exact slot table parity across peace vs combat modes
        const auto sIdlePeace = engine.ResolveNpcActionSoundSlot(12u, 0x10000000u, false);
        const auto sIdleCombat = engine.ResolveNpcActionSoundSlot(12u, 0x10000000u, true);
        const auto sIdle1Combat = engine.ResolveNpcActionSoundSlot(12u, 0x10000001u, true);
        const auto sIdle2Peace = engine.ResolveNpcActionSoundSlot(12u, 0x10000002u, false);
        const auto sMove = engine.ResolveNpcActionSoundSlot(12u, 0x20000001u, false);
        const auto sDie = engine.ResolveNpcActionSoundSlot(12u, 0x50000000u, false);
        const auto sDeadLoop = engine.ResolveNpcActionSoundSlot(12u, 0x50000001u, false);
        const auto sInteractPeace = engine.ResolveNpcActionSoundSlot(12u, 0x60000001u, false);
        const auto sInteractCombat = engine.ResolveNpcActionSoundSlot(12u, 0x60000001u, true);

        SYN_CHECK_EQ(sIdlePeace.slot, 0);
        SYN_CHECK_EQ(sIdleCombat.slot, 4);
        SYN_CHECK_EQ(sIdle1Combat.slot, 5);
        SYN_CHECK_EQ(sIdle2Peace.slot, 2);
        SYN_CHECK_EQ(sMove.slot, 9);
        SYN_CHECK_EQ(sDie.slot, 10);
        SYN_CHECK_EQ(sDeadLoop.slot, 11);
        SYN_CHECK(sDeadLoop.loop);
        SYN_CHECK(!sDie.loop);
        SYN_CHECK_EQ(sInteractPeace.slot, 14);
        SYN_CHECK_EQ(sInteractCombat.slot, 15);
        // Verify packed key formula ((model & 0xFFFFF) << 8) | (16 * slot)
        SYN_CHECK_EQ(sInteractCombat.packedSlotKey, ((12u & 0xFFFFFu) << 8u) | (16u * 15u));

        // Direct wave override by packedSlotKey takes priority when registered
        engine.RegisterWave(sInteractCombat.packedSlotKey, "Snd/Interface/message_00.WAV", false);
        const auto overridden = engine.ResolveNpcActionSoundSlot(12u, 0x60000001u, true);
        SYN_CHECK_EQ(overridden.soundId, sInteractCombat.packedSlotKey);

        SYN_CHECK(engine.PlayNpcActionSound(12u, 0x20000001u, false, pos, ear, 1.5f));
        SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Footstep), 1u);
        SYN_CHECK(engine.PlayNpcActionSound(12u, 0x50000000u, false, pos, ear, 1.8f));
        SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Critical), 1u);
        engine.Step(1.5f);
    }

    // 2. CTrap action-state SFX triggers (sub_45BA30 .c:181019)
    {
        AudioEngine engine;
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};
        const core::Vec3 pos{15.0f, 0.0f, 0.0f};

        TrapActionAudioCue cue{};
        // 536870913 (0x20000001) -> armed, state 4
        SYN_CHECK(engine.PlayTrapActionSound(0x20000001u, pos, ear, 1.0f, &cue));
        SYN_CHECK(cue.matched);
        SYN_CHECK_EQ(cue.trapState, 4u);
        SYN_CHECK_EQ(cue.nextActionId, 0x20000001u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x300F09B0u);

        // 805306370 (0x30000002) -> triggered -> nextActionId 0x30000001 (805306369), state 1, Skill prio
        SYN_CHECK(engine.PlayTrapActionSound(0x30000002u, pos, ear, 1.3f, &cue));
        SYN_CHECK(cue.matched);
        SYN_CHECK_EQ(cue.trapState, 1u);
        SYN_CHECK_EQ(cue.nextActionId, 0x30000001u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x300F09A0u);
        SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Skill), 1u);

        // 1073741826 (0x40000002) -> disarmed -> nextActionId 0x40000001 (1073741825), state 0
        SYN_CHECK(engine.PlayTrapActionSound(0x40000002u, pos, ear, 1.6f, &cue));
        SYN_CHECK(cue.matched);
        SYN_CHECK_EQ(cue.trapState, 0u);
        SYN_CHECK_EQ(cue.nextActionId, 0x40000001u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x300F0C50u);

        // Unmatched action ID returns false cleanly
        SYN_CHECK(!engine.PlayTrapActionSound(0x10000000u, pos, ear, 2.0f, &cue));
        SYN_CHECK(!cue.matched);
    }

    // 3. Real install WaveList.spt WAV verification for Trap & NPC slots
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 6> wave11Ids{{
            install.ResolveTrapActionAudioCue(0x20000001u).soundId,
            install.ResolveTrapActionAudioCue(0x30000002u).soundId,
            install.ResolveTrapActionAudioCue(0x40000002u).soundId,
            install.ResolveNpcActionSoundSlot(0u, 0x20000001u, false).soundId,
            install.ResolveNpcActionSoundSlot(0u, 0x60000001u, false).soundId,
            install.ResolveNpcActionSoundSlot(0u, 0x50000000u, false).soundId,
        }};
        for (const std::uint32_t id : wave11Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
    }
}
} // namespace synaptix::audio::tests
