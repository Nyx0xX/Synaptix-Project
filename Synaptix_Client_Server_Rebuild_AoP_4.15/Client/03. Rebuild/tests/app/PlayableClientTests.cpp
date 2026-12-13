#include "TestHarness.h"

#include "app/CommandLine.h"
#include "app/InteractivePlaySession.h"
#include "app/UnarrangedAvatarManager.h"
#include "app/Window.h"
#include "app/modes/ClientAppInternal.h"
#include "assets/MapFiles.h"
#include "assets/Wave7AssetHelpers.h"
#include "audio/AudioEngine.h"
#include "core/GameSettingIni.h"
#include "data/tables/CombatDamageFormulas.h"
#include "data/tables/DropAndExpFormulas.h"
#include "data/tables/PvpAndChatRules.h"
#include "render/Wave7PreviewRenderer.h"
#include "net/CryptFrame.h"
#include "net/LoginClient.h"
#include "render/BatchedVfxRenderer.h"
#include "render/PngWriter.h"
#include "render/RenderDevice.h"
#include "ui/UiSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"

#include <windows.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

using synaptix::app::InputEvent;
using synaptix::app::InputEventKind;
using synaptix::app::ParseCommandLine;
using synaptix::app::PlayCamera;
using synaptix::app::PlayInputActions;
using synaptix::app::PlayInputController;

namespace
{
class MockLoginTransport final : public synaptix::net::ITransport
{
public:
    std::vector<std::vector<std::uint8_t>> sentFrames;
    std::vector<std::uint8_t> rxBuffer;

    synaptix::core::Result<void> Connect(std::uint32_t, std::uint16_t) override { return {}; }
    void Close() noexcept override {}
    bool IsConnected() const noexcept override { return true; }

    synaptix::core::Result<void> Send(std::span<const std::uint8_t> bytes) override
    {
        sentFrames.emplace_back(bytes.begin(), bytes.end());
        return {};
    }

    synaptix::core::Result<std::size_t> Receive(std::span<std::uint8_t> out) override
    {
        const std::size_t n = std::min(out.size(), rxBuffer.size());
        if (n > 0)
        {
            std::memcpy(out.data(), rxBuffer.data(), n);
            rxBuffer.erase(rxBuffer.begin(), rxBuffer.begin() + static_cast<std::ptrdiff_t>(n));
        }
        return n;
    }

    void PushPlain(std::uint8_t type, std::uint8_t subType, std::span<const std::uint8_t> payload)
    {
        const auto frame = synaptix::net::BuildPlainFrame(type, subType, payload);
        rxBuffer.insert(rxBuffer.end(), frame.begin(), frame.end());
    }
};
} // namespace

SYN_TEST(PlayableClient, CameraOrbitZoomAndScreenRayIntersection)
{
    PlayCamera cam;
    const float initialPitch = cam.pitch;
    cam.Orbit(100.0f, 50.0f);
    SYN_CHECK(cam.yaw > 0.0f);
    SYN_CHECK(cam.pitch > initialPitch);

    cam.Zoom(240.0f, 900.0f);
    SYN_CHECK(cam.distance < 180.0f);
    cam.Zoom(-5000.0f, 900.0f);
    SYN_CHECK(cam.distance <= 900.0f);

    const synaptix::core::Vec3 focus{100.0f, 50.0f, -200.0f};
    synaptix::core::Vec3 origin{};
    synaptix::core::Vec3 dir{};
    cam.ScreenPointToRay(640, 360, 1280, 720, focus, 1280.0f / 720.0f, origin, dir);
    synaptix::core::Vec3 hit{};
    SYN_REQUIRE(PlayCamera::IntersectHorizontalPlane(origin, dir, focus.y, hit));
    SYN_CHECK(std::abs(hit.x - focus.x) < 10.0f);
    SYN_CHECK(std::abs(hit.z - focus.z) < 10.0f);
}

SYN_TEST(PlayableClient, LoginManualWorldSelectAndLobbyUiQuads)
{
    MockLoginTransport transport;
    synaptix::net::LoginClient client(transport);
    SYN_REQUIRE(client.BeginConnect(0x0100007Fu, 10001u, "tester", "pass", 0, 0, false));
    SYN_CHECK_EQ(transport.sentFrames.size(), std::size_t(1)); // [21,12]

    const std::uint8_t cryptKey[2]{3u, 5u};
    transport.PushPlain(21, 13, cryptKey);
    SYN_REQUIRE(client.Pump());
    SYN_CHECK_EQ(client.State(), synaptix::net::LoginState::LoginSent);

    const std::uint8_t loginRes[5]{0u, 0x2A, 0x00, 0x00, 0x00};
    transport.PushPlain(21, 4, loginRes);
    SYN_REQUIRE(client.Pump());
    SYN_CHECK_EQ(client.State(), synaptix::net::LoginState::WorldListRequested);

    // [21,6] with 1 world "Novus"
    const std::uint8_t worldList[]{0u, 0u, 0u, 1u, 1u, 5u, 'N', 'o', 'v', 'u', 's', 0u};
    transport.PushPlain(21, 6, worldList);
    SYN_REQUIRE(client.Pump());
    // Must pause at WorldListReceived when autoSelectWorld == false!
    SYN_CHECK_EQ(client.State(), synaptix::net::LoginState::WorldListReceived);
    SYN_REQUIRE(client.Worlds().size() == 1u);
    SYN_CHECK_EQ(client.Worlds()[0].name, std::string("Novus"));

    SYN_REQUIRE(client.SelectWorld(0));
    SYN_CHECK_EQ(client.State(), synaptix::net::LoginState::SelectWorldSent);

    synaptix::ui::UiSystem ui;
    ui.SetScreen(synaptix::ui::UiScreen::Login);
    synaptix::ui::LoginUiState loginUi{};
    loginUi.username = "tester";
    loginUi.passwordMasked = "****";
    synaptix::ui::HudSnapshot snap{};
    snap.loginUi = &loginUi;
    std::vector<synaptix::render::UiQuadInstance> quads;
    const auto m = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(m.totalQuads > 10u);
}

SYN_TEST(PlayableClient, InputControllerWasdFocusLossChatAndHotkeys)
{
    const auto parsed = ParseCommandLine({L"--play", L"--auto-play"});
    SYN_REQUIRE(parsed);
    SYN_CHECK(parsed.Value().playMode);
    SYN_CHECK(parsed.Value().autoPlay);

    PlayCamera cam;
    PlayInputController ctrl;

    std::vector<InputEvent> events;
    events.push_back(InputEvent{InputEventKind::KeyDown, 'W', 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::KeyDown, VK_TAB, 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::KeyDown, VK_F1, 0, 0, 0, true});
    const PlayInputActions act = ctrl.ProcessEvents(events, false, cam, 900.0f);
    SYN_CHECK(act.tabTarget);
    SYN_CHECK_EQ(act.hotbarSlot, std::uint8_t(0));
    const synaptix::core::Vec3 dir = ctrl.ComputeMoveDirection(0.0f);
    SYN_CHECK(dir.z < -0.5f);

    // Focus loss clears held keys
    events.clear();
    events.push_back(InputEvent{InputEventKind::ActivateApp, 0, 0, 0, 0, false});
    (void)ctrl.ProcessEvents(events, false, cam, 900.0f);
    const synaptix::core::Vec3 stopped = ctrl.ComputeMoveDirection(0.0f);
    SYN_CHECK_EQ(stopped.x, 0.0f);
    SYN_CHECK_EQ(stopped.z, 0.0f);

    // Chat typing + submit (and mouse clicks still reach UI while chat is focused)
    events.clear();
    events.push_back(InputEvent{InputEventKind::MouseMove, 0, 420, 310, 0, true});
    events.push_back(InputEvent{InputEventKind::MouseButtonDown, 0, 420, 310, 0, true});
    events.push_back(InputEvent{InputEventKind::CharUtf16, L'h', 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::CharUtf16, L'i', 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::KeyDown, VK_RETURN, 0, 0, 0, true});
    const PlayInputActions chatAct = ctrl.ProcessEvents(events, true, cam, 900.0f);
    SYN_CHECK(chatAct.submitChat);
    SYN_CHECK(chatAct.leftClick);
    SYN_CHECK_EQ(chatAct.clickX, 420);
    SYN_CHECK_EQ(chatAct.clickY, 310);
    SYN_CHECK_EQ(ctrl.PointerState().mouseX, 420.0f);
    SYN_CHECK_EQ(ctrl.PointerState().mouseY, 310.0f);
    SYN_CHECK_EQ(ctrl.ChatDraft(), std::string("hi"));
}

SYN_TEST(PlayableClient, Gm14DropInLaunchPortalsLootNpcDialogAndRaceSpecials)
{
    const auto startParsed = ParseCommandLine({L"start"});
    SYN_REQUIRE(startParsed);
    SYN_CHECK(startParsed.Value().launcherMode);

    PlayCamera cam;
    PlayInputController ctrl;
    std::vector<InputEvent> events;
    events.push_back(InputEvent{InputEventKind::KeyDown, 'X', 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::KeyDown, 'G', 0, 0, 0, true});
    events.push_back(InputEvent{InputEventKind::KeyDown, 'V', 0, 0, 0, true});
    const PlayInputActions act = ctrl.ProcessEvents(events, false, cam, 900.0f);
    SYN_CHECK(act.pickupLoot);
    SYN_CHECK(act.toggleNpcDialog);
    SYN_CHECK(act.toggleRaceSpecials);

    synaptix::ui::UiSystem ui;
    ui.SetScreen(synaptix::ui::UiScreen::InGameHud);
    ui.OnHotkey(synaptix::ui::UiHotkey::ToggleNpcDialog);
    ui.OnHotkey(synaptix::ui::UiHotkey::ToggleRaceSpecials);
    SYN_CHECK(ui.Settings().showNpcDialog);
    SYN_CHECK(ui.Settings().showRaceSpecials);

    synaptix::world::EndgameSystems endgame;
    synaptix::world::MauUnitSlot mauSlot{};
    mauSlot.owned = true;
    mauSlot.frameCode = 1u;
    endgame.RegisterMauSlot(0u, mauSlot);
    (void)endgame.MountMau(0u);
    (void)endgame.SummonAnimus(synaptix::world::AnimusClass::Paimon, 0xA001u, 45);
    (void)endgame.DeploySiegeKit(1u, 100u);
    (void)endgame.DeployGuardTower();
    (void)endgame.StartMining(0u, 0u);

    synaptix::ui::HudSnapshot snap{};
    snap.viewportWidth = 1920;
    snap.viewportHeight = 1080;
    snap.endgame = &endgame;
    snap.npcDialog.npcSerial = 5001u;
    snap.npcDialog.npcName = "PORTAL KEEPER";
    snap.npcDialog.questIndex = 12u;
    snap.npcDialog.portalIndex = 2u;

    const auto clickHit = [&](synaptix::ui::UiHitKind kind) -> synaptix::ui::UiAction
    {
        ui.RebuildHitRects(snap);
        for (const auto& r : ui.LastHitRects())
        {
            if (r.kind == kind)
            {
                return ui.HandleMouseDown(r.x + r.w * 0.5f, r.y + r.h * 0.5f, 0u, snap);
            }
        }
        return {};
    };

    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::NpcOpenShop).kind, synaptix::ui::UiActionKind::NpcOpenShop);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::NpcOpenBank).kind, synaptix::ui::UiActionKind::NpcOpenBank);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::NpcAcceptQuest).kind, synaptix::ui::UiActionKind::NpcAcceptQuest);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::NpcCompleteQuest).kind,
                 synaptix::ui::UiActionKind::NpcCompleteQuest);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::NpcPortalWarp).kind, synaptix::ui::UiActionKind::NpcPortalWarp);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::SpecialMauToggle).kind,
                 synaptix::ui::UiActionKind::SpecialMauToggle);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::SpecialAnimusToggle).kind,
                 synaptix::ui::UiActionKind::SpecialAnimusToggle);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::SpecialSiegeToggle).kind,
                 synaptix::ui::UiActionKind::SpecialSiegeToggle);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::SpecialTowerDeploy).kind,
                 synaptix::ui::UiActionKind::SpecialTowerDeploy);
    SYN_CHECK_EQ(clickHit(synaptix::ui::UiHitKind::SpecialMineToggle).kind,
                 synaptix::ui::UiActionKind::SpecialMineToggle);

    std::vector<synaptix::render::UiQuadInstance> quads;
    const auto m = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(m.totalQuads > 100u);
    SYN_CHECK(m.totalQuads <= synaptix::render::kMaxUiQuadInstances);

    synaptix::core::Log devLog;
    synaptix::app::WindowDesc wdesc{};
    wdesc.clientWidth = 1920;
    wdesc.clientHeight = 1080;
    wdesc.hidden = true;
    if (auto win = synaptix::app::Window::Create(wdesc); win)
    {
        synaptix::render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = win.Value()->NativeHandle();
        rdesc.width = win.Value()->ClientWidth();
        rdesc.height = win.Value()->ClientHeight();
        rdesc.enableDebugLayer = true;
        if (auto dev = synaptix::render::RenderDevice::Create(rdesc, devLog); dev)
        {
            {
                synaptix::render::UiQuadRenderer uiRenderer;
                SYN_REQUIRE(uiRenderer.Initialize(*dev.Value()).Ok());
                const float clear[4]{0.04f, 0.06f, 0.10f, 1.0f};
                dev.Value()->BeginFrame(clear);
                SYN_REQUIRE(uiRenderer.Draw(*dev.Value(), 1920u, 1080u, quads).Ok());
                char* capPath = nullptr;
                std::size_t capLen = 0;
                if (_dupenv_s(&capPath, &capLen, "SYNAPTIX_GM14_HUD_CAPTURE_PATH") == 0 && capPath != nullptr &&
                    *capPath != '\0')
                {
                    std::uint32_t cw = 0;
                    std::uint32_t ch = 0;
                    if (auto px = dev.Value()->CaptureBackBufferRgba(cw, ch); px)
                    {
                        (void)synaptix::render::WritePng(capPath, cw, ch, px.Value());
                    }
                }
                std::free(capPath);
                SYN_CHECK(dev.Value()->Present(false) != synaptix::render::RenderDevice::PresentResult::DeviceLost);
            }
            const auto dbg = dev.Value()->DrainDebugMessages();
            SYN_CHECK_EQ(dbg.corruption + dbg.error + dbg.warning, 0u);
        }
        win.Value().reset();
        SYN_CHECK_EQ(synaptix::render::ReportLiveGraphicsObjects(devLog), 0u);
    }
}

SYN_TEST(PlayableClient, Wave2ReconcilesWave1EventsAndPopulatesUiData)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);
    synaptix::world::RpgSystems rpg;
    synaptix::world::EndgameSystems endgame;
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&endgame);
    synaptix::ui::UiSystem ui;

    rpg.SetSkillPt(0u, 120u, true);
    rpg.SetForceMasteryPt(2u, 240u, true);

    std::vector<synaptix::net::ZoneEvent> events;
    {
        synaptix::net::BuddyEvent be{};
        be.action = synaptix::net::BuddyEvent::Action::List;
        be.entries.push_back(synaptix::net::BuddyListEntry{"Alice", 101u, true, 1u, 2u});
        events.push_back(synaptix::net::ZoneEvent{be});
    }
    {
        synaptix::net::GuildExtendedEvent ge{};
        ge.action = synaptix::net::GuildExtendedEvent::Action::MemberDownload;
        ge.guildSerial = 500u;
        ge.guildName = "Synaptix";
        ge.grade = 3u;
        ge.dalant = 77777.0;
        ge.members.push_back(synaptix::net::GuildMemberEntry{"Leader", 1u, 50u, 100u, 0, 0u});
        events.push_back(synaptix::net::ZoneEvent{ge});
    }
    {
        synaptix::net::PostEvent pe{};
        pe.action = synaptix::net::PostEvent::Action::NewMail;
        pe.mailSerial = 9001u;
        pe.sender = "GM";
        pe.title = "Welcome";
        pe.gold = 500u;
        events.push_back(synaptix::net::ZoneEvent{pe});
    }
    {
        synaptix::net::DungeonEvent de{};
        de.action = synaptix::net::DungeonEvent::Action::EnterResult;
        de.errCode = 0u;
        de.mapIndex = 12u;
        de.remainingSec = 600u;
        de.killsRemaining = 15u;
        events.push_back(synaptix::net::ZoneEvent{de});
    }
    {
        synaptix::net::PatriarchEvent pat{};
        pat.action = synaptix::net::PatriarchEvent::Action::TaxRate;
        pat.taxRate = 12u;
        events.push_back(synaptix::net::ZoneEvent{pat});
    }
    {
        synaptix::net::NuclearEvent nuc{};
        nuc.action = synaptix::net::NuclearEvent::Action::Warn;
        nuc.raceCode = 1u;
        events.push_back(synaptix::net::ZoneEvent{nuc});
    }

    synaptix::app::ReconcileWave1ZoneEvents(events, sync, endgame, ui, nullptr, 1.0f);

    SYN_REQUIRE(endgame.Buddies().size() == 1u);
    SYN_CHECK_EQ(endgame.Buddies()[0].name, std::string("Alice"));
    SYN_CHECK(endgame.Guild().inGuild);
    SYN_CHECK_EQ(endgame.Guild().name, std::string("Synaptix"));
    SYN_REQUIRE(endgame.Inbox().size() == 1u);
    SYN_CHECK_EQ(endgame.Inbox()[0].mailId, 9001u);
    SYN_CHECK(endgame.Dungeon().inDungeon);
    SYN_CHECK_EQ(endgame.Dungeon().mapIndex, 12u);
    SYN_CHECK_EQ(endgame.Patriarch().taxRatePercent, 12u);

    std::vector<synaptix::ui::SkillEntryUi> skillsUi;
    synaptix::ui::GuildInfoUi guildUi;
    std::vector<synaptix::ui::BuddyEntryUi> buddiesUi;
    std::vector<synaptix::ui::MailEntryUi> mailsUi;
    synaptix::app::BuildWave1UiData(rpg, endgame, skillsUi, guildUi, buddiesUi, mailsUi);

    SYN_CHECK(skillsUi.size() >= 2u);
    SYN_CHECK_EQ(guildUi.guildName, std::string("Synaptix"));
    SYN_CHECK_EQ(buddiesUi.size(), std::size_t(1));
    SYN_CHECK_EQ(mailsUi.size(), std::size_t(1));
}

SYN_TEST(PlayableClient, Wave3EndToEndReconciliationVfxLightsAndAudio)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);
    synaptix::world::RpgSystems rpg;
    synaptix::world::EndgameSystems endgame;
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&endgame);

    std::vector<synaptix::net::ZoneEvent> events;
    {
        synaptix::net::HskWarEvent hsk{};
        hsk.action = synaptix::net::HskWarEvent::Action::WarStart;
        hsk.remainSec = 1800u;
        events.push_back(synaptix::net::ZoneEvent{hsk});
    }
    {
        synaptix::net::NotifyEvent note{};
        note.action = synaptix::net::NotifyEvent::Action::SystemMessage;
        note.code = 42u;
        events.push_back(synaptix::net::ZoneEvent{note});
    }
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(endgame.ChipWar().remainingSec, 1800u);
    SYN_CHECK_EQ(static_cast<int>(sync.LastNotifyAction()), static_cast<int>(synaptix::net::NotifyEvent::Action::SystemMessage));

    std::vector<synaptix::render::VfxQuadInstance> vfx;
    synaptix::render::AppendTargetSelectionRing(vfx, {10.0f, 0.0f, 20.0f}, 14.0f, 0.9f, 0.2f, 0.1f, 0.5f);
    synaptix::render::AppendNuclearBlastRings(vfx, {0.0f, 0.0f, 0.0f}, 60.0f, 0.4f, 0.8f, true);
    std::vector<synaptix::render::DynamicPointLight> lights;
    synaptix::render::ExtractDynamicLightsFromVfx(vfx, {}, lights);
    SYN_CHECK(!lights.empty());
    SYN_CHECK(lights.size() <= synaptix::render::kMaxDynamicPointLights);
}

SYN_TEST(PlayableClient, Wave4ReconciliationShadowVortexAndMacroConfig)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);
    synaptix::world::RpgSystems rpg;
    synaptix::world::EndgameSystems endgame;
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&endgame);

    std::vector<synaptix::net::ZoneEvent> events;
    {
        synaptix::net::GuildWave4Event g4{};
        g4.action = synaptix::net::GuildWave4Event::Action::BattleStart;
        g4.mapIndex = 2u;
        events.push_back(synaptix::net::ZoneEvent{g4});
    }
    {
        synaptix::net::ItemArrangementEvent ia{};
        ia.action = synaptix::net::ItemArrangementEvent::Action::PvpStats;
        ia.kills = 15u;
        ia.pvpPoints = 1234.0;
        events.push_back(synaptix::net::ZoneEvent{ia});
    }
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.Wave4().ClassState().pvpKills, 15u);
    SYN_CHECK(sync.Wave4().GuildState().battle.active);

    std::vector<synaptix::render::VfxQuadInstance> vfx;
    synaptix::render::AppendContactShadow(vfx, {0.0f, 0.0f, 0.0f}, 9.5f, 0.42f);
    synaptix::render::AppendPortalVortex(vfx, {20.0f, 0.0f, 30.0f}, 22.0f, 0.25f, 0.65f, 1.0f, 0.5f);
    synaptix::render::AppendSwordTrailRibbon(vfx, {0.0f, 10.0f, 0.0f}, {0.0f, 22.0f, 0.0f}, {5.0f, 10.0f, 0.0f},
                                             {5.0f, 22.0f, 0.0f}, 0.3f, 0.7f, 1.0f);
    SYN_CHECK_EQ(vfx.size(), std::size_t(4)); // shadow + vortex + glow + ribbon
}

SYN_TEST(PlayableClient, Wave5DebugStatsConColorTooltipAndStealthParity)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);

    // 1. WorldWave5Parity potion cooldowns + stealth & hit-flash
    SYN_CHECK(sync.Wave5().TryUsePotion(synaptix::world::PotionCooldownGroup::HpPotion));
    SYN_CHECK(!sync.Wave5().CanUsePotion(synaptix::world::PotionCooldownGroup::HpPotion));
    SYN_CHECK(sync.Wave5().CanUsePotion(synaptix::world::PotionCooldownGroup::FpPotion));
    sync.Wave5().SetActorStealth(42u, true, 5.0f);
    sync.Wave5().TriggerHitFlash(42u, 0.18f);
    const synaptix::world::ActorControlFlags flags = sync.Wave5().GetActorFlags(42u);
    SYN_CHECK(flags.stealth);
    SYN_CHECK(flags.hitFlashTimerSec > 0.0f);

    // 2. CombatDamageFormulas con-color classification
    const synaptix::data::MonsterConInfo conRed = synaptix::data::ClassifyMonsterDifficulty(13u, 10u);
    SYN_CHECK_EQ(static_cast<int>(conRed.color), static_cast<int>(synaptix::data::MonsterConColor::Red));
    const synaptix::data::MonsterConInfo conSkull = synaptix::data::ClassifyMonsterDifficulty(20u, 10u);
    SYN_CHECK(conSkull.isSkullDanger);

    // 3. AudioEngine surface footstep classifier & AudioStats
    synaptix::audio::AudioEngine audio;
    SYN_CHECK_EQ(static_cast<int>(synaptix::audio::AudioEngine::ClassifyFootstepSurface("water_stream", 0u, true)),
                 static_cast<int>(synaptix::audio::FootstepSurface::Water));
    const synaptix::audio::AudioStats aStats = audio.Stats();
    SYN_CHECK_EQ(aStats.activeVoices, 0u);

    // 4. UiSystem CGUIDebuggingWin DebugOverlayStats & F11 hotkey toggle
    synaptix::ui::UiSystem ui;
    ui.SetScreen(synaptix::ui::UiScreen::InGameHud);
    SYN_CHECK(!ui.Settings().showDebugOverlay);
    ui.OnHotkey(synaptix::ui::UiHotkey::ToggleDebugOverlay);
    SYN_CHECK(ui.Settings().showDebugOverlay);
    synaptix::ui::HudSnapshot snap{};
    snap.fps = 120.0;
    snap.debugStats.avgFrameMs = 8.33f;
    snap.debugStats.p95FrameMs = 10.10f;
    snap.debugStats.drawCalls = 14u;
    snap.debugStats.entities = 32u;
    snap.debugStats.workingSetMb = 256.0f;
    snap.debugStats.audioVoices = aStats.activeVoices;
    std::vector<synaptix::render::UiQuadInstance> quads;
    const synaptix::ui::UiBuildMetrics metrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(metrics.totalQuads > 0u);
}

SYN_TEST(PlayableClient, Wave6NetProbeMapIndexToBspPathResolution)
{
    namespace fs = std::filesystem;
    const fs::path tempRoot = fs::temp_directory_path() / "synaptix_wave6_map_resolve_test";
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    fs::create_directories(tempRoot / "Map" / "Novus_Field", ec);
    {
        std::ofstream f(tempRoot / "Map" / "Novus_Field" / "Novus_Field.bsp", std::ios::binary);
        f << "BSP0";
    }

    const auto r0 = synaptix::app::detail::ResolveNetProbeMapPathsFromEntry(
        tempRoot, "Novus_Field", ".\\Map\\Novus_Field\\Novus_Field.bsp", "Novus.spr");
    SYN_CHECK(r0.valid);
    SYN_CHECK_EQ(r0.mapCode, std::string("Novus_Field"));
    SYN_CHECK(fs::is_regular_file(r0.bspPath, ec));

    const auto r1 = synaptix::app::detail::ResolveNetProbeMapPathsFromEntry(
        tempRoot, "Missing_Map", "Map/Missing_Map/Missing_Map", "Missing.spr");
    SYN_CHECK(!r1.valid);
    SYN_CHECK_EQ(r1.bspPath.extension().string(), std::string(".bsp"));

    const auto rFallback = synaptix::app::detail::ResolveNetProbeMapPathsFromEntry(
        tempRoot, "Novus_Field", "Map/Wrong/Path", "Novus.spr");
    SYN_CHECK(rFallback.valid);

    fs::remove_all(tempRoot, ec);
}

SYN_TEST(PlayableClient, Wave6FullSubsystemIntegrationAndTelemetry)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);
    synaptix::world::EndgameSystems endgame;
    sync.SetEndgameSystems(&endgame);

    // 1. WorldWave6Systems: interpolation, assist target, MacroRunner
    synaptix::world::SpawnDesc mobDesc{};
    mobDesc.kind = synaptix::world::EntityKind::Monster;
    mobDesc.netSerial = 777u;
    mobDesc.position = {30.0f, 0.0f, 0.0f};
    const auto mobId = store.Spawn(mobDesc);
    SYN_CHECK(mobId.IsValid());
    const auto assist = sync.Wave6().AcquireAssistTarget(store, endgame, {0.0f, 0.0f, 0.0f}, 1u, 200.0f);
    SYN_CHECK_EQ(assist.targetSerial, 777u);
    (void)synaptix::world::WorldWave6Systems::StepRemoteEntityInterpolation(store, 0.016f);

    // 2. Data: DropAndExpFormulas
    const auto expInfo = synaptix::data::ComputeLevelUpProgress(10u, 0u, 500.0);
    SYN_CHECK(expInfo.requiredExp > 0.0);
    const auto ptCaps = synaptix::data::LookupPtCaps(0u, 10u);
    SYN_CHECK(ptCaps.melee > 0u);
    const auto risk = synaptix::data::PreviewItemEnhancementRisk(synaptix::data::EnhancementPreviewInput{});
    SYN_CHECK(risk.canAttempt);

    // 3. Render: Weather streaks & Portal beacon beam
    std::vector<synaptix::render::VfxQuadInstance> vfx;
    synaptix::render::AppendWeatherParticles(vfx, {0.0f, 0.0f, 0.0f}, synaptix::render::WeatherKind::Rain, 0.8f, 1.0f);
    synaptix::render::AppendPortalBeaconBeam(vfx, {10.0f, 0.0f, 10.0f}, 90.0f, 10.0f, 0.25f, 0.72f, 1.0f, 0.5f);
    SYN_CHECK(!vfx.empty());

    // 4. Audio: Dynamic combat BGM & weather ambient
    synaptix::audio::AudioEngine audio;
    audio.NotifyCombatIntensity(0.6f, 2u);
    audio.SetWeatherAudio(synaptix::audio::WeatherAudioType::Rain, 0.7f, 0.5f);
    audio.Step(0.05f);
    const auto aStats = audio.Stats();
    SYN_CHECK_EQ(static_cast<int>(aStats.weatherType), static_cast<int>(synaptix::audio::WeatherAudioType::Rain));

    // 5. Assets: SampleLobbyCameraSequence on empty CamFile returns invalid gracefully
    synaptix::assets::CamFile emptyCam{};
    const auto camSample = synaptix::assets::SampleLobbyCameraSequence(emptyCam, 0.5f);
    SYN_CHECK(!camSample.valid);
}

SYN_TEST(PlayableClient, Wave7UnarrangedAvatarManagerStagingAndArrange)
{
    synaptix::app::UnarrangedAvatarManager mgr;
    SYN_CHECK_EQ(mgr.Count(), std::size_t(0));

    synaptix::app::UnarrangedAvatarEntry a{};
    a.serial = 1001u;
    a.level = 0u; // Clamped to 1 matching sub_534C00
    a.raceSexCode = 2u;
    a.dalant = 50000u;
    a.gold = 120u;
    a.name = "CoraMage";
    a.sourceServerName = "Novus-1";
    a.classCode = "CF00";
    mgr.AddUnarrangedAvatar(a);

    SYN_CHECK_EQ(mgr.Count(), std::size_t(1));
    SYN_CHECK_EQ(mgr.PendingCount(), std::size_t(1));
    const auto* found = mgr.FindBySerial(1001u);
    SYN_REQUIRE(found != nullptr);
    SYN_CHECK_EQ(found->level, 1u);
    SYN_CHECK_EQ(std::string(synaptix::app::UnarrangedAvatarManager::RaceGroupName(found->raceSexCode)),
                 std::string("Cora"));
    SYN_CHECK_EQ(std::string(synaptix::app::UnarrangedAvatarManager::BaseClassTagName(found->classCode)),
                 std::string("Spiritualist"));

    SYN_CHECK(mgr.ArrangeAvatar(1001u, 0u));
    SYN_CHECK(!mgr.ArrangeAvatar(1001u, 1u));
    SYN_CHECK_EQ(mgr.PendingCount(), std::size_t(0));

    SYN_CHECK(mgr.RemoveBySerial(1001u));
    SYN_CHECK_EQ(mgr.Count(), std::size_t(0));
}

SYN_TEST(PlayableClient, Wave7FullSubsystemIntegrationAndTelemetry)
{
    synaptix::world::EntityStore store(64);
    synaptix::world::SpatialGrid grid(64.0f, 16);
    synaptix::world::NetWorldSync sync(store, grid, nullptr);
    synaptix::world::CombatSystem combat;
    sync.SetCombatSystem(&combat);

    // 1. WorldWave7Systems: ChatCommandRouter, Movement, PvP guard, EXP recovery
    synaptix::world::ChatRouterContext chatCtx{};
    chatCtx.selfName = "Hero";
    chatCtx.playerLevel = 50;
    chatCtx.inParty = true;
    const auto chatRes = sync.Wave7().ChatRouter().ParseAndValidate("/p hello party", chatCtx);
    SYN_CHECK(chatRes.valid);
    SYN_CHECK_EQ(static_cast<int>(chatRes.kind), static_cast<int>(synaptix::world::ChatSlashKind::Party));
    SYN_CHECK(!synaptix::world::WorldWave7Systems::CanTargetActorPvp(true, true, false, 0u, 1u));

    // 2. Data: PvpAndChatRules
    const auto grade = synaptix::data::ResolvePvpRankGrade(3u, 0u);
    SYN_CHECK_EQ(grade.gradeIndex, 3u);
    synaptix::data::ChatEligibilityContext ectx{};
    ectx.inParty = true;
    ectx.message = "hi";
    SYN_CHECK(synaptix::data::CheckChatChannelEligibility(synaptix::data::ChatChannelKind::Party, ectx).allowed);

    // 3. Render: TalicGlow, MAU thruster, ScreenFadePass color packing
    std::vector<synaptix::render::VfxQuadInstance> vfx;
    const synaptix::core::Vec3 muzzle = synaptix::render::ComputeForwardMuzzlePoint({0.0f, 0.0f, 0.0f}, 0.0f, 8.0f);
    synaptix::render::AppendWeaponTalicGlow(vfx, {0.0f, 10.0f, 0.0f}, muzzle, 3u, 0u, 0.5f);
    synaptix::render::AppendMauChassisAndThrusterVfx(vfx, {0.0f, 0.0f, 0.0f}, 0.0f, 0u, 1u, true, 0.5f);
    SYN_CHECK(!vfx.empty());
    SYN_CHECK_EQ(synaptix::render::ScreenFadePass::PackFadeArgb(0x112233u, 1.0f), 0xFF112233u);

    // 4. Assets: Action slot resolvers
    SYN_CHECK(synaptix::assets::ResolvePlayerActionAnimSlot(synaptix::assets::kActionIdle) >= 0);
    SYN_CHECK(synaptix::assets::ResolveUnitActionAnimSlot(synaptix::assets::kActionMove, true) >= 0);

    // 5. Audio: Social notification, Emote SFX, ScreenFade ducking, OptionAudioProfile
    synaptix::audio::AudioEngine audio;
    SYN_CHECK(audio.ResolveSocialNotificationSoundId(synaptix::audio::SocialNotificationSound::WhisperChime) != 0u);
    SYN_CHECK(audio.ResolveEmoteSoundId(0u, 0u) != 0u);
    audio.SetScreenFadeDucking(0.5f);
    SYN_CHECK(audio.ScreenFadeAudioGain() < 1.0f);
}

SYN_TEST(PlayableClient, Wave8CameraScreenQuakePerlinNoiseAndDecay)
{
    synaptix::app::PlayCamera cam;
    const synaptix::core::Vec3 baseEye = cam.ComputeEye({100.0f, 0.0f, 200.0f});
    cam.TriggerScreenQuake(4.0f, 0.5f, 0.2f);
    cam.StepScreenQuake(0.05f);
    const synaptix::core::Vec3 shakenEye = cam.ComputeEye({100.0f, 0.0f, 200.0f});
    SYN_CHECK(std::abs(shakenEye.x - baseEye.x) > 0.0f || std::abs(shakenEye.y - baseEye.y) > 0.0f);

    cam.StepScreenQuake(0.6f);
    const synaptix::core::Vec3 settledEye = cam.ComputeEye({100.0f, 0.0f, 200.0f});
    SYN_CHECK_EQ(settledEye.x, baseEye.x);
    SYN_CHECK_EQ(settledEye.y, baseEye.y);
    SYN_CHECK_EQ(settledEye.z, baseEye.z);
}
