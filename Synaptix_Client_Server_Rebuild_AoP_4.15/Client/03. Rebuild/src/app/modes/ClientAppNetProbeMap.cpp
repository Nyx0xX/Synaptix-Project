#include "app/modes/ClientAppInternal.h"

#include "app/RuntimeHardening.h"
#include "audio/AudioEngine.h"
#include "render/AssetPreviewScene.h"
#include "render/ModularCharacterRenderer.h"
#include "render/UiQuadRenderer.h"
#include "ui/UiSystem.h"

#include <algorithm>
#include <filesystem>

namespace synaptix::app::detail
{
ResolvedNetProbeMapPaths ResolveNetProbeMapPathsFromEntry(const std::filesystem::path& clientRoot,
                                                                 std::string_view mapCode, std::string_view rawBspPath,
                                                                 std::string_view minimapSprite)
{
    ResolvedNetProbeMapPaths out{};
    out.mapCode = std::string(mapCode);
    out.minimapSprite = std::string(minimapSprite);

    std::error_code ec;
    std::filesystem::path candidate = ResolveMapRelativePath(clientRoot, rawBspPath);
    if (!candidate.empty() && !candidate.has_extension())
    {
        candidate.replace_extension(".bsp");
    }
    if (!std::filesystem::is_regular_file(candidate, ec) && !mapCode.empty())
    {
        const std::filesystem::path byCode =
            clientRoot / "Map" / std::filesystem::path(mapCode) / (std::string(mapCode) + ".bsp");
        if (std::filesystem::is_regular_file(byCode, ec))
        {
            candidate = byCode;
        }
    }
    out.bspPath = candidate;
    out.valid = std::filesystem::is_regular_file(out.bspPath, ec);
    return out;
}

ResolvedNetProbeMapPaths ResolveNetProbeMapPaths(const std::filesystem::path& clientRoot,
                                                 const data::MapTable& mapTable, std::uint16_t mapIndex)
{
    const data::MapEntry* entry = mapTable.FindMapByIndex(mapIndex);
    if (entry == nullptr && mapIndex < mapTable.MapCount())
    {
        entry = &mapTable.Map(mapIndex);
    }
    if (entry == nullptr)
    {
        return ResolvedNetProbeMapPaths{};
    }
    return ResolveNetProbeMapPathsFromEntry(clientRoot, entry->code, entry->bspPath, entry->minimapSprite);
}

bool LoadNetProbeRenderMap(const std::filesystem::path& clientRoot, const data::MapTable& mapTable,
                           std::uint16_t mapIndex, render::AssetPreviewScene& mapScene,
                           render::UiQuadRenderer& uiRenderer, core::Log& log)
{
    const ResolvedNetProbeMapPaths resolved = ResolveNetProbeMapPaths(clientRoot, mapTable, mapIndex);
    bool loadedRealMap = false;
    if (resolved.valid)
    {
        const core::Result<void> res = mapScene.LoadMap(clientRoot, resolved.bspPath.string());
        if (res)
        {
            loadedRealMap = true;
            const render::PreviewSceneStats st = mapScene.Stats();
            log.Format(core::LogLevel::Info, "netprobe",
                       "loaded 3D map[{}] '{}' from '{}' (verts={} ebpProps={} skyVerts={} fog={})", mapIndex,
                       resolved.mapCode, resolved.bspPath.string(), st.mapVertices, st.ebpPropsLoaded,
                       st.skyboxVertices, st.hasFog ? 1 : 0);
        }
        else
        {
            log.Format(core::LogLevel::Warn, "netprobe", "LoadMap failed for map[{}] '{}': {}", mapIndex,
                       resolved.bspPath.string(), res.GetError().message);
        }
    }
    else
    {
        log.Format(core::LogLevel::Warn, "netprobe",
                   "map[{}] '{}' .bsp missing at '{}'; falling back to synthetic scene", mapIndex,
                   resolved.mapCode, resolved.bspPath.string());
    }

    if (!resolved.minimapSprite.empty())
    {
        (void)uiRenderer.LoadMinimapRadarForMap(clientRoot, resolved.minimapSprite);
    }
    if (!uiRenderer.HasMinimapRadar())
    {
        (void)uiRenderer.LoadMinimapRadarForMap(clientRoot, "Cor_Field.spr");
    }
    (void)mapScene.Initialize();
    return loadedRealMap;
}

void PopulateNetProbeDebugOverlayStats(const std::vector<double>& frameMsSamples,
                                       const render::ModularCharacterRenderer& charRenderer,
                                       const world::EntityStore& store, const audio::AudioEngine& audio,
                                       ui::HudSnapshot& outSnap)
{
    float avgMs = 0.0f;
    float p95Ms = 0.0f;
    if (!frameMsSamples.empty())
    {
        double sum = 0.0;
        const std::size_t start = (frameMsSamples.size() > 64u) ? (frameMsSamples.size() - 64u) : 0u;
        const std::size_t count = frameMsSamples.size() - start;
        std::vector<double> window(frameMsSamples.begin() + static_cast<std::ptrdiff_t>(start), frameMsSamples.end());
        for (const double v : window)
        {
            sum += v;
        }
        avgMs = static_cast<float>(sum / static_cast<double>(count));
        std::sort(window.begin(), window.end());
        const std::size_t p95Idx = (std::min)(window.size() - 1u, (window.size() * 95u) / 100u);
        p95Ms = static_cast<float>(window[p95Idx]);
    }

    const ProcessMemoryStats mem = CaptureProcessMemoryStats();
    outSnap.debugStats.avgFrameMs = avgMs;
    outSnap.debugStats.p95FrameMs = p95Ms;
    outSnap.debugStats.drawCalls = charRenderer.Stats().instancedDrawCalls;
    outSnap.debugStats.entities = store.Count();
    outSnap.debugStats.workingSetMb = static_cast<float>(static_cast<double>(mem.workingSetBytes) / (1024.0 * 1024.0));
    outSnap.debugStats.audioVoices = audio.Stats().activeVoices;
}
} // namespace synaptix::app::detail
