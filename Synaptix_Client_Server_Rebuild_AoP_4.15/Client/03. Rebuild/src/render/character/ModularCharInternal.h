#pragma once

#include "render/ModularCharacterRenderer.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace synaptix::render
{
namespace char_detail
{
struct SkinnedVertexGpu
{
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    std::uint8_t bones[4];
    float weights[4];
};
static_assert(sizeof(SkinnedVertexGpu) == 52);

struct ModularInstanceGpu
{
    float row0[4];
    float row1[4];
    float row2[4];
    std::uint32_t poseBaseBone;
    std::uint32_t upgradeLevel;
    float glowPhase;
    std::uint32_t flags; // bits 0..2=lod0/cloak/shield, bits 3..4=auraKind, bits 8..15=hitFlash8, bits 16..23=stealthAlpha8
};
static_assert(sizeof(ModularInstanceGpu) == 64);

struct FrameConstantsGpu
{
    core::Mat4 viewProj;
    float elapsedSeconds = 0.0f;
    float fogEnabled = 0.0f;
    float fogStart = 400.0f;
    float fogEnd = 2400.0f;
    float fogColor[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float cameraPos[4]{0.0f, 0.0f, 0.0f, 0.0f}; // xyz = camera pos, w = unused
    float envSunTint[4]{1.0f, 1.0f, 1.0f, 1.0f};  // xyz = sunTint, w = sunIntensity
    float envAmbientTint[4]{1.0f, 1.0f, 1.0f, 0.0f}; // xyz = ambientTint, w = envEnabled (0 or 1)
    float envSunDir[4]{0.424264f, 0.848528f, 0.318198f, 0.0f}; // xyz = light-to-sun dir, w = weatherBlend
};
static_assert(sizeof(FrameConstantsGpu) == 160);

struct CpuMeshBatch
{
    std::uint8_t raceCode = 0;
    std::uint8_t slot = 0;
    std::uint16_t itemId = 0;
    std::uint32_t textureIndex = 0;
    std::vector<SkinnedVertexGpu> vertices;
    std::vector<std::uint32_t> indices;
    std::uint32_t baseVertex = 0;
    std::uint32_t startIndex = 0;
    std::uint32_t indexCount = 0;
};

struct CpuTextureData
{
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    std::vector<std::uint8_t> pixels;
    std::uint32_t rowPitch = 4;
};

struct RaceRuntime
{
    bool valid = false;
    bool isSynthetic = false;
    assets::BoundSkeleton boundSkeleton;
    std::vector<std::string> boneNamesLower;
    std::array<assets::AnimationFile, kMaxAnimStates> animations;
    std::array<assets::BoundAnimation, kMaxAnimStates> boundAnimations;
    std::array<std::uint8_t, kMaxAnimStates> animAlias{0, 1, 2, 2, 2, 0, 0, 1, 0};
    std::array<std::int32_t, kMaxModularSlots> defaultBatchIndices{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    std::int32_t coalescedLodBatch = -1;
    std::uint8_t coalescedSlotMask = 0;
    std::array<std::unordered_map<std::uint16_t, std::uint32_t>, kMaxModularSlots> slotItemBatchLookup;
    std::unordered_map<std::uint16_t, std::uint32_t> itemBatchLookup;
};

struct PoseJob
{
    std::uint32_t poseSlot = 0;
    std::uint8_t raceCode = 0;
    std::uint8_t animState = 0;
    std::uint8_t prevAnimState = 0;
    float tick = 0.0f;
    float prevTick = 0.0f;
    float blendAlpha = 1.0f;
};

[[nodiscard]] std::string ToLowerAscii(std::string_view s);
[[nodiscard]] bool EqualsIgnoreCaseAscii(std::string_view candidate, std::string_view lowerTarget) noexcept;
} // namespace char_detail

struct ModularCharacterRenderer::Impl
{
    std::array<char_detail::RaceRuntime, kMaxActorCategories> races{};
    std::vector<char_detail::CpuMeshBatch> batches;
    std::vector<char_detail::CpuTextureData> textures;
    std::vector<char_detail::SkinnedVertexGpu> mergedVertices;
    std::vector<std::uint32_t> mergedIndices;

    std::vector<char_detail::PoseJob> poseJobs;
    std::vector<core::Mat4> sharedBonePalette;
    bool sharedPoseCacheDirty = true;
    bool sharedBoneGpuDirty = true;
    std::vector<core::Mat4> lod0BonePalette; // lod0Used * kMaxBonesPerSkeleton
    std::uint32_t lod0UsedCount = 0;
    std::vector<core::Mat4> poseScratch;
    std::vector<std::uint8_t> isLod0Mask;
    std::vector<std::pair<float, std::uint32_t>> lod0Candidates;
    std::vector<std::uint32_t> drawOrderByTexture;
    std::vector<std::vector<char_detail::ModularInstanceGpu>> batchInstances;
    std::array<DynamicPointLight, kMaxDynamicPointLights> dynamicLights{};
    std::uint32_t dynamicLightCount = 0;
    bool pointLightsDirty = true;
    float elapsedSeconds = 0.0f;
    bool fogEnabled = false;
    float fogColor[3]{0.0f, 0.0f, 0.0f};
    float fogStart = 400.0f;
    float fogEnd = 2400.0f;
    EnvironmentLightingState envLighting{};
    EnvironmentLightingState cachedEnvLighting{};
    EnvironmentTintResult cachedEnvTint{};
    bool hasCachedEnvTint = false;

    Impl();
    void RebuildSharedPoseCache();
    [[nodiscard]] const EnvironmentTintResult& GetCachedEnvTint() noexcept;
};

struct ModularCharacterRenderer::Gpu
{
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> layout;
    Microsoft::WRL::ComPtr<ID3D11Buffer> vb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ib;
    Microsoft::WRL::ComPtr<ID3D11Buffer> frameCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> pointLightCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> sharedBoneBuffer;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sharedBoneSrv;
    Microsoft::WRL::ComPtr<ID3D11Buffer> lod0BoneBuffer;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> lod0BoneSrv;
    Microsoft::WRL::ComPtr<ID3D11Buffer> instanceBuffer;
    std::uint32_t instanceCapacity = 0;
    std::uint32_t sharedBoneSlotCapacity = 0;
    std::uint32_t lod0BoneSlotCapacity = 0;
    std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> textureSrvs;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rs;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> dss;
    Microsoft::WRL::ComPtr<ID3D11BlendState> bs;
};
} // namespace synaptix::render
