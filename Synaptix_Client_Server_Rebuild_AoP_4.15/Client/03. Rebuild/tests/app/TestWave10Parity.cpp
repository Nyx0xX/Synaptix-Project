#include "TestHarness.h"

#include "audio/AudioEngine.h"
#include "data/tables/RaceClassAndChatCommands.h"
#include "net/codecs/CodecsWave10.h"
#include "net/codecs/ServerErrorsWave10.h"
#include "render/Wave10RenderParity.h"
#include "ui/UiSystem.h"
#include "ui/UiWave10Types.h"
#include "world/WorldWave10Combat.h"
#include "world/WorldWave10Systems.h"

#include <array>
#include <vector>

SYN_TEST(PlaySession, Wave10FullEndToEndIntegrationParity)
{
    // 1. Data: RaceClassAndChatCommands
    const auto raceName = synaptix::data::GetRaceClassName(0u, 0u, 0u);
    SYN_CHECK(raceName.has_value());

    // 2. Net: ServerErrorsWave10 + Multi-target whisper
    const auto econErr = synaptix::net::ResolveEconomyOrNpcError(1u);
    SYN_CHECK(econErr.stringId != 0u);
    const auto elecErr = synaptix::net::ResolveElectionOrVoteError(1u);
    SYN_CHECK(elecErr.stringId != 0u);
    const auto wParsed = synaptix::net::ParseWhisperCommand("'Alice,Bob hello team");
    SYN_REQUIRE(wParsed.Ok());
    SYN_CHECK_EQ(wParsed.Value().recipients.size(), std::size_t(2));

    // 3. World: WorldWave10Systems + WorldWave10Combat
    synaptix::world::NpcClickContext npcCtx{};
    npcCtx.npcSerial = 50u;
    const auto npcGate = synaptix::world::EvaluateNpcClickInteraction(npcCtx);
    SYN_CHECK(npcGate.openedDialog);

    synaptix::world::AvatarYawTurnInput yawIn{};
    yawIn.avatarPos = {0.0f, 0.0f, 0.0f};
    yawIn.targetPos = {100.0f, 0.0f, 0.0f};
    yawIn.dtSeconds = 0.5f;
    const auto yawOut = synaptix::world::StepAvatarYawTurn(yawIn);
    SYN_CHECK(yawOut.allowed);

    synaptix::world::MauModel156FxState mau156{};
    synaptix::world::MauModel156Input mauIn{};
    mauIn.moveSpeedRatio = 1.0f;
    const auto mauRes = mau156.Step(mauIn);
    SYN_CHECK(mauRes.thrusterPlaying);

    // 4. Render: Wave10RenderParity
    synaptix::render::MagicEffectRuntimeManager mgr;
    synaptix::render::SiegeMultiMuzzleRequest sReq{};
    const auto sRes = synaptix::render::DispatchSiegeOrMultiMuzzleEffect(mgr, sReq);
    SYN_CHECK(sRes.dispatched);
    synaptix::render::EquipObjectVisualState eqVis{};
    SYN_CHECK(synaptix::render::UpdateEquipObjectVisual(eqVis, 0));

    // 5. UI & Audio: KeyMap, OreSplit, CashShopBasket, MAU-156 thruster & UI SFX
    const auto keys = synaptix::ui::UiSystem::LoadKeyMapIniOrDefault("");
    SYN_CHECK(!keys.empty());
    const auto split = synaptix::ui::UiSystem::EvaluateOreInventorySplit(0x8311u, 10u, 4u);
    SYN_CHECK(split.valid);
    SYN_CHECK_EQ(split.splitQty, 4u);

    synaptix::audio::AudioEngine audio;
    SYN_CHECK(audio.ResolveMauModel156ThrusterSoundId() != 0u);
    SYN_CHECK(audio.ResolveOreInventoryCueSoundId(synaptix::audio::OreInventoryCueKind::SplitStack) != 0u);
    SYN_CHECK(audio.ResolveCashShopBasketCueSoundId(synaptix::audio::CashShopBasketCueKind::CheckoutSuccess) != 0u);
    SYN_CHECK(audio.ResolveQbiCursorCueSoundId(synaptix::audio::QbiCursorCueKind::ClickConfirm) != 0u);
}
