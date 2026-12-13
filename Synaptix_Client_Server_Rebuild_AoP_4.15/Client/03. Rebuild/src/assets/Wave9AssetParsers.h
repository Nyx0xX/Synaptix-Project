#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Wave 9 native RF Online 4.15 asset parsers grounded in Tier-1 IDA decompilation
// (see 03. Rebuild/docs/research/IDA_WAVE9_LARGE_SWEEP.md):
// - UTF-16/UTF-8/ASCII script token lexer with BOM check, // comments, quoted strings, numbers (sub_78D160)
// - CPlanetLevel .ASE *GEOMOBJECT mesh parser with native (A, C, B) LH winding (sub_8F8A50)
// - Effect/camera control script parser (%fov, %change_rgb, %max_cam_dist, %time, %real_time, %floor_dist, sub_7750A0)
// - 6-float vertex attribute pair deduplication & index remapping (sub_907270)
// - PlanetWar sector asset path resolver (sub_8FC6D0)
namespace synaptix::assets
{
// ---------------------------------------------------------------------------
// 1. UTF-16/ASCII Script Token Lexer (sub_78D160, RF_Online_415.bin.c:578830)
// ---------------------------------------------------------------------------
enum class ScriptTokenKind : std::uint8_t
{
    Identifier = 0,
    QuotedString = 1,
    Integer = 2,
    Float = 3,
};

struct ScriptToken
{
    ScriptTokenKind kind = ScriptTokenKind::Identifier;
    std::string text;
    std::int64_t intValue = 0;
    double floatValue = 0.0;
    std::uint32_t line = 1;
    std::uint32_t column = 1;
};

struct LexedScript
{
    bool hadUtf16LeBom = false;
    bool hadUtf16BeBom = false;
    bool hadUtf8Bom = false;
    std::vector<ScriptToken> tokens;
};

// Tokenizes UTF-16 LE/BE or UTF-8/ASCII script buffers (matching native sub_78D160: BOM detection, // line comments,
// "..." quoted strings, decimal/hex/float numbers, comma/whitespace delimited identifiers, and 1-based line/col).
[[nodiscard]] core::Result<LexedScript> LexScriptTokens(std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------------------
// 2. CPlanetLevel .ASE *GEOMOBJECT Mesh Parser (sub_8F8A50, .c:778039)
// ---------------------------------------------------------------------------
struct AseGeomObject
{
    std::string nodeName;
    core::Vec3 tmPos{};
    std::vector<core::Vec3> vertices;
    std::vector<std::uint16_t> indices; // Native D3D LH winding: (A, C, B) per sub_8F8A50
    std::vector<std::array<float, 2>> tverts;
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
};

struct AseMeshFile
{
    std::vector<AseGeomObject> objects;
};

[[nodiscard]] core::Result<AseMeshFile> ParsePlanetAseMesh(std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------------------
// 3. Effect/Camera Control Script Parser (sub_7750A0, .c:569391)
// ---------------------------------------------------------------------------
struct EffectCameraControlScript
{
    float fov = 0.0f;
    bool hasFov = false;
    std::array<float, 3> changeRgb{1.0f, 1.0f, 1.0f};
    bool hasChangeRgb = false;
    float maxCamDist = 0.0f;
    bool hasMaxCamDist = false;
    float time = 0.0f;
    bool hasTime = false;
    float realTime = 0.0f;
    bool hasRealTime = false;
    float floorDist = 0.0f;
    bool hasFloorDist = false;
};

[[nodiscard]] core::Result<EffectCameraControlScript> ParseEffectCameraControlScript(
    std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------------------
// 4. 6-Float Vertex Pair Deduplication & Remapping (sub_907270, .c:788825)
// ---------------------------------------------------------------------------
struct VertexPair6F
{
    std::array<float, 6> values{};
};

struct DeduplicatedVertexPairs
{
    std::vector<VertexPair6F> uniqueVertices;
    std::vector<std::uint32_t> remappedIndices;
};

[[nodiscard]] DeduplicatedVertexPairs DeduplicateVertexPairs6F(std::span<const VertexPair6F> rawVertices,
                                                               float epsilon = 1e-5f);

// ---------------------------------------------------------------------------
// 5. PlanetWar Sector Path Resolver (sub_8FC6D0, .c:781446)
// ---------------------------------------------------------------------------
struct PlanetSectorPaths
{
    std::filesystem::path bspPath;
    std::filesystem::path asePath;
    std::filesystem::path mainMaterialMstPath;
};

[[nodiscard]] PlanetSectorPaths ResolvePlanetSectorPaths(const std::filesystem::path& assetRoot,
                                                         std::string_view planetGroup, std::string_view zoneName,
                                                         std::string_view sectorName);
} // namespace synaptix::assets
