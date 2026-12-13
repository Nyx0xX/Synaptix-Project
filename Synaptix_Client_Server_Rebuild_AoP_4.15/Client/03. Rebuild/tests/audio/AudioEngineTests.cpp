#include "TestHarness.h"

#include "assets/MapFiles.h"
#include "audio/AudioEngine.h"
#include "core/EngineConfig.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace synaptix::audio::tests
{
SYN_TEST(AudioEngine, Wave3ChannelVolumesMuteTogglesAndEngineConfigSync)
{
    AudioEngine engine;

    // Default channel gains
    SYN_CHECK(std::abs(engine.MasterVolume() - 1.0f) < 1e-4f);
    SYN_CHECK(std::abs(engine.MusicVolume() - 0.8f) < 1e-4f);
    SYN_CHECK(std::abs(engine.SfxVolume() - 0.9f) < 1e-4f);
    SYN_CHECK(std::abs(engine.AmbientVolume() - 0.7f) < 1e-4f);

    // Apply R3Engine.ini [Sound] MusicVol/SoundVol/AmbVol via core::EngineConfig
    core::EngineConfig cfg{};
    cfg.musicEnabled = true;
    cfg.soundEnabled = true;
    cfg.musicVolume = 0.55;
    cfg.soundVolume = 0.65;
    cfg.ambientVolume = 0.45;
    engine.ApplyEngineConfig(cfg);
    SYN_CHECK(std::abs(engine.MusicVolume() - 0.55f) < 1e-4f);
    SYN_CHECK(std::abs(engine.SfxVolume() - 0.65f) < 1e-4f);
    SYN_CHECK(std::abs(engine.AmbientVolume() - 0.45f) < 1e-4f);
    SYN_CHECK(!engine.IsMusicMuted());
    SYN_CHECK(!engine.IsSfxMuted());
    SYN_CHECK(!engine.IsAmbientMuted());

    // Independent per-channel mute toggles
    engine.SetSfxMuted(true);
    SYN_CHECK(engine.EffectiveSfxGain() == 0.0f);
    SYN_CHECK(engine.EffectiveMusicGain() > 0.5f);
    SYN_CHECK(engine.EffectiveAmbientGain() > 0.4f);
    SYN_CHECK(!engine.PlayUiSound(UiSoundId::ButtonClick, 1.0f));
    engine.SetSfxMuted(false);
    SYN_CHECK(engine.PlayUiSound(UiSoundId::ButtonClick, 1.2f));

    // Ambient mute silences ambient emitters without muting SFX or Music
    const std::array<AmbientEmitter, 1> amb{{
        {93001u, {20.0f, 0.0f, 0.0f}, 150.0f, true},
    }};
    SYN_CHECK_EQ(engine.UpdateAmbientEmitters(amb, {0.0f, 0.0f, 0.0f}, 2.0f), 1u);
    engine.SetAmbientMuted(true);
    SYN_CHECK(engine.EffectiveAmbientGain() == 0.0f);
    SYN_CHECK_EQ(engine.UpdateAmbientEmitters(amb, {0.0f, 0.0f, 0.0f}, 2.1f), 0u);
    SYN_CHECK(engine.PlayUiSound(UiSoundId::ConfirmOk, 2.2f));
    engine.SetAmbientMuted(false);

    // Music mute silences music channel only
    engine.SetMusicMuted(true);
    SYN_CHECK(engine.EffectiveMusicGain() == 0.0f);
    SYN_CHECK(engine.EffectiveSfxGain() > 0.5f);

    // Export round-trip back to core::EngineConfig
    core::EngineConfig exported{};
    engine.ExportAudioConfig(exported);
    SYN_CHECK(!exported.musicEnabled);
    SYN_CHECK(exported.soundEnabled);
    SYN_CHECK(std::abs(exported.musicVolume - 0.55) < 1e-3);
    SYN_CHECK(std::abs(exported.soundVolume - 0.65) < 1e-3);
    SYN_CHECK(std::abs(exported.ambientVolume - 0.45) < 1e-3);

    // Master mute overrides all channels
    engine.SetMusicMuted(false);
    engine.SetMuted(true);
    SYN_CHECK(engine.EffectiveMusicGain() == 0.0f);
    SYN_CHECK(engine.EffectiveSfxGain() == 0.0f);
    SYN_CHECK(engine.EffectiveAmbientGain() == 0.0f);
}

SYN_TEST(AudioEngine, Wave3MassWarPriorityStealingSpatialVoiceAllocation)
{
    AudioEngine engine;
    engine.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    const core::Vec3 ear{0.0f, 0.0f, 0.0f};

    // Fill all 10 voices with low-priority Ambient + Footstep voices
    std::vector<AmbientEmitter> ambients;
    for (std::uint32_t i = 0; i < 6u; ++i)
    {
        ambients.push_back(AmbientEmitter{94000u + i, {40.0f + static_cast<float>(i) * 5.0f, 0.0f, 0.0f}, 200.0f, true});
    }
    SYN_CHECK_EQ(engine.UpdateAmbientEmitters(ambients, ear, 1.0f), 6u);
    for (std::uint32_t i = 0; i < 4u; ++i)
    {
        SYN_CHECK(engine.Play3dSoundWithPriority(94100u + i, {50.0f + static_cast<float>(i) * 5.0f, 0.0f, 0.0f}, ear,
                                                 1.5f, 5.0f, VoicePriority::Footstep));
    }
    SYN_CHECK_EQ(engine.Metrics().activeVoices, kMaxConcurrentVoices);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Ambient), 6u);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Footstep), 4u);

    // Mass-war Combat/Skill/Critical voices (> 10 concurrent) steal lowest-priority Ambient voices first
    for (std::uint32_t i = 0; i < 6u; ++i)
    {
        SYN_CHECK(engine.Play3dSoundWithPriority(94200u + i, {80.0f, 0.0f, 0.0f}, ear, 2.0f, 5.0f,
                                                 VoicePriority::Combat));
    }
    SYN_CHECK_EQ(engine.Metrics().activeVoices, kMaxConcurrentVoices);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Ambient), 0u);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Combat), 6u);
    SYN_CHECK_EQ(engine.Metrics().voicesStolen, 6u);

    // Skill voices steal remaining Footstep voices
    for (std::uint32_t i = 0; i < 4u; ++i)
    {
        SYN_CHECK(engine.Play3dSoundWithPriority(94300u + i, {90.0f, 0.0f, 0.0f}, ear, 2.5f, 5.0f,
                                                 VoicePriority::Skill));
    }
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Footstep), 0u);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Skill), 4u);
    SYN_CHECK_EQ(engine.Metrics().voicesStolen, 10u);

    // A low-priority Footstep cannot steal Combat/Skill voices
    SYN_CHECK(!engine.Play3dSoundWithPriority(94400u, {5.0f, 0.0f, 0.0f}, ear, 3.0f, 2.0f, VoicePriority::Footstep));
    SYN_CHECK(engine.Metrics().voicesCulledByCap >= 1u);

    // A Critical voice (e.g., Nuclear / Transport Ship / Monster death) steals Combat voice cleanly
    SYN_CHECK(engine.Play3dSoundWithPriority(94500u, {100.0f, 0.0f, 0.0f}, ear, 3.5f, 3.0f, VoicePriority::Critical));
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Critical), 1u);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Combat), 5u);

    // Critical 2D Nuclear siren / UI chimes also steal lower-priority Combat voices during mass war
    SYN_CHECK(engine.PlayNuclearSirenSound(0u, 3.7f));
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Critical), 2u);
    SYN_CHECK_EQ(engine.ActiveVoiceCountAtPriority(VoicePriority::Combat), 4u);
}

SYN_TEST(AudioEngine, Wave3DayNightEbpAmbientAndFullSfxCatalog)
{
    // 1. .EBP Day/Night ambient loop transitions (flag 0x10 = DayOnly, 0x20 = NightOnly)
    {
        AudioEngine engine;
        assets::EbpFile ebp{};
        ebp.soundNames.emplace_back(".\\Snd\\ambience\\Beep_00.wav");
        ebp.soundNames.emplace_back(".\\Snd\\ambience\\Ship_00.wav");
        ebp.soundNames.emplace_back(".\\Snd\\ambience\\Ship_01.wav");

        assets::EbpSoundPlacement spDay{};
        spDay.soundDefId = 0u;
        spDay.flag = 1u | 0x10u; // Sphere + DayOnly
        spDay.scale = 200.0f;
        spDay.pos = {10.0f, 0.0f, 0.0f};
        ebp.soundPlacements.push_back(spDay);

        assets::EbpSoundPlacement spNight{};
        spNight.soundDefId = 1u;
        spNight.flag = 1u | 0x20u; // Sphere + NightOnly
        spNight.scale = 200.0f;
        spNight.pos = {-10.0f, 0.0f, 0.0f};
        ebp.soundPlacements.push_back(spNight);

        assets::EbpSoundPlacement spAlways{};
        spAlways.soundDefId = 2u;
        spAlways.flag = 1u; // Sphere + Always
        spAlways.scale = 200.0f;
        spAlways.pos = {0.0f, 0.0f, 15.0f};
        ebp.soundPlacements.push_back(spAlways);

        const std::vector<AmbientEmitter> emitters = engine.LoadAmbientEmittersFromEbp(ebp);
        SYN_REQUIRE(emitters.size() == 3u);
        SYN_CHECK_EQ(emitters[0].timeOfDay, AmbientTimeOfDay::DayOnly);
        SYN_CHECK_EQ(emitters[1].timeOfDay, AmbientTimeOfDay::NightOnly);
        SYN_CHECK_EQ(emitters[2].timeOfDay, AmbientTimeOfDay::Always);

        const core::Vec3 ear{0.0f, 0.0f, 0.0f};
        // Midday (12:00): DayOnly + Always active (2), NightOnly silent
        engine.SetWorldTimeOfDay(12.0f);
        SYN_CHECK(!engine.IsNightTime());
        SYN_CHECK(std::abs(engine.AmbientDayBlend() - 1.0f) < 1e-4f);
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(emitters, ear, 1.0f), 2u);

        // Dusk transition (18:00): both day & night partially blended + Always (3)
        engine.SetWorldTimeOfDay(18.0f);
        SYN_CHECK(engine.IsNightTime());
        SYN_CHECK(std::abs(engine.AmbientDayBlend() - 0.5f) < 1e-4f);
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(emitters, ear, 2.0f), 3u);

        // Midnight (23:00): NightOnly + Always active (2), DayOnly stopped
        engine.SetWorldTimeOfDay(23.0f);
        SYN_CHECK(engine.IsNightTime());
        SYN_CHECK(engine.AmbientDayBlend() == 0.0f);
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(emitters, ear, 3.0f), 2u);
    }

    // 2. Full Wave-3 SFX catalog triggers (Skill/Force cast/hit/buff, Craft/Combine, UTS/Mail, Transport Ship horn)
    {
        AudioEngine engine;
        const core::Vec3 pos{20.0f, 0.0f, 0.0f};
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};

        SYN_CHECK(engine.PlaySkillCastSound(0u, pos, ear, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x30000000u);
        SYN_CHECK(engine.PlaySkillHitSound(0u, pos, ear, 1.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x30000003u);
        SYN_CHECK(engine.PlayForceCastSound(0u, pos, ear, 1.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 100u);
        SYN_CHECK(engine.PlayForceBuffSound(0u, pos, ear, 1.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 101u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayCraftSound(true, 3.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CraftSuccess));
        SYN_CHECK(engine.PlayCraftSound(false, 3.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CraftFail));
        SYN_CHECK(engine.PlayCombineSound(true, 3.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CombineSuccess));
        SYN_CHECK(engine.PlayCombineSound(false, 3.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CombineFail));
        engine.Step(0.5f);

        SYN_CHECK(engine.PlayUtsChimeSound(false, 4.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::TradeOrInvite));
        SYN_CHECK(engine.PlayUtsChimeSound(true, 4.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::LootItem));
        SYN_CHECK(engine.PlayMailChimeSound(4.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::MessengerAlert));
        SYN_CHECK(engine.PlayTransportShipHornSound(true, 4.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::TransportShipDepart));
        SYN_CHECK(engine.PlayTransportShipHornSound(false, pos, ear, 5.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::TransportShipArrive));
    }

    // 3. Real install WaveList.spt resolution for all Wave-3 SFX triggers (incl. Ship_00/01 horn fallback)
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 12> wave3Ids{{
            install.ResolveSkillCastSoundId(0u),
            install.ResolveSkillHitSoundId(0u),
            install.ResolveSkillHitSoundId(1u),
            install.ResolveForceCastSoundId(0u),
            install.ResolveForceBuffSoundId(0u),
            static_cast<std::uint32_t>(UiSoundId::CraftSuccess),
            static_cast<std::uint32_t>(UiSoundId::CraftFail),
            static_cast<std::uint32_t>(UiSoundId::MessengerAlert),
            install.ResolveNuclearSoundId(0u),
            install.ResolveNuclearSoundId(2u),
            install.ResolveTransportShipHornSoundId(true),
            install.ResolveTransportShipHornSoundId(false),
        }};
        for (const std::uint32_t id : wave3Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
    }
}

SYN_TEST(AudioEngine, Wave4BgmDuckingSmoothAttackHoldAndRelease)
{
    AudioEngine engine;
    engine.PlayTitleBgm();
    SYN_CHECK(!engine.DuckingState().active);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 1.0f) < 1e-4f);

    // 1. Boss SMS auto-ducks BGM smoothly down to ~0.30, holds, then restores smoothly back to 1.0
    SYN_CHECK(engine.PlayBossSmsSound(1.0f));
    SYN_CHECK(engine.DuckingState().active);
    SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::BossSms);
    engine.Step(0.05f);
    const float midAttackGain = engine.EffectiveBgmDuckGain();
    SYN_CHECK(midAttackGain < 0.99f && midAttackGain > 0.30f);

    engine.Step(0.25f);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 0.30f) < 1e-3f);

    // 2. Deeper Nuclear Warning overrides Boss SMS floor (0.30 -> 0.18) and extends hold
    SYN_CHECK(engine.PlayNuclearSirenSound(0u, 1.5f));
    SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::NuclearWarning);
    SYN_CHECK(engine.DuckingState().targetGain <= 0.19f);
    engine.Step(0.25f);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 0.18f) < 1e-3f);

    // 3. After hold expires, BGM smoothly restores to 1.0
    engine.Step(4.5f);
    SYN_CHECK(engine.EffectiveBgmDuckGain() > 0.18f);
    engine.Step(2.5f);
    SYN_CHECK(!engine.DuckingState().active);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 1.0f) < 1e-4f);

    // 4. Patriarch broadcast & LevelUp fanfare ducking + explicit ClearBgmDuck smooth release
    SYN_CHECK(engine.PlayPatriarchBroadcastSound(10.0f));
    SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::PatriarchBroadcast);
    engine.Step(0.30f);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 0.25f) < 1e-3f);
    engine.ClearBgmDuck();
    engine.Step(2.0f);
    SYN_CHECK(!engine.DuckingState().active);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 1.0f) < 1e-4f);

    SYN_CHECK(engine.PlayLevelUpSound(1u, 13.0f));
    SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::LevelUpFanfare);
    engine.Step(0.25f);
    SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 0.35f) < 1e-3f);
}

SYN_TEST(AudioEngine, Wave4EnvironmentalZoneProfilesAndMapHelperAttenuation)
{
    AudioEngine engine;
    SYN_CHECK_EQ(engine.EnvironmentZone(), AudioEnvironmentZone::Outdoor);

    const AudioEnvironmentProfile outdoor = AudioEngine::GetEnvironmentProfile(AudioEnvironmentZone::Outdoor);
    const AudioEnvironmentProfile interior = AudioEngine::GetEnvironmentProfile(AudioEnvironmentZone::Interior);
    const AudioEnvironmentProfile dungeon = AudioEngine::GetEnvironmentProfile(AudioEnvironmentZone::Dungeon);
    const AudioEnvironmentProfile cragMine = AudioEngine::GetEnvironmentProfile(AudioEnvironmentZone::CragMine);

    // Distinct LPF cutoff & reverb profiles across all 4 zones
    SYN_CHECK(outdoor.lowPassCutoffHz > interior.lowPassCutoffHz);
    SYN_CHECK(interior.lowPassCutoffHz > dungeon.lowPassCutoffHz);
    SYN_CHECK(dungeon.lowPassCutoffHz > cragMine.lowPassCutoffHz);
    SYN_CHECK(outdoor.reverbWetMix < interior.reverbWetMix);
    SYN_CHECK(interior.reverbWetMix < dungeon.reverbWetMix);
    SYN_CHECK(dungeon.reverbWetMix < cragMine.reverbWetMix);

    // Attenuation curve shaping: Interior damps faster than Outdoor; Dungeon/CragMine carry farther
    AmbientEmitter emitter{};
    emitter.soundId = 95001u;
    emitter.position = {0.0f, 0.0f, 0.0f};
    emitter.radius = 200.0f;
    emitter.innerRadius = 40.0f;
    const core::Vec3 midListener{120.0f, 0.0f, 0.0f};
    const float attenOut = AudioEngine::ComputeEnvironmentalAttenuation(emitter, midListener, outdoor);
    const float attenIn = AudioEngine::ComputeEnvironmentalAttenuation(emitter, midListener, interior);
    const float attenDun = AudioEngine::ComputeEnvironmentalAttenuation(emitter, midListener, dungeon);
    const float attenMine = AudioEngine::ComputeEnvironmentalAttenuation(emitter, midListener, cragMine);
    SYN_CHECK(attenIn < attenOut);
    SYN_CHECK(attenDun > attenOut);
    SYN_CHECK(attenMine > attenDun);

    // MapHelper zone transitions switch environmental profile automatically
    assets::MapHelperSpt helpers{};
    assets::MapHelperRecord hqInterior{};
    hqInterior.name = "Bellato_HQ_Interior";
    hqInterior.flags = assets::kMapHelperMusic | assets::kMapHelperInterior;
    hqInterior.id = 2;
    hqInterior.bbMin = {-40.0f, -20.0f, -40.0f};
    hqInterior.bbMax = {40.0f, 20.0f, 40.0f};
    helpers.records.push_back(hqInterior);

    assets::MapHelperRecord bdZone{};
    bdZone.name = "Battle_Dungeon_Hall";
    bdZone.flags = assets::kMapHelperMusic;
    bdZone.id = 10;
    bdZone.bbMin = {100.0f, -20.0f, -40.0f};
    bdZone.bbMax = {180.0f, 20.0f, 40.0f};
    helpers.records.push_back(bdZone);

    assets::MapHelperRecord mineZone{};
    mineZone.name = "Crag_Mine_Core";
    mineZone.flags = assets::kMapHelperMusic;
    mineZone.id = 8;
    mineZone.bbMin = {250.0f, -20.0f, -40.0f};
    mineZone.bbMax = {350.0f, 20.0f, 40.0f};
    helpers.records.push_back(mineZone);

    (void)engine.UpdateMapMusicZone({0.0f, 0.0f, 0.0f}, helpers);
    SYN_CHECK_EQ(engine.EnvironmentZone(), AudioEnvironmentZone::Interior);
    SYN_CHECK(engine.ActiveEnvironmentProfile().lowPassCutoffHz < 5000.0f);

    (void)engine.UpdateMapMusicZone({140.0f, 0.0f, 0.0f}, helpers);
    SYN_CHECK_EQ(engine.EnvironmentZone(), AudioEnvironmentZone::Dungeon);

    (void)engine.UpdateMapMusicZone({300.0f, 0.0f, 0.0f}, helpers);
    SYN_CHECK_EQ(engine.EnvironmentZone(), AudioEnvironmentZone::CragMine);

    // Exiting all MapHelper boxes reverts to Outdoor on field map 0
    (void)engine.UpdateMapMusicZone({-500.0f, 0.0f, 0.0f}, helpers);
    SYN_CHECK_EQ(engine.EnvironmentZone(), AudioEnvironmentZone::Outdoor);
}

SYN_TEST(AudioEngine, Wave4SfxCatalogParityAndRealInstallResolution)
{
    // 1. Synthetic trigger parity for all Wave 4 SFX catalog helpers
    {
        AudioEngine engine;
        const core::Vec3 pos{25.0f, 0.0f, 0.0f};
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};

        SYN_CHECK(engine.PlayClassChangeSound(0u, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ClassChangeBellato));
        SYN_CHECK(engine.PlayClassChangeSound(1u, 1.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ClassChangeCora));
        SYN_CHECK(engine.PlayClassChangeSound(2u, 1.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ClassChangeAccretia));
        SYN_CHECK(engine.PlayQuestCompleteSound(1.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::QuestComplete));
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayGuildWarSound(0u, 3.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::GuildWarStart));
        SYN_CHECK(engine.PlayGuildWarSound(2u, 3.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::GuildWarEnd));
        SYN_CHECK(engine.PlaySiegeModeSound(0u, pos, ear, 3.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::SiegeModeEnter));
        SYN_CHECK(engine.PlaySiegeModeSound(2u, pos, ear, 3.8f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::SiegeModeExit));
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayAutoMineSound(0u, pos, ear, 5.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::AutoMineDrill));
        SYN_CHECK(engine.PlayAutoMineSound(1u, pos, ear, 5.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::AutoMineExtract));
        SYN_CHECK(engine.PlayCashShopSound(true, 5.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CashShopSuccess));
        SYN_CHECK(engine.PlayExchangeSound(true, 5.8f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ExchangeSuccess));
        SYN_CHECK(engine.PlayCashShopSound(false, 6.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ActionDenied));
    }

    // 2. Real install WaveList.spt resolution & on-disk WAV decode verification for every Wave 4 SFX
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 16> wave4Ids{{
            install.ResolveClassChangeSoundId(0u),
            install.ResolveClassChangeSoundId(1u),
            install.ResolveClassChangeSoundId(2u),
            install.ResolveQuestCompleteSoundId(),
            install.ResolveLevelUpSoundId(0u),
            install.ResolveLevelUpSoundId(1u),
            install.ResolveLevelUpSoundId(2u),
            install.ResolveGuildWarSoundId(0u),
            install.ResolveGuildWarSoundId(2u),
            install.ResolveSiegeModeSoundId(0u),
            install.ResolveSiegeModeSoundId(1u),
            install.ResolveSiegeModeSoundId(2u),
            install.ResolveAutoMineSoundId(0u),
            install.ResolveAutoMineSoundId(2u),
            install.ResolveCashShopSoundId(true),
            install.ResolveExchangeSoundId(true),
        }};
        for (const std::uint32_t id : wave4Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
    }
}

SYN_TEST(AudioEngine, Wave5SurfaceFootstepClassifierAndRealWaveResolution)
{
    // 1. ClassifyFootstepSurface across .R3M material/texture names, water flag, and map/env fallbacks
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("sette_desert_dirt01.dds", 6u, false), FootstepSurface::Dirt);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("crag_rock_cobble.dds", 3u, false), FootstepSurface::Stone);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("acc_hq_metal_grate.dds", 2u, false), FootstepSurface::Metal);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("cora_lake_water_00.dds", 1u, false), FootstepSurface::Water);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("bel_meadow_grass_02.dds", 0u, false), FootstepSurface::Grass);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("bel_meadow_grass_02.dds", 0u, true), FootstepSurface::Water);

    // Fallback when material name is empty/unknown: respects envZone and mapIndex
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("", 0u, false, AudioEnvironmentZone::CragMine),
                 FootstepSurface::Stone);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("", 0u, false, AudioEnvironmentZone::Interior),
                 FootstepSurface::Metal);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("", 2u, false, AudioEnvironmentZone::Outdoor),
                 FootstepSurface::Metal);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("", 0u, false, AudioEnvironmentZone::Outdoor),
                 FootstepSurface::Grass);
    SYN_CHECK_EQ(AudioEngine::ClassifyFootstepSurface("", 6u, false, AudioEnvironmentZone::Outdoor),
                 FootstepSurface::Dirt);

    // 2. Distinct WaveList.spt IDs for all 5 surfaces x (walk, run) + PlayFootstepForMaterial playback
    {
        AudioEngine engine;
        const core::Vec3 pos{12.0f, 0.0f, 0.0f};
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};

        const std::array<FootstepSurface, 5> surfaces{{
            FootstepSurface::Dirt,
            FootstepSurface::Stone,
            FootstepSurface::Metal,
            FootstepSurface::Water,
            FootstepSurface::Grass,
        }};
        std::array<std::uint32_t, 10> ids{};
        std::size_t k = 0;
        for (const FootstepSurface s : surfaces)
        {
            ids[k++] = engine.ResolveFootstepSoundId(s, false);
            ids[k++] = engine.ResolveFootstepSoundId(s, true);
        }
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            for (std::size_t j = i + 1; j < ids.size(); ++j)
            {
                SYN_CHECK(ids[i] != ids[j]);
            }
        }

        SYN_CHECK(engine.PlayFootstepForMaterial("acc_platform_steel_deck", false, false, pos, ear, 1.0f));
        SYN_CHECK_EQ(engine.LastFootstepSurface(), FootstepSurface::Metal);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), engine.ResolveFootstepSoundId(FootstepSurface::Metal, false));

        SYN_CHECK(engine.PlayFootstepForMaterial("dungeon_stone_floor", true, false, pos, ear, 1.3f));
        SYN_CHECK_EQ(engine.LastFootstepSurface(), FootstepSurface::Stone);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), engine.ResolveFootstepSoundId(FootstepSurface::Stone, true));

        SYN_CHECK(engine.PlayFootstepForMaterial("cora_grass_01", false, false, pos, ear, 1.6f));
        SYN_CHECK_EQ(engine.LastFootstepSurface(), FootstepSurface::Grass);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), engine.ResolveFootstepSoundId(FootstepSurface::Grass, false));

        SYN_CHECK_EQ(std::string(FootstepSurfaceName(FootstepSurface::Metal)), std::string("Metal"));
        SYN_CHECK_EQ(std::string(EnvironmentZoneName(AudioEnvironmentZone::CragMine)), std::string("CragMine"));
    }

    // 3. Real install verification: all 10 surface footstep IDs resolve & decode to real on-disk WAVs
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<FootstepSurface, 5> surfaces{{
            FootstepSurface::Dirt,
            FootstepSurface::Stone,
            FootstepSurface::Metal,
            FootstepSurface::Water,
            FootstepSurface::Grass,
        }};
        for (const FootstepSurface s : surfaces)
        {
            SYN_CHECK(install.ResolveAndCacheSample(install.ResolveFootstepSoundId(s, false)));
            SYN_CHECK(install.ResolveAndCacheSample(install.ResolveFootstepSoundId(s, true)));
        }
    }
}

SYN_TEST(AudioEngine, Wave5AudioStatsTelemetrySnapshotForDebugOverlay)
{
    AudioEngine engine;
    engine.PlayTitleBgm();
    engine.SetEnvironmentZone(AudioEnvironmentZone::Dungeon);

    const core::Vec3 ear{0.0f, 0.0f, 0.0f};
    // Fill 10 low-priority footsteps, then trigger a Critical voice to force 1 voice steal
    for (std::uint32_t i = 0; i < kMaxConcurrentVoices; ++i)
    {
        SYN_CHECK(engine.Play3dSoundWithPriority(96000u + i, {30.0f + static_cast<float>(i) * 2.0f, 0.0f, 0.0f}, ear,
                                                 1.0f, 4.0f, VoicePriority::Footstep));
    }
    SYN_CHECK(engine.PlayBossSmsSound(1.5f)); // Steals 1 footstep & triggers BossSms BGM ducking
    engine.Step(0.25f);                     // UI voice finishes (0.25s), opening 1 slot
    SYN_CHECK(engine.PlaySurfaceFootstepSound(FootstepSurface::Metal, false, {10.0f, 0.0f, 0.0f}, ear, 2.0f));

    const AudioStats stats = engine.Stats();
    SYN_CHECK_EQ(stats.activeVoices, kMaxConcurrentVoices);
    SYN_CHECK(stats.voicesStolen >= 1u);
    SYN_CHECK_EQ(stats.bgmTrackName, std::string("Title.mp3"));
    SYN_CHECK(stats.duckGain < 0.99f && stats.duckGain >= 0.29f);
    SYN_CHECK_EQ(stats.envZone, AudioEnvironmentZone::Dungeon);
    SYN_CHECK_EQ(stats.xaudioReady, engine.IsXAudio2Active());
    SYN_CHECK_EQ(stats.lastFootstepSurface, FootstepSurface::Metal);
}

SYN_TEST(AudioEngine, Wave6DynamicCombatIntensityBgmStateMachine)
{
    AudioEngine engine;
    engine.RegisterBgm(5u, "Snd/BGM/Field04.mp3");
    engine.SetZoneBgm(4u, false);
    engine.Step(2.0f);
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Calm);
    SYN_CHECK(!engine.IsBattleBgmActive());

    // Configure custom engage/cooldown/return timings
    CombatBgmConfig cfg{};
    cfg.engageCrossfadeSec = 0.20f;
    cfg.outOfCombatCooldownSec = 6.0f;
    cfg.returnCrossfadeSec = 3.0f;
    cfg.aggroTriggerThreshold = 0.30f;
    engine.SetCombatBgmConfig(cfg);

    // Sub-threshold graze builds intensity without abruptly triggering battle BGM
    engine.NotifyCombatIntensity(0.15f, 1u);
    SYN_CHECK(!engine.IsBattleBgmActive());
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Calm);
    SYN_CHECK(engine.CombatBgm().intensity >= 0.14f);

    // Crossing aggro threshold engages battle BGM with smooth crossfade
    engine.NotifyCombatIntensity(0.40f, 3u);
    SYN_CHECK(engine.IsBattleBgmActive());
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Engaging);
    SYN_CHECK(engine.CurrentBgmCrossfade() < 0.01f);
    SYN_CHECK_EQ(engine.CombatBgm().nearbyHostiles, 3u);

    // Mid-crossfade stays Engaging, then reaches Active
    engine.Step(0.10f);
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Engaging);
    SYN_CHECK(engine.CurrentBgmCrossfade() > 0.40f && engine.CurrentBgmCrossfade() < 0.60f);
    engine.Step(0.15f);
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Active);
    SYN_CHECK(engine.CurrentBgmCrossfade() >= 0.99f);

    // Out-of-combat cooldown enters CoolingDown then smoothly crossfades back to Field BGM (no abrupt cut)
    engine.Step(3.0f);
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::CoolingDown);
    SYN_CHECK(engine.IsBattleBgmActive());

    engine.Step(3.0f);
    SYN_CHECK(!engine.IsBattleBgmActive());
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::Calm);
    SYN_CHECK_EQ(engine.CurrentBgmPath(), std::string("Snd/BGM/Field04.mp3"));
    SYN_CHECK(engine.CurrentBgmCrossfade() < 0.01f); // Smooth 3s return crossfade started from 0
    engine.Step(1.5f);
    SYN_CHECK(engine.CurrentBgmCrossfade() > 0.45f && engine.CurrentBgmCrossfade() < 0.55f);
    engine.Step(1.6f);
    SYN_CHECK(engine.CurrentBgmCrossfade() >= 0.99f);

    // ExitCombatSmoothly expedites return cleanly
    engine.NotifyCombatAction();
    SYN_CHECK(engine.IsBattleBgmActive());
    engine.ExitCombatSmoothly(0.25f);
    SYN_CHECK_EQ(engine.CombatBgm().state, CombatBgmState::CoolingDown);
    engine.Step(0.30f);
    SYN_CHECK(!engine.IsBattleBgmActive());
    SYN_CHECK_EQ(engine.Stats().combatBgmState, CombatBgmState::Calm);
}

SYN_TEST(AudioEngine, Wave6WeatherAmbientLoopAndEnvironmentModulation)
{
    AudioEngine engine;
    SYN_CHECK_EQ(engine.WeatherAudio().type, WeatherAudioType::Clear);
    SYN_CHECK(!engine.WeatherAudio().playing);
    SYN_CHECK_EQ(std::string(WeatherAudioTypeName(WeatherAudioType::Rain)), std::string("Rain"));

    // 1. Outdoor rain ramps smoothly up to target intensity * ambient gain
    engine.SetEnvironmentZone(AudioEnvironmentZone::Outdoor);
    engine.SetWeatherAudio(WeatherAudioType::Rain, 0.80f, 1.0f);
    engine.Step(0.40f);
    SYN_CHECK(engine.WeatherAudio().playing);
    const float midRampGain = engine.WeatherAudio().effectiveGain;
    SYN_CHECK(midRampGain > 0.05f);
    engine.Step(1.0f);
    const float fullOutdoorRain = engine.WeatherAudio().effectiveGain;
    SYN_CHECK(fullOutdoorRain > midRampGain);
    SYN_CHECK(std::abs(fullOutdoorRain - 0.80f * engine.EffectiveAmbientGain()) < 1e-3f);

    // 2. Moving Interior muffles rain cleanly (~28%); Dungeon drops further (~8%); CragMine silences Rain
    engine.SetEnvironmentZone(AudioEnvironmentZone::Interior);
    engine.Step(0.05f);
    const float interiorRain = engine.WeatherAudio().effectiveGain;
    SYN_CHECK(interiorRain > 0.0f && interiorRain < fullOutdoorRain * 0.4f);

    engine.SetEnvironmentZone(AudioEnvironmentZone::Dungeon);
    engine.Step(0.05f);
    const float dungeonRain = engine.WeatherAudio().effectiveGain;
    SYN_CHECK(dungeonRain > 0.0f && dungeonRain < interiorRain);

    engine.SetEnvironmentZone(AudioEnvironmentZone::CragMine);
    engine.Step(0.05f);
    SYN_CHECK(!engine.WeatherAudio().playing);
    SYN_CHECK(engine.WeatherAudio().effectiveGain <= 0.001f);

    // Ash/volcanic weather retains subtle subterranean rumble inside CragMine
    engine.SetWeatherAudio(WeatherAudioType::Ash, 1.0f, 0.5f);
    engine.Step(0.6f);
    SYN_CHECK(engine.WeatherAudio().playing);
    SYN_CHECK(engine.WeatherAudio().effectiveGain > 0.05f);

    // Telemetry snapshot reflects active weather
    const AudioStats stats = engine.Stats();
    SYN_CHECK_EQ(stats.weatherType, WeatherAudioType::Ash);
    SYN_CHECK(stats.weatherGain > 0.05f);

    // Clearing weather smoothly ramps down to silent
    engine.SetWeatherAudio(WeatherAudioType::Clear, 0.0f, 0.5f);
    engine.Step(0.6f);
    SYN_CHECK(!engine.WeatherAudio().playing);
    SYN_CHECK(engine.WeatherAudio().effectiveGain == 0.0f);

    // 3. Real install verification: Rain/Snow/Wind/Ash weather loops resolve & decode on disk
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        const std::array<WeatherAudioType, 4> types{{
            WeatherAudioType::Rain,
            WeatherAudioType::Snow,
            WeatherAudioType::Wind,
            WeatherAudioType::Ash,
        }};
        for (const WeatherAudioType wt : types)
        {
            SYN_CHECK(install.ResolveAndCacheSample(AudioEngine::ResolveWeatherWaveId(wt)));
        }
    }
}

SYN_TEST(AudioEngine, Wave7SocialEmoteRoutingOptionProfileAndScreenFadeDucking)
{
    // 1. CGUIOptionWindow volume & mute profile binding + round-trip export
    {
        AudioEngine engine;
        OptionAudioProfile opt{};
        opt.masterVolume = 0.85f;
        opt.bgmVolume = 0.60f;
        opt.sfxVolume = 0.75f;
        opt.ambientVolume = 0.50f;
        opt.masterMuted = false;
        opt.bgmMuted = false;
        opt.sfxMuted = false;
        opt.ambientMuted = true;
        opt.muteWhisperChime = true;
        opt.muteSocialAlerts = false;

        engine.ApplyOptionAudioProfile(opt);
        const OptionAudioProfile rt = engine.ExportOptionAudioProfile();
        SYN_CHECK(std::abs(rt.masterVolume - 0.85f) < 1e-4f);
        SYN_CHECK(std::abs(rt.bgmVolume - 0.60f) < 1e-4f);
        SYN_CHECK(std::abs(rt.sfxVolume - 0.75f) < 1e-4f);
        SYN_CHECK(std::abs(rt.ambientVolume - 0.50f) < 1e-4f);
        SYN_CHECK(rt.ambientMuted);
        SYN_CHECK(rt.muteWhisperChime);
        SYN_CHECK(!rt.muteSocialAlerts);

        // Whisper chime respects muteWhisperChime while Party/Guild/RaceOrder alerts still play
        SYN_CHECK(!engine.PlaySocialNotificationSound(SocialNotificationSound::WhisperChime, 1.0f));
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::PartyAlert, 1.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::TradeOrInvite));
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::GuildAlert, 1.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::GmNotice));
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::RaceOrderAlert, 1.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EventNoticeAlt));
        SYN_CHECK(engine.DuckingState().active);
        SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::PatriarchBroadcast);

        // Unmute whisper + mute social alerts
        opt.muteWhisperChime = false;
        opt.muteSocialAlerts = true;
        engine.ApplyOptionAudioProfile(opt);
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::WhisperChime, 1.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::MessengerAlert));
        SYN_CHECK(!engine.PlaySocialNotificationSound(SocialNotificationSound::PartyAlert, 1.6f));
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::EmotionMark, 1.7f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EmotionMark));
        SYN_CHECK(engine.PlaySocialNotificationSound(SocialNotificationSound::MonsterMark, 1.8f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::MonsterMark));
    }

    // 2. Native Emote/Gesture SFX formula (sub_789000) & Loading/Screen-Fade Audio Ducking
    {
        AudioEngine engine;
        const core::Vec3 pos{18.0f, 0.0f, 0.0f};
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};

        SYN_CHECK_EQ(engine.ResolveEmoteSoundId(0u, 0u, 0u), 2742000u); // Bellato Male Emotion_01
        SYN_CHECK_EQ(engine.ResolveEmoteSoundId(1u, 0u, 0u), 2742003u); // Bellato Female Emotion_01
        SYN_CHECK_EQ(engine.ResolveEmoteSoundId(4u, 2u, 1u), 2742043u); // Accretia Emotion_03 variant 1
        SYN_CHECK_EQ(engine.ResolveEmoteSoundId(0u, 7u, 0u), 2742120u); // Slot 7 blank -> Emotion_09
        SYN_CHECK(engine.PlayEmoteSound(2u, 4u, pos, ear, 2.0f, 0u));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), engine.ResolveEmoteSoundId(2u, 4u, 0u));
        SYN_CHECK(engine.PlayEmoteSound(4u, 0u, 2.3f, 0u));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), engine.ResolveEmoteSoundId(4u, 0u, 0u));

        // Loading / Screen-Fade audio ducking (DrawFadeScreen / CGUILoadingWindow)
        engine.SetWeatherAudio(WeatherAudioType::Rain, 1.0f, 0.25f);
        engine.Step(0.30f);
        const float fullRainGain = engine.WeatherAudio().effectiveGain;
        SYN_CHECK(fullRainGain > 0.50f);

        engine.SetScreenFadeDucking(1.0f);
        SYN_CHECK(std::abs(engine.ScreenFadeAudioGain() - 0.15f) < 1e-4f);
        SYN_CHECK(engine.WeatherAudio().effectiveGain < fullRainGain * 0.25f);

        engine.BeginLoadingScreenDuck(2.0f);
        SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::LoadingScreenFade);
        engine.Step(0.30f);
        SYN_CHECK(engine.EffectiveBgmDuckGain() <= 0.16f);

        engine.EndLoadingScreenDuck();
        SYN_CHECK(std::abs(engine.ScreenFadeAudioGain() - 1.0f) < 1e-4f);
        engine.Step(1.5f);
        SYN_CHECK(!engine.DuckingState().active);
        SYN_CHECK(std::abs(engine.EffectiveBgmDuckGain() - 1.0f) < 1e-4f);
    }

    // 3. Real install WaveList.spt verification for social alerts & all 5 race/sex emotes
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<SocialNotificationSound, 7> socialKinds{{
            SocialNotificationSound::WhisperChime,
            SocialNotificationSound::PartyAlert,
            SocialNotificationSound::GuildAlert,
            SocialNotificationSound::RaceOrderAlert,
            SocialNotificationSound::BriefingAlert,
            SocialNotificationSound::EmotionMark,
            SocialNotificationSound::MonsterMark,
        }};
        for (const SocialNotificationSound k : socialKinds)
        {
            SYN_CHECK(install.ResolveAndCacheSample(install.ResolveSocialNotificationSoundId(k)));
        }
        for (std::uint8_t raceSex = 0u; raceSex < 5u; ++raceSex)
        {
            SYN_CHECK(install.ResolveAndCacheSample(install.ResolveEmoteSoundId(raceSex, 0u, 0u)));
            SYN_CHECK(install.ResolveAndCacheSample(install.ResolveEmoteSoundId(raceSex, 7u, 0u)));
        }
    }
}

SYN_TEST(AudioEngine, Wave8EventSoundCueDispatchAndRtMovieSoundCueHooks)
{
    // 1. EventSound.edf runtime cue registry, duck-typed BindEventSoundTable, 2D/3D dispatch & BGM ducking
    {
        struct MockEventSoundRecord
        {
            std::uint32_t index = 0;
            std::uint32_t soundId = 0;
            std::string relativePath{};
            float volumeScale = 1.0f;
            bool is3d = false;
            bool duckBgm = false;
        };
        struct MockEventSoundTable
        {
            std::vector<MockEventSoundRecord> records;
        };

        MockEventSoundTable table{};
        table.records.push_back(MockEventSoundRecord{
            101u, static_cast<std::uint32_t>(UiSoundId::EventNotice), "", 1.0f, false, true});
        table.records.push_back(MockEventSoundRecord{
            202u, 0u, ".\\Snd\\ambience\\Beep_00.wav", 0.9f, true, false});

        AudioEngine engine;
        engine.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
        SYN_CHECK_EQ(engine.BindEventSoundTable(table), 2u);
        SYN_CHECK_EQ(engine.RegisteredEventSoundCueCount(), 2u);

        const auto found202 = engine.FindEventSoundCue(202u);
        SYN_REQUIRE(found202.has_value());
        SYN_CHECK(found202->soundId != 0u);
        SYN_CHECK_EQ(found202->relativePath, std::string("Snd/ambience/Beep_00.wav"));

        // 2D dispatch with BGM ducking
        SYN_CHECK(engine.DispatchEventSoundCue(101u, 1.0f, true));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EventNotice));
        SYN_CHECK(engine.DuckingState().active);
        SYN_CHECK_EQ(engine.DuckingState().reason, AudioDuckReason::BossSms);

        // 3D dispatch in range vs out of range + unknown code rejection
        SYN_CHECK(engine.DispatchEventSoundCue3d(202u, {30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), found202->soundId);
        SYN_CHECK(!engine.DispatchEventSoundCue3d(202u, {500.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 2.0f));
        SYN_CHECK(!engine.DispatchEventSoundCue(9999u, 2.5f));

        engine.ClearEventSoundCues();
        SYN_CHECK_EQ(engine.RegisteredEventSoundCueCount(), 0u);
    }

    // 2. RTMovie .cam cutscene sound cues (*frame one-shot + actor-attached wav/wav_dist continuous loop)
    {
        struct MockMovieCue
        {
            float frame = 0.0f;
            std::uint32_t soundId = 0;
            std::string wav{};
            float wavDist = 0.0f; // 0 -> defaults to native 200.0f (sub_8BEF40 L738493)
            core::Vec3 position{};
            bool is3d = false;
            bool loopWhileInRange = false;
        };
        struct MockMovieScript
        {
            std::vector<MockMovieCue> soundCues;
        };

        MockMovieScript script{};
        // Intentionally unsorted frames to verify deterministic sort by triggerFrame
        script.soundCues.push_back(MockMovieCue{
            60.0f, static_cast<std::uint32_t>(UiSoundId::GuildWarStart), "", 0.0f, {}, false, false});
        script.soundCues.push_back(MockMovieCue{
            15.0f, 0u, ".\\Snd\\ambience\\Wind_00.wav", 180.0f, {40.0f, 0.0f, 0.0f}, true, true});
        script.soundCues.push_back(MockMovieCue{
            30.0f, static_cast<std::uint32_t>(UiSoundId::NuclearLaunch), "", 150.0f, {25.0f, 0.0f, 0.0f}, true, false});

        AudioEngine engine;
        engine.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
        SYN_CHECK_EQ(engine.BindMovieScriptSoundCues(script), 3u);
        SYN_CHECK_EQ(engine.MovieSoundCueCount(), 3u);
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 0u);

        // Before frame 15: nothing fires
        SYN_CHECK_EQ(engine.StepMovieSoundCues(10.0f, {0.0f, 0.0f, 0.0f}, 1.0f), 0u);
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 0u);

        // At 0.5s (15.0 frames): looping actor wav engages in range
        SYN_CHECK_EQ(engine.StepMovieSoundCuesAtTime(0.5f, {0.0f, 0.0f, 0.0f}, 1.5f), 1u);
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 1u);

        // At 1.0s (30.0 frames): looping wav remains active + frame-30 3D one-shot fires
        SYN_CHECK_EQ(engine.StepMovieSoundCuesAtTime(1.0f, {0.0f, 0.0f, 0.0f}, 2.0f), 2u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::NuclearLaunch));
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 2u);

        // At 2.0s (60.0 frames) moving far from actor (300u > wav_dist 180u): loop stops, 2D frame-60 fires
        SYN_CHECK_EQ(engine.StepMovieSoundCuesAtTime(2.0f, {300.0f, 0.0f, 0.0f}, 3.0f), 1u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::GuildWarStart));
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 3u);

        // Reset allows clean cutscene replay
        engine.ResetMovieSoundCues();
        SYN_CHECK_EQ(engine.FiredMovieSoundCueCount(), 0u);
        SYN_CHECK_EQ(engine.StepMovieSoundCues(16.0f, {0.0f, 0.0f, 0.0f}, 4.0f), 1u);
    }

    // 3. Real install WAV verification for EventSound & RTMovie path auto-registration
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        install.RegisterEventSoundCue(EventSoundCueEntry{501u, 0u, "Snd/ambience/Thunder_00.wav", 1.0f, false, false});
        const auto cue = install.FindEventSoundCue(501u);
        SYN_REQUIRE(cue.has_value());
        SYN_CHECK(install.ResolveAndCacheSample(cue->soundId));

        const std::array<MovieSoundCue, 1> movieCues{{
            {0.0f, 0u, "Snd/ambience/Ship_00.wav", 200.0f, {10.0f, 0.0f, 0.0f}, true, false, false},
        }};
        install.LoadMovieSoundCues(movieCues);
        SYN_CHECK_EQ(install.StepMovieSoundCues(1.0f, {0.0f, 0.0f, 0.0f}, 1.0f), 1u);
        SYN_CHECK(install.ResolveAndCacheSample(install.LastTriggeredSoundId()));
    }
}
} // namespace synaptix::audio::tests
