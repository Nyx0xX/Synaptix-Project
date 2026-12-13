#include "TestHarness.h"

#include "app/Window.h"
#include "assets/MapFiles.h"
#include "audio/AudioEngine.h"
#include "core/Log.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "render/PngWriter.h"
#include "render/RenderDevice.h"
#include "ui/UiSystem.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/RpgSystems.h"

#include <cstdlib>

namespace synaptix::ui::tests
{
SYN_TEST(AudioEngine, VoiceCapSpatialAttenuationBgmCrossfadeAndHeadlessResilience)
{
    audio::AudioEngine audio;
    audio.RegisterWave(260001, "Snd/bullet/hit.wav", false);
    audio.RegisterBgm(5, "Snd/BGM/Field04.mp3");
    SYN_CHECK(audio.ResolveAndCacheSample(260001));

    // Distance attenuation: <= 75 full gain, >= 300 culled
    SYN_CHECK(!audio.Play3dSound(260001, {350.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f));
    SYN_CHECK_EQ(audio.Metrics().voicesCulledByDistance, 1u);

    // Duplicate suppression within 0.2s
    SYN_CHECK(audio.Play3dSound(260001, {20.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f));
    SYN_CHECK(!audio.Play3dSound(260001, {20.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.05f));
    SYN_CHECK_EQ(audio.Metrics().voicesCulledByDuplicate, 1u);

    // Voice cap = 10
    for (std::uint32_t i = 0; i < 15; ++i)
    {
        (void)audio.Play3dSound(260010u + i, {10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 2.0f);
    }
    SYN_CHECK_EQ(audio.Metrics().activeVoices, audio::kMaxConcurrentVoices);
    SYN_CHECK(audio.Metrics().voicesCulledByCap > 0);

    // BGM transitions: Title -> Zone -> Battle -> 18s hold -> Field
    audio.PlayTitleBgm();
    SYN_CHECK_EQ(audio.CurrentBgmPath(), std::string("Snd/BGM/Title.mp3"));
    audio.SetZoneBgm(4, false);
    SYN_CHECK_EQ(audio.CurrentBgmPath(), std::string("Snd/BGM/Field04.mp3"));
    audio.NotifyCombatAction();
    SYN_CHECK(audio.IsBattleBgmActive());
    audio.Step(0.15f);
    SYN_CHECK(audio.CurrentBgmCrossfade() >= 0.99f);
    audio.Step(19.0f);
    SYN_CHECK(!audio.IsBattleBgmActive());

    // No-audio-device & mute resilience
    audio.SetAudioDeviceAvailable(false);
    SYN_CHECK(!audio.PlayUiSound(audio::UiSoundId::ConfirmOk, 25.0f));
    audio.SetAudioDeviceAvailable(true);
    audio.SetMuted(true);
    SYN_CHECK(!audio.PlayUiSound(audio::UiSoundId::ConfirmOk, 25.0f));
}

SYN_TEST(UiSystem, CharCreatePackHotkeysAnd500BotBatchedNameplates)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::CharCreate);
    ui.CharCreate().slotIndex = 1;
    ui.CharCreate().name = "HeroUnit";
    ui.CharCreate().raceSexCode = 2;
    ui.CharCreate().classCode = "CWB0";
    ui.CharCreate().faceIndex = 3;
    ui.CharCreate().hairIndex = 5;
    SYN_CHECK(ui.CharCreate().IsValid());
    SYN_CHECK_EQ(ui.CharCreate().PackBaseShape(), (5u << 16) | (3u << 20));

    ui.SetScreen(ui::UiScreen::InGameHud);
    ui.OnHotkey(ui::UiHotkey::ToggleMinimap);
    SYN_CHECK(!ui.Settings().showMinimap);
    ui.OnHotkey(ui::UiHotkey::ToggleMinimap);
    SYN_CHECK(ui.Settings().showMinimap);
    ui.OnHotkey(ui::UiHotkey::Hotbar3);
    SYN_CHECK_EQ(ui.LastActivatedSlot(), 3u);

    ui.PushChatMessage(1, "GM", "Test chat");
    ui.ShowGmNotice("Chip War Starts", 5.0f);
    SYN_CHECK_EQ(ui.ChatHistory().size(), 1u);
    SYN_CHECK_EQ(ui.GmNoticeText(), std::string("Chip War Starts"));

    world::EntityStore store(1024);
    world::CombatSystem combat;
    std::vector<std::uint32_t> visibleDense;
    visibleDense.reserve(500);
    for (std::uint32_t i = 0; i < 500; ++i)
    {
        world::SpawnDesc d;
        d.kind = world::EntityKind::Player;
        d.netIndex = static_cast<std::uint16_t>(10u + i);
        d.netSerial = 2000u + i;
        d.position = {static_cast<float>(i % 25) * 12.0f - 150.0f, 0.0f,
                      static_cast<float>(i / 25) * 12.0f - 120.0f};
        d.flags = world::EntityFlag::Alive;
        const world::EntityId id = store.Spawn(d);
        visibleDense.push_back(store.DenseIndexOf(id));
    }

    ui::HudSnapshot snap{};
    snap.viewportWidth = 1920;
    snap.viewportHeight = 1080;
    snap.cameraPos = {0.0f, 120.0f, -240.0f};
    snap.viewProj = core::Multiply(
        core::LookAtLH(snap.cameraPos, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
        core::PerspectiveFovLH(1.0471976f, 16.0f / 9.0f, 1.0f, 5000.0f));
    snap.hp = 15000;
    snap.maxHp = 20000;
    snap.store = &store;
    snap.combat = &combat;
    snap.visibleDense = visibleDense;

    std::vector<render::UiQuadInstance> quads;
    const ui::UiBuildMetrics metrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(metrics.nameplatesProjected > 400u);
    SYN_CHECK(metrics.totalQuads > 500u);
#ifdef NDEBUG
    SYN_CHECK(metrics.buildMs <= 2.0);
#else
    SYN_CHECK(metrics.buildMs <= 8.0);
#endif

    // Verify GM-7 Inventory & Quest Tracker panels render cleanly into the same single-pass quad buffer
    world::RpgSystems rpg;
    rpg.SetBalances(50000, 100);
    (void)rpg.ShopBuy(0, 1001, 5, 100);
    (void)rpg.AddOrUpdateQuest(world::RpgQuestEntry{0, 1, 77, {1, 0, 0}, 10, false});
    ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    ui.OnHotkey(ui::UiHotkey::ToggleQuestLog);
    snap.rpg = &rpg;
    const std::uint32_t quadsBeforeRpg = metrics.totalQuads;
    const ui::UiBuildMetrics rpgMetrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(rpgMetrics.totalQuads > quadsBeforeRpg);

    // Verify GM-8 Chip War 3-Chip HUD & Party roster quads
    world::EndgameSystems endgame;
    endgame.StartChipWar(2400);
    endgame.DamageControlChip(0, 25.0f);
    (void)endgame.InviteOrAddPartyMember(world::PartyMemberState{101, "Alpha", 0.8f});
    ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);
    ui.OnHotkey(ui::UiHotkey::TogglePartyGuild);
    snap.endgame = &endgame;
    const ui::UiBuildMetrics cwMetrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(cwMetrics.totalQuads > rpgMetrics.totalQuads);
}

SYN_TEST(UiSystem, InteractiveMouseLobbyDragDropRpgWindowsAndEdfTooltips)
{
    ui::UiSystem ui;
    ui::LoginUiState loginUi{};
    std::vector<ui::WorldChoiceUi> worlds{{0, "Novus", true}, {1, "Solus", true}};
    std::vector<ui::CharSlotUi> chars{{0, "Synaptix", "BWB0", 0, 50, 100000}};

    ui::HudSnapshot snap{};
    snap.viewportWidth = 1920;
    snap.viewportHeight = 1080;
    snap.loginUi = &loginUi;
    snap.worldsUi = worlds;
    snap.charsUi = chars;

    const auto findRect = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };
    const auto centerOf = [](const ui::UiHitRect& r) -> std::pair<float, float>
    {
        return {r.x + r.w * 0.5f, r.y + r.h * 0.5f};
    };

    // 1. Lobby mouse button hits
    ui.SetScreen(ui::UiScreen::Login);
    {
        const auto rPass = findRect(ui::UiHitKind::LoginFieldPass);
        SYN_REQUIRE(rPass.w > 0.0f);
        const auto [px, py] = centerOf(rPass);
        const auto a1 = ui.HandleMouseDown(px, py, 0u, snap);
        SYN_CHECK(a1.consumed);
        SYN_CHECK_EQ(a1.kind, ui::UiActionKind::LobbyFocusField);
        SYN_CHECK_EQ(a1.arg0, 1u);

        const auto rLogin = findRect(ui::UiHitKind::LoginSubmit);
        SYN_REQUIRE(rLogin.w > 0.0f);
        const auto [lx, ly] = centerOf(rLogin);
        const auto a2 = ui.HandleMouseDown(lx, ly, 0u, snap);
        SYN_CHECK_EQ(a2.kind, ui::UiActionKind::LobbyLoginSubmit);
    }

    ui.SetScreen(ui::UiScreen::ServerSelect);
    {
        const auto rSrv = findRect(ui::UiHitKind::ServerRow, 1u);
        SYN_REQUIRE(rSrv.w > 0.0f);
        const auto [sx, sy] = centerOf(rSrv);
        const auto a1 = ui.HandleMouseDown(sx, sy, 0u, snap);
        SYN_CHECK_EQ(a1.kind, ui::UiActionKind::LobbySelectWorld);
        SYN_CHECK_EQ(a1.arg0, 1u);

        const auto rConn = findRect(ui::UiHitKind::ServerConnect);
        const auto [cx, cy] = centerOf(rConn);
        SYN_CHECK_EQ(ui.HandleMouseDown(cx, cy, 0u, snap).kind, ui::UiActionKind::LobbyConnectWorld);
    }

    ui.SetScreen(ui::UiScreen::CharSelect);
    {
        const auto rEnter = findRect(ui::UiHitKind::CharEnter);
        SYN_REQUIRE(rEnter.w > 0.0f);
        const auto [ex, ey] = centerOf(rEnter);
        SYN_CHECK_EQ(ui.HandleMouseDown(ex, ey, 0u, snap).kind, ui::UiActionKind::LobbyEnterWorld);
    }

    ui.SetScreen(ui::UiScreen::CharCreate);
    {
        const auto rRace = findRect(ui::UiHitKind::CreateRaceNext);
        SYN_REQUIRE(rRace.w > 0.0f);
        const auto [rx, ry] = centerOf(rRace);
        SYN_CHECK_EQ(ui.HandleMouseDown(rx, ry, 0u, snap).kind, ui::UiActionKind::LobbyCreateRaceDelta);
    }

    // 2. InGame RPG windows, toolbar toggles, drag-drop & EDF tooltips
    ui.SetScreen(ui::UiScreen::InGameHud);
    world::RpgSystems rpg;
    rpg.SetBalances(100000, 500);
    world::RpgItem sword{};
    sword.serial = 501;
    sword.tableCode = 4; // tbl_code_weapon
    sword.itemIndex = 1;
    sword.equipSlotHint = 5;
    sword.upgradeBits = world::RpgSystems::PackUpgradeBits(4, {1, 1, 1, 1, 0, 0, 0});
    SYN_REQUIRE(rpg.AddItemToBag(sword));
    SYN_REQUIRE(rpg.BeginTrade(777u));
    snap.rpg = &rpg;

    std::unique_ptr<data::LoadedItemNames> loadedItemNames;
    std::unique_ptr<data::LoadedItemTables> loadedItemTables;
    if (ctx.AssetRoot().has_value())
    {
        const std::filesystem::path enPath = *ctx.AssetRoot() / "DataTable" / "en-gb" / "NDItem.edf";
        const std::filesystem::path rootPath = *ctx.AssetRoot() / "DataTable" / "NDItem.edf";
        if (auto names = data::LoadItemNames(std::filesystem::exists(enPath) ? enPath : rootPath); names)
        {
            loadedItemNames = std::move(names).TakeValue();
            snap.itemNames = &loadedItemNames->names;
        }
        if (auto tables = data::LoadItemTables(*ctx.AssetRoot() / "DataTable" / "Item.edf"); tables)
        {
            loadedItemTables = std::move(tables).TakeValue();
            snap.itemTables = &loadedItemTables->tables;
        }
    }

    const ui::UiItemTooltip tip = ui::UiSystem::FormatItemTooltip(sword, snap.itemNames, snap.itemTables);
    SYN_CHECK(!tip.title.empty());
    SYN_CHECK(tip.title.find("+4") != std::string::npos);
    SYN_CHECK(!tip.lines.empty());

    // Open all 6 RPG windows via toolbar clicks (open MORE utility drawer first for Shop/Bank/Upgrade/Trade)
    {
        const auto rMore = findRect(ui::UiHitKind::ToolbarToggle, static_cast<std::uint32_t>(ui::UiHotkey::ToggleUtilityHub));
        SYN_REQUIRE(rMore.w > 0.0f);
        const auto [mx, my] = centerOf(rMore);
        SYN_CHECK(ui.HandleMouseDown(mx, my, 0u, snap).consumed);
        SYN_CHECK(ui.Settings().showUtilityHub);
    }
    for (const ui::UiHotkey hk : {ui::UiHotkey::ToggleInventory, ui::UiHotkey::ToggleCharSheet,
                                  ui::UiHotkey::ToggleShop, ui::UiHotkey::ToggleBank,
                                  ui::UiHotkey::ToggleUpgrade, ui::UiHotkey::ToggleTrade})
    {
        const auto rTb = findRect(ui::UiHitKind::ToolbarToggle, static_cast<std::uint32_t>(hk));
        SYN_REQUIRE(rTb.w > 0.0f);
        const auto [tx, ty] = centerOf(rTb);
        SYN_CHECK(ui.HandleMouseDown(tx, ty, 0u, snap).consumed);
    }
    SYN_CHECK(ui.Settings().showInventory);
    SYN_CHECK(ui.Settings().showCharSheet);
    SYN_CHECK(ui.Settings().showShop);
    SYN_CHECK(ui.Settings().showBank);
    SYN_CHECK(ui.Settings().showUpgrade);
    SYN_CHECK(ui.Settings().showTrade);
    ui.OnHotkey(ui::UiHotkey::ToggleUtilityHub);
    SYN_CHECK(!ui.Settings().showUtilityHub);

    // Drag Bag[0] -> Bag[1]
    {
        const auto r0 = findRect(ui::UiHitKind::BagSlot, 0u);
        const auto r1 = findRect(ui::UiHitKind::BagSlot, 1u);
        SYN_REQUIRE(r0.w > 0.0f && r1.w > 0.0f);
        const auto [x0, y0] = centerOf(r0);
        const auto [x1, y1] = centerOf(r1);
        (void)ui.HandleMouseDown(x0, y0, 0u, snap);
        SYN_CHECK(ui.DragState().active);
        const auto drop = ui.HandleMouseUp(x1, y1, 0u, snap);
        SYN_CHECK_EQ(drop.kind, ui::UiActionKind::BagMove);
        SYN_CHECK_EQ(drop.arg0, 0u);
        SYN_CHECK_EQ(drop.arg1, 1u);
        SYN_REQUIRE(rpg.MoveItem(0u, 1u));
    }

    // Drag Bag[1] -> Equip[5]
    {
        const auto r1 = findRect(ui::UiHitKind::BagSlot, 1u);
        const auto rEq = findRect(ui::UiHitKind::EquipSlot, 5u);
        const auto [x1, y1] = centerOf(r1);
        const auto [xe, ye] = centerOf(rEq);
        (void)ui.HandleMouseDown(x1, y1, 0u, snap);
        const auto drop = ui.HandleMouseUp(xe, ye, 0u, snap);
        SYN_CHECK_EQ(drop.kind, ui::UiActionKind::BagEquip);
        SYN_REQUIRE(rpg.EquipItem(1u, 5u));
    }

    // Hover Equip[5] and build full 1080p frame with all RPG windows + tooltip
    {
        const auto rEq = findRect(ui::UiHitKind::EquipSlot, 5u);
        const auto [xe, ye] = centerOf(rEq);
        snap.pointer.mouseX = xe;
        snap.pointer.mouseY = ye;
        std::vector<render::UiQuadInstance> quads;
        const ui::UiBuildMetrics m = ui.BuildFrameQuads(snap, quads);
        SYN_CHECK(m.totalQuads > 200u);
        SYN_CHECK(m.totalQuads <= render::kMaxUiQuadInstances);
#ifdef NDEBUG
        SYN_CHECK(m.buildMs <= 2.0);
#else
        SYN_CHECK(m.buildMs <= 8.0);
#endif

        // Hardware D3D11 --d3d-debug render of full 6 RPG windows + HD TrueType font + native .SPR icons + EDF tooltip
        core::Log devLog;
        app::WindowDesc wdesc{};
        wdesc.clientWidth = 1920;
        wdesc.clientHeight = 1080;
        wdesc.hidden = true;
        if (auto win = app::Window::Create(wdesc); win)
        {
            render::RenderDeviceDesc rdesc{};
            rdesc.nativeWindow = win.Value()->NativeHandle();
            rdesc.width = win.Value()->ClientWidth();
            rdesc.height = win.Value()->ClientHeight();
            rdesc.enableDebugLayer = true;
            if (auto dev = render::RenderDevice::Create(rdesc, devLog); dev)
            {
                {
                    render::UiQuadRenderer uiRenderer;
                    SYN_REQUIRE(uiRenderer.Initialize(*dev.Value()).Ok());
                    if (ctx.AssetRoot().has_value())
                    {
                        if (snap.itemTables != nullptr)
                        {
                            SYN_CHECK(snap.itemTables->IconIndex(6u, 0u) > 0u);
                            SYN_CHECK(snap.itemTables->ModelCode(6u, 0u) > 0u);
                        }
                        const std::filesystem::path sprPath = *ctx.AssetRoot() / "SpriteImage" / "item.spr";
                        if (std::filesystem::exists(sprPath))
                        {
                            SYN_CHECK(uiRenderer.LoadIconAtlasFromSpr(sprPath));
                            SYN_CHECK(uiRenderer.HasIconAtlas());
                            SYN_CHECK(uiRenderer.LoadedIconCount() >= 64u);
                            SYN_CHECK(uiRenderer.IconGridCols() >= 8u);
                            snap.hasIconAtlas = uiRenderer.HasIconAtlas();
                            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
                            snap.iconGridCols = uiRenderer.IconGridCols();
                            snap.iconGridRows = uiRenderer.IconGridRows();
                        }
                        const std::filesystem::path radarPath =
                            *ctx.AssetRoot() / "SpriteImage" / "common" / "Map" / "Cor_Field.spr";
                        if (std::filesystem::exists(radarPath))
                        {
                            SYN_CHECK(uiRenderer.LoadMinimapRadarFromSpr(radarPath));
                            SYN_CHECK(uiRenderer.HasMinimapRadar());
                            snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
                        }
                        (void)ui.BuildFrameQuads(snap, quads);
                    }
                    const float clear[4]{0.04f, 0.06f, 0.10f, 1.0f};
                    dev.Value()->BeginFrame(clear);
                    const auto drawRes = uiRenderer.Draw(*dev.Value(), dev.Value()->BackBufferWidth(),
                                                         dev.Value()->BackBufferHeight(), quads);
                    SYN_REQUIRE(drawRes.Ok());
                    SYN_CHECK_EQ(drawRes.Value().drawCalls, 1u);
                    char* capPath = nullptr;
                    std::size_t capLen = 0;
                    if (_dupenv_s(&capPath, &capLen, "SYNAPTIX_GM15_UI_CAPTURE_PATH") == 0 && capPath != nullptr &&
                        *capPath != '\0')
                    {
                        std::uint32_t cw = 0;
                        std::uint32_t ch = 0;
                        if (auto px = dev.Value()->CaptureBackBufferRgba(cw, ch); px)
                        {
                            (void)render::WritePng(capPath, cw, ch, px.Value());
                        }
                    }
                    std::free(capPath);
                    SYN_CHECK(dev.Value()->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
                }
                const auto dbg = dev.Value()->DrainDebugMessages();
                SYN_CHECK_EQ(dbg.corruption + dbg.error + dbg.warning, 0u);
            }
            win.Value().reset();
            SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(devLog), 0u);
        }
    }

    // Close topmost windows one by one via Esc
    SYN_CHECK(ui.CloseTopmostWindow());
    SYN_CHECK(!ui.Settings().showTrade);
    SYN_CHECK(ui.CloseTopmostWindow());
    SYN_CHECK(!ui.Settings().showUpgrade);
}

SYN_TEST(AudioEngine, LiveXAudio2SpatialPanAndRealWavDecode)
{
    const float panLeft = audio::AudioEngine::ComputeStereoPan({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
                                                               {-50.0f, 0.0f, 0.0f});
    const float panCenter = audio::AudioEngine::ComputeStereoPan({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
                                                                 {0.0f, 0.0f, 50.0f});
    const float panRight = audio::AudioEngine::ComputeStereoPan({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
                                                                {50.0f, 0.0f, 0.0f});
    SYN_CHECK(panLeft < -0.9f);
    SYN_CHECK(std::abs(panCenter) < 0.01f);
    SYN_CHECK(panRight > 0.9f);

    audio::AudioEngine engine(ctx.AssetRoot().value_or(std::filesystem::path{}));
    engine.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    engine.RegisterWave(260001u, "Snd/bullet/hit.wav", false);
    if (ctx.AssetRoot().has_value())
    {
        (void)engine.ResolveAndCacheSample(260001u);
    }
    SYN_CHECK(engine.Play3dSound(260001u, {35.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, 0.25f));
    SYN_CHECK(engine.LastStereoPan() > 0.5f);
    SYN_CHECK(engine.Metrics().voicesTriggered >= 1u);
    engine.Step(0.30f);
    SYN_CHECK_EQ(engine.Metrics().activeVoices, 0u);

    // GM-20 priority voice stealing under polyphony cap
    for (std::uint32_t i = 0; i < audio::kMaxConcurrentVoices; ++i)
    {
        const float t = 2.0f + 0.25f * static_cast<float>(i);
        SYN_CHECK(engine.Play3dSound(260001u, {200.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, t, 5.0f, false));
    }
    SYN_CHECK(engine.Play3dSound(260001u, {10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 5.0f, 0.5f, true));
    SYN_CHECK(engine.Metrics().voicesStolen >= 1u);
}

SYN_TEST(AudioEngine, Gm15Mp3BgmDecodeAndCrossfade)
{
    audio::AudioEngine engine(ctx.AssetRoot().value_or(std::filesystem::path{}));
    engine.PlayTitleBgm();
    if (ctx.AssetRoot().has_value() && std::filesystem::exists(*ctx.AssetRoot() / "Snd" / "BGM" / "Title.mp3"))
    {
        SYN_CHECK(engine.DecodedBgmBytes() > 0u);
    }
    engine.NotifyCombatAction();
    engine.Step(0.05f);
    SYN_CHECK(engine.IsBattleBgmActive());
}

SYN_TEST(AudioEngine, Gm21InstallSoundListsRealBgmLoopingAndAmbientEmitters)
{
    // 1. Looping flag handling & ambient emitters (works with or without install root)
    {
        audio::AudioEngine synthetic;
        synthetic.RegisterWave(90001u, "Snd/ambience/beep_00.wav", true);
        synthetic.RegisterWave(90002u, "Snd/Interface/Button_00.wav", false);
        SYN_CHECK(synthetic.IsWaveLooping(90001u));
        SYN_CHECK(!synthetic.IsWaveLooping(90002u));

        SYN_CHECK(synthetic.Play3dSound(90001u, {20.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, 0.5f));
        SYN_CHECK_EQ(synthetic.ActiveLoopingVoiceCount(), 1u);
        synthetic.Step(0.6f);
        SYN_CHECK_EQ(synthetic.ActiveLoopingVoiceCount(), 0u);
        SYN_CHECK_EQ(synthetic.Metrics().activeVoices, 0u);

        // Ambient emitters: 2 in-range + 1 out-of-range
        const std::array<audio::AmbientEmitter, 3> emitters{{
            {90010u, {25.0f, 0.0f, 0.0f}, 150.0f, true},
            {90011u, {-60.0f, 0.0f, 0.0f}, 120.0f, true},
            {90012u, {220.0f, 0.0f, 0.0f}, 150.0f, true},
        }};
        SYN_CHECK_EQ(synthetic.UpdateAmbientEmitters(emitters, {0.0f, 0.0f, 0.0f}, 2.0f), 2u);
        SYN_CHECK_EQ(synthetic.Metrics().activeVoices, 2u);
        SYN_CHECK_EQ(synthetic.ActiveLoopingVoiceCount(), 2u);
        const std::uint64_t triggeredAfterFirst = synthetic.Metrics().voicesTriggered;

        // Refreshing in-range emitters next frame keeps them alive without re-triggering
        SYN_CHECK_EQ(synthetic.UpdateAmbientEmitters(emitters, {5.0f, 0.0f, 0.0f}, 2.05f), 2u);
        SYN_CHECK_EQ(synthetic.Metrics().voicesTriggered, triggeredAfterFirst);

        // Moving out of range silences active ambient voices
        SYN_CHECK_EQ(synthetic.UpdateAmbientEmitters(emitters, {500.0f, 0.0f, 0.0f}, 2.10f), 0u);
        SYN_CHECK_EQ(synthetic.Metrics().activeVoices, 0u);
        SYN_CHECK_EQ(synthetic.ActiveLoopingVoiceCount(), 0u);

        // Polyphony cap enforcement across >10 ambient emitters
        std::vector<audio::AmbientEmitter> crowded;
        crowded.reserve(16);
        for (std::uint32_t i = 0; i < 16u; ++i)
        {
            crowded.push_back(audio::AmbientEmitter{91000u + i, {10.0f + static_cast<float>(i) * 4.0f, 0.0f, 0.0f},
                                                    200.0f, true});
        }
        SYN_CHECK_EQ(synthetic.UpdateAmbientEmitters(crowded, {0.0f, 0.0f, 0.0f}, 3.0f), audio::kMaxConcurrentVoices);
        SYN_CHECK_EQ(synthetic.Metrics().activeVoices, audio::kMaxConcurrentVoices);
        SYN_CHECK(synthetic.Metrics().voicesCulledByCap > 0u);
    }

    // 2. Real install waveList.spt, BGMList.spt, and real .MP3 BGM resolution for title/zone/battle
    if (ctx.AssetRoot().has_value())
    {
        audio::AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_CHECK(install.RegisteredWaveCount() > 1000u);
        SYN_CHECK(install.RegisteredBgmCount() > 5u);
        SYN_CHECK(install.LoadInstallSoundLists() > 1000u);

        // Real UI wave resolution from waveList.spt
        SYN_CHECK(install.ResolveAndCacheSample(static_cast<std::uint32_t>(audio::UiSoundId::ButtonClick)));

        // Title BGM resolves to an existing .mp3 file
        install.PlayTitleBgm();
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);

        // Town & field zone BGMs resolve to existing .mp3 files (not missing Zone_XX.mp3)
        install.SetZoneBgm(0u, true);
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);

        install.SetZoneBgm(2u, false);
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);

        install.SetZoneBgm(15u, false);
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);

        // Battle BGM resolves to a real existing battle .mp3 (not missing Battle.mp3)
        install.NotifyCombatAction();
        SYN_CHECK(install.IsBattleBgmActive());
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);

        // Real ambient wave emitter from waveList.spt (2744050 = Snd/ambience/beep_00.wav)
        const std::array<audio::AmbientEmitter, 1> realAmb{{
            {2744050u, {15.0f, 0.0f, 0.0f}, 150.0f, true},
        }};
        SYN_CHECK_EQ(install.UpdateAmbientEmitters(realAmb, {0.0f, 0.0f, 0.0f}, 1.0f), 1u);
        SYN_CHECK_EQ(install.ActiveLoopingVoiceCount(), 1u);
    }
}

SYN_TEST(UiSystem, Gm22NativeSprUiSkinLiveMinimapAndRpgUx)
{
    core::Log log;
    auto winRes = app::Window::Create(app::WindowDesc{L"SynaptixGM22UiTest", 1280u, 720u, true, false, false});
    SYN_REQUIRE(winRes);

    render::RenderDeviceDesc devDesc{};
    devDesc.nativeWindow = winRes.Value()->NativeHandle();
    devDesc.width = 1280u;
    devDesc.height = 720u;
    devDesc.enableDebugLayer = true;
    auto devRes = render::RenderDevice::Create(devDesc, log);
    SYN_REQUIRE(devRes);
    auto dev = std::move(devRes.Value());

    render::UiQuadRenderer uiRenderer;
    SYN_REQUIRE(uiRenderer.Initialize(*dev));

    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);
    ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    ui.OnHotkey(ui::UiHotkey::ToggleCharSheet);

    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.characterName = "SynaptixLead";
    snap.hp = 8500u;
    snap.maxHp = 10000u;
    snap.fp = 3200u;
    snap.maxFp = 4000u;
    snap.sp = 1800u;
    snap.maxSp = 2000u;
    snap.dp = 900u;
    snap.maxDp = 1200u;
    snap.localPos = {0.0f, 0.0f, 0.0f};
    snap.localFacingRad = 0.785398f;
    snap.minimapWorldHalfExtent = 400.0f;

    if (ctx.AssetRoot().has_value())
    {
        SYN_CHECK(uiRenderer.LoadUiSkinFromInstall(*ctx.AssetRoot()));
        SYN_CHECK(uiRenderer.HasUiSkin());
        SYN_CHECK(uiRenderer.LoadedSkinPartCount() >= 6u);
        const auto& sprAtlas = uiRenderer.SpriteAtlas();
        SYN_CHECK(sprAtlas.Loaded());
        SYN_CHECK(sprAtlas.TotalSprites() > 500u);
        SYN_CHECK(sprAtlas.SliceCount() >= 2u);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Login, 6u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Login, 2u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Main, 0u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Main, 3u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Main, 11u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Inventory, 0u, 0u) != nullptr);
        SYN_CHECK(sprAtlas.Find(render::UiSpriteSheet::Common, 0u, 0u) != nullptr);
        snap.spriteAtlas = &sprAtlas;
        SYN_CHECK(uiRenderer.LoadMinimapRadarForMap(*ctx.AssetRoot(), "Cor_Field.spr"));
        SYN_CHECK(uiRenderer.HasMinimapRadar());
        snap.skinAtlas = uiRenderer.SkinAtlas();
        snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();

        const std::filesystem::path iconSpr = *ctx.AssetRoot() / "SpriteImage" / "common" / "item.spr";
        if (std::filesystem::exists(iconSpr) && uiRenderer.LoadIconAtlasFromSpr(iconSpr))
        {
            snap.hasIconAtlas = true;
            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
            snap.iconGridCols = uiRenderer.IconGridCols();
            snap.iconGridRows = uiRenderer.IconGridRows();
        }
    }

    // Live minimap entities: local avatar, party player, monster (targeted), NPC
    world::EntityStore store(64);
    world::SpawnDesc localD{};
    localD.kind = world::EntityKind::Player;
    localD.netSerial = 100u;
    localD.flags = world::EntityFlag::Alive | world::EntityFlag::LocalAvatar;
    (void)store.Spawn(localD);

    world::SpawnDesc partyD{};
    partyD.kind = world::EntityKind::Player;
    partyD.netSerial = 201u;
    partyD.position = {90.0f, 0.0f, 110.0f};
    (void)store.Spawn(partyD);

    world::SpawnDesc monD{};
    monD.kind = world::EntityKind::Monster;
    monD.netSerial = 301u;
    monD.position = {-120.0f, 0.0f, 80.0f};
    const world::EntityId monId = store.Spawn(monD);

    world::SpawnDesc npcD{};
    npcD.kind = world::EntityKind::Npc;
    npcD.netSerial = 401u;
    npcD.position = {60.0f, 0.0f, -95.0f};
    (void)store.Spawn(npcD);

    world::EndgameSystems endgame;
    (void)endgame.InviteOrAddPartyMember(world::PartyMemberState{201u, "Wingman", 0.9f});

    snap.store = &store;
    snap.endgame = &endgame;
    snap.targetUi.hasTarget = true;
    snap.targetUi.serial = 301u;
    snap.targetUi.label = "Flem";
    snap.targetUi.hpRatio = 0.65f;

    // Hotbar cooldown sweep
    world::CombatSystem combat;
    SYN_CHECK(combat.BeginCast(1u, false, 0.0f, 6.0f, monId));
    ui.Step(0.016f, &combat);
    SYN_CHECK(combat.CooldownRemaining(1u) > 0.0f);
    snap.combat = &combat;

    // RPG inventory + drag-drop ghost
    world::RpgSystems rpg;
    rpg.SetBalances(250000u, 500u);
    world::RpgItem bagItem{};
    bagItem.serial = 77u;
    bagItem.tableCode = 6u;
    bagItem.itemIndex = 5u;
    bagItem.quantity = 1u;
    bagItem.equipSlotHint = 5u;
    (void)rpg.AddItemToBag(bagItem);
    snap.rpg = &rpg;

    ui.RebuildHitRects(snap);
    for (const ui::UiHitRect& hr : ui.LastHitRects())
    {
        if (hr.kind == ui::UiHitKind::BagSlot && hr.param == 0u)
        {
            const float sx = hr.x + hr.w * 0.5f;
            const float sy = hr.y + hr.h * 0.5f;
            (void)ui.HandleMouseDown(sx, sy, 0u, snap);
            (void)ui.HandleMouseMove(sx + 48.0f, sy + 24.0f);
            snap.pointer.mouseX = sx + 48.0f;
            snap.pointer.mouseY = sy + 24.0f;
            snap.pointer.lmbDown = true;
            break;
        }
    }
    SYN_CHECK(ui.DragState().active);

    // FormatItemTooltip real stats + compare deltas
    if (ctx.AssetRoot().has_value())
    {
        const std::filesystem::path itemEdf = *ctx.AssetRoot() / "DataTable" / "Item.edf";
        if (std::filesystem::exists(itemEdf))
        {
            auto tablesRes = data::LoadItemTables(itemEdf);
            if (tablesRes)
            {
                const data::ItemTables& tbls = tablesRes.Value()->tables;
                const std::uint32_t wepCount = tbls.Table(6u).count;
                if (wepCount >= 2u)
                {
                    world::RpgItem wA{};
                    wA.serial = 1u;
                    wA.tableCode = 6u;
                    wA.itemIndex = static_cast<std::uint16_t>(wepCount - 1u);
                    world::RpgItem wB{};
                    wB.serial = 2u;
                    wB.tableCode = 6u;
                    wB.itemIndex = 0u;
                    const ui::UiItemTooltip tip = ui::UiSystem::FormatItemTooltip(wA, nullptr, &tbls, &wB);
                    SYN_CHECK(!tip.lines.empty());
                    bool hasAtkOrPrice = false;
                    for (const std::string& l : tip.lines)
                    {
                        if (l.find("ATK:") != std::string::npos || l.find("PRICE:") != std::string::npos)
                        {
                            hasAtkOrPrice = true;
                        }
                    }
                    SYN_CHECK(hasAtkOrPrice);
                }
            }
        }
    }

    std::vector<render::UiQuadInstance> quads;
    const ui::UiBuildMetrics buildMetrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(buildMetrics.totalQuads > 20u);
    if (uiRenderer.HasUiSkin())
    {
        bool hasSkinQuad = false;
        for (const render::UiQuadInstance& q : quads)
        {
            if (q.textured == 4u)
            {
                hasSkinQuad = true;
                break;
            }
        }
        SYN_CHECK(hasSkinQuad);
    }

    const float clearColor[4]{0.05f, 0.07f, 0.11f, 1.0f};
    dev->BeginFrame(clearColor);
    const auto drawRes = uiRenderer.Draw(*dev, 1280u, 720u, quads);
    SYN_REQUIRE(drawRes);
    SYN_CHECK_EQ(drawRes.Value().drawCalls, 1u);
    SYN_CHECK_EQ(drawRes.Value().quadsDrawn, static_cast<std::uint32_t>(quads.size()));

    char* capPathRaw = nullptr;
    std::size_t capPathLen = 0;
    if (_dupenv_s(&capPathRaw, &capPathLen, "SYNAPTIX_GM22_UI_CAPTURE_PATH") == 0 && capPathRaw != nullptr)
    {
        std::string capPath(capPathRaw);
        std::free(capPathRaw);
        if (!capPath.empty())
        {
            std::uint32_t cw = 0u;
            std::uint32_t ch = 0u;
            auto rgbaRes = dev->CaptureBackBufferRgba(cw, ch);
            if (rgbaRes)
            {
                (void)render::WritePng(capPath, cw, ch, rgbaRes.Value());
            }
        }
    }
    (void)dev->Present(false);

    const render::DebugMessageCounts dbg = dev->DrainDebugMessages();
    SYN_CHECK_EQ(dbg.error, 0u);
    SYN_CHECK_EQ(dbg.corruption, 0u);

    uiRenderer.Shutdown();
    dev.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(log), 0u);
}

SYN_TEST(AudioEngine, Gm24CombatSkillAndMonsterSfxMapping)
{
    // 1. Synthetic graceful fallback when waves_ is empty
    {
        audio::AudioEngine synthetic;
        synthetic.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});

        const std::uint32_t knifeId = synthetic.ResolveWeaponSwingSoundId(0u);
        const std::uint32_t swordId = synthetic.ResolveWeaponSwingSoundId(1u);
        const std::uint32_t bowId = synthetic.ResolveWeaponSwingSoundId(5u);
        SYN_CHECK(knifeId != swordId);
        SYN_CHECK(swordId != bowId);
        SYN_CHECK_EQ(synthetic.ResolveWeaponSwingSoundId(1u), swordId); // Deterministic

        SYN_CHECK(synthetic.PlayWeaponSwingSound(1u, {20.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f));
        SYN_CHECK_EQ(synthetic.LastTriggeredSoundId(), swordId);
        SYN_CHECK(!synthetic.PlayWeaponSwingSound(1u, {400.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.5f)); // Out of range

        const std::uint32_t skillA = synthetic.ResolveSkillCastSoundId(0u);
        const std::uint32_t skillB = synthetic.ResolveSkillCastSoundId(3u);
        SYN_CHECK(skillA != skillB);
        SYN_CHECK(synthetic.PlaySkillCastSound(3u, {-30.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 2.0f));
        SYN_CHECK_EQ(synthetic.LastTriggeredSoundId(), skillB);
        SYN_CHECK(synthetic.LastStereoPan() < -0.5f);

        const std::uint32_t mobAggro = synthetic.ResolveMonsterVoiceSoundId(4u, 0u);
        const std::uint32_t mobAttack = synthetic.ResolveMonsterVoiceSoundId(4u, 1u);
        const std::uint32_t mobHit = synthetic.ResolveMonsterVoiceSoundId(4u, 2u);
        const std::uint32_t mobDie = synthetic.ResolveMonsterVoiceSoundId(4u, 3u);
        SYN_CHECK(mobAggro != mobAttack);
        SYN_CHECK(mobAttack != mobHit);
        SYN_CHECK(mobHit != mobDie);
        SYN_CHECK(synthetic.PlayMonsterVoiceSound(4u, 3u, {15.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 3.0f));
        SYN_CHECK_EQ(synthetic.LastTriggeredSoundId(), mobDie);
        SYN_CHECK(synthetic.Metrics().voicesTriggered >= 3u);
    }

    // 2. Real install WaveList.spt mapping & WAV sample caching/playback
    if (ctx.AssetRoot().has_value())
    {
        audio::AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        install.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        // Weapon swings across melee, bow, gun, launcher, staff resolve to real on-disk WAVs
        float t = 1.0f;
        for (const std::uint8_t wType : std::array<std::uint8_t, 7>{0u, 1u, 2u, 5u, 6u, 7u, 9u})
        {
            const std::uint32_t wId = install.ResolveWeaponSwingSoundId(wType);
            SYN_CHECK(install.ResolveAndCacheSample(wId));
            SYN_CHECK(install.PlayWeaponSwingSound(wType, {25.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, t));
            SYN_CHECK_EQ(install.LastTriggeredSoundId(), wId);
            t += 0.30f;
        }
        install.Step(1.0f);

        // Skill & Force casts resolve deterministically to real WaveList.spt entries
        for (const std::uint32_t sCode : {0u, 1u, 100u, 0x30000010u})
        {
            const std::uint32_t sId = install.ResolveSkillCastSoundId(sCode);
            SYN_CHECK_EQ(install.ResolveSkillCastSoundId(sCode), sId);
            SYN_CHECK(install.ResolveAndCacheSample(sId));
            SYN_CHECK(install.PlaySkillCastSound(sCode, {-20.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, t));
            SYN_CHECK_EQ(install.LastTriggeredSoundId(), sId);
            t += 0.30f;
        }
        install.Step(1.0f);

        // Monster voices for all 4 kinds (0=aggro, 1=attack, 2=hit, 3=die) on both exact & fallback model codes
        for (const std::uint32_t modelCode : {0u, 3u, 0x2301u})
        {
            std::array<std::uint32_t, 4> kindIds{};
            for (std::uint8_t kind = 0u; kind < 4u; ++kind)
            {
                const std::uint32_t mId = install.ResolveMonsterVoiceSoundId(modelCode, kind);
                kindIds[kind] = mId;
                SYN_CHECK_EQ(install.ResolveMonsterVoiceSoundId(modelCode, kind), mId);
                SYN_CHECK(install.PlayMonsterVoiceSound(modelCode, kind, {18.0f, 0.0f, -5.0f}, {0.0f, 0.0f, 0.0f}, t));
                SYN_CHECK_EQ(install.LastTriggeredSoundId(), mId);
                t += 0.30f;
            }
            SYN_CHECK(kindIds[1] != kindIds[2]);
            SYN_CHECK(kindIds[2] != kindIds[3]);
            install.Step(1.0f);
        }
    }
}

SYN_TEST(AudioEngine, Wave1UiSystemSfxAndEbpAmbientParity)
{
    // 1. 1:1 UI/System SFX helper IDs & ListenerPosition (synthetic)
    {
        audio::AudioEngine engine;
        engine.SetListenerPose({12.0f, 3.0f, -8.0f}, {1.0f, 0.0f, 0.0f});
        SYN_CHECK(std::abs(engine.ListenerPosition().x - 12.0f) < 1e-4f);
        SYN_CHECK(std::abs(engine.ListenerPosition().y - 3.0f) < 1e-4f);
        SYN_CHECK(std::abs(engine.ListenerPosition().z + 8.0f) < 1e-4f);

        SYN_CHECK(engine.PlayWindowSound(true, 1.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::WindowOpen));
        SYN_CHECK(engine.PlayWindowSound(false, 1.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::WindowClose));

        SYN_CHECK(engine.PlayEquipSound(true, 1.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::EquipItem));
        SYN_CHECK(engine.PlayEquipSound(false, 1.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::ItemHold));

        SYN_CHECK(engine.PlayUpgradeSound(true, 1.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::UpgradeSuccess));
        SYN_CHECK(engine.PlayUpgradeSound(false, 1.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::UpgradeFail));
        engine.Step(0.30f);

        SYN_CHECK(engine.PlayLevelUpSound(0u, 2.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::LevelUpBellato));
        SYN_CHECK(engine.PlayLevelUpSound(1u, 2.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::LevelUpCora));
        SYN_CHECK(engine.PlayLevelUpSound(2u, 2.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::LevelUpAccretia));

        SYN_CHECK(engine.PlayTradeSound(false, 2.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::TradeOrInvite));
        SYN_CHECK(engine.PlayTradeSound(true, 2.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::LootItem));

        SYN_CHECK(engine.PlayLootSound(false, 2.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::LootItem));
        SYN_CHECK(engine.PlayLootSound(true, 2.7f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::RareLootItem));
        engine.Step(0.30f);

        const core::Vec3 dropPos{10.0f, 0.0f, 0.0f};
        const core::Vec3 earPos{0.0f, 0.0f, 0.0f};
        SYN_CHECK(engine.PlayItemDropSound(6u, false, dropPos, earPos, 3.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropWeapon));
        SYN_CHECK(engine.PlayItemDropSound(6u, true, dropPos, earPos, 3.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropUniqueItem));
        SYN_CHECK(engine.PlayItemDropSound(1u, false, dropPos, earPos, 3.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropArmor));
        SYN_CHECK(engine.PlayItemDropSound(13u, false, dropPos, earPos, 3.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropConsumable));
        SYN_CHECK(engine.PlayItemDropSound(14u, false, dropPos, earPos, 4.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropForceScroll));
        SYN_CHECK(engine.PlayItemDropSound(20u, false, dropPos, earPos, 4.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::DropMiscItem));
        engine.Step(1.0f);

        // 2. .EBP SoundEntitiesList sphere (sub_902B70) & oriented box (sub_902D70) attenuation
        audio::AmbientEmitter sphere{};
        sphere.soundId = 92001u;
        sphere.position = {0.0f, 0.0f, 0.0f};
        sphere.radius = 150.0f;
        sphere.innerRadius = 50.0f;
        SYN_CHECK(std::abs(audio::AudioEngine::ComputeAmbientEmitterAttenuation(sphere, {40.0f, 0.0f, 0.0f}) - 1.0f) <
                  1e-4f);
        SYN_CHECK(std::abs(audio::AudioEngine::ComputeAmbientEmitterAttenuation(sphere, {100.0f, 0.0f, 0.0f}) - 0.5f) <
                  1e-4f);
        SYN_CHECK(audio::AudioEngine::ComputeAmbientEmitterAttenuation(sphere, {160.0f, 0.0f, 0.0f}) == 0.0f);

        audio::AmbientEmitter box{};
        box.soundId = 92002u;
        box.position = {0.0f, 0.0f, 0.0f};
        box.isBox = true;
        box.boxHalfExtents = {100.0f, 50.0f, 100.0f};
        box.boxAttn = 0.5f;
        SYN_CHECK(std::abs(audio::AudioEngine::ComputeAmbientEmitterAttenuation(box, {0.0f, 0.0f, 0.0f}) - 1.0f) <
                  1e-4f);
        SYN_CHECK(std::abs(audio::AudioEngine::ComputeAmbientEmitterAttenuation(box, {75.0f, 0.0f, 0.0f}) - 0.5f) <
                  1e-4f);
        SYN_CHECK(audio::AudioEngine::ComputeAmbientEmitterAttenuation(box, {110.0f, 0.0f, 0.0f}) == 0.0f);
        box.boxAttn = 1.0f;
        SYN_CHECK(std::abs(audio::AudioEngine::ComputeAmbientEmitterAttenuation(box, {95.0f, 0.0f, 0.0f}) - 1.0f) <
                  1e-4f);

        // 3. Periodic eventIntervalSec (sub_8E5840 eventTime) & direct .EBP relativePath auto-registration
        audio::AmbientEmitter periodic{};
        periodic.soundId = 92003u;
        periodic.position = {10.0f, 0.0f, 0.0f};
        periodic.radius = 100.0f;
        periodic.loop = false;
        periodic.eventIntervalSec = 5.0f;
        const std::array<audio::AmbientEmitter, 1> periodicArr{periodic};
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(periodicArr, earPos, 10.0f), 1u);
        SYN_CHECK_EQ(engine.ActiveLoopingVoiceCount(), 0u);
        engine.Step(1.5f);
        SYN_CHECK_EQ(engine.Metrics().activeVoices, 0u);
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(periodicArr, earPos, 12.0f), 0u);
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(periodicArr, earPos, 16.0f), 1u);
        engine.Step(1.5f);

        audio::AmbientEmitter pathEmitter{};
        pathEmitter.soundId = 0u;
        pathEmitter.position = {10.0f, 0.0f, 0.0f};
        pathEmitter.radius = 120.0f;
        pathEmitter.loop = true;
        pathEmitter.relativePath = "Snd/ambience/beep_00.wav";
        const std::array<audio::AmbientEmitter, 1> pathArr{pathEmitter};
        SYN_CHECK_EQ(engine.UpdateAmbientEmitters(pathArr, earPos, 20.0f), 1u);
        SYN_CHECK_EQ(engine.LastTriggeredSoundId() & 0xFF000000u, 0x7F000000u);
        SYN_CHECK(engine.RegisteredWaveCount() >= 1u);
    }

    // 4. Real install WaveList.spt verification for all 1:1 UI/System SFX & direct .EBP ambient path
    if (ctx.AssetRoot().has_value())
    {
        audio::AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<audio::UiSoundId, 28> nativeUiIds{{
            audio::UiSoundId::WindowOpen,
            audio::UiSoundId::WindowClose,
            audio::UiSoundId::ButtonClick,
            audio::UiSoundId::EquipItem,
            audio::UiSoundId::ItemHold,
            audio::UiSoundId::HotbarAssign,
            audio::UiSoundId::ActionDenied,
            audio::UiSoundId::LootItem,
            audio::UiSoundId::UpgradeSuccess,
            audio::UiSoundId::UpgradeFail,
            audio::UiSoundId::CraftSuccess,
            audio::UiSoundId::CraftFail,
            audio::UiSoundId::TradeOrInvite,
            audio::UiSoundId::GmNotice,
            audio::UiSoundId::SlotSelect,
            audio::UiSoundId::ConfirmOk,
            audio::UiSoundId::CancelBack,
            audio::UiSoundId::DropUniqueItem,
            audio::UiSoundId::DropArmor,
            audio::UiSoundId::DropWeapon,
            audio::UiSoundId::DropConsumable,
            audio::UiSoundId::DropMiscItem,
            audio::UiSoundId::RareLootItem,
            audio::UiSoundId::MessengerAlert,
            audio::UiSoundId::LevelUpBellato,
            audio::UiSoundId::LevelUpCora,
            audio::UiSoundId::LevelUpAccretia,
            audio::UiSoundId::PartyTargetMark,
        }};
        for (const audio::UiSoundId id : nativeUiIds)
        {
            SYN_CHECK(install.ResolveAndCacheSample(static_cast<std::uint32_t>(id)));
        }

        audio::AmbientEmitter realPath{};
        realPath.soundId = 0u;
        realPath.position = {15.0f, 0.0f, 0.0f};
        realPath.radius = 120.0f;
        realPath.loop = true;
        realPath.relativePath = "Snd/ambience/beep_00.wav";
        const std::array<audio::AmbientEmitter, 1> realPathArr{realPath};
        SYN_CHECK_EQ(install.UpdateAmbientEmitters(realPathArr, {0.0f, 0.0f, 0.0f}, 1.0f), 1u);
        SYN_CHECK(install.ResolveAndCacheSample(install.LastTriggeredSoundId()));
    }
}

SYN_TEST(UiSystem, Wave2PatriarchClassDungeonBuffShopAutoMiningAndUnitControl)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);

    const std::array<ui::PatriarchCandidateUi, 2> candidates{{
        {1001u, "ArchonOne", 1u, 140u},
        {1002u, "ArchonTwo", 2u, 95u},
    }};
    const std::array<ui::ClassChoiceUi, 2> classes{{
        {"BWB1", "Commando", 2u},
        {"BWB2", "Miller", 2u},
    }};
    const std::array<ui::DungeonGateUi, 2> gates{{
        {5001u, "Ether Gate", 35u, 600u, true},
        {5002u, "Crag Gate", 45u, 1200u, true},
    }};
    const std::array<ui::BuffShopItemUi, 2> buffItems{{
        {701u, "Exp Charm 50%", 1200u, 60u},
        {702u, "Drop Charm 50%", 1500u, 60u},
    }};

    world::EndgameSystems endgame;
    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.endgame = &endgame;
    snap.patriarchCandidatesUi = candidates;
    snap.currentPatriarchName = "ArchonOne";
    snap.currentTaxRate = 8u;
    snap.classChoicesUi = classes;
    snap.dungeonGatesUi = gates;
    snap.buffShopItemsUi = buffItems;
    snap.cashBalance = 5000u;
    snap.autoMiningActive = false;
    snap.autoMiningBatteryPct = 88u;
    snap.autoMiningOres = 42u;

    const auto findHit = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    // Open all 6 Wave-2 windows via hotkeys
    ui.OnHotkey(ui::UiHotkey::TogglePatriarchVote);
    ui.OnHotkey(ui::UiHotkey::ToggleClassChange);
    ui.OnHotkey(ui::UiHotkey::ToggleDungeonGate);
    ui.OnHotkey(ui::UiHotkey::ToggleBuffShop);
    ui.OnHotkey(ui::UiHotkey::ToggleAutoMining);
    ui.OnHotkey(ui::UiHotkey::ToggleUnitControl);
    SYN_CHECK(ui.Settings().showPatriarchVote);
    SYN_CHECK(ui.Settings().showClassChange);
    SYN_CHECK(ui.Settings().showDungeonGate);
    SYN_CHECK(ui.Settings().showBuffShop);
    SYN_CHECK(ui.Settings().showAutoMining);
    SYN_CHECK(ui.Settings().showUnitControl);

    // 1. Patriarch Vote tab + cast vote
    {
        const auto rTab = findHit(ui::UiHitKind::PatriarchTab, 1u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rRow = findHit(ui::UiHitKind::PatriarchCandidateRow, 1u);
        SYN_REQUIRE(rRow.w > 0.0f);
        (void)ui.HandleMouseDown(rRow.x + rRow.w * 0.5f, rRow.y + rRow.h * 0.5f, 0u, snap);
        const auto rVote = findHit(ui::UiHitKind::PatriarchVoteCast, 0u);
        SYN_REQUIRE(rVote.w > 0.0f);
        const auto act = ui.HandleMouseDown(rVote.x + rVote.w * 0.5f, rVote.y + rVote.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::PatriarchVoteCast);
        SYN_CHECK_EQ(act.arg0, 1u);
    }

    // 2. Class Change confirm
    {
        const auto rRow = findHit(ui::UiHitKind::ClassChangeRow, 1u);
        SYN_REQUIRE(rRow.w > 0.0f);
        (void)ui.HandleMouseDown(rRow.x + rRow.w * 0.5f, rRow.y + rRow.h * 0.5f, 0u, snap);
        const auto rConf = findHit(ui::UiHitKind::ClassChangeConfirm, 0u);
        SYN_REQUIRE(rConf.w > 0.0f);
        const auto act = ui.HandleMouseDown(rConf.x + rConf.w * 0.5f, rConf.y + rConf.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::ClassChangeConfirm);
        SYN_CHECK_EQ(act.arg0, 1u);
    }

    // 3. Dungeon Gate enter
    {
        const auto rRow = findHit(ui::UiHitKind::DungeonGateRow, 1u);
        SYN_REQUIRE(rRow.w > 0.0f);
        (void)ui.HandleMouseDown(rRow.x + rRow.w * 0.5f, rRow.y + rRow.h * 0.5f, 0u, snap);
        const auto rEnter = findHit(ui::UiHitKind::DungeonGateEnter, 5002u);
        SYN_REQUIRE(rEnter.w > 0.0f);
        const auto act = ui.HandleMouseDown(rEnter.x + rEnter.w * 0.5f, rEnter.y + rEnter.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::DungeonEnter);
        SYN_CHECK_EQ(act.arg0, 5002u);
    }

    // 4. Cash / Buff Shop buy
    {
        const auto rBuy = findHit(ui::UiHitKind::BuffShopBuy, 702u);
        SYN_REQUIRE(rBuy.w > 0.0f);
        const auto act = ui.HandleMouseDown(rBuy.x + rBuy.w * 0.5f, rBuy.y + rBuy.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::BuffShopBuy);
        SYN_CHECK_EQ(act.arg0, 702u);
    }

    // 5. Auto-Mining toggle + Refine tab
    {
        const auto rTog = findHit(ui::UiHitKind::AutoMiningToggle, 0u);
        SYN_REQUIRE(rTog.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rTog.x + rTog.w * 0.5f, rTog.y + rTog.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::AutoMiningToggle);
        const auto rTab = findHit(ui::UiHitKind::AutoMiningTab, 1u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rRef = findHit(ui::UiHitKind::OreRefineExecute, 0u);
        SYN_REQUIRE(rRef.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rRef.x + rRef.w * 0.5f, rRef.y + rRef.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::OreRefineExecute);
    }

    // 6. MAU / Animus Control
    {
        const auto rMau = findHit(ui::UiHitKind::UnitControlMauRepair, 0u);
        SYN_REQUIRE(rMau.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rMau.x + rMau.w * 0.5f, rMau.y + rMau.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::UnitMauRepair);
        const auto rTab = findHit(ui::UiHitKind::UnitControlTab, 1u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rAni = findHit(ui::UiHitKind::UnitControlAnimusAttack, 0u);
        SYN_REQUIRE(rAni.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rAni.x + rAni.w * 0.5f, rAni.y + rAni.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::UnitAnimusAttack);
    }

    std::vector<render::UiQuadInstance> quads;
    const ui::UiBuildMetrics metrics = ui.BuildFrameQuads(snap, quads);
    SYN_CHECK(metrics.totalQuads > 40u);

    // Close all 6 via Esc
    for (int i = 0; i < 6; ++i)
    {
        SYN_CHECK(ui.CloseTopmostWindow());
    }
    SYN_CHECK(!ui.Settings().showUnitControl);
    SYN_CHECK(!ui.Settings().showPatriarchVote);
}

SYN_TEST(AudioEngine, Wave2EbpLoadMusicZonesAndSpecialSfx)
{
    // 1. LoadAmbientEmittersFromEbp + UpdateMapMusicZone + Wave-2 SFX (synthetic)
    {
        audio::AudioEngine engine;
        engine.SetListenerPose({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});

        assets::EbpFile ebp{};
        ebp.soundNames.emplace_back(".\\Snd\\ambience\\beep_00.wav");
        assets::EbpSoundPlacement spSphere{};
        spSphere.soundDefId = 0u;
        spSphere.eventTime = 0u;
        spSphere.flag = 1u; // sphere
        spSphere.scale = 150.0f;
        spSphere.attn = 50.0f;
        spSphere.pos = {20.0f, 0.0f, 0.0f};
        ebp.soundPlacements.push_back(spSphere);

        assets::EbpSoundPlacement spBox{};
        spBox.soundDefId = 0u;
        spBox.eventTime = 6u; // periodic event
        spBox.flag = 0u;      // oriented box
        spBox.boxScale = {80.0f, 40.0f, 80.0f};
        spBox.boxAttn = 0.5f;
        spBox.pos = {0.0f, 0.0f, 0.0f};
        ebp.soundPlacements.push_back(spBox);

        assets::EbpSoundPlacement spInvalid{};
        spInvalid.soundDefId = 99u; // out of range -> skipped safely
        ebp.soundPlacements.push_back(spInvalid);

        const std::vector<audio::AmbientEmitter> emitters = engine.LoadAmbientEmittersFromEbp(ebp);
        SYN_REQUIRE(emitters.size() == 2u);
        SYN_CHECK(!emitters[0].isBox);
        SYN_CHECK(emitters[0].loop);
        SYN_CHECK(std::abs(emitters[0].radius - 150.0f) < 1e-4f);
        SYN_CHECK(std::abs(emitters[0].innerRadius - 50.0f) < 1e-4f);
        SYN_CHECK(emitters[1].isBox);
        SYN_CHECK(!emitters[1].loop);
        SYN_CHECK(std::abs(emitters[1].eventIntervalSec - 6.0f) < 1e-4f);
        SYN_CHECK(engine.UpdateAmbientEmitters(emitters, {0.0f, 0.0f, 0.0f}, 1.0f) >= 1u);
        engine.Step(1.5f);

        // UpdateMapMusicZone smooth BGM crossfade on MapHelperFlags::kMapHelperMusic zones
        assets::MapHelperSpt helpers{};
        assets::MapHelperRecord zone{};
        zone.name = "TownMusicBox";
        zone.flags = assets::kMapHelperMusic;
        zone.id = 5;
        zone.bbMin = {-50.0f, -50.0f, -50.0f};
        zone.bbMax = {50.0f, 50.0f, 50.0f};
        helpers.records.push_back(zone);

        engine.RegisterBgm(5u, "Snd/BGM/NeutralAS2_00.mp3");
        engine.SetZoneBgm(2u, false);
        SYN_CHECK_EQ(engine.ActiveMapMusicZoneId(), -1);
        SYN_CHECK(engine.UpdateMapMusicZone({0.0f, 0.0f, 0.0f}, helpers));
        SYN_CHECK_EQ(engine.ActiveMapMusicZoneId(), 5);
        SYN_CHECK_EQ(engine.CurrentBgmPath(), std::string("Snd/BGM/NeutralAS2_00.mp3"));
        SYN_CHECK(engine.CurrentBgmCrossfade() < 0.01f);
        engine.Step(2.1f);
        SYN_CHECK(engine.CurrentBgmCrossfade() >= 0.99f);

        // Leaving music zone restores map default BGM
        SYN_CHECK(engine.UpdateMapMusicZone({200.0f, 0.0f, 0.0f}, helpers));
        SYN_CHECK_EQ(engine.ActiveMapMusicZoneId(), -1);
        SYN_CHECK_EQ(engine.CurrentBgmPath(), std::string("Snd/BGM/Zone_02.mp3"));

        // Direct record-span overload works identically
        SYN_CHECK(engine.UpdateMapMusicZone({0.0f, 0.0f, 0.0f}, helpers.records));
        SYN_CHECK_EQ(engine.ActiveMapMusicZoneId(), 5);

        // Wave-2 SFX: Footstep / Mount / Animus / MAU / Siege / Nuclear Siren
        const core::Vec3 srcPos{15.0f, 0.0f, 0.0f};
        const core::Vec3 earPos{0.0f, 0.0f, 0.0f};
        SYN_CHECK(engine.PlayFootstepSound(false, false, srcPos, earPos, 10.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 277000u);
        SYN_CHECK(engine.PlayFootstepSound(true, false, srcPos, earPos, 10.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 277012u);
        SYN_CHECK(engine.PlayFootstepSound(false, true, srcPos, earPos, 10.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 277090u);
        SYN_CHECK(engine.PlayFootstepSound(true, true, srcPos, earPos, 10.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 277078u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayMountSound(0u, 1u, srcPos, earPos, 12.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x50006001u);
        SYN_CHECK(engine.PlayMountSound(1u, 1u, srcPos, earPos, 12.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x52006001u);
        SYN_CHECK(engine.PlayMountSound(2u, 1u, srcPos, earPos, 12.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x54006001u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayAnimusSound(0u, 0u, srcPos, earPos, 14.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x7F000010u);
        SYN_CHECK(engine.PlayAnimusSound(1u, 1u, srcPos, earPos, 14.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x7F0100C0u);
        SYN_CHECK(engine.PlayAnimusSound(2u, 3u, srcPos, earPos, 14.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x7F020000u);
        SYN_CHECK(engine.PlayAnimusSound(3u, 0u, srcPos, earPos, 14.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x7F000080u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayMauSound(0u, 0u, srcPos, earPos, 16.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x6F000000u);
        SYN_CHECK(engine.PlayMauSound(0u, 1u, srcPos, earPos, 16.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x6F00000Fu);
        SYN_CHECK(engine.PlayMauSound(1u, 0u, srcPos, earPos, 16.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x6F100100u);
        SYN_CHECK(engine.PlayMauSound(1u, 4u, srcPos, earPos, 16.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x6F100001u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlaySiegeSound(0u, srcPos, earPos, 18.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x30010EB0u);
        SYN_CHECK(engine.PlaySiegeSound(1u, srcPos, earPos, 18.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x30010EC0u);
        SYN_CHECK(engine.PlaySiegeSound(2u, srcPos, earPos, 18.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x31410ED0u);
        SYN_CHECK(engine.PlaySiegeSound(3u, srcPos, earPos, 18.9f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), 0x30010EB2u);
        engine.Step(1.0f);

        SYN_CHECK(engine.PlayNuclearSirenSound(0u, 20.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::NuclearWarning));
        SYN_CHECK(engine.PlayNuclearSirenSound(1u, 20.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::NuclearLaunch));
        SYN_CHECK(engine.PlayNuclearSirenSound(2u, 20.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(audio::UiSoundId::NuclearImpact));
    }

    // 2. Real install WaveList.spt & BGMList.spt verification
    if (ctx.AssetRoot().has_value())
    {
        audio::AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 18> wave2Ids{{
            install.ResolveFootstepSoundId(false, false),
            install.ResolveFootstepSoundId(true, false),
            install.ResolveFootstepSoundId(false, true),
            install.ResolveFootstepSoundId(true, true),
            install.ResolveMountSoundId(0u, 1u),
            install.ResolveMountSoundId(1u, 1u),
            install.ResolveMountSoundId(2u, 1u),
            install.ResolveAnimusSoundId(0u, 0u),
            install.ResolveAnimusSoundId(1u, 0u),
            install.ResolveAnimusSoundId(2u, 0u),
            install.ResolveAnimusSoundId(3u, 0u),
            install.ResolveAnimusSoundId(0u, 4u),
            install.ResolveMauSoundId(0u, 0u),
            install.ResolveMauSoundId(0u, 1u),
            install.ResolveMauSoundId(1u, 4u),
            install.ResolveSiegeSoundId(0u),
            install.ResolveSiegeSoundId(1u),
            install.ResolveNuclearSoundId(0u),
        }};
        for (const std::uint32_t id : wave2Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
        SYN_CHECK(install.ResolveAndCacheSample(install.ResolveNuclearSoundId(1u)));
        SYN_CHECK(install.ResolveAndCacheSample(install.ResolveNuclearSoundId(2u)));

        assets::MapHelperSpt installHelpers{};
        assets::MapHelperRecord musicRec{};
        musicRec.name = "ElanBossZone";
        musicRec.flags = assets::kMapHelperMusic;
        musicRec.id = 1;
        musicRec.bbMin = {-40.0f, -40.0f, -40.0f};
        musicRec.bbMax = {40.0f, 40.0f, 40.0f};
        installHelpers.records.push_back(musicRec);
        install.PlayTitleBgm();
        SYN_CHECK(install.UpdateMapMusicZone({0.0f, 0.0f, 0.0f}, installHelpers));
        SYN_CHECK(std::filesystem::exists(*ctx.AssetRoot() / install.CurrentBgmPath()));
        SYN_CHECK(install.DecodedBgmBytes() > 0u);
    }
}

SYN_TEST(UiSystem, Wave3EconomyWorldMapTargetContextPvpGuildBankAndBattleHud)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);

    const std::array<ui::UtsListingUi, 2> utsListings{{
        {901u, "Intense Relic Blade", "MerchantA", 250000u},
        {902u, "Mercy Talic x5", "MinerB", 45000u},
    }};
    const std::array<ui::CraftRecipeUi, 3> recipes{{
        {101u, "Beam Saber", 0u, 1500u},
        {201u, "Leon Combine", 1u, 5000u},
        {301u, "Ignorant Talic Mix", 2u, 2500u},
    }};
    const std::array<ui::WorldPortalUi, 2> portals{{
        {10u, "Ether Platform", 35u, 1000u},
        {11u, "Elan Plateau", 45u, 5000u},
    }};
    const std::array<ui::PvpRankingRowUi, 2> pvpRank{{
        {1u, "ArchonOne", 240u, 85000u},
        {2u, "SlayerTwo", 190u, 62000u},
    }};
    const std::array<ui::TrunkLogRowUi, 2> trunkLogs{{
        {"DEP", "+50000D"},
        {"WDR", "Relic Sword"},
    }};
    ui::GuildInfoUi guildInfo{};
    guildInfo.guildName = "Synaptix";
    guildInfo.masterName = "Leader";
    guildInfo.grade = 3u;

    world::RpgSystems rpg;
    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.rpg = &rpg;
    snap.guildUi = &guildInfo;
    snap.utsListingsUi = utsListings;
    snap.craftRecipesUi = recipes;
    snap.worldPortalsUi = portals;
    snap.pvpRankingUi = pvpRank;
    snap.trunkLogsUi = trunkLogs;
    snap.pvpKills = 42u;
    snap.pvpPoints = 12000u;
    snap.goldPoints = 350u;
    snap.killPoints = 75u;
    snap.autoMiningOres = 18u;
    snap.trunkHasPassword = true;
    snap.trunkUnlocked = false;
    snap.targetUi.hasTarget = true;
    snap.targetUi.serial = 888u;
    snap.targetUi.label = "RivalPlayer";
    snap.targetUi.hpRatio = 0.80f;
    snap.battleBriefingText = "DEFEND CONTROL CHIP";
    snap.battleRemainingSec = 900u;
    snap.battleScoreA = 12u;
    snap.battleScoreB = 9u;

    const auto findHit = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    // 1. UTS / Craft / OreProc
    ui.OnHotkey(ui::UiHotkey::ToggleUtsMarket);
    ui.OnHotkey(ui::UiHotkey::ToggleItemCraft);
    ui.OnHotkey(ui::UiHotkey::ToggleOreProc);
    {
        const auto rRow = findHit(ui::UiHitKind::UtsListingRow, 1u);
        SYN_REQUIRE(rRow.w > 0.0f);
        (void)ui.HandleMouseDown(rRow.x + rRow.w * 0.5f, rRow.y + rRow.h * 0.5f, 0u, snap);
        const auto rBuy = findHit(ui::UiHitKind::UtsBuy, 902u);
        SYN_REQUIRE(rBuy.w > 0.0f);
        const auto act = ui.HandleMouseDown(rBuy.x + rBuy.w * 0.5f, rBuy.y + rBuy.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::UtsBuy);
        SYN_CHECK_EQ(act.arg0, 902u);

        const auto rCraftTab = findHit(ui::UiHitKind::CraftTab, 2u);
        SYN_REQUIRE(rCraftTab.w > 0.0f);
        (void)ui.HandleMouseDown(rCraftTab.x + rCraftTab.w * 0.5f, rCraftTab.y + rCraftTab.h * 0.5f, 0u, snap);
        const auto rCraftRow = findHit(ui::UiHitKind::CraftRecipeRow, 2u);
        SYN_REQUIRE(rCraftRow.w > 0.0f);
        (void)ui.HandleMouseDown(rCraftRow.x + rCraftRow.w * 0.5f, rCraftRow.y + rCraftRow.h * 0.5f, 0u, snap);
        const auto rCraftExec = findHit(ui::UiHitKind::CraftExecute, 301u);
        SYN_REQUIRE(rCraftExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rCraftExec.x + rCraftExec.w * 0.5f, rCraftExec.y + rCraftExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::CraftTalicMix);

        const auto rOre = findHit(ui::UiHitKind::OreProcExecute, 0u);
        SYN_REQUIRE(rOre.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rOre.x + rOre.w * 0.5f, rOre.y + rOre.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::OreProcess);
    }
    while (ui.CloseTopmostWindow()) {}

    // 2. WorldMap / TargetContext / PvP / BattleHud
    ui.OnHotkey(ui::UiHotkey::ToggleWorldMap);
    ui.OnHotkey(ui::UiHotkey::ToggleTargetContext);
    ui.OnHotkey(ui::UiHotkey::TogglePvpRanking);
    ui.OnHotkey(ui::UiHotkey::ToggleBattleHud);
    {
        const auto rMapTab = findHit(ui::UiHitKind::WorldMapTab, 1u);
        SYN_REQUIRE(rMapTab.w > 0.0f);
        (void)ui.HandleMouseDown(rMapTab.x + rMapTab.w * 0.5f, rMapTab.y + rMapTab.h * 0.5f, 0u, snap);
        const auto rPortalRow = findHit(ui::UiHitKind::WorldMapPortalRow, 1u);
        SYN_REQUIRE(rPortalRow.w > 0.0f);
        (void)ui.HandleMouseDown(rPortalRow.x + rPortalRow.w * 0.5f, rPortalRow.y + rPortalRow.h * 0.5f, 0u, snap);
        const auto rWarp = findHit(ui::UiHitKind::WorldMapWarp, 11u);
        SYN_REQUIRE(rWarp.w > 0.0f);
        const auto warpAct = ui.HandleMouseDown(rWarp.x + rWarp.w * 0.5f, rWarp.y + rWarp.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(warpAct.kind, ui::UiActionKind::WorldPortalWarp);
        SYN_CHECK_EQ(warpAct.arg0, 11u);

        const auto rCtx = findHit(ui::UiHitKind::TargetCtxAction, 1u);
        SYN_REQUIRE(rCtx.w > 0.0f);
        const auto ctxAct = ui.HandleMouseDown(rCtx.x + rCtx.w * 0.5f, rCtx.y + rCtx.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(ctxAct.kind, ui::UiActionKind::TargetCtxParty);
        SYN_CHECK_EQ(ctxAct.arg0, 888u);

        const auto rPvpTab = findHit(ui::UiHitKind::PvpTab, 1u);
        SYN_REQUIRE(rPvpTab.w > 0.0f);
        (void)ui.HandleMouseDown(rPvpTab.x + rPvpTab.w * 0.5f, rPvpTab.y + rPvpTab.h * 0.5f, 0u, snap);

        const auto rBtl = findHit(ui::UiHitKind::BattleBriefingReady, 0u);
        SYN_REQUIRE(rBtl.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rBtl.x + rBtl.w * 0.5f, rBtl.y + rBtl.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::BattleBriefingReady);
    }
    while (ui.CloseTopmostWindow()) {}

    // 3. Extended Bank (PASS/LOG) & Extended Guild (RANK/ELEC/NPC)
    ui.OnHotkey(ui::UiHotkey::ToggleBank);
    ui.OnHotkey(ui::UiHotkey::ToggleGuildWindow);
    {
        const auto rBankPass = findHit(ui::UiHitKind::BankModeTab, 1u);
        SYN_REQUIRE(rBankPass.w > 0.0f);
        (void)ui.HandleMouseDown(rBankPass.x + rBankPass.w * 0.5f, rBankPass.y + rBankPass.h * 0.5f, 0u, snap);
        const auto rUnlock = findHit(ui::UiHitKind::BankAuthSubmit, 0u);
        SYN_REQUIRE(rUnlock.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rUnlock.x + rUnlock.w * 0.5f, rUnlock.y + rUnlock.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::BankUnlock);

        const auto rGuildElec = findHit(ui::UiHitKind::GuildTab, 4u);
        SYN_REQUIRE(rGuildElec.w > 0.0f);
        (void)ui.HandleMouseDown(rGuildElec.x + rGuildElec.w * 0.5f, rGuildElec.y + rGuildElec.h * 0.5f, 0u, snap);
        const auto rVote = findHit(ui::UiHitKind::GuildExtVote, 0u);
        SYN_REQUIRE(rVote.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rVote.x + rVote.w * 0.5f, rVote.y + rVote.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::GuildMasterVote);
    }
    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 20u);
    while (ui.CloseTopmostWindow()) {}
}

SYN_TEST(UiSystem, Wave4ProgressionUpgradeExtExchangePoliticsAndSecurityHubs)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);

    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.pvpPoints = 45000u;
    snap.goldPoints = 1200u;
    snap.currentPatriarchName = "ArchonPrime";
    snap.currentTaxRate = 10u;
    snap.utsTaxRatePct = 7u;
    snap.autoLootEnabled = true;
    snap.secondPassLocked = true;

    const auto findHit = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    ui.OnHotkey(ui::UiHotkey::ToggleProgressionHub);
    ui.OnHotkey(ui::UiHotkey::ToggleUpgradeExtHub);
    ui.OnHotkey(ui::UiHotkey::ToggleExchangeAndTax);
    ui.OnHotkey(ui::UiHotkey::TogglePoliticsExt);
    ui.OnHotkey(ui::UiHotkey::ToggleSecurityHub);

    // 1. Progression Hub (ClassInit / PvpReset / CasteReward / AttackPart)
    {
        const auto rTab = findHit(ui::UiHitKind::ProgressionTab, 1u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::ProgressionExecute, 1u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::PvpPointReset);
    }

    // 2. Extended Upgrade Hub (Enchant / Gradeup / Levelup / Rankup / Leon)
    {
        const auto rTab = findHit(ui::UiHitKind::UpgradeExtTab, 4u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::UpgradeExtExecute, 4u);
        SYN_REQUIRE(rExec.w > 0.0f);
        const auto act = ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap);
        SYN_CHECK_EQ(act.kind, ui::UiActionKind::UpgradeExtExecute);
        SYN_CHECK_EQ(act.arg0, 4u);
    }

    // 3. Exchange & Tax Hub (Exchange / Tax / Sale / AutoLoot / BuffGoods)
    {
        const auto rTab = findHit(ui::UiHitKind::ExchangeTab, 3u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::ExchangeExecute, 3u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::AutoLootToggle);
    }

    // 4. Politics / Events / Help Hub (PatriarchReg / Vote / Shout / Committee / Event)
    {
        const auto rTab = findHit(ui::UiHitKind::PoliticsExtTab, 2u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::PoliticsExtExecute, 2u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::PatriarchShout);
    }

    // 5. Security Hub (2nd Pass Lock / Create / Change / Reset / Cash-ZM)
    {
        const auto rTab = findHit(ui::UiHitKind::SecurityTab, 2u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::SecurityExecute, 2u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::LockChangeSubmit);
    }

    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 30u);
    while (ui.CloseTopmostWindow()) {}
    SYN_CHECK(!ui.Settings().showSecurityHub);
    SYN_CHECK(!ui.Settings().showProgressionHub);
}

SYN_TEST(UiSystem, Wave5Complete126WindowsAndDebugOverlay)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);

    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.fps = 120.0;
    snap.mapIndex = 3u;
    snap.localPos = {12.5f, 4.0f, -30.0f};
    snap.debugStats.avgFrameMs = 8.33f;
    snap.debugStats.p95FrameMs = 9.10f;
    snap.debugStats.drawCalls = 42u;
    snap.debugStats.entities = 250u;
    snap.debugStats.workingSetMb = 312.5f;
    snap.debugStats.audioVoices = 4u;
    snap.pcBangTierName = "GOLD";
    snap.pcBangRemainMin = 120u;
    snap.playTimeMinutes = 95u;
    snap.lcbCommanderName = "ArchonLCB";
    snap.webBoardNotice = "WELCOME TO SYNAPTIX";

    ui.OnHotkey(ui::UiHotkey::ToggleDebugOverlay);
    ui.OnHotkey(ui::UiHotkey::ToggleUtilityHub);
    SYN_CHECK(ui.Settings().showDebugOverlay);
    SYN_CHECK(ui.Settings().showUtilityHub);

    const auto findHit = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    // Tab 0: PC-Bang claim
    {
        const auto rExec = findHit(ui::UiHitKind::UtilityExecute, 0u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::PcBangClaim);
    }
    // Tab 2: LCB command
    {
        const auto rTab = findHit(ui::UiHitKind::UtilityTab, 2u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::UtilityExecute, 2u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::LcbCommandExecute);
    }
    // Tab 4: Web Board open
    {
        const auto rTab = findHit(ui::UiHitKind::UtilityTab, 4u);
        SYN_REQUIRE(rTab.w > 0.0f);
        (void)ui.HandleMouseDown(rTab.x + rTab.w * 0.5f, rTab.y + rTab.h * 0.5f, 0u, snap);
        const auto rExec = findHit(ui::UiHitKind::UtilityExecute, 4u);
        SYN_REQUIRE(rExec.w > 0.0f);
        SYN_CHECK_EQ(ui.HandleMouseDown(rExec.x + rExec.w * 0.5f, rExec.y + rExec.h * 0.5f, 0u, snap).kind,
                     ui::UiActionKind::WebBoardOpen);
    }

    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 20u);
    SYN_CHECK(ui.CloseTopmostWindow());
    SYN_CHECK(!ui.Settings().showUtilityHub);
    SYN_CHECK(ui.CloseTopmostWindow());
    SYN_CHECK(!ui.Settings().showDebugOverlay);
}

SYN_TEST(UiSystem, Wave6ChatTabFilteringDraggableClampedWindowsAndEnhancedTooltips)
{
    ui::UiSystem ui;
    ui.SetScreen(ui::UiScreen::InGameHud);
    ui.PushChatMessage(1u, "Alice", "Hello normal");
    ui.PushChatMessage(2u, "Bob", "Party message");
    ui.PushChatMessage(3u, "Carol", "Guild rally");
    ui.PushChatMessage(4u, "Dave", "Secret whisper");
    ui.PushChatMessage(5u, "System", "Server notice");
    ui.PushChatMessage(6u, "Archon", "Race broadcast");

    world::RpgSystems rpg;
    ui::HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.rpg = &rpg;

    const auto findHit = [&](ui::UiHitKind kind, std::uint32_t param = 0u) -> ui::UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const ui::UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    // 1. Chat Tab Filtering (ALL has more text quads than single-channel filtered tab)
    std::vector<render::UiQuadInstance> allQuads;
    (void)ui.BuildFrameQuads(snap, allQuads);

    const auto rPtyTab = findHit(ui::UiHitKind::ChatTab, 2u);
    SYN_REQUIRE(rPtyTab.w > 0.0f);
    (void)ui.HandleMouseDown(rPtyTab.x + rPtyTab.w * 0.5f, rPtyTab.y + rPtyTab.h * 0.5f, 0u, snap);
    SYN_CHECK_EQ(ui.Settings().activeChatTab, 2u);

    std::vector<render::UiQuadInstance> ptyQuads;
    (void)ui.BuildFrameQuads(snap, ptyQuads);
    SYN_CHECK(ptyQuads.size() < allQuads.size());

    // 2. Draggable Window Positioning + Screen-Edge Clamping
    ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    const auto rTitle = findHit(ui::UiHitKind::WindowTitleBar, 0u);
    SYN_REQUIRE(rTitle.w > 0.0f);
    const float startX = rTitle.x + rTitle.w * 0.5f;
    const float startY = rTitle.y + rTitle.h * 0.5f;
    (void)ui.HandleMouseDown(startX, startY, 0u, snap);
    (void)ui.HandleMouseMove(startX + 900.0f, startY - 900.0f);
    (void)ui.HandleMouseUp(startX + 900.0f, startY - 900.0f, 0u, snap);

    const auto rMoved = findHit(ui::UiHitKind::WindowTitleBar, 0u);
    SYN_CHECK(rMoved.x >= 4.0f && rMoved.x <= (1280.0f - 220.0f - 4.0f));
    SYN_CHECK(rMoved.y >= 4.0f && rMoved.y <= (720.0f - 224.0f - 4.0f));
    SYN_CHECK(rMoved.y < rTitle.y);

    // 3. Enhanced Item Tooltip (upgrade stars + talic slots)
    world::RpgItem upgItem{};
    upgItem.serial = 42u;
    upgItem.tableCode = 6u;
    upgItem.itemIndex = 0u;
    upgItem.upgradeBits = world::RpgSystems::PackUpgradeBits(4u, {0u, 5u, 9u, 10u, 15u, 15u, 15u});
    const ui::UiItemTooltip tip = ui::UiSystem::FormatItemTooltip(upgItem, nullptr, nullptr);
    bool hasStarsAndTalics = false;
    for (const std::string& line : tip.lines)
    {
        if (line.find("[****...]") != std::string::npos && line.find("KEEN,FAVR,GRAC,MERC") != std::string::npos)
        {
            hasStarsAndTalics = true;
            break;
        }
    }
    SYN_CHECK(hasStarsAndTalics);
}

SYN_TEST(UiSystem, Wave7NameplateRadarEmblemBuffsOptionsAndEmoteExp)
{
    using namespace synaptix::ui;

    const NameplateStyleArgB partyColor = UiSystem::ResolveNameplateColor(0u, true, false, false, false);
    const NameplateStyleArgB guildColor = UiSystem::ResolveNameplateColor(0u, false, true, false, false);
    const NameplateStyleArgB wantedColor = UiSystem::ResolveNameplateColor(2u, false, false, false, true);
    const NameplateStyleArgB stealthColor = UiSystem::ResolveNameplateColor(2u, false, false, true, false);
    SYN_CHECK(partyColor.b > partyColor.r);
    SYN_CHECK(guildColor.g > guildColor.r);
    SYN_CHECK(wantedColor.r > wantedColor.g);
    SYN_CHECK(stealthColor.a < 0.9f);
    SYN_CHECK_EQ(UiSystem::ResolvePvpGradeBadgeTier(0u), 0u);
    SYN_CHECK_EQ(UiSystem::ResolvePvpGradeBadgeTier(15u), 0u);
    SYN_CHECK_EQ(UiSystem::ResolvePvpGradeBadgeTier(16u), 1u);
    SYN_CHECK_EQ(UiSystem::ResolvePvpGradeBadgeTier(63u), 3u);

    UiSystem ui;
    HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;

    const auto findHit = [&](UiHitKind kind, std::uint32_t param = 0u) -> UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    // 1. Lobby Rotate + Credits overlay
    ui.SetScreen(UiScreen::CharSelect);
    const std::vector<std::string> credits = {"SYNAPTIX RF ONLINE 4.15", "LEAD UI"};
    snap.wave7.creditsLines = credits;
    snap.wave7.showCredits = true;
    std::vector<render::UiQuadInstance> lobbyQuads;
    SYN_CHECK(ui.BuildFrameQuads(snap, lobbyQuads).totalQuads > 0u);

    const UiHitRect rRotLeft = findHit(UiHitKind::LobbyRotateLeft, 0u);
    SYN_REQUIRE(rRotLeft.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rRotLeft.x + 2.0f, rRotLeft.y + 2.0f, 0u, snap).kind,
                 UiActionKind::LobbyRotateLeft);

    const UiHitRect rRotRight = findHit(UiHitKind::LobbyRotateRight, 0u);
    SYN_REQUIRE(rRotRight.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rRotRight.x + 2.0f, rRotRight.y + 2.0f, 0u, snap).kind,
                 UiActionKind::LobbyRotateRight);

    const UiHitRect rCredits = findHit(UiHitKind::LobbyCreditsToggle, 0u);
    SYN_REQUIRE(rCredits.w > 0.0f);

    // 2. Loading Screen overlay
    ui.SetScreen(UiScreen::InGameHud);
    snap.wave7.showCredits = false;
    snap.wave7.loading.active = true;
    snap.wave7.loading.mapTitle = "CRAG MINE";
    snap.wave7.loading.progress01 = 0.65f;
    snap.wave7.loading.tipText = "LOADING TEST TIP";
    std::vector<render::UiQuadInstance> loadQuads;
    SYN_CHECK(ui.BuildFrameQuads(snap, loadQuads).totalQuads > 0u);

    // 3. In-game Guild Emblem, PvP Grade, 16-State Minimap (w/ stealth suppression), Buff Bar & Target Mob Tooltip
    snap.wave7.loading.active = false;
    snap.wave7.guildEmblem.valid = true;
    snap.wave7.pvpGrade = 32u;
    snap.targetUi.hasTarget = true;
    snap.targetUi.serial = 9001u;
    snap.targetUi.label = "Caliper";
    snap.wave7.targetMobDetail.raceName = "Bellato";
    snap.wave7.targetMobDetail.gradeName = "Boss";
    snap.wave7.targetMobDetail.elementalWeakness = "Fire";
    snap.wave7.targetMobDetail.activeDebuffs = {"Slow"};

    const std::vector<ActiveBuffIconUi> buffs = {
        {101u, 1u, 12.5f, false, "Haste"},
    };
    snap.wave7.activeBuffs = buffs;

    const std::vector<MinimapBlipUi> blipsWithStealth = {
        {10.0f, 10.0f, MinimapRadarBlipKind::PartyMember, "Healer", 1u},
        {20.0f, 20.0f, MinimapRadarBlipKind::StealthedSuppressed, "Hidden", 2u},
    };
    const std::vector<MinimapBlipUi> blipsVisibleOnly = {
        {10.0f, 10.0f, MinimapRadarBlipKind::PartyMember, "Healer", 1u},
    };
    snap.wave7.minimapBlips = blipsWithStealth;
    std::vector<render::UiQuadInstance> quadsStealth;
    (void)ui.BuildFrameQuads(snap, quadsStealth);

    snap.wave7.minimapBlips = blipsVisibleOnly;
    std::vector<render::UiQuadInstance> quadsVisible;
    (void)ui.BuildFrameQuads(snap, quadsVisible);
    // StealthedSuppressed must be skipped identically to not being present
    SYN_CHECK_EQ(quadsStealth.size(), quadsVisible.size());

    // Hover target frame -> mob detail tooltip adds extra tooltip quads
    snap.pointer.mouseX = 320.0f;
    snap.pointer.mouseY = 24.0f;
    std::vector<render::UiQuadInstance> quadsMobHover;
    (void)ui.BuildFrameQuads(snap, quadsMobHover);
    SYN_CHECK(quadsMobHover.size() > quadsVisible.size());
    snap.pointer.mouseX = 0.0f;
    snap.pointer.mouseY = 0.0f;

    // 4. Options Window Social Block Flags & Settings Delta
    ui.Settings().open = true;
    ui.Settings().activeOptionsTab = 0u;
    const UiHitRect rBlock = findHit(UiHitKind::OptionBlockFlag, 0u);
    SYN_REQUIRE(rBlock.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rBlock.x + 2.0f, rBlock.y + 2.0f, 0u, snap).kind,
                 UiActionKind::OptionBlockToggle);

    const UiHitRect rDelta = findHit(UiHitKind::OptionSettingDelta, 1u);
    SYN_REQUIRE(rDelta.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rDelta.x + 2.0f, rDelta.y + 2.0f, 0u, snap).kind,
                 UiActionKind::OptionSettingDelta);
    ui.Settings().open = false;

    // 5. Emote / EXP Recovery / PvP Reset Panel
    ui.OnHotkey(UiHotkey::ToggleEmoteExpPanel);
    SYN_CHECK(ui.Settings().showEmoteExpPanel);

    const UiHitRect rEmote = findHit(UiHitKind::EmoteTrigger, 0u);
    SYN_REQUIRE(rEmote.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rEmote.x + 2.0f, rEmote.y + 2.0f, 0u, snap).kind,
                 UiActionKind::EmotePlay);

    const UiHitRect rExpTab = findHit(UiHitKind::EmoteExpTab, 1u);
    SYN_REQUIRE(rExpTab.w > 0.0f);
    (void)ui.HandleMouseDown(rExpTab.x + 2.0f, rExpTab.y + 2.0f, 0u, snap);

    const UiHitRect rExpConfirm = findHit(UiHitKind::ExpRecoveryConfirm, 0u);
    SYN_REQUIRE(rExpConfirm.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rExpConfirm.x + 2.0f, rExpConfirm.y + 2.0f, 0u, snap).kind,
                 UiActionKind::ExpRecoveryConfirm);

    const UiHitRect rPvpTab = findHit(UiHitKind::EmoteExpTab, 2u);
    SYN_REQUIRE(rPvpTab.w > 0.0f);
    (void)ui.HandleMouseDown(rPvpTab.x + 2.0f, rPvpTab.y + 2.0f, 0u, snap);

    const UiHitRect rPvpConfirm = findHit(UiHitKind::PvpResetConfirm, 0u);
    SYN_REQUIRE(rPvpConfirm.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rPvpConfirm.x + 2.0f, rPvpConfirm.y + 2.0f, 0u, snap).kind,
                 UiActionKind::PvpResetConfirm);
}

SYN_TEST(UiSystem, Wave8TooltipsNameValidationBeltsQueueAndWindows)
{
    using namespace synaptix::ui;

    // 1. Rich-text <font color=#RRGGBB> markup parser (sub_62F560)
    const auto spans = UiSystem::ParseRichTooltipMarkup("<font color=#FF4020>CRIT +10%</font> NORMAL");
    SYN_REQUIRE(spans.size() >= 2u);
    SYN_CHECK(spans[0].r > 0.9f && spans[0].b < 0.2f);
    SYN_CHECK_EQ(spans[0].text, std::string("CRIT +10%"));

    // 2. Skill/Force, MAU Unit, Animus/Tower Tooltips & Special Item Modifiers
    SkillForceTooltipInput sfIn{};
    sfIn.abilityId = 12u;
    sfIn.name = "Holy Bolt";
    sfIn.masteryTier = 3u;
    sfIn.level = 7u;
    sfIn.fpCost = 45u;
    sfIn.cooldownSec = 3.5f;
    sfIn.rangeMeters = 18.0f;
    sfIn.effectSummary = "Light Strike";
    const UiItemTooltip sfTip = UiSystem::FormatSkillForceTooltip(sfIn);
    SYN_CHECK(sfTip.title.find("Holy Bolt") != std::string::npos);
    SYN_CHECK(!sfTip.lines.empty());

    MauUnitTooltipInput mauIn{};
    mauIn.frameName = "Goliath";
    mauIn.hp = 12000u;
    mauIn.maxHp = 15000u;
    mauIn.repairFeeDalant = 2500u;
    const UiItemTooltip mauTip = UiSystem::FormatMauUnitTooltip(mauIn);
    SYN_CHECK(mauTip.title.find("Goliath") != std::string::npos);

    AnimusTowerTooltipInput animIn{};
    animIn.kind = 0u;
    animIn.name = "Isis";
    animIn.level = 50u;
    const UiItemTooltip animTip = UiSystem::FormatAnimusTowerTooltip(animIn);
    SYN_CHECK(animTip.title.find("Isis") != std::string::npos);

    world::RpgItem talicItem{};
    talicItem.tableCode = 6u;
    talicItem.upgradeBits = world::RpgSystems::PackUpgradeBits(2u, {0u, 9u, 15u, 15u, 15u, 15u, 15u});
    const auto mods = UiSystem::ExpandSpecialItemModifiers(talicItem, nullptr);
    SYN_CHECK(!mods.empty());

    // 3. GlobalNameValidator (sub_7499E0)
    std::string reason;
    SYN_CHECK(!UiSystem::ValidateCharacterOrGuildName("", &reason));
    SYN_CHECK(!UiSystem::ValidateCharacterOrGuildName("GM_Test", &reason));
    SYN_CHECK(!UiSystem::ValidateCharacterOrGuildName("[Admin]", &reason));
    SYN_CHECK(!UiSystem::ValidateCharacterOrGuildName("OdinHero", &reason));
    SYN_CHECK(UiSystem::ValidateCharacterOrGuildName("BellatoAce", &reason));

    // 4. DecodeBagWindowPositions (sub_64B9D0)
    const std::array<std::uint32_t, 5> packed{
        (120u << 20u) | (80u << 9u),
        (300u << 20u) | (150u << 9u),
        0xFFFFFFFFu,
        0xFFFFFFFFu,
        0xFFFFFFFFu,
    };
    const BagWindowSavedPosUi bagPos = UiSystem::DecodeBagWindowPositions(0x03u, packed);
    SYN_CHECK(bagPos.bagOpen[0] && bagPos.bagOpen[1] && !bagPos.bagOpen[2]);
    SYN_CHECK(bagPos.bagX[0] > 119.0f && bagPos.bagY[0] > 79.0f);

    // 5. 4-Belt Hotbar, SkillForceQueue, AuxEquipBoard & Wave 8 Windows
    UiSystem ui;
    ui.SetScreen(UiScreen::InGameHud);
    HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;

    const std::vector<AuxiliaryEquipSlotUi> aux{{0u, 1u, 2u, 30.0f, "Charm", true}};
    const std::vector<SkillForceQueueEntryUi> q{{0u, 5u, 3u, 2.5f, 10.0f, false, "Haste"}};
    const std::vector<CombineCandidateSlotUi> comb{{0u, "Leon Bow", 5000u, 75.0f}};
    const std::vector<UnitStoreFrameUi> mauFrames{{1u, "Catapult", 40000u, "Vulcan"}};
    const std::vector<VendingItemSlotUi> vend{{0u, "Keen Talic", 15000u}};
    const std::vector<DailyToolBoxUi> daily{{0u, false, "Supply Box", 4u}};

    snap.wave8.auxSlots = aux;
    snap.wave8.skillForceQueue = q;
    snap.wave8.combineCandidates = comb;
    snap.wave8.cashSetPlus.active = true;
    snap.wave8.cashSetPlus.eventTitle = "SET PLUS";
    snap.wave8.cashSetPlus.claimable = true;
    snap.wave8.unitStoreFrames = mauFrames;
    snap.wave8.vendingSlots = vend;
    snap.wave8.dailyToolBoxes = daily;
    snap.wave8.battleMission.bannerActive = true;
    snap.wave8.battleMission.bannerTitle = "CHIP WAR";
    snap.wave8.battleMission.missionActive = true;
    snap.wave8.battleMission.missionTitle = "HOLD MINE";
    snap.wave8.questReward.valid = true;
    snap.wave8.questReward.questTitle = "REWARD";
    snap.wave8.questReward.expPct = 12.5f;

    const auto findHit = [&](UiHitKind kind, std::uint32_t param = 0u) -> UiHitRect
    {
        ui.RebuildHitRects(snap);
        for (const UiHitRect& r : ui.LastHitRects())
        {
            if (r.kind == kind && r.param == param)
            {
                return r;
            }
        }
        return {};
    };

    const UiHitRect rBelt2 = findHit(UiHitKind::HotbarBeltSelect, 2u);
    SYN_REQUIRE(rBelt2.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rBelt2.x + 2.0f, rBelt2.y + 2.0f, 0u, snap).kind,
                 UiActionKind::HotbarBeltSelect);
    SYN_CHECK_EQ(ui.ActiveHotbarBelt(), 2u);

    const UiHitRect rQCancel = findHit(UiHitKind::SkillQueueCancel, 0u);
    SYN_REQUIRE(rQCancel.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rQCancel.x + 2.0f, rQCancel.y + 2.0f, 0u, snap).kind,
                 UiActionKind::SkillQueueCancel);

    const UiHitRect rAux = findHit(UiHitKind::AuxEquipSlot, 0u);
    SYN_REQUIRE(rAux.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rAux.x + 2.0f, rAux.y + 2.0f, 0u, snap).kind,
                 UiActionKind::AuxEquipSlot);

    ui.OnHotkey(UiHotkey::ToggleUpgrade);
    const UiHitRect rComb = findHit(UiHitKind::CombineResultConfirm, 0u);
    SYN_REQUIRE(rComb.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rComb.x + 2.0f, rComb.y + 2.0f, 0u, snap).kind,
                 UiActionKind::CombineResultConfirm);
    ui.OnHotkey(UiHotkey::ToggleUpgrade);

    ui.Settings().showExchangeAndTax = true;
    ui.Settings().activeExchangeTab = 3u;
    const UiHitRect rAutoTake = findHit(UiHitKind::AutoTakeFilterToggle, 0u);
    SYN_REQUIRE(rAutoTake.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rAutoTake.x + 2.0f, rAutoTake.y + 2.0f, 0u, snap).kind,
                 UiActionKind::AutoTakeFilterToggle);
    ui.Settings().activeExchangeTab = 0u;
    ui.Settings().showExchangeAndTax = false;
    const UiHitRect rCashPlus = findHit(UiHitKind::CashSetPlusClaim, 0u);
    SYN_REQUIRE(rCashPlus.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rCashPlus.x + 2.0f, rCashPlus.y + 2.0f, 0u, snap).kind,
                 UiActionKind::CashSetPlusClaim);

    ui.Settings().showUnitControl = true;
    const UiHitRect rUnitBuy = findHit(UiHitKind::UnitStorePurchase, 0u);
    SYN_REQUIRE(rUnitBuy.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rUnitBuy.x + 2.0f, rUnitBuy.y + 2.0f, 0u, snap).kind,
                 UiActionKind::UnitStorePurchase);
    ui.Settings().showUnitControl = false;

    ui.Settings().showUtsMarket = true;
    ui.Settings().activeUtsTab = 0u;
    const UiHitRect rBracket = findHit(UiHitKind::VendingBracketSelect, 1u);
    SYN_REQUIRE(rBracket.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rBracket.x + 2.0f, rBracket.y + 2.0f, 0u, snap).kind,
                 UiActionKind::VendingBracketSelect);
    ui.Settings().showUtsMarket = false;

    ui.Settings().showUtilityHub = true;
    ui.Settings().activeUtilityTab = 1u;
    const UiHitRect rDaily = findHit(UiHitKind::DailyToolClaim, 0u);
    SYN_REQUIRE(rDaily.w > 0.0f);
    SYN_CHECK_EQ(ui.HandleMouseDown(rDaily.x + 2.0f, rDaily.y + 2.0f, 0u, snap).kind,
                 UiActionKind::DailyToolClaim);
    ui.Settings().activeUtilityTab = 0u;
    ui.Settings().showUtilityHub = false;

    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 10u);
}

SYN_TEST(UiSystem, Wave9IconResolverBubblesTargetBoardBoardsCartsAndQbi)
{
    using namespace synaptix::ui;

    // 1. Packed icon cell resolver (sub_747400)
    const PackedIconCellUi ic = UiSystem::ResolvePackedIconCell((3u << 28u) | 19u);
    SYN_CHECK(ic.valid);
    SYN_CHECK_EQ(ic.sheetPage, 3u);
    SYN_CHECK_EQ(ic.col, 3u);
    SYN_CHECK_EQ(ic.row, 2u);
    SYN_CHECK(!UiSystem::ResolvePackedIconCell(0u).valid);

    // 2. Chat bubble color (sub_44CB40)
    SYN_CHECK(UiSystem::ResolveChatBubbleColorArgb(1u) != UiSystem::ResolveChatBubbleColorArgb(2u));
    SYN_CHECK(UiSystem::ResolveChatBubbleColorArgb(3u) != UiSystem::ResolveChatBubbleColorArgb(4u));

    // 3. CNpc 150+ action router (sub_4613A0)
    const NpcServiceRouteResult npcShop = UiSystem::RouteNpcServiceAction(1u);
    SYN_CHECK(npcShop.handled);
    SYN_CHECK_EQ(npcShop.category, NpcServiceCategory::Shop);

    // 4. CBoardManager message router (sub_4F7160 / sub_4F87A0 / sub_5391F0 / sub_5382B0)
    const BoardManagerMsgResult bm1 = UiSystem::RouteBoardManagerMessage(0x410u);
    SYN_CHECK(bm1.handled && bm1.openRequested);
    const BoardManagerMsgResult bm2 = UiSystem::RouteBoardManagerMessage(0x1200u);
    SYN_CHECK(bm2.handled);

    // 5. CItemBoard drag-drop/split/box-open/trunk-transfer (sub_474630..sub_4761A0)
    const ItemBoardActionResult ibSplit = UiSystem::RouteItemBoardAction(ItemBoardOpKind::SplitStack, 0u, 0u, 1u, 2u, 5u);
    SYN_CHECK(ibSplit.allowed);
    SYN_CHECK_EQ(ibSplit.splitQty, 5u);
    SYN_CHECK(!UiSystem::RouteItemBoardAction(ItemBoardOpKind::SplitStack, 0u, 0u, 1u, 2u, 0u).allowed);

    // 6. CGUIItemUpgradeWindow & CEventItemCombineBoard (sub_5EF3B0 / sub_471250)
    std::array<world::RpgItem, 2> bag{};
    bag[0].serial = 101u;
    bag[0].tableCode = 17u; // Talic (T17, index < 16)
    bag[0].itemIndex = 0u;
    bag[0].quantity = 1u;
    bag[1].serial = 102u;
    bag[1].tableCode = 20u; // Gem/Booty (T20)
    bag[1].itemIndex = 0u;
    bag[1].quantity = 1u;
    const UpgradeMaterialScanResult upgScan = UiSystem::ScanUpgradeMaterials(bag);
    SYN_CHECK(upgScan.eligible);
    SYN_CHECK(!upgScan.talicBagSlots.empty());
    SYN_CHECK(!upgScan.gemBagSlots.empty());
    const EventCombinePreviewUi evComb = UiSystem::EvaluateEventItemCombine(bag, 1500u);
    SYN_CHECK(evComb.eligible);
    SYN_CHECK_EQ(evComb.feeDalant, 1500u);

    // 7. CCashShopBoard, CShopTradeBoard, CVendingMachineBoard (sub_4A70E0 / sub_4B6CB0 / sub_4BF040)
    SYN_CHECK(UiSystem::ValidateCashShopCart(500u, 2u, 1000u, false).valid);
    SYN_CHECK(!UiSystem::ValidateCashShopCart(500u, 3u, 1000u, false).valid);
    SYN_CHECK(!UiSystem::ValidateCashShopCart(500u, 1u, 1000u, true, "").valid);
    SYN_CHECK(UiSystem::ValidateCashShopCart(500u, 1u, 1000u, true, "Friend").valid);

    const ShopTradeCartPreview stPrev = UiSystem::PreviewShopTradeCart(1000u, 2u, 10u, false);
    SYN_CHECK_EQ(stPrev.subtotalDalant, 2000u);
    SYN_CHECK_EQ(stPrev.taxDalant, 200u);
    SYN_CHECK_EQ(stPrev.totalDalant, 2200u);

    const VendingBoardTooltipUi vendTip = UiSystem::FormatVendingBoardTooltip("Keen Talic", "Merchant", 5000u, 5u);
    SYN_CHECK(vendTip.title.find("Keen Talic") != std::string::npos);
    SYN_CHECK(vendTip.sellerLine.find("Merchant") != std::string::npos);

    // 8. CMacroSystem (sub_5A4A30) & QBI target resolver (sub_424D20)
    const MacroCommandParseResult macro = UiSystem::ParseMacroSystemCommand("F1 /party Go!", "Ares");
    SYN_CHECK(macro.valid);
    SYN_CHECK_EQ(macro.prefixTag, std::string("F1"));
    SYN_CHECK(macro.formattedLine.find("Ares") != std::string::npos);

    const QbiTargetPointUi qbi = UiSystem::ResolveQbiUiTarget(0u, 1280u, 720u);
    SYN_CHECK(qbi.found);
    SYN_CHECK(qbi.centerX > 0.0f && qbi.centerY > 0.0f);

    // 9. HUD rendering for ChatBubble, TargetBoard, NetDelay & QBI pointer
    UiSystem ui;
    ui.SetScreen(UiScreen::InGameHud);
    HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    const std::vector<ChatBubbleUi> bubbles{{10u, 1u, 0u, 5000.0f, "Hello RF!"}};
    snap.wave9.chatBubbles = bubbles;
    snap.wave9.targetBoard.valid = true;
    snap.wave9.targetBoard.serial = 42u;
    snap.wave9.targetBoard.name = "Caliper";
    snap.wave9.targetBoard.hpRatio = 0.75f;
    snap.wave9.targetBoard.pvpGrade = 32u;
    snap.wave9.netDelay.visible = true;
    snap.wave9.netDelay.pingMs = 22u;
    snap.wave9.netDelay.sendBytesPerSec = 1024u;
    snap.wave9.netDelay.recvBytesPerSec = 2048u;
    snap.wave9.activeQbiTargetId = 0u;
    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 10u);
}

SYN_TEST(UiSystem, Wave10KeyMapOreSplitCashBasketLinkCharGuildQuestQbiAndBoards)
{
    using namespace synaptix::ui;

    // 1. CKeyMapMgr (sub_54B510)
    const auto defKeys = UiSystem::LoadKeyMapIniOrDefault("");
    SYN_CHECK_EQ(defKeys.size(), 7u);
    const auto customKeys = UiSystem::LoadKeyMapIniOrDefault("[WINDOW]\nTOGGLE_INVENTORY=B,CTRL\n");
    bool foundCustom = false;
    for (const auto& k : customKeys)
    {
        if (k.actionName == "TOGGLE_INVENTORY" && k.virtualKey == 'B' && k.ctrl && k.category == 3u)
        {
            foundCustom = true;
        }
    }
    SYN_CHECK(foundCustom);

    // 2. UnmannedMiner::OreInventory (sub_5044F0)
    const OreStackSplitResult oreOk = UiSystem::EvaluateOreInventorySplit(0x8315u, 50u, 20u);
    SYN_CHECK(oreOk.valid);
    SYN_CHECK_EQ(oreOk.splitQty, 20u);
    SYN_CHECK_EQ(oreOk.remainQty, 30u);
    SYN_CHECK(UiSystem::EvaluateOreInventorySplit(1282u, 10u, 3u).valid);
    SYN_CHECK(!UiSystem::EvaluateOreInventorySplit(0x1000u, 10u, 3u).valid);

    // 3. CGUICashShopBasketWindow & CGUICashLimitedEditionWindow (sub_65B630 / sub_65D0F0)
    const std::array<CashShopBasketEntryUi, 2> basket{{{1u, "Scroll", 250u, 2u}, {2u, "Box", 500u, 1u}}};
    SYN_CHECK_EQ(UiSystem::ComputeCashShopBasketTotal(basket), 1000u);
    const CashLimitedEditionUi ltd{10u, "Gold Booster", 3u, 10u, 800u, false};
    SYN_CHECK(UiSystem::CanPurchaseCashLimitedEdition(ltd, 800u));
    SYN_CHECK(!UiSystem::CanPurchaseCashLimitedEdition(ltd, 799u));

    // 4. CGUILinkWindow (sub_63CC60) & CBeltSkillBoard (sub_48EDB0)
    SYN_CHECK_EQ(UiSystem::ResolveLinkWindowFlatIndex(2u, 7u), 27u);
    SYN_CHECK_EQ(UiSystem::MapBeltSkillSlotIndex(3u, 4u), 34u);

    // 5. CGUICharInfoBoard (sub_6362A0) & GUI::GuildFindDialogBox (sub_72DFB0)
    const CharInfoBoardUi ci{"Ares", "Warrior", 55u, 1200u, 1800u, 950u, 4000u, 120u};
    SYN_CHECK(!UiSystem::FormatCharInfoBoardLines(ci).empty());
    const std::array<GuildFindEntryUi, 2> guilds{{{1u, "Vanguard", "Ares", 3u, 40u}, {2u, "Shadow", "Nyx", 2u, 12u}}};
    const auto filtered = UiSystem::FilterGuildFindEntries(guilds, "van");
    SYN_CHECK_EQ(filtered.size(), 1u);
    SYN_CHECK_EQ(filtered[0].guildName, std::string("Vanguard"));

    // 6. CGUIQuestWindow (sub_705380) & CQBI_Processor (sub_426990 / sub_4260C0)
    QuestRewardPreviewUi q{};
    q.valid = true;
    q.questTitle = "Crag Mine";
    q.dalantReward = 5000u;
    q.expPct = 15.0f;
    SYN_CHECK(!UiSystem::FormatQuestWindowRewardTooltip(q).empty());
    SYN_CHECK(UiSystem::EvaluateQbiCursorStep(1u, true).completed);
    SYN_CHECK(!UiSystem::EvaluateQbiUiStep(0u, false).completed);

    // 7. CGUIItemWindow 14-tier split (sub_50CE30), belt/bag activation (sub_475510), CBoardObject tooltips
    const ItemStackSplitTierResult tSplit = UiSystem::ComputeItemWindowTierSplit(1u, 99u); // tier 1 -> 5
    SYN_CHECK(tSplit.allowed);
    SYN_CHECK_EQ(tSplit.splitQty, 5u);
    SYN_CHECK_EQ(tSplit.remainQty, 94u);
    SYN_CHECK(UiSystem::ActivateBeltOrBagItem(1u, 5u, 100u));
    SYN_CHECK(!UiSystem::ActivateBeltOrBagItem(4u, 0u, 100u));
    const UiItemTooltip boTip = UiSystem::FormatBoardObjectInspectTooltip(1u, "Beam Saber", 500u, 800u);
    SYN_CHECK(boTip.title.find("Beam Saber") != std::string::npos);

    // 8. CPostBoard (sub_4838B0), CTradeBoard (sub_4B2F80), CJournalBoard (sub_49B3E0), PCRoom & Help
    SYN_CHECK(UiSystem::ValidatePostBoardSend("Bob", "Hi", 1000u, 1100u));
    SYN_CHECK(!UiSystem::ValidatePostBoardSend("Bob", "Hi", 1000u, 1099u));
    const TradeBoardLockStatus tr = UiSystem::EvaluateTradeBoardLock(true, true, 1u);
    SYN_CHECK(tr.canConfirm);
    SYN_CHECK(!UiSystem::FormatJournalBoardEntry("Hunt", 5u, 10u, false).empty());
    SYN_CHECK(!UiSystem::FormatPcRoomItemBanner("GOLD", 60u).empty());
    SYN_CHECK(!UiSystem::ResolveGuiHelpTopicText(0u).empty());
}
} // namespace synaptix::ui::tests
