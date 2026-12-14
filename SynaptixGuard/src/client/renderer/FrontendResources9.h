#pragma once

#include "renderer/D3D11Renderer.h"
#include "renderer/D3D9Mapping.h"
#include "renderer/D3D9ShaderTranslator.h"
#include "renderer/D3D9StateSnapshot.h"

#include <d3d9.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Synaptix::Client::Renderer {

struct ShaderStageSemantic;
class FrontendVertexShader9;
class FrontendPixelShader9;

using UnimplementedCallback = void (*)(const char* slotName);

struct DevicePoolTracker {
    struct CachedVsKey {
        uint64_t tokenHash = 0;
        uint64_t layoutSig = 0;
        uint64_t psInputsSig = 0;
        std::vector<DWORD> tokens;
        bool operator==(const CachedVsKey& rhs) const {
            return tokenHash == rhs.tokenHash && layoutSig == rhs.layoutSig &&
                   psInputsSig == rhs.psInputsSig && tokens == rhs.tokens;
        }
    };
    struct CachedVsKeyHash {
        size_t operator()(const CachedVsKey& k) const {
            return static_cast<size_t>(k.tokenHash ^ k.layoutSig ^ (k.psInputsSig * 0x9E3779B97F4A7C15ull));
        }
    };
    struct CachedPsKey {
        uint64_t tokenHash = 0;
        std::vector<DWORD> tokens;
        bool operator==(const CachedPsKey& rhs) const {
            return tokenHash == rhs.tokenHash && tokens == rhs.tokens;
        }
    };
    struct CachedPsKeyHash {
        size_t operator()(const CachedPsKey& k) const {
            return static_cast<size_t>(k.tokenHash);
        }
    };

    IDirect3DDevice9* device = nullptr;
    std::shared_ptr<D3D11Renderer> backend;
    std::atomic<uint32_t> userDefaultPoolCount{0};
    std::atomic<uint64_t> deviceEpoch{1};
    bool timingEnabled = false;
    bool suppressBridgeTiming = false;
    UnimplementedCallback unimplementedLog = nullptr;
    std::mutex shaderCacheMutex;
    std::unordered_map<CachedVsKey, std::shared_ptr<GpuVertexShader>, CachedVsKeyHash> vsCache;
    std::unordered_map<CachedVsKey, CrowdBaseLayout, CachedVsKeyHash> vsCrowdBaseLayoutCache;
    std::unordered_map<CachedPsKey, std::shared_ptr<GpuPixelShader>, CachedPsKeyHash> psCache;
    std::vector<FrontendVertexShader9*> liveVs;
    std::vector<FrontendPixelShader9*> livePs;

    void InvalidateAllShaders();
};

inline void ReportUnimplementedSlot(const std::shared_ptr<DevicePoolTracker>& tracker, const char* slotName) {
    if (tracker && tracker->unimplementedLog) {
        tracker->unimplementedLog(slotName);
    }
}

class FrontendTexture9;

class FrontendSurface9 final : public IDirect3DSurface9 {
public:
    FrontendSurface9(std::shared_ptr<DevicePoolTracker> tracker,
                     std::shared_ptr<GpuSurface> gpuSurface,
                     D3DPOOL pool,
                     DWORD usage,
                     D3DFORMAT d3dFormat,
                     bool countsTowardDefaultPool,
                     FrontendTexture9* parentTexture = nullptr);
    ~FrontendSurface9();

    void ReplaceBacking(std::shared_ptr<GpuSurface> gpuSurface, D3DFORMAT d3dFormat);
    std::shared_ptr<GpuSurface> Backing() const { return surface_; }
    GpuSurface* BackingRaw() const { return surface_.get(); }
    D3DPOOL Pool() const { return pool_; }
    ULONG CurrentRefCount() const { return refCount_; }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IDirect3DResource9
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, const void* pData, DWORD SizeOfData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override;
    DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override;
    DWORD STDMETHODCALLTYPE GetPriority() override;
    void STDMETHODCALLTYPE PreLoad() override;
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override;

    // IDirect3DSurface9
    HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void** ppContainer) override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC* pDesc) override;
    HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT* pLockedRect, const RECT* pRect, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE UnlockRect() override;
    HRESULT STDMETHODCALLTYPE GetDC(HDC* phdc) override;
    HRESULT STDMETHODCALLTYPE ReleaseDC(HDC hdc) override;

private:
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::shared_ptr<GpuSurface> surface_;
    D3DPOOL pool_ = D3DPOOL_DEFAULT;
    DWORD usage_ = 0;
    D3DFORMAT d3dFormat_ = D3DFMT_UNKNOWN;
    bool countsTowardDefaultPool_ = false;
    FrontendTexture9* parentTexture_ = nullptr;
    DWORD priority_ = 0;
};

class FrontendTexture9 final : public IDirect3DTexture9 {
public:
    FrontendTexture9(std::shared_ptr<DevicePoolTracker> tracker,
                     std::shared_ptr<GpuTexture> gpuTexture,
                     D3DPOOL pool,
                     DWORD usage,
                     D3DFORMAT d3dFormat);
    ~FrontendTexture9();

    std::shared_ptr<GpuTexture> Backing() const { return texture_; }
    GpuTexture* BackingRaw() const { return texture_.get(); }
    D3DPOOL Pool() const { return pool_; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IDirect3DResource9
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, const void* pData, DWORD SizeOfData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override;
    DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override;
    DWORD STDMETHODCALLTYPE GetPriority() override;
    void STDMETHODCALLTYPE PreLoad() override;
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override;

    // IDirect3DBaseTexture9
    DWORD STDMETHODCALLTYPE SetLOD(DWORD LODNew) override;
    DWORD STDMETHODCALLTYPE GetLOD() override;
    DWORD STDMETHODCALLTYPE GetLevelCount() override;
    HRESULT STDMETHODCALLTYPE SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) override;
    D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE GetAutoGenFilterType() override;
    void STDMETHODCALLTYPE GenerateMipSubLevels() override;

    // IDirect3DTexture9
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT Level, D3DSURFACE_DESC* pDesc) override;
    HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT Level, IDirect3DSurface9** ppSurfaceLevel) override;
    HRESULT STDMETHODCALLTYPE LockRect(UINT Level, D3DLOCKED_RECT* pLockedRect, const RECT* pRect, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE UnlockRect(UINT Level) override;
    HRESULT STDMETHODCALLTYPE AddDirtyRect(const RECT* pDirtyRect) override;

private:
    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::shared_ptr<GpuTexture> texture_;
    D3DPOOL pool_ = D3DPOOL_MANAGED;
    DWORD usage_ = 0;
    D3DFORMAT d3dFormat_ = D3DFMT_UNKNOWN;
    bool countsTowardDefaultPool_ = false;
    std::vector<FrontendSurface9*> levelSurfaces_;
    DWORD priority_ = 0;
    DWORD lod_ = 0;
    D3DTEXTUREFILTERTYPE autoGenFilter_ = D3DTEXF_LINEAR;
};

class FrontendVertexBuffer9 final : public IDirect3DVertexBuffer9 {
public:
    FrontendVertexBuffer9(std::shared_ptr<DevicePoolTracker> tracker,
                          std::shared_ptr<GpuBuffer> buffer,
                          DWORD usage,
                          DWORD fvf,
                          D3DPOOL pool);
    ~FrontendVertexBuffer9();

    std::shared_ptr<GpuBuffer> Backing() const { return buffer_; }
    GpuBuffer* BackingRaw() const { return buffer_.get(); }
    DWORD FVF() const { return fvf_; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, const void* pData, DWORD SizeOfData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override;
    DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override;
    DWORD STDMETHODCALLTYPE GetPriority() override;
    void STDMETHODCALLTYPE PreLoad() override;
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override;

    HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE Unlock() override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC* pDesc) override;

private:
    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::shared_ptr<GpuBuffer> buffer_;
    DWORD usage_ = 0;
    DWORD fvf_ = 0;
    D3DPOOL pool_ = D3DPOOL_DEFAULT;
    bool countsTowardDefaultPool_ = false;
    DWORD priority_ = 0;
};

class FrontendIndexBuffer9 final : public IDirect3DIndexBuffer9 {
public:
    FrontendIndexBuffer9(std::shared_ptr<DevicePoolTracker> tracker,
                         std::shared_ptr<GpuBuffer> buffer,
                         DWORD usage,
                         D3DFORMAT format,
                         D3DPOOL pool);
    ~FrontendIndexBuffer9();

    std::shared_ptr<GpuBuffer> Backing() const { return buffer_; }
    GpuBuffer* BackingRaw() const { return buffer_.get(); }
    bool Is32Bit() const { return format_ == D3DFMT_INDEX32; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, const void* pData, DWORD SizeOfData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override;
    DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override;
    DWORD STDMETHODCALLTYPE GetPriority() override;
    void STDMETHODCALLTYPE PreLoad() override;
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override;

    HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) override;
    HRESULT STDMETHODCALLTYPE Unlock() override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC* pDesc) override;

private:
    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::shared_ptr<GpuBuffer> buffer_;
    DWORD usage_ = 0;
    D3DFORMAT format_ = D3DFMT_INDEX16;
    D3DPOOL pool_ = D3DPOOL_DEFAULT;
    bool countsTowardDefaultPool_ = false;
    DWORD priority_ = 0;
};

class FrontendVertexDeclaration9 final : public IDirect3DVertexDeclaration9 {
public:
    FrontendVertexDeclaration9(std::shared_ptr<DevicePoolTracker> tracker,
                               const D3DVERTEXELEMENT9* elements,
                               size_t count);

    const VertexLayoutDesc& Layout() const noexcept { return layout_; }
    uint64_t LayoutSig() const noexcept { return layoutSig_; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE GetDeclaration(D3DVERTEXELEMENT9* pElement, UINT* pNumElements) override;

private:
    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::vector<D3DVERTEXELEMENT9> elements_;
    VertexLayoutDesc layout_{};
    uint64_t layoutSig_ = 0;
};

class FrontendVertexShader9 final : public IDirect3DVertexShader9 {
public:
    FrontendVertexShader9(std::shared_ptr<DevicePoolTracker> tracker, std::vector<DWORD> tokens);
    ~FrontendVertexShader9();

    void InvalidateCompiledLocked();
    uint64_t TokenHash() const { return hash_; }
    const std::vector<DWORD>& Tokens() const { return tokens_; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }
    std::shared_ptr<GpuVertexShader> GetOrCompile(const VertexLayoutDesc& layout,
                                                  const FrontendPixelShader9* pixelShader,
                                                  bool* outNewlyFailed = nullptr);
    GpuVertexShader* GetOrCompileRaw(const VertexLayoutDesc& layout,
                                     uint64_t layoutSig,
                                     FrontendPixelShader9* pixelShader,
                                     bool* outNewlyFailed = nullptr);
    GpuVertexShader* GetOrCompileInstancedRaw(const VertexLayoutDesc& layout,
                                              uint64_t layoutSig,
                                              FrontendPixelShader9* pixelShader,
                                              bool* outNewlyFailed = nullptr,
                                              CrowdBaseLayout* outCrowdBaseLayout = nullptr);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE GetFunction(void* pData, UINT* pSizeOfData) override;

private:
    struct CompiledEntry {
        std::shared_ptr<GpuVertexShader> shader;
        CrowdBaseLayout crowdBaseLayout{};
        bool attempted = false;
        bool reportedFailure = false;
    };

    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::vector<DWORD> tokens_;
    uint64_t hash_ = 0;
    std::unordered_map<uint64_t, CompiledEntry> compiledByLayout_;
    std::unordered_map<uint64_t, CompiledEntry> compiledInstByLayout_;
    uint64_t lastSig_ = 0;
    GpuVertexShader* lastRaw_ = nullptr;
    bool hasLast_ = false;
    uint64_t lastInstSig_ = 0;
    GpuVertexShader* lastInstRaw_ = nullptr;
    CrowdBaseLayout lastInstBaseLayout_{};
    bool hasLastInst_ = false;
    uint64_t compiledEpoch_ = 0;
};

class FrontendPixelShader9 final : public IDirect3DPixelShader9 {
public:
    FrontendPixelShader9(std::shared_ptr<DevicePoolTracker> tracker, std::vector<DWORD> tokens);
    ~FrontendPixelShader9();

    void InvalidateCompiledLocked();
    uint64_t TokenHash() const { return hash_; }
    __forceinline ULONG AddRefFast() noexcept { return ++refCount_; }
    __forceinline ULONG ReleaseFast() noexcept {
        const ULONG c = --refCount_;
        if (c == 0) DestroySelf();
        return c;
    }
    std::shared_ptr<GpuPixelShader> GetOrCompile(bool* outNewlyFailed = nullptr);
    GpuPixelShader* GetOrCompileRaw(bool* outNewlyFailed = nullptr);
    const std::vector<ShaderStageSemantic>& InputSemantics();
    uint64_t InputSemanticsHash();

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE GetFunction(void* pData, UINT* pSizeOfData) override;

private:
    __declspec(noinline) void DestroySelf() noexcept;
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::vector<DWORD> tokens_;
    uint64_t hash_ = 0;
    std::shared_ptr<GpuPixelShader> compiled_;
    std::vector<ShaderStageSemantic> inputSemantics_;
    uint64_t inputSemanticsHash_ = 0;
    bool semanticsParsed_ = false;
    bool attempted_ = false;
    bool reportedFailure_ = false;
    uint64_t compiledEpoch_ = 0;
};

class FrontendDevice9;

class FrontendStateBlock9 final : public IDirect3DStateBlock9 {
public:
    FrontendStateBlock9(FrontendDevice9* owner,
                        std::shared_ptr<DevicePoolTracker> tracker,
                        const D3D9StateSnapshot& initial,
                        const D3D9StateMask& mask);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    HRESULT STDMETHODCALLTYPE Capture() override;
    HRESULT STDMETHODCALLTYPE Apply() override;

private:
    ULONG refCount_{1};
    FrontendDevice9* owner_ = nullptr;
    std::shared_ptr<DevicePoolTracker> tracker_;
    D3D9StateSnapshot snapshot_;
    D3D9StateMask mask_;
};

class FrontendQuery9 final : public IDirect3DQuery9 {
public:
    FrontendQuery9(std::shared_ptr<DevicePoolTracker> tracker,
                   std::shared_ptr<GpuQuery> gpuQuery,
                   D3DQUERYTYPE d3dType);

    static bool IsSupportedQueryType(D3DQUERYTYPE type);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObj) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
    D3DQUERYTYPE STDMETHODCALLTYPE GetType() override;
    DWORD STDMETHODCALLTYPE GetDataSize() override;
    HRESULT STDMETHODCALLTYPE Issue(DWORD dwIssueFlags) override;
    HRESULT STDMETHODCALLTYPE GetData(void* pData, DWORD dwSize, DWORD dwGetDataFlags) override;

private:
    ULONG refCount_{1};
    std::shared_ptr<DevicePoolTracker> tracker_;
    std::shared_ptr<GpuQuery> query_;
    D3DQUERYTYPE d3dType_ = D3DQUERYTYPE_EVENT;
};

} // namespace Synaptix::Client::Renderer
