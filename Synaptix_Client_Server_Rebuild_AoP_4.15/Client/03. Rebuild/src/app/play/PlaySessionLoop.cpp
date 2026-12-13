#include "app/play/PlaySessionInternal.h"

#include "app/RuntimeHardening.h"
#include "assets/MiscAssets.h"
#include "core/Clock.h"
#include "core/EngineConfig.h"
#include "core/File.h"
#include "core/FrameLimiter.h"
#include "core/JobSystem.h"
#include "net/DefaultSet.h"
#include "render/PngWriter.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace synaptix::app
{
namespace play_detail
{
namespace
{
std::string NormalizeMapSpec(std::string_view rawPath)
{
    std::string spec(rawPath);
    std::replace(spec.begin(), spec.end(), '\\', '/');
    if (spec.size() >= 2 && spec[0] == '.' && spec[1] == '/')
    {
        spec.erase(0, 2);
    }
    if (spec.find('.') == std::string::npos)
    {
        spec += ".bsp";
    }
    return spec;
}
} // namespace

void EnsureMapLoaded(PlaySessionState& state, std::uint16_t mapIdx)
{
    if (state.loadedMapIdx.has_value() && *state.loadedMapIdx == mapIdx)
    {
        return;
    }
    state.loadedMapIdx = mapIdx;
    if (!state.options.assetsPath.has_value() || !state.mapTable || mapIdx >= state.mapTable->table.MapCount())
    {
        return;
    }
    if (LoadMapBspCollision(*state.options.assetsPath, state.mapTable->table, mapIdx, state.activeCollision, state.log))
    {
        state.sync.SetCollision(&state.activeCollision);
    }
    LoadWave6SurfaceMap(state, mapIdx);
    const std::string spec = NormalizeMapSpec(state.mapTable->table.Map(mapIdx).bspPath);
    (void)state.mapScene->LoadMap(*state.options.assetsPath, spec);
    (void)state.mapScene->Initialize();
    if (state.audio != nullptr)
    {
        state.audio->SetZoneBgm(mapIdx, false);
    }
}

namespace
{
void StepLobbyPhase(PlaySessionState& state, std::span<const InputEvent> winEvents, std::uint64_t nowMs)
{
    if (state.phase == PlayPhase::Title)
    {
        bool skipTitle = (nowMs - state.titleStartMs >= 1500u);
        for (const InputEvent& ev : winEvents)
        {
            if ((ev.kind == InputEventKind::KeyDown &&
                 (ev.code == VK_ESCAPE || ev.code == VK_RETURN || ev.code == VK_SPACE)) ||
                ev.kind == InputEventKind::MouseButtonDown)
            {
                skipTitle = true;
            }
        }
        if (skipTitle)
        {
            (void)state.appState.Transition(AppState::Lobby);
            state.phase = PlayPhase::LobbyMenu;
            state.ui.SetScreen(ui::UiScreen::LobbyMenu);
        }
        return;
    }
    if (state.phase == PlayPhase::LobbyMenu)
    {
        StepLobbyMenuPhase(state, winEvents, nowMs);
        return;
    }
    if (state.phase == PlayPhase::Login)
    {
        for (const InputEvent& ev : winEvents)
        {
            DispatchLobbyUiMouse(state, ev, nowMs);
            if (ev.kind == InputEventKind::CharUtf16)
            {
                if (state.loginUi.activeField == 0)
                {
                    AppendAsciiChar(state.loginUi.username, ev.code, 16u);
                }
                else
                {
                    AppendAsciiChar(state.loginPassword, ev.code, 16u);
                }
            }
            else if (ev.kind == InputEventKind::KeyDown)
            {
                if (ev.code == VK_ESCAPE && !state.loginStarted)
                {
                    state.phase = PlayPhase::LobbyMenu;
                    state.ui.SetScreen(ui::UiScreen::LobbyMenu);
                    return;
                }
                else if (ev.code == VK_TAB)
                {
                    state.loginUi.activeField = (state.loginUi.activeField == 0) ? 1u : 0u;
                }
                else if (ev.code == VK_RETURN && !state.loginStarted)
                {
                    BeginLogin(state);
                }
            }
        }
        if (state.loginStarted)
        {
            (void)state.loginClient.Pump();
            if (state.loginClient.HasFailed())
            {
                state.loginStarted = false;
                state.loginUi.connecting = false;
                state.loginUi.statusText = state.loginClient.ErrorMessage();
            }
            else if (state.loginClient.State() == net::LoginState::WorldListReceived)
            {
                state.worldsUi.clear();
                for (const auto& w : state.loginClient.Worlds())
                {
                    state.worldsUi.push_back(ui::WorldChoiceUi{w.index, w.name, w.open});
                }
                state.selectedWorldIdx = std::min<std::size_t>(
                    state.options.probeWorld, state.worldsUi.empty() ? 0u : state.worldsUi.size() - 1u);
                state.phase = PlayPhase::ServerSelect;
                state.ui.SetScreen(ui::UiScreen::ServerSelect);
            }
            else if (state.loginClient.IsComplete())
            {
                state.phase = PlayPhase::ZoneConnecting;
                state.zoneConnectStarted = true;
                (void)state.zoneSession.BeginConnect(state.loginClient.SelectedZoneHandoff(), nowMs);
            }
        }
    }
    else if (state.phase == PlayPhase::ServerSelect)
    {
        for (const InputEvent& ev : winEvents)
        {
            DispatchLobbyUiMouse(state, ev, nowMs);
            if (ev.kind == InputEventKind::KeyDown && !state.worldsUi.empty())
            {
                if (ev.code == VK_UP && state.selectedWorldIdx > 0)
                {
                    --state.selectedWorldIdx;
                }
                else if (ev.code == VK_DOWN && state.selectedWorldIdx + 1 < state.worldsUi.size())
                {
                    ++state.selectedWorldIdx;
                }
                else if (ev.code >= '1' && ev.code <= '9')
                {
                    const std::size_t idx = static_cast<std::size_t>(ev.code - '1');
                    if (idx < state.worldsUi.size())
                    {
                        state.selectedWorldIdx = idx;
                    }
                }
                else if (ev.code == VK_RETURN && state.loginClient.State() == net::LoginState::WorldListReceived)
                {
                    (void)state.loginClient.SelectWorld(state.worldsUi[state.selectedWorldIdx].index);
                }
            }
        }
        (void)state.loginClient.Pump();
        if (state.loginClient.IsComplete())
        {
            state.phase = PlayPhase::ZoneConnecting;
            state.zoneConnectStarted = true;
            state.zoneConnectStartMs = nowMs;
            (void)state.zoneSession.BeginConnect(state.loginClient.SelectedZoneHandoff(), nowMs);
        }
    }
    else if (state.phase == PlayPhase::ZoneConnecting)
    {
        if (state.zoneConnectStarted)
        {
            (void)state.zoneSession.Tick(nowMs);
            if (state.zoneSession.State() == net::ZoneState::CharListReceived)
            {
                (void)state.appState.Transition(AppState::Lobby);
                state.phase = PlayPhase::CharSelect;
                state.ui.SetScreen(ui::UiScreen::CharSelect);
            }
            else if (state.zoneSession.IsFieldReady())
            {
                (void)state.appState.Transition(AppState::Lobby);
                (void)state.appState.Transition(AppState::World);
                state.phase = PlayPhase::InWorld;
                state.ui.SetScreen(ui::UiScreen::InGameHud);
            }
            else if (state.zoneSession.IsRejected() || (nowMs - state.zoneConnectStartMs >= 8000u))
            {
                state.loginUi.statusText = state.zoneSession.IsRejected()
                                               ? state.zoneSession.ErrorMessage()
                                               : "Zone connection timed out";
                state.zoneSession.ResetForReconnect();
                state.zoneConnectStarted = false;
                state.loginStarted = false;
                state.loginUi.connecting = false;
                state.phase = state.options.launcherMode ? PlayPhase::LobbyMenu : PlayPhase::Login;
                state.ui.SetScreen(state.options.launcherMode ? ui::UiScreen::LobbyMenu : ui::UiScreen::Login);
            }
        }
    }
    else if (state.phase == PlayPhase::CharSelect)
    {
        (void)state.zoneSession.Tick(nowMs);
        state.charsUi.clear();
        for (const auto& ch : state.zoneSession.Characters())
        {
            state.charsUi.push_back(ui::CharSlotUi{ch.slotIndex, ch.name, ch.classCode, ch.raceSexCode, ch.level, ch.dalant});
        }
        for (const InputEvent& ev : winEvents)
        {
            DispatchLobbyUiMouse(state, ev, nowMs);
            if (ev.kind == InputEventKind::KeyDown)
            {
                if (ev.code >= '1' && ev.code <= '3')
                {
                    state.selectedCharIdx = static_cast<std::size_t>(ev.code - '1');
                }
                else if (ev.code == VK_UP && state.selectedCharIdx > 0)
                {
                    --state.selectedCharIdx;
                }
                else if (ev.code == VK_DOWN && state.selectedCharIdx < 2)
                {
                    ++state.selectedCharIdx;
                }
                else if (ev.code == 'N')
                {
                    state.ui.CharCreate().slotIndex = static_cast<std::uint8_t>(state.selectedCharIdx);
                    state.ui.CharCreate().name.clear();
                    state.phase = PlayPhase::CharCreate;
                    state.ui.SetScreen(ui::UiScreen::CharCreate);
                }
                else if (ev.code == VK_DELETE)
                {
                    (void)state.zoneSession.SendDeleteCharacter(static_cast<std::uint8_t>(state.selectedCharIdx));
                }
                else if (ev.code == VK_RETURN)
                {
                    (void)state.zoneSession.SelectCharacter(static_cast<std::uint8_t>(state.selectedCharIdx));
                }
            }
        }
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.appState.Transition(AppState::Lobby);
            (void)state.appState.Transition(AppState::World);
            state.phase = PlayPhase::InWorld;
            state.ui.SetScreen(ui::UiScreen::InGameHud);
        }
    }
    else if (state.phase == PlayPhase::CharCreate)
    {
        (void)state.zoneSession.Tick(nowMs);
        for (const InputEvent& ev : winEvents)
        {
            DispatchLobbyUiMouse(state, ev, nowMs);
            if (ev.kind == InputEventKind::CharUtf16)
            {
                AppendAsciiChar(state.ui.CharCreate().name, ev.code, 16u);
            }
            else if (ev.kind == InputEventKind::KeyDown)
            {
                if (ev.code == VK_ESCAPE)
                {
                    state.phase = PlayPhase::CharSelect;
                    state.ui.SetScreen(ui::UiScreen::CharSelect);
                }
                else if (ev.code == VK_TAB)
                {
                    state.ui.CharCreate().raceSexCode =
                        static_cast<std::uint8_t>((state.ui.CharCreate().raceSexCode + 1u) % 5u);
                }
                else if (ev.code == VK_RETURN && state.ui.CharCreate().IsValid())
                {
                    net::CharCreateRequest req{};
                    req.slotIndex = state.ui.CharCreate().slotIndex;
                    req.name = state.ui.CharCreate().name;
                    req.raceSexCode = state.ui.CharCreate().raceSexCode;
                    req.classCode = state.ui.CharCreate().classCode;
                    req.baseShape = state.ui.CharCreate().PackBaseShape();
                    (void)state.zoneSession.SendCreateCharacter(req);
                    state.phase = PlayPhase::CharSelect;
                    state.ui.SetScreen(ui::UiScreen::CharSelect);
                }
            }
        }
    }
}
} // namespace

void BeginLogin(PlaySessionState& state)
{
    if (state.loginUi.username.empty() || state.loginPassword.empty())
    {
        state.loginUi.statusText = "ENTER USERNAME AND PASSWORD";
        return;
    }
    state.loginUi.connecting = true;
    state.loginUi.statusText = "CONNECTING TO LOGINSERVER...";
    const auto rc = state.loginClient.BeginConnect(ResolveIpv4Host(state.loginUi.host), state.loginUi.port,
                                                   state.loginUi.username, state.loginPassword, 0,
                                                   state.options.probeWorld, state.options.autoPlay);
    if (!rc)
    {
        state.loginUi.connecting = false;
        state.loginUi.statusText = rc.GetError().message;
        return;
    }
    state.loginStarted = true;
}
} // namespace play_detail

int RunInteractivePlaySession(const AppOptions& options, core::Log& log)
{
    auto statePtr = std::make_unique<play_detail::PlaySessionState>(options, log);
    play_detail::PlaySessionState& state = *statePtr;

    WindowDesc wDesc{};
    wDesc.title = L"Synaptix RF Online 4.15 x64";
    wDesc.title = L"Reforged Faith Online (Synaptix x64)";
    wDesc.clientWidth = options.width;
    wDesc.clientHeight = options.height;
    wDesc.hidden = options.hidden;
    wDesc.borderless = options.borderless;
    wDesc.escapeClosesWindow = false;
    auto wRes = Window::Create(wDesc);
    if (!wRes)
    {
        log.Write(core::LogLevel::Error, "play", wRes.GetError().message);
        return 1;
    }
    state.window = std::move(wRes).TakeValue();

    render::RenderDeviceDesc dDesc{};
    dDesc.nativeWindow = state.window->NativeHandle();
    dDesc.width = std::max<std::uint32_t>(1, state.window->ClientWidth());
    dDesc.height = std::max<std::uint32_t>(1, state.window->ClientHeight());
    dDesc.enableDebugLayer = options.d3dDebug;
    dDesc.useWarp = options.warp;
    dDesc.allowTearing = true;
    dDesc.preferredAdapter = options.preferredAdapter;
    auto dRes = render::RenderDevice::Create(dDesc, log);
    if (!dRes)
    {
        log.Write(core::LogLevel::Error, "play", dRes.GetError().message);
        return 1;
    }
    state.device = std::move(dRes).TakeValue();

    state.scene = std::make_unique<render::SceneTarget>(*state.device, options.renderScale);
    state.mapScene = std::make_unique<render::AssetPreviewScene>(*state.device);
    state.charRenderer = std::make_unique<render::ModularCharacterRenderer>(*state.device);
    state.vfxRenderer = std::make_unique<render::BatchedVfxRenderer>();
    state.uiRenderer = std::make_unique<render::UiQuadRenderer>();
    state.gpuTimer = std::make_unique<render::GpuTimer>(*state.device);

    bool fatal = !state.scene->Initialize().Ok() || !state.vfxRenderer->Initialize(*state.device).Ok() ||
                 !state.uiRenderer->Initialize(*state.device).Ok();
    if (!fatal && options.assetsPath.has_value())
    {
        play_detail::LoadBootUiTextures(state);
    }
    if (!fatal && !options.autoPlay && !options.frames.has_value() && !options.captureStatesDir.has_value())
    {
        play_detail::PlayIntroTitleSplash(state);
    }
    if (!fatal && !state.quitRequested)
    {
        play_detail::PresentBootLoadingStep(state, 0.0f, "");
    }
    if (!fatal && !state.quitRequested && options.assetsPath.has_value())
    {
        (void)state.uiRenderer->LoadIconAtlasFromSpr(*options.assetsPath / "SpriteImage" / "item.spr");
        (void)state.uiRenderer->LoadUiSkinFromInstall(*options.assetsPath);
        (void)state.uiRenderer->LoadMinimapRadarForMap(*options.assetsPath, "Cor_Field.spr");
        (void)state.vfxRenderer->LoadParticleTextureFromDds(
            *options.assetsPath / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" /
            "magic_jupiter01.dds");
        play_detail::PresentBootLoadingStep(state, 0.15f, "");
    }
    (void)state.gpuTimer->Initialize();

    std::uint32_t racesLoaded = 0;
    std::uint32_t partsLoaded = 0;
    std::optional<core::EngineConfig> loadedEngineCfg;
    if (options.assetsPath.has_value() && !state.quitRequested)
    {
        play_detail::LoadBootDataTables(state, loadedEngineCfg);
        play_detail::PresentBootLoadingStep(state, 0.35f, "");
        LoadModularRacesFromInstall(*options.assetsPath, *state.charRenderer, racesLoaded, partsLoaded, log);
        play_detail::PresentBootLoadingStep(state, 0.55f, "");
    }
    else
    {
        state.charRenderer->RegisterSyntheticTestRace(0);
    }
    play_detail::LoadLobbyStageOnBoot(state);
    if (!state.mapScene->Initialize().Ok() || !state.charRenderer->Initialize().Ok() ||
        !state.charRenderer->UploadRegisteredAssets().Ok())
    {
        fatal = true;
    }
    play_detail::PresentBootLoadingStep(state, 0.72f, "");

    core::JobSystem jobs;
    core::FrameLimiter limiter(options.fpsLimit.value_or(options.vsync ? 60.0 : 0.0));
    state.audio = options.assetsPath.has_value() ? std::make_unique<audio::AudioEngine>(*options.assetsPath) : nullptr;
    play_detail::LoadBootAudioAndEffects(state, loadedEngineCfg);
    state.synMods.SetWatermark("SYNAPTIX x64");
    state.sync.SetCombatSystem(&state.combat);
    state.sync.SetRpgSystems(&state.rpg);
    state.sync.SetEndgameSystems(&state.endgame);
    state.sync.SetSynaptixMods(&state.synMods);
    play_detail::PresentBootLoadingStep(state, 0.88f, "");

    std::uint32_t d3dErrors = 0;
    std::uint32_t d3dWarnings = 0;

    if (options.customCameraDistance)
    {
        state.camera.distance = static_cast<float>(options.cameraDistance);
    }
    play_detail::LoadMacroConfigOnBoot(state);
    play_detail::InitializeWave7Systems(state);
    play_detail::InitializeWave8Systems(state);
    play_detail::InitializeWave9Systems(state);
    play_detail::InitializeWave10Systems(state);
    play_detail::InitializeWave11Systems(state);
    play_detail::PresentBootLoadingStep(state, 1.00f, "");

    if (!fatal && !state.quitRequested && options.captureStatesDir.has_value())
    {
        return play_detail::RunCaptureAllStatesAudit(state, jobs);
    }

    (void)state.appState.Transition(AppState::Title);
    (void)state.appState.Transition(AppState::Login);
    (void)state.appState.Transition(AppState::Lobby);
    state.phase = play_detail::PlayPhase::LobbyMenu;
    state.ui.SetScreen(ui::UiScreen::LobbyMenu);
    state.ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);
    state.loginUi.host = options.probeHost;
    state.loginUi.port = (options.probePort != 27780u) ? options.probePort : 10001u;
    state.loginUi.username = options.probeUser;
    state.loginPassword = options.probePass;

    const auto startTime = std::chrono::steady_clock::now();
    const auto elapsedMs = [&]() -> std::uint64_t
    {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count());
    };

    if (options.autoPlay && options.probeDefaultSetPath.has_value())
    {
        if (const auto ds = net::LoadDefaultSetFile(*options.probeDefaultSetPath); ds)
        {
            state.phase = play_detail::PlayPhase::ZoneConnecting;
            state.zoneConnectStarted = true;
            state.zoneConnectStartMs = elapsedMs();
            (void)state.zoneSession.BeginConnect(ds.Value(), elapsedMs());
        }
    }
    else if (options.autoPlay && !state.loginUi.username.empty() && !state.loginPassword.empty())
    {
        state.phase = play_detail::PlayPhase::Login;
        state.ui.SetScreen(ui::UiScreen::Login);
        play_detail::BeginLogin(state);
    }
    else if (options.launcherMode && options.probeDefaultSetPath.has_value())
    {
        if (const auto ds = net::LoadDefaultSetFile(*options.probeDefaultSetPath); ds)
        {
            state.zoneConnectStarted = true;
            state.zoneConnectStartMs = elapsedMs();
            (void)state.zoneSession.BeginConnect(ds.Value(), elapsedMs());
        }
    }

    std::vector<InputEvent> winEvents;
    std::vector<net::ZoneEvent> zoneEvents;
    std::vector<std::uint32_t> visibleDense;
    std::vector<render::CharacterRenderInput> renderInputs;
    std::vector<render::VfxQuadInstance> vfxInstances;
    std::vector<render::UiQuadInstance> uiQuads;
    state.swordTrace.SetColor(0.28f, 0.62f, 0.96f, 0.9f);
    core::FrameTimer timer;
    std::uint32_t frame = 0;
    const std::uint32_t maxFrames = options.frames.value_or(0);
    double sumFps = 0.0;

    while (!fatal && !state.quitRequested && state.window->PumpMessages())
    {
        if (maxFrames > 0)
        {
            if (options.autoPlay)
            {
                if (state.worldFrames >= maxFrames || elapsedMs() >= options.probeTimeoutMs + 15000u)
                {
                    break;
                }
            }
            else if (frame >= maxFrames)
            {
                break;
            }
        }
        timer.Tick();
        const float dt = static_cast<float>(std::clamp(timer.DeltaSeconds(), 0.001, 0.05));
        const std::uint64_t nowMs = elapsedMs();

        if (state.window->IsMinimized())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            ++frame;
            continue;
        }
        if (!state.device->IsDeviceLost() &&
            (state.window->ClientWidth() != state.device->BackBufferWidth() ||
             state.window->ClientHeight() != state.device->BackBufferHeight()) &&
            state.window->ClientWidth() > 0 && state.window->ClientHeight() > 0)
        {
            (void)state.device->Resize(state.window->ClientWidth(), state.window->ClientHeight());
        }
        if (state.device->IsDeviceLost())
        {
            if (!state.device->Recreate().Ok())
            {
                fatal = true;
                break;
            }
        }

        winEvents.clear();
        state.window->DrainInputEvents(winEvents);
        play_detail::StepWave10Systems(state, winEvents, dt, nowMs);

        // 1. State Machine & Input Routing per Phase
        if (state.phase != play_detail::PlayPhase::InWorld)
        {
            play_detail::StepLobbyPhase(state, winEvents, nowMs);
        }
        else
        {
            if (state.activeCharName.empty())
            {
                const NativeGameProgress nativeProg = state.appState.CurrentNativeProgress(state.tutorialCompleted);
                log.Format(core::LogLevel::Info, "app", "entered world: native CGameProgress={} (skipTutorial={})",
                           static_cast<unsigned>(nativeProg), state.tutorialCompleted ? "true" : "false");
                for (const auto& ch : state.zoneSession.Characters())
                {
                    if (ch.slotIndex == options.probeSlot || state.activeCharName.empty())
                    {
                        state.activeCharName = ch.name;
                        state.rpg.SetBalances(ch.dalant, ch.gold);
                        if (ch.slotIndex == options.probeSlot)
                        {
                            break;
                        }
                    }
                }
                state.ui.PushChatMessage(1, "System", "Interactive Play Mode Ready (WASD/Click, RMB Orbit, Tab/F1..F10)");
            }

            if (!state.zoneSession.IsRejected())
            {
                (void)state.zoneSession.Tick(nowMs);
                zoneEvents.clear();
                state.zoneSession.DrainEvents(zoneEvents);
                if (!zoneEvents.empty())
                {
                    const float nowSec = static_cast<float>(nowMs) * 0.001f;
                    ReconcileWave1ZoneEvents(zoneEvents, state.sync, state.endgame, state.ui, state.audio.get(),
                                             nowSec);
                    play_detail::ReconcileWave3SfxAndUi(zoneEvents, state.ui, state.audio.get(), nowSec);
                    play_detail::ReconcileWave4SfxAndUi(zoneEvents, state, nowSec);
                    play_detail::ReconcileWave7ZoneEvents(zoneEvents, state, nowSec);
                    play_detail::ReconcileWave9ZoneEvents(zoneEvents, state, nowSec);
                    state.sync.ApplyEvents(zoneEvents);
                    state.sync.RebuildSpatialGrid();
                }
            }
            state.combat.SetLocalSerial(state.sync.LocalSerial());
            play_detail::EnsureMapLoaded(state, state.sync.MapIndex());

            const float aspect = static_cast<float>(state.device->BackBufferWidth()) /
                                 static_cast<float>(std::max<std::uint32_t>(1, state.device->BackBufferHeight()));
            const core::Vec3 focus = state.sync.LocalPosition();
            const PlayInputActions actions =
                state.inputCtrl.ProcessEvents(winEvents, state.ui.IsChatInputFocused(), state.camera,
                                              state.synMods.CameraMaxDistance());
            state.uiPointer = state.inputCtrl.PointerState();

            const bool uiConsumedMouse = play_detail::HandleInWorldUiActions(state, winEvents, focus, nowMs);
            play_detail::StepInWorldActionsAndMovement(state, actions, uiConsumedMouse, focus, aspect, dt, nowMs);

            state.sync.StepSimulation(dt);
            play_detail::StepWave6WorldAndNetwork(state, dt, nowMs);
            play_detail::StepWave8Systems(state, dt);
            play_detail::StepWave11Systems(state, dt, static_cast<float>(nowMs) * 0.001f);
            state.endgame.Step(dt);
            state.synMods.Step(dt, &state.rpg);
            state.combat.SetCameraPosition(state.camera.ComputeEye(state.sync.LocalPosition()));
            state.combat.Step(dt);
            if (state.audio != nullptr)
            {
                state.audio->Step(dt);
            }
            play_detail::RecordWave5FrameTelemetry(state, dt);
            ++state.worldFrames;
            if (dt > 0.0f)
            {
                sumFps += 1.0 / static_cast<double>(dt);
            }
        }

        state.ui.Step(dt, &state.combat);

        // 2. Render Frame (World + UI)
        const float aspect = static_cast<float>(state.device->BackBufferWidth()) /
                             static_cast<float>(std::max<std::uint32_t>(1, state.device->BackBufferHeight()));
        const core::Vec3 focus = play_detail::StepSmoothCameraFocus(state, dt);
        state.camera.StepScreenQuake(dt);
        core::Vec3 eye = state.camera.ComputeEye(focus);
        if (state.phase == play_detail::PlayPhase::InWorld && state.activeCollision.FaceCount() > 0u)
        {
            core::Vec3 wallPush{};
            if (!state.activeCollision.CanGoThere(core::Vec3{focus.x, focus.y + 16.0f, focus.z}, eye, wallPush))
            {
                eye = wallPush;
            }
            const float floorY = state.activeCollision.GetFirstYpos(eye);
            if (floorY < 60000.0f && eye.y < floorY + 12.0f)
            {
                eye.y = floorY + 12.0f;
            }
        }
        const render::PreviewSceneStats curMapStats =
            (state.mapScene != nullptr) ? state.mapScene->Stats() : render::PreviewSceneStats{};
        const float zFar = (std::max)(16000.0f, curMapStats.hasFog ? curMapStats.fogEnd * 1.4f : 16000.0f);
        core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, core::Vec3{focus.x, focus.y + 18.0f, focus.z}, core::Vec3{0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(play_detail::kFovYRadians, aspect, 1.0f, zFar));
        core::Vec3 lobbyForward{0.0f, 0.0f, 1.0f};
        if (state.phase != play_detail::PlayPhase::InWorld)
        {
            (void)play_detail::ComputeLobbyCamera(state, aspect, static_cast<float>(timer.TotalSeconds()), vp, eye,
                                                  lobbyForward);
        }

        if (state.phase == play_detail::PlayPhase::InWorld)
        {
            world::CullParams cullParams{};
            cullParams.frustum = core::FrustumFromViewProjection(vp);
            cullParams.cameraPosition = eye;
            cullParams.maxDistance = 1200.0f;
            state.culler.Cull(state.store, cullParams, jobs, visibleDense);

            renderInputs.clear();
            const world::ConstEntityColumns cols = state.store.ConstColumns();
            renderInputs.reserve(visibleDense.size());
            for (const std::uint32_t d : visibleDense)
            {
                render::CharacterRenderInput ci{};
                ci.x = cols.x[d];
                ci.y = cols.y[d];
                ci.z = cols.z[d];
                ci.yaw = cols.yaw[d];
                ci.scale = 1.0f;
                if (cols.kind[d] == world::EntityKind::Monster)
                {
                    ci.raceCode = 5u;
                }
                else if (cols.kind[d] == world::EntityKind::Npc)
                {
                    ci.raceCode = 6u;
                }
                else if (cols.kind[d] == world::EntityKind::ParkingUnit)
                {
                    ci.raceCode = 7u;
                }
                else if (cols.kind[d] == world::EntityKind::Animus)
                {
                    ci.raceCode = 8u;
                }
                else if (cols.kind[d] == world::EntityKind::GuardTower)
                {
                    ci.raceCode = 9u;
                }
                else
                {
                    ci.raceCode = cols.raceCode[d] % 5u;
                }
                ci.animState = cols.animState[d];
                ci.upgradeLevel = cols.upgradeLevel[d];
                ci.animTime = cols.animTime[d];
                const float dx = ci.x - eye.x;
                const float dy = ci.y - eye.y;
                const float dz = ci.z - eye.z;
                ci.distSq = dx * dx + dy * dy + dz * dz;
                ci.equipParts = cols.equipParts[d];
                ci.combatMode = (cols.combatMode[d] != 0u) || (cols.animState[d] == 2u) || (cols.animState[d] == 3u);
                ci.baseShape = cols.baseShape[d];
                play_detail::ApplyWave5RenderFlags(state, d, ci);
                renderInputs.push_back(ci);
            }
            state.charRenderer->PrepareFrame(jobs, renderInputs, static_cast<float>(timer.TotalSeconds()));

            vfxInstances.clear();
            const auto appendVfx = [&](const std::vector<world::ActiveVfxParticle>& src)
            {
                for (const auto& p : src)
                {
                    render::VfxQuadInstance inst{};
                    inst.x = p.position.x;
                    inst.y = p.position.y;
                    inst.z = p.position.z;
                    inst.size = p.size;
                    inst.r = p.color[0];
                    inst.g = p.color[1];
                    inst.b = p.color[2];
                    inst.a = p.color[3];
                    inst.kind = static_cast<std::uint32_t>(p.kind);
                    inst.progress = (p.lifeSec > 0.0f) ? std::clamp(p.ageSec / p.lifeSec, 0.0f, 1.0f) : 1.0f;
                    vfxInstances.push_back(inst);
                }
            };
            appendVfx(state.combat.ActiveGroundLights());
            appendVfx(state.combat.ActiveParticles());
            if (state.swordTraceTimerSec > 0.0f)
            {
                state.swordTraceTimerSec = std::max(0.0f, state.swordTraceTimerSec - dt);
                if (state.swordTraceTimerSec <= 0.0f)
                {
                    state.swordTrace.SetActive(false);
                }
                const float swingAngle = (0.35f - state.swordTraceTimerSec) * 10.0f + state.camera.yaw;
                const core::Vec3 handBase{focus.x + std::cos(swingAngle) * 4.0f, focus.y + 14.0f,
                                          focus.z + std::sin(swingAngle) * 4.0f};
                const core::Vec3 handTip{focus.x + std::cos(swingAngle) * 18.0f, focus.y + 16.0f,
                                         focus.z + std::sin(swingAngle) * 18.0f};
                state.swordTrace.PushSample(handBase, handTip, dt);
            }
            if (state.swordTrace.SegmentCount() > 0u)
            {
                state.swordTrace.EmitInstances(vfxInstances);
            }
            if (state.combat.SelectedTarget().IsValid())
            {
                const std::uint32_t td = state.store.DenseIndexOf(state.combat.SelectedTarget());
                if (td < state.store.Count())
                {
                    const auto tcols = state.store.ConstColumns();
                    render::AppendTargetSelectionRing(vfxInstances, {tcols.x[td], tcols.y[td], tcols.z[td]}, 14.0f,
                                                      0.95f, 0.28f, 0.18f,
                                                      static_cast<float>(timer.TotalSeconds()));
                }
            }
            if (state.endgame.ChipWar().nuclearDropArmed)
            {
                render::AppendNuclearBlastRings(vfxInstances, focus, 80.0f,
                                                static_cast<float>(timer.TotalSeconds()), 0.0f, false);
            }
            play_detail::AppendWave4Vfx(state, visibleDense, vfxInstances, static_cast<float>(timer.TotalSeconds()));
            play_detail::AppendWave6Vfx(state, vfxInstances, static_cast<float>(timer.TotalSeconds()));
            play_detail::AppendWave7VfxAndFade(state, visibleDense, vfxInstances,
                                                static_cast<float>(timer.TotalSeconds()));
            play_detail::StepWave9Systems(state, dt, static_cast<float>(nowMs) * 0.001f, vfxInstances);
        }

        state.loginUi.passwordMasked.assign(state.loginPassword.size(), '*');
        const ui::HudSnapshot hudSnap = play_detail::BuildRenderHudSnapshot(state, vp, eye, dt, visibleDense);
        (void)state.ui.BuildFrameQuads(hudSnap, uiQuads);

        const float clearColor[4] = {0.02f, 0.03f, 0.06f, 1.0f};
        state.device->BeginFrame(clearColor);
        if (state.scene->Begin(clearColor))
        {
            state.gpuTimer->Begin();
            if (state.phase == play_detail::PlayPhase::InWorld)
            {
                std::vector<render::DynamicPointLight> activeLights;
                render::ExtractDynamicLightsFromVfx(vfxInstances, {}, activeLights);
                state.mapScene->SetElapsedSeconds(static_cast<float>(nowMs) * 0.001f);
                state.mapScene->SetDynamicPointLights(activeLights);
                state.charRenderer->SetDynamicPointLights(activeLights);
                state.mapScene->DrawWithViewProjection(*state.scene, vp, eye);
                const render::PreviewSceneStats mStats = state.mapScene->Stats();
                state.charRenderer->SetFogParams(mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart,
                                                 mStats.fogEnd);
                state.charRenderer->Draw(vp, eye);
                const core::Vec3 fwd =
                    core::detail::Normalize(core::Vec3{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z});
                const core::Vec3 camRight =
                    core::detail::Normalize(core::detail::Cross(core::Vec3{0.0f, 1.0f, 0.0f}, fwd));
                const core::Vec3 camUp = core::detail::Cross(fwd, camRight);
                if (state.audio != nullptr)
                {
                    state.audio->SetListenerPose(eye, camRight);
                    state.audio->Step(dt);
                }
                (void)state.vfxRenderer->Draw(*state.device, vp, camRight, camUp, vfxInstances);
            }
            else
            {
                play_detail::RenderLobbyStage3D(state, jobs, vp, eye, lobbyForward, dt,
                                                static_cast<float>(timer.TotalSeconds()));
            }
            state.scene->ResolveToBackBuffer();
            (void)state.uiRenderer->Draw(*state.device, state.device->BackBufferWidth(),
                                         state.device->BackBufferHeight(), uiQuads);
            play_detail::DrawWave7ScreenFadeAndPreview(state, static_cast<float>(timer.TotalSeconds()));
            state.gpuTimer->End();
        }

        const std::uint32_t shotFrame = (maxFrames > 2u) ? (maxFrames * 3u / 4u) : 10u;
        const std::uint32_t shotProgress = options.autoPlay ? state.worldFrames : frame;
        if (options.screenshotPath.has_value() && !state.screenshotCaptured && shotProgress >= shotFrame)
        {
            std::uint32_t w = 0;
            std::uint32_t h = 0;
            if (auto px = state.device->CaptureBackBufferRgba(w, h))
            {
                if (render::WritePng(*options.screenshotPath, w, h, px.Value()).Ok())
                {
                    state.screenshotCaptured = true;
                }
            }
        }

        (void)state.device->Present(options.vsync);
        limiter.Wait();
        (void)state.gpuTimer->ConsumeMilliseconds();
        const auto dbg = state.device->DrainDebugMessages();
        d3dErrors += dbg.corruption + dbg.error;
        d3dWarnings += dbg.warning;
        ++frame;
    }

    state.gpuTimer.reset();
    state.uiRenderer.reset();
    state.vfxRenderer.reset();
    state.charRenderer.reset();
    state.mapScene.reset();
    state.scene.reset();
    state.device.reset();
    state.window.reset();
    const std::uint32_t liveObjects = render::ReportLiveGraphicsObjects(log);

    play_detail::SaveMacroConfigOnExit(state);
    play_detail::ShutdownWave7Systems(state);
    if (options.configPath.has_value())
    {
        core::EngineConfig outCfg{};
        if (auto ini = core::IniFile::Load(*options.configPath); ini)
        {
            outCfg = core::ReadEngineConfig(ini.Value());
        }
        outCfg.musicVolume = static_cast<double>(state.ui.Settings().musicVolume);
        outCfg.soundVolume = static_cast<double>(state.ui.Settings().sfxVolume);
        if (state.audio != nullptr)
        {
            state.audio->ExportAudioConfig(outCfg);
        }
        if (const core::Result<void> saved = core::WriteEngineConfig(*options.configPath, outCfg); !saved)
        {
            log.Write(core::LogLevel::Warn, "app", saved.GetError().message);
        }
    }

    const bool ok = !fatal && d3dErrors == 0 && d3dWarnings == 0 && liveObjects == 0 &&
                    (!options.autoPlay ||
                     (state.phase == play_detail::PlayPhase::InWorld && state.sync.MoveErrorCount() == 0));
    if (options.reportPath.has_value())
    {
        std::error_code ec;
        if (options.reportPath->has_parent_path())
        {
            std::filesystem::create_directories(options.reportPath->parent_path(), ec);
        }
        const double avgFps = state.worldFrames > 0 ? (sumFps / static_cast<double>(state.worldFrames)) : 0.0;
        const std::string json = std::format(
            "{{\n"
            "  \"playMode\": true,\n"
            "  \"autoPlay\": {},\n"
            "  \"finalScreen\": {},\n"
            "  \"characterName\": \"{}\",\n"
            "  \"mapIndex\": {},\n"
            "  \"framesRendered\": {},\n"
            "  \"worldFrames\": {},\n"
            "  \"avgFps\": {:.2f},\n"
            "  \"movePacketsSent\": {},\n"
            "  \"moveErrors\": {},\n"
            "  \"racesLoaded\": {},\n"
            "  \"modularPartsLoaded\": {},\n"
            "  \"screenshotCaptured\": {},\n"
            "  \"d3dDebugErrors\": {},\n"
            "  \"d3dDebugWarnings\": {},\n"
            "  \"liveObjectsAtExit\": {},\n"
            "  \"passed\": {}\n"
            "}}\n",
            options.autoPlay ? "true" : "false", static_cast<int>(state.ui.Screen()), state.activeCharName,
            state.sync.MapIndex(), frame, state.worldFrames, avgFps, state.movePacketsSent,
            state.sync.MoveErrorCount(), racesLoaded, partsLoaded, state.screenshotCaptured ? "true" : "false",
            d3dErrors, d3dWarnings, liveObjects, ok ? "true" : "false");
        std::ofstream out(*options.reportPath, std::ios::binary | std::ios::trunc);
        out.write(json.data(), static_cast<std::streamsize>(json.size()));
    }
    return ok ? 0 : 1;
}
} // namespace synaptix::app
