#pragma once

#include "app/CommandLine.h"
#include "core/Log.h"
#include "core/MathTypes.h"
#include "core/Result.h"
#include "data/MapTable.h"
#include "net/DefaultSet.h"
#include "net/ZoneSession.h"
#include "render/RenderDevice.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::audio
{
class AudioEngine;
}
namespace synaptix::render
{
class AssetPreviewScene;
class ModularCharacterRenderer;
class UiQuadRenderer;
}
namespace synaptix::ui
{
struct HudSnapshot;
}

namespace synaptix::app::detail
{
inline constexpr std::uint32_t kDefaultSelfTestFrames = 600;
inline constexpr std::uint32_t kMinimizedLoops = 10;

enum class StepKind
{
    ClientSize,
    Borderless,
    Scale,
    DeviceLost,
    Minimize,
    Restore,
    Screenshot
};

struct ScriptStep
{
    std::uint32_t frame = 0;
    StepKind kind = StepKind::ClientSize;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double value = 0.0;
};

struct RunStats
{
    std::uint32_t loops = 0;
    std::uint32_t framesPresented = 0;
    std::uint32_t resizes = 0;
    std::uint32_t recreations = 0;
    std::uint32_t expectedRecreations = 0;
    std::uint32_t stepsExecuted = 0;
    std::uint32_t stepsPlanned = 0;
    render::DebugMessageCounts debug;
    std::uint32_t liveObjectsAtExit = 0;
    std::uint64_t visibleSum = 0;
    std::uint32_t visibleFrames = 0;
    double gpuSum = 0.0;
    double gpuMax = 0.0;
    std::uint32_t gpuSamples = 0;
    double loopSeconds = 0.0;
    bool fatal = false;
    std::vector<std::string> failures;
};

struct BotBenchMetrics
{
    bool ran = false;
    std::uint32_t frames = 0;
    double avgFps = 0.0;
    double avgFrameMs = 0.0;
    double p95FrameMs = 0.0;
    double avgAnimMs = 0.0;
    double avgVisMs = 0.0;
    double avgSubmitMs = 0.0;
    double avgGpuMs = 0.0;
    double avgVisibleBots = 0.0;
    double avgDrawCalls = 0.0;
    std::uint32_t racesLoaded = 0;
    std::uint32_t modularPartsLoaded = 0;
    std::uint64_t combatPacketsReceived = 0;
    std::uint64_t vfxSpawned = 0;
    std::uint64_t vfxCulledByBudget = 0;
    double avgUiBuildMs = 0.0;
    std::uint64_t uiQuadsSubmitted = 0;
    std::uint64_t audioVoicesTriggered = 0;
    std::uint64_t audioVoicesCulled = 0;
    std::uint32_t invenItemsLoaded = 0;
    std::uint32_t questsLoaded = 0;
    std::uint64_t dalant = 0;
    std::uint64_t gold = 0;
    std::string adapterName;
    std::uint32_t resizes = 0;
    std::uint32_t borderlessToggles = 0;
    std::uint32_t deviceRecreations = 0;
    std::uint32_t liveObjectsAtExit = 0;
    double startWorkingSetMb = 0.0;
    double endWorkingSetMb = 0.0;
    double startPrivateMb = 0.0;
    double endPrivateMb = 0.0;
    std::int32_t handleDelta = 0;
};

struct NetProbeReportData
{
    std::string stage;
    std::string zoneState;
    std::string characterName;
    std::uint32_t worldSerial = 0;
    std::uint16_t mapIndex = 0;
    std::uint32_t mapChanges = 0;
    std::vector<std::uint16_t> visitedMaps;
    std::uint32_t bspCollisionLoadedCount = 0;
    core::Vec3 pos{};
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t sp = 0;
    std::uint32_t maxSp = 0;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 0;
    bool newPosAcked = false;
    std::uint32_t fieldReplies = 0;
    std::uint32_t entitiesCount = 0;
    std::uint32_t peakEntitiesCount = 0;
    std::uint64_t keepAlivesSent = 0;
    std::uint64_t speedResponsesSent = 0;
    std::uint32_t moveErrors = 0;
    std::uint8_t lastMoveErrorCode = 0;
    bool d3dScreenshotCaptured = false;
    std::uint32_t d3dDebugErrors = 0;
    std::uint32_t d3dDebugWarnings = 0;
    std::uint32_t shapeRepliesReceived = 0;
    BotBenchMetrics botBench{};
    std::uint64_t totalMs = 0;
    bool passed = false;
    std::string errorMessage;
};

[[nodiscard]] std::filesystem::path ExecutableDirectory();
[[nodiscard]] std::string JsonEscape(std::string_view text);
[[nodiscard]] core::Result<void> WriteReport(const std::filesystem::path& path, const std::string& json);
void WriteStdoutLine(std::string_view text);
[[nodiscard]] std::filesystem::path ResolveMapRelativePath(const std::filesystem::path& clientRoot,
                                                           std::string_view rawPath);
[[nodiscard]] std::vector<ScriptStep> BuildSelfTestScript(std::uint32_t total, bool withScreenshot);
void Accumulate(render::DebugMessageCounts& total, const render::DebugMessageCounts& add);
void ApplyLauncherConfigAndDefaultSet(AppOptions& effective, core::Log& log);
[[nodiscard]] bool AcquireNetProbeHandoff(const AppOptions& options, core::Log& log,
                                          const std::function<std::uint64_t()>& elapsedMs,
                                          net::DefaultSetData& outHandoff, std::string& ioStage, std::string& ioError);
void WriteNetProbeReport(const AppOptions& options, core::Log& log, const NetProbeReportData& data);

[[nodiscard]] bool CaptureLiveWorldScreenshot(const AppOptions& options, core::Log& log, const std::string& mapSpec,
                                              const world::EntityStore& store, const core::Vec3& localPos,
                                              std::uint32_t& outDebugErrors, std::uint32_t& outDebugWarnings);
[[nodiscard]] int RunNetProbe(const AppOptions& options, core::Log& log);
void RunNetProbeFieldHold(const AppOptions& options, core::Log& log, net::ZoneSession& session,
                          world::EntityStore& store, world::NetWorldSync& sync, const data::LoadedMapTable* mapTable,
                          const std::function<void(std::uint16_t)>& ensureMapCollisionLoaded,
                          const std::function<std::uint64_t()>& elapsedMs, std::uint32_t& peakEntitiesCount,
                          bool& d3dScreenshotCaptured, std::uint32_t& d3dDebugErrors, std::uint32_t& d3dDebugWarnings,
                          std::string& stage, std::string& zoneState, std::string& errorMessage, bool& passed);
[[nodiscard]] int RunSelfTestAndPreviewLoop(const AppOptions& options, const AppOptions& effective, core::Log& log);

struct ResolvedNetProbeMapPaths
{
    bool valid = false;
    std::string mapCode;
    std::filesystem::path bspPath;
    std::string minimapSprite;
};
[[nodiscard]] ResolvedNetProbeMapPaths ResolveNetProbeMapPathsFromEntry(const std::filesystem::path& clientRoot,
                                                                          std::string_view mapCode,
                                                                          std::string_view rawBspPath,
                                                                          std::string_view minimapSprite);
[[nodiscard]] ResolvedNetProbeMapPaths ResolveNetProbeMapPaths(const std::filesystem::path& clientRoot,
                                                                 const data::MapTable& mapTable,
                                                                 std::uint16_t mapIndex);
bool LoadNetProbeRenderMap(const std::filesystem::path& clientRoot, const data::MapTable& mapTable,
                           std::uint16_t mapIndex, render::AssetPreviewScene& mapScene,
                           render::UiQuadRenderer& uiRenderer, core::Log& log);
void PopulateNetProbeDebugOverlayStats(const std::vector<double>& frameMsSamples,
                                       const render::ModularCharacterRenderer& charRenderer,
                                       const world::EntityStore& store, const audio::AudioEngine& audio,
                                       ui::HudSnapshot& outSnap);
} // namespace synaptix::app::detail
