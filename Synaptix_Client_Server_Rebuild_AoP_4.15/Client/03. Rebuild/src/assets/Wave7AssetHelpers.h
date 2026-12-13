#pragma once

#include "assets/MapFiles.h"
#include "assets/MiscAssets.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Wave 7 native RF Online 4.15 asset helpers grounded in Tier-1 IDA decompilation:
// - Actor action-code -> animation-slot resolvers (sub_455B90 CPlayerProc, sub_4587E0 CUnitProc,
//   sub_45D850 / sub_45D6B0 / sub_45DA00 CMonster & CCrystal)
// - 2-layer Guild Emblem sprite atlas resolver (emblem.spr, sub_451AC0 / sub_40A960)
// - Lobby credits system/staff.txt & c_ex01/c_ex02 camera loader (sub_751970 / sub_530240)
// - Secondary terrain & portal 3D raycast (CLevel sub_8D0410)
namespace synaptix::assets
{
// Native action codes shared across CPlayerProc / CUnitProc / CMonster / CCrystal.
inline constexpr std::uint32_t kActionNone = 0xFFFFFFFFu;
inline constexpr std::uint32_t kActionIdle = 0x10000000u;
inline constexpr std::uint32_t kActionMove = 0x10000001u;
inline constexpr std::uint32_t kActionMoveStop = 0x10000002u;
inline constexpr std::uint32_t kActionAttack = 0x20000001u;
inline constexpr std::uint32_t kActionSkill = 0x50000000u;
inline constexpr std::uint32_t kActionForce = 0x50000001u;
inline constexpr std::uint32_t kActionDamage = 0x60000001u;
inline constexpr std::uint32_t kActionDeath = 0x80000000u;
inline constexpr std::uint32_t kActionCorpse = 0x80000001u;

// Player animation-slot resolver matching native CPlayerProc::sub_455B90 (RF_Online_415.bin.c:177887).
// `walkDir`: 0..4 (direction index from sub_455EA0); `moveMode`: 0=walk, 1=run, 2=combat/dash (sub_407320 / sub_455E70).
// Returns negative value (-1) when action is ignored/suppressed, or -2 when mount-action override (sub_456830) applies.
[[nodiscard]] std::int32_t ResolvePlayerActionAnimSlot(std::uint32_t actionCode, std::uint8_t walkDir = 0u,
                                                       std::uint8_t moveMode = 1u, bool inCombat = false,
                                                       bool mounted = false) noexcept;

// MAU animation-slot resolver matching native CUnitProc::sub_4587E0 (RF_Online_415.bin.c:179325).
[[nodiscard]] std::int32_t ResolveUnitActionAnimSlot(std::uint32_t actionCode, bool isRunning = true) noexcept;

// Monster animation-slot resolver matching native sub_45D850 (RF_Online_415.bin.c:182064).
[[nodiscard]] std::int32_t ResolveMonsterActionAnimSlot(std::uint32_t actionCode, bool inCombat = false) noexcept;

// Holy Stone / Crystal animation-slot resolver matching native CCrystal::sub_45D6B0 (RF_Online_415.bin.c:181993).
[[nodiscard]] std::int32_t ResolveCrystalActionAnimSlot(std::uint32_t actionCode) noexcept;

// Composes a Crystal/Monster skill animation lookup key matching native sub_45DA00 (RF_Online_415.bin.c:182127).
[[nodiscard]] constexpr std::uint32_t ComposeCrystalSkillAnimKey(std::uint32_t modelKey,
                                                                 bool useAlternateSlot13) noexcept
{
    const std::uint32_t slot = useAlternateSlot13 ? 13u : 12u;
    return (modelKey << 12u) | (16u * slot);
}

// Resolved 2-layer guild emblem sprite tile inside SpriteImage/.../emblem.spr (sub_451AC0 / sub_40A960).
struct GuildEmblemLayerTile
{
    bool valid = false;
    std::int32_t code = -1;
    std::size_t actionIndex = 0;
    std::size_t frameIndex = 0; // Frame 0 = background atlas (512x256), Frame 1 = mark atlas (1024x512)
    std::uint32_t pixelX = 0;
    std::uint32_t pixelY = 0;
    std::uint32_t tileWidth = 32;
    std::uint32_t tileHeight = 32;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
};

struct GuildEmblemSpriteResolution
{
    std::filesystem::path spritePath;
    GuildEmblemLayerTile background;
    GuildEmblemLayerTile mark;
    bool valid = false;
};

[[nodiscard]] GuildEmblemSpriteResolution ResolveGuildEmblemSprites(const std::filesystem::path& assetRoot,
                                                                    std::int32_t backCode, std::int32_t markCode,
                                                                    const SprFile* parsedEmblemSpr = nullptr,
                                                                    std::uint32_t tileSize = 32u);

// Parsed credit row from native system/staff.txt (sub_530240 / sub_751970).
struct LobbyCreditLine
{
    std::int32_t style = 0; // -1 = spacer, 0 = name, 1 = role, 2 = heading, 3 = title
    std::string text;
};

struct LobbyCreditsBundle
{
    std::vector<LobbyCreditLine> lines;
    std::string cameraName; // "c_ex01" or "c_ex02" (sub_751970)
    std::int32_t cameraIndex = -1;
    float fadeSpeed = 0.15f;
    CamFile cameraFile{};
    bool hasCamera = false;
};

[[nodiscard]] core::Result<std::vector<LobbyCreditLine>> ParseLobbyCreditsStaffTxt(
    std::span<const std::uint8_t> bytes);
[[nodiscard]] core::Result<LobbyCreditsBundle> LoadLobbyCreditsBundle(const std::filesystem::path& assetRoot,
                                                                      bool usePrimaryCamera = true);

// Secondary terrain & portal 3D raycast matching native CLevel::sub_8D0410 (RF_Online_415.bin.c:749332).
enum class RaycastHitKind : std::uint8_t
{
    None = 0,
    Terrain = 1,
    Portal = 2,
};

struct TerrainPortalRaycastHit
{
    RaycastHitKind kind = RaycastHitKind::None;
    float distance = 0.0f;
    core::Vec3 hitPoint{};
    core::Vec3 hitNormal{0.0f, 1.0f, 0.0f};
    std::uint16_t matGroupIndex = 0;
    std::int16_t materialId = -1;
    std::size_t portalIndex = 0;
    std::string_view portalName;

    [[nodiscard]] bool Hit() const noexcept { return kind != RaycastHitKind::None; }
};

// Unprojects a screen pixel `(screenX, screenY)` through `invViewProj` into a normalized 3D pick ray.
[[nodiscard]] bool BuildScreenPickRay(float screenX, float screenY, float viewportW, float viewportH,
                                      const core::Mat4& invViewProj, core::Vec3& outOrigin,
                                      core::Vec3& outDir) noexcept;

// Casts a 3D ray against `.BSP` terrain triangles and optional portal `LevelDummyEntry` volumes, returning nearest hit.
[[nodiscard]] TerrainPortalRaycastHit RaycastTerrainAndPortals(const BspFile& bsp, const core::Vec3& rayOrigin,
                                                               const core::Vec3& rayDir, float maxDistance = 5000.0f,
                                                               std::span<const LevelDummyEntry> portalDummies = {},
                                                               float portalRadius = 35.0f) noexcept;
} // namespace synaptix::assets
