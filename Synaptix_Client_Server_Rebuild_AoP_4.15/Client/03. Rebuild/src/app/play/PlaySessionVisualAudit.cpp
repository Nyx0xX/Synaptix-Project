#include "app/play/PlaySessionInternal.h"

#include "assets/MapFiles.h"
#include "core/File.h"
#include "render/PngWriter.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace synaptix::app::play_detail
{
int RunCaptureAllStatesAudit(PlaySessionState& state, core::JobSystem& jobs)
{
    if (!state.options.captureStatesDir.has_value() || state.device == nullptr || state.scene == nullptr ||
        state.uiRenderer == nullptr || state.mapScene == nullptr || state.charRenderer == nullptr ||
        state.vfxRenderer == nullptr || state.gpuTimer == nullptr)
    {
        return 1;
    }

    const std::filesystem::path& outDir = *state.options.captureStatesDir;
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    if (ec)
    {
        state.log.Format(core::LogLevel::Error, "audit", "failed to create capture dir '{}': {}", outDir.string(),
                         ec.message());
        return 1;
    }

    if (state.loginUi.username.empty())
    {
        state.loginUi.username = "SynaptixAudit";
    }
    if (state.loginPassword.empty())
    {
        state.loginPassword = "********";
    }
    state.loginUi.passwordMasked.assign(state.loginPassword.size(), '*');

    if (state.worldsUi.empty())
    {
        ui::WorldChoiceUi w{};
        w.index = 0u;
        w.name = "Novus-01 (AoP 4.15)";
        w.open = true;
        state.worldsUi.push_back(std::move(w));
        ui::WorldChoiceUi w2{};
        w2.index = 1u;
        w2.name = "Solus-02";
        w2.open = true;
        state.worldsUi.push_back(std::move(w2));
    }
    if (state.charsUi.empty())
    {
        ui::CharSlotUi ch{};
        ch.slotIndex = 0u;
        ch.name = "SynaptixHero";
        ch.classCode = "BWB0";
        ch.raceSexCode = 0u;
        ch.level = 55u;
        ch.dalant = 1250000u;
        state.charsUi.push_back(std::move(ch));
    }
    if (state.activeCharName.empty())
    {
        state.activeCharName = state.charsUi[0].name;
    }

    std::vector<std::uint32_t> visibleDense;
    std::vector<render::CharacterRenderInput> renderInputs;
    std::vector<render::VfxQuadInstance> vfxInstances;
    std::vector<render::UiQuadInstance> uiQuads;
    std::uint32_t d3dErrors = 0u;
    std::uint32_t d3dWarnings = 0u;
    bool allCaptured = true;

    const auto captureState = [&](std::string_view fileName, bool inWorld)
    {
        constexpr float kDt = 0.016f;
        constexpr float kElapsed = 1.0f;
        state.ui.Step(kDt, &state.combat);

        const float aspect = static_cast<float>(state.device->BackBufferWidth()) /
                             static_cast<float>((std::max)(1u, state.device->BackBufferHeight()));
        const core::Vec3 focus = inWorld ? state.smoothedCameraFocus : StepSmoothCameraFocus(state, kDt);
        core::Vec3 eye = state.camera.ComputeEye(focus);
        if (inWorld)
        {
            eye.y = (std::max)(eye.y, focus.y + 28.0f);
            if (state.activeCollision.FaceCount() > 0u)
            {
                const float ey = state.activeCollision.GetFirstYpos(eye);
                if (ey < 50000.0f && eye.y < ey + 24.0f)
                {
                    eye.y = ey + 24.0f;
                }
            }
        }
        const render::PreviewSceneStats curMapStats =
            (state.mapScene != nullptr) ? state.mapScene->Stats() : render::PreviewSceneStats{};
        const float zFar = (std::max)(16000.0f, curMapStats.hasFog ? curMapStats.fogEnd * 1.4f : 16000.0f);
        core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, core::Vec3{focus.x, focus.y + 18.0f, focus.z}, core::Vec3{0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(kFovYRadians, aspect, 1.0f, zFar));
        core::Vec3 lobbyForward{0.0f, 0.0f, 1.0f};
        if (!inWorld)
        {
            (void)ComputeLobbyCamera(state, aspect, kElapsed, vp, eye, lobbyForward);
        }

        visibleDense.clear();
        renderInputs.clear();
        vfxInstances.clear();
        if (inWorld)
        {
            world::CullParams cullParams{};
            cullParams.frustum = core::FrustumFromViewProjection(vp);
            cullParams.cameraPosition = eye;
            cullParams.maxDistance = 1200.0f;
            state.culler.Cull(state.store, cullParams, jobs, visibleDense);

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
                ci.raceCode = cols.raceCode[d] % 5u;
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
                ApplyWave5RenderFlags(state, d, ci);
                renderInputs.push_back(ci);
            }
            state.charRenderer->PrepareFrame(jobs, renderInputs, kElapsed);
            AppendWave4Vfx(state, visibleDense, vfxInstances, kElapsed);
            AppendWave6Vfx(state, vfxInstances, kElapsed);
            AppendWave7VfxAndFade(state, visibleDense, vfxInstances, kElapsed);
        }

        ui::HudSnapshot hudSnap = BuildRenderHudSnapshot(state, vp, eye, kDt, visibleDense);
        if (state.wave7LoadingActive)
        {
            hudSnap.wave7.loading.active = true;
            hudSnap.wave7.loading.mapTitle = "BELLATO HQ - NEUTRAL B";
            hudSnap.wave7.loading.progress01 = 0.68f;
            hudSnap.wave7.loading.tipText = "TIP: USE [TAB] TO TARGET NEAREST ENEMY AND [F1-F10] FOR SKILLS.";
        }
        if (inWorld && hudSnap.hp == 0u)
        {
            hudSnap.hp = 4850u;
            hudSnap.maxHp = 5200u;
            hudSnap.fp = 1920u;
            hudSnap.maxFp = 2100u;
            hudSnap.sp = 840u;
            hudSnap.maxSp = 1000u;
            hudSnap.dp = 1200u;
            hudSnap.maxDp = 1200u;
        }
        (void)state.ui.BuildFrameQuads(hudSnap, uiQuads);

        const float clearColor[4] = {0.02f, 0.03f, 0.06f, 1.0f};
        state.device->BeginFrame(clearColor);
        if (state.scene->Begin(clearColor))
        {
            state.gpuTimer->Begin();
            if (inWorld)
            {
                std::vector<render::DynamicPointLight> activeLights;
                render::ExtractDynamicLightsFromVfx(vfxInstances, {}, activeLights);
                state.mapScene->SetElapsedSeconds(kElapsed);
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
                (void)state.vfxRenderer->Draw(*state.device, vp, camRight, camUp, vfxInstances);
            }
            else
            {
                RenderLobbyStage3D(state, jobs, vp, eye, lobbyForward, kDt, kElapsed);
            }
            state.scene->ResolveToBackBuffer();
            (void)state.uiRenderer->Draw(*state.device, state.device->BackBufferWidth(),
                                         state.device->BackBufferHeight(), uiQuads);
            DrawWave7ScreenFadeAndPreview(state, kElapsed);
            state.gpuTimer->End();
        }

        std::uint32_t w = 0u;
        std::uint32_t h = 0u;
        bool savedThis = false;
        if (auto px = state.device->CaptureBackBufferRgba(w, h))
        {
            if (render::WritePng(outDir / fileName, w, h, px.Value()).Ok())
            {
                savedThis = true;
            }
        }
        if (!savedThis)
        {
            allCaptured = false;
            state.log.Format(core::LogLevel::Error, "audit", "failed to capture '{}'", fileName);
        }

        (void)state.device->Present(false);
        (void)state.gpuTimer->ConsumeMilliseconds();
        const auto dbg = state.device->DrainDebugMessages();
        d3dErrors += dbg.corruption + dbg.error;
        d3dWarnings += dbg.warning;
    };

    state.phase = PlayPhase::Title;
    state.ui.SetScreen(ui::UiScreen::Splash);
    captureState("01_intro_ccrlogo.png", false);

    state.phase = PlayPhase::BootLoading;
    state.ui.SetScreen(ui::UiScreen::BootLoading);
    state.bootLoadingProgress = 0.65f;
    state.bootLoadingStage.clear();
    captureState("02_boot_loading_spr.png", false);

    state.loginUi.statusText.clear();
    state.phase = PlayPhase::LobbyMenu;
    state.ui.SetScreen(ui::UiScreen::LobbyMenu);
    captureState("03_lobby_menu_1to1.png", false);

    state.phase = PlayPhase::Login;
    state.ui.SetScreen(ui::UiScreen::Login);
    captureState("04_login_1to1.png", false);

    state.phase = PlayPhase::ServerSelect;
    state.ui.SetScreen(ui::UiScreen::ServerSelect);
    captureState("05_server_select.png", false);

    state.phase = PlayPhase::RaceSelect;
    state.ui.SetScreen(ui::UiScreen::RaceSelect);
    state.selectedRaceIndex = 0u;
    captureState("06_race_select.png", false);

    state.phase = PlayPhase::CharSelect;
    state.ui.SetScreen(ui::UiScreen::CharSelect);
    captureState("07_char_select.png", false);

    state.phase = PlayPhase::CharCreate;
    state.ui.SetScreen(ui::UiScreen::CharCreate);
    state.ui.CharCreate().name = "Valkyrie";
    captureState("08_char_create.png", false);

    state.phase = PlayPhase::ZoneConnecting;
    state.wave7LoadingActive = true;
    captureState("09_map_loading.png", false);
    state.wave7LoadingActive = false;

    EnsureMapLoaded(state, 0u);
    const core::Vec3 spawnPos = state.mapScene->MapGroundFocusPoint();
    state.smoothedCameraFocus = spawnPos;
    state.hasSmoothedFocus = true;
    state.camera.pitch = 0.35f;
    state.camera.distance = 95.0f;
    state.phase = PlayPhase::InWorld;
    state.ui.SetScreen(ui::UiScreen::InGameHud);
    if (state.store.Count() == 0u)
    {
        world::SpawnDesc spawn{};
        spawn.kind = world::EntityKind::Player;
        spawn.netSerial = 1u;
        spawn.position = spawnPos;
        spawn.yaw = 0.0f;
        spawn.flags = world::EntityFlag::Alive | world::EntityFlag::LocalAvatar;
        spawn.raceCode = 0u;
        (void)state.store.Spawn(spawn);
    }
    captureState("10_inworld_hud_clean.png", true);

    state.ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    state.ui.OnHotkey(ui::UiHotkey::ToggleCharSheet);
    state.ui.OnHotkey(ui::UiHotkey::ToggleQuestLog);
    captureState("11_inworld_rpg_windows.png", true);
    state.ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    state.ui.OnHotkey(ui::UiHotkey::ToggleCharSheet);
    state.ui.OnHotkey(ui::UiHotkey::ToggleQuestLog);

    state.ui.OnHotkey(ui::UiHotkey::ToggleUtilityHub);
    state.ui.OnHotkey(ui::UiHotkey::ToggleShop);
    state.ui.OnHotkey(ui::UiHotkey::ToggleUpgrade);
    state.ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);
    captureState("12_inworld_economy_endgame.png", true);
    state.ui.OnHotkey(ui::UiHotkey::ToggleUtilityHub);
    state.ui.OnHotkey(ui::UiHotkey::ToggleShop);
    state.ui.OnHotkey(ui::UiHotkey::ToggleUpgrade);
    state.ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);

    const auto captureScenicMap = [&](std::string_view fileName, std::string_view bspSpec)
    {
        if (!state.options.assetsPath.has_value())
        {
            return;
        }
        state.loadedMapIdx.reset();
        state.sync.SetCollision(nullptr);
        state.activeCollision = world::BspCollision{};
        if (!state.mapScene->LoadMap(*state.options.assetsPath, bspSpec).Ok() ||
            !state.mapScene->Initialize().Ok())
        {
            allCaptured = false;
            state.log.Format(core::LogLevel::Error, "audit", "failed to load scenic map '{}'", bspSpec);
            return;
        }
        if (state.mapTable)
        {
            const auto containsCaseInsensitive = [](std::string_view haystack, std::string_view needle)
            {
                if (needle.empty() || haystack.size() < needle.size())
                {
                    return false;
                }
                const auto it = std::search(
                    haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                    [](char a, char b)
                    {
                        return std::tolower(static_cast<unsigned char>(a)) ==
                               std::tolower(static_cast<unsigned char>(b));
                    });
                return it != haystack.end();
            };
            const std::string stem = std::filesystem::path(bspSpec).stem().string();
            for (std::size_t m = 0; m < state.mapTable->table.MapCount(); ++m)
            {
                const auto& entry = state.mapTable->table.Map(m);
                if (containsCaseInsensitive(entry.bspPath, stem) || containsCaseInsensitive(entry.code, stem))
                {
                    if (LoadMapBspCollision(*state.options.assetsPath, state.mapTable->table,
                                            static_cast<std::uint16_t>(m), state.activeCollision, state.log))
                    {
                        state.sync.SetCollision(&state.activeCollision);
                    }
                    break;
                }
            }
        }
        if (state.activeCollision.FaceCount() == 0u)
        {
            const std::filesystem::path bspPath = *state.options.assetsPath / bspSpec;
            if (auto bspFile = core::MappedFile::Open(bspPath))
            {
                if (auto bsp = assets::ParseBsp(bspFile.Value().Bytes()))
                {
                    std::optional<assets::EbpFile> ebp;
                    std::filesystem::path ebpPath = bspPath;
                    ebpPath.replace_extension(".ebp");
                    if (auto ef = core::MappedFile::Open(ebpPath))
                    {
                        if (auto parsed = assets::ParseEbp(ef.Value().Bytes()))
                        {
                            ebp = std::move(parsed).TakeValue();
                        }
                    }
                    std::optional<assets::R3mFile> r3m;
                    std::filesystem::path r3mPath = bspPath;
                    r3mPath.replace_extension(".r3m");
                    if (auto rf = core::MappedFile::Open(r3mPath))
                    {
                        if (auto parsed = assets::ParseR3m(rf.Value().Bytes()))
                        {
                            r3m = std::move(parsed).TakeValue();
                        }
                    }
                    if (state.activeCollision.Build(bsp.Value(), ebp ? &(*ebp) : nullptr, r3m ? &(*r3m) : nullptr))
                    {
                        state.sync.SetCollision(&state.activeCollision);
                    }
                }
            }
        }
        core::Vec3 mapFocus = state.mapScene->MapGroundFocusPoint();
        if (state.activeCollision.FaceCount() > 0u)
        {
            const float topY = state.activeCollision.GetFirstYpos({mapFocus.x, 5000.0f, mapFocus.z}, true);
            if (topY < 50000.0f)
            {
                mapFocus.y = topY;
            }
            else
            {
                constexpr float kOffsets[] = {0.0f, -200.0f, 200.0f, -400.0f, 400.0f, -800.0f, 800.0f};
                bool foundGround = false;
                for (const float dx : kOffsets)
                {
                    for (const float dz : kOffsets)
                    {
                        const float probeY =
                            state.activeCollision.GetFirstYpos({mapFocus.x + dx, 5000.0f, mapFocus.z + dz}, true);
                        if (probeY < 50000.0f)
                        {
                            mapFocus.x += dx;
                            mapFocus.z += dz;
                            mapFocus.y = probeY;
                            foundGround = true;
                            break;
                        }
                    }
                    if (foundGround)
                    {
                        break;
                    }
                }
            }
        }
        state.smoothedCameraFocus = mapFocus;
        state.hasSmoothedFocus = true;
        if (state.store.Count() > 0u)
        {
            const world::EntityColumns cols = state.store.Columns();
            cols.x[0] = mapFocus.x;
            cols.y[0] = mapFocus.y;
            cols.z[0] = mapFocus.z;
        }
        state.camera.yaw = 0.4f;
        state.camera.pitch = 0.12f;
        state.camera.distance = 110.0f;
        captureState(fileName, true);
    };

    captureScenicMap("13_world_neutralB_scenic.png", "Map/neutralB/neutralB.bsp");
    captureScenicMap("14_world_neutralA_scenic.png", "Map/neutralA/neutralA.bsp");
    captureScenicMap("15_world_neutralC_scenic.png", "Map/neutralC/neutralC.bsp");
    captureScenicMap("16_world_elan_scenic.png", "Map/Elan/Elan.bsp");

    EnsureMapLoaded(state, 0u);
    core::Vec3 closeupPos = state.mapScene->MapGroundFocusPoint();
    if (state.activeCollision.FaceCount() > 0u)
    {
        const float topY = state.activeCollision.GetFirstYpos({closeupPos.x, 5000.0f, closeupPos.z});
        if (topY < 50000.0f)
        {
            closeupPos.y = topY;
        }
    }
    state.smoothedCameraFocus = closeupPos;
    state.hasSmoothedFocus = true;
    if (state.store.Count() > 0u)
    {
        const world::EntityColumns cols = state.store.Columns();
        cols.x[0] = closeupPos.x;
        cols.y[0] = closeupPos.y;
        cols.z[0] = closeupPos.z;
        cols.yaw[0] = 0.0f;
        cols.animState[0] = 2u;
        cols.animTime[0] = 0.45f;
        cols.combatMode[0] = 1u;
        cols.equipParts[0][5] = 9000u;
    }
    state.camera.yaw = 2.6f;
    state.camera.pitch = 0.12f;
    state.camera.distance = 36.0f;
    captureState("17_char_closeup_combat.png", true);

    state.gpuTimer.reset();
    state.uiRenderer.reset();
    state.vfxRenderer.reset();
    state.charRenderer.reset();
    state.mapScene.reset();
    state.scene.reset();
    state.device.reset();
    state.window.reset();
    const std::uint32_t liveObjects = render::ReportLiveGraphicsObjects(state.log);
    return (allCaptured && d3dErrors == 0u && d3dWarnings == 0u && liveObjects == 0u) ? 0 : 1;
}
} // namespace synaptix::app::play_detail
