#pragma once

#include "renderer/D3D11Types.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Synaptix::Renderer {

class D3D11FixedFunction {
public:
    struct ResolvedVertexStage {
        ID3D11InputLayout* inputLayout = nullptr;
        ID3D11VertexShader* vertexShader = nullptr;
        ID3D11Buffer* worldConstantBuffer = nullptr;
        UINT worldFirstConst = 0;
        UINT worldNumConsts = 0;
        ID3D11Buffer* passConstantBuffer = nullptr;
        bool isTransformed = false;
    };

    struct ResolvedPixelStage {
        ID3D11PixelShader* pixelShader = nullptr;
        ID3D11Buffer* constantBuffer = nullptr;
    };

    bool Init(ID3D11Device* device, std::string* outError = nullptr,
              RendererPerfCounters* perfCounters = nullptr,
              bool supportsCbOffsetting = false);
    void Shutdown();

    bool PrepareVertexOnly(ID3D11DeviceContext* ctx,
                           const VertexLayoutDesc& layout,
                           const ViewportDesc& viewport,
                           const FixedFunctionState& state,
                           ResolvedVertexStage& outStage,
                           uint64_t vsVersion = 0,
                           std::string* outError = nullptr,
                           uint64_t vsWorldVersion = 0,
                           bool progPsBound = false);
    bool PreparePixelOnly(ID3D11DeviceContext* ctx,
                          const FixedFunctionState& state,
                          uint32_t boundTextureMask,
                          ResolvedPixelStage& outStage,
                          uint64_t psVersion = 0);

    bool BindPipeline(ID3D11DeviceContext* ctx,
                      const VertexLayoutDesc& layout,
                      const ViewportDesc& viewport,
                      const FixedFunctionState& state,
                      std::string* outError = nullptr);
    bool BindVertexOnly(ID3D11DeviceContext* ctx,
                        const VertexLayoutDesc& layout,
                        const ViewportDesc& viewport,
                        const FixedFunctionState& state,
                        std::string* outError = nullptr);
    bool BindPixelOnly(ID3D11DeviceContext* ctx,
                       const FixedFunctionState& state);

    static bool CompileHlsl(const char* source,
                            size_t length,
                            const char* sourceName,
                            const char* entryPoint,
                            const char* target,
                            ID3DBlob** outBytecode,
                            std::string* outError = nullptr);

    void PrewarmCommonPermutations();

    // Persistent DXBC disk cache controls (Synaptix\Cache\ShaderCache_v1.bin by default)
    static void SetDiskCachePath(const wchar_t* filePath);
    static bool LoadDiskCache();
    static bool FlushDiskCache();
    static void ClearDiskCacheMemory();
    static size_t DiskCacheEntryCount();
    static uint64_t DiskCacheHits();
    static uint64_t DiskCacheMisses();

    uint64_t ShaderCompileCount() const { return shaderCompileCount_; }

private:
    struct FFVSKey {
        uint64_t layoutHash = 0;
        uint8_t lightingActive = 0;
        uint8_t maxLightCount = 0;
        uint8_t hasPointOrSpot = 0;
        uint8_t fogMode = 0;
        uint8_t rangeFog = 0;
        uint8_t activeStageMask = 0;
        uint8_t texGenMask = 0;
        uint8_t texTransformMask = 0;
        uint8_t normalizeNormals = 0;
        bool operator==(const FFVSKey& other) const;
    };

    struct CompiledVS {
        Microsoft::WRL::ComPtr<ID3D11VertexShader> shader;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
        VertexLayoutDesc layout{};
        FFVSKey key{};
        bool isTransformed = false;
        bool hasNormal = false;
        bool hasDiffuse = false;
        bool hasSpecular = false;
    };

    struct FixedFunctionStagePSKey {
        uint8_t colorOp = 0;
        uint8_t alphaOp = 0;
        uint8_t colorArg1 = 0;
        uint8_t colorArg2 = 0;
        uint8_t colorArg0 = 0;
        uint8_t alphaArg1 = 0;
        uint8_t alphaArg2 = 0;
        uint8_t alphaArg0 = 0;
        uint8_t texBound = 0;
        uint8_t writeTemp = 0;
    };

    struct FixedFunctionPSKey {
        FixedFunctionStagePSKey stages[kMaxTextureStages]{};
        uint8_t activeStageCount = 0;
        uint8_t specularEnable = 0;
        uint8_t alphaTestEnable = 0;
        uint8_t alphaFunc = 0;
        uint8_t fogEnable = 0;
        bool operator==(const FixedFunctionPSKey& other) const;
    };

    struct CompiledPS {
        Microsoft::WRL::ComPtr<ID3D11PixelShader> shader;
        FixedFunctionPSKey key{};
        bool isUber = false;
        bool readsTexFactor = false;
        bool readsAlphaRef = false;
        bool readsFogColor = false;
    };

    struct alignas(16) LightCBData {
        Float4 positionRange;
        Float4 directionType;
        Float4 diffuse;
        Float4 specular;
        Float4 ambient;
        Float4 attenSpot;
        Float4 spotAngles;
    };

    struct alignas(16) VSWorldConstantData {
        Float4x4 world;
    };

    struct alignas(16) VSPassConstantData {
        Float4x4 view;
        Float4x4 proj;
        Float4x4 texTransform[kMaxTextureStages];
        Float4 viewportParams;
        Float4 globalAmbient;
        Float4 matDiffuse;
        Float4 matAmbient;
        Float4 matSpecular;
        Float4 matEmissive;
        Float4 fogParams;
        uint32_t flags[4];
        uint32_t materialSrc[4];
        uint32_t texCoordIndex[4];
        uint32_t texTransformFlags[4];
        uint32_t vertexPresence[4];
        LightCBData lights[kMaxLights];
    };

    struct alignas(16) PSConstantData {
        uint32_t stageColorOp[4];
        uint32_t stageColorArg1[4];
        uint32_t stageColorArg2[4];
        uint32_t stageColorArg0[4];
        uint32_t stageAlphaOp[4];
        uint32_t stageAlphaArg1[4];
        uint32_t stageAlphaArg2[4];
        uint32_t stageAlphaArg0[4];
        uint32_t stageMisc[4];
        Float4 texFactor;
        Float4 fogColor;
        Float4 alphaTestParams;
        uint32_t fogAndStageFlags[4];
    };

    const CompiledVS* GetOrCreateVS(const VertexLayoutDesc& layout,
                                    const FixedFunctionState& state,
                                    bool progPsBound,
                                    std::string* outError);
    static FFVSKey BuildVSKey(const VertexLayoutDesc& layout,
                              const FixedFunctionState& state,
                              bool progPsBound);
    static uint64_t HashVSKey(const FFVSKey& key);
    static std::string BuildFixedFunctionVSHlsl(const VertexLayoutDesc& layout, const FFVSKey& key);
    const CompiledPS* GetOrCreatePS(const FixedFunctionState& state, uint32_t boundTextureMask);
    static FixedFunctionPSKey BuildPSKey(const FixedFunctionState& state, uint32_t boundTextureMask);
    static uint64_t HashPSKey(const FixedFunctionPSKey& key);
    static std::string BuildPSHlsl(const FixedFunctionPSKey& key,
                                   bool& outReadsTexFactor,
                                   bool& outReadsAlphaRef,
                                   bool& outReadsFogColor);
    bool CompileUberPS(std::string* outError);
    void UpdateVertexConstantBuffers(ID3D11DeviceContext* ctx,
                                     const ViewportDesc& viewport,
                                     const FixedFunctionState& state,
                                     bool isTransformed,
                                     bool hasNormal,
                                     bool hasDiffuse,
                                     bool hasSpecular,
                                     uint64_t vsPassVersion,
                                     uint64_t vsWorldVersion);
    void UpdatePixelConstantBuffer(ID3D11DeviceContext* ctx,
                                   const FixedFunctionState& state,
                                   uint32_t boundTextureMask,
                                   uint64_t psVersion);

    static constexpr uint32_t kPassCbPoolSize = 8u;
    struct PassCbSlot {
        Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
        VSPassConstantData data{};
        size_t bytes = 0;
        uint64_t hash = 0;
        uint64_t lastUsedSeq = 0;
        bool valid = false;
    };

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> vsWorldCBuffer_;
    static constexpr uint32_t kVsWorldRingBytes = 256u * 1024u;
    static constexpr uint32_t kVsWorldRingAlign = 256u;
    bool supportsCbOffsetting_ = false;
    Microsoft::WRL::ComPtr<ID3D11Buffer> vsWorldRingCBuffer_;
    uint32_t vsWorldRingOffset_ = 0;
    UINT activeVsWorldFirstConst_ = 0;
    UINT activeVsWorldNumConsts_ = 0;
    PassCbSlot passCbPool_[kPassCbPoolSize]{};
    ID3D11Buffer* activeVsPassBuffer_ = nullptr;
    uint64_t passCbUseSeq_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> psCBuffer_;
    CompiledPS uberPS_{};
    std::unordered_map<uint64_t, std::vector<CompiledVS>> vsCache_;
    std::unordered_map<uint64_t, std::vector<CompiledPS>> psCache_;
    VertexLayoutDesc lastVsLayout_{};
    FFVSKey lastVsKey_{};
    const CompiledVS* lastVsLookupPtr_ = nullptr;
    bool hasLastVsLookup_ = false;
    uint64_t lastVsLookupPassVersion_ = 0;
    bool lastVsLookupProgPs_ = false;
    FixedFunctionPSKey lastPsKey_{};
    const CompiledPS* lastPsLookupPtr_ = nullptr;
    bool hasLastPsLookup_ = false;
    uint64_t lastPsLookupVersion_ = 0;
    uint32_t lastPsLookupTexMask_ = 0;
    struct PsLookupCacheSlot {
        uint64_t version = 0;
        uint32_t texMask = 0;
        const CompiledPS* ptr = nullptr;
    };
    static constexpr uint32_t kPsLookupCacheSize = 4u;
    PsLookupCacheSlot psLookupCache_[kPsLookupCacheSize]{};
    uint32_t psLookupCacheNext_ = 0;
    bool lastPsUsedUber_ = false;
    uint32_t lastPsTexFactorArgb_ = 0;
    uint32_t lastPsFogColorArgb_ = 0;
    uint8_t lastPsAlphaRef_ = 0;

    VSWorldConstantData lastUploadedVsWorld_{};
    VSPassConstantData stagedVsPass_{};
    PSConstantData lastUploadedPs_{};
    LightDesc cachedLights_[kMaxLights]{};
    bool cachedLightEnabled_[kMaxLights]{};
    ViewportDesc lastVsViewport_{};
    uint32_t lastVsFlagsMask_ = 0;
    uint64_t lastVsWorldVersion_ = 0;
    uint64_t lastVsPassVersion_ = 0;
    uint64_t lastPsVersion_ = 0;
    uint32_t lastPsBoundTexMask_ = 0;
    bool hasLastVsWorld_ = false;
    bool hasLastVsPass_ = false;
    bool hasLastPs_ = false;
    uint64_t shaderCompileCount_ = 0;
    RendererPerfCounters* perfCounters_ = nullptr;
};

} // namespace Synaptix::Renderer
