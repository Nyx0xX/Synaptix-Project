#pragma once

#include "assets/DdsFile.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Pure parsers for native RF Online 4.15 map and environment formats (.bsp, .ebp, .r3m, .r3t/Lgt.r3t, .r3x, .r3e,
// .cam, and EXT.spt / Map.spt). All readers operate strictly sequentially through core::ByteReader and never trust
// stored header offsets as seek targets (R-ASSET-01, R-XREF-01 #11).
namespace synaptix::assets
{
inline constexpr std::uint32_t kBspVersion = 39;
inline constexpr std::size_t kBspDirectoryCount = 85;
inline constexpr std::size_t kBspHeaderBytes = 4 + kBspDirectoryCount * 8;

inline constexpr std::uint32_t kEbpVersion = 20;
inline constexpr std::size_t kEbpDirectoryCount = 48;
inline constexpr std::size_t kEbpHeaderBytes = 4 + kEbpDirectoryCount * 8;

inline constexpr std::uint32_t kR3eVersion = 113;
inline constexpr std::size_t kR3eDirectoryCount = 10;
inline constexpr std::size_t kR3eHeaderBytes = 8 + kR3eDirectoryCount * 8;

inline constexpr std::size_t kR3xSizeShort = 1028;
inline constexpr std::size_t kR3xSizeFull = 1036;

inline constexpr std::string_view kEmptyR3tError = "empty r3t";

#pragma pack(push, 1)
struct DirectoryEntry
{
    std::uint32_t storedOffset = 0;
    std::uint32_t size = 0;
};
static_assert(sizeof(DirectoryEntry) == 8);

// BSP Entry 2 (_BSP_NODE)
struct BspNode
{
    std::uint32_t normalId = 0;
    float d = 0.0f;
    std::int16_t front = 0;
    std::int16_t back = 0;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
};
static_assert(sizeof(BspNode) == 24);

// BSP Entry 3 (_BSP_LEAF)
struct BspLeaf
{
    std::uint8_t type = 0;
    std::uint16_t faceNum = 0;
    std::uint32_t faceStartId = 0;
    std::uint16_t matGroupNum = 0;
    std::uint32_t matGroupStartId = 0;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
};
static_assert(sizeof(BspLeaf) == 25);

// BSP Entry 5 & R3E Entry 8 (_READ_ANI_OBJECT)
struct BspAniObject
{
    std::uint16_t flag = 0;
    std::uint16_t parent = 0; // 0 = root, else 1-based object index
    std::int32_t frames = 0;
    std::int32_t posCount = 0;
    std::int32_t rotCount = 0;
    std::int32_t scaleCount = 0;
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    std::array<float, 4> scaleQuat{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 3> pos{};
    std::array<float, 4> quat{0.0f, 0.0f, 0.0f, 1.0f};
    std::uint32_t posOffset = 0;
    std::uint32_t rotOffset = 0;
    std::uint32_t scaleOffset = 0;
};
static_assert(sizeof(BspAniObject) == 88);

// BSP Entry 49 & R3E Entry 4 (_BSP_READ_FACE / _READ_ENTITY_FACE)
struct BspFace
{
    std::uint16_t vertexCount = 0;
    std::uint32_t vertexStartId = 0;
};
static_assert(sizeof(BspFace) == 6);

// BSP Entry 52 (_BSP_READ_M_GROUP)
struct BspMatGroup
{
    std::uint16_t attr = 0;
    std::uint16_t faceNum = 0;
    std::uint32_t faceStartId = 0;
    std::int16_t mtlId = -1;
    std::int16_t lgtId = -1;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
    std::array<float, 3> pos{};
    float scale = 1.0f;
    std::uint16_t objectId = 0;
};
static_assert(sizeof(BspMatGroup) == 42);

// EBP Entry 1 (_TOOL_COL_LINE)
struct EbpCollisionLine
{
    std::uint32_t attr = 0;
    std::uint16_t startV = 0;
    std::uint16_t endV = 0;
    float height = 0.0f;
    std::uint16_t front = 0;
    std::uint16_t back = 0;
};
static_assert(sizeof(EbpCollisionLine) == 16);

// EBP Entry 3 & Entry 6
struct EbpLeafSpan
{
    std::uint32_t startId = 0;
    std::uint16_t count = 0;
};
static_assert(sizeof(EbpLeafSpan) == 6);

// EBP Entry 8
struct EbpSoundLeafSpan
{
    std::uint16_t startId = 0;
    std::uint16_t count = 0;
};
static_assert(sizeof(EbpSoundLeafSpan) == 4);

// EBP Entry 27 (_READ_MAP_ENTITIES_LIST)
struct EbpEntityPlacement
{
    std::uint16_t entityDefId = 0;
    float scale = 1.0f;
    std::array<float, 3> pos{};
    float rotX = 0.0f;
    float rotY = 0.0f;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
};
static_assert(sizeof(EbpEntityPlacement) == 38);

// EBP Entry 29 (_READ_SOUND_ENTITIES_LIST)
struct EbpSoundPlacement
{
    std::uint16_t soundDefId = 0;
    std::uint16_t eventTime = 0;
    std::uint32_t flag = 0;
    float scale = 0.0f;
    float attn = 0.0f;
    std::array<float, 3> pos{};
    std::array<float, 3> boxScale{};
    float boxAttn = 0.0f;
    float boxRotX = 0.0f;
    float boxRotY = 0.0f;
    std::uint32_t spare = 0;
};
static_assert(sizeof(EbpSoundPlacement) == 56);

// R3M Layer (_ONE_LAYER)
struct R3mLayer
{
    std::int16_t tileAniTexNum = 0;
    std::int32_t surface = -1;
    std::uint32_t alphaType = 0;
    std::uint32_t argb = 0;
    std::uint32_t flags = 0;
    std::int16_t lavaWave = 0;
    std::int16_t lavaSpeed = 0;
    std::int16_t scrollU = 0;
    std::int16_t scrollV = 0;
    std::int16_t rotate = 0;
    std::int16_t scaleStart = 0;
    std::int16_t scaleEnd = 0;
    std::int16_t scaleSpeed = 0;
    std::int16_t metal = 0;
    std::int16_t alphaFlicker = 0;
    std::uint16_t alphaFlickerRange = 0;
    std::int16_t aniTexFrame = 0;
    std::int16_t aniTexSpeed = 0;
    std::int16_t gradientAlpha = 0;
};
static_assert(sizeof(R3mLayer) == 46);

// R3E Entry 0 (_ENTITY_COMP_HEADER)
struct R3eCompHeader
{
    std::uint16_t type = 0;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
    std::array<float, 3> pos{};
    float scale = 1.0f;
    float uvMin = 0.0f;
    float uvMax = 1.0f;
};
static_assert(sizeof(R3eCompHeader) == 38);

// R3E Entry 7 (_READ_ENTITY_M_GROUP)
struct R3eMatGroup
{
    std::uint16_t faceNum = 0;
    std::uint32_t faceStartId = 0;
    std::int16_t mtlId = -1;
    std::uint16_t objectId = 0;
    std::array<std::int16_t, 3> bbMin{};
    std::array<std::int16_t, 3> bbMax{};
};
static_assert(sizeof(R3eMatGroup) == 22);

// BSP/R3E Track Keys
struct BspPosKey
{
    float frame = 0.0f;
    std::array<float, 3> pos{};
};
static_assert(sizeof(BspPosKey) == 16);

struct BspRotKey
{
    float frame = 0.0f;
    std::array<float, 4> quat{};
};
static_assert(sizeof(BspRotKey) == 20);

struct BspScaleKey
{
    float frame = 0.0f;
    std::array<float, 3> scale{};
    std::array<float, 4> axis{};
};
static_assert(sizeof(BspScaleKey) == 32);
#pragma pack(pop)

// Settled Entry 0 = 12-byte plane normals (core::Vec3); collision faces are built in memory from render faces.
struct BspFile
{
    std::uint32_t version = kBspVersion;
    bool hasCanonicalOffsets = true;
    std::array<DirectoryEntry, kBspDirectoryCount> directory{};
    std::vector<core::Vec3> planes;
    std::vector<std::uint32_t> cFaceIds;
    std::vector<BspNode> nodes;
    std::vector<BspLeaf> leaves;
    std::vector<std::uint16_t> matListInLeaf;
    std::vector<BspAniObject> objects;
    std::vector<std::uint8_t> track;
    std::vector<std::uint16_t> eventObjectIds;
    std::vector<std::array<std::int8_t, 3>> bVertices;
    std::vector<std::array<std::int16_t, 3>> wVertices;
    std::vector<core::Vec3> fVertices;
    std::vector<std::uint32_t> vertexColors;
    std::vector<std::array<float, 2>> uvs;
    std::vector<std::array<std::int16_t, 2>> lgtUvs;
    std::vector<BspFace> faces;
    std::vector<std::uint32_t> faceIds;
    std::vector<std::uint32_t> vertexIds;
    std::vector<BspMatGroup> matGroups;
};

[[nodiscard]] core::Result<BspFile> ParseBsp(std::span<const std::uint8_t> file);

// Native BSP leaf point query (sub_8E3410 / sub_8E3330): returns leaf index [0..leaves.size()-1], or -1 if empty/outside.
[[nodiscard]] std::int32_t FindBspLeaf(const BspFile& bsp, const core::Vec3& worldPos) noexcept;
// Native front-to-back BSP tree frustum visibility walk (sub_8E3220): appends visible leaf indices to outLeafIndices.
void CollectVisibleBspLeaves(const BspFile& bsp, const core::Vec3& camPos, const core::Frustum& frustum,
                             std::vector<std::uint16_t>& outLeafIndices);

struct EbpFile;

// Native BSP/EBP leaf cluster visibility bitsets (sub_8E63B0 / sub_8E2130 / sub_8E2F10 / sub_8E3220).
// RF 4.15 .bsp v39 skips legacy dir[8..42] (no static PVS matrix on disk) and dynamically builds per-frame
// `(count / 8) + 1` byte bitsets via front-to-back frustum leaf traversal.
struct BspVisibilityBitset
{
    std::vector<std::uint16_t> visibleLeaves;
    std::vector<std::uint8_t> leafBits;
    std::vector<std::uint8_t> matGroupBits;
    std::vector<std::uint8_t> entityPlacementBits;
    std::size_t visibleMatGroupCount = 0;
    std::size_t visibleEntityCount = 0;

    [[nodiscard]] bool IsLeafVisible(std::size_t leafIndex) const noexcept;
    [[nodiscard]] bool IsMatGroupVisible(std::size_t matGroupIndex) const noexcept;
    [[nodiscard]] bool IsEntityPlacementVisible(std::size_t placementIndex) const noexcept;
};

void BuildBspVisibilityBitset(const BspFile& bsp, const EbpFile* ebp, const core::Vec3& camPos,
                              const core::Frustum& frustum, BspVisibilityBitset& out);

// Per-leaf lightmap IDs and average baked vertex ambient color extracted from BSP matGroups/faces.
struct BspLeafLightingInfo
{
    std::int32_t leafIndex = -1;
    std::uint8_t leafType = 0;
    std::vector<std::int16_t> lightmapIds;
    core::Vec3 averageVertexAmbient{1.0f, 1.0f, 1.0f};
    std::size_t sampledVertexCount = 0;
};

[[nodiscard]] BspLeafLightingInfo QueryBspLeafLighting(const BspFile& bsp, std::int32_t leafIndex);
[[nodiscard]] BspLeafLightingInfo QueryBspLightingAtPoint(const BspFile& bsp, const core::Vec3& worldPos);

struct R3mFile;
struct R3tFile;

// Resolved floor/terrain surface material at a world point (.BSP face -> .R3M material -> optional .R3T texture)
// so AudioEngine::ClassifyFootstepSurface can drive real per-terrain footsteps.
struct SurfaceMaterialHit
{
    bool found = false;
    std::int32_t leafIndex = -1;
    std::uint16_t matGroupIndex = 0;
    std::int16_t materialId = -1;
    float surfaceY = 0.0f;
    std::string_view materialName;
    std::string_view textureName;
    bool isWater = false;
    bool isNoCollision = false;
    std::uint32_t layerFlags = 0;
};

[[nodiscard]] SurfaceMaterialHit QuerySurfaceMaterialAtPoint(const BspFile& bsp, const R3mFile* r3m,
                                                             const R3tFile* r3t, const core::Vec3& worldPos,
                                                             float maxStepUp = 25.0f) noexcept;

// Native EBP entity distance-fade query (sub_8E3720, RF_Online_415.bin.c:764650-764758).
struct EbpEntityFadeSample
{
    std::uint16_t placementIndex = 0;
    std::uint16_t entityDefId = 0;
    float distance = 0.0f;
    float alpha = 1.0f;
    bool isParticle = false;
};

struct EbpEntityDef;
[[nodiscard]] float EvaluateEbpEntityFadeAlpha(const EbpEntityDef& def, float distance,
                                               float distanceScale = 1.0f) noexcept;
void QueryEbpLeafEntities(const EbpFile& ebp, std::int32_t leafIndex, const core::Vec3& camPos,
                          std::vector<EbpEntityFadeSample>& outEntities, float distanceScale = 1.0f);

// Native EBP sound volume flags & attenuation query helpers.
inline constexpr std::uint32_t kEbpSoundVolumeSphere = 0x00000001u;
inline constexpr std::uint32_t kEbpSoundVolumeBox = 0x00000002u;

struct EbpSoundVolumeSample
{
    std::uint16_t placementIndex = 0;
    std::uint16_t soundDefId = 0;
    std::string_view soundName;
    std::uint32_t flag = 0;
    std::uint16_t eventTime = 0;
    float distance = 0.0f;
    float attenuation = 0.0f; // [0.0f, 1.0f]
};

[[nodiscard]] float EvaluateEbpSoundAttenuation(const EbpSoundPlacement& sound, const core::Vec3& listenerPos,
                                                float* outDistance = nullptr) noexcept;
void QueryEbpSoundVolumesAtPoint(const EbpFile& ebp, std::int32_t leafIndex, const core::Vec3& listenerPos,
                                 std::vector<EbpSoundVolumeSample>& outSounds);

// Native keyframe evaluators for BSP Entry 5/6 & R3E Entry 8/9 animated objects (sub_8DC730 / sub_8DC7D0).
[[nodiscard]] core::Mat4 EvaluateBspAniObjectLocal(const BspAniObject& obj, std::span<const std::uint8_t> track,
                                                   float frame) noexcept;
[[nodiscard]] core::Mat4 EvaluateBspAniObjectWorld(std::span<const BspAniObject> objects,
                                                   std::span<const std::uint8_t> track, std::size_t objectIndex,
                                                   float frame) noexcept;

struct EbpEntityDef
{
    std::uint8_t isParticle = 0;
    std::uint8_t isFileExist = 0;
    std::string name;
    float fadeStart = 0.0f;
    float fadeEnd = 0.0f;
    std::uint16_t flag = 0;
    std::uint16_t shaderId = 0;
    std::array<float, 2> factor{};
};

struct EbpFile
{
    std::uint32_t version = kEbpVersion;
    std::array<DirectoryEntry, kEbpDirectoryCount> directory{};
    std::vector<core::Vec3> cfVertices;
    std::vector<EbpCollisionLine> cfLines;
    std::vector<std::uint16_t> cfLineIds;
    std::vector<EbpLeafSpan> cfLeaves;
    std::vector<EbpEntityDef> entityDefs;
    std::vector<std::uint16_t> entityIds;
    std::vector<EbpLeafSpan> leafEntities;
    std::vector<std::uint16_t> soundEntityIds;
    std::vector<EbpSoundLeafSpan> leafSoundEntities;
    std::vector<EbpEntityPlacement> placements;
    std::vector<std::string> soundNames;
    std::vector<EbpSoundPlacement> soundPlacements;
};

[[nodiscard]] core::Result<EbpFile> ParseEbp(std::span<const std::uint8_t> file);

inline constexpr std::uint32_t kR3mFlagLightmap = 0x00000001u;
inline constexpr std::uint32_t kR3mFlagNoLodTexture = 0x00000002u;

// Exact R3mLayer::flags bitmasks verified from native sub_8F1960 (RF_Online_415.bin.c:773574-773831).
inline constexpr std::uint32_t kR3mLayerUvEnv = 0x00000001u;
inline constexpr std::uint32_t kR3mLayerUvMetalFloor = 0x00000002u;
inline constexpr std::uint32_t kR3mLayerUvLava = 0x00000004u;
inline constexpr std::uint32_t kR3mLayerUvMetalWall = 0x00000008u;
inline constexpr std::uint32_t kR3mLayerUvScrollU = 0x00000010u;
inline constexpr std::uint32_t kR3mLayerUvScrollV = 0x00000020u;
inline constexpr std::uint32_t kR3mLayerUvRotate = 0x00000040u;
inline constexpr std::uint32_t kR3mLayerUvScale = 0x00000080u;
inline constexpr std::uint32_t kR3mLayerUvGradAlphaU = 0x00000100u;
inline constexpr std::uint32_t kR3mLayerUvGradAlphaV = 0x00000200u;
inline constexpr std::uint32_t kR3mLayerAniAlphaFlicker = 0x00000400u;
inline constexpr std::uint32_t kR3mLayerAniTexFrame = 0x00000800u;
inline constexpr std::uint32_t kR3mLayerTileAniTex = 0x00001000u;
inline constexpr std::uint32_t kR3mLayerBumpEnv = 0x00008000u;
inline constexpr std::uint32_t kR3mLayerTexClamp = 0x00010000u;
inline constexpr std::uint32_t kR3mLayerNoCollision = 0x00020000u;
inline constexpr std::uint32_t kR3mLayerWater = 0x00040000u;

// R3mLayer::alphaType modifier flags from sub_8F1960.
inline constexpr std::uint32_t kR3mAlphaZWrite = 0x00002000u;
inline constexpr std::uint32_t kR3mAlphaSort = 0x80000000u;

struct R3mLayerAnimSample
{
    float offsetU = 0.0f;
    float offsetV = 0.0f;
    float scale = 1.0f;
    float rotationRad = 0.0f;
    float alphaMultiplier = 1.0f;
    std::uint32_t frameIndex = 0;
};

[[nodiscard]] R3mLayerAnimSample EvaluateR3mLayerAnim(const R3mLayer& layer, float elapsedSec) noexcept;

struct R3mMaterial
{
    std::uint32_t flags = 0;
    std::int32_t detailSurface = -1;
    float detailScale = 1.0f;
    std::string name;
    std::vector<R3mLayer> layers;
};

struct R3mFile
{
    float version = 1.1f;
    std::vector<R3mMaterial> materials;
};

[[nodiscard]] core::Result<R3mFile> ParseR3m(std::span<const std::uint8_t> file);

enum class R3tPackageMode
{
    Auto,
    Named,
    Lightmap
};

struct R3tEntry
{
    std::string name;
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
    DdsInfo dds{};
};

struct R3tFile
{
    float version = 1.2f;
    bool hasNameTable = true;
    std::vector<R3tEntry> entries;

    [[nodiscard]] std::span<const std::uint8_t> Slice(std::span<const std::uint8_t> file,
                                                      std::size_t index) const noexcept;
};

[[nodiscard]] core::Result<R3tFile> ParseR3t(std::span<const std::uint8_t> file,
                                             R3tPackageMode mode = R3tPackageMode::Auto);

struct R3xFile
{
    float version = 1.1f;
    std::uint32_t flag = 0;
    float fogStart = 0.0f;
    float fogEnd = 0.0f;
    std::uint32_t fogColor = 0;
    float fogStart2 = 0.0f;
    float fogEnd2 = 0.0f;
    std::uint32_t fogColor2 = 0;
    core::Vec3 bbMin2{};
    core::Vec3 bbMax2{};
    std::array<float, 16> lensFlareScale{};
    std::string lensTexName;
    core::Vec3 lensFlarePos{};
    std::string envEntityName;
    std::uint32_t envId = 0;
    std::size_t fileSize = 0;
};

[[nodiscard]] core::Result<R3xFile> ParseR3x(std::span<const std::uint8_t> file);

struct R3eFile
{
    std::uint32_t version = kR3eVersion;
    std::uint32_t identity = 0;
    R3eCompHeader compHeader{};
    std::vector<core::Vec3> vertices;
    std::vector<std::uint32_t> vColors;
    std::vector<std::array<float, 2>> uvs;
    std::vector<BspFace> faces;
    std::vector<std::uint16_t> faceIds;
    std::vector<std::uint16_t> vertexIds;
    std::vector<R3eMatGroup> matGroups;
    std::vector<BspAniObject> objects;
    std::vector<std::uint8_t> track;
};

[[nodiscard]] core::Result<R3eFile> ParseR3e(std::span<const std::uint8_t> file);

struct CamNode
{
    std::array<float, 16> matrix{};
    core::Vec3 pos{};
    std::array<float, 4> quat{};
    std::vector<BspPosKey> posKeys;
    std::vector<BspRotKey> rotKeys;
};

struct CamTrack
{
    std::string name;
    float fov = 0.0f;
    float tdist = 0.0f;
    std::vector<CamNode> nodes;
};

struct CamDummy
{
    std::string objectName;
    std::string parentName;
    std::array<float, 16> matrix{};
    core::Vec3 pos{};
    std::array<float, 4> quat{};
    std::vector<BspPosKey> posKeys;
    std::vector<BspRotKey> rotKeys;
};

struct CamFile
{
    float version = 1.2f;
    std::uint32_t startFrame = 0;
    std::uint32_t endFrame = 0;
    std::vector<CamTrack> cameras;
    std::vector<CamDummy> dummies;
};

struct CamPoseSample
{
    core::Vec3 position{};
    core::Vec3 target{};
    float fov = 0.0f;
    core::Mat4 worldMatrix{};
    bool valid = false;
};

[[nodiscard]] core::Result<CamFile> ParseCam(std::span<const std::uint8_t> file);
[[nodiscard]] CamPoseSample EvaluateCamTrack(const CamFile& cam, std::size_t cameraIndex, float frame) noexcept;

inline constexpr float kDefaultCamFps = 30.0f;

struct CamSequenceSegment
{
    std::size_t cameraIndex = 0;
    std::string_view cameraName;
    float startFrame = 0.0f;
    float endFrame = 0.0f;
    float durationSec = 0.0f;
};

struct CamSequenceSample
{
    std::size_t segmentIndex = 0;
    std::size_t cameraIndex = 0;
    std::string_view cameraName;
    float localFrame = 0.0f;
    float segmentProgress = 0.0f;
    float totalDurationSec = 0.0f;
    CamPoseSample pose{};
    bool valid = false;
};

[[nodiscard]] std::int32_t FindCamTrackIndexByName(const CamFile& cam, std::string_view cameraName) noexcept;
[[nodiscard]] std::vector<CamSequenceSegment> BuildCamSequenceSegments(
    const CamFile& cam, std::span<const std::string_view> preferredCameraNames = {},
    float fps = kDefaultCamFps);
[[nodiscard]] CamSequenceSample SampleLobbyCameraSequence(
    const CamFile& cam, float elapsedSec, std::span<const std::string_view> cameraOrder = {},
    float fps = kDefaultCamFps, bool loop = true, float blendSeconds = 0.35f);

// Exact bit layout verified from native sub_8F4050 (RF_Online_415.bin.c:775003-775008).
enum MapHelperFlags : std::uint32_t
{
    kMapHelperMusic = 1u << 0,
    kMapHelperFogColor = 1u << 1,
    kMapHelperInterior = 1u << 2,
};

struct MapHelperRecord
{
    std::string name;
    std::uint32_t flags = 0;
    std::int32_t id = 0;
    std::uint32_t fogColor = 0;
    float fogStart = 0.0f;
    float fogEnd = 0.0f;
    core::Vec3 bbMin{};
    core::Vec3 bbMax{};
    std::array<float, 16> transform{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};

    // Inverse-transform AABB containment test matching native sub_8F3EF0.
    [[nodiscard]] bool ContainsPoint(const core::Vec3& worldPos) const noexcept;
};

struct MapHelperSpt
{
    std::vector<MapHelperRecord> records;
};

[[nodiscard]] core::Result<MapHelperSpt> ParseMapHelperSpt(std::span<const std::uint8_t> file);

struct RpkEntry
{
    std::string path; // Lowercase normalized with '/'
    std::size_t offset = 0;
    std::size_t size = 0;
};

struct RpkFile
{
    float version = 0.0f;
    std::vector<RpkEntry> files;
    std::unordered_map<std::string, std::size_t> pathIndex;

    // O(1) case-insensitive normalized path lookup matching native sub_8CF380.
    [[nodiscard]] const RpkEntry* Find(std::string_view relativePath) const;

    [[nodiscard]] std::span<const std::uint8_t> Slice(std::span<const std::uint8_t> archiveBytes,
                                                      const RpkEntry& entry) const noexcept
    {
        if (entry.offset > archiveBytes.size() || entry.size > archiveBytes.size() - entry.offset)
        {
            return {};
        }
        return archiveBytes.subspan(entry.offset, entry.size);
    }
};

[[nodiscard]] core::Result<RpkFile> ParseRpk(std::span<const std::uint8_t> bytes);
} // namespace synaptix::assets
