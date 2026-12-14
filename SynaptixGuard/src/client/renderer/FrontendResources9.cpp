#include "renderer/FrontendResources9.h"
#include "renderer/FrontendDevice9.h"
#include "renderer/D3D9ShaderTranslator.h"

#include <intrin.h>
#include <algorithm>
#include <cstring>

namespace Synaptix::Client::Renderer {

namespace {

uint64_t HashShaderTokens(const std::vector<DWORD>& tokens) {
    uint64_t h = 14695981039346656037ull;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(tokens.data());
    const size_t n = tokens.size() * sizeof(DWORD);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h ? h : 1ull;
}

const std::vector<ShaderStageSemantic>& DefaultFfPixelInputSemantics() {
    static const std::vector<ShaderStageSemantic> kSemantics = FixedFunctionPixelInputSemantics();
    return kSemantics;
}

uint64_t DefaultFfPixelSemanticsHash() {
    static const uint64_t kHash = ComputeSemanticsHash(DefaultFfPixelInputSemantics());
    return kHash;
}

uint64_t CombineVsSignature(uint64_t layoutSig, uint64_t psSig) {
    const uint64_t combined = layoutSig ^ (psSig * 0x9E3779B97F4A7C15ull);
    return combined ? combined : 1ull;
}

struct ScopedResourceCycleTimer {
    D3D11Renderer* backend = nullptr;
    void (D3D11Renderer::*addFn)(uint64_t) = nullptr;
    uint64_t startTsc = 0;

    ScopedResourceCycleTimer(const std::shared_ptr<DevicePoolTracker>& tracker,
                             void (D3D11Renderer::*fn)(uint64_t))
        : addFn(fn) {
        if (tracker && tracker->timingEnabled && !tracker->suppressBridgeTiming && tracker->backend) {
            backend = tracker->backend.get();
            startTsc = __rdtsc();
        }
    }
    ~ScopedResourceCycleTimer() {
        if (backend) {
            (backend->*addFn)(__rdtsc() - startTsc);
        }
    }
};

template <typename T>
HRESULT QueryUnknownOrTarget(T* self, REFIID riid, const IID& target1, void** ppvObj) {
    if (!ppvObj) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == target1) {
        *ppvObj = self;
        self->AddRef();
        return S_OK;
    }
    *ppvObj = nullptr;
    return E_NOINTERFACE;
}

template <typename T>
HRESULT QueryResourceOrTarget(T* self, REFIID riid, const IID& target1, void** ppvObj) {
    if (!ppvObj) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == target1) {
        *ppvObj = self;
        self->AddRef();
        return S_OK;
    }
    *ppvObj = nullptr;
    return E_NOINTERFACE;
}

} // namespace

// ============================================================================
// DevicePoolTracker / FrontendSurface9
// ============================================================================

void DevicePoolTracker::InvalidateAllShaders() {
    std::lock_guard<std::mutex> lock(shaderCacheMutex);
    vsCache.clear();
    psCache.clear();
    for (FrontendVertexShader9* vs : liveVs) {
        if (vs) vs->InvalidateCompiledLocked();
    }
    for (FrontendPixelShader9* ps : livePs) {
        if (ps) ps->InvalidateCompiledLocked();
    }
    deviceEpoch.fetch_add(1);
}

FrontendSurface9::FrontendSurface9(std::shared_ptr<DevicePoolTracker> tracker,
                                   std::shared_ptr<GpuSurface> gpuSurface,
                                   D3DPOOL pool,
                                   DWORD usage,
                                   D3DFORMAT d3dFormat,
                                   bool countsTowardDefaultPool,
                                   FrontendTexture9* parentTexture)
    : tracker_(std::move(tracker)),
      surface_(std::move(gpuSurface)),
      pool_(pool),
      usage_(usage),
      d3dFormat_(d3dFormat),
      countsTowardDefaultPool_(countsTowardDefaultPool),
      parentTexture_(parentTexture) {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_add(1);
    }
}

FrontendSurface9::~FrontendSurface9() {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->FlushPendingBatch();
    }
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_sub(1);
    }
}

void FrontendSurface9::ReplaceBacking(std::shared_ptr<GpuSurface> gpuSurface, D3DFORMAT d3dFormat) {
    surface_ = std::move(gpuSurface);
    d3dFormat_ = d3dFormat;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryResourceOrTarget(this, riid, __uuidof(IDirect3DSurface9), ppvObj);
}

ULONG STDMETHODCALLTYPE FrontendSurface9::AddRef() {
    if (parentTexture_) return parentTexture_->AddRef();
    return ++refCount_;
}

ULONG STDMETHODCALLTYPE FrontendSurface9::Release() {
    if (parentTexture_) return parentTexture_->Release();
    const ULONG c = --refCount_;
    if (c == 0) delete this;
    return c;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::SetPrivateData(REFGUID, const void*, DWORD, DWORD) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendSurface9::GetPrivateData(REFGUID, void*, DWORD*) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendSurface9::FreePrivateData(REFGUID) { return D3D_OK; }
DWORD STDMETHODCALLTYPE FrontendSurface9::SetPriority(DWORD p) { const DWORD old = priority_; priority_ = p; return old; }
DWORD STDMETHODCALLTYPE FrontendSurface9::GetPriority() { return priority_; }
void STDMETHODCALLTYPE FrontendSurface9::PreLoad() {}
D3DRESOURCETYPE STDMETHODCALLTYPE FrontendSurface9::GetType() { return D3DRTYPE_SURFACE; }

HRESULT STDMETHODCALLTYPE FrontendSurface9::GetContainer(REFIID riid, void** ppContainer) {
    if (!ppContainer) return D3DERR_INVALIDCALL;
    if (parentTexture_) return parentTexture_->QueryInterface(riid, ppContainer);
    return GetDevice(reinterpret_cast<IDirect3DDevice9**>(ppContainer));
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::GetDesc(D3DSURFACE_DESC* pDesc) {
    if (!pDesc || !surface_) return D3DERR_INVALIDCALL;
    std::memset(pDesc, 0, sizeof(D3DSURFACE_DESC));
    pDesc->Format = (d3dFormat_ != D3DFMT_UNKNOWN) ? d3dFormat_ : ToD3DFormat(surface_->Format());
    pDesc->Type = D3DRTYPE_SURFACE;
    pDesc->Usage = usage_;
    pDesc->Pool = pool_;
    pDesc->MultiSampleType = D3DMULTISAMPLE_NONE;
    pDesc->MultiSampleQuality = 0;
    pDesc->Width = surface_->Width();
    pDesc->Height = surface_->Height();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::LockRect(D3DLOCKED_RECT* pLockedRect, const RECT* pRect, DWORD Flags) {
    if (!pLockedRect || !surface_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    Rect sub{};
    const Rect* pSub = nullptr;
    if (pRect) {
        sub = {pRect->left, pRect->top, pRect->right, pRect->bottom};
        pSub = &sub;
    }
    const bool readOnly = (Flags & D3DLOCK_READONLY) != 0;
    tracker_->backend->DrainForResourceAccess();
    void* bits = nullptr;
    uint32_t pitch = 0;
    if (!surface_->Lock(tracker_->backend->Context(), pSub, readOnly, bits, pitch)) {
        return D3DERR_INVALIDCALL;
    }
    pLockedRect->pBits = bits;
    pLockedRect->Pitch = static_cast<INT>(pitch);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::UnlockRect() {
    if (!surface_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    tracker_->backend->FlushPendingBatch();
    surface_->Unlock(tracker_->backend->Context());
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::GetDC(HDC*) {
    ReportUnimplementedSlot(tracker_, "IDirect3DSurface9::GetDC");
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE FrontendSurface9::ReleaseDC(HDC) {
    ReportUnimplementedSlot(tracker_, "IDirect3DSurface9::ReleaseDC");
    return E_NOTIMPL;
}

// ============================================================================
// FrontendTexture9
// ============================================================================

FrontendTexture9::FrontendTexture9(std::shared_ptr<DevicePoolTracker> tracker,
                                   std::shared_ptr<GpuTexture> gpuTexture,
                                   D3DPOOL pool,
                                   DWORD usage,
                                   D3DFORMAT d3dFormat)
    : tracker_(std::move(tracker)),
      texture_(std::move(gpuTexture)),
      pool_(pool),
      usage_(usage),
      d3dFormat_(d3dFormat),
      countsTowardDefaultPool_(pool == D3DPOOL_DEFAULT) {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_add(1);
    }
    if (texture_) {
        levelSurfaces_.resize(texture_->Desc().mipLevels, nullptr);
    }
}

FrontendTexture9::~FrontendTexture9() {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->FlushPendingBatch();
    }
    for (FrontendSurface9* surf : levelSurfaces_) {
        delete surf;
    }
    levelSurfaces_.clear();
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_sub(1);
    }
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
        riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DTexture9)) {
        *ppvObj = this;
        AddRef();
        return S_OK;
    }
    *ppvObj = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) void FrontendTexture9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendTexture9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendTexture9::Release() { return ReleaseFast(); }

HRESULT STDMETHODCALLTYPE FrontendTexture9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::SetPrivateData(REFGUID, const void*, DWORD, DWORD) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendTexture9::GetPrivateData(REFGUID, void*, DWORD*) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendTexture9::FreePrivateData(REFGUID) { return D3D_OK; }
DWORD STDMETHODCALLTYPE FrontendTexture9::SetPriority(DWORD p) { const DWORD old = priority_; priority_ = p; return old; }
DWORD STDMETHODCALLTYPE FrontendTexture9::GetPriority() { return priority_; }
void STDMETHODCALLTYPE FrontendTexture9::PreLoad() {}
D3DRESOURCETYPE STDMETHODCALLTYPE FrontendTexture9::GetType() { return D3DRTYPE_TEXTURE; }

DWORD STDMETHODCALLTYPE FrontendTexture9::SetLOD(DWORD l) { const DWORD old = lod_; lod_ = l; return old; }
DWORD STDMETHODCALLTYPE FrontendTexture9::GetLOD() { return lod_; }
DWORD STDMETHODCALLTYPE FrontendTexture9::GetLevelCount() { return texture_ ? texture_->Desc().mipLevels : 0; }
HRESULT STDMETHODCALLTYPE FrontendTexture9::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE ft) { autoGenFilter_ = ft; return D3D_OK; }
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE FrontendTexture9::GetAutoGenFilterType() { return autoGenFilter_; }
void STDMETHODCALLTYPE FrontendTexture9::GenerateMipSubLevels() {}

HRESULT STDMETHODCALLTYPE FrontendTexture9::GetLevelDesc(UINT Level, D3DSURFACE_DESC* pDesc) {
    if (!pDesc || !texture_ || Level >= texture_->Desc().mipLevels) return D3DERR_INVALIDCALL;
    std::memset(pDesc, 0, sizeof(D3DSURFACE_DESC));
    pDesc->Format = (d3dFormat_ != D3DFMT_UNKNOWN) ? d3dFormat_ : ToD3DFormat(texture_->Desc().format);
    pDesc->Type = D3DRTYPE_SURFACE;
    pDesc->Usage = usage_;
    pDesc->Pool = pool_;
    pDesc->MultiSampleType = D3DMULTISAMPLE_NONE;
    pDesc->MultiSampleQuality = 0;
    pDesc->Width = (std::max)(1u, texture_->Desc().width >> Level);
    pDesc->Height = (std::max)(1u, texture_->Desc().height >> Level);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::GetSurfaceLevel(UINT Level, IDirect3DSurface9** ppSurfaceLevel) {
    if (!ppSurfaceLevel || !texture_ || Level >= levelSurfaces_.size()) return D3DERR_INVALIDCALL;
    if (!levelSurfaces_[Level]) {
        auto gpuSurf = texture_->GetSurfaceLevel(Level);
        if (!gpuSurf) return D3DERR_INVALIDCALL;
        // Surface child forwards AddRef/Release to this texture so it never counts separately toward D3DPOOL_DEFAULT.
        levelSurfaces_[Level] = new FrontendSurface9(tracker_, gpuSurf, pool_, usage_, d3dFormat_, false, this);
    }
    AddRef();
    *ppSurfaceLevel = levelSurfaces_[Level];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::LockRect(UINT Level, D3DLOCKED_RECT* pLockedRect, const RECT* pRect, DWORD Flags) {
    if (!pLockedRect || !texture_) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    Rect sub{};
    const Rect* pSub = nullptr;
    if (pRect) {
        sub = {pRect->left, pRect->top, pRect->right, pRect->bottom};
        pSub = &sub;
    }
    void* bits = nullptr;
    uint32_t pitch = 0;
    const bool discard = (Flags & D3DLOCK_DISCARD) != 0;
    const bool readOnly = (Flags & D3DLOCK_READONLY) != 0;
    if (tracker_ && tracker_->backend) {
        tracker_->backend->DrainForResourceAccess();
    }
    if (!texture_->LockLevel(Level, pSub, discard, readOnly, bits, pitch)) {
        return D3DERR_INVALIDCALL;
    }
    pLockedRect->pBits = bits;
    pLockedRect->Pitch = static_cast<INT>(pitch);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::UnlockRect(UINT Level) {
    if (!texture_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    tracker_->backend->FlushPendingBatch();
    texture_->UnlockLevel(tracker_->backend->Context(), Level);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendTexture9::AddDirtyRect(const RECT*) { return D3D_OK; }

// ============================================================================
// FrontendVertexBuffer9
// ============================================================================

FrontendVertexBuffer9::FrontendVertexBuffer9(std::shared_ptr<DevicePoolTracker> tracker,
                                             std::shared_ptr<GpuBuffer> buffer,
                                             DWORD usage,
                                             DWORD fvf,
                                             D3DPOOL pool)
    : tracker_(std::move(tracker)),
      buffer_(std::move(buffer)),
      usage_(usage),
      fvf_(fvf),
      pool_(pool),
      countsTowardDefaultPool_(pool == D3DPOOL_DEFAULT) {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_add(1);
    }
}

FrontendVertexBuffer9::~FrontendVertexBuffer9() {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_sub(1);
    }
}

HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryResourceOrTarget(this, riid, __uuidof(IDirect3DVertexBuffer9), ppvObj);
}
__declspec(noinline) void FrontendVertexBuffer9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendVertexBuffer9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendVertexBuffer9::Release() { return ReleaseFast(); }
HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::SetPrivateData(REFGUID, const void*, DWORD, DWORD) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::GetPrivateData(REFGUID, void*, DWORD*) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::FreePrivateData(REFGUID) { return D3D_OK; }
DWORD STDMETHODCALLTYPE FrontendVertexBuffer9::SetPriority(DWORD p) { const DWORD o = priority_; priority_ = p; return o; }
DWORD STDMETHODCALLTYPE FrontendVertexBuffer9::GetPriority() { return priority_; }
void STDMETHODCALLTYPE FrontendVertexBuffer9::PreLoad() {}
D3DRESOURCETYPE STDMETHODCALLTYPE FrontendVertexBuffer9::GetType() { return D3DRTYPE_VERTEXBUFFER; }

HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) {
    if (!ppbData || !buffer_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    BufferLockMode mode = BufferLockMode::ReadWrite;
    if (Flags & D3DLOCK_DISCARD) mode = BufferLockMode::WriteDiscard;
    else if (Flags & D3DLOCK_NOOVERWRITE) mode = BufferLockMode::WriteNoOverwrite;
    else if (Flags & D3DLOCK_READONLY) mode = BufferLockMode::ReadOnly;
    return buffer_->Lock(tracker_->backend->Context(), OffsetToLock, SizeToLock, mode, ppbData)
               ? D3D_OK
               : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::Unlock() {
    if (!buffer_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    buffer_->Unlock(tracker_->backend->Context());
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendVertexBuffer9::GetDesc(D3DVERTEXBUFFER_DESC* pDesc) {
    if (!pDesc || !buffer_) return D3DERR_INVALIDCALL;
    pDesc->Format = D3DFMT_VERTEXDATA;
    pDesc->Type = D3DRTYPE_VERTEXBUFFER;
    pDesc->Usage = usage_;
    pDesc->Pool = pool_;
    pDesc->Size = buffer_->ByteSize();
    pDesc->FVF = fvf_;
    return D3D_OK;
}

// ============================================================================
// FrontendIndexBuffer9
// ============================================================================

FrontendIndexBuffer9::FrontendIndexBuffer9(std::shared_ptr<DevicePoolTracker> tracker,
                                           std::shared_ptr<GpuBuffer> buffer,
                                           DWORD usage,
                                           D3DFORMAT format,
                                           D3DPOOL pool)
    : tracker_(std::move(tracker)),
      buffer_(std::move(buffer)),
      usage_(usage),
      format_(format),
      pool_(pool),
      countsTowardDefaultPool_(pool == D3DPOOL_DEFAULT) {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_add(1);
    }
}

FrontendIndexBuffer9::~FrontendIndexBuffer9() {
    if (countsTowardDefaultPool_ && tracker_) {
        tracker_->userDefaultPoolCount.fetch_sub(1);
    }
}

HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryResourceOrTarget(this, riid, __uuidof(IDirect3DIndexBuffer9), ppvObj);
}
__declspec(noinline) void FrontendIndexBuffer9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendIndexBuffer9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendIndexBuffer9::Release() { return ReleaseFast(); }
HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::SetPrivateData(REFGUID, const void*, DWORD, DWORD) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::GetPrivateData(REFGUID, void*, DWORD*) { return D3DERR_NOTFOUND; }
HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::FreePrivateData(REFGUID) { return D3D_OK; }
DWORD STDMETHODCALLTYPE FrontendIndexBuffer9::SetPriority(DWORD p) { const DWORD o = priority_; priority_ = p; return o; }
DWORD STDMETHODCALLTYPE FrontendIndexBuffer9::GetPriority() { return priority_; }
void STDMETHODCALLTYPE FrontendIndexBuffer9::PreLoad() {}
D3DRESOURCETYPE STDMETHODCALLTYPE FrontendIndexBuffer9::GetType() { return D3DRTYPE_INDEXBUFFER; }

HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) {
    if (!ppbData || !buffer_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    BufferLockMode mode = BufferLockMode::ReadWrite;
    if (Flags & D3DLOCK_DISCARD) mode = BufferLockMode::WriteDiscard;
    else if (Flags & D3DLOCK_NOOVERWRITE) mode = BufferLockMode::WriteNoOverwrite;
    else if (Flags & D3DLOCK_READONLY) mode = BufferLockMode::ReadOnly;
    return buffer_->Lock(tracker_->backend->Context(), OffsetToLock, SizeToLock, mode, ppbData)
               ? D3D_OK
               : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::Unlock() {
    if (!buffer_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesLock);
    tracker_->backend->DrainForResourceAccess();
    buffer_->Unlock(tracker_->backend->Context());
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendIndexBuffer9::GetDesc(D3DINDEXBUFFER_DESC* pDesc) {
    if (!pDesc || !buffer_) return D3DERR_INVALIDCALL;
    pDesc->Format = format_;
    pDesc->Type = D3DRTYPE_INDEXBUFFER;
    pDesc->Usage = usage_;
    pDesc->Pool = pool_;
    pDesc->Size = buffer_->ByteSize();
    return D3D_OK;
}

// ============================================================================
// FrontendVertexDeclaration9
// ============================================================================

FrontendVertexDeclaration9::FrontendVertexDeclaration9(std::shared_ptr<DevicePoolTracker> tracker,
                                                       const D3DVERTEXELEMENT9* elements,
                                                       size_t count)
    : tracker_(std::move(tracker)) {
    if (elements && count > 0) {
        elements_.assign(elements, elements + count);
        ConvertDeclToLayout(elements_.data(), elements_.size(), layout_);
        layoutSig_ = (layout_.count > 0) ? ComputeShaderLayoutSignature(layout_) : 0u;
    }
}

HRESULT STDMETHODCALLTYPE FrontendVertexDeclaration9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryUnknownOrTarget(this, riid, __uuidof(IDirect3DVertexDeclaration9), ppvObj);
}
__declspec(noinline) void FrontendVertexDeclaration9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendVertexDeclaration9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendVertexDeclaration9::Release() { return ReleaseFast(); }
HRESULT STDMETHODCALLTYPE FrontendVertexDeclaration9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendVertexDeclaration9::GetDeclaration(D3DVERTEXELEMENT9* pElement, UINT* pNumElements) {
    if (!pNumElements) return D3DERR_INVALIDCALL;
    *pNumElements = static_cast<UINT>(elements_.size());
    if (pElement && !elements_.empty()) {
        std::memcpy(pElement, elements_.data(), elements_.size() * sizeof(D3DVERTEXELEMENT9));
    }
    return D3D_OK;
}

// ============================================================================
// FrontendVertexShader9 / FrontendPixelShader9
// ============================================================================

template <typename ShaderT>
void RegisterLiveShader(const std::shared_ptr<DevicePoolTracker>& tracker,
                        std::vector<ShaderT*>& list,
                        ShaderT* self) {
    if (!tracker) return;
    std::lock_guard<std::mutex> lock(tracker->shaderCacheMutex);
    list.push_back(self);
}

template <typename ShaderT>
void UnregisterLiveShader(const std::shared_ptr<DevicePoolTracker>& tracker,
                          std::vector<ShaderT*>& list,
                          ShaderT* self) {
    if (!tracker) return;
    std::lock_guard<std::mutex> lock(tracker->shaderCacheMutex);
    list.erase(std::remove(list.begin(), list.end(), self), list.end());
}

FrontendVertexShader9::FrontendVertexShader9(std::shared_ptr<DevicePoolTracker> tracker, std::vector<DWORD> tokens)
    : tracker_(std::move(tracker)), tokens_(std::move(tokens)) {
    hash_ = HashShaderTokens(tokens_);
    if (tracker_) {
        compiledEpoch_ = tracker_->deviceEpoch.load();
        RegisterLiveShader(tracker_, tracker_->liveVs, this);
    }
}

FrontendVertexShader9::~FrontendVertexShader9() {
    if (tracker_) {
        UnregisterLiveShader(tracker_, tracker_->liveVs, this);
    }
}

void FrontendVertexShader9::InvalidateCompiledLocked() {
    compiledByLayout_.clear();
    compiledInstByLayout_.clear();
    lastSig_ = 0;
    lastRaw_ = nullptr;
    hasLast_ = false;
    lastInstSig_ = 0;
    lastInstRaw_ = nullptr;
    hasLastInst_ = false;
    compiledEpoch_ = 0;
}

GpuVertexShader* FrontendVertexShader9::GetOrCompileRaw(const VertexLayoutDesc& layout,
                                                        uint64_t layoutSig,
                                                        FrontendPixelShader9* pixelShader,
                                                        bool* outNewlyFailed) {
    if (outNewlyFailed) *outNewlyFailed = false;
    if (!tracker_ || !tracker_->backend || tokens_.empty()) return nullptr;
    const uint64_t epoch = tracker_->deviceEpoch.load();
    if (compiledEpoch_ != epoch) {
        InvalidateCompiledLocked();
        compiledEpoch_ = epoch;
    }
    const uint64_t psSig = pixelShader ? pixelShader->InputSemanticsHash() : DefaultFfPixelSemanticsHash();
    const uint64_t sig = CombineVsSignature(layoutSig, psSig);
    if (hasLast_ && sig == lastSig_) {
        return lastRaw_;
    }

    auto& entry = compiledByLayout_[sig];
    if (!entry.attempted) {
        entry.attempted = true;
        DevicePoolTracker::CachedVsKey trackerKey{hash_, layoutSig, psSig, tokens_};
        {
            std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
            auto it = tracker_->vsCache.find(trackerKey);
            if (it != tracker_->vsCache.end()) {
                entry.shader = it->second;
            }
        }
        if (!entry.shader) {
            const std::vector<ShaderStageSemantic>& psInputs =
                pixelShader ? pixelShader->InputSemantics() : DefaultFfPixelInputSemantics();
            std::string hlsl;
            std::string err;
            uint32_t maxVsVecs = 256u;
            if (TranslateD3D9VertexShaderToHlsl(tokens_.data(), tokens_.size(), layout, psInputs, hlsl, &err, &maxVsVecs)) {
                entry.shader = tracker_->backend->CreateVertexShaderFromHlsl(hlsl.c_str(), hlsl.size(), layout, &err);
                if (entry.shader) {
                    entry.shader->SetMaxConstVecs(maxVsVecs);
                }
            }
            if (entry.shader) {
                std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
                if (tracker_->vsCache.size() >= 1024u) {
                    tracker_->vsCache.clear();
                }
                tracker_->vsCache.emplace(std::move(trackerKey), entry.shader);
            }
        }
    }
    if (!entry.shader && !entry.reportedFailure) {
        entry.reportedFailure = true;
        if (outNewlyFailed) *outNewlyFailed = true;
    }
    lastSig_ = sig;
    lastRaw_ = entry.shader.get();
    hasLast_ = true;
    return lastRaw_;
}

GpuVertexShader* FrontendVertexShader9::GetOrCompileInstancedRaw(const VertexLayoutDesc& layout,
                                                                 uint64_t layoutSig,
                                                                 FrontendPixelShader9* pixelShader,
                                                                 bool* outNewlyFailed,
                                                                 CrowdBaseLayout* outCrowdBaseLayout) {
    if (outNewlyFailed) *outNewlyFailed = false;
    if (!tracker_ || !tracker_->backend || tokens_.empty()) return nullptr;
    const uint64_t epoch = tracker_->deviceEpoch.load();
    if (compiledEpoch_ != epoch) {
        InvalidateCompiledLocked();
        compiledEpoch_ = epoch;
    }
    const uint64_t psSig = (pixelShader ? pixelShader->InputSemanticsHash() : DefaultFfPixelSemanticsHash()) ^ 0x494E535443524F58ull;
    const uint64_t sig = CombineVsSignature(layoutSig, psSig);
    if (hasLastInst_ && sig == lastInstSig_) {
        if (outCrowdBaseLayout) *outCrowdBaseLayout = lastInstBaseLayout_;
        return lastInstRaw_;
    }

    auto& entry = compiledInstByLayout_[sig];
    if (!entry.attempted) {
        entry.attempted = true;
        DevicePoolTracker::CachedVsKey trackerKey{hash_, layoutSig, psSig, tokens_};
        {
            std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
            auto it = tracker_->vsCache.find(trackerKey);
            if (it != tracker_->vsCache.end()) {
                entry.shader = it->second;
                auto blIt = tracker_->vsCrowdBaseLayoutCache.find(trackerKey);
                if (blIt != tracker_->vsCrowdBaseLayoutCache.end()) {
                    entry.crowdBaseLayout = blIt->second;
                }
            }
        }
        if (!entry.shader) {
            const std::vector<ShaderStageSemantic>& psInputs =
                pixelShader ? pixelShader->InputSemantics() : DefaultFfPixelInputSemantics();
            std::string hlsl;
            std::string err;
            uint32_t maxVsVecs = 0u;
            CrowdBaseLayout crowdBaseLayout{};
            if (TranslateD3D9VertexShaderToHlsl(tokens_.data(), tokens_.size(), layout, psInputs, hlsl, &err, &maxVsVecs, false, true, &crowdBaseLayout)) {
                entry.shader = tracker_->backend->CreateVertexShaderFromHlsl(hlsl.c_str(), hlsl.size(), layout, &err, true);
                if (entry.shader) {
                    entry.shader->SetMaxConstVecs(maxVsVecs);
                    entry.crowdBaseLayout = crowdBaseLayout;
                }
            }
            if (entry.shader) {
                std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
                if (tracker_->vsCache.size() >= 1024u) {
                    tracker_->vsCache.clear();
                    tracker_->vsCrowdBaseLayoutCache.clear();
                }
                tracker_->vsCrowdBaseLayoutCache[trackerKey] = entry.crowdBaseLayout;
                tracker_->vsCache.emplace(std::move(trackerKey), entry.shader);
            }
        }
    }
    if (!entry.shader && !entry.reportedFailure) {
        entry.reportedFailure = true;
        if (outNewlyFailed) *outNewlyFailed = true;
    }
    lastInstSig_ = sig;
    lastInstRaw_ = entry.shader.get();
    lastInstBaseLayout_ = entry.crowdBaseLayout;
    hasLastInst_ = true;
    if (outCrowdBaseLayout) *outCrowdBaseLayout = lastInstBaseLayout_;
    return lastInstRaw_;
}

std::shared_ptr<GpuVertexShader> FrontendVertexShader9::GetOrCompile(const VertexLayoutDesc& layout,
                                                                     const FrontendPixelShader9* pixelShader,
                                                                     bool* outNewlyFailed) {
    const uint64_t layoutSig = ComputeShaderLayoutSignature(layout);
    if (!GetOrCompileRaw(layout, layoutSig, const_cast<FrontendPixelShader9*>(pixelShader), outNewlyFailed)) {
        return nullptr;
    }
    return compiledByLayout_[lastSig_].shader;
}

HRESULT STDMETHODCALLTYPE FrontendVertexShader9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryUnknownOrTarget(this, riid, __uuidof(IDirect3DVertexShader9), ppvObj);
}
__declspec(noinline) void FrontendVertexShader9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendVertexShader9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendVertexShader9::Release() { return ReleaseFast(); }
HRESULT STDMETHODCALLTYPE FrontendVertexShader9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendVertexShader9::GetFunction(void* pData, UINT* pSizeOfData) {
    if (!pSizeOfData) return D3DERR_INVALIDCALL;
    const UINT bytes = static_cast<UINT>(tokens_.size() * sizeof(DWORD));
    if (pData && *pSizeOfData >= bytes) {
        std::memcpy(pData, tokens_.data(), bytes);
    }
    *pSizeOfData = bytes;
    return D3D_OK;
}

FrontendPixelShader9::FrontendPixelShader9(std::shared_ptr<DevicePoolTracker> tracker, std::vector<DWORD> tokens)
    : tracker_(std::move(tracker)), tokens_(std::move(tokens)) {
    hash_ = HashShaderTokens(tokens_);
    if (tracker_) {
        compiledEpoch_ = tracker_->deviceEpoch.load();
        RegisterLiveShader(tracker_, tracker_->livePs, this);
    }
}

FrontendPixelShader9::~FrontendPixelShader9() {
    if (tracker_) {
        UnregisterLiveShader(tracker_, tracker_->livePs, this);
    }
}

void FrontendPixelShader9::InvalidateCompiledLocked() {
    compiled_.reset();
    attempted_ = false;
    reportedFailure_ = false;
    compiledEpoch_ = 0;
}

const std::vector<ShaderStageSemantic>& FrontendPixelShader9::InputSemantics() {
    if (!semanticsParsed_) {
        semanticsParsed_ = true;
        std::string err;
        if (!ExtractD3D9PixelShaderInputs(tokens_.data(), tokens_.size(), inputSemantics_, &err)) {
            inputSemantics_.clear();
        }
        inputSemanticsHash_ = ComputeSemanticsHash(inputSemantics_);
    }
    return inputSemantics_;
}

uint64_t FrontendPixelShader9::InputSemanticsHash() {
    if (!semanticsParsed_) {
        (void)InputSemantics();
    }
    return inputSemanticsHash_;
}

GpuPixelShader* FrontendPixelShader9::GetOrCompileRaw(bool* outNewlyFailed) {
    if (outNewlyFailed) *outNewlyFailed = false;
    if (!tracker_ || !tracker_->backend || tokens_.empty()) return nullptr;
    const uint64_t epoch = tracker_->deviceEpoch.load();
    if (compiledEpoch_ != epoch) {
        InvalidateCompiledLocked();
        compiledEpoch_ = epoch;
    }
    if (!attempted_) {
        attempted_ = true;
        DevicePoolTracker::CachedPsKey trackerKey{hash_, tokens_};
        {
            std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
            auto it = tracker_->psCache.find(trackerKey);
            if (it != tracker_->psCache.end()) {
                compiled_ = it->second;
            }
        }
        if (!compiled_) {
            std::string hlsl;
            std::string err;
            uint32_t maxPsVecs = 224u;
            if (TranslateD3D9PixelShaderToHlsl(tokens_.data(), tokens_.size(), hlsl, &err, &maxPsVecs)) {
                compiled_ = tracker_->backend->CreatePixelShaderFromHlsl(hlsl.c_str(), hlsl.size(), &err);
                if (compiled_) {
                    compiled_->SetMaxConstVecs(maxPsVecs);
                }
            }
            if (compiled_) {
                std::lock_guard<std::mutex> lock(tracker_->shaderCacheMutex);
                if (tracker_->psCache.size() >= 1024u) {
                    tracker_->psCache.clear();
                }
                tracker_->psCache.emplace(std::move(trackerKey), compiled_);
            }
        }
    }
    if (!compiled_ && !reportedFailure_) {
        reportedFailure_ = true;
        if (outNewlyFailed) *outNewlyFailed = true;
    }
    return compiled_.get();
}

std::shared_ptr<GpuPixelShader> FrontendPixelShader9::GetOrCompile(bool* outNewlyFailed) {
    (void)GetOrCompileRaw(outNewlyFailed);
    return compiled_;
}

HRESULT STDMETHODCALLTYPE FrontendPixelShader9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryUnknownOrTarget(this, riid, __uuidof(IDirect3DPixelShader9), ppvObj);
}
__declspec(noinline) void FrontendPixelShader9::DestroySelf() noexcept { delete this; }
ULONG STDMETHODCALLTYPE FrontendPixelShader9::AddRef() { return AddRefFast(); }
ULONG STDMETHODCALLTYPE FrontendPixelShader9::Release() { return ReleaseFast(); }
HRESULT STDMETHODCALLTYPE FrontendPixelShader9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendPixelShader9::GetFunction(void* pData, UINT* pSizeOfData) {
    if (!pSizeOfData) return D3DERR_INVALIDCALL;
    const UINT bytes = static_cast<UINT>(tokens_.size() * sizeof(DWORD));
    if (pData && *pSizeOfData >= bytes) {
        std::memcpy(pData, tokens_.data(), bytes);
    }
    *pSizeOfData = bytes;
    return D3D_OK;
}

// ============================================================================
// FrontendStateBlock9
// ============================================================================

FrontendStateBlock9::FrontendStateBlock9(FrontendDevice9* owner,
                                         std::shared_ptr<DevicePoolTracker> tracker,
                                         const D3D9StateSnapshot& initial,
                                         const D3D9StateMask& mask)
    : owner_(owner), tracker_(std::move(tracker)), mask_(mask) {
    ApplyMaskedSnapshot(snapshot_, initial, mask_);
}

HRESULT STDMETHODCALLTYPE FrontendStateBlock9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryUnknownOrTarget(this, riid, __uuidof(IDirect3DStateBlock9), ppvObj);
}
ULONG STDMETHODCALLTYPE FrontendStateBlock9::AddRef() { return ++refCount_; }
ULONG STDMETHODCALLTYPE FrontendStateBlock9::Release() {
    const ULONG c = --refCount_;
    if (c == 0) delete this;
    return c;
}
HRESULT STDMETHODCALLTYPE FrontendStateBlock9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendStateBlock9::Capture() {
    if (!owner_ || !tracker_ || !tracker_->device) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesState);
    owner_->CaptureStateBlock(snapshot_, mask_);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendStateBlock9::Apply() {
    if (!owner_ || !tracker_ || !tracker_->device) return D3DERR_INVALIDCALL;
    ScopedResourceCycleTimer timer(tracker_, &D3D11Renderer::AddCpuCyclesState);
    owner_->ApplyStateBlock(snapshot_, mask_);
    return D3D_OK;
}

// ============================================================================
// FrontendQuery9
// ============================================================================

bool FrontendQuery9::IsSupportedQueryType(D3DQUERYTYPE type) {
    switch (type) {
    case D3DQUERYTYPE_EVENT:
    case D3DQUERYTYPE_OCCLUSION:
    case D3DQUERYTYPE_TIMESTAMP:
    case D3DQUERYTYPE_TIMESTAMPDISJOINT:
    case D3DQUERYTYPE_TIMESTAMPFREQ:
        return true;
    default:
        return false;
    }
}

FrontendQuery9::FrontendQuery9(std::shared_ptr<DevicePoolTracker> tracker,
                               std::shared_ptr<GpuQuery> gpuQuery,
                               D3DQUERYTYPE d3dType)
    : tracker_(std::move(tracker)),
      query_(std::move(gpuQuery)),
      d3dType_(d3dType) {}

HRESULT STDMETHODCALLTYPE FrontendQuery9::QueryInterface(REFIID riid, void** ppvObj) {
    return QueryUnknownOrTarget(this, riid, __uuidof(IDirect3DQuery9), ppvObj);
}

ULONG STDMETHODCALLTYPE FrontendQuery9::AddRef() { return ++refCount_; }

ULONG STDMETHODCALLTYPE FrontendQuery9::Release() {
    const ULONG c = --refCount_;
    if (c == 0) delete this;
    return c;
}

HRESULT STDMETHODCALLTYPE FrontendQuery9::GetDevice(IDirect3DDevice9** ppDevice) {
    if (!ppDevice) return D3DERR_INVALIDCALL;
    if (!tracker_ || !tracker_->device) { *ppDevice = nullptr; return D3DERR_INVALIDCALL; }
    tracker_->device->AddRef();
    *ppDevice = tracker_->device;
    return D3D_OK;
}

D3DQUERYTYPE STDMETHODCALLTYPE FrontendQuery9::GetType() {
    return d3dType_;
}

DWORD STDMETHODCALLTYPE FrontendQuery9::GetDataSize() {
    switch (d3dType_) {
    case D3DQUERYTYPE_EVENT: return sizeof(BOOL);
    case D3DQUERYTYPE_OCCLUSION: return sizeof(DWORD);
    case D3DQUERYTYPE_TIMESTAMP: return sizeof(UINT64);
    case D3DQUERYTYPE_TIMESTAMPDISJOINT: return sizeof(BOOL);
    case D3DQUERYTYPE_TIMESTAMPFREQ: return sizeof(UINT64);
    default: return 0;
    }
}

HRESULT STDMETHODCALLTYPE FrontendQuery9::Issue(DWORD dwIssueFlags) {
    if (!tracker_ || !tracker_->backend || !query_) return D3DERR_INVALIDCALL;
    if (tracker_->backend->IsDeviceLost()) return D3DERR_DEVICELOST;
    tracker_->backend->FlushPendingBatch();
    ID3D11DeviceContext* ctx = tracker_->backend->Context();
    if (!ctx) return D3DERR_INVALIDCALL;

    if (d3dType_ == D3DQUERYTYPE_TIMESTAMPFREQ) {
        if ((dwIssueFlags & D3DISSUE_END) != 0) {
            if (!query_->Begin(ctx) || !query_->End(ctx)) {
                return D3DERR_INVALIDCALL;
            }
        }
        return D3D_OK;
    }

    if ((dwIssueFlags & D3DISSUE_BEGIN) != 0) {
        if (!query_->Begin(ctx)) return D3DERR_INVALIDCALL;
    }
    if ((dwIssueFlags & D3DISSUE_END) != 0) {
        if (!query_->End(ctx)) return D3DERR_INVALIDCALL;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendQuery9::GetData(void* pData, DWORD dwSize, DWORD dwGetDataFlags) {
    if (!tracker_ || !tracker_->backend || !query_) return D3DERR_INVALIDCALL;
    if (tracker_->backend->IsDeviceLost()) return D3DERR_DEVICELOST;
    ID3D11DeviceContext* ctx = tracker_->backend->Context();
    if (!ctx) return D3DERR_INVALIDCALL;

    const bool flush = (dwGetDataFlags & D3DGETDATA_FLUSH) != 0;
    int status = -1;
    switch (d3dType_) {
    case D3DQUERYTYPE_EVENT: {
        uint32_t ev = 0;
        status = query_->GetData(ctx, &ev, sizeof(ev), flush);
        if (status == 1 && pData && dwSize > 0) {
            const BOOL outVal = ev ? TRUE : FALSE;
            std::memcpy(pData, &outVal, (std::min<DWORD>)(dwSize, sizeof(outVal)));
        }
        break;
    }
    case D3DQUERYTYPE_OCCLUSION: {
        uint64_t occ = 0;
        status = query_->GetData(ctx, &occ, sizeof(occ), flush);
        if (status == 1 && pData && dwSize > 0) {
            const DWORD outVal = (occ > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<DWORD>(occ);
            std::memcpy(pData, &outVal, (std::min<DWORD>)(dwSize, sizeof(outVal)));
        }
        break;
    }
    case D3DQUERYTYPE_TIMESTAMP: {
        uint64_t ts = 0;
        status = query_->GetData(ctx, &ts, sizeof(ts), flush);
        if (status == 1 && pData && dwSize > 0) {
            std::memcpy(pData, &ts, (std::min<DWORD>)(dwSize, sizeof(ts)));
        }
        break;
    }
    case D3DQUERYTYPE_TIMESTAMPDISJOINT: {
        TimestampDisjointData td{};
        status = query_->GetData(ctx, &td, sizeof(td), flush);
        if (status == 1 && pData && dwSize > 0) {
            const BOOL outVal = td.disjoint ? TRUE : FALSE;
            std::memcpy(pData, &outVal, (std::min<DWORD>)(dwSize, sizeof(outVal)));
        }
        break;
    }
    case D3DQUERYTYPE_TIMESTAMPFREQ: {
        TimestampDisjointData td{};
        status = query_->GetData(ctx, &td, sizeof(td), flush);
        if (status == 1 && pData && dwSize > 0) {
            const UINT64 outVal = td.frequency;
            std::memcpy(pData, &outVal, (std::min<DWORD>)(dwSize, sizeof(outVal)));
        }
        break;
    }
    default:
        return D3DERR_INVALIDCALL;
    }

    if (status == 1) return S_OK;
    if (status == 0) return S_FALSE;
    return tracker_->backend->IsDeviceLost() ? D3DERR_DEVICELOST : S_FALSE;
}

} // namespace Synaptix::Client::Renderer
