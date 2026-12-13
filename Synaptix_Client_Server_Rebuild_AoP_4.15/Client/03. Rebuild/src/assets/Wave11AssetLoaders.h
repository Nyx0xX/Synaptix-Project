#pragma once

#include "assets/MapFiles.h"
#include "assets/MstMaterialParser.h"
#include "assets/Wave8AssetParity.h"
#include "core/Result.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// Wave 11 native RF Online 4.15 asset loaders grounded in Tier-1 IDA decompilation
// (see 03. Rebuild/docs/research/IDA_WAVE11_FINAL_SWEEP.md):
// - CPlanetZone PlanetWar sector .bsp/.ebp/.mst loader (sub_8FC4F0, RF_Online_415.bin.c:781352)
// - CPlanetLevel PlanetWar sky2/sky .r3e loader (sub_8FA610, RF_Online_415.bin.c:779780)
// - CTrap action-code -> secondary animation/effect table index resolver (sub_45C790, .c:181493)
// - CHEF/recall.ini whitespace-delimited triple parser (sub_755F70, .c:555222; sub_7560C0, .c:555260)
// - GradeEffect/*.mst 4-slot loader (sub_779E50, .c:570701; off_BBABEC[0..3], .asm:3495987)
namespace synaptix::assets
{
// ---------------------------------------------------------------------------
// 1. CPlanetZone PlanetWar Sector Loader (sub_8FC4F0, .c:781352)
// ---------------------------------------------------------------------------
struct PlanetZoneSectorBundle
{
    std::filesystem::path bspPath;
    std::filesystem::path ebpPath;
    std::filesystem::path texDir;
    BspFile bsp{};
    bool hasEbp = false;
    EbpFile ebp{};
    bool hasMainMaterial = false;
    MstMainFile mainMaterial{};
    std::vector<MstMaterialFile> materials;
};

// Loads a PlanetWar zone sector (`planetwar/<planetGroup>/<zoneName>/<sectorName>/<sectorName>.{bsp,ebp}` plus
// `planetwar/<planetGroup>/<zoneName>/tex/<mat>.mst` for material indices `[firstMatIndex..lastMatIndex]`).
// Matches native CPlanetZone::sub_8FC4F0 (RF_Online_415.bin.c:781352).
[[nodiscard]] core::Result<PlanetZoneSectorBundle> LoadPlanetZoneSector(
    const std::filesystem::path& assetRoot, std::string_view planetGroup, std::string_view zoneName,
    std::string_view sectorName, std::uint32_t firstMatIndex = 0u,
    std::uint32_t lastMatIndex = (std::numeric_limits<std::uint32_t>::max)());

// ---------------------------------------------------------------------------
// 2. CPlanetLevel PlanetWar Sky Loader (sub_8FA610, .c:779780)
// ---------------------------------------------------------------------------
struct PlanetSkyPaths
{
    std::filesystem::path sky2Path; // PlanetWar/<planet>/sky2/<planet>sky2.r3e (primary)
    std::filesystem::path skyPath;  // PlanetWar/<planet>/sky/<planet>sky.r3e (fallback)
};

struct PlanetSkyBundle
{
    bool found = false;
    bool usesSky2 = false; // Matches native sub_899830(1) vs sub_899830(0)
    std::filesystem::path loadedPath;
    R3eFile skyEntity{};
};

[[nodiscard]] PlanetSkyPaths ResolvePlanetSkyPaths(const std::filesystem::path& assetRoot,
                                                   std::string_view planetName);

// Loads PlanetWar sky entity with exact native sky2 -> sky fallback priority (sub_8FA610, .c:779780).
// Returns an empty bundle (`found == false`) cleanly when neither sky file exists on disk.
[[nodiscard]] core::Result<PlanetSkyBundle> LoadPlanetLevelSky(const std::filesystem::path& assetRoot,
                                                               std::string_view planetName);

// ---------------------------------------------------------------------------
// 3. CTrap Secondary Animation/Effect Index Resolver (sub_45C790, .c:181493)
// ---------------------------------------------------------------------------
// Maps CTrap action IDs (0x10000000..0x90000006) to secondary animation/effect table indices 0..10, or -1 if unmapped.
// Matches native CTrap::sub_45C790 (RF_Online_415.bin.c:181493).
[[nodiscard]] std::int32_t ResolveTrapActionAnimSlot(std::uint32_t actionCode) noexcept;

// Composes CTrap animation/effect lookup key matching native sub_45C8A0 (.c:181545) & sub_45C900 (.c:181558).
[[nodiscard]] constexpr std::uint32_t ComposeTrapAnimKey(std::uint32_t trapModelKey, std::uint32_t slot,
                                                         std::uint8_t variant = 0u) noexcept
{
    return (trapModelKey << 8u) | ((slot & 0x0Fu) << 4u) | static_cast<std::uint32_t>(variant & 0x0Fu);
}

// ---------------------------------------------------------------------------
// 4. CHEF/recall.ini Parser (sub_755F70, .c:555222; sub_7560C0, .c:555260)
// ---------------------------------------------------------------------------
inline constexpr std::size_t kRecallMaxTypes = 8u;     // Native sub_7560C0: a2 < 8
inline constexpr std::size_t kRecallMaxLevels = 82u;   // Native sub_7560C0: a3 < 0x52
inline constexpr std::size_t kRecallMaxPathLen = 255u; // Native sub_7560C0: strlen(Src) < 256

struct RecallIniEntry
{
    std::uint32_t index = 0; // Animus type index [0..7]
    std::uint32_t param = 0; // Level threshold [0..81]
    std::string effectPath;  // Relative .EFF path
};

struct RecallEffectTable
{
    std::vector<RecallIniEntry> entries;
    std::array<std::array<std::string, kRecallMaxLevels>, kRecallMaxTypes> slots{};

    [[nodiscard]] std::string_view Find(std::uint32_t index, std::uint32_t param) const noexcept
    {
        if (index >= kRecallMaxTypes || param >= kRecallMaxLevels)
        {
            return {};
        }
        return slots[index][param];
    }
};

// Parses whitespace-delimited `{index, param, effectPath}` triples matching native sub_755F70 (.c:555222)
// and first-entry-wins 8x82 slot insertion matching sub_7560C0 (.c:555260).
[[nodiscard]] core::Result<RecallEffectTable> ParseRecallIni(std::span<const std::uint8_t> bytes);

// Loads `<assetRoot>/Chef/recall.ini` matching native sub_755F70 (.c:555222).
[[nodiscard]] core::Result<RecallEffectTable> LoadRecallIni(const std::filesystem::path& assetRoot);

// ---------------------------------------------------------------------------
// 5. GradeEffect/*.mst 4-Slot Loader (sub_779E50, .c:570701; off_BBABEC[0..3])
// ---------------------------------------------------------------------------
inline constexpr std::size_t kGradeEffectCount = 4u;

// Exact native off_BBABEC[0..3] slot order verified in RF_Online_415.bin.asm:3495987..3495990:
// [0]=Bgrade.mst, [1]=Agrade.mst, [2]=Cgrade.mst, [3]=Dgrade.mst.
inline constexpr std::array<std::string_view, kGradeEffectCount> kGradeEffectRelativePaths{
    "Chef/GradeEffect/Bgrade.mst",
    "Chef/GradeEffect/Agrade.mst",
    "Chef/GradeEffect/Cgrade.mst",
    "Chef/GradeEffect/Dgrade.mst",
};

struct GradeEffectMaterialSlot
{
    bool loaded = false;
    std::filesystem::path filePath;
    std::vector<EffectEntityMaterialLayer> layers;
};

struct GradeEffectMaterialSet
{
    std::array<GradeEffectMaterialSlot, kGradeEffectCount> slots{};
    std::size_t loadedCount = 0;
};

// Loads the 4 native GradeEffect .mst scripts in exact off_BBABEC[0..3] order via sub_778E10 parser.
// Matches native sub_779E50 (RF_Online_415.bin.c:570701).
[[nodiscard]] core::Result<GradeEffectMaterialSet> LoadGradeEffectMaterials(const std::filesystem::path& assetRoot);
} // namespace synaptix::assets
