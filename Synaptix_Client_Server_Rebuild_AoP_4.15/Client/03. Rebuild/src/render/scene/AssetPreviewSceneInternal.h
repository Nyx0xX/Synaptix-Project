#pragma once

#include "render/AssetPreviewScene.h"

#include "assets/DdsFile.h"
#include "assets/MapFiles.h"
#include "assets/ModelFiles.h"
#include "assets/RfsArchive.h"
#include "core/File.h"
#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include "renderer/D3D11Formats.h"
#include "renderer/D3D11StateCache.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::render::scene_detail
{
namespace sr = Synaptix::Renderer;
namespace fs = std::filesystem;

inline constexpr float kAlphaTestRefNative = 8.0f / 255.0f;

extern const std::string_view kPreviewHlsl;

inline void ExpandAabb(core::Vec3& mn, core::Vec3& mx, bool& hasBounds, const core::Vec3& p) noexcept
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
    {
        return;
    }
    if (!hasBounds)
    {
        mn = p;
        mx = p;
        hasBounds = true;
        return;
    }
    mn.x = (std::min)(mn.x, p.x);
    mn.y = (std::min)(mn.y, p.y);
    mn.z = (std::min)(mn.z, p.z);
    mx.x = (std::max)(mx.x, p.x);
    mx.y = (std::max)(mx.y, p.y);
    mx.z = (std::max)(mx.z, p.z);
}

[[nodiscard]] inline float AabbMaxExtent(const core::Vec3& mn, const core::Vec3& mx) noexcept
{
    return (std::max)({mx.x - mn.x, mx.y - mn.y, mx.z - mn.z});
}

struct PreviewVertex
{
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float nx = 0.0f, ny = 1.0f, nz = 0.0f;
    float u = 0.0f, v = 0.0f;
    float lu = 0.0f, lv = 0.0f;
    std::uint32_t color = 0xFFFFFFFFu;
};

struct CpuMipLevel
{
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    std::uint32_t rowPitch = 4;
    std::vector<std::uint8_t> pixels;
};

struct CpuTexture
{
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
    std::uint32_t rowPitch = 4;
    std::vector<std::uint8_t> pixels;
    std::vector<CpuMipLevel> mips;
};

[[nodiscard]] inline std::uint32_t ResolveR3mSurfaceTexId(std::int32_t surface,
                                                          std::span<const std::uint32_t> texIds,
                                                          std::uint32_t fallback = 0u) noexcept
{
    if (surface >= 1 && static_cast<std::size_t>(surface) <= texIds.size())
    {
        return texIds[static_cast<std::size_t>(surface - 1)];
    }
    return fallback;
}

[[nodiscard]] inline std::int32_t ParseSkyMaterialOrder(std::string_view matName) noexcept
{
    const std::size_t under = matName.find_last_of('_');
    if (under == std::string_view::npos || under + 1u >= matName.size())
    {
        return 0;
    }
    std::int32_t val = 0;
    for (std::size_t i = under + 1u; i < matName.size(); ++i)
    {
        const char ch = matName[i];
        if (ch < '0' || ch > '9')
        {
            return 0;
        }
        val = val * 10 + static_cast<std::int32_t>(ch - '0');
    }
    return val;
}

inline constexpr std::uint32_t kR3mLayerLava = 0x00000004u;
inline constexpr std::uint32_t kR3mLayerScrollU = 0x00000010u;
inline constexpr std::uint32_t kR3mLayerScrollV = 0x00000020u;
inline constexpr std::uint32_t kR3mLayerRotate = 0x00000040u;
inline constexpr std::uint32_t kR3mLayerScale = 0x00000080u;
inline constexpr std::uint32_t kR3mLayerAlphaFlicker = 0x00000400u;
inline constexpr std::uint32_t kR3mLayerAniTexture = 0x00000800u;
inline constexpr std::uint32_t kR3mLayerEnvBump = 0x00008000u;

constexpr float FixedShortToFloat(std::int16_t s) noexcept
{
    return static_cast<float>(s) / 256.0f;
}

struct R3mLayerAnim
{
    std::uint32_t flags = 0;
    std::uint32_t alphaType = 0;
    std::uint32_t argb = 0xFFFFFFFFu;
    float scrollU = 0.0f;
    float scrollV = 0.0f;
    float rotateSpeed = 0.0f;
    float lavaWave = 0.0f;
    float lavaSpeed = 0.0f;
    float scaleStart = 1.0f;
    float scaleEnd = 1.0f;
    float scaleSpeed = 0.0f;
    float alphaFlicker = 0.0f;
    float alphaFlickerMin = 0.0f;
    float alphaFlickerMax = 1.0f;
    float aniTexFrames = 0.0f;
    float aniTexSpeed = 0.0f;
    bool isOverlayLayer = false;
    bool texClamp = false;
    bool zWrite = false;
    bool alphaSort = false;
    bool uvEnv = false;
    std::int32_t skyOrder = 0;

    [[nodiscard]] bool HasAnimatedUvOrFlicker() const noexcept
    {
        constexpr std::uint32_t kMask =
            kR3mLayerLava | kR3mLayerScrollU | kR3mLayerScrollV | kR3mLayerRotate | kR3mLayerScale |
            kR3mLayerAlphaFlicker | kR3mLayerAniTexture;
        return (flags & kMask) != 0u;
    }

    [[nodiscard]] bool NeedsMaterialCb() const noexcept
    {
        return isOverlayLayer || HasAnimatedUvOrFlicker() || ((flags & assets::kR3mLayerWater) != 0u);
    }
};

[[nodiscard]] R3mLayerAnim BuildLayerAnim(const assets::R3mLayer& layer, bool isOverlay) noexcept;

struct DrawBatch
{
    std::uint32_t indexStart = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t diffuseTex = 0;
    std::uint32_t lightmapTex = 1;
    std::uint32_t detailTex = 0;
    float detailScale = 1.0f;
    bool useLightmap = false;
    bool transparent = false;
    bool isCharacter = false;
    bool isEbpProp = false;
    bool hasBspLeafLink = false;
    bool hasBounds = false;
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
    R3mLayerAnim anim{};
};

struct MaterialAnimConstants
{
    float uvOffsetRot[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float lavaAndSheet[4]{0.0f, 0.0f, 1.0f, 1.0f};
    float sheetOffsetTint[4]{0.0f, 0.0f, 1.0f, 0.0f};
    float layerColorDetail[4]{1.0f, 1.0f, 1.0f, 0.0f};
    float extraParams[4]{1.0f, 1.0f, 0.0f, 0.0f};
};
static_assert(sizeof(MaterialAnimConstants) == 80);

[[nodiscard]] MaterialAnimConstants ComputeMaterialAnimConstants(const R3mLayerAnim& anim, float elapsedSec,
                                                                 bool useLightmap = false, bool hasDetail = false,
                                                                 float detailScale = 1.0f) noexcept;
[[nodiscard]] sr::BlendStateDesc MakeBlendStateForAlphaType(bool transparent, std::uint32_t alphaType) noexcept;
[[nodiscard]] bool CreateTexture2DWithMips(ID3D11Device* device, const CpuTexture& cpu,
                                           Microsoft::WRL::ComPtr<ID3D11Texture2D>& outTex,
                                           Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outSrv) noexcept;

struct EbpMeshSubBatch
{
    DrawBatch batch{};
    std::uint16_t objectId = 0;
    bool isAnimObj = false;
};

struct EbpMeshDef
{
    std::vector<EbpMeshSubBatch> subBatches;
    std::optional<std::uint32_t> trackSetIdx;
    core::Vec3 localMin{};
    core::Vec3 localMax{};
    bool hasBounds = false;
    float fadeStart = 0.0f;
    float fadeEnd = 0.0f;
    std::uint16_t flag = 0;
    bool valid = false;
};

struct EbpInstanceRecord
{
    std::uint16_t defIndex = 0;
    core::Mat4 world{};
    core::Vec3 worldPos{};
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
    bool hasBounds = false;
    std::array<float, 4> groundTint{1.0f, 1.0f, 1.0f, 1.0f};
};

struct EbpInstanceGpu
{
    float worldRow0[4]{};
    float worldRow1[4]{};
    float worldRow2[4]{};
    float worldRow3[4]{};
    float tintFade[4]{1.0f, 1.0f, 1.0f, 1.0f};
};
static_assert(sizeof(EbpInstanceGpu) == 80);

struct PreviewConstants
{
    float viewProjection[16]{};
    float world[16]{};
    float lightDir[4]{};
    float params[4]{};
    float fogColor[4]{};
    float fogParams[4]{};
    float cameraPos[4]{};
    float timeParams[4]{};
    float envSunTint[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float envSkyTint[4]{1.0f, 1.0f, 1.0f, 0.0f};
};
static_assert(sizeof(PreviewConstants) % 16 == 0, "PreviewConstants must be 16-byte aligned for D3D11 cbuffer");
static_assert(sizeof(PreviewConstants) == 256, "PreviewConstants layout must match HLSL cbuffer PreviewConstants");

[[nodiscard]] core::Mat4 IdentityMat() noexcept;
[[nodiscard]] core::Mat4 MatFromArray(const std::array<float, 16>& values) noexcept;
[[nodiscard]] core::Vec3 TransformPoint(const core::Vec3& p, const core::Mat4& m) noexcept;
[[nodiscard]] core::Vec3 TransformVector(const core::Vec3& v, const core::Mat4& m) noexcept;
[[nodiscard]] core::Vec3 NormalizeSafe(const core::Vec3& v, const core::Vec3& fallback = {0.0f, 1.0f, 0.0f}) noexcept;
bool InvertMatrix(const core::Mat4& src, core::Mat4& dst) noexcept;
[[nodiscard]] core::Mat4 MatrixFromQuaternion(const std::array<float, 4>& q) noexcept;
core::Mat4 BuildBspObjectWorldMatrix(const std::vector<assets::BspAniObject>& objects, std::size_t index,
                                     std::vector<core::Mat4>& cache, std::vector<bool>& done);

struct AnimatedTrackNode
{
    std::uint16_t parent = 0;
    std::int32_t frames = 0;
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    std::array<float, 4> scaleQuat{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 3> pos{};
    std::array<float, 4> quat{0.0f, 0.0f, 0.0f, 1.0f};
    std::vector<assets::BspPosKey> posKeys;
    std::vector<assets::BspRotKey> rotKeys;
    std::vector<assets::BspScaleKey> scaleKeys;
    bool hasAnim = false;
    bool chainAnimated = false;
};

struct AnimatedTrackSet
{
    std::vector<AnimatedTrackNode> nodes;
};

struct AnimatedR3eDraw
{
    std::uint32_t trackSetIdx = 0;
    std::uint16_t objectId = 0;
    core::Mat4 placementWorld{};
    bool isSky = false;
    bool isBspObject = false;
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
    bool hasBounds = false;
    DrawBatch batch{};
};

struct R3eMaterialLayerGpu
{
    std::uint32_t diffuseTex = 0;
    std::uint32_t detailTex = 0;
    float detailScale = 1.0f;
    std::int32_t skyOrder = 0;
    R3mLayerAnim anim{};
};

struct EffectMeshGroup
{
    std::uint16_t objectId = 0;
    bool animated = false;
    DrawBatch batch{};
};

struct EffectMeshAsset
{
    AnimatedTrackSet trackSet;
    std::vector<EffectMeshGroup> groups;
    core::Vec3 boundsMin{};
    core::Vec3 boundsMax{};
    bool hasBounds = false;
};

[[nodiscard]] core::Mat4 MatrixFromQuaternionNegW(float x, float y, float z, float w) noexcept;
[[nodiscard]] std::array<float, 4> SlerpQuatR3(const std::array<float, 4>& a, const std::array<float, 4>& b,
                                               float alpha) noexcept;
[[nodiscard]] core::Mat4 EvaluateSingleAniNode(const AnimatedTrackNode& node, float nowFrame) noexcept;
[[nodiscard]] core::Mat4 SwapMaxColumns1And2(core::Mat4 m) noexcept;
[[nodiscard]] core::Mat4 EvaluateR3eObjectMatrix(const std::vector<AnimatedTrackNode>& nodes, std::uint16_t id,
                                                 float frame30) noexcept;
[[nodiscard]] AnimatedTrackSet ParseR3eTrackNodes(const assets::R3eFile& r3e);

[[nodiscard]] std::string ToLowerAscii(std::string_view text);
[[nodiscard]] std::string StemLower(std::string_view text);
[[nodiscard]] bool ContainsAsciiICase(std::string_view haystack, std::string_view needle);
[[nodiscard]] std::optional<fs::path> FindFileCaseInsensitive(const fs::path& dir, std::string_view filename);
[[nodiscard]] std::optional<CpuTexture> DecodeDdsToCpu(std::span<const std::uint8_t> rawBytes);
[[nodiscard]] CpuTexture MakeSolidTexture(std::uint8_t b, std::uint8_t g, std::uint8_t r, std::uint8_t a);
[[nodiscard]] core::Result<fs::path> ResolveBspPath(const fs::path& clientRoot, std::string_view spec);
} // namespace synaptix::render::scene_detail

namespace synaptix::render
{
struct AssetPreviewScene::Impl
{
    std::vector<scene_detail::CpuTexture> textures; // [0] = 1x1 white, [1] = 1x1 neutral gray (0.5), [2..] = loaded textures
    std::vector<scene_detail::PreviewVertex> mapVertices;
    std::vector<std::uint32_t> mapIndices;
    std::vector<scene_detail::DrawBatch> mapBatches;

    std::vector<scene_detail::PreviewVertex> skyVertices;
    std::vector<std::uint32_t> skyIndices;
    std::vector<scene_detail::DrawBatch> skyBatches;

    std::vector<scene_detail::PreviewVertex> charVertices;
    std::vector<std::uint32_t> charIndices;
    std::vector<scene_detail::DrawBatch> charBatches;

    assets::CamFile camFile{};
    std::vector<scene_detail::AnimatedTrackSet> animTrackSets;
    std::vector<scene_detail::PreviewVertex> animVertices;
    std::vector<std::uint32_t> animIndices;
    std::vector<scene_detail::AnimatedR3eDraw> animDraws;

    std::vector<scene_detail::EffectMeshAsset> effectMeshes;
    std::vector<scene_detail::PreviewVertex> effectVertices;
    std::vector<std::uint32_t> effectIndices;
    std::vector<EffectEntityInstance> activeEffects;
    bool dirtyEffectGpu = false;

    assets::BspFile cullBsp{};
    assets::EbpFile cullEbp{};
    std::vector<scene_detail::PreviewVertex> ebpVertices;
    std::vector<std::uint32_t> ebpIndices;
    std::vector<scene_detail::EbpMeshDef> ebpDefs;
    std::vector<scene_detail::EbpInstanceRecord> ebpInstances;
    mutable std::vector<std::uint8_t> visibleEbpMarkScratch;
    bool hasSky2 = false;
    std::vector<scene_detail::PreviewVertex> skyDomeVertices;
    std::vector<std::uint32_t> skyDomeIndices;
    std::vector<std::vector<std::uint32_t>> bspMatGroupToBatches;
    mutable std::vector<std::uint16_t> visibleLeavesScratch;
    mutable std::vector<std::uint8_t> visibleBatchMarkScratch;
    mutable core::Mat4 cachedCullViewProj{};
    mutable core::Vec3 cachedCullCamPos{};
    mutable core::Frustum cachedCullFrustum{};
    mutable std::uint32_t cachedVisLeavesCount = 0;
    mutable bool hasCachedCullState = false;
    mutable std::uint32_t lastVisibleDrawBatches = 0;
    mutable std::uint32_t lastCulledDrawBatches = 0;
    mutable std::uint32_t lastVisibleBspLeaves = 0;
    mutable std::uint32_t lastEffectR3eDraws = 0;
    bool frustumCullingEnabled = true;

    core::Vec3 mapFocusCenter{};
    float mapFocusRadius = 500.0f;
    core::Vec3 charCenter{};
    core::Vec3 charMin{};
    core::Vec3 charMax{};
    core::Vec3 charWorldOffset{};
    float charRadius = 25.0f;

    std::uint32_t mapDiffuseCount = 0;
    std::uint32_t mapLightmapCount = 0;
    std::uint32_t ebpPropsLoaded = 0;
    std::uint32_t animatedMaterialCount = 0;
    std::uint32_t overlayBatchCount = 0;
    assets::MapHelperSpt mapHelpers{};
    bool inInteriorZone = false;
    bool hasBaseFog = false;
    float baseFogStart = 400.0f;
    float baseFogEnd = 4500.0f;
    std::array<float, 3> baseFogRgb{0.55f, 0.65f, 0.78f};
    bool hasFog = false;
    float fogStart = 400.0f;
    float fogEnd = 4500.0f;
    std::array<float, 3> fogRgb{0.55f, 0.65f, 0.78f};
    EnvironmentLightingState envLighting{};
    EnvironmentLightingState cachedEnvLighting{};
    bool cachedEffectiveInterior = false;
    EnvironmentTintResult cachedEnvTint{};
    bool hasCachedEnvTint = false;
    SkyAtmosphereParams skyAtmosphere{};
    bool hasSkyAtmosphere = false;
    std::vector<AniObjectEventState> aniEventStates;
    WorldBlockStreamer worldStreamer{};
    std::uint32_t charMeshCount = 0;
    std::uint32_t charTexCount = 0;
    bool hasMap = false;
    bool hasCharacter = false;
    bool dirtyGpu = false;

    std::array<DynamicPointLight, kMaxDynamicPointLights> dynamicLights{};
    std::uint32_t dynamicLightCount = 0;
    bool pointLightsDirty = true;
    float elapsedSeconds = 0.0f;

    void FillTimeConstants(scene_detail::PreviewConstants& constants, float elapsedSec) const noexcept
    {
        constants.timeParams[0] = elapsedSec;
        constants.timeParams[1] = static_cast<float>(dynamicLightCount);
        constants.timeParams[2] = 0.0f;
        constants.timeParams[3] = 0.0f;
    }

    void EnsureDefaultTextures()
    {
        if (textures.size() < 2)
        {
            textures.clear();
            textures.push_back(scene_detail::MakeSolidTexture(255, 255, 255, 255)); // 0: white diffuse
            textures.push_back(scene_detail::MakeSolidTexture(128, 128, 128, 255)); // 1: neutral 0.5 lightmap (x2 = 1.0)
        }
    }

    std::uint32_t AddTexture(std::optional<scene_detail::CpuTexture> decoded, std::uint32_t fallbackIdx)
    {
        if (!decoded)
        {
            return fallbackIdx;
        }
        const auto id = static_cast<std::uint32_t>(textures.size());
        textures.push_back(std::move(*decoded));
        return id;
    }

    [[nodiscard]] std::vector<std::vector<scene_detail::R3eMaterialLayerGpu>> DecodeR3eMaterialLayers(
        std::span<const std::uint8_t> r3mBytes, std::span<const std::uint8_t> r3tBytes,
        std::uint32_t& outFirstTexId);

    void ClearMap()
    {
        mapVertices.clear();
        mapIndices.clear();
        mapBatches.clear();
        skyVertices.clear();
        skyIndices.clear();
        skyBatches.clear();
        animTrackSets.clear();
        animVertices.clear();
        animIndices.clear();
        animDraws.clear();
        aniEventStates.clear();
        cullBsp = {};
        cullEbp = {};
        ebpVertices.clear();
        ebpIndices.clear();
        ebpDefs.clear();
        ebpInstances.clear();
        visibleEbpMarkScratch.clear();
        hasSky2 = false;
        skyDomeVertices.clear();
        skyDomeIndices.clear();
        bspMatGroupToBatches.clear();
        visibleLeavesScratch.clear();
        visibleBatchMarkScratch.clear();
        hasCachedCullState = false;
        cachedVisLeavesCount = 0;
        lastVisibleDrawBatches = 0;
        lastCulledDrawBatches = 0;
        lastVisibleBspLeaves = 0;
        lastEffectR3eDraws = 0;
        camFile = {};
        mapHelpers = {};
        inInteriorZone = false;
        mapDiffuseCount = 0;
        mapLightmapCount = 0;
        ebpPropsLoaded = 0;
        animatedMaterialCount = 0;
        overlayBatchCount = 0;
        hasBaseFog = false;
        baseFogStart = 400.0f;
        baseFogEnd = 4500.0f;
        baseFogRgb = {0.55f, 0.65f, 0.78f};
        hasFog = false;
        fogStart = 400.0f;
        fogEnd = 4500.0f;
        fogRgb = {0.55f, 0.65f, 0.78f};
        hasMap = false;
    }
    void LoadMapEbpInstanced(const assets::BspFile& bsp, const std::filesystem::path& clientRoot,
                             const std::filesystem::path& dir, const std::string& stem);
    void BuildSkyDomeGeometry();
    void ClearCharacter() noexcept;
    [[nodiscard]] core::Vec3 ComputeMapGroundPoint() const noexcept;
    void UpdateCombinedPlacement();
    void SortMapBatchesForStateOrder();
    [[nodiscard]] const EnvironmentTintResult& GetCachedEnvTint() noexcept;
};

struct AssetPreviewScene::Gpu
{
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vsInstanced;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayoutInstanced;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
    Microsoft::WRL::ComPtr<ID3D11Buffer> materialAnimCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> pointLightCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mapVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mapIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> skyVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> skyIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> skyDomeVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> skyDomeIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ebpVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ebpIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ebpInstanceVb;
    std::uint32_t ebpInstanceCap = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> charVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> charIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> animVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> animIb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> effectVb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> effectIb;
    std::vector<Microsoft::WRL::ComPtr<ID3D11Texture2D>> textures;
    std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> srvs;
    scene_detail::sr::D3D11StateCache states;

    void RenderEbpInstanced(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                            const core::Vec3& cameraPos, const core::Frustum& frustum, bool useBspLeaves,
                            float elapsedSec, std::uint32_t& visibleCount, std::uint32_t& culledCount);
    void RenderSkyDome(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                       const core::Vec3& cameraPos, float elapsedSec);
    void RenderScene(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                     const core::Vec3& cameraPos, float elapsedSec, bool includeCharacter);
};
} // namespace synaptix::render
