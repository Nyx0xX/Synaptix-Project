#pragma once

#include "renderer/D3D11Types.h"
#include "renderer/D3D11Resources.h"
#include "renderer/D3D11StateCache.h"
#include "renderer/D3D11FixedFunction.h"
#include "renderer/D3D11CommandRing.h"

#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace Synaptix::Renderer
{

struct ProgrammableDrawDesc
{
    std::shared_ptr<GpuVertexShader> vertexShader;
    std::shared_ptr<GpuPixelShader> pixelShader;
    GpuVertexShader *rawVertexShader = nullptr;
    GpuPixelShader *rawPixelShader = nullptr;
    const float *vsConstants = nullptr;
    uint32_t vsConstVecCount = 0;
    uint64_t vsConstVersion = 0;
    const float *psConstants = nullptr;
    uint32_t psConstVecCount = 0;
    uint64_t psConstVersion = 0;
};

struct ImGuiFastDrawCmd
{
    float clipRect[4]{};
    GpuTexture *tex = nullptr;
    uint32_t elemCount = 0;
    uint32_t idxOffset = 0;
    int32_t vtxOffset = 0;
};

struct ImGuiFastDrawList
{
    const void *vtxData = nullptr;
    uint32_t vtxCount = 0;
    const uint16_t *idxData = nullptr;
    uint32_t idxCount = 0;
    const ImGuiFastDrawCmd *cmds = nullptr;
    uint32_t cmdCount = 0;
};

struct ImGuiFastDrawData
{
    float displayPosX = 0.0f;
    float displayPosY = 0.0f;
    float displaySizeX = 0.0f;
    float displaySizeY = 0.0f;
    const ImGuiFastDrawList *lists = nullptr;
    uint32_t listCount = 0;
};

struct CrowdFastDrawDesc
{
    GpuVertexShader *instVs = nullptr;
    GpuBuffer *vb = nullptr;
    uint32_t vbStride = 0;
    uint32_t vbOffset = 0;
    GpuBuffer *ib = nullptr;
    bool indexIs32Bit = false;
    int32_t baseVertexIndex = 0;
    uint32_t startIndex = 0;
    uint32_t primCount = 0;
    uint32_t instanceCount = 0;
    uint32_t startInstance = 0;
    GpuTexture *const *textures = nullptr;
    const SamplerStateDesc *samplers = nullptr;
    const RasterStateDesc *raster = nullptr;
    const DepthStencilStateDesc *depthStencil = nullptr;
    const BlendStateDesc *blend = nullptr;
    const FixedFunctionState *ffState = nullptr;
    const ViewportDesc *viewport = nullptr;
    const Rect *scissor = nullptr;
    uint64_t ffPsHash = 0;
    uint32_t syncMask = kSyncAll;
};

class D3D11Renderer
{
public:
    ~D3D11Renderer();

    bool Init(const RendererInitParams &params, std::string *outError = nullptr);
    void Shutdown();
    bool Resize(uint32_t width, uint32_t height, PixelFormat backBufferFormat, bool autoDepthStencil,
                PixelFormat depthStencilFormat, std::string *outError = nullptr);
    bool RecreateDevice(void *hwnd, uint32_t width, uint32_t height, bool windowed, PixelFormat backBufferFormat,
                        bool autoDepthStencil, PixelFormat depthStencilFormat, std::string *outError = nullptr);

    bool IsDeviceLost() const { return deviceLost_; }
    bool IsDeviceResetReady() const { return deviceResetReady_; }
    void SimulateDeviceLost(bool resetReady = true) { deviceLost_ = true; deviceResetReady_ = resetReady; }
    void SetDeviceResetReady(bool resetReady) { deviceResetReady_ = resetReady; }
    uint64_t DeviceEpoch() const { return deviceEpoch_; }

    std::shared_ptr<GpuBuffer> CreateBuffer(BufferBind bind, BufferUsage usage, uint32_t byteSize, bool keepCpuShadow = false);
    std::shared_ptr<GpuTexture> CreateTexture(const TextureDesc &desc);
    std::shared_ptr<GpuSurface> CreateRenderTarget(uint32_t width, uint32_t height, PixelFormat format);
    std::shared_ptr<GpuSurface> CreateDepthStencil(uint32_t width, uint32_t height, PixelFormat format);
    std::shared_ptr<GpuSurface> CreateOffscreenPlain(uint32_t width, uint32_t height, PixelFormat format);
    std::shared_ptr<GpuQuery> CreateQuery(QueryType type);
    std::shared_ptr<GpuVertexShader> CreateVertexShaderFromHlsl(const char *hlslSource, size_t hlslBytes,
                                                                const VertexLayoutDesc &layout,
                                                                std::string *outError = nullptr,
                                                                bool appendCrowdInstanceStream = false);
    std::shared_ptr<GpuPixelShader> CreatePixelShaderFromHlsl(const char *hlslSource, size_t hlslBytes,
                                                              std::string *outError = nullptr);

    void SetRenderTargets(uint32_t count, const std::shared_ptr<GpuSurface> *rts,
                          const std::shared_ptr<GpuSurface> &dsv);
    void SetRenderTargetsRaw(uint32_t count, GpuSurface *const *rts, GpuSurface *dsv);
    void SetViewport(const ViewportDesc &viewport);
    void SetScissorRect(const Rect &rect);

    bool Clear(const std::shared_ptr<GpuSurface> &activeRt, const std::shared_ptr<GpuSurface> &activeDsv,
               bool clearColor, uint32_t argbColor, bool clearDepth, float depth, bool clearStencil, uint8_t stencil,
               const Rect *rects, uint32_t rectCount);
    bool ClearRaw(GpuSurface *activeRt, GpuSurface *activeDsv,
                  bool clearColor, uint32_t argbColor, bool clearDepth, float depth, bool clearStencil, uint8_t stencil,
                  const Rect *rects, uint32_t rectCount);

    bool DrawPrimitive(PrimitiveType primType, uint32_t startVertex, uint32_t primCount, const VertexLayoutDesc &layout,
                       const std::shared_ptr<GpuBuffer> *streams, const uint32_t *strides, const uint32_t *offsets,
                       uint32_t streamCount, const std::shared_ptr<GpuTexture> *textures,
                       const SamplerStateDesc *samplers, uint32_t textureSlotCount, const RasterStateDesc &raster,
                       const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                       const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                       const ProgrammableDrawDesc *programmable = nullptr);

    bool DrawIndexedPrimitive(PrimitiveType primType, int32_t baseVertexIndex, uint32_t startIndex, uint32_t primCount,
                              const VertexLayoutDesc &layout, const std::shared_ptr<GpuBuffer> *streams,
                              const uint32_t *strides, const uint32_t *offsets, uint32_t streamCount,
                              const std::shared_ptr<GpuBuffer> &indexBuffer, bool indexIs32Bit,
                              const std::shared_ptr<GpuTexture> *textures, const SamplerStateDesc *samplers,
                              uint32_t textureSlotCount, const RasterStateDesc &raster,
                              const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                              const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                              const ProgrammableDrawDesc *programmable = nullptr);

    bool DrawPrimitiveUP(PrimitiveType primType, uint32_t primCount, const void *vertexData, uint32_t vertexStride,
                         const VertexLayoutDesc &layout, const std::shared_ptr<GpuTexture> *textures,
                         const SamplerStateDesc *samplers, uint32_t textureSlotCount, const RasterStateDesc &raster,
                         const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                         const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                         const ProgrammableDrawDesc *programmable = nullptr);

    bool DrawIndexedPrimitiveUP(PrimitiveType primType, uint32_t minVertexIndex, uint32_t numVertices,
                                uint32_t primCount, const void *indexData, bool indexIs32Bit, const void *vertexData,
                                uint32_t vertexStride, const VertexLayoutDesc &layout,
                                const std::shared_ptr<GpuTexture> *textures, const SamplerStateDesc *samplers,
                                uint32_t textureSlotCount, const RasterStateDesc &raster,
                                const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                                const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                                const ProgrammableDrawDesc *programmable = nullptr);

    // Zero-refcount raw-pointer fast paths for high-frequency bridge callers (FrontendDevice9).
    bool DrawPrimitiveRaw(PrimitiveType primType, uint32_t startVertex, uint32_t primCount,
                          const VertexLayoutDesc &layout, GpuBuffer *const *streams, const uint32_t *strides,
                          const uint32_t *offsets, uint32_t streamCount, GpuTexture *const *textures,
                          const SamplerStateDesc *samplers, uint32_t textureSlotCount, const RasterStateDesc &raster,
                          const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                          const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                          const ProgrammableDrawDesc *programmable = nullptr, uint64_t ffVsVersion = 0,
                          uint64_t ffPsVersion = 0, uint64_t ffWorldVersion = 0,
                          uint32_t syncMask = kSyncAll, uint32_t maxActiveTextureSlot = kMaxSamplerSlots,
                          uint32_t maxActiveStream = 4u);

    bool DrawIndexedPrimitiveRaw(PrimitiveType primType, int32_t baseVertexIndex, uint32_t startIndex,
                                 uint32_t primCount, const VertexLayoutDesc &layout, GpuBuffer *const *streams,
                                 const uint32_t *strides, const uint32_t *offsets, uint32_t streamCount,
                                 GpuBuffer *indexBuffer, bool indexIs32Bit, GpuTexture *const *textures,
                                 const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                 const RasterStateDesc &raster, const DepthStencilStateDesc &depthStencil,
                                 const BlendStateDesc &blend, const FixedFunctionState &ffState,
                                 const ViewportDesc &viewport, const Rect &scissor,
                                 const ProgrammableDrawDesc *programmable = nullptr, uint64_t ffVsVersion = 0,
                                 uint64_t ffPsVersion = 0, uint64_t ffWorldVersion = 0,
                                 uint32_t syncMask = kSyncAll, uint32_t maxActiveTextureSlot = kMaxSamplerSlots,
                                 uint32_t maxActiveStream = 4u,
                                 uint32_t instanceCount = 0u, uint32_t startInstance = 0u,
                                 uint32_t crowdBucketIdx = UINT32_MAX);
    void UploadCrowdBoneRegsAndOffsets(const float *boneFloat4Data, uint32_t boneFloat4Count,
                                       const uint32_t *instOffsets, uint32_t instOffsetCount);
    void BeginCrowdFlush();
    bool DrawCrowdBucketFast(const CrowdFastDrawDesc &d);
    void EndCrowdFlush();
    bool IsCrowdFlushActive() const { return crowdFlushActive_; }
    bool BeginCrowdUpload(uint32_t boneFloat4Count, uint32_t instOffsetCount,
                          float*& outBonePtr, uint32_t*& outOffsetPtr, uint64_t& outStartTsc);
    void EndCrowdUpload(uint64_t startTsc);
    void RecordStateBlockApply() { ++perfCounters_.stateBlockApplies; }
    void AddCrowdFlushTelemetry(uint64_t flushCycles, uint64_t drawCycles,
                                uint64_t stageBytes, uint64_t baseBytes, uint64_t boneBytes,
                                uint64_t baseUploads, uint64_t boneUploads, uint32_t baseVecCount);

    bool DrawPrimitiveUPRaw(PrimitiveType primType, uint32_t primCount, const void *vertexData,
                            uint32_t vertexStride, const VertexLayoutDesc &layout, GpuTexture *const *textures,
                            const SamplerStateDesc *samplers, uint32_t textureSlotCount, const RasterStateDesc &raster,
                            const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                            const FixedFunctionState &ffState, const ViewportDesc &viewport, const Rect &scissor,
                            const ProgrammableDrawDesc *programmable = nullptr, uint64_t ffVsVersion = 0,
                            uint64_t ffPsVersion = 0, uint64_t ffWorldVersion = 0,
                            uint32_t syncMask = kSyncAll, uint32_t maxActiveTextureSlot = kMaxSamplerSlots);

    bool DrawIndexedPrimitiveUPRaw(PrimitiveType primType, uint32_t minVertexIndex, uint32_t numVertices,
                                   uint32_t primCount, const void *indexData, bool indexIs32Bit,
                                   const void *vertexData, uint32_t vertexStride, const VertexLayoutDesc &layout,
                                   GpuTexture *const *textures, const SamplerStateDesc *samplers,
                                   uint32_t textureSlotCount, const RasterStateDesc &raster,
                                   const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                                   const FixedFunctionState &ffState, const ViewportDesc &viewport,
                                   const Rect &scissor, const ProgrammableDrawDesc *programmable = nullptr,
                                   uint64_t ffVsVersion = 0, uint64_t ffPsVersion = 0, uint64_t ffWorldVersion = 0,
                                   uint32_t syncMask = kSyncAll, uint32_t maxActiveTextureSlot = kMaxSamplerSlots);

    void FlushPendingBatch();
    void Begin3DSceneScale(float scale);
    void Resolve3DSceneScale();
    bool IsSceneScaleActive() const { return sceneScaleActive_; }
    float SceneRenderScale() const { return sceneScaleFactor_; }
    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }

    void SetForceAnisotropic16x(bool enabled);
    bool ForceAnisotropic16x() const { return stateCache_.ForceAnisotropic16x(); }
    void PrewarmCommonShaders();

    bool SetCommandRingEnabled(bool enabled);
    bool IsCommandRingEnabled() const { return commandRingEnabled_; }
    void DrainCommandRing();
    void DrainForResourceAccess() { if (commandRingEnabled_) DrainCommandRing(); }
    uint64_t CommandRingSubmittedFrames() const { return commandRing_.CurrentFrameIndex(); }
    uint64_t CommandRingExecutedBatches() const { return commandRing_.ExecutedBatches(); }

    void BeginImGuiDX11Pass();
    void EndImGuiDX11Pass();
    bool RenderImGuiDrawDataFast(const ImGuiFastDrawData &data);
    bool QueryD3D11Handles(ID3D11Device **outDevice,
                           ID3D11DeviceContext **outContext,
                           ID3D11RenderTargetView **outBackBufferRtv);

    uint32_t UploadCrowdBoneAtlas(const Float4x4 *matrices, uint32_t matrixCount);
    void ResetCrowdBoneAtlas();
    bool DrawIndexedInstancedCrowd(const CrowdBatchDesc &desc,
                                   GpuBuffer *vertexBuffer,
                                   GpuBuffer *indexBuffer,
                                   GpuTexture *const *textures,
                                   const SamplerStateDesc *samplers,
                                   uint32_t textureSlotCount,
                                   const CrowdInstanceData *instances,
                                   uint32_t instanceCount);

    size_t ScratchPoolEntryCount() const { return scratchPool_ ? scratchPool_->EntryCount() : 0u; }
    uint64_t ScratchPoolTotalBytes() const { return scratchPool_ ? scratchPool_->TotalBytes() : 0ull; }

    void SetTimingEnabled(bool enabled) { perfCounters_.timingEnabled = enabled; }
    bool IsTimingEnabled() const { return perfCounters_.timingEnabled; }
    void AddCpuCyclesDraw(uint64_t cycles) { perfCounters_.cpuCyclesDraw += cycles; }
    void AddCpuCyclesState(uint64_t cycles) { perfCounters_.cpuCyclesState += cycles; }
    void AddCpuCyclesLock(uint64_t cycles) { perfCounters_.cpuCyclesLock += cycles; }
    void AddCpuCyclesCopyClearRt(uint64_t cycles) { perfCounters_.cpuCyclesCopyClearRt += cycles; }
    void AddCpuCyclesPresent(uint64_t cycles) { perfCounters_.cpuCyclesPresent += cycles; }
    void AddCpuCyclesImGui(uint64_t cycles) { perfCounters_.cpuCyclesImGui += cycles; }

    bool StretchRect(const std::shared_ptr<GpuSurface> &src, const Rect *srcRect,
                     const std::shared_ptr<GpuSurface> &dst, const Rect *dstRect, bool linearFilter);
    bool StretchRectRaw(GpuSurface *src, const Rect *srcRect,
                        GpuSurface *dst, const Rect *dstRect, bool linearFilter);
    bool CopyTexture(const std::shared_ptr<GpuTexture> &src, const std::shared_ptr<GpuTexture> &dst);
    bool UpdateSurface(const std::shared_ptr<GpuSurface> &srcOffscreen, const Rect *srcRect,
                       const std::shared_ptr<GpuSurface> &dst, int32_t dstX, int32_t dstY);
    bool UpdateSurfaceRaw(GpuSurface *srcOffscreen, const Rect *srcRect,
                          GpuSurface *dst, int32_t dstX, int32_t dstY);
    bool GetRenderTargetData(const std::shared_ptr<GpuSurface> &srcRt, const std::shared_ptr<GpuSurface> &dstOffscreen);
    bool GetRenderTargetDataRaw(GpuSurface *srcRt, GpuSurface *dstOffscreen);

    long Present(uint32_t syncInterval);
    bool ReadbackSurfaceBGRA(const std::shared_ptr<GpuSurface> &surface, std::vector<uint8_t> &outBgra,
                             uint32_t &outWidth, uint32_t &outHeight);

    std::shared_ptr<GpuSurface> DefaultBackBuffer() const { return defaultBackBuffer_; }
    std::shared_ptr<GpuSurface> DefaultDepthStencil() const { return defaultDepthStencil_; }
    ID3D11Device *Device() const { return device_.Get(); }
    ID3D11DeviceContext *Context() const { return context_.Get(); }
    RendererDiagnostics QueryDiagnostics() const;
    RendererPerfCounters QueryPerfCounters() const;
    void ResetPerfCounters();
    void PumpDebugInfoQueue(uint32_t &outErrors, uint32_t &outWarnings);

    static bool ProbeHardwareSupport(RendererDiagnostics *outDiag = nullptr);

private:
    bool InitializeDeviceAndSwapChain(const RendererInitParams &params, std::string *outError);
    void ReleasePipelineAndSwapChain(bool preserveDefaultSurfaceWrappers, bool keepDepthWrapper);
    bool CreateBackBufferViews(uint32_t width, uint32_t height, PixelFormat backBufferFormat, bool autoDepthStencil,
                               PixelFormat depthFormat, std::string *outError);
    void ReleaseBackBufferViews();
    bool IsTargetingDefaultBackBuffer() const;
    bool EnsureScaledSceneTargets(uint32_t scaledW, uint32_t scaledH);
    void ReleaseScaledSceneTargets();
    void ApplyCommonDrawStateRaw(const VertexLayoutDesc &layout, GpuTexture *const *textures,
                                 const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                 const RasterStateDesc &raster, const DepthStencilStateDesc &depthStencil,
                                 const BlendStateDesc &blend, const FixedFunctionState &ffState,
                                 const ViewportDesc &viewport, const Rect &scissor,
                                 const ProgrammableDrawDesc *programmable, uint64_t ffVsVersion,
                                 uint64_t ffPsVersion, uint64_t ffWorldVersion,
                                 uint32_t syncMask, uint32_t maxActiveTextureSlot);
    void FlushUpBatchInternal();
    bool PrepareUpBatchForDraw(bool isIndexed,
                               PrimitiveType targetBatchType,
                               uint32_t addVerts,
                               uint32_t addIndices,
                               uint32_t vertexStride,
                               const VertexLayoutDesc &layout,
                               GpuTexture *const *textures,
                               const SamplerStateDesc *samplers,
                               uint32_t slotCount,
                               const RasterStateDesc &raster,
                               const DepthStencilStateDesc &depthStencil,
                               const BlendStateDesc &blend,
                               const FixedFunctionState &ffState,
                               const ViewportDesc &viewport,
                               const Rect &scissor,
                               const ProgrammableDrawDesc *programmable,
                               GpuVertexShader *progVs,
                               GpuPixelShader *progPs,
                               uint64_t ffVsVersion,
                               uint64_t ffPsVersion,
                               uint64_t ffWorldVersion,
                               uint32_t syncMask,
                               uint32_t maxActiveTextureSlot);
    ID3D11Buffer *UploadProgVsSlice(const float *data, uint32_t vecCount, uint64_t version,
                                    UINT &outFirstConst, UINT &outNumConsts);
    ID3D11Buffer *UploadProgVsPooled(const float *data, uint32_t vecCount, uint64_t version);
    bool HasRtvSrvHazard(GpuTexture *const *textures, uint32_t slotCount) const;
    void NotifyRenderTargetsDrawn(GpuTexture *const *textures, uint32_t textureSlotCount,
                                  const BlendStateDesc &blend, const ProgrammableDrawDesc *programmable);
    ID3D11ShaderResourceView *ResolveTextureSrv(GpuTexture *tex);
    void InvalidateContextBindingsOnly();
    void InvalidateContextCache();
    void AssertContextThread() const;
    void SetContextOwnerThread(DWORD tid) { contextOwnerTid_ = tid; }

    // Immediate context execution paths (called directly or by CommandRing Render Thread)
    void SetRenderTargetsImmediate(uint32_t count, GpuSurface *const *rts, GpuSurface *dsv);
    void SetViewportImmediate(const ViewportDesc &viewport);
    void SetScissorRectImmediate(const Rect &rect);
    bool ClearImmediate(GpuSurface *activeRt, GpuSurface *activeDsv,
                        bool clearColor, uint32_t argbColor, bool clearDepth, float depth,
                        bool clearStencil, uint8_t stencil, const Rect *rects, uint32_t rectCount);
    bool DrawPrimitiveImmediate(PrimitiveType primType, uint32_t startVertex, uint32_t primCount,
                                const VertexLayoutDesc &layout, GpuBuffer *const *streams, const uint32_t *strides,
                                const uint32_t *offsets, uint32_t streamCount, GpuTexture *const *textures,
                                const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                const RasterStateDesc &raster, const DepthStencilStateDesc &depthStencil,
                                const BlendStateDesc &blend, const FixedFunctionState &ffState,
                                const ViewportDesc &viewport, const Rect &scissor,
                                const ProgrammableDrawDesc *programmable, uint64_t ffVsVersion,
                                uint64_t ffPsVersion, uint64_t ffWorldVersion,
                                uint32_t syncMask, uint32_t maxActiveTextureSlot, uint32_t maxActiveStream);
    bool DrawIndexedPrimitiveImmediate(PrimitiveType primType, int32_t baseVertexIndex, uint32_t startIndex,
                                       uint32_t primCount, const VertexLayoutDesc &layout, GpuBuffer *const *streams,
                                       const uint32_t *strides, const uint32_t *offsets, uint32_t streamCount,
                                       GpuBuffer *indexBuffer, bool indexIs32Bit, GpuTexture *const *textures,
                                       const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                       const RasterStateDesc &raster, const DepthStencilStateDesc &depthStencil,
                                       const BlendStateDesc &blend, const FixedFunctionState &ffState,
                                       const ViewportDesc &viewport, const Rect &scissor,
                                       const ProgrammableDrawDesc *programmable, uint64_t ffVsVersion,
                                       uint64_t ffPsVersion, uint64_t ffWorldVersion,
                                       uint32_t syncMask, uint32_t maxActiveTextureSlot, uint32_t maxActiveStream,
                                       uint32_t instanceCount = 0u, uint32_t startInstance = 0u,
                                       uint32_t crowdBucketIdx = UINT32_MAX);
    bool EnsureCrowdBoneRegCapacity(uint32_t slot, uint32_t requiredFloat4s);
    bool EnsureCrowdInstOffsetCapacity(uint32_t slot, uint32_t requiredOffsets);
    void UploadCrowdBoneRegsAndOffsetsImmediate(const float *boneFloat4Data, uint32_t boneFloat4Count,
                                                const uint32_t *instOffsets, uint32_t instOffsetCount);
    bool DrawPrimitiveUPImmediate(PrimitiveType primType, uint32_t primCount, const void *vertexData,
                                  uint32_t vertexStride, const VertexLayoutDesc &layout, GpuTexture *const *textures,
                                  const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                  const RasterStateDesc &raster, const DepthStencilStateDesc &depthStencil,
                                  const BlendStateDesc &blend, const FixedFunctionState &ffState,
                                  const ViewportDesc &viewport, const Rect &scissor,
                                  const ProgrammableDrawDesc *programmable, uint64_t ffVsVersion,
                                  uint64_t ffPsVersion, uint64_t ffWorldVersion,
                                  uint32_t syncMask, uint32_t maxActiveTextureSlot);
    bool DrawIndexedPrimitiveUPImmediate(PrimitiveType primType, uint32_t minVertexIndex, uint32_t numVertices,
                                         uint32_t primCount, const void *indexData, bool indexIs32Bit,
                                         const void *vertexData, uint32_t vertexStride, const VertexLayoutDesc &layout,
                                         GpuTexture *const *textures, const SamplerStateDesc *samplers,
                                         uint32_t textureSlotCount, const RasterStateDesc &raster,
                                         const DepthStencilStateDesc &depthStencil, const BlendStateDesc &blend,
                                         const FixedFunctionState &ffState, const ViewportDesc &viewport,
                                         const Rect &scissor, const ProgrammableDrawDesc *programmable,
                                         uint64_t ffVsVersion, uint64_t ffPsVersion, uint64_t ffWorldVersion,
                                         uint32_t syncMask, uint32_t maxActiveTextureSlot);
    bool StretchRectImmediate(GpuSurface *src, const Rect *srcRect,
                              GpuSurface *dst, const Rect *dstRect, bool linearFilter);
    bool CopyTextureImmediate(GpuTexture *src, GpuTexture *dst);
    void Begin3DSceneScaleImmediate(float scale);
    void Resolve3DSceneScaleImmediate();
    void Apply4KPostProcessImmediate();
    void ReleasePostProcessResources();
    void UploadCrowdBonesImmediate(uint32_t baseMatrixIndex, const Float4x4 *matrices, uint32_t matrixCount);
    bool DrawIndexedInstancedCrowdImmediate(const CrowdBatchDesc &desc, GpuBuffer *vertexBuffer,
                                            GpuBuffer *indexBuffer, GpuTexture *const *textures,
                                            const SamplerStateDesc *samplers, uint32_t textureSlotCount,
                                            const CrowdInstanceData *instances, uint32_t instanceCount);
    long PresentImmediate(uint32_t syncInterval);

    static void ExecuteCommandRingBuffer(void *userCtx, const D3D11CommandRing::FrameBuffer &buf);
    void ExecuteCommandBuffer(const D3D11CommandRing::FrameBuffer &buf);

    bool EnsureCrowdBoneAtlasCapacity(uint32_t requiredMatrices);
    bool EnsureCrowdInstanceBufferCapacity(uint32_t requiredInstances);
    bool EnsureCrowdPipeline(const CrowdBatchDesc &desc,
                             ID3D11VertexShader *&outVs,
                             ID3D11InputLayout *&outIl,
                             ID3D11PixelShader *&outPs);
    static void OnScratchSrvEvicted(ID3D11ShaderResourceView *srv, void *userData);
    void BindInputLayout(ID3D11InputLayout *layout);
    void BindVertexShader(ID3D11VertexShader *vs);
    void BindVsConstantBuffers(ID3D11Buffer *cb0, ID3D11Buffer *cb1,
                               UINT cb0FirstConst = 0, UINT cb0NumConsts = 0);
    void BindPixelShader(ID3D11PixelShader *ps);
    void BindPsConstantBuffer(ID3D11Buffer *cb);
    void BindVertexBuffers(uint32_t count, ID3D11Buffer *const *vbs, const UINT *strides, const UINT *offsets);
    void BindIndexBuffer(ID3D11Buffer *ib, DXGI_FORMAT format, UINT offset);
    void BindPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY topology);
    bool AllocateScratchVB(uint32_t requiredBytes, uint32_t &outOffset, void **outMapped);
    bool AllocateScratchVBAligned(uint32_t requiredBytes, uint32_t stride, uint32_t &outBaseVertex, void **outMapped);
    bool AllocateScratchIB(uint32_t requiredBytes, uint32_t &outOffset, void **outMapped);
    bool EnsureScratchVB(uint32_t requiredBytes);
    bool EnsureScratchIB(uint32_t requiredBytes);
    bool EnsureFanIB(uint32_t primCount);
    uint32_t IndexCountForPrimitives(PrimitiveType type, uint32_t primCount) const;
    D3D11_PRIMITIVE_TOPOLOGY ToD3DTopology(PrimitiveType type) const;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1_;
    bool supportsCbOffsetting_ = false;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11InfoQueue> infoQueue_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> backBufferRTV_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTex_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depthDSV_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> scratchVB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> scratchIB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> fanIB_;
    static constexpr uint32_t kProgVsCbPoolSize = 16u;
    struct ProgCbSlot {
        Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
        float data[256 * 4]{};
        uint32_t bytes = 0;
        uint64_t hash = 0;
        uint64_t version = 0;
        uint64_t lastUsedSeq = 0;
        bool valid = false;
    };
    ProgCbSlot progVsCbPool_[kProgVsCbPoolSize]{};
    ID3D11Buffer *activeProgVsCB_ = nullptr;
    uint64_t progVsCbUseSeq_ = 0;
    static constexpr uint32_t kProgVsRingBytes = 16u * 1024u * 1024u;
    struct RingCbVersionEntry {
        uint64_t version = 0;
        UINT firstConst = 0;
        UINT numConsts = 0;
        uint32_t bytes = 0;
        uint64_t lastUsedSeq = 0;
    };
    Microsoft::WRL::ComPtr<ID3D11Buffer> progVsRingCB_;
    uint32_t progVsRingBytes_ = 0;
    uint32_t progVsRingOffset_ = 0;
    RingCbVersionEntry progVsRingCache_[kProgVsCbPoolSize]{};
    uint64_t progVsRingUseSeq_ = 0;
    uint32_t progVsRingDiscardsThisFrame_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> progClipCBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> progPsCBuffer_;
    std::shared_ptr<D3D11ScratchTexturePool> scratchPool_;
    uint64_t frameNumber_ = 0;
    uint32_t scratchVBBytes_ = 0;
    uint32_t scratchVBOffset_ = 0;
    bool scratchVBHasData_ = false;
    uint32_t scratchIBBytes_ = 0;
    uint32_t scratchIBOffset_ = 0;
    bool scratchIBHasData_ = false;
    uint32_t fanIBCapacityIndices_ = 0;

    // Context binding shadow cache
    ID3D11RenderTargetView *boundRts_[4]{};
    ID3D11DepthStencilView *boundDsv_ = nullptr;
    uint32_t boundRtCount_ = 0;
    bool hasBoundTargets_ = false;
    ViewportDesc cachedViewport_{};
    bool hasCachedViewport_ = false;
    bool cachedViewportScaled_ = false;
    Rect cachedScissor_{};
    bool hasCachedScissor_ = false;
    bool cachedScissorScaled_ = false;
    ID3D11ShaderResourceView *boundSrvs_[kMaxSamplerSlots]{};
    ID3D11InputLayout *boundInputLayout_ = nullptr;
    ID3D11VertexShader *boundVS_ = nullptr;
    ID3D11Buffer *boundVsCB_ = nullptr;
    UINT boundVsCB0FirstConst_ = 0;
    UINT boundVsCB0NumConsts_ = 0;
    ID3D11Buffer *boundVsCB1_ = nullptr;
    ID3D11PixelShader *boundPS_ = nullptr;
    ID3D11Buffer *boundPsCB_ = nullptr;
    uint32_t pendingDirtySyncMask_ = kSyncAll;
    bool texturesHazardClean_ = false;

    struct PendingUpBatch {
        bool active = false;
        bool isIndexed = false;
        PrimitiveType batchPrimType = PrimitiveType::TriangleList;
        uint32_t vertexStride = 0;
        uint32_t vertexCount = 0;
        uint32_t queuedDraws = 0;
        VertexLayoutDesc layout{};
        GpuTexture *textures[kMaxSamplerSlots]{};
        std::shared_ptr<GpuTexture> keptTextures[kMaxSamplerSlots]{};
        SamplerStateDesc samplers[kMaxSamplerSlots]{};
        uint32_t textureSlotCount = 0;
        uint32_t keptTextureCount = 0;
        bool ffWorldBaked = false;
        uint32_t posElementOffset = 0xFFFFFFFFu;
        uint64_t lastCopiedFfVsVersion = 0;
        uint64_t lastCopiedFfPsVersion = 0;
        uint64_t lastCopiedFfWorldVersion = 0;
        RasterStateDesc raster{};
        DepthStencilStateDesc depthStencil{};
        BlendStateDesc blend{};
        FixedFunctionState ffState{};
        ViewportDesc viewport{};
        Rect scissor{};
        bool hasProg = false;
        ProgrammableDrawDesc prog{};
        std::shared_ptr<GpuVertexShader> keptProgVs;
        std::shared_ptr<GpuPixelShader> keptProgPs;
        std::vector<float> progVsConsts;
        std::vector<float> progPsConsts;
        uint64_t ffVsVersion = 0;
        uint64_t ffPsVersion = 0;
        uint64_t ffWorldVersion = 0;
        uint32_t syncMask = 0;
        uint32_t maxActiveTextureSlot = kMaxSamplerSlots;
        std::unique_ptr<uint8_t[]> vertexData;
        size_t vertexDataCap = 0;
        std::vector<uint16_t> indexData;
        void EnsureVertexCap(size_t needed) {
            if (needed <= vertexDataCap) return;
            size_t newCap = vertexDataCap ? vertexDataCap : (64u * 1024u);
            while (newCap < needed) newCap *= 2u;
            auto buf = std::make_unique<uint8_t[]>(newCap);
            if (vertexData && vertexCount > 0 && vertexStride > 0) {
                std::memcpy(buf.get(), vertexData.get(), static_cast<size_t>(vertexCount) * vertexStride);
            }
            vertexData = std::move(buf);
            vertexDataCap = newCap;
        }
    } upBatch_{};
    ID3D11Buffer *boundVbs_[4]{};
    UINT boundVbStrides_[4]{};
    UINT boundVbOffsets_[4]{};
    ID3D11Buffer *boundIb_ = nullptr;
    DXGI_FORMAT boundIbFormat_ = DXGI_FORMAT_UNKNOWN;
    UINT boundIbOffset_ = 0;
    D3D11_PRIMITIVE_TOPOLOGY boundTopology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;

    // Programmable constant buffer shadow state
    float lastProgClipOffset_[4]{};
    bool hasLastProgClipOffset_ = false;
    float lastProgPsData_[224 * 4]{};
    uint32_t lastProgPsBytes_ = 0;
    uint64_t lastProgPsVersion_ = 0;
    bool hasLastProgPs_ = false;

    std::shared_ptr<GpuSurface> defaultBackBuffer_;
    std::shared_ptr<GpuSurface> defaultDepthStencil_;
    std::shared_ptr<GpuSurface> scaledSceneRT_;
    std::shared_ptr<GpuSurface> scaledSceneDSV_;
    uint32_t scaledWidth_ = 0;
    uint32_t scaledHeight_ = 0;
    float sceneScaleFactor_ = 1.0f;
    bool sceneScaleActive_ = false;
    bool sceneScaleApplied_ = false;
    bool inInternalBlit_ = false;
    std::shared_ptr<GpuSurface> currentRts_[4];
    std::shared_ptr<GpuSurface> currentDsv_;
    uint32_t currentRtCount_ = 1;

    D3D11StateCache stateCache_;
    D3D11FixedFunction fixedFunction_;

    std::vector<std::weak_ptr<GpuBuffer>> liveBuffers_;
    std::vector<std::weak_ptr<GpuTexture>> liveTextures_;
    std::vector<std::weak_ptr<GpuSurface>> liveOffscreens_;
    std::vector<std::weak_ptr<GpuQuery>> liveQueries_;

    RendererDiagnostics diag_{};
    RendererPerfCounters perfCounters_{};
    uint64_t progShaderCompiles_ = 0;
    uint64_t shaderCompileBaseline_ = 0;
    void *hwnd_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    PixelFormat backBufferFormat_ = PixelFormat::B8G8R8X8_UNORM;
    bool autoDepthStencil_ = true;
    PixelFormat depthFormat_ = PixelFormat::D24_UNORM_S8_UINT;
    bool enableDebugLayer_ = false;
    bool allowTearing_ = false;
    bool usingFlip_ = false;
    bool initialized_ = false;
    bool deviceLost_ = false;
    bool deviceResetReady_ = true;
    bool singleThreadedDeviceActive_ = false;
    bool commandRingEnabled_ = false;
    bool sceneScalePending_ = false;
    float pendingSceneScale_ = 1.0f;
    DWORD contextOwnerTid_ = 0;
    uint64_t deviceEpoch_ = 1;
    D3D11CommandRing commandRing_;

    // P5 Hardware-Instanced Crowd Batching
    struct CrowdVsEntry {
        uint64_t layoutHash = 0;
        bool hasNormal = false;
        bool hasDiffuse = false;
        bool hasSkinning = false;
        Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> il;
    };
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdBoneBuffer_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> crowdBoneSrv_;
    uint32_t crowdBoneCapacity_ = 0;
    uint32_t crowdBoneCursor_ = 0;
    uint32_t crowdBoneLogicalCursor_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdInstanceBuffer_;
    uint32_t crowdInstanceCapacity_ = 0;
    uint32_t crowdInstanceCursor_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdPassCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdPsCB_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> crowdPS_;
    std::vector<CrowdVsEntry> crowdVsCache_;

    // Stage E: 6-slot Ring-Buffered Transparent GPU Crowd Instancing (3+ full frames separation on 2-flush/frame iGPU)
    static constexpr uint32_t kCrowdRingSlots = 6u;
    uint32_t crowdRingSlot_ = 0u;
    bool crowdFlushActive_ = false;
    uint64_t crowdPrevFfPsHash_ = 0u;
    uint32_t crowdPrevEffectiveTexMask_ = 0xFFFFFFFFu;
    GpuVertexShader *crowdPrevInstVs_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdBoneRegBuffer_[kCrowdRingSlots];
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> crowdBoneRegSrv_[kCrowdRingSlots];
    uint32_t crowdBoneRegCapacity_[kCrowdRingSlots]{};
    Microsoft::WRL::ComPtr<ID3D11Buffer> crowdInstOffsetBuffer_[kCrowdRingSlots];
    uint32_t crowdInstOffsetCapacity_[kCrowdRingSlots]{};

    // Stage G Rev4: Cached InspectUpLayout by layoutHash
    struct UpLayoutCacheEntry {
        uint64_t hash = 0;
        VertexLayoutDesc layout{};
        bool isTransformed = false;
        bool hasNormal = false;
        bool hasSkinning = false;
        uint32_t posFloat3Offset = 0xFFFFFFFFu;
    };
    static constexpr uint32_t kUpLayoutCacheSize = 16u;
    UpLayoutCacheEntry upLayoutCache_[kUpLayoutCacheSize]{};

    // Stage G Rev4: Native D3D11 ImGui Fast Path pipeline
    bool EnsureImGuiFastPipeline();
    Microsoft::WRL::ComPtr<ID3D11VertexShader> imguiFastVS_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> imguiFastPS_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> imguiFastIL_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> imguiFastCB_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> imguiFastBlend_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> imguiFastRaster_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> imguiFastDepth_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> imguiFastSampler_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> imguiFastWhiteTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> imguiFastWhiteSrv_;

    // 4K Remaster Post-Processing (FidelityFX CAS + Subtle HDR Bloom + ACES Filmic)
    Microsoft::WRL::ComPtr<ID3D11VertexShader> postProcessVS_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> postProcessPS_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> postProcessSampler_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> postProcessCB_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> postProcessSrcTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> postProcessSrcSrv_;
    uint32_t postProcessTexW_ = 0;
    uint32_t postProcessTexH_ = 0;
    DXGI_FORMAT postProcessTexFmt_ = DXGI_FORMAT_UNKNOWN;
    bool postProcessCheckedFlag_ = false;
    bool postProcessEnabled_ = true;
    bool postProcessInitFailed_ = false;
};

} // namespace Synaptix::Renderer
