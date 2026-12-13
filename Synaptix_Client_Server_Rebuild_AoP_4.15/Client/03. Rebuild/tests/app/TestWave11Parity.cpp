#include "TestHarness.h"

#include "app/UnarrangedAvatarManager.h"
#include "assets/Wave11AssetLoaders.h"
#include "audio/AudioEngine.h"
#include "data/tables/DataWave11Parity.h"
#include "net/codecs/CodecsWave11.h"
#include "render/Wave11RenderParity.h"
#include "render/Wave7PreviewRenderer.h"
#include "ui/UiSystem.h"
#include "ui/UiWave11Types.h"
#include "world/WorldWave11Actors.h"
#include "world/WorldWave11Avatar.h"
#include "world/WorldWave11Items.h"

SYN_TEST(PlaySession, Wave11FullEndToEndIntegrationParity)
{
    // 1. Data & Assets: Tutorial filename + Trap anim slot
    const auto scpName = synaptix::data::FormatTutorialScriptFilename(0u, 0u);
    SYN_REQUIRE(scpName.has_value());
    SYN_CHECK_EQ(*scpName, std::string("bw.scp"));
    SYN_CHECK(synaptix::assets::ResolveTrapActionAnimSlot(0x10000000u) >= 0);

    // 2. Net: Wave 11 encoders
    const auto equipReq = synaptix::net::EncodeEquipEmbellishRequest(0u, 1u, 2u);
    SYN_CHECK(!equipReq.empty());
    const auto defReward = synaptix::net::MakeDefaultEventSelectRewardRequest();
    SYN_CHECK_EQ(defReward.itemIdx, 0xFFFFFFFFu);

    // 3. World: Wave 11 Items, Avatar rear-check & knockback, Actors
    synaptix::world::CItemData itemA{};
    itemA.tableCode = 6u;
    SYN_CHECK_EQ(static_cast<int>(itemA.GetAttackHandGroup()), 2);
    synaptix::world::SpatialRearCheckInput rearIn{};
    rearIn.attackYawDeg = 0.0f;
    const auto rearRes = synaptix::world::EvaluateSpatialActorRearCheck(rearIn);
    SYN_CHECK_EQ(rearRes.result, -1);

    // 4. Render: Talic socket visuals, target aura, ScreenFadePass
    synaptix::render::TalicSocketVisualState talic{};
    talic.socketActive[0] = 1u;
    talic.socketTalicKind[0] = 1u;
    synaptix::render::ApplyEquippedTalicSocketVisuals(talic);
    SYN_CHECK_EQ(talic.activeSocketCount, 1u);
    SYN_CHECK_EQ(synaptix::render::ScreenFadePass::PackFadeArgb(0x000000u, 0.5f), 0x7F000000u);

    // 5. UI & Audio: ProjectNuclearBombMarker, Wave11Tooltip, PlayNpcActionSound, PlayTrapActionSound
    const auto nuke = synaptix::ui::UiSystem::ProjectNuclearBombMarker(100.0f, 100.0f, 0.0f, 0.0f, 1200.0f);
    SYN_CHECK(nuke.active);
    synaptix::ui::Wave11TooltipInput tipIn{};
    tipIn.itemName = "Beam Saber";
    tipIn.price = 5000u;
    const auto tip = synaptix::ui::UiSystem::FormatWave11ItemTooltip(tipIn);
    SYN_CHECK(!tip.title.empty());

    synaptix::audio::AudioEngine audio;
    (void)audio.PlayNpcActionSound(0u, 0x10000000u, false, {0, 0, 0}, {0, 0, 0}, 1.0f);
    (void)audio.PlayTrapActionSound(0x10000000u, {0, 0, 0}, {0, 0, 0}, 1.0f);

    // 6. App: UnarrangedAvatarManager
    synaptix::app::UnarrangedAvatarManager unarr;
    SYN_CHECK_EQ(unarr.Count(), std::size_t(0));
}
