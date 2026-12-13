#include "app/play/PlaySessionInternal.h"

#include "assets/Wave11AssetLoaders.h"
#include "assets/MiscAssets.h"
#include "core/EngineConfig.h"
#include "core/File.h"
#include "data/tables/DataWave11Parity.h"
#include "net/DefaultSet.h"
#include "net/codecs/CodecsWave11.h"
#include "render/PngWriter.h"
#include "world/WorldWave11Actors.h"
#include "world/WorldWave11Avatar.h"
#include "world/WorldWave11Items.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <span>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace synaptix::app::play_detail
{
// Mirrors CActiveContentsList::Find (sub_51AEA0 .c:291052)
std::uint32_t LookupActiveContentFlag(const PlaySessionState& state, std::string_view key) noexcept
{
    for (const auto& kv : state.activeContentsFlags)
    {
        if (kv.first == key)
        {
            return kv.second;
        }
    }
    return 0u;
}

void SetActiveContentFlag(PlaySessionState& state, std::string_view key, std::uint32_t value)
{
    for (auto& kv : state.activeContentsFlags)
    {
        if (kv.first == key)
        {
            kv.second = value;
            return;
        }
    }
    state.activeContentsFlags.emplace_back(std::string(key), value);
}

void InitializeWave11Systems(PlaySessionState& state)
{
    SetActiveContentFlag(state, "SupplyBox", 1u);
    SetActiveContentFlag(state, "DailyReward", 1u);

    render::ApplyEquippedTalicSocketVisuals(state.talicSocketVisuals);

    if (state.options.assetsPath.has_value())
    {
        const std::filesystem::path ndDir = *state.options.assetsPath / "DataTable" / "en-ph";
        if (const auto qbiPath = data::ResolveTutorialScriptPath(ndDir, 0u, 0u); qbiPath.has_value())
        {
            (void)data::LoadQbiTutorialBundle(*qbiPath);
        }
        (void)assets::LoadPlanetLevelSky(*state.options.assetsPath, "Novus");
    }
}

void StepWave11Systems(PlaySessionState& state, float dtSeconds, float nowSec)
{
    (void)dtSeconds;
    const core::Vec3 focus = state.sync.LocalPosition();
    const bool hasTarget = state.combat.SelectedTargetSerial() != 0u;
    if (hasTarget)
    {
        const core::Vec3 bbMin{-5.0f, 0.0f, -5.0f};
        const core::Vec3 bbMax{5.0f, 20.0f, 5.0f};
        (void)render::AttachTargetOrAuraEffect(state.targetAuraAttachment, false, 1u, 301400449u, bbMin, bbMax);
        (void)render::UpdateTargetOrAuraTransform(state.targetAuraAttachment, false, focus, state.camera.yaw, 20.0f);
    }

    if (state.audio != nullptr && state.worldFrames == 1u)
    {
        (void)state.audio->PlayNpcActionSound(0u, 0x10000000u, false, focus, focus, nowSec);
    }
    (void)assets::ResolveTrapActionAnimSlot(0x10000000u);
}

void PopulateWave11HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s)
{
    if (state.endgame.ChipWar().nuclearDropArmed)
    {
        const core::Vec3 pos = state.sync.LocalPosition();
        s.wave11.nuclearMarker = ui::UiSystem::ProjectNuclearBombMarker(
            pos.x, pos.z, pos.x, pos.z, s.minimapWorldHalfExtent);
    }
}

void LoadLobbyStageOnBoot(PlaySessionState& state)
{
    if (!state.options.assetsPath.has_value() || state.mapScene == nullptr)
    {
        return;
    }
    const std::filesystem::path lobbyBsp = *state.options.assetsPath / "Map" / "lobby" / "lobby.bsp";
    std::error_code ec;
    if (std::filesystem::is_regular_file(lobbyBsp, ec))
    {
        if (state.mapScene->LoadMap(*state.options.assetsPath, "Map/lobby/lobby.bsp").Ok())
        {
            state.lobbyStageLoaded = true;
            const std::filesystem::path lobbyCam = *state.options.assetsPath / "Map" / "lobby" / "lobby.cam";
            if (std::filesystem::is_regular_file(lobbyCam, ec))
            {
                (void)state.mapScene->LoadCameraTrack(lobbyCam);
            }
        }
    }
}

core::Vec3 StepSmoothCameraFocus(PlaySessionState& state, float dtSeconds) noexcept
{
    const core::Vec3 target = state.sync.LocalPosition();
    if (!state.hasSmoothedFocus || state.phase != PlayPhase::InWorld)
    {
        state.smoothedCameraFocus = target;
        state.hasSmoothedFocus = true;
        return target;
    }
    const float alpha = 1.0f - std::exp(-12.0f * (std::max)(0.0f, dtSeconds));
    state.smoothedCameraFocus.x += (target.x - state.smoothedCameraFocus.x) * alpha;
    state.smoothedCameraFocus.y += (target.y - state.smoothedCameraFocus.y) * alpha;
    state.smoothedCameraFocus.z += (target.z - state.smoothedCameraFocus.z) * alpha;
    return state.smoothedCameraFocus;
}

void LoadBootUiTextures(PlaySessionState& state)
{
    if (!state.options.assetsPath.has_value() || state.uiRenderer == nullptr)
    {
        return;
    }
    const std::filesystem::path& root = *state.options.assetsPath;
    (void)state.uiRenderer->LoadIntroLogoFromDds(root / "System" / "ccrlogo.dds");
    const std::filesystem::path enLoading = root / "SpriteImage" / "en-ph" / "loading.spr";
    const std::filesystem::path ruLoading = root / "SpriteImage" / "ru-ru" / "loading.spr";
    std::error_code ec;
    const std::filesystem::path& loadingSpr =
        std::filesystem::is_regular_file(enLoading, ec) ? enLoading : ruLoading;
    (void)state.uiRenderer->LoadBootLoadingFromSpr(loadingSpr);
    (void)state.uiRenderer->LoadTitleLogoFromFile(root);
    (void)state.uiRenderer->LoadMapLoadingFrameFromSpr(root / "SpriteImage" / "common" / "maploading.spr");
    (void)state.uiRenderer->LoadLoadingBackdropFromDds(root / "SpriteImage" / "common" / "Loading" / "001.dds");
}

void PresentBootLoadingStep(PlaySessionState& state, float progress, std::string_view stage)
{
    state.phase = PlayPhase::BootLoading;
    state.ui.SetScreen(ui::UiScreen::BootLoading);
    state.bootLoadingProgress = std::clamp(progress, 0.0f, 1.0f);
    state.bootLoadingStage.assign(stage);
    if (state.device == nullptr || state.scene == nullptr || state.uiRenderer == nullptr)
    {
        return;
    }
    if (state.window != nullptr)
    {
        (void)state.window->PumpMessages();
    }
    state.ui.Step(0.016f, &state.combat);
    const core::Mat4 vp{};
    const core::Vec3 eye{0.0f, 0.0f, 0.0f};
    const std::array<std::uint32_t, 0> emptyDense{};
    const ui::HudSnapshot hudSnap = BuildRenderHudSnapshot(state, vp, eye, 0.016f, emptyDense);
    std::vector<render::UiQuadInstance> uiQuads;
    (void)state.ui.BuildFrameQuads(hudSnap, uiQuads);
    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    state.device->BeginFrame(clearColor);
    if (state.scene->Begin(clearColor))
    {
        state.scene->ResolveToBackBuffer();
        (void)state.uiRenderer->Draw(*state.device, state.device->BackBufferWidth(),
                                     state.device->BackBufferHeight(), uiQuads);
    }
    (void)state.device->Present(false);
    (void)state.device->DrainDebugMessages();
}

void PlayIntroTitleSplash(PlaySessionState& state)
{
    if (state.window == nullptr || state.device == nullptr || state.scene == nullptr || state.uiRenderer == nullptr)
    {
        return;
    }
    state.phase = PlayPhase::Title;
    state.ui.SetScreen(ui::UiScreen::Splash);
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<InputEvent> winEvents;
    std::vector<render::UiQuadInstance> uiQuads;
    const std::array<std::uint32_t, 0> emptyDense{};
    const core::Mat4 vp{};
    const core::Vec3 eye{0.0f, 0.0f, 0.0f};
    bool skipped = false;
    while (!skipped && !state.quitRequested)
    {
        if (!state.window->PumpMessages())
        {
            state.quitRequested = true;
            break;
        }
        const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (elapsedMs >= 1500)
        {
            break;
        }
        winEvents.clear();
        state.window->DrainInputEvents(winEvents);
        for (const InputEvent& ev : winEvents)
        {
            if ((ev.kind == InputEventKind::KeyDown &&
                 (ev.code == VK_ESCAPE || ev.code == VK_RETURN || ev.code == VK_SPACE)) ||
                ev.kind == InputEventKind::MouseButtonDown)
            {
                skipped = true;
                break;
            }
        }
        state.ui.Step(0.016f, &state.combat);
        const ui::HudSnapshot hudSnap = BuildRenderHudSnapshot(state, vp, eye, 0.016f, emptyDense);
        (void)state.ui.BuildFrameQuads(hudSnap, uiQuads);
        const float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        state.device->BeginFrame(clearColor);
        if (state.scene->Begin(clearColor))
        {
            state.scene->ResolveToBackBuffer();
            (void)state.uiRenderer->Draw(*state.device, state.device->BackBufferWidth(),
                                         state.device->BackBufferHeight(), uiQuads);
        }
        (void)state.device->Present(false);
        (void)state.device->DrainDebugMessages();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

void LoadBootDataTables(PlaySessionState& state, std::optional<core::EngineConfig>& outCfg)
{
    if (!state.options.assetsPath.has_value())
    {
        return;
    }
    const std::filesystem::path& root = *state.options.assetsPath;
    if (auto mt = data::LoadMapTable(root / "DataTable" / "Map.edf", root / "DataTable" / "en-ph" / "NDMap.edf"))
    {
        state.mapTable = std::move(mt).TakeValue();
    }
    const std::filesystem::path enItem = root / "DataTable" / "en-gb" / "NDItem.edf";
    const std::filesystem::path rootItem = root / "DataTable" / "NDItem.edf";
    const std::filesystem::path itemNamesPath = std::filesystem::exists(enItem) ? enItem : rootItem;
    if (auto loadedNames = data::LoadItemNames(itemNamesPath); loadedNames)
    {
        state.loadedItemNames = std::move(loadedNames).TakeValue();
    }
    if (auto loadedTables = data::LoadItemTables(root / "DataTable" / "Item.edf"); loadedTables)
    {
        state.loadedItemTables = std::move(loadedTables).TakeValue();
    }
    std::string langFolder = "en-ph";
    if (state.options.configPath.has_value())
    {
        if (auto ini = core::IniFile::Load(*state.options.configPath); ini)
        {
            outCfg = core::ReadEngineConfig(ini.Value());
            if (const auto pack = core::ResolveLanguagePack(outCfg->language); pack.has_value())
            {
                langFolder = std::string(pack->folderTag);
            }
        }
    }
    const std::filesystem::path langPath = root / "DataTable" / langFolder / "NDLanguage.edf";
    const std::filesystem::path fallbackLangPath = root / "DataTable" / "en-gb" / "NDLanguage.edf";
    const std::filesystem::path resolvedLang = std::filesystem::exists(langPath) ? langPath : fallbackLangPath;
    if (auto loadedLocale = data::LoadStringTable(resolvedLang); loadedLocale)
    {
        state.localeStrings = std::move(loadedLocale).TakeValue();
        state.log.Format(core::LogLevel::Info, "app", "loaded NDLanguage.edf ({} entries) from '{}'",
                         state.localeStrings->table.Count(), resolvedLang.string());
    }
}

void LoadBootAudioAndEffects(PlaySessionState& state, const std::optional<core::EngineConfig>& cfg)
{
    if (!state.options.assetsPath.has_value())
    {
        return;
    }
    const std::filesystem::path& root = *state.options.assetsPath;
    if (state.audio != nullptr)
    {
        state.audio->RegisterWave(260001u, "Snd/bullet/hit.wav", false);
        if (auto waveBytes = core::ReadFile(root / "Snd" / "WaveList.spt"); waveBytes)
        {
            if (auto waves = assets::ParseWaveListSpt(waveBytes.Value()); waves)
            {
                for (const assets::SoundListEntry& e : waves.Value().entries)
                {
                    state.audio->RegisterWave(e.id, e.path, e.loop);
                }
            }
        }
        if (auto bgmBytes = core::ReadFile(root / "Snd" / "BGMList.spt"); bgmBytes)
        {
            if (auto bgms = assets::ParseBgmListSpt(bgmBytes.Value()); bgms)
            {
                for (const assets::SoundListEntry& e : bgms.Value().entries)
                {
                    state.audio->RegisterBgm(e.id, e.path);
                }
            }
        }
        if (cfg.has_value())
        {
            state.audio->ApplyEngineConfig(*cfg);
        }
    }
    (void)state.combat.LoadNativeEffectsFromInstall(root);
}

void OnLobbyMenuStartRequested(PlaySessionState& state, std::uint64_t nowMs)
{
    if (state.zoneSession.State() == net::ZoneState::CharListReceived)
    {
        state.charsUi.clear();
        for (const auto& ch : state.zoneSession.Characters())
        {
            state.charsUi.push_back(
                ui::CharSlotUi{ch.slotIndex, ch.name, ch.classCode, ch.raceSexCode, ch.level, ch.dalant});
        }
        state.phase = PlayPhase::CharSelect;
        state.ui.SetScreen(ui::UiScreen::CharSelect);
        return;
    }
    if (state.zoneSession.IsFieldReady())
    {
        (void)state.appState.Transition(AppState::World);
        state.phase = PlayPhase::InWorld;
        state.ui.SetScreen(ui::UiScreen::InGameHud);
        return;
    }
    if (state.zoneConnectStarted && !state.zoneSession.IsRejected())
    {
        state.phase = PlayPhase::ZoneConnecting;
        state.zoneConnectStartMs = nowMs;
        state.loginUi.statusText = "CONNECTING TO ZONE...";
        return;
    }
    if (state.options.launcherMode && state.options.probeDefaultSetPath.has_value())
    {
        if (const auto ds = net::LoadDefaultSetFile(*state.options.probeDefaultSetPath); ds)
        {
            state.zoneConnectStarted = true;
            state.zoneConnectStartMs = nowMs;
            state.phase = PlayPhase::ZoneConnecting;
            state.loginUi.statusText = "CONNECTING TO ZONE...";
            (void)state.zoneSession.BeginConnect(ds.Value(), nowMs);
            return;
        }
    }
    state.phase = PlayPhase::Login;
    state.ui.SetScreen(ui::UiScreen::Login);
}

void StepLobbyMenuPhase(PlaySessionState& state, std::span<const InputEvent> winEvents, std::uint64_t nowMs)
{
    if (state.zoneConnectStarted)
    {
        (void)state.zoneSession.Tick(nowMs);
        if (state.zoneSession.State() == net::ZoneState::CharListReceived)
        {
            state.charsUi.clear();
            for (const auto& ch : state.zoneSession.Characters())
            {
                state.charsUi.push_back(
                    ui::CharSlotUi{ch.slotIndex, ch.name, ch.classCode, ch.raceSexCode, ch.level, ch.dalant});
            }
            state.loginUi.statusText.clear();
        }
        else if (state.zoneSession.IsRejected())
        {
            state.loginUi.statusText = state.zoneSession.ErrorMessage();
            state.zoneSession.ResetForReconnect();
            state.zoneConnectStarted = false;
        }
    }
    for (const InputEvent& ev : winEvents)
    {
        DispatchLobbyUiMouse(state, ev, nowMs);
        if (ev.kind == InputEventKind::KeyDown)
        {
            if (ev.code == VK_ESCAPE || ev.code == VK_SPACE)
            {
                if (state.ui.Settings().showCreditsOverlay)
                {
                    state.ui.Settings().showCreditsOverlay = false;
                }
            }
            else if (ev.code == VK_RETURN && !state.ui.Settings().showCreditsOverlay)
            {
                OnLobbyMenuStartRequested(state, nowMs);
            }
        }
    }
}

bool ComputeLobbyCamera(PlaySessionState& state, float aspect, float elapsedSec, core::Mat4& outVp,
                        core::Vec3& outEye, core::Vec3& outForward)
{
    outForward = core::Vec3{0.0f, 0.0f, 1.0f};
    if (state.mapScene == nullptr || !state.mapScene->HasCameraTrack())
    {
        return false;
    }

    static constexpr std::array<std::string_view, 3> kLoginTracks{"c_ex01", "c_ex02", "c_02_03_01"};
    static constexpr std::array<std::string_view, 3> kCharTracks{"c_04_01", "c_05_01", "c_02_03_01"};
    static constexpr std::array<std::string_view, 2> kRace0Tracks{"c_02_01", "c_ex01"};
    static constexpr std::array<std::string_view, 2> kRace1Tracks{"c_02_02", "c_ex01"};
    static constexpr std::array<std::string_view, 2> kRace2Tracks{"c_02_03", "c_ex01"};
    static constexpr std::array<std::string_view, 1> kDefaultTracks{"c_ex01"};

    std::span<const std::string_view> candidates = kDefaultTracks;
    bool freezeAtStart = true;
    switch (state.phase)
    {
    case PlayPhase::LobbyMenu:
    case PlayPhase::ZoneConnecting:
    case PlayPhase::Login:
    case PlayPhase::ServerSelect:
        candidates = kLoginTracks;
        freezeAtStart = false;
        break;
    case PlayPhase::RaceSelect:
        if (state.selectedRaceIndex == 0u)
        {
            candidates = kRace0Tracks;
        }
        else if (state.selectedRaceIndex == 1u)
        {
            candidates = kRace1Tracks;
        }
        else
        {
            candidates = kRace2Tracks;
        }
        freezeAtStart = true;
        break;
    case PlayPhase::CharSelect:
    case PlayPhase::CharCreate:
        candidates = kCharTracks;
        freezeAtStart = true;
        break;
    default:
        candidates = kDefaultTracks;
        freezeAtStart = true;
        break;
    }

    std::size_t trackIdx = 0u;
    for (const std::string_view name : candidates)
    {
        if (const auto found = state.mapScene->FindCameraTrackIndex(name); found.has_value())
        {
            trackIdx = *found;
            break;
        }
    }
    return state.mapScene->EvaluateCameraTrackWithForward(elapsedSec, aspect, outVp, outEye, outForward, trackIdx,
                                                          freezeAtStart);
}

void RenderLobbyStage3D(PlaySessionState& state, core::JobSystem& jobs, const core::Mat4& vp,
                        const core::Vec3& eye, const core::Vec3& forward, float dtSeconds, float elapsedSec)
{
    (void)dtSeconds;
    if (state.mapScene != nullptr)
    {
        state.mapScene->SetElapsedSeconds(elapsedSec);
        state.mapScene->DrawWithViewProjection(*state.scene, vp, eye);
    }
    if ((state.phase == PlayPhase::CharSelect || state.phase == PlayPhase::CharCreate) &&
        state.charRenderer != nullptr)
    {
        const float fwdLenSq = forward.x * forward.x + forward.y * forward.y + forward.z * forward.z;
        const core::Vec3 fwd =
            (fwdLenSq > 1e-6f) ? core::detail::Normalize(forward) : core::Vec3{0.0f, 0.0f, 1.0f};
        const core::Vec3 up{0.0f, 1.0f, 0.0f};
        const core::Vec3 rightRaw = core::detail::Cross(up, fwd);
        const float rightLenSq = rightRaw.x * rightRaw.x + rightRaw.y * rightRaw.y + rightRaw.z * rightRaw.z;
        const core::Vec3 right =
            (rightLenSq > 1e-6f) ? core::detail::Normalize(rightRaw) : core::Vec3{1.0f, 0.0f, 0.0f};

        std::array<render::CharacterRenderInput, 1> podium{};
        render::CharacterRenderInput& ci = podium[0];
        ci.x = eye.x + fwd.x * 54.0f - right.x * 4.0f - up.x * 16.0f;
        ci.y = eye.y + fwd.y * 54.0f - right.y * 4.0f - up.y * 16.0f;
        ci.z = eye.z + fwd.z * 54.0f - right.z * 4.0f - up.z * 16.0f;
        ci.yaw = std::atan2(fwd.x, fwd.z) + state.camera.yaw;
        ci.scale = 1.0f;
        if (state.phase == PlayPhase::CharCreate)
        {
            ci.raceCode = state.ui.CharCreate().raceSexCode % 5u;
        }
        else if (!state.charsUi.empty())
        {
            const std::size_t idx = (std::min)(state.selectedCharIdx, state.charsUi.size() - 1u);
            ci.raceCode = state.charsUi[idx].raceSexCode % 5u;
        }
        ci.animState = 8u;
        ci.combatMode = false;
        ci.showHelmet = false;
        ci.baseShape = (state.phase == PlayPhase::CharCreate) ? state.ui.CharCreate().PackBaseShape() : 0u;
        ci.animTime = elapsedSec;
        const float dx = ci.x - eye.x;
        const float dy = ci.y - eye.y;
        const float dz = ci.z - eye.z;
        ci.distSq = dx * dx + dy * dy + dz * dz;
        state.charRenderer->PrepareFrame(jobs, podium, elapsedSec);
        state.charRenderer->Draw(vp, eye);
    }
}
} // namespace synaptix::app::play_detail
