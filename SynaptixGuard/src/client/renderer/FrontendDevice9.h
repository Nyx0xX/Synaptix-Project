#pragma once

#include "renderer/D3D11Renderer.h"
#include "renderer/D3D9Mapping.h"
#include "renderer/D3D9StateSnapshot.h"
#include "renderer/FrontendResources9.h"

#include <d3d9.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <map>
#include <unordered_map>
#include <vector>
#include <string>

namespace Synaptix::Client::Renderer {

struct DeviceCreateConfig {
    IDirect3D9* parentDirect3D = nullptr;
    UINT adapter = 0;
    D3DDEVTYPE deviceType = D3DDEVTYPE_HAL;
    HWND focusWindow = nullptr;
    DWORD behaviorFlags = 0;
    D3DPRESENT_PARAMETERS presentParams{};
    D3DCAPS9 caps{};
    bool enableDebugLayer = false;
    int forcePresentInterval = -1;
    UnimplementedCallback unimplementedLog = nullptr;
};

class FrontendDevice9 final : public IDirect3DDevice9 {
public:
    FrontendDevice9();
    ~FrontendDevice9();

    HRESULT Initialize(const DeviceCreateConfig& config,
                       D3DPRESENT_PARAMETERS* ioPresentParams,
                       std::string* outError = nullptr);

    void CaptureStateBlock(D3D9StateSnapshot& target, const D3D9StateMask& mask) const;
    void ApplyStateBlock(const D3D9StateSnapshot& source, const D3D9StateMask& mask);

    D3D11Renderer* Backend() const { return tracker_ ? tracker_->backend.get() : nullptr; }
    uint32_t ActiveDefaultPoolCount() const { return tracker_ ? tracker_->userDefaultPoolCount.load() : 0u; }
    void SetTimingEnabled(bool enabled);
    void SetSuppressBridgeTiming(bool suppress);
    void BeginSceneScale(float scale);
    void ResolveSceneScale();
    float SceneScale() const;
    bool BackBufferSize(uint32_t& outWidth, uint32_t& outHeight) const;
    void SetForceAnisotropic16x(bool enabled);
    void PrewarmShaders();
    bool QueryD3D11Handles(ID3D11Device** outDevice, ID3D11DeviceContext** outContext, ID3D11RenderTargetView** outBackBufferRtv);
    void BeginImGuiDX11Pass();
    void EndImGuiDX11Pass();
    void SetCommandRingEnabled(bool enabled);
    bool IsCommandRingEnabled() const;
    void DrainCommandRing();
    void BeginCrowdPass();
    void EndCrowdPass();
    void FlushCrowdPass();
    uint32_t UploadCrowdBones(const D3DMATRIX* matrices, uint32_t matrixCount);
    void ResetCrowdBones();
    bool SubmitCrowdBatch(const struct BridgeCrowdMeshPacket& packet,
                          const struct BridgeCrowdInstance* instances,
                          uint32_t instanceCount);
    float* AcquireDirectCrowdBonePtr(uint32_t vec4Count, uint32_t* outBoneOffset = nullptr);
    void   CommitDirectCrowdBoneForD3D9(uint32_t boneOffset, uint32_t vec4Count);
    void   SetCrowdCaptureSink(struct BridgeCrowdDirectDrawInfo* outDraws,
                               uint32_t maxDraws, uint32_t* outCount, bool* outSawFallback);
    bool   AppendCrowdDirectInstance(uint32_t bucketIdx, uint32_t baseOffset, uint32_t boneOffset);
    uint32_t GetCrowdFlushEpoch() const noexcept { return crowdFlushEpoch_; }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IDirect3DDevice9 (slots 3..118)
    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override;
    UINT STDMETHODCALLTYPE GetAvailableTextureMem() override;
    HRESULT STDMETHODCALLTYPE EvictManagedResources() override;
    HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D9** ppD3D9) override;
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS9* pCaps) override;
    HRESULT STDMETHODCALLTYPE GetDisplayMode(UINT iSwapChain, D3DDISPLAYMODE* pMode) override;
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT XHotSpot, UINT YHotSpot, IDirect3DSurface9* pCursorBitmap) override;
    void STDMETHODCALLTYPE SetCursorPosition(int X, int Y, DWORD Flags) override;
    BOOL STDMETHODCALLTYPE ShowCursor(BOOL bShow) override;
    HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS* pPresentationParameters, IDirect3DSwapChain9** pSwapChain) override;
    HRESULT STDMETHODCALLTYPE GetSwapChain(UINT iSwapChain, IDirect3DSwapChain9** pSwapChain) override;
    UINT STDMETHODCALLTYPE GetNumberOfSwapChains() override;
    __declspec(noinline) HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS* pPresentationParameters) override;
    __declspec(noinline) HRESULT STDMETHODCALLTYPE Present(const RECT* pSourceRect, const RECT* pDestRect, HWND hDestWindowOverride, const RGNDATA* pDirtyRegion) override;
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9** ppBackBuffer) override;
    HRESULT STDMETHODCALLTYPE GetRasterStatus(UINT iSwapChain, D3DRASTER_STATUS* pRasterStatus) override;
    HRESULT STDMETHODCALLTYPE SetDialogBoxMode(BOOL bEnableDialogs) override;
    void STDMETHODCALLTYPE SetGammaRamp(UINT iSwapChain, DWORD Flags, const D3DGAMMARAMP* pRamp) override;
    void STDMETHODCALLTYPE GetGammaRamp(UINT iSwapChain, D3DGAMMARAMP* pRamp) override;
    HRESULT STDMETHODCALLTYPE CreateTexture(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DTexture9** ppTexture, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateVolumeTexture(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DVolumeTexture9** ppVolumeTexture, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateCubeTexture(UINT EdgeLength, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DCubeTexture9** ppCubeTexture, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateVertexBuffer(UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, IDirect3DVertexBuffer9** ppVertexBuffer, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateIndexBuffer(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DIndexBuffer9** ppIndexBuffer, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateRenderTarget(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Lockable, IDirect3DSurface9** ppSurface, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE CreateDepthStencilSurface(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Discard, IDirect3DSurface9** ppSurface, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DSurface9* pSourceSurface, const RECT* pSourceRect, IDirect3DSurface9* pDestinationSurface, const POINT* pDestPoint) override;
    HRESULT STDMETHODCALLTYPE UpdateTexture(IDirect3DBaseTexture9* pSourceTexture, IDirect3DBaseTexture9* pDestinationTexture) override;
    HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DSurface9* pRenderTarget, IDirect3DSurface9* pDestSurface) override;
    HRESULT STDMETHODCALLTYPE GetFrontBufferData(UINT iSwapChain, IDirect3DSurface9* pDestSurface) override;
    __declspec(noinline) HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DSurface9* pSourceSurface, const RECT* pSourceRect, IDirect3DSurface9* pDestSurface, const RECT* pDestRect, D3DTEXTUREFILTERTYPE Filter) override;
    HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DSurface9* pSurface, const RECT* pRect, D3DCOLOR color) override;
    HRESULT STDMETHODCALLTYPE CreateOffscreenPlainSurface(UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9** ppSurface, HANDLE* pSharedHandle) override;
    HRESULT STDMETHODCALLTYPE SetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9* pRenderTarget) override;
    HRESULT STDMETHODCALLTYPE GetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9** ppRenderTarget) override;
    HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DSurface9* pNewZStencil) override;
    HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface9** ppZStencilSurface) override;
    HRESULT STDMETHODCALLTYPE BeginScene() override;
    __declspec(noinline) HRESULT STDMETHODCALLTYPE EndScene() override;
    HRESULT STDMETHODCALLTYPE Clear(DWORD Count, const D3DRECT* pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) override;
    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* pMatrix) override;
    HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX* pMatrix) override;
    HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* pMatrix) override;
    HRESULT STDMETHODCALLTYPE SetViewport(const D3DVIEWPORT9* pViewport) override;
    HRESULT STDMETHODCALLTYPE GetViewport(D3DVIEWPORT9* pViewport) override;
    HRESULT STDMETHODCALLTYPE SetMaterial(const D3DMATERIAL9* pMaterial) override;
    HRESULT STDMETHODCALLTYPE GetMaterial(D3DMATERIAL9* pMaterial) override;
    HRESULT STDMETHODCALLTYPE SetLight(DWORD Index, const D3DLIGHT9* pLight) override;
    HRESULT STDMETHODCALLTYPE GetLight(DWORD Index, D3DLIGHT9* pLight) override;
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD Index, BOOL Enable) override;
    HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD Index, BOOL* pEnable) override;
    HRESULT STDMETHODCALLTYPE SetClipPlane(DWORD Index, const float* pPlane) override;
    HRESULT STDMETHODCALLTYPE GetClipPlane(DWORD Index, float* pPlane) override;
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE State, DWORD Value) override;
    HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE State, DWORD* pValue) override;
    HRESULT STDMETHODCALLTYPE CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9** ppSB) override;
    HRESULT STDMETHODCALLTYPE BeginStateBlock() override;
    __declspec(noinline) HRESULT STDMETHODCALLTYPE EndStateBlock(IDirect3DStateBlock9** ppSB) override;
    HRESULT STDMETHODCALLTYPE SetClipStatus(const D3DCLIPSTATUS9* pClipStatus) override;
    HRESULT STDMETHODCALLTYPE GetClipStatus(D3DCLIPSTATUS9* pClipStatus) override;
    HRESULT STDMETHODCALLTYPE GetTexture(DWORD Stage, IDirect3DBaseTexture9** ppTexture) override;
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD Stage, IDirect3DBaseTexture9* pTexture) override;
    HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD* pValue) override;
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) override;
    HRESULT STDMETHODCALLTYPE GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD* pValue) override;
    HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) override;
    HRESULT STDMETHODCALLTYPE ValidateDevice(DWORD* pNumPasses) override;
    HRESULT STDMETHODCALLTYPE SetPaletteEntries(UINT PaletteNumber, const PALETTEENTRY* pEntries) override;
    HRESULT STDMETHODCALLTYPE GetPaletteEntries(UINT PaletteNumber, PALETTEENTRY* pEntries) override;
    HRESULT STDMETHODCALLTYPE SetCurrentTexturePalette(UINT PaletteNumber) override;
    HRESULT STDMETHODCALLTYPE GetCurrentTexturePalette(UINT* PaletteNumber) override;
    HRESULT STDMETHODCALLTYPE SetScissorRect(const RECT* pRect) override;
    HRESULT STDMETHODCALLTYPE GetScissorRect(RECT* pRect) override;
    HRESULT STDMETHODCALLTYPE SetSoftwareVertexProcessing(BOOL bSoftware) override;
    BOOL STDMETHODCALLTYPE GetSoftwareVertexProcessing() override;
    HRESULT STDMETHODCALLTYPE SetNPatchMode(float nSegments) override;
    float STDMETHODCALLTYPE GetNPatchMode() override;
    HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT MinVertexIndex, UINT NumVertices, UINT startIndex, UINT primCount) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(D3DPRIMITIVETYPE PrimitiveType, UINT PrimitiveCount, const void* pVertexStreamZeroData, UINT VertexStreamZeroStride) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT PrimitiveCount, const void* pIndexData, D3DFORMAT IndexDataFormat, const void* pVertexStreamZeroData, UINT VertexStreamZeroStride) override;
    HRESULT STDMETHODCALLTYPE ProcessVertices(UINT SrcStartIndex, UINT DestIndex, UINT VertexCount, IDirect3DVertexBuffer9* pDestBuffer, IDirect3DVertexDeclaration9* pVertexDecl, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE CreateVertexDeclaration(const D3DVERTEXELEMENT9* pVertexElements, IDirect3DVertexDeclaration9** ppDecl) override;
    HRESULT STDMETHODCALLTYPE SetVertexDeclaration(IDirect3DVertexDeclaration9* pDecl) override;
    HRESULT STDMETHODCALLTYPE GetVertexDeclaration(IDirect3DVertexDeclaration9** ppDecl) override;
    HRESULT STDMETHODCALLTYPE SetFVF(DWORD FVF) override;
    HRESULT STDMETHODCALLTYPE GetFVF(DWORD* pFVF) override;
    HRESULT STDMETHODCALLTYPE CreateVertexShader(const DWORD* pFunction, IDirect3DVertexShader9** ppShader) override;
    HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* pShader) override;
    HRESULT STDMETHODCALLTYPE GetVertexShader(IDirect3DVertexShader9** ppShader) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT StartRegister, const float* pConstantData, UINT Vector4fCount) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT StartRegister, const int* pConstantData, UINT Vector4iCount) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT StartRegister, const BOOL* pConstantData, UINT BoolCount) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) override;
    HRESULT STDMETHODCALLTYPE SetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9* pStreamData, UINT OffsetInBytes, UINT Stride) override;
    HRESULT STDMETHODCALLTYPE GetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9** ppStreamData, UINT* pOffsetInBytes, UINT* pStride) override;
    HRESULT STDMETHODCALLTYPE SetStreamSourceFreq(UINT StreamNumber, UINT Setting) override;
    HRESULT STDMETHODCALLTYPE GetStreamSourceFreq(UINT StreamNumber, UINT* pSetting) override;
    HRESULT STDMETHODCALLTYPE SetIndices(IDirect3DIndexBuffer9* pIndexData) override;
    HRESULT STDMETHODCALLTYPE GetIndices(IDirect3DIndexBuffer9** ppIndexData) override;
    HRESULT STDMETHODCALLTYPE CreatePixelShader(const DWORD* pFunction, IDirect3DPixelShader9** ppShader) override;
    HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* pShader) override;
    HRESULT STDMETHODCALLTYPE GetPixelShader(IDirect3DPixelShader9** ppShader) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT StartRegister, const float* pConstantData, UINT Vector4fCount) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT StartRegister, const int* pConstantData, UINT Vector4iCount) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT StartRegister, const BOOL* pConstantData, UINT BoolCount) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) override;
    HRESULT STDMETHODCALLTYPE DrawRectPatch(UINT Handle, const float* pNumSegs, const D3DRECTPATCH_INFO* pRectPatchInfo) override;
    HRESULT STDMETHODCALLTYPE DrawTriPatch(UINT Handle, const float* pNumSegs, const D3DTRIPATCH_INFO* pTriPatchInfo) override;
    HRESULT STDMETHODCALLTYPE DeletePatch(UINT Handle) override;
    HRESULT STDMETHODCALLTYPE CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9** ppQuery) override;

private:
    enum DirtyStateBits : uint32_t {
        kDirtyRaster       = 1u << 0,
        kDirtyDepth        = 1u << 1,
        kDirtyBlend        = 1u << 2,
        kDirtyFfTransforms = 1u << 3,
        kDirtyFfLighting   = 1u << 4,
        kDirtyFfStages     = 1u << 5,
        kDirtyTextures     = 1u << 6,
        kDirtySamplers     = 1u << 7,
        kDirtyViewport     = 1u << 8,
        kDirtyScissor      = 1u << 9,
        kDirtyLayout       = 1u << 10,
        kDirtyFfWorld      = 1u << 11,
        kDirtyFfPsState    = 1u << 12,
        kDirtyAll          = 0x1FFFu
    };

    bool ShouldTimeBridge() const {
        return !crowdPassActive_ && timingEnabled_ && tracker_ && !tracker_->suppressBridgeTiming && tracker_->backend;
    }
    void MaterializeDirectBonesToState();
    uint32_t ComputeSyncTextureSlotCount(uint32_t syncMask) const;
    void SyncTargetsToBackend();
    void FlushDirtyTargets();
    bool EnsureLayoutResolved();
    void EnsureDrawStateSynced();
    const ProgrammableDrawDesc* ResolveProgrammableDraw(ProgrammableDrawDesc& outDesc);

    ULONG refCount_{1};
    IDirect3D9* parentDirect3D_ = nullptr;
    DeviceCreateConfig config_{};
    D3DPRESENT_PARAMETERS presentParams_{};
    D3DCAPS9 caps_{};
    D3DGAMMARAMP gammaRamp_{};

    std::shared_ptr<DevicePoolTracker> tracker_;
    D3D9StateSnapshot state_;
    D3D9StateSnapshot recorded_;
    D3D9StateMask recordedMask_;
    bool recordingStateBlock_ = false;
    bool inScene_ = false;
    bool softwareVertexProcessing_ = false;
    uint32_t sceneCount_ = 0;
    uint32_t sceneEndCount_ = 0;
    uint32_t presentCount_ = 0;

    FrontendSurface9* backBufferCom_ = nullptr;
    FrontendSurface9* autoDepthCom_ = nullptr;
    FrontendSurface9* activeRts_[4]{};
    FrontendSurface9* activeDsv_ = nullptr;
    bool targetsDirty_ = false;

    RasterStateDesc cachedRaster_{};
    DepthStencilStateDesc cachedDepth_{};
    BlendStateDesc cachedBlend_{};
    FixedFunctionState cachedFF_{};
    GpuTexture* cachedTextures_[kMaxSamplerSlots]{};
    bool ResolveMantaMaterial(ProgrammableDrawDesc& draw);
    struct MantaMaterialCache {
        bool attempted = false;
        std::shared_ptr<GpuTexture> normal, surface;
        std::shared_ptr<GpuPixelShader> pixel;
        std::map<std::pair<uint64_t,uint64_t>, std::shared_ptr<GpuVertexShader>> vertices;
        D3DMATRIX wvp{};
        float pixelConstants[24]{};
    } manta_;
    bool mantaSlotsActive_ = false;
    SamplerStateDesc cachedSamplers_[kMaxSamplerSlots]{};
    ViewportDesc cachedViewport_{};
    Rect cachedScissor_{};
    VertexLayoutDesc cachedLayout_{};
    uint64_t cachedLayoutSig_ = 0;
    bool cachedLayoutValid_ = false;

    uint32_t dirtyFlags_ = kDirtyAll;
    uint32_t pendingSyncMask_ = Synaptix::Renderer::kSyncAll;
    uint8_t samplerDirtyMask_ = 0xFFu;
    uint8_t dirtyTextureMask_ = 0xFFu;
    uint8_t dirtyStageMask_ = 0x0Fu;
    bool crowdRenderStateDirty_ = true;
    uint64_t cachedCrowdStateHash_ = 0;
    uint64_t dirtyBaseMaskLo_ = ~0ull;
    uint64_t dirtyBaseMaskHi_ = 0xFFFFFFFFFull;
    bool crowdDirectBoneValid_ = false;
    bool crowdDirectBoneConsumed_ = false;
    uint32_t crowdDirectBoneOffset_ = 0;
    uint32_t crowdDirectBoneVecCount_ = 0;
    IDirect3DVertexShader9* lastInstVsObj_ = nullptr;
    uint64_t lastInstVsTokenHash_ = 0;
    uint64_t lastInstLayoutSig_ = 0;
    GpuVertexShader* lastInstGpuVs_ = nullptr;
    CrowdBaseLayout lastInstBaseLayout_{};
    uint32_t curMaxActiveTextureSlot_ = kMaxSamplerSlots;
    uint32_t prevMaxActiveTextureSlot_ = kMaxSamplerSlots;
    uint32_t prevMaxActiveStream_ = kMaxD3D9Streams;
    bool timingEnabled_ = false;
    uint64_t ffWorldVersion_ = 1;
    uint64_t ffVsVersion_ = 1;
    uint64_t ffPsVersion_ = 1;
    uint64_t progVsConstVersion_ = 1;
    uint64_t progPsConstVersion_ = 1;
    uint64_t baseVsConstVersion_ = 1;
    uint64_t boneVsConstVersion_ = 1;
    uint32_t baseVsConstHighWater_ = 0;
    uint32_t activeBoneEndReg_ = 0;

    // Stage B2: Transparent GPU Crowd Instancing state (full c[0..99] + c[100..255] instanced)
    struct CrowdFfPsKey {
        TextureStageStateDesc stages[4]{};
        uint32_t boundTextureMask = 0;
        uint32_t textureFactor = 0;
        uint32_t fogColor = 0;
        CompareFunc alphaFunc = CompareFunc::Always;
        uint8_t alphaRef = 0;
        uint8_t alphaTestEnabled = 0;
        uint8_t specularEnabled = 0;
        uint8_t fogEnabled = 0;
    };
    struct CrowdInstBucketHot {
        GpuVertexShader* instVs = nullptr;
        uint64_t layoutSig = 0;
        uint64_t ffPsHash = 0;
        uint64_t stateHash = 0;
        GpuBuffer* vbRaw = nullptr;
        uint32_t vbOffset = 0;
        uint32_t vbStride = 0;
        GpuBuffer* ibRaw = nullptr;
        int32_t baseVertexIndex = 0;
        uint32_t startIndex = 0;
        uint32_t primCount = 0;
        GpuTexture* textures[4]{};
        bool indexIs32Bit = false;
        std::vector<uint32_t> instOffsetPairs; // 2 uint32_t per instance: (baseOffset, boneOffset)
    };
#if defined(_M_IX86) && (!defined(_ITERATOR_DEBUG_LEVEL) || _ITERATOR_DEBUG_LEVEL == 0)
    static_assert(sizeof(CrowdInstBucketHot) <= 128u, "CrowdInstBucketHot must stay compact for L1 probing");
#endif
    struct CrowdInstBucketCold {
        IDirect3DVertexShader9* vsRef = nullptr;
        IDirect3DVertexBuffer9* vbRef = nullptr;
        IDirect3DIndexBuffer9* ibRef = nullptr;
        IDirect3DBaseTexture9* texRefs[4]{};
        VertexLayoutDesc layout{};
        SamplerStateDesc samplers[4]{};
        RasterStateDesc raster{};
        DepthStencilStateDesc depth{};
        BlendStateDesc blend{};
        ViewportDesc viewport{};
        Rect scissor{};
        CrowdFfPsKey ffPsKey{};
        uint64_t ffVsVersion = 0;
        uint64_t ffWorldVersion = 0;
    };
    struct CrowdVsBaseSlot {
        GpuVertexShader* instVs = nullptr;
        uint64_t lastBaseVer = 0;
        uint64_t lastBaseHash = 0;
        uint64_t dirtyMaskLo = ~0ull;
        uint64_t dirtyMaskHi = 0xFFFFFFFFFull;
        uint32_t lastBaseOffset = 0;
        uint32_t gen = 0;
    };
    static constexpr uint32_t kCrowdVsBaseLruSize = 8u;
    CrowdVsBaseSlot crowdVsBaseLru_[kCrowdVsBaseLruSize]{};
    uint32_t crowdVsBaseLruGen_ = 1u;
    uint32_t crowdVsBaseLruNext_ = 0u;
    struct BridgeCrowdDirectDrawInfo* crowdCaptureDraws_ = nullptr;
    uint32_t crowdCaptureMax_ = 0u;
    uint32_t* crowdCaptureCount_ = nullptr;
    bool* crowdCaptureSawFallback_ = nullptr;
    bool crowdPassActive_ = false;
    uint32_t crowdFlushEpoch_ = 1u;
    struct CrowdBaseDedupEntry {
        uint32_t gen = 0;
        uint32_t offset = 0;
        uint64_t hash = 0;
        uint8_t count = 0;
    };
    static constexpr uint32_t kCrowdBaseDedupCap = 4096u;
    static constexpr uint32_t kCrowdBaseDedupMask = kCrowdBaseDedupCap - 1u;
    CrowdBaseDedupEntry crowdBaseDedup_[kCrowdBaseDedupCap]{};
    uint32_t crowdBaseDedupGen_ = 1u;
    bool lastCrowdBoneValid_ = false;
    uint64_t lastCrowdBoneVer_ = 0;
    uint32_t lastCrowdBoneOffset_ = 0;
    static constexpr uint32_t kCrowdHashCap = 2048u;
    static constexpr uint32_t kCrowdHashMask = kCrowdHashCap - 1u;
    uint32_t crowdHashSlots_[kCrowdHashCap]{};
    uint64_t crowdHashKeys_[kCrowdHashCap]{};
    uint32_t crowdBucketCount_ = 0;
    uint64_t cachedCrowdFfPsVer_ = 0;
    uint64_t cachedCrowdFfPsHash_ = 0;
    CrowdFfPsKey cachedCrowdFfPsKey_{};
    std::unique_ptr<float[]> crowdBoneRegsBuf_;
    size_t crowdBoneRegsCount_ = 0u;
    size_t crowdBoneRegsCap_ = 0u;
    uint64_t crowdBaseBytesThisFlush_ = 0u;
    uint64_t crowdBoneBytesThisFlush_ = 0u;
    uint64_t crowdBaseUploadsThisFlush_ = 0u;
    uint64_t crowdBoneUploadsThisFlush_ = 0u;
    uint32_t crowdLastBaseVecCount_ = 0u;
    std::vector<uint32_t> crowdInstOffsetsStaging_;
    std::vector<CrowdInstBucketHot> crowdBucketsHot_;
    std::vector<CrowdInstBucketCold> crowdBucketsCold_;
    void EnsureCrowdBoneRegsCapacity(size_t neededFloats);
    void AppendCrowdBoneRegs(const float* src, size_t floatCount);
    void ReleaseCrowdBucketsWithoutDraw();
};

} // namespace Synaptix::Client::Renderer
