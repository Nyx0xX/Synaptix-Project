#include "TestHarness.h"

#include "assets/Wave9AssetParsers.h"
#include "audio/AudioEngine.h"
#include "data/tables/QbiAndNpcRules.h"
#include "net/SecurityCheckWave9.h"
#include "net/codecs/CodecsWave9.h"
#include "render/Wave9RenderEffects.h"
#include "ui/UiSystem.h"
#include "world/WorldWave9Geometry.h"
#include "world/WorldWave9Systems.h"

#include <array>
#include <vector>

SYN_TEST(PlaySession, Wave9FullEndToEndIntegrationParity)
{
    // 1. WorldWave9Systems: Avatar 30.0u gate, command dispatch, GM chat, procs
    std::array<synaptix::world::AvatarGateWindowState, 1> gates{
        synaptix::world::AvatarGateWindowState{synaptix::world::AvatarGateWindowId::NpcShop, 10u, true, false, false,
                                               true, false, {50.0f, 0.0f, 0.0f}}};
    const auto closed = synaptix::world::EvaluateAvatarInteractionGates({0.0f, 0.0f, 0.0f}, false, gates);
    SYN_CHECK_EQ(closed.size(), std::size_t(1));
    SYN_CHECK(!gates[0].open);

    const auto cmd = synaptix::world::DispatchAvatarCommand(4864u, 0u, 0u, false, 10u);
    SYN_CHECK_EQ(static_cast<int>(cmd.kind), static_cast<int>(synaptix::world::AvatarCommandResultKind::AttackStart));

    const auto gm = synaptix::world::ParseGmChatPrefixCommand("%town", "GMHero");
    SYN_CHECK(gm.handled);

    // 2. WorldWave9Geometry: BezierCurve3 & Line-of-Sight
    synaptix::world::BezierCurve3 curve;
    const std::array<synaptix::core::Vec3, 3> pts{{{0, 0, 0}, {50, 20, 0}, {100, 0, 0}}};
    SYN_CHECK(curve.Build(pts));
    SYN_CHECK(curve.TotalLength() > 100.0f);

    // 3. Data: QbiAndNpcRules & Assets: Wave9AssetParsers
    const std::string_view scriptSrc = "// comment\n*FOV 60.0\n";
    const auto lexed = synaptix::assets::LexScriptTokens(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(scriptSrc.data()), scriptSrc.size()));
    SYN_CHECK(lexed.Ok());
    SYN_CHECK(lexed.Value().tokens.size() >= 2u);

    // 4. Render: SwordTrace, GroundDrop, MagicEffectRuntimeManager
    synaptix::render::DynamicSwordTraceState trace{};
    std::vector<synaptix::render::VfxQuadInstance> vfx;
    (void)synaptix::render::StepAndBuildSwordTraceRibbon(trace, 0.016f, {10, 10, 0}, 2.0f, {0, 20, -50}, 0.3f, 0.7f,
                                                         1.0f, 0.9f, vfx);
    synaptix::render::MagicEffectRuntimeManager mgr;
    synaptix::render::MagicSpawnRequest req{};
    req.casterPos = {0, 0, 0};
    req.targetPos = {50, 0, 0};
    SYN_CHECK(mgr.DispatchSkillOrForceEffect(req) > 0u);
    std::vector<synaptix::render::DynamicPointLight> lights;
    mgr.StepAll(0.05f, vfx, lights);
    SYN_CHECK(!vfx.empty());

    // 5. Net: SecurityCheckWave9 & CodecsWave9
    synaptix::net::SpeedHackSlotState sec{};
    const std::array<std::uint32_t, 4> key{1u, 2u, 3u, 4u};
    synaptix::net::ArmSpeedChallenge(sec, key, 1000u);
    SYN_CHECK(sec.challengeActive);

    // 6. UI & Audio: PackedIconCell, MacroSystem, Wave9 SFX cues
    const auto icon = synaptix::ui::UiSystem::ResolvePackedIconCell(0x10000009u);
    SYN_CHECK(icon.valid);
    SYN_CHECK_EQ(icon.col, 1u);
    SYN_CHECK_EQ(icon.row, 1u);
    const auto macro = synaptix::ui::UiSystem::ParseMacroSystemCommand("B0 Hello", "Hero");
    SYN_CHECK(macro.valid);

    synaptix::audio::AudioEngine audio;
    SYN_CHECK(audio.ResolveTutorialCueSoundId(synaptix::audio::TutorialCueKind::StepStart) != 0u);
    SYN_CHECK(audio.ResolveQbiPromptSoundId(synaptix::audio::QbiPromptCueKind::NodeOpen) != 0u);
}
