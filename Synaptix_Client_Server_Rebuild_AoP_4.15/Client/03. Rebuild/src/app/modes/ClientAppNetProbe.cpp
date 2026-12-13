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
int RunNetProbe(const AppOptions& options, core::Log& log)
{
    const auto startTime = std::chrono::steady_clock::now();
    const auto elapsedMs = [&]() -> std::uint64_t
    {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count());
    };

    std::string stage = "init";
    std::string errorMessage;
    net::DefaultSetData handoff{};
    const bool haveHandoff = AcquireNetProbeHandoff(options, log, elapsedMs, handoff, stage, errorMessage);
    std::string zoneState = "Disconnected";
    std::string characterName;
    std::uint32_t worldSerial = 0;
    std::uint16_t mapIndex = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t sp = 0;
    std::uint32_t maxSp = 0;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 0;
    core::Vec3 pos{};
    std::uint64_t keepAlivesSent = 0;
    std::uint64_t speedResponsesSent = 0;
    bool newPosAcked = false;
    std::uint32_t fieldReplies = 0;
    std::uint32_t entitiesCount = 0;
    std::uint32_t moveErrors = 0;
    std::uint8_t lastMoveErrorCode = 0;
    std::uint32_t mapChanges = 0;
    std::uint32_t bspCollisionLoadedCount = 0;
    std::uint32_t peakEntitiesCount = 0;
    std::uint32_t d3dDebugErrors = 0;
    std::uint32_t d3dDebugWarnings = 0;
    bool d3dScreenshotCaptured = false;
    std::vector<std::uint16_t> visitedMaps;
    std::uint32_t shapeRepliesReceived = 0;
    BotBenchMetrics botBench{};
    bool passed = false;

    if (haveHandoff)
    {
        stage = "zone_connect";
        net::TcpTransport zoneTransport;
        net::ZoneSessionConfig cfg;
        cfg.wireMode = options.probeStatUncap ? net::WireMode::StatUncap : net::WireMode::Vanilla415;
        cfg.directEnterWorld = true;
        cfg.protocolVer = options.probeProtocolVer;
        cfg.preferredSlot = options.probeSlot;
        net::ZoneSession session(zoneTransport, cfg);

        const core::Result<void> zBegin = session.BeginConnect(handoff, elapsedMs());
        if (!zBegin)
        {
            errorMessage = zBegin.GetError().message;
            zoneState = net::ZoneSession::StateName(session.State());
            log.Write(core::LogLevel::Error, "netprobe", errorMessage);
        }
        else
        {
            stage = "zone_pump";
            while (!session.IsFieldReady() && !session.IsRejected())
            {
                const core::Result<void> tickRes = session.Tick(elapsedMs());
                if (!tickRes)
                {
                    errorMessage = tickRes.GetError().message;
                    break;
                }
                if (elapsedMs() >= options.probeTimeoutMs)
                {
                    errorMessage = std::format("ZoneSession timeout in state '{}' after {} ms",
                                               net::ZoneSession::StateName(session.State()), options.probeTimeoutMs);
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            zoneState = net::ZoneSession::StateName(session.State());
            if (session.IsFieldReady())
            {
                passed = true;
                stage = "field_ready";
                worldSerial = session.WorldSerial();
                mapIndex = session.BaseDownload().mapIndex;
                for (const net::CharacterSlotSummary& ch : session.Characters())
                {
                    if (ch.slotIndex == options.probeSlot || characterName.empty())
                    {
                        characterName = ch.name;
                        if (ch.slotIndex == options.probeSlot)
                        {
                            break;
                        }
                    }
                }

                std::unique_ptr<data::LoadedMapTable> mapTable;
                if (options.assetsPath.has_value())
                {
                    if (auto mt = data::LoadMapTable(*options.assetsPath / "DataTable" / "Map.edf",
                                                     *options.assetsPath / "DataTable" / "en-ph" / "NDMap.edf"))
                    {
                        mapTable = std::move(mt).TakeValue();
                        log.Format(core::LogLevel::Info, "netprobe", "loaded MapTable ({} maps)",
                                   mapTable->table.MapCount());
                    }
                    else
                    {
                        log.Write(core::LogLevel::Warn, "netprobe", mt.GetError().message);
                    }
                }

                world::EntityStore store(4096);
                world::SpatialGrid grid(64.0f, 128);
                world::BspCollision activeCollision;
                std::optional<std::uint16_t> loadedCollisionMapIndex;
                world::NetWorldSync sync(store, grid, nullptr);

                const auto ensureMapCollisionLoaded = [&](std::uint16_t idx)
                {
                    if (!options.assetsPath.has_value() || !mapTable)
                    {
                        return;
                    }
                    if (loadedCollisionMapIndex.has_value() && *loadedCollisionMapIndex == idx)
                    {
                        return;
                    }
                    if (LoadMapBspCollision(*options.assetsPath, mapTable->table, idx, activeCollision, log))
                    {
                        sync.SetCollision(&activeCollision);
                        loadedCollisionMapIndex = idx;
                        ++bspCollisionLoadedCount;
                    }
                    else
                    {
                        sync.SetCollision(nullptr);
                        loadedCollisionMapIndex = idx;
                    }
                };

                std::vector<net::ZoneEvent> events;
                session.DrainEvents(events);
                sync.ApplyEvents(events);
                ensureMapCollisionLoaded(sync.MapIndex());
                sync.RebuildSpatialGrid();
                peakEntitiesCount = std::max<std::uint32_t>(peakEntitiesCount, store.Count());

                log.Format(core::LogLevel::Info, "netprobe",
                           "FieldReady: char='{}' worldSerial={} mapIndex={} chars={} pos=({:.1f}, {:.1f}, {:.1f}) "
                           "hp={}/{} sp={}/{} fp={}/{}",
                           characterName, worldSerial, mapIndex, session.Characters().size(), sync.LocalPosition().x,
                           sync.LocalPosition().y, sync.LocalPosition().z, sync.Hp(), sync.MaxHp(), sync.Sp(),
                           sync.MaxSp(), sync.Fp(), sync.MaxFp());

                if (options.probeBots > 0 && options.assetsPath.has_value())
                {
                    stage = "bot_benchmark";
                    (void)session.SendChatCheat("bot clear all");
                    (void)session.SendChatCheat("bot visibility all");
                    (void)session.SendChatCheat(std::format("bot spawn all {} 140", options.probeBots));
                    (void)session.SendChatCheat("bot action start");

                    const std::uint64_t warmupStart = elapsedMs();
                    while (elapsedMs() - warmupStart < 3000u && !session.IsRejected())
                    {
                        if (const auto tRes = session.Tick(elapsedMs()); !tRes)
                        {
                            errorMessage = tRes.GetError().message;
                            passed = false;
                            break;
                        }
                        events.clear();
                        session.DrainEvents(events);
                        if (!events.empty())
                        {
                            sync.ApplyEvents(events);
                            sync.RebuildSpatialGrid();
                        }
                        peakEntitiesCount = std::max<std::uint32_t>(peakEntitiesCount, store.Count());
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    log.Format(core::LogLevel::Info, "netprobe",
                               "bot warmup done: entities={} shapeReplies={} rejected={} err='{}'", store.Count(),
                               session.ShapeRepliesReceived(), session.IsRejected(),
                               session.IsRejected() ? session.ErrorMessage() : errorMessage);

                    WindowDesc wDesc;
                    wDesc.clientWidth = options.width;
                    wDesc.clientHeight = options.height;
                    wDesc.hidden = options.hidden;
                    wDesc.borderless = options.borderless;
                    auto wRes = Window::Create(wDesc);
                    if (!wRes)
                    {
                        errorMessage = wRes.GetError().message;
                        passed = false;
                    }
                    else
                    {
                        std::unique_ptr<Window> window = std::move(wRes).TakeValue();
                        render::RenderDeviceDesc dDesc;
                        dDesc.nativeWindow = window->NativeHandle();
                        dDesc.width = std::max<std::uint32_t>(1, window->ClientWidth());
                        dDesc.height = std::max<std::uint32_t>(1, window->ClientHeight());
                        dDesc.enableDebugLayer = options.d3dDebug;
                        dDesc.useWarp = options.warp;
                        dDesc.allowTearing = true;
                        dDesc.preferredAdapter = options.preferredAdapter;
                        auto dRes = render::RenderDevice::Create(dDesc, log);
                        if (!dRes)
                        {
                            errorMessage = dRes.GetError().message;
                            passed = false;
                        }
                        else
                        {
                            std::unique_ptr<render::RenderDevice> device = std::move(dRes).TakeValue();
                            auto scene = std::make_unique<render::SceneTarget>(*device, options.renderScale);
                            auto mapScene = std::make_unique<render::AssetPreviewScene>(*device);
                            auto charRenderer = std::make_unique<render::ModularCharacterRenderer>(*device);
                            auto vfxRenderer = std::make_unique<render::BatchedVfxRenderer>();
                            auto uiRenderer = std::make_unique<render::UiQuadRenderer>();
                            auto gpuTimer = std::make_unique<render::GpuTimer>(*device);
                            (void)gpuTimer->Initialize();
                            (void)vfxRenderer->Initialize(*device);
                            (void)uiRenderer->Initialize(*device);
                            if (options.assetsPath.has_value())
                            {
                                (void)uiRenderer->LoadIconAtlasFromSpr(*options.assetsPath / "SpriteImage" / "item.spr");
                                (void)uiRenderer->LoadUiSkinFromInstall(*options.assetsPath);
                                (void)vfxRenderer->LoadParticleTextureFromDds(
                                    *options.assetsPath / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" /
                                    "magic_jupiter01.dds");
                            }
                            if (!scene->Initialize())
                            {
                                passed = false;
                            }
                            std::optional<std::uint16_t> loadedRenderMapIndex;
                            if (passed && mapTable && options.assetsPath.has_value())
                            {
                                (void)LoadNetProbeRenderMap(*options.assetsPath, mapTable->table, sync.MapIndex(),
                                                            *mapScene, *uiRenderer, log);
                                loadedRenderMapIndex = sync.MapIndex();
                            }
                            else
                            {
                                if (options.assetsPath.has_value() && !uiRenderer->HasMinimapRadar())
                                {
                                    (void)uiRenderer->LoadMinimapRadarForMap(*options.assetsPath, "Cor_Field.spr");
                                }
                                (void)mapScene->Initialize();
                            }
                            LoadModularRacesFromInstall(*options.assetsPath, *charRenderer, botBench.racesLoaded,
                                                        botBench.modularPartsLoaded, log);
                            (void)charRenderer->Initialize();
                            (void)charRenderer->UploadRegisteredAssets();

                            core::JobSystem jobs;
                            world::VisibilityCuller culler;
                            world::CombatSystem combat;
                            combat.SetLocalSerial(sync.LocalSerial());
                            sync.SetCombatSystem(&combat);
                            world::RpgSystems rpg;
                            for (const net::CharacterSlotSummary& ch : session.Characters())
                            {
                                if (ch.slotIndex == options.probeSlot)
                                {
                                    rpg.SetBalances(ch.dalant, ch.gold);
                                    break;
                                }
                            }
                            sync.SetRpgSystems(&rpg);
                            world::EndgameSystems endgame;
                            endgame.StartChipWar(3600);
                            (void)endgame.InviteOrAddPartyMember(world::PartyMemberState{sync.LocalSerial(),
                                                                                         characterName, 0.95f});
                            sync.SetEndgameSystems(&endgame);
                            world::SynaptixMods synMods;
                            synMods.SetWatermark("SYNAPTIX x64");
                            synMods.SetDiscordPresenceContext(sync.MapIndex(), 55, 1, "Novus");
                            sync.SetSynaptixMods(&synMods);
                            ui::UiSystem ui;
                            ui.SetScreen(ui::UiScreen::InGameHud);
                            ui.OnHotkey(ui::UiHotkey::ToggleInventory);
                            ui.OnHotkey(ui::UiHotkey::ToggleQuestLog);
                            ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);
                            ui.OnHotkey(ui::UiHotkey::TogglePartyGuild);
                            ui.OnHotkey(ui::UiHotkey::ToggleDebugOverlay);
                            ui.ShowGmNotice("SYNAPTIX x64 MOD PARITY ACTIVE", 30.0f);
                            ui.PushChatMessage(1, "System", "Live 500-bot combat + batched HUD active");
                            audio::AudioEngine audio(*options.assetsPath);
                            audio.RegisterWave(260001u, "Snd/bullet/hit.wav", false);
                            audio.SetZoneBgm(sync.MapIndex(), false);
                            std::vector<std::uint32_t> visibleDense;
                            std::vector<render::CharacterRenderInput> renderInputs;
                            std::vector<render::VfxQuadInstance> vfxInstances;
                            std::vector<render::UiQuadInstance> uiQuads;
                            double sumUiBuildMs = 0.0;
                            std::uint64_t sumUiQuads = 0;
                            std::vector<double> frameMsSamples;
                            frameMsSamples.reserve(options.probeFrames);
                            double sumAnimMs = 0.0;
                            double sumVisMs = 0.0;
                            double sumSubmitMs = 0.0;
                            double sumGpuMs = 0.0;
                            std::uint32_t gpuSamples = 0;
                            std::uint64_t sumVisible = 0;
                            std::uint64_t sumDraws = 0;
                            botBench.adapterName = device->Adapter().description;
                            const ProcessMemoryStats startMem = CaptureProcessMemoryStats();
                            botBench.startWorkingSetMb = static_cast<double>(startMem.workingSetBytes) / (1024.0 * 1024.0);
                            botBench.startPrivateMb = static_cast<double>(startMem.privateUsageBytes) / (1024.0 * 1024.0);

                            core::FrameTimer benchTimer;
                            for (std::uint32_t frame = 0; frame < options.probeFrames && window->PumpMessages();
                                 ++frame)
                            {
                                if (options.probeStress)
                                {
                                    const std::uint32_t resizeFrame = std::max<std::uint32_t>(10u, options.probeFrames / 5u);
                                    const std::uint32_t borderlessFrame =
                                        std::max<std::uint32_t>(20u, (options.probeFrames * 2u) / 5u);
                                    const std::uint32_t deviceLossFrame =
                                        std::max<std::uint32_t>(30u, (options.probeFrames * 3u) / 5u);
                                    if (frame == resizeFrame)
                                    {
                                        window->SetClientSize(1280, 720);
                                        (void)window->PumpMessages();
                                        if (device->Resize(1280, 720).Ok())
                                        {
                                            ++botBench.resizes;
                                        }
                                        else
                                        {
                                            passed = false;
                                        }
                                    }
                                    else if (frame == borderlessFrame)
                                    {
                                        window->SetBorderless(true);
                                        ++botBench.borderlessToggles;
                                        window->SetBorderless(false);
                                        ++botBench.borderlessToggles;
                                        window->SetClientSize(options.width, options.height);
                                        (void)window->PumpMessages();
                                        if (device->Resize(options.width, options.height).Ok())
                                        {
                                            ++botBench.resizes;
                                        }
                                        else
                                        {
                                            passed = false;
                                        }
                                    }
                                    else if (frame == deviceLossFrame)
                                    {
                                        device->SimulateDeviceLost();
                                        if (device->Recreate().Ok())
                                        {
                                            ++botBench.deviceRecreations;
                                            if (device->BackBufferWidth() != options.width ||
                                                device->BackBufferHeight() != options.height)
                                            {
                                                (void)device->Resize(options.width, options.height);
                                            }
                                        }
                                        else
                                        {
                                            passed = false;
                                        }
                                    }
                                }
                                const std::uint64_t frameStartNs = core::Clock::NowNanoseconds();
                                benchTimer.Tick();
                                const float dt = static_cast<float>(std::clamp(benchTimer.DeltaSeconds(), 0.001, 0.05));

                                if (!session.IsRejected())
                                {
                                    if (const auto tRes = session.Tick(elapsedMs()); !tRes)
                                    {
                                        log.Write(core::LogLevel::Warn, "netprobe", tRes.GetError().message);
                                    }
                                    events.clear();
                                    session.DrainEvents(events);
                                    if (!events.empty())
                                    {
                                        for (const net::ZoneEvent& ev : events)
                                        {
                                            if (const auto* chat = std::get_if<net::ChatMessageEvent>(&ev.data))
                                            {
                                                ui.PushChatMessage(chat->messageType, chat->senderName, chat->text);
                                            }
                                            else if (std::holds_alternative<net::AttackGenResult>(ev.data) ||
                                                     std::holds_alternative<net::AttackSkillResult>(ev.data) ||
                                                     std::holds_alternative<net::AttackForceResult>(ev.data))
                                            {
                                                audio.NotifyCombatAction();
                                                (void)audio.Play3dSound(260001u, sync.LocalPosition(),
                                                                        sync.LocalPosition(),
                                                                        static_cast<float>(benchTimer.TotalSeconds()));
                                            }
                                        }
                                        sync.ApplyEvents(events);
                                        sync.RebuildSpatialGrid();
                                        if (mapTable && options.assetsPath.has_value() &&
                                            (!loadedRenderMapIndex.has_value() ||
                                             *loadedRenderMapIndex != sync.MapIndex()))
                                        {
                                            (void)LoadNetProbeRenderMap(*options.assetsPath, mapTable->table,
                                                                        sync.MapIndex(), *mapScene, *uiRenderer, log);
                                            loadedRenderMapIndex = sync.MapIndex();
                                        }
                                    }
                                }
                                sync.StepSimulation(dt);
                                endgame.Step(dt);
                                synMods.Step(dt, &rpg);
                                ui.Step(dt, &combat);
                                audio.Step(dt);
                                peakEntitiesCount = std::max<std::uint32_t>(peakEntitiesCount, store.Count());

                                const core::Vec3 focus = sync.LocalPosition();
                                const float orbit = static_cast<float>(frame) * 0.01f;
                                const core::Vec3 eye{focus.x + 220.0f * std::cos(orbit), focus.y + 120.0f,
                                                     focus.z + 220.0f * std::sin(orbit)};
                                combat.SetCameraPosition(eye);
                                combat.Step(dt);
                                const float aspect =
                                    static_cast<float>(device->BackBufferWidth()) /
                                    static_cast<float>(std::max<std::uint32_t>(1, device->BackBufferHeight()));
                                const core::Mat4 vp =
                                    core::Multiply(core::LookAtLH(eye, focus, core::Vec3{0.0f, 1.0f, 0.0f}),
                                                   core::PerspectiveFovLH(1.0471976f, aspect, 1.0f, 20000.0f));

                                const std::uint64_t visStartNs = core::Clock::NowNanoseconds();
                                world::CullParams cullParams{};
                                cullParams.frustum = core::FrustumFromViewProjection(vp);
                                cullParams.cameraPosition = eye;
                                cullParams.maxDistance = 1200.0f;
                                culler.Cull(store, cullParams, jobs, visibleDense);
                                const std::uint64_t visEndNs = core::Clock::NowNanoseconds();
                                sumVisMs += static_cast<double>(visEndNs - visStartNs) * 1e-6;

                                renderInputs.clear();
                                renderInputs.reserve(visibleDense.size());
                                const world::ConstEntityColumns cols = store.ConstColumns();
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
                                    renderInputs.push_back(ci);
                                }

                                const std::uint64_t animStartNs = core::Clock::NowNanoseconds();
                                charRenderer->PrepareFrame(jobs, renderInputs, static_cast<float>(benchTimer.TotalSeconds()));
                                const std::uint64_t animEndNs = core::Clock::NowNanoseconds();
                                sumAnimMs += static_cast<double>(animEndNs - animStartNs) * 1e-6;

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
                                appendVfx(combat.ActiveGroundLights());
                                appendVfx(combat.ActiveParticles());

                                const core::Vec3 fwd = core::detail::Normalize(
                                    core::Vec3{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z});
                                const core::Vec3 camRight =
                                    core::detail::Normalize(core::detail::Cross(core::Vec3{0.0f, 1.0f, 0.0f}, fwd));
                                const core::Vec3 camUp = core::detail::Cross(fwd, camRight);

                                const float clearColor[4] = {0.02f, 0.03f, 0.06f, 1.0f};
                                device->BeginFrame(clearColor);
                                ui::HudSnapshot hudSnap{};
                                hudSnap.viewportWidth = device->BackBufferWidth();
                                hudSnap.viewportHeight = device->BackBufferHeight();
                                hudSnap.viewProj = vp;
                                hudSnap.cameraPos = eye;
                                hudSnap.localPos = sync.LocalPosition();
                                hudSnap.mapIndex = sync.MapIndex();
                                hudSnap.characterName = characterName;
                                hudSnap.hp = sync.Hp();
                                hudSnap.maxHp = std::max<std::uint32_t>(1, sync.MaxHp());
                                hudSnap.fp = sync.Fp();
                                hudSnap.maxFp = std::max<std::uint32_t>(1, sync.MaxFp());
                                hudSnap.sp = sync.Sp();
                                hudSnap.maxSp = std::max<std::uint32_t>(1, sync.MaxSp());
                                hudSnap.dp = sync.Dp();
                                hudSnap.maxDp = std::max<std::uint32_t>(1, sync.MaxDp());
                                hudSnap.fps = (dt > 0.0f) ? (1.0 / static_cast<double>(dt)) : 0.0;
                                hudSnap.store = &store;
                                hudSnap.combat = &combat;
                                hudSnap.rpg = &rpg;
                                hudSnap.endgame = &endgame;
                                hudSnap.mods = &synMods;
                                hudSnap.visibleDense = visibleDense;
                                hudSnap.hasIconAtlas = uiRenderer->HasIconAtlas();
                                hudSnap.hasMinimapRadar = uiRenderer->HasMinimapRadar();
                                hudSnap.iconAtlasCount = uiRenderer->LoadedIconCount();
                                hudSnap.iconGridCols = uiRenderer->IconGridCols();
                                hudSnap.iconGridRows = uiRenderer->IconGridRows();
                                hudSnap.skinAtlas = uiRenderer->SkinAtlas();
                                PopulateNetProbeDebugOverlayStats(frameMsSamples, *charRenderer, store, audio, hudSnap);
                                const ui::UiBuildMetrics uiMetrics = ui.BuildFrameQuads(hudSnap, uiQuads);
                                sumUiBuildMs += uiMetrics.buildMs;
                                sumUiQuads += uiMetrics.totalQuads;

                                std::vector<render::DynamicPointLight> dynLights;
                                dynLights.reserve(std::min<std::size_t>(vfxInstances.size(), 8));
                                for (const auto& vfx : vfxInstances)
                                {
                                    if (dynLights.size() >= 8)
                                    {
                                        break;
                                    }
                                    dynLights.push_back(render::DynamicPointLight{
                                        {vfx.x, vfx.y, vfx.z},
                                        90.0f,
                                        {vfx.r, vfx.g, vfx.b},
                                        1.15f});
                                }
                                mapScene->SetElapsedSeconds(static_cast<float>(elapsedMs()) * 0.001f);
                                mapScene->SetDynamicPointLights(dynLights);
                                const render::PreviewSceneStats mStats = mapScene->Stats();
                                charRenderer->SetFogParams(
                                    mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart, mStats.fogEnd);
                                charRenderer->SetDynamicPointLights(dynLights);

                                const std::uint64_t subStartNs = core::Clock::NowNanoseconds();
                                std::uint32_t vfxDrawCalls = 0;
                                std::uint32_t uiDrawCalls = 0;
                                if (scene->Begin(clearColor))
                                {
                                    gpuTimer->Begin();
                                    mapScene->DrawWithViewProjection(*scene, vp, eye);
                                    charRenderer->Draw(vp, eye);
                                    if (const auto vfxRes = vfxRenderer->Draw(*device, vp, camRight, camUp, vfxInstances);
                                        vfxRes)
                                    {
                                        vfxDrawCalls = vfxRes.Value().drawCalls;
                                    }
                                    scene->ResolveToBackBuffer();
                                    if (const auto uiRes = uiRenderer->Draw(*device, device->BackBufferWidth(),
                                                                            device->BackBufferHeight(), uiQuads);
                                        uiRes)
                                    {
                                        uiDrawCalls = uiRes.Value().drawCalls;
                                    }
                                    gpuTimer->End();
                                }
                                const std::uint64_t subEndNs = core::Clock::NowNanoseconds();
                                sumSubmitMs += static_cast<double>(subEndNs - subStartNs) * 1e-6;

                                if (options.screenshotPath.has_value() && frame == options.probeFrames / 2u)
                                {
                                    std::uint32_t w = 0;
                                    std::uint32_t h = 0;
                                    if (auto px = device->CaptureBackBufferRgba(w, h))
                                    {
                                        if (render::WritePng(*options.screenshotPath, w, h, px.Value()).Ok())
                                        {
                                            d3dScreenshotCaptured = true;
                                        }
                                    }
                                }

                                (void)device->Present(false);
                                if (const std::optional<double> gms = gpuTimer->ConsumeMilliseconds(); gms.has_value())
                                {
                                    sumGpuMs += *gms;
                                    ++gpuSamples;
                                }
                                const auto dbg = device->DrainDebugMessages();
                                d3dDebugErrors += dbg.corruption + dbg.error;
                                d3dDebugWarnings += dbg.warning;

                                sumVisible += visibleDense.size();
                                sumDraws += charRenderer->Stats().instancedDrawCalls + vfxDrawCalls + uiDrawCalls;

                                const std::uint64_t frameEndNs = core::Clock::NowNanoseconds();
                                frameMsSamples.push_back(static_cast<double>(frameEndNs - frameStartNs) * 1e-6);
                            }

                            if (!frameMsSamples.empty())
                            {
                                botBench.ran = true;
                                botBench.frames = static_cast<std::uint32_t>(frameMsSamples.size());
                                double totalMsSum = 0.0;
                                for (const double v : frameMsSamples)
                                {
                                    totalMsSum += v;
                                }
                                botBench.avgFrameMs = totalMsSum / static_cast<double>(botBench.frames);
                                botBench.avgFps = (botBench.avgFrameMs > 0.0) ? (1000.0 / botBench.avgFrameMs) : 0.0;
                                std::sort(frameMsSamples.begin(), frameMsSamples.end());
                                botBench.p95FrameMs =
                                    frameMsSamples[std::min(frameMsSamples.size() - 1, (frameMsSamples.size() * 95) / 100)];
                                botBench.avgAnimMs = sumAnimMs / static_cast<double>(botBench.frames);
                                botBench.avgVisMs = sumVisMs / static_cast<double>(botBench.frames);
                                botBench.avgSubmitMs = sumSubmitMs / static_cast<double>(botBench.frames);
                                botBench.avgGpuMs = gpuSamples > 0 ? (sumGpuMs / static_cast<double>(gpuSamples)) : 0.0;
                                botBench.avgVisibleBots =
                                    static_cast<double>(sumVisible) / static_cast<double>(botBench.frames);
                                botBench.avgDrawCalls =
                                    static_cast<double>(sumDraws) / static_cast<double>(botBench.frames);
                                const world::VfxTelemetry vfxTel = combat.Telemetry();
                                botBench.combatPacketsReceived = session.CombatPacketsReceived();
                                botBench.vfxSpawned = vfxTel.totalSpawned;
                                botBench.vfxCulledByBudget = vfxTel.totalCulledByBudget + vfxTel.totalCulledByDistance;
                                botBench.avgUiBuildMs = sumUiBuildMs / static_cast<double>(botBench.frames);
                                botBench.uiQuadsSubmitted = sumUiQuads;
                                const audio::AudioMetrics aTel = audio.Metrics();
                                botBench.audioVoicesTriggered = aTel.voicesTriggered;
                                botBench.audioVoicesCulled =
                                    aTel.voicesCulledByCap + aTel.voicesCulledByDuplicate + aTel.voicesCulledByDistance;
                                botBench.invenItemsLoaded = session.InvenItemsDownloaded();
                                botBench.questsLoaded = session.QuestsDownloaded();
                                botBench.dalant = rpg.Dalant();
                                botBench.gold = rpg.Gold();
                            }
                            sync.SetSynaptixMods(nullptr);
                            sync.SetEndgameSystems(nullptr);
                            sync.SetRpgSystems(nullptr);
                            sync.SetCombatSystem(nullptr);
                            gpuTimer.reset();
                            uiRenderer.reset();
                            vfxRenderer.reset();
                            charRenderer.reset();
                            mapScene.reset();
                            scene.reset();
                            device.reset();
                            window.reset();
                            botBench.liveObjectsAtExit = render::ReportLiveGraphicsObjects(log);
                            const ProcessMemoryStats endMem = CaptureProcessMemoryStats();
                            botBench.endWorkingSetMb = static_cast<double>(endMem.workingSetBytes) / (1024.0 * 1024.0);
                            botBench.endPrivateMb = static_cast<double>(endMem.privateUsageBytes) / (1024.0 * 1024.0);
                            botBench.handleDelta =
                                static_cast<std::int32_t>(endMem.handleCount) - static_cast<std::int32_t>(startMem.handleCount);
                            log.Format(core::LogLevel::Info, "netprobe",
                                       "500-bot bench: frames={} avgFps={:.1f} avgMs={:.2f} p95Ms={:.2f} animMs={:.2f} "
                                       "visMs={:.2f} submitMs={:.2f} gpuMs={:.2f} avgVisible={:.1f} avgDraws={:.1f} "
                                       "combatPkts={} vfxSpawned={} vfxCulled={} d3dErr={} d3dWarn={} liveObjs={} "
                                       "resizes={} toggles={} recreations={}",
                                       botBench.frames, botBench.avgFps, botBench.avgFrameMs, botBench.p95FrameMs,
                                       botBench.avgAnimMs, botBench.avgVisMs, botBench.avgSubmitMs, botBench.avgGpuMs,
                                       botBench.avgVisibleBots, botBench.avgDrawCalls, botBench.combatPacketsReceived,
                                       botBench.vfxSpawned, botBench.vfxCulledByBudget, d3dDebugErrors,
                                       d3dDebugWarnings, botBench.liveObjectsAtExit, botBench.resizes,
                                       botBench.borderlessToggles, botBench.deviceRecreations);
                        }
                    }

                    (void)session.SendChatCheat("bot clear all");
                    const std::uint64_t clearStart = elapsedMs();
                    while (elapsedMs() - clearStart < 500u && !session.IsRejected())
                    {
                        (void)session.Tick(elapsedMs());
                        events.clear();
                        session.DrainEvents(events);
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    if (passed && !session.IsRejected())
                    {
                        stage = "bot_benchmark_complete";
                    }
                }
                else if (options.probeHoldMs > 0)
                {
                    RunNetProbeFieldHold(options, log, session, store, sync, mapTable.get(), ensureMapCollisionLoaded,
                                         elapsedMs, peakEntitiesCount, d3dScreenshotCaptured, d3dDebugErrors,
                                         d3dDebugWarnings, stage, zoneState, errorMessage, passed);
                }

                hp = sync.Hp();
                maxHp = sync.MaxHp();
                sp = sync.Sp();
                maxSp = sync.MaxSp();
                fp = sync.Fp();
                maxFp = sync.MaxFp();
                pos = sync.LocalPosition();
                mapIndex = sync.MapIndex();
                keepAlivesSent = session.KeepAlivesSent();
                speedResponsesSent = session.SpeedResponsesSent();
                newPosAcked = session.NewPosAcked();
                fieldReplies = session.FieldReplies();
                entitiesCount = store.Count();
                moveErrors = sync.MoveErrorCount();
                lastMoveErrorCode = sync.LastMoveErrorCode();
                mapChanges = session.MapChanges();
                visitedMaps = session.VisitedMaps();
                shapeRepliesReceived = session.ShapeRepliesReceived();
                log.Format(core::LogLevel::Info, "netprobe",
                           "hold done: entities={} peakEntities={} fieldReplies={} newPosAck={} mapChanges={} "
                           "visitedMaps={} bspLoaded={} keepAlives={} speedResp={} moveErrs={} lastMoveErrCode={}",
                           entitiesCount, peakEntitiesCount, fieldReplies, newPosAcked, mapChanges, visitedMaps.size(),
                           bspCollisionLoadedCount, keepAlivesSent, speedResponsesSent, moveErrors, lastMoveErrorCode);
            }
            else if (errorMessage.empty())
            {
                errorMessage = session.ErrorMessage().empty() ? "ZoneSession rejected" : session.ErrorMessage();
            }
        }
        session.Disconnect();
    }

    const std::uint64_t totalMs = elapsedMs();
    NetProbeReportData reportData{};
    reportData.stage = stage;
    reportData.zoneState = zoneState;
    reportData.characterName = characterName;
    reportData.worldSerial = worldSerial;
    reportData.mapIndex = mapIndex;
    reportData.mapChanges = mapChanges;
    reportData.visitedMaps = visitedMaps;
    reportData.bspCollisionLoadedCount = bspCollisionLoadedCount;
    reportData.pos = pos;
    reportData.hp = hp;
    reportData.maxHp = maxHp;
    reportData.sp = sp;
    reportData.maxSp = maxSp;
    reportData.fp = fp;
    reportData.maxFp = maxFp;
    reportData.newPosAcked = newPosAcked;
    reportData.fieldReplies = fieldReplies;
    reportData.entitiesCount = entitiesCount;
    reportData.peakEntitiesCount = peakEntitiesCount;
    reportData.keepAlivesSent = keepAlivesSent;
    reportData.speedResponsesSent = speedResponsesSent;
    reportData.moveErrors = moveErrors;
    reportData.lastMoveErrorCode = lastMoveErrorCode;
    reportData.d3dScreenshotCaptured = d3dScreenshotCaptured;
    reportData.d3dDebugErrors = d3dDebugErrors;
    reportData.d3dDebugWarnings = d3dDebugWarnings;
    reportData.shapeRepliesReceived = shapeRepliesReceived;
    reportData.botBench = botBench;
    reportData.totalMs = totalMs;
    reportData.passed = passed;
    reportData.errorMessage = errorMessage;
    WriteNetProbeReport(options, log, reportData);
    const ProcessMemoryStats shutdownMem = CaptureProcessMemoryStats();
    log.Format(core::LogLevel::Info, "app", "shutdown memory: workingSet={:.1f} MB private={:.1f} MB handles={}",
               static_cast<double>(shutdownMem.workingSetBytes) / (1024.0 * 1024.0),
               static_cast<double>(shutdownMem.privateUsageBytes) / (1024.0 * 1024.0), shutdownMem.handleCount);
    log.Flush();
    return passed ? 0 : 1;
}
} // namespace synaptix::app::detail
