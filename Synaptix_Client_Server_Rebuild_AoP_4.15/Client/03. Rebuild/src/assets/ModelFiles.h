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

// Skeletal model formats. Values are kept exactly as stored: no axis swaps, UV flips, matrix transposes or sign
// changes (Direct3D conventions are decided by the visual check, not here). Provenance per format below; a
// whole-install test walks every shipped file (tests/assets/AssetInstallTests.cpp).
namespace synaptix::assets
{
inline constexpr std::size_t kObjectRecordBytes = 693;
inline constexpr std::size_t kLegacyVertexBytes = 28;
inline constexpr std::size_t kLegacyFaceBytes = 88;
inline constexpr std::size_t kCompactWeightBytes = 40;
inline constexpr std::size_t kExpandedWeightBytes = 424;
inline constexpr std::size_t kMesh08VertexBytes = 64;
inline constexpr std::size_t kMesh08GroupBytes = 404;

// The 693-byte record that starts every .bn bone and .msh object (decoder 9246E0, RF_Online_415.bin.c:810179-810365).
struct ObjectRecord
{
    std::string name; // @0 char[100]
    std::string parentName; // @100 char[100], "NULL" = none
    std::array<float, 16> worldMatrix{}; // @200
    std::array<float, 16> localMatrix{}; // @264
    std::array<float, 16> thirdMatrix{}; // @328
    std::uint16_t vertexCount = 0; // @392
    std::uint16_t triangleCount = 0; // @394
    std::uint16_t weightCount = 0; // @396
    std::string texturePath; // @398 char[100]
    std::string effectPath; // @498 char[100]
    core::Vec3 boundsMax{}; // @598
    core::Vec3 boundsMin{}; // @610
    std::uint32_t weightFlag = 0; // @642: non-zero = compact weights with a name dictionary (:810283)
};

struct Bone
{
    ObjectRecord record;
    std::int32_t parent = -1;
};

struct Skeleton
{
    std::vector<Bone> bones;
    std::uint32_t unresolvedParentCount = 0;
};

// .bn: u16 boneCount, then boneCount objects in the legacy layout (geometry bounds-checked and skipped).
[[nodiscard]] core::Result<Skeleton> ParseSkeleton(std::span<const std::uint8_t> file);

struct BoundingBoxFile
{
    std::string name;
    core::Vec3 max{};
    core::Vec3 min{};
};
// .bbx: exactly 280 bytes: char name[256], f32 max[3], f32 min[3].
[[nodiscard]] core::Result<BoundingBoxFile> ParseBbx(std::span<const std::uint8_t> file);

struct SkinnedVertex
{
    core::Vec3 position{};
    core::Vec3 normal{};
    float u = 0.0f;
    float v = 0.0f;
    std::array<std::uint16_t, 4> bone{}; // indexes MeshObject::boneNames
    std::array<float, 4> weight{};
};

struct MeshObject
{
    ObjectRecord record;
    bool skinned = false;
    std::vector<std::string> boneNames;
    std::vector<SkinnedVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::uint32_t unweightedVertexCount = 0;
    std::uint32_t invalidInfluenceCount = 0;
};

struct MeshFile
{
    bool mesh08 = false;
    std::vector<MeshObject> objects;
};

inline constexpr std::string_view kEmptyMeshError = "empty mesh";

// .msh: optional magic "MESH08" (fast path 90AF30, :791583-791615 / :791884-791965), then u16 objectCount and objects.
//   legacy:  record, vertexCount x 28, triangleCount x 88, then weights: flag @642 == 0 -> weightCount x 424;
//            flag != 0 -> u32 dictCount; if dictCount != 0: dictCount x char[100] + weightCount x 40, else nothing.
//            Output: three vertices per triangle (position from the base vertex, normal/uv from the corner).
//   MESH08:  record, u16 vertexCount + x 64, u16 indexCount + x u16, u16 groupCount + x 404 {u32 n <= 4, char[4][100]}.
// An empty file or objectCount == 0 is an Error whose message starts with kEmptyMeshError.
[[nodiscard]] core::Result<MeshFile> ParseMesh(std::span<const std::uint8_t> file);

inline constexpr std::uint32_t kAnimationTicksPerFrame = 160; // observed tick granularity, not a timing claim

struct RotationKey
{
    float x, y, z, w;
    std::uint32_t tick;
};
struct VectorKey
{
    float x, y, z;
    std::uint32_t tick;
};
struct ScalarKey
{
    float value;
    std::uint32_t tick;
};
static_assert(sizeof(RotationKey) == 20 && sizeof(VectorKey) == 16 && sizeof(ScalarKey) == 8);

struct AnimationTrack
{
    std::string name; // char[100]
    std::uint16_t bindGate = 0; // @100: gates binding (native 923210); meaning partial
    std::uint16_t maxTick = 0; // @102: native maximum / end value
    std::array<std::uint8_t, 36> reserved{};
    std::vector<RotationKey> rotation;
    std::vector<VectorKey> position;
    std::vector<VectorKey> scale;
    std::vector<ScalarKey> alpha; // per-node alpha (native 9062F0)
};

struct AnimationFile
{
    std::uint16_t storedTrackCount = 0; // native iterates the low byte only
    std::vector<AnimationTrack> tracks;
};

inline constexpr std::string_view kCursorAnimationError = "windows animated cursor";

// .ani (readers 923210 / 9245E0): u16 trackCount, per track a 140-byte header then four u16-counted key arrays in
// the order rotation (20), position (16), scale (16), alpha (8). RIFF/ACON cursor files are an Error whose message
// starts with kCursorAnimationError.
[[nodiscard]] core::Result<AnimationFile> ParseAnimation(std::span<const std::uint8_t> file);

// Native actor/monster/mount resource key helpers verified against RF_Online_415.bin.c:
//   - Monster model key = rawCharacterRowModelField >> 8 (sub_45DAE0)
//   - Monster animation key = (modelKey << 12) | ((actionSelector & 0xFF) << 4) | (variant & 0xF) (sub_45D9A0/4438F0)
//   - Mount per-race model prefix = ((raceSexCode & 0xF) << 20) | 0x080000 | (mountIndex & 0xFFFF) (08000X..48000X)
//   - Player base skeleton filenames for raceSexCode 0..4 (sub_456970 / startup preload)
[[nodiscard]] constexpr std::uint32_t ExtractMonsterModelKey(std::uint32_t rawMonsterModelField) noexcept
{
    return rawMonsterModelField >> 8u;
}

[[nodiscard]] constexpr std::uint32_t ComposeMonsterAnimKey(std::uint32_t monsterModelKey,
                                                            std::uint32_t actionSelector,
                                                            std::uint32_t variant = 0u) noexcept
{
    return (monsterModelKey << 12u) | ((actionSelector & 0xFFu) << 4u) | (variant & 0xFu);
}

[[nodiscard]] constexpr std::uint32_t ComposeMountModelId(std::uint8_t raceSexCode,
                                                          std::uint32_t mountIndex) noexcept
{
    return (static_cast<std::uint32_t>(raceSexCode & 0x0Fu) << 20u) | 0x080000u | (mountIndex & 0xFFFFu);
}

[[nodiscard]] std::string_view PlayerSkeletonFilenameForRace(std::uint8_t raceSexCode) noexcept;

struct ResolvedAssetLocation
{
    bool found = false;
    bool fromArchive = false;
    std::filesystem::path filePath; // Loose file path, or containing .RFS archive path when fromArchive == true
    std::string archiveEntryName;   // Matched entry name inside .RFS archive when fromArchive == true
};

enum class ModelAssetCategory : std::uint8_t
{
    Player = 0,
    Monster = 1,
    Npc = 2,
    Mau = 3,
    Animus = 4,
    GuardTower = 5,
    Mount = 6,
};

struct ModelAssetDirs
{
    std::string_view meshDir;
    std::string_view boneDir;
    std::string_view aniDir;
    std::string_view texDir;
};

[[nodiscard]] constexpr ModelAssetDirs GetModelAssetDirs(ModelAssetCategory category) noexcept
{
    switch (category)
    {
    case ModelAssetCategory::Player:
        return {"Character/Player/Mesh", "Character/Player/Bone", "Character/Player/Ani", "Character/Player/Tex"};
    case ModelAssetCategory::Monster:
        return {"Character/Monster/Mesh", "Character/Monster/Bone", "Character/Monster/Ani", "Character/Monster/Tex"};
    case ModelAssetCategory::Npc:
        return {"Character/Npc/Mesh", "Character/Npc/Bone", "Character/Npc/Ani", "Character/Npc/Tex"};
    case ModelAssetCategory::Mau:
        return {"Character/Unit/Mesh", "Character/Unit/Bone", "Character/Unit/Ani", "Character/Unit/Tex"};
    case ModelAssetCategory::Animus:
        return {"Character/Animus/Mesh", "Character/Animus/Bone", "Character/Animus/Ani", "Character/Animus/Tex"};
    case ModelAssetCategory::GuardTower:
        return {"Character/GuardTower/Mesh", "Character/GuardTower/Bone", "Character/GuardTower/Ani",
                "Character/GuardTower/TEX"};
    case ModelAssetCategory::Mount:
        return {"Item/Mount/Mesh", "Item/Mount/Bone", "Item/Mount/Ani", "Item/Mount/Tex"};
    }
    return {"Character/Player/Mesh", "Character/Player/Bone", "Character/Player/Ani", "Character/Player/Tex"};
}

// Resolves a character/monster/mount .BN, .MSH, .ANI, or .DDS/.RFT file under `assetRoot / relativeDir`:
// checks loose file first, then RFSINFO.DAT-ordered .RFS archives (native sub_91FDE0), then DATA0..N / directory .RFS.
[[nodiscard]] ResolvedAssetLocation ResolveCharacterOrMountAsset(const std::filesystem::path& assetRoot,
                                                                 std::string_view relativeDir,
                                                                 std::string_view fileName);

// Reads raw bytes from a ResolvedAssetLocation (either loose file on disk or extracted entry inside an .RFS archive).
[[nodiscard]] core::Result<std::vector<std::uint8_t>> LoadResolvedAssetBytes(const ResolvedAssetLocation& location);
} // namespace synaptix::assets
