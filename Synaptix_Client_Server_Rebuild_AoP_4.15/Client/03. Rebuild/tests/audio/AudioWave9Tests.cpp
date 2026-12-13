#include "TestHarness.h"

#include "audio/AudioEngine.h"

#include <array>
#include <cstdint>

namespace synaptix::audio::tests
{
SYN_TEST(AudioEngine, Wave9TutorialChatBubbleGroundItemSwordTraceAndQbiCues)
{
    // 1. Synthetic cue routing across all 5 Wave 9 gameplay cue families
    {
        AudioEngine engine;
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};
        const core::Vec3 nearPos{20.0f, 0.0f, 0.0f};
        const core::Vec3 farPos{450.0f, 0.0f, 0.0f};

        // CGP_Tutorial (sub_54AA70)
        SYN_CHECK(engine.PlayTutorialCueSound(TutorialCueKind::StepStart, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::WindowOpen));
        SYN_CHECK(engine.PlayTutorialCueSound(TutorialCueKind::ObjectiveHit, 1.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ConfirmOk));
        SYN_CHECK(engine.PlayTutorialCueSound(TutorialCueKind::StepComplete, 1.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::QuestComplete));
        SYN_CHECK(engine.DuckingState().active);
        SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::LevelUpFanfare);
        SYN_CHECK(engine.PlayTutorialCueSound(TutorialCueKind::HintNotice, 1.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EventNotice));
        SYN_CHECK(engine.PlayTutorialCueSound(TutorialCueKind::TutorialClear, 1.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::LevelUpBellato));
        engine.Step(1.0f);

        // CChatBubble (sub_44CB40) — respects option mute flags + 3D spatial cull
        SYN_CHECK(engine.PlayChatBubbleSound(false, nearPos, ear, 2.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::TradeOrInvite));
        SYN_CHECK(engine.PlayChatBubbleSound(true, nearPos, ear, 2.8f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::MessengerAlert));
        SYN_CHECK(!engine.PlayChatBubbleSound(false, farPos, ear, 3.1f));

        OptionAudioProfile opt = engine.ExportOptionAudioProfile();
        opt.muteWhisperChime = true;
        engine.ApplyOptionAudioProfile(opt);
        SYN_CHECK(!engine.PlayChatBubbleSound(true, nearPos, ear, 3.4f));
        opt.muteWhisperChime = false;
        engine.ApplyOptionAudioProfile(opt);
        engine.Step(1.0f);

        // CGroundItem (sub_46E730) — 3D drops + 2D highlight/pickup
        SYN_CHECK(engine.PlayGroundItemCueSound(GroundItemCueKind::DropStandard, 6u, nearPos, ear, 4.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::DropWeapon));
        SYN_CHECK(engine.PlayGroundItemCueSound(GroundItemCueKind::DropRareOrGold, 0u, nearPos, ear, 4.8f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::RareLootItem));
        SYN_CHECK(engine.PlayGroundItemCueSound(GroundItemCueKind::DropUnique, 6u, nearPos, ear, 5.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::DropUniqueItem));
        SYN_CHECK(engine.PlayGroundItemCueSound(GroundItemCueKind::LootHighlight, 0u, farPos, ear, 5.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::SlotSelect));
        SYN_CHECK(engine.PlayGroundItemCueSound(GroundItemCueKind::PickupConfirm, 0u, farPos, ear, 5.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::LootItem));
        engine.Step(1.0f);

        // CSwordTrace (sub_8C6270) — sweep material waves & high-velocity skill priority boost
        SYN_CHECK(engine.PlaySwordTraceSwingSound(SwordTraceSwingMaterial::Flesh, 1u, nearPos, ear, 7.0f, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 276000u);
        SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Combat), 1u);

        SYN_CHECK(engine.PlaySwordTraceSwingSound(SwordTraceSwingMaterial::Mechanic, 1u, nearPos, ear, 7.3f, 2.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 276003u);
        SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Skill), 1u);

        SYN_CHECK(engine.PlaySwordTraceSwingSound(SwordTraceSwingMaterial::Mutant, 1u, nearPos, ear, 7.6f, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 276006u);
        SYN_CHECK(engine.PlaySwordTraceSwingSound(SwordTraceSwingMaterial::Shell, 1u, nearPos, ear, 7.9f, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 276015u);
        engine.Step(1.0f);

        // QBI tutorial prompts (sub_427D90 / sub_424D20)
        SYN_CHECK(engine.PlayQbiPromptSound(QbiPromptCueKind::NodeOpen, 9.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::WindowOpen));
        SYN_CHECK(engine.PlayQbiPromptSound(QbiPromptCueKind::TargetPulse, 9.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::PartyTargetMark));
        SYN_CHECK(engine.PlayQbiPromptSound(QbiPromptCueKind::NodeAdvance, 9.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ConfirmOk));
        SYN_CHECK(engine.PlayQbiPromptSound(QbiPromptCueKind::NodeDismiss, 9.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CancelBack));
        SYN_CHECK(engine.PlayQbiPromptSound(QbiPromptCueKind::PromptAlert, 9.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EventNotice));
    }

    // 2. Real install WaveList.spt resolution & WAV decode verification for all Wave 9 SFX IDs
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 16> wave9Ids{{
            install.ResolveTutorialCueSoundId(TutorialCueKind::StepStart),
            install.ResolveTutorialCueSoundId(TutorialCueKind::StepComplete),
            install.ResolveTutorialCueSoundId(TutorialCueKind::HintNotice),
            install.ResolveTutorialCueSoundId(TutorialCueKind::TutorialClear),
            install.ResolveChatBubbleSoundId(false),
            install.ResolveChatBubbleSoundId(true),
            install.ResolveGroundItemCueSoundId(GroundItemCueKind::DropStandard, 6u),
            install.ResolveGroundItemCueSoundId(GroundItemCueKind::DropRareOrGold),
            install.ResolveGroundItemCueSoundId(GroundItemCueKind::DropUnique),
            install.ResolveGroundItemCueSoundId(GroundItemCueKind::PickupConfirm),
            install.ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial::Flesh),
            install.ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial::Mechanic),
            install.ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial::Mutant),
            install.ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial::Shell),
            install.ResolveQbiPromptSoundId(QbiPromptCueKind::TargetPulse),
            install.ResolveQbiPromptSoundId(QbiPromptCueKind::NodeDismiss),
        }};
        for (const std::uint32_t id : wave9Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
    }
}
} // namespace synaptix::audio::tests
