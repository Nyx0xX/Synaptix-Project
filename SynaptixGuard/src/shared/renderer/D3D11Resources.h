#pragma once

#include "renderer/D3D11Types.h"
#include "renderer/D3D11Formats.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Synaptix::Renderer {

class D3D11ScratchTexturePool {
public:
    static constexpr uint64_t kDefaultMaxPoolBytes = 128ull * 1024ull * 1024ull;
    static constexpr uint64_t kDefaultMaxIdleFrames = 120ull;

    enum class Kind : uint8_t {
        Staging = 0,
        TempSrv = 1,
    };

    struct Entry {
        Kind kind = Kind::Staging;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mipLevels = 1;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT srvFormat = DXGI_FORMAT_UNKNOWN;
        UINT cpuAccessFlags = 0;
        uint64_t byteSize = 0;
        uint64_t lastUsedFrame = 0;
        uint64_t sourceId = 0;
        uint64_t sourceEpoch = 0;
        bool inUse = false;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    };

    using EvictSrvCallback = void (*)(ID3D11ShaderResourceView* srv, void* userData);

    explicit D3D11ScratchTexturePool(uint64_t maxBytes = kDefaultMaxPoolBytes,
                                     uint64_t maxIdleFrames = kDefaultMaxIdleFrames)
        : maxPoolBytes_(maxBytes), maxIdleFrames_(maxIdleFrames) {}

    void Configure(uint64_t maxBytes, uint64_t maxIdleFrames) {
        maxPoolBytes_ = maxBytes;
        maxIdleFrames_ = maxIdleFrames;
    }

    ID3D11Texture2D* AcquireStaging(ID3D11Device* device,
                                    uint32_t width,
                                    uint32_t height,
                                    DXGI_FORMAT format,
                                    UINT cpuAccessFlags,
                                    uint64_t currentFrame,
                                    EvictSrvCallback onEvictSrv = nullptr,
                                    void* userData = nullptr);
    void ReleaseStaging(ID3D11Texture2D* tex, uint64_t currentFrame);

    bool AcquireTempSrv(ID3D11Device* device,
                        uint32_t width,
                        uint32_t height,
                        uint32_t mipLevels,
                        DXGI_FORMAT texFormat,
                        DXGI_FORMAT srvFormat,
                        uint64_t currentFrame,
                        uint64_t sourceId,
                        uint64_t sourceEpoch,
                        bool& outCoalesced,
                        ID3D11Texture2D*& outTex,
                        ID3D11ShaderResourceView*& outSrv,
                        EvictSrvCallback onEvictSrv = nullptr,
                        void* userData = nullptr);
    void UpdateTempSrvSource(ID3D11Texture2D* tex, uint64_t sourceId, uint64_t sourceEpoch);
    void InvalidateTempSrvSource(uint64_t sourceId);

    void EvictExpired(uint64_t currentFrame,
                      EvictSrvCallback onEvictSrv = nullptr,
                      void* userData = nullptr);
    void Clear(EvictSrvCallback onEvictSrv = nullptr, void* userData = nullptr);

    size_t EntryCount() const { return entries_.size(); }
    uint64_t TotalBytes() const { return totalBytes_; }
    uint64_t MaxPoolBytes() const { return maxPoolBytes_; }

    static uint64_t EstimateTextureBytes(uint32_t width, uint32_t height, uint32_t mipLevels, DXGI_FORMAT format);

private:
    bool EvictOneLru(EvictSrvCallback onEvictSrv, void* userData);

    uint64_t maxPoolBytes_ = kDefaultMaxPoolBytes;
    uint64_t maxIdleFrames_ = kDefaultMaxIdleFrames;
    uint64_t totalBytes_ = 0;
    std::vector<Entry> entries_;
};

struct SurfaceSnapshotState {
    uint64_t surfaceId = 0;
    uint64_t sceneWriteEpoch = 1;
    uint64_t snapshotSourceId = 0;
    uint64_t snapshotSourceEpoch = 0;
    bool snapshotFilterLinear = false;

    void InitNewId();
    void NotifyModified();
    void ClearSnapshotSourceOnly();
    void RecordSnapshotFrom(const SurfaceSnapshotState& src, bool linearFilter);
    bool HasValidSnapshotOf(const SurfaceSnapshotState& src, bool linearFilter) const;
};

class GpuBuffer : public std::enable_shared_from_this<GpuBuffer> {
public:
    static std::shared_ptr<GpuBuffer> Create(ID3D11Device* device,
                                             BufferBind bind,
                                             BufferUsage usage,
                                             uint32_t byteSize,
                                             RendererPerfCounters* perfCounters = nullptr,
                                             bool keepCpuShadow = false);

    void SetPerfCounters(RendererPerfCounters* perfCounters) { perfCounters_ = perfCounters; }

    bool Lock(ID3D11DeviceContext* ctx,
              uint32_t offset,
              uint32_t size,
              BufferLockMode mode,
              void** outPtr);
    void Unlock(ID3D11DeviceContext* ctx);
    void ReleaseDeviceResources();
    bool SnapshotFromGpu(ID3D11Device* device, ID3D11DeviceContext* ctx);
    bool Recreate(ID3D11Device* newDevice, ID3D11DeviceContext* newCtx);

    ID3D11Buffer* NativeBuffer() const { return buffer_.Get(); }
    BufferBind BindType() const { return bind_; }
    BufferUsage Usage() const { return usage_; }
    uint32_t ByteSize() const { return byteSize_; }
    size_t CpuShadowBytes() const { return cpuShadow_.capacity(); }

private:
    bool CreateNativeBuffer(ID3D11Device* device);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer_;
    std::vector<uint8_t> cpuShadow_;
    BufferBind bind_ = BufferBind::Vertex;
    BufferUsage usage_ = BufferUsage::Default;
    uint32_t byteSize_ = 0;

    bool mappedDynamic_ = false;
    bool shadowLocked_ = false;
    bool shadowReadOnly_ = false;
    bool shadowValid_ = false;
    bool keepCpuShadow_ = false;
    uint32_t defaultLockCount_ = 0;
    uint32_t lockOffset_ = 0;
    uint32_t lockSize_ = 0;
    RendererPerfCounters* perfCounters_ = nullptr;
};

class GpuTexture;

class GpuSurface : public std::enable_shared_from_this<GpuSurface> {
public:
    static std::shared_ptr<GpuSurface> CreateRenderTarget(ID3D11Device* device,
                                                          uint32_t width,
                                                          uint32_t height,
                                                          PixelFormat format);
    static std::shared_ptr<GpuSurface> CreateDepthStencil(ID3D11Device* device,
                                                          uint32_t width,
                                                          uint32_t height,
                                                          PixelFormat format);
    static std::shared_ptr<GpuSurface> CreateOffscreenPlain(ID3D11Device* device,
                                                            uint32_t width,
                                                            uint32_t height,
                                                            PixelFormat format);
    static std::shared_ptr<GpuSurface> WrapTextureLevel(std::shared_ptr<GpuTexture> parent,
                                                        uint32_t mipLevel);
    static std::shared_ptr<GpuSurface> WrapSwapChainView(ID3D11RenderTargetView* rtv,
                                                         ID3D11DepthStencilView* dsv,
                                                         uint32_t width,
                                                         uint32_t height,
                                                         PixelFormat format,
                                                         bool isDepth);

    void UpdateWrappedViews(ID3D11RenderTargetView* rtv,
                            ID3D11DepthStencilView* dsv,
                            uint32_t width,
                            uint32_t height,
                            PixelFormat format);

    bool Lock(ID3D11DeviceContext* ctx, const Rect* rect, bool readOnly, void*& outBits, uint32_t& outPitch);
    void Unlock(ID3D11DeviceContext* ctx);
    void ReleaseDeviceResources();
    bool RecreateOffscreenPlain(ID3D11Device* newDevice);
    void AttachParentLevelResources(ID3D11Device* dev, ID3D11Texture2D* tex, ID3D11RenderTargetView* rtv);
    void SetScratchPool(std::weak_ptr<D3D11ScratchTexturePool> pool, const uint64_t* frameCounter) {
        scratchPool_ = std::move(pool);
        frameCounter_ = frameCounter;
    }

    ID3D11RenderTargetView* RTV() const { return rtv_.Get(); }
    ID3D11DepthStencilView* DSV() const { return dsv_.Get(); }
    ID3D11ShaderResourceView* GetOrCreateSRV(ID3D11Device* device);
    ID3D11Texture2D* NativeTexture() const { return texture_.Get(); }
    uint32_t SubresourceIndex() const { return mipLevel_; }
    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }
    PixelFormat Format() const { return format_; }
    TextureUsage Usage() const { return usage_; }
    std::shared_ptr<GpuTexture> ParentTexture() const { return parentTexture_; }
    SurfaceSnapshotState& SnapshotState();
    const SurfaceSnapshotState& SnapshotState() const;

private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> stagingTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_;
    std::shared_ptr<GpuTexture> parentTexture_;
    std::weak_ptr<D3D11ScratchTexturePool> scratchPool_;
    const uint64_t* frameCounter_ = nullptr;
    ID3D11Texture2D* pooledStagingTex_ = nullptr;
    std::vector<uint8_t> offscreenShadow_;
    bool mappedStaging_ = false;
    bool offscreenLocked_ = false;
    bool lockedReadOnly_ = false;
    Rect lockedRect_{};

    uint32_t width_ = 0;
    uint32_t height_ = 0;
    uint32_t mipLevel_ = 0;
    PixelFormat format_ = PixelFormat::Unknown;
    TextureUsage usage_ = TextureUsage::Default;
    SurfaceSnapshotState standaloneSnapshotState_{};
};

class GpuTexture : public std::enable_shared_from_this<GpuTexture> {
public:
    static std::shared_ptr<GpuTexture> Create(ID3D11Device* device, const TextureDesc& desc);

    bool LockLevel(uint32_t level, const Rect* rect, bool discard, bool readOnly, void*& outBits, uint32_t& outPitch);
    void UnlockLevel(ID3D11DeviceContext* ctx, uint32_t level);
    void ReleaseDeviceResources();
    bool SnapshotFromGpu(ID3D11Device* device, ID3D11DeviceContext* ctx);
    bool Recreate(ID3D11Device* newDevice, ID3D11DeviceContext* newCtx);
    size_t CpuShadowBytes() const;

    std::shared_ptr<GpuSurface> GetSurfaceLevel(uint32_t level);
    const SurfaceSnapshotState* MipSnapshotState(uint32_t level) const;
    void NotifyAllMipsModified();

    ID3D11Texture2D* NativeTexture() const { return texture_.Get(); }
    ID3D11ShaderResourceView* SRV() const { return srv_.Get(); }
    const TextureDesc& Desc() const { return desc_; }
    bool HasMantaAtlas() const { return mantaAtlas_; }
    void CopyAtlasIdentity(const GpuTexture& src) { mantaAtlas_ = src.mantaAtlas_; }
    void InspectAtlasGutter(const uint8_t* pixels, uint32_t pitch);

private:
    bool InitializeDeviceTextureAndViews(ID3D11Device* device);

    struct MipLevelData {
        uint32_t width = 1;
        uint32_t height = 1;
        uint32_t rowPitch = 0;
        std::vector<uint8_t> cpuShadow;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        bool locked = false;
        bool readOnly = false;
        bool hasSubRect = false;
        Rect subRect{};
        SurfaceSnapshotState snapshotState{};
    };

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_;
    TextureDesc desc_{};
    bool mantaAtlas_ = false;
    FormatLayoutInfo layout_{};
    std::vector<MipLevelData> mips_;
    std::vector<std::weak_ptr<GpuSurface>> cachedSurfaces_;
    std::vector<uint8_t> unpackScratch_;

    friend class GpuSurface;
};

void BuildD3D11InputElements(const VertexLayoutDesc& layout, std::vector<D3D11_INPUT_ELEMENT_DESC>& outElems);

class GpuVertexShader : public std::enable_shared_from_this<GpuVertexShader> {
public:
    static std::shared_ptr<GpuVertexShader> Create(ID3D11Device* device,
                                                   const void* dxbc,
                                                   size_t dxbcBytes,
                                                   const VertexLayoutDesc& layout,
                                                   std::string* outError = nullptr,
                                                   bool appendCrowdInstanceStream = false);

    ID3D11VertexShader* Shader() const { return shader_.Get(); }
    ID3D11InputLayout* InputLayout() const { return inputLayout_.Get(); }
    void SetMaxConstVecs(uint32_t count) { maxConstVecs_ = count; }
    uint32_t MaxConstVecs() const { return maxConstVecs_; }

private:
    Microsoft::WRL::ComPtr<ID3D11VertexShader> shader_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout_;
    uint32_t maxConstVecs_ = 256u;
};

class GpuPixelShader : public std::enable_shared_from_this<GpuPixelShader> {
public:
    static std::shared_ptr<GpuPixelShader> Create(ID3D11Device* device,
                                                  const void* dxbc,
                                                  size_t dxbcBytes,
                                                  std::string* outError = nullptr);

    ID3D11PixelShader* Shader() const { return shader_.Get(); }
    void SetMaxConstVecs(uint32_t count) { maxConstVecs_ = count; }
    uint32_t MaxConstVecs() const { return maxConstVecs_; }

private:
    Microsoft::WRL::ComPtr<ID3D11PixelShader> shader_;
    uint32_t maxConstVecs_ = 224u;
};

class GpuQuery {
public:
    static std::shared_ptr<GpuQuery> Create(ID3D11Device* device, QueryType type);

    bool Begin(ID3D11DeviceContext* ctx);
    bool End(ID3D11DeviceContext* ctx);
    int GetData(ID3D11DeviceContext* ctx, void* outData, uint32_t outBytes, bool flush);
    QueryType Type() const { return type_; }
    void ReleaseDeviceResources();
    bool Recreate(ID3D11Device* newDevice);

private:
    bool CreateNativeQuery(ID3D11Device* device);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11Query> query_;
    QueryType type_ = QueryType::Event;
};

} // namespace Synaptix::Renderer
