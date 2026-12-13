#include "app/ClientApp.h"

#include "app/AppStateMachine.h"
#include "app/CrowdSim.h"
#include "app/InteractivePlaySession.h"
#include "app/RuntimeHardening.h"
#include "app/Window.h"
#include "audio/AudioEngine.h"
#include "assets/DdsFile.h"
#include "assets/MapFiles.h"
#include "assets/ModelFiles.h"
#include "assets/RfsArchive.h"
#include "core/BuildInfo.h"
#include "core/Clock.h"
#include "core/EngineConfig.h"
#include "core/FrameArena.h"
#include "core/FrameLimiter.h"
#include "core/JobSystem.h"
#include "core/Log.h"
#include "core/File.h"
#include "core/MathTypes.h"
#include "core/Profiler.h"
#include "core/Text.h"
#include "data/MapTable.h"
#include "data/ResourceTable.h"
#include "net/DefaultSet.h"
#include "net/LoginClient.h"
#include "net/TcpTransport.h"
#include "net/ZoneSession.h"
#include "render/AssetPreviewScene.h"
#include "render/BatchedVfxRenderer.h"
#include "render/ModularCharacterRenderer.h"
#include "render/UiQuadRenderer.h"
#include "ui/UiSystem.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"
#include "world/SynaptixMods.h"
#include "world/SpatialGrid.h"
#include "world/Visibility.h"
#include "render/GpuTimer.h"
#include "render/InstancedProxyRenderer.h"
#include "render/PngWriter.h"
#include "render/PresentDiagnostics.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"
#include "render/TestScene.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>


#include "app/modes/ClientAppInternal.h"

namespace synaptix::app::detail
{
namespace
{
constexpr std::chrono::milliseconds kIdleSleep{50};
}

std::vector<ScriptStep> BuildSelfTestScript(std::uint32_t total, bool withScreenshot)
{
    const auto at = [total](std::uint32_t percent) { return static_cast<std::uint32_t>(std::uint64_t(total) * percent / 100); };
    std::vector<ScriptStep> steps;
    steps.push_back({at(10), StepKind::ClientSize, 800, 600, 0.0});
    steps.push_back({at(20), StepKind::ClientSize, 1600, 900, 0.0});
    steps.push_back({at(30), StepKind::Borderless, 0, 0, 1.0});
    steps.push_back({at(40), StepKind::Borderless, 0, 0, 0.0});
    steps.push_back({at(50), StepKind::Scale, 0, 0, 0.5});
    steps.push_back({at(55), StepKind::Scale, 0, 0, 0.75});
    steps.push_back({at(60), StepKind::DeviceLost, 0, 0, 0.0});
    steps.push_back({at(70), StepKind::Minimize, 0, 0, 0.0});
    steps.push_back({at(70) + kMinimizedLoops, StepKind::Restore, 0, 0, 0.0});
    steps.push_back({at(80), StepKind::ClientSize, 1024, 768, 0.0});
    steps.push_back({at(80), StepKind::Scale, 0, 0, 1.0});
    if (withScreenshot)
    {
        steps.push_back({at(90), StepKind::Screenshot, 0, 0, 0.0});
    }
    std::stable_sort(steps.begin(), steps.end(),
                     [](const ScriptStep& a, const ScriptStep& b) { return a.frame < b.frame; });
    return steps;
}

void Accumulate(render::DebugMessageCounts& total, const render::DebugMessageCounts& add)
{
    total.corruption += add.corruption;
    total.error += add.error;
    total.warning += add.warning;
    total.info += add.info;
    total.message += add.message;
}

int RunSelfTestAndPreviewLoop(const AppOptions& options, const AppOptions& effective, core::Log& log)
{
    core::JobSystem jobs;
    log.Format(core::LogLevel::Info, "app", "job system: {} worker threads", jobs.WorkerCount());
    core::Profiler profiler(4096);
    AppStateMachine state;
    RunStats stats;
    std::string adapterDescription;
    unsigned featureLevel = 0;
    bool softwareAdapter = false;
    std::uint32_t finalWidth = 0;
    std::uint32_t finalHeight = 0;
    std::vector<std::string> debugTexts;
    std::string presentSyncJson = "null";
    std::string limiterDecision;
    double appliedFpsLimit = 0.0;

    const bool frameLimited = options.frames.has_value() || options.selfTest;
    const std::uint32_t totalLoops = options.frames.value_or(options.selfTest ? kDefaultSelfTestFrames : 0);
    std::vector<ScriptStep> script;
    if (options.selfTest)
    {
        script = BuildSelfTestScript(totalLoops, options.screenshotPath.has_value());
    }
    else if (options.screenshotPath.has_value() && frameLimited)
    {
        script.push_back({static_cast<std::uint32_t>(std::uint64_t(totalLoops) * 90 / 100), StepKind::Screenshot, 0, 0, 0.0});
    }
    stats.stepsPlanned = static_cast<std::uint32_t>(script.size());

    {
        WindowDesc windowDesc;
        windowDesc.clientWidth = effective.width;
        windowDesc.clientHeight = effective.height;
        windowDesc.hidden = effective.hidden;
        windowDesc.borderless = effective.borderless;
        core::Result<std::unique_ptr<Window>> windowResult = Window::Create(windowDesc);
        if (!windowResult)
        {
            log.Write(core::LogLevel::Error, "app", windowResult.GetError().message);
            return 1;
        }
        std::unique_ptr<Window> window = std::move(windowResult).TakeValue();

        render::RenderDeviceDesc deviceDesc;
        deviceDesc.nativeWindow = window->NativeHandle();
        deviceDesc.width = std::max<std::uint32_t>(1, window->ClientWidth());
        deviceDesc.height = std::max<std::uint32_t>(1, window->ClientHeight());
        deviceDesc.enableDebugLayer = effective.d3dDebug;
        deviceDesc.useWarp = effective.warp;
        deviceDesc.allowTearing = true;
        deviceDesc.preferredAdapter = effective.preferredAdapter;
        core::Result<std::unique_ptr<render::RenderDevice>> deviceResult = render::RenderDevice::Create(deviceDesc, log);
        if (!deviceResult)
        {
            log.Write(core::LogLevel::Error, "app", deviceResult.GetError().message);
            return 1;
        }
        std::unique_ptr<render::RenderDevice> device = std::move(deviceResult).TakeValue();
        adapterDescription = device->Adapter().description;
        featureLevel = device->Adapter().featureLevel;
        softwareAdapter = device->Adapter().software;
        log.Format(core::LogLevel::Info, "render", "adapter '{}' feature level 0x{:X} software={} vram={} MB",
                   adapterDescription, featureLevel, softwareAdapter, device->Adapter().dedicatedVideoMemory >> 20);
        log.Format(core::LogLevel::Info, "render", "back buffer {}x{} tearing={} render scale={} vsync={}",
                   device->BackBufferWidth(), device->BackBufferHeight(), device->TearingSupported(),
                   render::SceneTarget::ClampScale(options.renderScale), options.vsync);

        const bool autoPacing = options.vsync && !options.fpsLimit.has_value();
        render::PresentSyncDiagnostics presentDiagnostics;
        bool diagnosticsMeasured = false;
        if (options.d3dDebug || options.reportPath.has_value() || autoPacing)
        {
            presentDiagnostics =
                render::MeasurePresentSync(*device, options.d3dDebug || options.reportPath.has_value());
            diagnosticsMeasured = true;
            presentSyncJson = render::PresentSyncToJson(presentDiagnostics, 2);
            log.Format(core::LogLevel::Info, "render",
                       "present sync: output='{}' refresh={} Hz present(1) average={:.3f} ms over {} samples",
                       presentDiagnostics.outputDeviceName, presentDiagnostics.refreshHz,
                       presentDiagnostics.presentAverageMs, presentDiagnostics.presentSamples);
        }
        double limiterFps = 0.0;
        if (options.fpsLimit.has_value())
        {
            limiterFps = *options.fpsLimit;
            limiterDecision = std::format("explicit --fps-limit {}", limiterFps);
        }
        else if (options.vsync)
        {
            const double refresh = presentDiagnostics.refreshHz > 0.0 ? presentDiagnostics.refreshHz : 60.0;
            const double periodMs = 1000.0 / refresh;
            if (diagnosticsMeasured && presentDiagnostics.presentAverageMs >= 0.0 &&
                presentDiagnostics.presentAverageMs < 0.7 * periodMs)
            {
                limiterFps = refresh;
                limiterDecision = std::format(
                    "limiter at monitor refresh {:.0f} Hz: measured Present(1) interval {:.3f} ms is below 70% of {:.3f} ms",
                    refresh, presentDiagnostics.presentAverageMs, periodMs);
            }
            else
            {
                limiterDecision = std::format("no limiter: Present(1) interval {:.3f} ms is paced by vsync ({:.3f} ms period)",
                                              presentDiagnostics.presentAverageMs, periodMs);
            }
        }
        else
        {
            limiterDecision = "vsync off, no limiter";
        }
        log.Write(core::LogLevel::Info, "app", "frame pacing: " + limiterDecision);
        core::FrameLimiter limiter(limiterFps);
        appliedFpsLimit = limiterFps;

        auto scene = std::make_unique<render::SceneTarget>(*device, options.renderScale);
        auto testScene = std::make_unique<render::TestScene>(*device);
        auto gpuTimer = std::make_unique<render::GpuTimer>(*device);
        std::unique_ptr<render::AssetPreviewScene> previewScene;
        std::unique_ptr<render::InstancedProxyRenderer> proxies;
        std::unique_ptr<CrowdSimulation> crowd;
        std::unique_ptr<core::FrameArena> frameArena;
        if (options.proxyEntities > 0)
        {
            crowd = std::make_unique<CrowdSimulation>(options.proxyEntities);
            frameArena = std::make_unique<core::FrameArena>(CrowdSimulation::ArenaBytesFor(options.proxyEntities));
            proxies = std::make_unique<render::InstancedProxyRenderer>();
            log.Format(core::LogLevel::Info, "app", "crowd: {} entities, camera distance {}", crowd->Count(),
                       options.cameraDistance);
            if (core::Result<void> proxyInit = proxies->Initialize(*device); !proxyInit)
            {
                log.Write(core::LogLevel::Error, "render", proxyInit.GetError().message);
                stats.fatal = true;
            }
        }
        if (core::Result<void> timerInit = gpuTimer->Initialize(); !timerInit)
        {
            log.Write(core::LogLevel::Warn, "render", timerInit.GetError().message);
        }
        if (core::Result<void> init = scene->Initialize(); !init)
        {
            log.Write(core::LogLevel::Error, "render", init.GetError().message);
            stats.fatal = true;
        }
        else if (core::Result<void> sceneInit = testScene->Initialize(); !sceneInit)
        {
            log.Write(core::LogLevel::Error, "render", sceneInit.GetError().message);
            stats.fatal = true;
        }
        if (!stats.fatal && (options.previewMap.has_value() || options.previewChar.has_value()))
        {
            previewScene = std::make_unique<render::AssetPreviewScene>(*device);
            const std::filesystem::path assetRoot = options.assetsPath.value_or(std::filesystem::current_path());
            if (options.previewMap.has_value())
            {
                if (core::Result<void> r = previewScene->LoadMap(assetRoot, *options.previewMap); !r)
                {
                    log.Write(core::LogLevel::Error, "render", r.GetError().message);
                    stats.fatal = true;
                }
            }
            if (!stats.fatal && options.previewChar.has_value())
            {
                if (core::Result<void> r = previewScene->LoadCharacter(assetRoot, *options.previewChar); !r)
                {
                    log.Write(core::LogLevel::Error, "render", r.GetError().message);
                    stats.fatal = true;
                }
            }
            if (!stats.fatal)
            {
                if (core::Result<void> r = previewScene->Initialize(); !r)
                {
                    log.Write(core::LogLevel::Error, "render", r.GetError().message);
                    stats.fatal = true;
                }
                else
                {
                    const auto ps = previewScene->Stats();
                    log.Format(core::LogLevel::Info, "render",
                               "preview ready: mapVerts={} mapDiff={} mapLgt={} charMeshes={} charVerts={} charTex={}",
                               ps.mapVertices, ps.mapDiffuseTextures, ps.mapLightmapTextures, ps.characterMeshes,
                               ps.characterVertices, ps.characterTextures);
                }
            }
        }

        for (const AppState next : {AppState::Title, AppState::Login, AppState::Lobby, AppState::World})
        {
            if (core::Result<void> moved = state.Transition(next); !moved)
            {
                log.Write(core::LogLevel::Error, "app", moved.GetError().message);
            }
        }

        core::FrameTimer timer;
        std::size_t nextStep = 0;
        bool screenshotPending = false;
        const auto fail = [&](const std::string& reason)
        {
            stats.failures.push_back(reason);
            log.Write(core::LogLevel::Error, "selftest", reason);
        };

        const std::uint64_t loopStartNanoseconds = core::Clock::NowNanoseconds();
        while (!stats.fatal && window->PumpMessages())
        {
            if (frameLimited && stats.loops >= totalLoops)
            {
                break;
            }

            while (nextStep < script.size() && stats.loops >= script[nextStep].frame)
            {
                const ScriptStep& step = script[nextStep++];
                ++stats.stepsExecuted;
                switch (step.kind)
                {
                case StepKind::ClientSize:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: client size {}x{}", stats.loops, step.width,
                               step.height);
                    window->SetClientSize(step.width, step.height);
                    break;
                case StepKind::Borderless:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: borderless {}", stats.loops,
                               step.value != 0.0);
                    window->SetBorderless(step.value != 0.0);
                    break;
                case StepKind::Scale:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: render scale {}", stats.loops, step.value);
                    scene->SetScale(step.value);
                    break;
                case StepKind::DeviceLost:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: simulated device loss", stats.loops);
                    device->SimulateDeviceLost();
                    ++stats.expectedRecreations;
                    break;
                case StepKind::Minimize:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: minimize", stats.loops);
                    window->Minimize();
                    break;
                case StepKind::Restore:
                    log.Format(core::LogLevel::Info, "selftest", "loop {}: restore", stats.loops);
                    window->Restore();
                    break;
                case StepKind::Screenshot:
                    screenshotPending = true;
                    break;
                }
            }

            if (window->IsMinimized())
            {
                ++stats.loops;
                std::this_thread::sleep_for(kIdleSleep);
                continue;
            }

            if (!device->IsDeviceLost() &&
                (window->ClientWidth() != device->BackBufferWidth() || window->ClientHeight() != device->BackBufferHeight()) &&
                window->ClientWidth() > 0 && window->ClientHeight() > 0)
            {
                if (core::Result<void> resized = device->Resize(window->ClientWidth(), window->ClientHeight()); resized)
                {
                    ++stats.resizes;
                    log.Format(core::LogLevel::Info, "render", "resized back buffer to {}x{}", device->BackBufferWidth(),
                               device->BackBufferHeight());
                    if (device->BackBufferWidth() != window->ClientWidth() ||
                        device->BackBufferHeight() != window->ClientHeight())
                    {
                        fail(std::format("back buffer {}x{} does not match client {}x{}", device->BackBufferWidth(),
                                         device->BackBufferHeight(), window->ClientWidth(), window->ClientHeight()));
                    }
                }
                else if (!device->IsDeviceLost())
                {
                    fail("resize failed: " + resized.GetError().message);
                }
            }

            if (device->IsDeviceLost())
            {
                if (core::Result<void> recreated = device->Recreate(); recreated)
                {
                    ++stats.recreations;
                    if (device->BackBufferWidth() != window->ClientWidth() ||
                        device->BackBufferHeight() != window->ClientHeight())
                    {
                        if (core::Result<void> fit = device->Resize(window->ClientWidth(), window->ClientHeight()); !fit)
                        {
                            fail("resize after recreation failed: " + fit.GetError().message);
                        }
                    }
                }
                else
                {
                    log.Write(core::LogLevel::Error, "render", recreated.GetError().message);
                    fail("device recreation failed: " + recreated.GetError().message);
                    stats.fatal = true;
                    break;
                }
            }

            timer.Tick();
            {
                const core::ScopedPhase frameScope(profiler, core::ProfilePhase::Frame);
                const float clearColor[4] = {0.02f, 0.03f, 0.06f, 1.0f};
                core::Mat4 viewProjection{};
                if (crowd != nullptr)
                {
                    {
                        const core::ScopedPhase worldScope(profiler, core::ProfilePhase::World);
                        crowd->Update(jobs, static_cast<std::uint32_t>(timer.FrameIndex()));
                    }
                    const core::ScopedPhase visibilityScope(profiler, core::ProfilePhase::Visibility);
                    const auto distance = static_cast<float>(options.cameraDistance);
                    const float orbit = static_cast<float>(static_cast<double>(timer.FrameIndex()) * (0.1 / 60.0));
                    const core::Vec3 eye{distance * std::cos(orbit), 0.45f * distance, distance * std::sin(orbit)};
                    const float aspect = static_cast<float>(device->BackBufferWidth()) /
                                         static_cast<float>(std::max<std::uint32_t>(1, device->BackBufferHeight()));
                    viewProjection = core::Multiply(core::LookAtLH(eye, core::Vec3{}, core::Vec3{0.0f, 1.0f, 0.0f}),
                                                    core::PerspectiveFovLH(1.0471976f, aspect, 1.0f, 5000.0f));
                    crowd->BuildVisibility(jobs, viewProjection, eye);
                    stats.visibleSum += crowd->VisibleCount();
                    ++stats.visibleFrames;
                }
                device->BeginFrame(clearColor);
                bool drawn = false;
                {
                    const core::ScopedPhase submit(profiler, core::ProfilePhase::RenderSubmit);
                    if (scene->Begin(clearColor))
                    {
                        gpuTimer->Begin();
                        const std::uint32_t expectedWidth =
                            render::SceneTarget::ScaledSize(device->BackBufferWidth(), scene->Scale());
                        const std::uint32_t expectedHeight =
                            render::SceneTarget::ScaledSize(device->BackBufferHeight(), scene->Scale());
                        if (scene->Width() != expectedWidth || scene->Height() != expectedHeight)
                        {
                            fail(std::format("scene target {}x{} does not match expected {}x{}", scene->Width(),
                                             scene->Height(), expectedWidth, expectedHeight));
                        }
                        if (previewScene != nullptr)
                        {
                            const float camOverride =
                                options.customCameraDistance ? static_cast<float>(options.cameraDistance) : 0.0f;
                            previewScene->Draw(*scene, timer.TotalSeconds(), camOverride);
                        }
                        else
                        {
                            testScene->Draw(*scene, timer.TotalSeconds());
                        }
                        if (crowd != nullptr)
                        {
                            frameArena->Reset();
                            proxies->Draw(crowd->ExtractInstances(*frameArena), viewProjection);
                        }
                        scene->ResolveToBackBuffer();
                        gpuTimer->End();
                        drawn = true;
                    }
                    else if (!device->IsDeviceLost())
                    {
                        fail("scene target Begin failed");
                    }
                }

                if (drawn && options.screenshotPath.has_value() && screenshotPending)
                {
                    std::uint32_t captureWidth = 0;
                    std::uint32_t captureHeight = 0;
                    core::Result<std::vector<std::uint8_t>> pixels =
                        device->CaptureBackBufferRgba(captureWidth, captureHeight);
                    if (!pixels)
                    {
                        fail("screenshot capture failed: " + pixels.GetError().message);
                    }
                    else if (core::Result<void> written =
                                 render::WritePng(*options.screenshotPath, captureWidth, captureHeight, pixels.Value());
                             !written)
                    {
                        fail("screenshot write failed: " + written.GetError().message);
                    }
                    else
                    {
                        log.Format(core::LogLevel::Info, "app", "screenshot {}x{} written", captureWidth, captureHeight);
                    }
                    screenshotPending = false;
                }

                render::RenderDevice::PresentResult presented = render::RenderDevice::PresentResult::Ok;
                if (drawn)
                {
                    const core::ScopedPhase presentScope(profiler, core::ProfilePhase::Present);
                    presented = device->Present(options.vsync);
                    limiter.Wait();
                }
                if (const std::optional<double> gpuMs = gpuTimer->ConsumeMilliseconds(); gpuMs.has_value())
                {
                    stats.gpuSum += *gpuMs;
                    stats.gpuMax = std::max(stats.gpuMax, *gpuMs);
                    ++stats.gpuSamples;
                }
                if (presented == render::RenderDevice::PresentResult::Ok && drawn)
                {
                    ++stats.framesPresented;
                }
                else if (presented == render::RenderDevice::PresentResult::Occluded)
                {
                    std::this_thread::sleep_for(kIdleSleep);
                }
            }
            profiler.EndFrame();
            Accumulate(stats.debug, device->DrainDebugMessages());
            ++stats.loops;
        }

        stats.loopSeconds = static_cast<double>(core::Clock::NowNanoseconds() - loopStartNanoseconds) * 1e-9;
        if (options.screenshotPath.has_value() && screenshotPending && !script.empty())
        {
            fail("screenshot was requested but never captured");
        }
        if (nextStep < script.size())
        {
            fail(std::format("self-test script incomplete: {} of {} steps executed", nextStep, script.size()));
        }

        finalWidth = device->BackBufferWidth();
        finalHeight = device->BackBufferHeight();
        Accumulate(stats.debug, device->DrainDebugMessages());
        debugTexts = device->DebugMessageTexts();

        if (core::Result<void> shutdown = state.Transition(AppState::Shutdown); !shutdown)
        {
            log.Write(core::LogLevel::Error, "app", shutdown.GetError().message);
        }
        proxies.reset();
        previewScene.reset();
        gpuTimer.reset();
        testScene.reset();
        scene.reset();
        crowd.reset();
        device.reset();
        window.reset();
    }
    stats.liveObjectsAtExit = render::ReportLiveGraphicsObjects(log);

    bool selfTestPassed = options.selfTest;
    if (options.selfTest)
    {
        const auto require = [&](bool condition, const std::string& reason)
        {
            if (!condition)
            {
                selfTestPassed = false;
                log.Write(core::LogLevel::Error, "selftest", reason);
            }
        };
        require(!stats.fatal, "a fatal error stopped the run");
        require(stats.failures.empty(), std::format("{} scripted step checks failed", stats.failures.size()));
        require(stats.debug.corruption == 0 && stats.debug.error == 0 && stats.debug.warning == 0,
                std::format("debug layer reported corruption={} error={} warning={}", stats.debug.corruption,
                            stats.debug.error, stats.debug.warning));
        require(stats.liveObjectsAtExit == 0, std::format("{} live graphics objects at exit", stats.liveObjectsAtExit));
        require(stats.recreations == stats.expectedRecreations,
                std::format("device recreations {} != expected {}", stats.recreations, stats.expectedRecreations));
        require(stats.stepsExecuted == stats.stepsPlanned,
                std::format("{} of {} scripted steps executed", stats.stepsExecuted, stats.stepsPlanned));
    }

    log.Format(core::LogLevel::Info, "app", "finished: loops={} presented={} resizes={} recreations={} selfTest={}",
               stats.loops, stats.framesPresented, stats.resizes, stats.recreations,
               options.selfTest ? (selfTestPassed ? "PASS" : "FAIL") : "off");

    if (options.reportPath.has_value())
    {
        std::string messages;
        for (std::size_t i = 0; i < debugTexts.size() && i < 20; ++i)
        {
            messages += std::format("{}\"{}\"", i == 0 ? "" : ", ", JsonEscape(debugTexts[i]));
        }
        std::string json = std::format(
            "{{\n"
            "  \"build\": \"{}\",\n"
            "  \"adapter\": \"{}\",\n"
            "  \"featureLevel\": \"0x{:X}\",\n"
            "  \"software\": {},\n"
            "  \"framesPresented\": {},\n"
            "  \"resizes\": {},\n"
            "  \"deviceRecreations\": {},\n"
            "  \"finalBackBuffer\": {{\"width\": {}, \"height\": {}}},\n"
            "  \"debugMessages\": {{\"corruption\": {}, \"error\": {}, \"warning\": {}, \"info\": {}, \"message\": {}, "
            "\"first\": [{}]}},\n"
            "  \"liveObjectsAtExit\": {},\n"
            "  \"avgFrameMs\": {:.3f},\n"
            "  \"maxFrameMs\": {:.3f},\n"
            "  \"selfTestPassed\": {}\n"
            "}}\n",
            JsonEscape(core::FormatBuildInfo()), JsonEscape(adapterDescription), featureLevel,
            softwareAdapter ? "true" : "false", stats.framesPresented, stats.resizes, stats.recreations, finalWidth,
            finalHeight, stats.debug.corruption, stats.debug.error, stats.debug.warning, stats.debug.info,
            stats.debug.message, messages, stats.liveObjectsAtExit, profiler.Average(core::ProfilePhase::Frame),
            profiler.Maximum(core::ProfilePhase::Frame), selfTestPassed ? "true" : "false");

        const auto phaseJson = [&profiler](const char* name, core::ProfilePhase phase)
        {
            return std::format("    \"{}\": {{\"avgMs\": {:.4f}, \"maxMs\": {:.4f}}}", name, profiler.Average(phase),
                               profiler.Maximum(phase));
        };
        const double visibleAverage =
            stats.visibleFrames != 0 ? static_cast<double>(stats.visibleSum) / stats.visibleFrames : 0.0;
        const double gpuAverage = stats.gpuSamples != 0 ? stats.gpuSum / stats.gpuSamples : 0.0;
        const double fpsAverage = stats.loopSeconds > 0.0 ? stats.framesPresented / stats.loopSeconds : 0.0;
        const std::string extra = std::format(
            "  \"proxyEntities\": {},\n"
            "  \"visibleAverage\": {:.1f},\n"
            "  \"phases\": {{\n{},\n{},\n{},\n{},\n{}\n  }},\n"
            "  \"gpuAvgMs\": {:.4f},\n"
            "  \"gpuMaxMs\": {:.4f},\n"
            "  \"gpuSamples\": {},\n"
            "  \"fpsAverage\": {:.1f},\n"
            "  \"loopSeconds\": {:.3f},\n"
            "  \"vsync\": {},\n"
            "  \"fpsLimit\": {},\n"
            "  \"framePacingDecision\": \"{}\",\n"
            "  \"presentSyncDiagnostics\": {}",
            options.proxyEntities, visibleAverage, phaseJson("world", core::ProfilePhase::World),
            phaseJson("visibility", core::ProfilePhase::Visibility),
            phaseJson("renderSubmit", core::ProfilePhase::RenderSubmit),
            phaseJson("present", core::ProfilePhase::Present), phaseJson("frame", core::ProfilePhase::Frame),
            gpuAverage, stats.gpuMax, stats.gpuSamples, fpsAverage, stats.loopSeconds, options.vsync ? "true" : "false",
            appliedFpsLimit, JsonEscape(limiterDecision), presentSyncJson);
        json.resize(json.size() - 3);
        json += ",\n" + extra + "\n}\n";
        if (core::Result<void> written = WriteReport(*options.reportPath, json); !written)
        {
            log.Write(core::LogLevel::Error, "app", written.GetError().message);
        }
    }

    const ProcessMemoryStats shutdownMem = CaptureProcessMemoryStats();
    log.Format(core::LogLevel::Info, "app", "shutdown memory: workingSet={:.1f} MB private={:.1f} MB handles={}",
               static_cast<double>(shutdownMem.workingSetBytes) / (1024.0 * 1024.0),
               static_cast<double>(shutdownMem.privateUsageBytes) / (1024.0 * 1024.0), shutdownMem.handleCount);
    log.Flush();
    if (stats.fatal)
    {
        return 1;
    }
    return options.selfTest && !selfTestPassed ? 1 : 0;
}
} // namespace synaptix::app::detail
