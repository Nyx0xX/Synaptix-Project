#include "assets/Wave11AssetLoaders.h"

#include "core/File.h"

#include <algorithm>
#include <cstdlib>
#include <format>

namespace synaptix::assets
{
// Native CPlanetZone::sub_8FC4F0 (RF_Online_415.bin.c:781352):
// Loads `planetwar/<planetGroup>/<zoneName>/<sectorName>/<sectorName>.bsp`, optional `.ebp`,
// and `planetwar/<planetGroup>/<zoneName>/tex/<material>.mst` over the requested material index slice.
core::Result<PlanetZoneSectorBundle> LoadPlanetZoneSector(const std::filesystem::path& assetRoot,
                                                          std::string_view planetGroup, std::string_view zoneName,
                                                          std::string_view sectorName, std::uint32_t firstMatIndex,
                                                          std::uint32_t lastMatIndex)
{
    if (planetGroup.empty() || zoneName.empty() || sectorName.empty())
    {
        return core::MakeError("PlanetZone: planetGroup, zoneName, and sectorName must be non-empty");
    }

    const std::filesystem::path zoneDir = assetRoot / "planetwar" / std::string(planetGroup) / std::string(zoneName);
    const std::filesystem::path sectorDir = zoneDir / std::string(sectorName);

    PlanetZoneSectorBundle bundle{};
    bundle.bspPath = sectorDir / (std::string(sectorName) + ".bsp");
    bundle.ebpPath = sectorDir / (std::string(sectorName) + ".ebp");
    bundle.texDir = zoneDir / "tex";

    const auto bspBytes = core::ReadFile(bundle.bspPath);
    if (!bspBytes)
    {
        return core::MakeError(
            std::format("PlanetZone: failed to read BSP '{}': {}", bundle.bspPath.generic_string(),
                        bspBytes.GetError().message));
    }
    auto parsedBsp = ParseBsp(bspBytes.Value());
    if (!parsedBsp)
    {
        return parsedBsp.GetError();
    }
    bundle.bsp = std::move(parsedBsp).TakeValue();

    std::error_code ec;
    if (std::filesystem::is_regular_file(bundle.ebpPath, ec) && !ec)
    {
        const auto ebpBytes = core::ReadFile(bundle.ebpPath);
        if (!ebpBytes)
        {
            return ebpBytes.GetError();
        }
        auto parsedEbp = ParseEbp(ebpBytes.Value());
        if (!parsedEbp)
        {
            return parsedEbp.GetError();
        }
        bundle.ebp = std::move(parsedEbp).TakeValue();
        bundle.hasEbp = true;
    }

    const std::filesystem::path mainMstPath = bundle.texDir / "MainMaterial.mst";
    if (std::filesystem::is_regular_file(mainMstPath, ec) && !ec)
    {
        const auto mainBytes = core::ReadFile(mainMstPath);
        if (!mainBytes)
        {
            return mainBytes.GetError();
        }
        auto parsedMain = ParseMainMaterialMst(mainBytes.Value());
        if (!parsedMain)
        {
            return parsedMain.GetError();
        }
        bundle.mainMaterial = std::move(parsedMain).TakeValue();
        bundle.hasMainMaterial = true;

        const std::size_t matCount = bundle.mainMaterial.materials.size();
        if (matCount > 0u && firstMatIndex < matCount)
        {
            const std::size_t endIdx = (std::min)(static_cast<std::size_t>(lastMatIndex), matCount - 1u);
            bundle.materials.reserve(endIdx - firstMatIndex + 1u);
            for (std::size_t i = firstMatIndex; i <= endIdx; ++i)
            {
                const std::string& matName = bundle.mainMaterial.materials[i].name;
                const std::filesystem::path mstPath = bundle.texDir / (matName + ".mst");
                if (!std::filesystem::is_regular_file(mstPath, ec) || ec)
                {
                    continue;
                }
                const auto mstBytes = core::ReadFile(mstPath);
                if (!mstBytes)
                {
                    return mstBytes.GetError();
                }
                auto parsedMat = ParseMaterialMst(mstBytes.Value());
                if (!parsedMat)
                {
                    return parsedMat.GetError();
                }
                bundle.materials.push_back(std::move(parsedMat).TakeValue());
            }
        }
    }

    return bundle;
}

PlanetSkyPaths ResolvePlanetSkyPaths(const std::filesystem::path& assetRoot, std::string_view planetName)
{
    const std::filesystem::path planetDir = assetRoot / "PlanetWar" / std::string(planetName);
    PlanetSkyPaths paths{};
    paths.sky2Path = planetDir / "sky2" / (std::string(planetName) + "sky2.r3e");
    paths.skyPath = planetDir / "sky" / (std::string(planetName) + "sky.r3e");
    return paths;
}

// Native CPlanetLevel::sub_8FA610 (RF_Online_415.bin.c:779780):
// Probes `PlanetWar/<planet>/sky2/<planet>sky2.r3e` first (enabling sky2 flag), then falls back to
// `PlanetWar/<planet>/sky/<planet>sky.r3e`.
core::Result<PlanetSkyBundle> LoadPlanetLevelSky(const std::filesystem::path& assetRoot, std::string_view planetName)
{
    if (planetName.empty())
    {
        return core::MakeError("PlanetSky: planetName must be non-empty");
    }

    const PlanetSkyPaths paths = ResolvePlanetSkyPaths(assetRoot, planetName);
    PlanetSkyBundle bundle{};
    std::error_code ec;

    if (std::filesystem::is_regular_file(paths.sky2Path, ec) && !ec)
    {
        bundle.usesSky2 = true;
        bundle.loadedPath = paths.sky2Path;
    }
    else if (std::filesystem::is_regular_file(paths.skyPath, ec) && !ec)
    {
        bundle.usesSky2 = false;
        bundle.loadedPath = paths.skyPath;
    }
    else
    {
        return bundle; // Neither sky file exists on disk (native LABEL_6 clean return)
    }

    const auto r3eBytes = core::ReadFile(bundle.loadedPath);
    if (!r3eBytes)
    {
        return r3eBytes.GetError();
    }
    auto parsed = ParseR3e(r3eBytes.Value());
    if (!parsed)
    {
        return parsed.GetError();
    }
    bundle.skyEntity = std::move(parsed).TakeValue();
    bundle.found = true;
    return bundle;
}

// Native CTrap::sub_45C790 (RF_Online_415.bin.c:181493):
// Maps CTrap action IDs to secondary animation/effect table indices 0..10 (or -1 when unmapped).
std::int32_t ResolveTrapActionAnimSlot(std::uint32_t actionCode) noexcept
{
    switch (actionCode)
    {
    case 0x80000000u:
        return 0;
    case 0x50000000u:
        return 1;
    case 0x50000001u:
        return 2;
    case 0x90000005u:
        return 3;
    case 0x90000006u:
        return 4;
    case 0x10000000u:
        return 5;
    case 0x10000001u:
        return 6;
    case 0x10000002u:
        return 7;
    case 0x20000001u:
        return 8;
    case 0x30000001u:
    case 0x30000002u:
        return 9;
    case 0x60000001u:
        return 10;
    default:
        return -1;
    }
}

namespace
{
bool ReadNextWhitespaceToken(std::string_view text, std::size_t& cursor, std::string_view& outToken) noexcept
{
    while (cursor < text.size())
    {
        const unsigned char ch = static_cast<unsigned char>(text[cursor]);
        if (ch > static_cast<unsigned char>(' '))
        {
            break;
        }
        ++cursor;
    }
    if (cursor >= text.size())
    {
        return false;
    }
    const std::size_t start = cursor;
    while (cursor < text.size())
    {
        const unsigned char ch = static_cast<unsigned char>(text[cursor]);
        if (ch <= static_cast<unsigned char>(' '))
        {
            break;
        }
        ++cursor;
    }
    outToken = text.substr(start, cursor - start);
    return true;
}

std::int32_t ParseNativeAtol(std::string_view token) noexcept
{
    char buf[64]{};
    const std::size_t n = (std::min)(token.size(), sizeof(buf) - 1u);
    for (std::size_t i = 0; i < n; ++i)
    {
        buf[i] = token[i];
    }
    return static_cast<std::int32_t>(std::strtol(buf, nullptr, 10));
}
} // namespace

// Native CHEF/recall.ini parser (sub_755F70, RF_Online_415.bin.c:555222; slot insertion sub_7560C0, .c:555260):
// Streams whitespace-delimited `{index, param, effectPath}` triples into an 8x82 first-entry-wins table.
core::Result<RecallEffectTable> ParseRecallIni(std::span<const std::uint8_t> bytes)
{
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    RecallEffectTable table{};
    std::size_t cursor = 0;
    std::string_view tokIndex;
    std::string_view tokParam;
    std::string_view tokPath;

    while (ReadNextWhitespaceToken(text, cursor, tokIndex))
    {
        if (!ReadNextWhitespaceToken(text, cursor, tokParam))
        {
            break;
        }
        if (!ReadNextWhitespaceToken(text, cursor, tokPath))
        {
            break;
        }

        const std::uint32_t index = static_cast<std::uint32_t>(ParseNativeAtol(tokIndex));
        const std::uint32_t param = static_cast<std::uint32_t>(ParseNativeAtol(tokParam));

        // Matches sub_7560C0 (.c:555265): a2 < 8 && a3 < 0x52 && !slot && strlen(Src) < 256.
        if (index < kRecallMaxTypes && param < kRecallMaxLevels && table.slots[index][param].empty() &&
            tokPath.size() <= kRecallMaxPathLen)
        {
            std::string pathStr(tokPath);
            table.slots[index][param] = pathStr;
            table.entries.push_back(RecallIniEntry{index, param, std::move(pathStr)});
        }
    }

    return table;
}

core::Result<RecallEffectTable> LoadRecallIni(const std::filesystem::path& assetRoot)
{
    const std::filesystem::path iniPath = assetRoot / "Chef" / "recall.ini";
    const auto bytes = core::ReadFile(iniPath);
    if (!bytes)
    {
        return core::MakeError(
            std::format("RecallIni: failed to read '{}': {}", iniPath.generic_string(), bytes.GetError().message));
    }
    return ParseRecallIni(bytes.Value());
}
} // namespace synaptix::assets
