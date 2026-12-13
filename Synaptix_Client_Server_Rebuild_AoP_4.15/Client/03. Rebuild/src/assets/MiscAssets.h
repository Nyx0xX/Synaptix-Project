#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Pure parsers for GM-2 WP4 misc assets: .spr sprite packages (sub_8B80F0 + Synaptix radar v1), sound lists
// (Snd\waveList.spt, Snd\BGMList.spt), effect registries (EffectEntityList.spt, MagicSptList.spt, EffectFileList.txt),
// particle/magic-track/level-dummy .spt scripts, and binary .EFF definitions.
namespace synaptix::assets
{
inline constexpr std::size_t kSprMaxActions = 16;

struct SprFrame
{
    std::uint32_t format = 0; // D3DFORMAT: 21=A8R8G8B8, 22=X8R8G8B8, 23=R5G6B5, 25=A1R5G5B5, 26=A4R4G4B4, DXT1/3/5
    std::uint32_t xs = 0;     // Sprite display width
    std::uint32_t ys = 0;     // Sprite display height
    std::uint32_t xl = 0;     // Backing texture width
    std::uint32_t yl = 0;     // Backing texture height
    std::uint32_t offset = 0; // Offset into input span
    std::uint32_t size = 0;   // Byte size of raw pixels
};

struct SprAction
{
    std::vector<SprFrame> frames;
};

struct SprFile
{
    float version = 1.1f;
    bool synaptixRadarFormat = false;
    std::vector<SprAction> actions;

    [[nodiscard]] std::span<const std::uint8_t> FramePixels(std::span<const std::uint8_t> file,
                                                            std::size_t actionIndex,
                                                            std::size_t frameIndex) const noexcept;
};

struct DecodedSprImage
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t displayWidth = 0;
    std::uint32_t displayHeight = 0;
    std::vector<std::uint8_t> rgba8;
};

inline constexpr float kDefaultSprFps = 15.0f;

struct SprActionSequenceInfo
{
    std::size_t actionIndex = 0;
    std::size_t firstGlobalFrameIndex = 0;
    std::size_t frameCount = 0;
    float frameDurationSec = 1.0f / kDefaultSprFps;
    float totalDurationSec = 0.0f;
};

struct SprSampledFrame
{
    std::size_t actionIndex = 0;
    std::size_t frameIndex = 0;
    std::size_t globalFrameIndex = 0;
    float normalizedProgress = 0.0f;
    bool valid = false;
};

[[nodiscard]] core::Result<SprFile> ParseSpr(std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<DecodedSprImage> DecodeSprFrameToRgba8(const SprFile& spr,
                                                                  std::span<const std::uint8_t> file,
                                                                  std::size_t actionIndex,
                                                                  std::size_t frameIndex);
// Computes per-action global frame ranges and playback durations for a parsed .SPR package (native sub_8B80F0).
[[nodiscard]] std::vector<SprActionSequenceInfo> BuildSprActionSequences(const SprFile& spr,
                                                                         float fps = kDefaultSprFps);
// Deterministically samples the active frame of an .SPR action at `elapsedSec` (wrapping when `loop == true`).
[[nodiscard]] SprSampledFrame SampleSprActionFrame(const SprFile& spr, std::size_t actionIndex, float elapsedSec,
                                                   float fps = kDefaultSprFps, bool loop = true) noexcept;
// Resolves a relative sprite asset path using native RF fallback order:
// SpriteImage/en-ph/<rel> -> SpriteImage/common/common/<rel> -> SpriteImage/common/<rel> -> SpriteImage/<rel>.
// Returns an empty path when not found.
[[nodiscard]] std::filesystem::path ResolveSpriteImagePath(const std::filesystem::path& assetRoot,
                                                           std::string_view relativeName);

struct SoundListEntry
{
    std::uint32_t id = 0;
    std::string path;
    bool loop = false;
};

struct SoundListFile
{
    std::vector<SoundListEntry> entries;

    // Native lookup returns the first entry with matching id (R-AUDIO-01).
    [[nodiscard]] const SoundListEntry* FindFirst(std::uint32_t id) const noexcept;
};

[[nodiscard]] core::Result<SoundListFile> ParseWaveListSpt(std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<SoundListFile> ParseBgmListSpt(std::span<const std::uint8_t> file);

enum class SptScriptKind
{
    MapHelper,
    LevelDummy,
    WaveList,
    BgmList,
    EffectEntityList,
    MagicSptList,
    Particle,
    MagicTrack,
    Unknown
};

[[nodiscard]] SptScriptKind ClassifySptScript(std::span<const std::uint8_t> file) noexcept;

struct IdPathEntry
{
    std::uint32_t id = 0;
    std::string path;
};

[[nodiscard]] core::Result<std::vector<IdPathEntry>> ParseEffectEntityListSpt(std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<std::vector<IdPathEntry>> ParseMagicSptListSpt(std::span<const std::uint8_t> file);

struct EffectFileListEntry
{
    std::uint32_t id = 0;
    std::string path;
    std::uint32_t flag = 0;
};

[[nodiscard]] core::Result<std::vector<EffectFileListEntry>> ParseEffectFileListTxt(
    std::span<const std::uint8_t> file);

struct ParticleRange
{
    float min = 0.0f;
    float max = 0.0f;
};

struct ParticleKeyframe
{
    float time = 0.0f;
    bool hasScale = false;
    ParticleRange scale{1.0f, 1.0f};
    bool hasAlpha = false;
    ParticleRange alpha{255.0f, 255.0f};
    bool hasColor = false;
    std::array<float, 3> color{255.0f, 255.0f, 255.0f};
    bool hasZRot = false;
    ParticleRange zRot{0.0f, 0.0f};
    bool hasYRot = false;
    ParticleRange yRot{0.0f, 0.0f};
    bool hasPower = false;
    core::Vec3 power{};
    bool flicker = false;
};

struct ParticleScript
{
    std::string entityFile;
    std::uint32_t num = 0;
    float liveTime = 0.0f;
    float timeSpeed = 1.0f;
    std::uint32_t alphaType = 0;
    bool yBillboard = false;
    bool noBillboard = false;
    bool alwaysLive = false;
    float zFront = 0.0f;
    // Initial emitter & timeline parameters (native sub_8C3B10 / sub_8C3950).
    ParticleRange startScale{1.0f, 1.0f};
    ParticleRange startAlpha{255.0f, 255.0f};
    std::array<float, 3> startColor{255.0f, 255.0f, 255.0f};
    ParticleRange startZRot{0.0f, 0.0f};
    ParticleRange startYRot{0.0f, 0.0f};
    core::Vec3 startPower{};
    core::Vec3 gravity{};
    float startTimeRange = 0.0f;
    bool flicker = false;
    float flickerAlpha = 0.0f;
    float flickerTime = 0.0f;
    // Heat-shimmer refraction directives (native sub_8C3B10, C:741846-741881).
    core::Vec3 azirangPos{};
    std::uint32_t azirangWidth = 0;
    std::uint32_t azirangHeight = 0;
    float azirangAmplitude = 0.0f;
    float azirangVariance = 0.0f;
    float azirangTime = 0.0f;
    // Embedded [light]..[endlight] directive block (native sub_8C3B10).
    bool hasLight = false;
    core::Vec3 lightColor{};
    float lightRadius = 0.0f;
    std::size_t keyframeCount = 0;
    std::vector<ParticleKeyframe> keyframes;
};

[[nodiscard]] core::Result<ParticleScript> ParseParticleSpt(std::span<const std::uint8_t> file);

struct MagicTrackSpawn
{
    float time = 0.0f;
    std::uint32_t entityId = 0;
    core::Vec3 position{};
    float scale = 1.0f;
    std::array<std::uint8_t, 3> color{255u, 255u, 255u};
    float alpha = 1.0f;
    float alphaAppear = 0.0f;
    float alphaDisappear = 0.0f;
    float yAngleDeg = 0.0f;
    bool dynamicLight = false;
};

struct MagicTrackScript
{
    std::uint32_t createType = 0;
    float quakeTime = 0.0f;
    float quakeDensity = 0.0f;
    std::vector<MagicTrackSpawn> spawns;
};

[[nodiscard]] core::Result<MagicTrackScript> ParseMagicTrackSpt(std::span<const std::uint8_t> file);

struct LevelDummyEntry
{
    std::uint32_t type = 0;
    std::string name;
    core::Vec3 pos{};
};

[[nodiscard]] core::Result<std::vector<LevelDummyEntry>> ParseLevelDummySpt(std::span<const std::uint8_t> file);
[[nodiscard]] const LevelDummyEntry* FindLevelDummyByName(std::span<const LevelDummyEntry> entries,
                                                          std::string_view name) noexcept;
[[nodiscard]] std::vector<const LevelDummyEntry*> FindLevelDummiesByType(std::span<const LevelDummyEntry> entries,
                                                                         std::uint32_t type);

inline constexpr std::string_view kEmptyEffError = "empty eff";

// 16-byte particle attachment slot inside native 172B/176B .EFF record (sub_90F320 @84..147).
struct EffParticleSlot
{
    core::Vec3 localOffset{};
    std::uint32_t particleId = 0;
};

struct EffRecord
{
    std::uint16_t stride = 0; // 172 or 176 bytes
    std::uint8_t textureCount = 0;
    std::string texture0;
    std::string texture1;
    std::string directory;
    std::array<std::uint8_t, 4> renderFlags{}; // @63..66
    std::uint32_t alphaMode = 0;               // @67..70
    float uvScrollU = 0.0f;                    // @71..74
    float uvScrollV = 0.0f;                    // @75..78
    std::uint8_t alphaEnabled = 0;             // @79
    std::uint8_t envMapEnabled = 0;            // @80
    std::array<std::uint8_t, 3> extraFlags{};  // @81..83
    std::array<EffParticleSlot, 4> particleSlots{}; // @84..147 (4 x {Vec3 offset, u32 particleId})
    float effectParam = 0.0f;                  // @148..151
    std::string nodeName;                      // @152..171 char[20] mesh node/pivot binding name
    std::uint32_t ribbonOrExtraId = 0;         // @172..175 (present when stride == 176)
};

struct EffFile
{
    std::uint16_t recordStride = 0;
    std::vector<EffRecord> records;
};

[[nodiscard]] core::Result<EffFile> ParseEffFile(std::span<const std::uint8_t> file);

// Native Chef/ItemEffectList.txt row (sub_911DD0: "%x%d%d%d%d%d%d").
struct ItemEffectListEntry
{
    std::uint32_t itemModelCode = 0;
    std::array<std::uint32_t, 6> effectIds{};
};

// Native Chef/Particle.INI entry (sub_755180: [PARTICLEn] INDEX / PARTICLE / ABSAXIS).
struct ChefParticleIniEntry
{
    std::uint32_t id = 0;
    std::string scriptPath;
    bool absAxis = false;
};

[[nodiscard]] core::Result<std::vector<ItemEffectListEntry>> ParseItemEffectListTxt(
    std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<std::vector<ChefParticleIniEntry>> ParseChefParticleIni(
    std::span<const std::uint8_t> file);

// O(1) indexed lookup table for native RF effect registries:
//   - Chef/EffectFileList.txt     (effect ID -> .EFF path + flag)
//   - Chef/ItemEffectList.txt     (hex itemModelCode -> 6 effect IDs)
//   - Chef/Particle.INI           (particle ID -> .SPT path + absAxis)
//   - Effect/MagicSptList.spt     (magic track ID -> .SPT path)
//   - Effect/EffectEntityList.spt (effect entity ID -> .R3E/.SPT path)
class EffectLookupRegistry
{
public:
    // Loads all available registry files under assetRoot (first-entry-wins per ID).
    // Missing files are skipped gracefully; returns total indexed entries across all maps.
    std::size_t LoadFromInstallRoot(const std::filesystem::path& assetRoot);

    [[nodiscard]] static core::Result<EffectLookupRegistry> Load(const std::filesystem::path& assetRoot);

    void RegisterEffect(std::uint32_t id, std::string path, std::uint32_t flag = 0);
    void RegisterMagicTrack(std::uint32_t id, std::string path);
    void RegisterEffectEntity(std::uint32_t id, std::string path);
    void RegisterItemEffect(std::uint32_t itemModelCode, const std::array<std::uint32_t, 6>& effectIds);
    void RegisterChefParticle(std::uint32_t particleId, std::string scriptPath, bool absAxis = false);
    void Clear() noexcept;

    [[nodiscard]] std::optional<std::string_view> FindEffectPath(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> FindEffectFlag(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::string_view> FindMagicTrackPath(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::string_view> FindEffectEntityPath(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::array<std::uint32_t, 6>> FindItemEffectIds(
        std::uint32_t itemModelCode) const noexcept;
    [[nodiscard]] std::optional<std::string_view> FindChefParticlePath(std::uint32_t particleId) const noexcept;

    [[nodiscard]] std::size_t EffectCount() const noexcept { return effects_.size(); }
    [[nodiscard]] std::size_t MagicTrackCount() const noexcept { return magicTracks_.size(); }
    [[nodiscard]] std::size_t EffectEntityCount() const noexcept { return effectEntities_.size(); }
    [[nodiscard]] std::size_t ItemEffectCount() const noexcept { return itemEffects_.size(); }
    [[nodiscard]] std::size_t ChefParticleCount() const noexcept { return chefParticles_.size(); }
    [[nodiscard]] bool Empty() const noexcept
    {
        return effects_.empty() && magicTracks_.empty() && effectEntities_.empty() && itemEffects_.empty() &&
               chefParticles_.empty();
    }

private:
    struct EffectEntry
    {
        std::string path;
        std::uint32_t flag = 0;
    };

    struct ChefParticleEntry
    {
        std::string scriptPath;
        bool absAxis = false;
    };

    std::unordered_map<std::uint32_t, EffectEntry> effects_;
    std::unordered_map<std::uint32_t, std::string> magicTracks_;
    std::unordered_map<std::uint32_t, std::string> effectEntities_;
    std::unordered_map<std::uint32_t, std::array<std::uint32_t, 6>> itemEffects_;
    std::unordered_map<std::uint32_t, ChefParticleEntry> chefParticles_;
};
} // namespace synaptix::assets
