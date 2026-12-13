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

namespace synaptix::app
{
namespace detail
{
std::filesystem::path ExecutableDirectory()
{
    wchar_t buffer[MAX_PATH * 4] = {};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer))
    {
        return std::filesystem::current_path();
    }
    return std::filesystem::path(buffer).parent_path();
}

std::string JsonEscape(std::string_view text)
{
    std::string result;
    for (const char c : text)
    {
        switch (c)
        {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                result += std::format("\\u{:04x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
            }
            else
            {
                result += c;
            }
            break;
        }
    }
    return result;
}

core::Result<void> WriteReport(const std::filesystem::path& path, const std::string& json)
{
    std::error_code error;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), error);
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(json.data(), static_cast<std::streamsize>(json.size()));
    stream.flush();
    if (!stream)
    {
        return core::MakeError(std::format("cannot write report '{}'", core::WideToUtf8(path.native())));
    }
    return {};
}

void WriteStdoutLine(std::string_view text)
{
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        WriteFile(out, "\n", 1, &written, nullptr);
    }
}

std::filesystem::path ResolveMapRelativePath(const std::filesystem::path& clientRoot, std::string_view rawPath)
{
    std::string clean(rawPath);
    std::replace(clean.begin(), clean.end(), '\\', '/');
    while (clean.size() >= 2 && clean[0] == '.' && clean[1] == '/')
    {
        clean.erase(0, 2);
    }
    while (!clean.empty() && clean[0] == '/')
    {
        clean.erase(0, 1);
    }
    return clientRoot / std::filesystem::path(clean);
}


void ApplyLauncherConfigAndDefaultSet(AppOptions& effective, core::Log& log)
{
    if (effective.launcherMode || effective.playMode)
    {
        std::error_code ec;
        const auto hasInstallMarkers = [&](const std::filesystem::path& dir) -> bool
        {
            return std::filesystem::exists(dir / "DataTable", ec) ||
                   std::filesystem::exists(dir / "R3Engine.ini", ec) ||
                   std::filesystem::exists(dir / "System" / "DefaultSet.tmp", ec);
        };
        const std::filesystem::path exeDir = ExecutableDirectory();
        const std::filesystem::path cwdDir = std::filesystem::current_path(ec);
        const std::filesystem::path baseDir =
            effective.assetsPath.has_value() ? *effective.assetsPath
            : (hasInstallMarkers(exeDir) ? exeDir
                                         : (hasInstallMarkers(cwdDir) ? cwdDir : exeDir));
        if (!effective.assetsPath.has_value())
        {
            effective.assetsPath = baseDir;
        }
        if (!effective.configPath.has_value() && std::filesystem::exists(baseDir / "R3Engine.ini", ec))
        {
            effective.configPath = baseDir / "R3Engine.ini";
        }
        if (!effective.probeDefaultSetPath.has_value() &&
            std::filesystem::exists(baseDir / "System" / "DefaultSet.tmp", ec))
        {
            effective.probeDefaultSetPath = baseDir / "System" / "DefaultSet.tmp";
        }
    }

    if (effective.configPath.has_value())
    {
        core::Result<core::IniFile> ini = core::IniFile::Load(*effective.configPath);
        if (ini)
        {
            const core::EngineConfig config = core::ReadEngineConfig(ini.Value());
            if (!effective.explicitWidth && config.screenWidth > 0)
            {
                effective.width = static_cast<std::uint32_t>(config.screenWidth);
            }
            if (!effective.explicitHeight && config.screenHeight > 0)
            {
                effective.height = static_cast<std::uint32_t>(config.screenHeight);
            }
            if (!effective.explicitBorderless)
            {
                effective.borderless = config.fullScreen;
            }
            if (effective.preferredAdapter.empty() && !config.adapter.empty())
            {
                effective.preferredAdapter = NormalizeAdapterName(config.adapter);
            }
            log.Format(core::LogLevel::Info, "app", "engine config: language={} screen={}x{} fullScreen={} adapter='{}'",
                       config.language, effective.width, effective.height, effective.borderless,
                       effective.preferredAdapter);
        }
        else
        {
            log.Write(core::LogLevel::Warn, "app", ini.GetError().message);
        }
    }
}

bool AcquireNetProbeHandoff(const AppOptions& options, core::Log& log,
                            const std::function<std::uint64_t()>& elapsedMs, net::DefaultSetData& outHandoff,
                            std::string& ioStage, std::string& ioError)
{
    bool haveHandoff = false;
    std::string& stage = ioStage;
    std::string& errorMessage = ioError;
    net::DefaultSetData& handoff = outHandoff;
    if (options.probeDefaultSetPath.has_value())
    {
        stage = "load_defaultset";
        const core::Result<net::DefaultSetData> loaded = net::LoadDefaultSetFile(*options.probeDefaultSetPath);
        if (!loaded)
        {
            errorMessage = loaded.GetError().message;
            log.Write(core::LogLevel::Error, "netprobe", errorMessage);
        }
        else
        {
            handoff = loaded.Value();
            haveHandoff = true;
            stage = "defaultset_loaded";
            log.Format(core::LogLevel::Info, "netprobe", "loaded DefaultSet handoff: zone={}:{} account='{}'",
                       handoff.FormatIp(), handoff.serverPort, handoff.accountId);
        }
    }
    else
    {
        stage = "parse_host";
        const core::Result<std::uint32_t> ipRes = net::TcpTransport::ParseIpv4(options.probeHost);
        if (!ipRes)
        {
            errorMessage = ipRes.GetError().message;
            log.Write(core::LogLevel::Error, "netprobe", errorMessage);
        }
        else
        {
            stage = "login_connect";
            net::TcpTransport loginTransport;
            net::LoginClient login(loginTransport);
            log.Format(core::LogLevel::Info, "netprobe", "connecting LoginClient to {}:{} as '{}'...",
                       options.probeHost, options.probePort, options.probeUser);
            const core::Result<void> beginRes =
                login.BeginConnect(ipRes.Value(), options.probePort, options.probeUser, options.probePass, 0,
                                   options.probeWorld);
            if (!beginRes)
            {
                errorMessage = beginRes.GetError().message;
                log.Write(core::LogLevel::Error, "netprobe", errorMessage);
            }
            else
            {
                stage = "login_pump";
                while (!login.IsComplete() && !login.HasFailed())
                {
                    const core::Result<void> pumpRes = login.Pump();
                    if (!pumpRes)
                    {
                        errorMessage = pumpRes.GetError().message;
                        break;
                    }
                    if (elapsedMs() >= options.probeTimeoutMs)
                    {
                        errorMessage = std::format("LoginClient timeout after {} ms", options.probeTimeoutMs);
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                if (login.IsComplete())
                {
                    handoff = login.SelectedZoneHandoff();
                    haveHandoff = true;
                    stage = "login_complete";
                    log.Format(core::LogLevel::Info, "netprobe",
                               "LoginClient handoff ready: zone={}:{} accountSerial={}", handoff.FormatIp(),
                               handoff.serverPort, handoff.accountSerial);
                }
                else if (errorMessage.empty())
                {
                    errorMessage = login.ErrorMessage().empty() ? "LoginClient failed" : login.ErrorMessage();
                }
            }
            loginTransport.Close();
        }
    }
    return haveHandoff;
}

void WriteNetProbeReport(const AppOptions& options, core::Log& log, const NetProbeReportData& d)
{
    const std::string& stage = d.stage;
    const std::string& zoneState = d.zoneState;
    const std::string& characterName = d.characterName;
    const std::uint32_t worldSerial = d.worldSerial;
    const std::uint16_t mapIndex = d.mapIndex;
    const std::uint32_t mapChanges = d.mapChanges;
    const std::vector<std::uint16_t>& visitedMaps = d.visitedMaps;
    const std::uint32_t bspCollisionLoadedCount = d.bspCollisionLoadedCount;
    const core::Vec3& pos = d.pos;
    const std::uint32_t hp = d.hp;
    const std::uint32_t maxHp = d.maxHp;
    const std::uint32_t sp = d.sp;
    const std::uint32_t maxSp = d.maxSp;
    const std::uint32_t fp = d.fp;
    const std::uint32_t maxFp = d.maxFp;
    const bool newPosAcked = d.newPosAcked;
    const std::uint32_t fieldReplies = d.fieldReplies;
    const std::uint32_t entitiesCount = d.entitiesCount;
    const std::uint32_t peakEntitiesCount = d.peakEntitiesCount;
    const std::uint64_t keepAlivesSent = d.keepAlivesSent;
    const std::uint64_t speedResponsesSent = d.speedResponsesSent;
    const std::uint32_t moveErrors = d.moveErrors;
    const std::uint8_t lastMoveErrorCode = d.lastMoveErrorCode;
    const bool d3dScreenshotCaptured = d.d3dScreenshotCaptured;
    const std::uint32_t d3dDebugErrors = d.d3dDebugErrors;
    const std::uint32_t d3dDebugWarnings = d.d3dDebugWarnings;
    const std::uint32_t shapeRepliesReceived = d.shapeRepliesReceived;
    const BotBenchMetrics& botBench = d.botBench;
    const std::uint64_t totalMs = d.totalMs;
    const bool passed = d.passed;
    const std::string& errorMessage = d.errorMessage;
    if (!errorMessage.empty())
    {
        log.Format(core::LogLevel::Error, "netprobe", "failed at stage='{}': {}", stage, errorMessage);
    }

    const std::string summary = std::format(
        "net-probe stage={} zoneState={} passed={} elapsedMs={} entities={} keepAlives={} speedResp={} moveErrs={} error={}",
        stage, zoneState, passed ? "true" : "false", totalMs, entitiesCount, keepAlivesSent, speedResponsesSent,
        moveErrors, errorMessage);
    WriteStdoutLine(summary);

    if (options.reportPath.has_value())
    {
        std::string visitedMapsJson = "[";
        for (std::size_t i = 0; i < visitedMaps.size(); ++i)
        {
            if (i > 0)
            {
                visitedMapsJson += ", ";
            }
            visitedMapsJson += std::to_string(visitedMaps[i]);
        }
        visitedMapsJson += "]";

        const std::string json = std::format(
            "{{\n"
            "  \"build\": \"{}\",\n"
            "  \"netProbe\": true,\n"
            "  \"stage\": \"{}\",\n"
            "  \"zoneState\": \"{}\",\n"
            "  \"characterName\": \"{}\",\n"
            "  \"worldSerial\": {},\n"
            "  \"mapIndex\": {},\n"
            "  \"mapChanges\": {},\n"
            "  \"visitedMaps\": {},\n"
            "  \"bspCollisionLoadedCount\": {},\n"
            "  \"position\": [{:.2f}, {:.2f}, {:.2f}],\n"
            "  \"hp\": {}, \"maxHp\": {}, \"sp\": {}, \"maxSp\": {}, \"fp\": {}, \"maxFp\": {},\n"
            "  \"newPosAcked\": {},\n"
            "  \"fieldReplies\": {},\n"
            "  \"entitiesCount\": {},\n"
            "  \"peakEntitiesCount\": {},\n"
            "  \"keepAlivesSent\": {},\n"
            "  \"speedResponsesSent\": {},\n"
            "  \"moveErrors\": {},\n"
            "  \"lastMoveErrorCode\": {},\n"
            "  \"d3dScreenshotCaptured\": {},\n"
            "  \"d3dDebugErrors\": {},\n"
            "  \"d3dDebugWarnings\": {},\n"
            "  \"shapeRepliesReceived\": {},\n"
            "  \"botBench\": {{ \"ran\": {}, \"frames\": {}, \"avgFps\": {:.2f}, \"avgFrameMs\": {:.2f}, "
            "\"p95FrameMs\": {:.2f}, \"avgAnimMs\": {:.2f}, \"avgVisMs\": {:.2f}, \"avgSubmitMs\": {:.2f}, "
            "\"avgGpuMs\": {:.2f}, \"avgVisibleBots\": {:.1f}, \"avgDrawCalls\": {:.1f}, \"racesLoaded\": {}, "
            "\"modularPartsLoaded\": {}, \"combatPacketsReceived\": {}, \"vfxSpawned\": {}, "
            "\"vfxCulledByBudget\": {}, \"avgUiBuildMs\": {:.3f}, \"uiQuadsSubmitted\": {}, "
            "\"audioVoicesTriggered\": {}, \"audioVoicesCulled\": {}, \"invenItemsLoaded\": {}, "
            "\"questsLoaded\": {}, \"dalant\": {}, \"gold\": {}, \"adapter\": \"{}\", \"resizes\": {}, "
            "\"borderlessToggles\": {}, \"deviceRecreations\": {}, \"liveObjectsAtExit\": {}, "
            "\"startWorkingSetMb\": {:.2f}, \"endWorkingSetMb\": {:.2f}, \"startPrivateMb\": {:.2f}, "
            "\"endPrivateMb\": {:.2f}, \"handleDelta\": {} }},\n"
            "  \"elapsedMs\": {},\n"
            "  \"passed\": {},\n"
            "  \"error\": \"{}\"\n"
            "}}\n",
            JsonEscape(core::FormatBuildInfo()), JsonEscape(stage), JsonEscape(zoneState), JsonEscape(characterName),
            worldSerial, mapIndex, mapChanges, visitedMapsJson, bspCollisionLoadedCount, pos.x, pos.y, pos.z, hp, maxHp,
            sp, maxSp, fp, maxFp, newPosAcked ? "true" : "false", fieldReplies, entitiesCount, peakEntitiesCount,
            keepAlivesSent, speedResponsesSent, moveErrors, static_cast<unsigned>(lastMoveErrorCode),
            d3dScreenshotCaptured ? "true" : "false", d3dDebugErrors, d3dDebugWarnings, shapeRepliesReceived,
            botBench.ran ? "true" : "false", botBench.frames, botBench.avgFps, botBench.avgFrameMs,
            botBench.p95FrameMs, botBench.avgAnimMs, botBench.avgVisMs, botBench.avgSubmitMs, botBench.avgGpuMs,
            botBench.avgVisibleBots, botBench.avgDrawCalls, botBench.racesLoaded, botBench.modularPartsLoaded,
            botBench.combatPacketsReceived, botBench.vfxSpawned, botBench.vfxCulledByBudget, botBench.avgUiBuildMs,
            botBench.uiQuadsSubmitted, botBench.audioVoicesTriggered, botBench.audioVoicesCulled,
            botBench.invenItemsLoaded, botBench.questsLoaded, botBench.dalant, botBench.gold,
            JsonEscape(botBench.adapterName), botBench.resizes, botBench.borderlessToggles, botBench.deviceRecreations,
            botBench.liveObjectsAtExit, botBench.startWorkingSetMb, botBench.endWorkingSetMb, botBench.startPrivateMb,
            botBench.endPrivateMb, botBench.handleDelta, totalMs, passed ? "true" : "false", JsonEscape(errorMessage));
        if (const core::Result<void> written = WriteReport(*options.reportPath, json); !written)
        {
            log.Write(core::LogLevel::Error, "netprobe", written.GetError().message);
        }
    }
}

void RunNetProbeFieldHold(const AppOptions& options, core::Log& log, net::ZoneSession& session,
                          world::EntityStore& store, world::NetWorldSync& sync, const data::LoadedMapTable* mapTable,
                          const std::function<void(std::uint16_t)>& ensureMapCollisionLoaded,
                          const std::function<std::uint64_t()>& elapsedMs, std::uint32_t& peakEntitiesCount,
                          bool& d3dScreenshotCaptured, std::uint32_t& d3dDebugErrors, std::uint32_t& d3dDebugWarnings,
                          std::string& stage, std::string& zoneState, std::string& errorMessage, bool& passed)
{
    stage = "field_hold";
    const std::uint64_t holdStart = elapsedMs();
    std::uint32_t moveSeq = 1u;
    std::uint64_t nextSoakLogMs = 60000u;
    std::vector<net::ZoneEvent> events;

    const auto pumpForMs = [&](std::uint64_t durationMs) -> bool
    {
        const std::uint64_t untilMs = elapsedMs() + durationMs;
        while (elapsedMs() < untilMs && !session.IsRejected())
        {
            const std::uint64_t now = elapsedMs();
            const core::Result<void> tickRes = session.Tick(now);
            if (!tickRes)
            {
                errorMessage = tickRes.GetError().message;
                passed = false;
                return false;
            }
            events.clear();
            session.DrainEvents(events);
            if (!events.empty())
            {
                sync.ApplyEvents(events);
                ensureMapCollisionLoaded(sync.MapIndex());
                sync.RebuildSpatialGrid();
                peakEntitiesCount = std::max<std::uint32_t>(peakEntitiesCount, store.Count());
            }
            if (now - holdStart >= nextSoakLogMs)
            {
                log.Format(core::LogLevel::Info, "netprobe",
                           "soak progress: heldMs={} map={} entities={} peakEntities={} keepAlives={} "
                           "speedResp={} moveErrs={}",
                           now - holdStart, sync.MapIndex(), store.Count(), peakEntitiesCount,
                           session.KeepAlivesSent(), session.SpeedResponsesSent(), sync.MoveErrorCount());
                nextSoakLogMs += 60000u;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return !session.IsRejected();
    };

    const auto executeBspWalk = [&](float dx, float dz) -> bool
    {
        const core::Vec3 cur = sync.LocalPosition();
        const core::Vec3 stepPos = sync.StepLocalMove({cur.x + dx, cur.y, cur.z + dz});
        net::MoveRequest moveReq{};
        moveReq.moveType = 1;
        moveReq.cur = cur;
        moveReq.serial = moveSeq++;
        moveReq.tarX = static_cast<std::int16_t>(std::lround(stepPos.x));
        moveReq.tarZ = static_cast<std::int16_t>(std::lround(stepPos.z));
        moveReq.direct = 0;
        if (const auto r = session.SendMoveRequest(moveReq); !r)
        {
            errorMessage = r.GetError().message;
            passed = false;
            return false;
        }
        if (!pumpForMs(350u))
        {
            return false;
        }
        if (const auto r = session.SendRealMoveRequest({moveSeq++, stepPos}); !r)
        {
            errorMessage = r.GetError().message;
            passed = false;
            return false;
        }
        if (!pumpForMs(350u))
        {
            return false;
        }
        if (const auto r = session.SendPlayerStopRequest({moveSeq++, stepPos}); !r)
        {
            errorMessage = r.GetError().message;
            passed = false;
            return false;
        }
        log.Format(core::LogLevel::Info, "netprobe",
                   "BSP walk on map[{}]: ({:.1f},{:.1f},{:.1f}) -> ({:.1f},{:.1f},{:.1f})", sync.MapIndex(), cur.x,
                   cur.y, cur.z, stepPos.x, stepPos.y, stepPos.z);
        return pumpForMs(300u);
    };

    if (pumpForMs(400u) && executeBspWalk(5.0f, 0.0f) && options.assetsPath.has_value() && options.probeHoldMs >= 5000u)
    {
        (void)session.SendChatCheat("bot spawn all 6 20");
        (void)session.SendChatCheat("bot action start");
        if (pumpForMs(1200u) && options.screenshotPath.has_value() && mapTable &&
            sync.MapIndex() < mapTable->table.MapCount())
        {
            std::string mapSpec(mapTable->table.Map(sync.MapIndex()).bspPath);
            std::replace(mapSpec.begin(), mapSpec.end(), '\\', '/');
            if (mapSpec.size() >= 2 && mapSpec[0] == '.' && mapSpec[1] == '/')
            {
                mapSpec.erase(0, 2);
            }
            if (mapSpec.find('.') == std::string::npos)
            {
                mapSpec += ".bsp";
            }
            d3dScreenshotCaptured = CaptureLiveWorldScreenshot(options, log, mapSpec, store, sync.LocalPosition(),
                                                               d3dDebugErrors, d3dDebugWarnings);
        }
        (void)session.SendChatCheat("bot clear all");
        (void)pumpForMs(500u);

        for (int hop = 0; hop < 4 && session.VisitedMaps().size() < 3 && passed; ++hop)
        {
            const std::size_t prevVisitedCount = session.VisitedMaps().size();
            const std::uint16_t startMap = sync.MapIndex();
            const std::size_t portalLimit =
                (mapTable && startMap < mapTable->table.MapCount())
                    ? std::min<std::size_t>(28, mapTable->table.Map(startMap).portals.size())
                    : 28;
            bool enteredNewMap = false;
            for (std::size_t pIdx = 0; pIdx < portalLimit && passed; ++pIdx)
            {
                const std::uint32_t prevChanges = session.MapChanges();
                if (const auto pr = session.SendMovePortalRequest(static_cast<std::uint8_t>(pIdx)); !pr)
                {
                    break;
                }
                if (!pumpForMs(350u))
                {
                    break;
                }
                if (session.MapChanges() > prevChanges && session.VisitedMaps().size() > prevVisitedCount)
                {
                    enteredNewMap = true;
                    (void)pumpForMs(500u);
                    (void)executeBspWalk(4.0f, 0.0f);
                    break;
                }
            }
            if (!enteredNewMap)
            {
                break;
            }
        }
    }

    const std::uint64_t alreadyHeld = elapsedMs() - holdStart;
    if (passed && alreadyHeld < options.probeHoldMs)
    {
        (void)pumpForMs(options.probeHoldMs - alreadyHeld);
    }

    zoneState = net::ZoneSession::StateName(session.State());
    if (session.IsRejected())
    {
        passed = false;
        if (errorMessage.empty())
        {
            errorMessage =
                session.ErrorMessage().empty() ? "ZoneSession rejected during hold" : session.ErrorMessage();
        }
    }
    else if (passed)
    {
        stage = "field_hold_complete";
    }
}
} // namespace detail

bool LoadMapBspCollision(const std::filesystem::path& clientRoot, const data::MapTable& mapTable,
                         std::uint16_t mapIndex, world::BspCollision& outCollision, core::Log& log)
{
    if (mapIndex >= mapTable.MapCount())
    {
        log.Format(core::LogLevel::Warn, "netprobe", "mapIndex {} out of MapTable range ({})", mapIndex,
                   mapTable.MapCount());
        return false;
    }
    const data::MapEntry& entry = mapTable.Map(mapIndex);
    std::filesystem::path bspPath = detail::ResolveMapRelativePath(clientRoot, entry.bspPath);
    if (!bspPath.has_extension())
    {
        bspPath.replace_extension(".bsp");
    }
    if (!std::filesystem::exists(bspPath))
    {
        log.Format(core::LogLevel::Warn, "netprobe", "map '{}' ({}) bsp not found at '{}'", entry.code, mapIndex,
                   bspPath.string());
        return false;
    }
    auto bspFile = core::MappedFile::Open(bspPath);
    if (!bspFile)
    {
        log.Write(core::LogLevel::Warn, "netprobe", bspFile.GetError().message);
        return false;
    }
    auto bsp = assets::ParseBsp(bspFile.Value().Bytes());
    if (!bsp)
    {
        log.Write(core::LogLevel::Warn, "netprobe", bsp.GetError().message);
        return false;
    }

    std::optional<assets::EbpFile> ebp;
    std::filesystem::path ebpPath = bspPath;
    ebpPath.replace_extension(".ebp");
    if (std::filesystem::exists(ebpPath))
    {
        if (auto f = core::MappedFile::Open(ebpPath))
        {
            if (auto parsed = assets::ParseEbp(f.Value().Bytes()))
            {
                ebp = std::move(parsed).TakeValue();
            }
        }
    }

    std::optional<assets::R3mFile> r3m;
    std::filesystem::path r3mPath = bspPath;
    r3mPath.replace_extension(".r3m");
    if (std::filesystem::exists(r3mPath))
    {
        if (auto f = core::MappedFile::Open(r3mPath))
        {
            if (auto parsed = assets::ParseR3m(f.Value().Bytes()))
            {
                r3m = std::move(parsed).TakeValue();
            }
        }
    }

    const core::Result<void> built = outCollision.Build(bsp.Value(), ebp ? &(*ebp) : nullptr, r3m ? &(*r3m) : nullptr);
    if (!built)
    {
        log.Write(core::LogLevel::Warn, "netprobe", built.GetError().message);
        return false;
    }
    log.Format(core::LogLevel::Info, "netprobe", "loaded BspCollision for map[{}] '{}' ('{}'), portals={}", mapIndex,
               entry.code, entry.name, entry.portals.size());
    return true;
}
} // namespace synaptix::app
