#include "renderer/D3D11Resources.h"

#include <algorithm>
#include <cstring>

namespace Synaptix::Renderer {

namespace {
std::atomic<uint64_t> g_nextSnapshotSurfaceId{1};

DXGI_FORMAT ResolveRenderTargetTextureFormat(DXGI_FORMAT baseFormat) {
    // Match swapchain B8G8R8A8_UNORM so same-size StretchRect captures hit CopySubresourceRegion instead of a full-screen shader blit.
    return (baseFormat == DXGI_FORMAT_B8G8R8X8_UNORM) ? DXGI_FORMAT_B8G8R8A8_UNORM : baseFormat;
}

uint32_t EstimateBitsPerPixelForDxgi(DXGI_FORMAT fmt) {
    switch (fmt) {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_UNORM:
    case DXGI_FORMAT_BC4_SNORM:
        return 4u;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_UNORM:
    case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
    case DXGI_FORMAT_R8_UNORM:
    case DXGI_FORMAT_A8_UNORM:
        return 8u;
    case DXGI_FORMAT_B5G6R5_UNORM:
    case DXGI_FORMAT_B5G5R5A1_UNORM:
    case DXGI_FORMAT_B4G4R4A4_UNORM:
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R16_UNORM:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
        return 16u;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R32G32_FLOAT:
        return 64u;
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
        return 128u;
    default:
        return 32u;
    }
}
} // namespace

uint64_t D3D11ScratchTexturePool::EstimateTextureBytes(uint32_t width, uint32_t height, uint32_t mipLevels, DXGI_FORMAT format) {
    const uint32_t bpp = EstimateBitsPerPixelForDxgi(format);
    const uint32_t levels = (std::max)(1u, mipLevels);
    uint64_t total = 0;
    for (uint32_t i = 0; i < levels; ++i) {
        const uint32_t mw = (std::max)(1u, width >> i);
        const uint32_t mh = (std::max)(1u, height >> i);
        total += (static_cast<uint64_t>(mw) * static_cast<uint64_t>(mh) * bpp + 7ull) / 8ull;
    }
    return (std::max<uint64_t>)(total, 64ull);
}

bool D3D11ScratchTexturePool::EvictOneLru(EvictSrvCallback onEvictSrv, void* userData) {
    size_t victim = entries_.size();
    uint64_t oldestFrame = UINT64_MAX;
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (!entries_[i].inUse && entries_[i].lastUsedFrame <= oldestFrame) {
            oldestFrame = entries_[i].lastUsedFrame;
            victim = i;
        }
    }
    if (victim >= entries_.size()) return false;
    if (entries_[victim].srv && onEvictSrv) {
        onEvictSrv(entries_[victim].srv.Get(), userData);
    }
    totalBytes_ -= (std::min)(totalBytes_, entries_[victim].byteSize);
    entries_.erase(entries_.begin() + static_cast<ptrdiff_t>(victim));
    return true;
}

ID3D11Texture2D* D3D11ScratchTexturePool::AcquireStaging(ID3D11Device* device,
                                                         uint32_t width,
                                                         uint32_t height,
                                                         DXGI_FORMAT format,
                                                         UINT cpuAccessFlags,
                                                         uint64_t currentFrame,
                                                         EvictSrvCallback onEvictSrv,
                                                         void* userData) {
    if (!device || width == 0 || height == 0 || format == DXGI_FORMAT_UNKNOWN) return nullptr;
    for (auto& e : entries_) {
        if (!e.inUse && e.kind == Kind::Staging &&
            e.width == width && e.height == height && e.format == format &&
            (e.cpuAccessFlags & cpuAccessFlags) == cpuAccessFlags && e.texture) {
            e.inUse = true;
            e.lastUsedFrame = currentFrame;
            return e.texture.Get();
        }
    }

    const uint64_t bytes = EstimateTextureBytes(width, height, 1u, format);
    while (totalBytes_ + bytes > maxPoolBytes_ && EvictOneLru(onEvictSrv, userData)) {}

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = cpuAccessFlags;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &tex)) || !tex) return nullptr;

    Entry entry{};
    entry.kind = Kind::Staging;
    entry.width = width;
    entry.height = height;
    entry.mipLevels = 1;
    entry.format = format;
    entry.cpuAccessFlags = cpuAccessFlags;
    entry.byteSize = bytes;
    entry.lastUsedFrame = currentFrame;
    entry.inUse = true;
    entry.texture = tex;
    entries_.push_back(std::move(entry));
    totalBytes_ += bytes;
    return entries_.back().texture.Get();
}

void D3D11ScratchTexturePool::ReleaseStaging(ID3D11Texture2D* tex, uint64_t currentFrame) {
    if (!tex) return;
    for (auto& e : entries_) {
        if (e.kind == Kind::Staging && e.texture.Get() == tex) {
            e.inUse = false;
            e.lastUsedFrame = currentFrame;
            return;
        }
    }
}

bool D3D11ScratchTexturePool::AcquireTempSrv(ID3D11Device* device,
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
                                             EvictSrvCallback onEvictSrv,
                                             void* userData) {
    outCoalesced = false;
    outTex = nullptr;
    outSrv = nullptr;
    if (!device || width == 0 || height == 0 || texFormat == DXGI_FORMAT_UNKNOWN) return false;
    const uint32_t mips = (std::max)(1u, mipLevels);

    // Prefer an entry already holding a valid snapshot of the requested (sourceId, sourceEpoch).
    if (sourceId != 0) {
        for (auto& e : entries_) {
            if (e.kind == Kind::TempSrv && e.width == width && e.height == height &&
                e.mipLevels == mips && e.format == texFormat && e.srvFormat == srvFormat &&
                e.sourceId == sourceId && e.sourceEpoch == sourceEpoch &&
                e.texture && e.srv) {
                e.lastUsedFrame = currentFrame;
                outCoalesced = true;
                outTex = e.texture.Get();
                outSrv = e.srv.Get();
                return true;
            }
        }
    }

    // Reuse an existing pooled TempSrv of identical geometry & format.
    for (auto& e : entries_) {
        if (e.kind == Kind::TempSrv && e.width == width && e.height == height &&
            e.mipLevels == mips && e.format == texFormat && e.srvFormat == srvFormat &&
            e.texture && e.srv) {
            e.lastUsedFrame = currentFrame;
            outTex = e.texture.Get();
            outSrv = e.srv.Get();
            return true;
        }
    }

    const uint64_t bytes = EstimateTextureBytes(width, height, mips, texFormat);
    while (totalBytes_ + bytes > maxPoolBytes_ && EvictOneLru(onEvictSrv, userData)) {}

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = mips;
    td.ArraySize = 1;
    td.Format = texFormat;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &tex)) || !tex) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = srvFormat;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MostDetailedMip = 0;
    srvd.Texture2D.MipLevels = mips;

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateShaderResourceView(tex.Get(), &srvd, &srv)) || !srv) return false;

    Entry entry{};
    entry.kind = Kind::TempSrv;
    entry.width = width;
    entry.height = height;
    entry.mipLevels = mips;
    entry.format = texFormat;
    entry.srvFormat = srvFormat;
    entry.byteSize = bytes;
    entry.lastUsedFrame = currentFrame;
    entry.texture = tex;
    entry.srv = srv;
    entries_.push_back(std::move(entry));
    totalBytes_ += bytes;
    outTex = entries_.back().texture.Get();
    outSrv = entries_.back().srv.Get();
    return true;
}

void D3D11ScratchTexturePool::UpdateTempSrvSource(ID3D11Texture2D* tex, uint64_t sourceId, uint64_t sourceEpoch) {
    if (!tex) return;
    for (auto& e : entries_) {
        if (e.kind == Kind::TempSrv && e.texture.Get() == tex) {
            e.sourceId = sourceId;
            e.sourceEpoch = sourceEpoch;
            return;
        }
    }
}

void D3D11ScratchTexturePool::InvalidateTempSrvSource(uint64_t sourceId) {
    if (sourceId == 0) return;
    for (auto& e : entries_) {
        if (e.kind == Kind::TempSrv && e.sourceId == sourceId) {
            e.sourceId = 0;
            e.sourceEpoch = 0;
        }
    }
}

void D3D11ScratchTexturePool::EvictExpired(uint64_t currentFrame, EvictSrvCallback onEvictSrv, void* userData) {
    for (size_t i = entries_.size(); i > 0; --i) {
        const size_t idx = i - 1;
        if (!entries_[idx].inUse && currentFrame >= entries_[idx].lastUsedFrame &&
            (currentFrame - entries_[idx].lastUsedFrame) > maxIdleFrames_) {
            if (entries_[idx].srv && onEvictSrv) {
                onEvictSrv(entries_[idx].srv.Get(), userData);
            }
            totalBytes_ -= (std::min)(totalBytes_, entries_[idx].byteSize);
            entries_.erase(entries_.begin() + static_cast<ptrdiff_t>(idx));
        }
    }
}

void D3D11ScratchTexturePool::Clear(EvictSrvCallback onEvictSrv, void* userData) {
    if (onEvictSrv) {
        for (const auto& e : entries_) {
            if (e.srv) onEvictSrv(e.srv.Get(), userData);
        }
    }
    entries_.clear();
    totalBytes_ = 0;
}

void SurfaceSnapshotState::InitNewId() {
    surfaceId = g_nextSnapshotSurfaceId.fetch_add(1, std::memory_order_relaxed);
    sceneWriteEpoch = 1;
    snapshotSourceId = 0;
    snapshotSourceEpoch = 0;
    snapshotFilterLinear = false;
}

void SurfaceSnapshotState::NotifyModified() {
    ++sceneWriteEpoch;
    if (sceneWriteEpoch == 0) sceneWriteEpoch = 1;
    snapshotSourceId = 0;
    snapshotSourceEpoch = 0;
}

void SurfaceSnapshotState::ClearSnapshotSourceOnly() {
    snapshotSourceId = 0;
    snapshotSourceEpoch = 0;
}

void SurfaceSnapshotState::RecordSnapshotFrom(const SurfaceSnapshotState& src, bool linearFilter) {
    ++sceneWriteEpoch;
    if (sceneWriteEpoch == 0) sceneWriteEpoch = 1;
    snapshotSourceId = src.surfaceId;
    snapshotSourceEpoch = src.sceneWriteEpoch;
    snapshotFilterLinear = linearFilter;
}

bool SurfaceSnapshotState::HasValidSnapshotOf(const SurfaceSnapshotState& src, bool linearFilter) const {
    return surfaceId != 0 &&
           src.surfaceId != 0 &&
           snapshotSourceId != 0 &&
           snapshotSourceId == src.surfaceId &&
           snapshotSourceEpoch == src.sceneWriteEpoch &&
           snapshotFilterLinear == linearFilter;
}

bool GpuBuffer::CreateNativeBuffer(ID3D11Device* device) {
    if (!device || byteSize_ == 0) return false;

    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = (byteSize_ + 15u) & ~15u;
    desc.BindFlags = (bind_ == BufferBind::Vertex) ? D3D11_BIND_VERTEX_BUFFER : D3D11_BIND_INDEX_BUFFER;
    if (usage_ == BufferUsage::Dynamic) {
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    } else {
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags = 0;
    }

    Microsoft::WRL::ComPtr<ID3D11Buffer> native;
    if (FAILED(device->CreateBuffer(&desc, nullptr, &native))) return false;
    device_ = device;
    buffer_ = native;
    return true;
}

std::shared_ptr<GpuBuffer> GpuBuffer::Create(ID3D11Device* device,
                                             BufferBind bind,
                                             BufferUsage usage,
                                             uint32_t byteSize,
                                             RendererPerfCounters* perfCounters,
                                             bool keepCpuShadow) {
    if (!device || byteSize == 0) return nullptr;

    auto out = std::make_shared<GpuBuffer>();
    out->bind_ = bind;
    out->usage_ = usage;
    out->byteSize_ = byteSize;
    out->perfCounters_ = perfCounters;
    out->keepCpuShadow_ = keepCpuShadow;
    if (!out->CreateNativeBuffer(device)) return nullptr;
    return out;
}

void GpuBuffer::ReleaseDeviceResources() {
    buffer_.Reset();
    device_.Reset();
    mappedDynamic_ = false;
    shadowLocked_ = false;
    shadowReadOnly_ = false;
}

bool GpuBuffer::SnapshotFromGpu(ID3D11Device* device, ID3D11DeviceContext* ctx) {
    if (!device || !ctx || !buffer_ || byteSize_ == 0 || usage_ == BufferUsage::Dynamic) return false;
    if (!cpuShadow_.empty() && shadowValid_) return true;

    D3D11_BUFFER_DESC sd{};
    sd.ByteWidth = (byteSize_ + 15u) & ~15u;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
    if (FAILED(device->CreateBuffer(&sd, nullptr, &staging)) || !staging) return false;
    ctx->CopyResource(staging.Get(), buffer_.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    cpuShadow_.resize(byteSize_);
    std::memcpy(cpuShadow_.data(), mapped.pData, byteSize_);
    ctx->Unmap(staging.Get(), 0);
    shadowValid_ = true;
    return true;
}

bool GpuBuffer::Recreate(ID3D11Device* newDevice, ID3D11DeviceContext* newCtx) {
    if (!newDevice || byteSize_ == 0) return false;
    ReleaseDeviceResources();
    if (!CreateNativeBuffer(newDevice)) return false;

    if (shadowValid_ && !cpuShadow_.empty() && newCtx) {
        const uint32_t copyBytes = (std::min)(byteSize_, static_cast<uint32_t>(cpuShadow_.size()));
        if (copyBytes > 0) {
            if (usage_ == BufferUsage::Dynamic) {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(newCtx->Map(buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    return false;
                }
                std::memcpy(mapped.pData, cpuShadow_.data(), copyBytes);
                newCtx->Unmap(buffer_.Get(), 0);
            } else {
                D3D11_BOX box{};
                box.left = 0;
                box.right = copyBytes;
                box.top = 0;
                box.bottom = 1;
                box.front = 0;
                box.back = 1;
                newCtx->UpdateSubresource(buffer_.Get(), 0, &box, cpuShadow_.data(), copyBytes, 0);
            }
        }
    }
    return true;
}

bool GpuBuffer::Lock(ID3D11DeviceContext* ctx,
                     uint32_t offset,
                     uint32_t size,
                     BufferLockMode mode,
                     void** outPtr) {
    if (!outPtr || !buffer_ || offset > byteSize_) return false;
    const uint32_t effectiveSize = (size == 0) ? (byteSize_ - offset) : (std::min)(size, byteSize_ - offset);

    // Direct dynamic map avoids CPU shadow copies on DISCARD and NOOVERWRITE/partial ReadWrite.
    // Partial DISCARD (offset > 0) when !shadowValid_ maps NO_OVERWRITE so [0..offset) is preserved
    // and shadowValid_ does not become permanently sticky.
    if (usage_ == BufferUsage::Dynamic && ctx) {
        if (mode == BufferLockMode::WriteDiscard && offset == 0) {
            shadowValid_ = false;
        }
        const bool canDirectMap =
            (mode == BufferLockMode::WriteDiscard && offset == 0) ||
            (!shadowValid_ && (mode == BufferLockMode::WriteNoOverwrite ||
                               mode == BufferLockMode::ReadWrite ||
                               mode == BufferLockMode::WriteDiscard));
        if (canDirectMap) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const D3D11_MAP mapType =
                (mode == BufferLockMode::WriteDiscard && offset == 0)
                    ? D3D11_MAP_WRITE_DISCARD
                    : D3D11_MAP_WRITE_NO_OVERWRITE;
            if (SUCCEEDED(ctx->Map(buffer_.Get(), 0, mapType, 0, &mapped))) {
                *outPtr = static_cast<uint8_t*>(mapped.pData) + offset;
                mappedDynamic_ = true;
                lockOffset_ = offset;
                lockSize_ = effectiveSize;
                if (perfCounters_) ++perfCounters_->dynamicVbDirectMaps;
                return true;
            }
        }
    }

    if (cpuShadow_.size() < byteSize_) {
        cpuShadow_.resize(byteSize_, 0);
    }
    *outPtr = cpuShadow_.data() + offset;
    shadowLocked_ = true;
    shadowReadOnly_ = (mode == BufferLockMode::ReadOnly);
    if (!shadowReadOnly_) {
        shadowValid_ = true;
        if (usage_ != BufferUsage::Dynamic) {
            ++defaultLockCount_;
        }
    }
    lockOffset_ = offset;
    lockSize_ = effectiveSize;
    if (perfCounters_) ++perfCounters_->shadowBufferLocks;
    return true;
}

void GpuBuffer::Unlock(ID3D11DeviceContext* ctx) {
    if (mappedDynamic_) {
        if (ctx && buffer_) ctx->Unmap(buffer_.Get(), 0);
        mappedDynamic_ = false;
        return;
    }
    if (!shadowLocked_) return;
    shadowLocked_ = false;

    if (!shadowReadOnly_ && ctx && buffer_ && !cpuShadow_.empty()) {
        if (usage_ == BufferUsage::Dynamic) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(ctx->Map(buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                std::memcpy(mapped.pData, cpuShadow_.data(), byteSize_);
                ctx->Unmap(buffer_.Get(), 0);
                if (perfCounters_) perfCounters_->shadowBufferUnlockBytes += byteSize_;
            }
        } else {
            D3D11_BOX box{};
            box.left = lockOffset_;
            box.right = lockOffset_ + lockSize_;
            box.top = 0;
            box.bottom = 1;
            box.front = 0;
            box.back = 1;
            if (lockSize_ > 0) {
                ctx->UpdateSubresource(buffer_.Get(), 0, &box, cpuShadow_.data() + lockOffset_, lockSize_, 0);
                if (perfCounters_) perfCounters_->shadowBufferUnlockBytes += lockSize_;
            }
            const bool isPartialLock = (lockOffset_ > 0u || lockSize_ < byteSize_);
            if (!keepCpuShadow_ && !isPartialLock && defaultLockCount_ <= 1u) {
                std::vector<uint8_t>().swap(cpuShadow_);
                shadowValid_ = false;
            }
        }
    }
    shadowReadOnly_ = false;
}

std::shared_ptr<GpuSurface> GpuSurface::CreateRenderTarget(ID3D11Device* device,
                                                             uint32_t width,
                                                             uint32_t height,
                                                             PixelFormat format) {
    if (!device || width == 0 || height == 0) return nullptr;
    const FormatLayoutInfo info = QueryFormatLayout(format);
    if (info.gpuTextureFormat == DXGI_FORMAT_UNKNOWN || info.depthStencil || info.blockCompressed) return nullptr;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = ResolveRenderTargetTextureFormat(info.gpuTextureFormat);
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &tex)) ||
        FAILED(device->CreateRenderTargetView(tex.Get(), nullptr, &rtv))) {
        return nullptr;
    }

    auto out = std::make_shared<GpuSurface>();
    out->device_ = device;
    out->texture_ = tex;
    out->rtv_ = rtv;
    out->width_ = width;
    out->height_ = height;
    out->format_ = format;
    out->usage_ = TextureUsage::RenderTarget;
    out->standaloneSnapshotState_.InitNewId();
    return out;
}

std::shared_ptr<GpuSurface> GpuSurface::CreateDepthStencil(ID3D11Device* device,
                                                             uint32_t width,
                                                             uint32_t height,
                                                             PixelFormat format) {
    if (!device || width == 0 || height == 0) return nullptr;
    const FormatLayoutInfo info = QueryFormatLayout(format);
    if (!info.depthStencil || info.gpuDepthViewFormat == DXGI_FORMAT_UNKNOWN) return nullptr;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = info.gpuTextureFormat;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &tex))) return nullptr;

    D3D11_DEPTH_STENCIL_VIEW_DESC dsvd{};
    dsvd.Format = info.gpuDepthViewFormat;
    dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv;
    if (FAILED(device->CreateDepthStencilView(tex.Get(), &dsvd, &dsv))) return nullptr;

    auto out = std::make_shared<GpuSurface>();
    out->device_ = device;
    out->texture_ = tex;
    out->dsv_ = dsv;
    out->width_ = width;
    out->height_ = height;
    out->format_ = format;
    out->usage_ = TextureUsage::DepthStencil;
    out->standaloneSnapshotState_.InitNewId();
    return out;
}

std::shared_ptr<GpuSurface> GpuSurface::CreateOffscreenPlain(ID3D11Device* device,
                                                               uint32_t width,
                                                               uint32_t height,
                                                               PixelFormat format) {
    if (!device || width == 0 || height == 0) return nullptr;
    const FormatLayoutInfo info = QueryFormatLayout(format);
    if (info.gpuTextureFormat == DXGI_FORMAT_UNKNOWN) return nullptr;

    auto out = std::make_shared<GpuSurface>();
    out->device_ = device;
    out->width_ = width;
    out->height_ = height;
    out->format_ = format;
    out->usage_ = TextureUsage::Staging;
    out->offscreenShadow_.resize(ComputeSourceSliceSize(format, width, height), 0);
    out->standaloneSnapshotState_.InitNewId();
    return out;
}

std::shared_ptr<GpuSurface> GpuSurface::WrapTextureLevel(std::shared_ptr<GpuTexture> parent, uint32_t mipLevel) {
    if (!parent || mipLevel >= parent->mips_.size()) return nullptr;
    auto out = std::make_shared<GpuSurface>();
    out->device_ = parent->device_;
    out->texture_ = parent->texture_;
    out->parentTexture_ = parent;
    out->mipLevel_ = mipLevel;
    out->width_ = parent->mips_[mipLevel].width;
    out->height_ = parent->mips_[mipLevel].height;
    out->format_ = parent->desc_.format;
    out->usage_ = parent->desc_.usage;
    if (HasUsage(parent->desc_.usage, TextureUsage::RenderTarget)) {
        out->rtv_ = parent->mips_[mipLevel].rtv;
    }
    return out;
}

std::shared_ptr<GpuSurface> GpuSurface::WrapSwapChainView(ID3D11RenderTargetView* rtv,
                                                            ID3D11DepthStencilView* dsv,
                                                            uint32_t width,
                                                            uint32_t height,
                                                            PixelFormat format,
                                                            bool isDepth) {
    auto out = std::make_shared<GpuSurface>();
    out->standaloneSnapshotState_.InitNewId();
    out->UpdateWrappedViews(rtv, dsv, width, height, format);
    out->usage_ = isDepth ? TextureUsage::DepthStencil : TextureUsage::RenderTarget;
    return out;
}

void GpuSurface::UpdateWrappedViews(ID3D11RenderTargetView* rtv,
                                      ID3D11DepthStencilView* dsv,
                                      uint32_t width,
                                      uint32_t height,
                                      PixelFormat format) {
    rtv_ = rtv;
    dsv_ = dsv;
    srv_.Reset();
    width_ = width;
    height_ = height;
    format_ = format;
    texture_.Reset();
    if (rtv_) {
        Microsoft::WRL::ComPtr<ID3D11Resource> res;
        rtv_->GetResource(&res);
        res.As(&texture_);
        if (res && !device_) res->GetDevice(&device_);
    } else if (dsv_) {
        Microsoft::WRL::ComPtr<ID3D11Resource> res;
        dsv_->GetResource(&res);
        res.As(&texture_);
        if (res && !device_) res->GetDevice(&device_);
    }
    SnapshotState().NotifyModified();
}

ID3D11ShaderResourceView* GpuSurface::GetOrCreateSRV(ID3D11Device* device) {
    if (srv_) return srv_.Get();
    if (parentTexture_ && mipLevel_ == 0 && parentTexture_->Desc().mipLevels == 1 && parentTexture_->SRV()) {
        return parentTexture_->SRV();
    }
    ID3D11Device* dev = device ? device : device_.Get();
    if (!dev || !texture_) return nullptr;

    D3D11_TEXTURE2D_DESC td{};
    texture_->GetDesc(&td);
    if ((td.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) return nullptr;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = ResolveSrvFormatForTexture(td.Format, format_);
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MostDetailedMip = mipLevel_;
    srvd.Texture2D.MipLevels = 1;
    if (FAILED(dev->CreateShaderResourceView(texture_.Get(), &srvd, &srv_))) {
        return nullptr;
    }
    return srv_.Get();
}

bool GpuSurface::Lock(ID3D11DeviceContext* ctx, const Rect* rect, bool readOnly, void*& outBits, uint32_t& outPitch) {
    if (parentTexture_) {
        return parentTexture_->LockLevel(mipLevel_, rect, false, readOnly, outBits, outPitch);
    }
    if (usage_ == TextureUsage::Staging) {
        if (offscreenShadow_.empty()) {
            offscreenShadow_.resize(ComputeSourceSliceSize(format_, width_, height_), 0);
        }
        const uint32_t pitch = ComputeSourceRowPitch(format_, width_);
        const FormatLayoutInfo info = QueryFormatLayout(format_);
        uint32_t offset = 0;
        if (rect) {
            const uint32_t left = static_cast<uint32_t>((std::max)(0, rect->left));
            const uint32_t top = static_cast<uint32_t>((std::max)(0, rect->top));
            if (info.blockCompressed) {
                offset = (top / 4u) * pitch + (left / 4u) * info.sourceBlockBytes;
            } else {
                offset = top * pitch + left * info.sourceBytesPerPixel;
            }
        }
        outPitch = pitch;
        outBits = offscreenShadow_.data() + offset;
        offscreenLocked_ = true;
        lockedReadOnly_ = readOnly;
        return true;
    }

    if (!device_ || !ctx || !texture_ || HasUsage(usage_, TextureUsage::DepthStencil)) return false;
    const FormatLayoutInfo info = QueryFormatLayout(format_);
    if (info.unpackToBgra8) return false;

    D3D11_TEXTURE2D_DESC td{};
    texture_->GetDesc(&td);
    const UINT accessFlags = readOnly ? D3D11_CPU_ACCESS_READ : (D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE);
    ID3D11Texture2D* activeStaging = nullptr;
    if (auto pool = scratchPool_.lock()) {
        const uint64_t frame = frameCounter_ ? *frameCounter_ : 0ull;
        activeStaging = pool->AcquireStaging(device_.Get(), width_, height_, td.Format, accessFlags, frame);
        pooledStagingTex_ = activeStaging;
    } else {
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = accessFlags;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Width = width_;
        td.Height = height_;

        if (!stagingTex_) {
            if (FAILED(device_->CreateTexture2D(&td, nullptr, &stagingTex_))) return false;
        }
        activeStaging = stagingTex_.Get();
    }
    if (!activeStaging) return false;
    ctx->CopySubresourceRegion(activeStaging, 0, 0, 0, 0, texture_.Get(), mipLevel_, nullptr);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    const D3D11_MAP mapMode = readOnly ? D3D11_MAP_READ : D3D11_MAP_READ_WRITE;
    if (FAILED(ctx->Map(activeStaging, 0, mapMode, 0, &mapped))) {
        if (pooledStagingTex_) {
            if (auto pool = scratchPool_.lock()) {
                pool->ReleaseStaging(pooledStagingTex_, frameCounter_ ? *frameCounter_ : 0ull);
            }
            pooledStagingTex_ = nullptr;
        }
        return false;
    }

    uint32_t offset = 0;
    if (rect) {
        const uint32_t left = static_cast<uint32_t>((std::max)(0, rect->left));
        const uint32_t top = static_cast<uint32_t>((std::max)(0, rect->top));
        offset = top * mapped.RowPitch + left * info.sourceBytesPerPixel;
    }
    outPitch = mapped.RowPitch;
    outBits = static_cast<uint8_t*>(mapped.pData) + offset;
    mappedStaging_ = true;
    lockedReadOnly_ = readOnly;
    return true;
}

void GpuSurface::Unlock(ID3D11DeviceContext* ctx) {
    if (parentTexture_) {
        parentTexture_->UnlockLevel(ctx, mipLevel_);
        return;
    }
    if (offscreenLocked_) {
        const bool modified = !lockedReadOnly_;
        offscreenLocked_ = false;
        lockedReadOnly_ = false;
        if (modified) SnapshotState().NotifyModified();
        return;
    }
    if (mappedStaging_) {
        mappedStaging_ = false;
        const bool modified = !lockedReadOnly_;
        ID3D11Texture2D* activeStaging = pooledStagingTex_ ? pooledStagingTex_ : stagingTex_.Get();
        if (ctx && activeStaging) {
            ctx->Unmap(activeStaging, 0);
            if (!lockedReadOnly_ && texture_) {
                ctx->CopySubresourceRegion(texture_.Get(), mipLevel_, 0, 0, 0, activeStaging, 0, nullptr);
            }
        }
        if (pooledStagingTex_) {
            if (auto pool = scratchPool_.lock()) {
                pool->ReleaseStaging(pooledStagingTex_, frameCounter_ ? *frameCounter_ : 0ull);
            }
            pooledStagingTex_ = nullptr;
        }
        lockedReadOnly_ = false;
        if (modified) SnapshotState().NotifyModified();
    }
}

void GpuSurface::ReleaseDeviceResources() {
    if (pooledStagingTex_) {
        if (auto pool = scratchPool_.lock()) {
            pool->ReleaseStaging(pooledStagingTex_, frameCounter_ ? *frameCounter_ : 0ull);
        }
        pooledStagingTex_ = nullptr;
    }
    stagingTex_.Reset();
    srv_.Reset();
    rtv_.Reset();
    dsv_.Reset();
    texture_.Reset();
    device_.Reset();
    mappedStaging_ = false;
    offscreenLocked_ = false;
    lockedReadOnly_ = false;
    SnapshotState().NotifyModified();
}

bool GpuSurface::RecreateOffscreenPlain(ID3D11Device* newDevice) {
    if (!newDevice || usage_ != TextureUsage::Staging) return false;
    ReleaseDeviceResources();
    device_ = newDevice;
    return true;
}

void GpuSurface::AttachParentLevelResources(ID3D11Device* dev, ID3D11Texture2D* tex, ID3D11RenderTargetView* rtv) {
    device_ = dev;
    texture_ = tex;
    rtv_ = rtv;
    SnapshotState().NotifyModified();
}

SurfaceSnapshotState& GpuSurface::SnapshotState() {
    if (parentTexture_ && mipLevel_ < parentTexture_->mips_.size()) {
        return parentTexture_->mips_[mipLevel_].snapshotState;
    }
    return standaloneSnapshotState_;
}

const SurfaceSnapshotState& GpuSurface::SnapshotState() const {
    if (parentTexture_ && mipLevel_ < parentTexture_->mips_.size()) {
        return parentTexture_->mips_[mipLevel_].snapshotState;
    }
    return standaloneSnapshotState_;
}

bool GpuTexture::InitializeDeviceTextureAndViews(ID3D11Device* device) {
    if (!device || desc_.width == 0 || desc_.height == 0 || mips_.empty()) return false;
    const uint32_t levels = static_cast<uint32_t>(mips_.size());
    const bool isRT = HasUsage(desc_.usage, TextureUsage::RenderTarget);
    DXGI_FORMAT actualGpuFormat = isRT ? ResolveRenderTargetTextureFormat(layout_.gpuTextureFormat)
                                       : layout_.gpuTextureFormat;
    DXGI_FORMAT actualSrvFormat = ResolveSrvFormatForTexture(actualGpuFormat, desc_.format);

    UINT fmtSupport = 0;
    const bool canAutoGenMips =
        (levels > 1) && !layout_.blockCompressed && !layout_.depthStencil &&
        SUCCEEDED(device->CheckFormatSupport(actualGpuFormat, &fmtSupport)) &&
        ((fmtSupport & (D3D11_FORMAT_SUPPORT_MIP_AUTOGEN | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)) ==
         (D3D11_FORMAT_SUPPORT_MIP_AUTOGEN | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE));

    D3D11_TEXTURE2D_DESC td{};
    td.Width = desc_.width;
    td.Height = desc_.height;
    td.MipLevels = levels;
    td.ArraySize = 1;
    td.Format = actualGpuFormat;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (isRT || canAutoGenMips) td.BindFlags |= D3D11_BIND_RENDER_TARGET;
    if (canAutoGenMips) td.MiscFlags |= D3D11_RESOURCE_MISC_GENERATE_MIPS;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &tex))) {
        return false;
    }

    // For multi-mip textures that cannot auto-generate mips (e.g. BC1/BC2/BC3 DXT
    // armor/wing textures created with Levels=0 where the engine may only upload
    // Mip 0), start the SRV at MipLevels=1 and expand it as higher mips are
    // actually unlocked. This prevents zooming out from sampling uninitialized
    // zeroed Mip 1+ subresources.
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = actualSrvFormat;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MostDetailedMip = 0;
    srvDesc.Texture2D.MipLevels = (!isRT && !canAutoGenMips && levels > 1) ? 1u : levels;

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateShaderResourceView(tex.Get(), &srvDesc, &srv))) return false;

    device_ = device;
    texture_ = tex;
    srv_ = srv;

    for (uint32_t i = 0; i < levels; ++i) {
        mips_[i].rtv.Reset();
        if (isRT) {
            D3D11_RENDER_TARGET_VIEW_DESC rtvd{};
            rtvd.Format = actualGpuFormat;
            rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            rtvd.Texture2D.MipSlice = i;
            if (FAILED(device->CreateRenderTargetView(tex.Get(), &rtvd, &mips_[i].rtv))) {
                return false;
            }
        }
    }
    return true;
}

std::shared_ptr<GpuTexture> GpuTexture::Create(ID3D11Device* device, const TextureDesc& desc) {
    if (!device || desc.width == 0 || desc.height == 0) return nullptr;
    const FormatLayoutInfo info = QueryFormatLayout(desc.format);
    if (info.gpuTextureFormat == DXGI_FORMAT_UNKNOWN) return nullptr;

    uint32_t levels = desc.mipLevels;
    if (levels == 0) {
        levels = ComputeFullMipCount(desc.width, desc.height);
    }

    auto out = std::make_shared<GpuTexture>();
    out->desc_ = desc;
    out->desc_.mipLevels = levels;
    out->layout_ = info;
    out->mips_.resize(levels);
    out->cachedSurfaces_.resize(levels);

    for (uint32_t i = 0; i < levels; ++i) {
        MipLevelData& m = out->mips_[i];
        m.width = (std::max)(1u, desc.width >> i);
        m.height = (std::max)(1u, desc.height >> i);
        m.rowPitch = ComputeSourceRowPitch(desc.format, m.width);
        m.snapshotState.InitNewId();
    }

    if (!out->InitializeDeviceTextureAndViews(device)) return nullptr;
    return out;
}

void GpuTexture::ReleaseDeviceResources() {
    for (auto& ws : cachedSurfaces_) {
        if (auto s = ws.lock()) {
            s->ReleaseDeviceResources();
        }
    }
    for (auto& m : mips_) {
        m.rtv.Reset();
        m.locked = false;
        m.readOnly = false;
        m.snapshotState.NotifyModified();
    }
    srv_.Reset();
    texture_.Reset();
    device_.Reset();
}

size_t GpuTexture::CpuShadowBytes() const {
    size_t total = unpackScratch_.capacity();
    for (const auto& m : mips_) {
        total += m.cpuShadow.capacity();
    }
    return total;
}

bool GpuTexture::SnapshotFromGpu(ID3D11Device* device, ID3D11DeviceContext* ctx) {
    if (!device || !ctx || !texture_ || HasUsage(desc_.usage, TextureUsage::RenderTarget) || layout_.unpackToBgra8) {
        return false;
    }
    bool allAlreadyHaveShadow = true;
    for (const auto& m : mips_) {
        if (m.cpuShadow.empty()) {
            allAlreadyHaveShadow = false;
            break;
        }
    }
    if (allAlreadyHaveShadow) return true;

    D3D11_TEXTURE2D_DESC td{};
    texture_->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &staging)) || !staging) return false;
    ctx->CopyResource(staging.Get(), texture_.Get());

    const uint32_t levels = static_cast<uint32_t>(mips_.size());
    for (uint32_t i = 0; i < levels; ++i) {
        MipLevelData& m = mips_[i];
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(ctx->Map(staging.Get(), i, D3D11_MAP_READ, 0, &mapped))) return false;
        const uint32_t sliceBytes = ComputeSourceSliceSize(desc_.format, m.width, m.height);
        const uint32_t rowCount = layout_.blockCompressed ? (std::max)(1u, (m.height + 3u) / 4u) : m.height;
        m.cpuShadow.resize(sliceBytes);
        for (uint32_t r = 0; r < rowCount; ++r) {
            const uint8_t* srcRow = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(r) * mapped.RowPitch;
            uint8_t* dstRow = m.cpuShadow.data() + static_cast<size_t>(r) * m.rowPitch;
            std::memcpy(dstRow, srcRow, (std::min<uint32_t>)(m.rowPitch, mapped.RowPitch));
        }
        ctx->Unmap(staging.Get(), i);
    }
    return true;
}

bool GpuTexture::Recreate(ID3D11Device* newDevice, ID3D11DeviceContext* newCtx) {
    if (!newDevice || desc_.width == 0 || desc_.height == 0) return false;
    ReleaseDeviceResources();
    if (!InitializeDeviceTextureAndViews(newDevice)) return false;

    const bool isRT = HasUsage(desc_.usage, TextureUsage::RenderTarget);
    const uint32_t levels = static_cast<uint32_t>(mips_.size());
    for (uint32_t i = 0; i < levels; ++i) {
        MipLevelData& m = mips_[i];
        m.snapshotState.NotifyModified();
        if (!isRT && !m.cpuShadow.empty() && newCtx && texture_) {
            if (layout_.unpackToBgra8) {
                uint32_t unpackedPitch = 0;
                if (UnpackSourceRowsToBgra8(desc_.format, m.cpuShadow.data(), m.rowPitch, m.width, m.height, unpackScratch_, unpackedPitch)) {
                    newCtx->UpdateSubresource(texture_.Get(), i, nullptr, unpackScratch_.data(), unpackedPitch, 0);
                }
            } else {
                newCtx->UpdateSubresource(texture_.Get(), i, nullptr, m.cpuShadow.data(), m.rowPitch, 0);
            }
        }
        if (i < cachedSurfaces_.size()) {
            if (auto s = cachedSurfaces_[i].lock()) {
                s->AttachParentLevelResources(device_.Get(), texture_.Get(), isRT ? m.rtv.Get() : nullptr);
            }
        }
    }
    return true;
}

bool GpuTexture::LockLevel(uint32_t level, const Rect* rect, bool discard, bool readOnly, void*& outBits, uint32_t& outPitch) {
    if (level >= mips_.size() || HasUsage(desc_.usage, TextureUsage::RenderTarget)) return false;
    MipLevelData& m = mips_[level];

    const uint32_t sliceBytes = ComputeSourceSliceSize(desc_.format, m.width, m.height);
    if (m.cpuShadow.size() != sliceBytes) {
        bool restoredFromGpu = false;
        // CRITICAL: If this mip was already uploaded to the GPU and its cpuShadow was released
        // (e.g. D3DXFilterTexture calling LockRect(0, D3DLOCK_READONLY) to build DXT5 mipchains),
        // read back the real GPU subresource instead of handing back an all-zero buffer.
        if (m.snapshotState.sceneWriteEpoch > 1 && !(discard && !rect) &&
            !layout_.unpackToBgra8 && device_ && texture_) {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> immCtx;
            device_->GetImmediateContext(&immCtx);
            if (immCtx) {
                D3D11_TEXTURE2D_DESC td{};
                texture_->GetDesc(&td);
                td.Usage = D3D11_USAGE_STAGING;
                td.BindFlags = 0;
                td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                td.MiscFlags = 0;
                Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
                if (SUCCEEDED(device_->CreateTexture2D(&td, nullptr, &staging)) && staging) {
                    immCtx->CopySubresourceRegion(staging.Get(), level, 0, 0, 0, texture_.Get(), level, nullptr);
                    D3D11_MAPPED_SUBRESOURCE mapped{};
                    if (SUCCEEDED(immCtx->Map(staging.Get(), level, D3D11_MAP_READ, 0, &mapped)) && mapped.pData) {
                        const uint32_t rowCount = layout_.blockCompressed ? (std::max)(1u, (m.height + 3u) / 4u) : m.height;
                        m.cpuShadow.resize(sliceBytes);
                        for (uint32_t r = 0; r < rowCount; ++r) {
                            const uint8_t* srcRow = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(r) * mapped.RowPitch;
                            uint8_t* dstRow = m.cpuShadow.data() + static_cast<size_t>(r) * m.rowPitch;
                            std::memcpy(dstRow, srcRow, (std::min<uint32_t>)(m.rowPitch, mapped.RowPitch));
                        }
                        immCtx->Unmap(staging.Get(), level);
                        restoredFromGpu = true;
                    }
                }
            }
        }
        if (!restoredFromGpu) {
            m.cpuShadow.assign(sliceBytes, 0);
        }
    } else if (discard && !rect) {
        std::memset(m.cpuShadow.data(), 0, sliceBytes);
    }

    uint32_t offset = 0;
    m.hasSubRect = false;
    if (rect) {
        const uint32_t left = static_cast<uint32_t>((std::max)(0, (std::min<int32_t>)(rect->left, static_cast<int32_t>(m.width))));
        const uint32_t top = static_cast<uint32_t>((std::max)(0, (std::min<int32_t>)(rect->top, static_cast<int32_t>(m.height))));
        const uint32_t right = static_cast<uint32_t>((std::max)(static_cast<int32_t>(left), (std::min<int32_t>)(rect->right, static_cast<int32_t>(m.width))));
        const uint32_t bottom = static_cast<uint32_t>((std::max)(static_cast<int32_t>(top), (std::min<int32_t>)(rect->bottom, static_cast<int32_t>(m.height))));
        m.hasSubRect = true;
        m.subRect = {static_cast<int32_t>(left), static_cast<int32_t>(top), static_cast<int32_t>(right), static_cast<int32_t>(bottom)};
        if (layout_.blockCompressed) {
            offset = (top / 4u) * m.rowPitch + (left / 4u) * layout_.sourceBlockBytes;
        } else {
            offset = top * m.rowPitch + left * layout_.sourceBytesPerPixel;
        }
    }

    m.locked = true;
    m.readOnly = readOnly;
    outPitch = m.rowPitch;
    outBits = m.cpuShadow.data() + offset;
    return true;
}

void GpuTexture::InspectAtlasGutter(const uint8_t* pixels, uint32_t pitch) {
    mantaAtlas_ = false;
    const auto size = desc_.width;
    if (!pixels || size != desc_.height || size < 256 || size > 2048 || (size & (size - 1))) return;
    const bool bgra = desc_.format == PixelFormat::B8G8R8A8_UNORM || desc_.format == PixelFormat::B8G8R8X8_UNORM;
    const bool rgba = desc_.format == PixelFormat::R8G8B8A8_UNORM || desc_.format == PixelFormat::R8G8B8X8_UNORM;
    if ((!bgra && !rgba) || pitch < size * 4) return;
    // Four constant-color cells in the diffuse atlas's unused top-left gutter.
    constexpr int rgb[4][3] = {{12,40,64},{76,28,52},{16,68,48},{88,60,24}};
    const uint32_t cell = size / 128;
    for (unsigned i = 0; i < 4; ++i) {
        const auto* p = pixels + pitch * (cell / 2) + 4 * (i * cell + cell / 2);
        for (unsigned c = 0; c < 3; ++c) {
            if (std::abs(int(p[bgra ? 2 - c : c]) - rgb[i][c]) > 2) return;
        }
    }
    mantaAtlas_ = true;
}

void GpuTexture::UnlockLevel(ID3D11DeviceContext* ctx, uint32_t level) {
    if (level >= mips_.size()) return;
    MipLevelData& m = mips_[level];
    if (!m.locked) return;
    m.locked = false;

    if (m.readOnly || !ctx || !texture_ || m.cpuShadow.empty()) {
        m.readOnly = false;
        return;
    }
    m.readOnly = false;
    m.snapshotState.NotifyModified();
    if (level == 0) InspectAtlasGutter(m.cpuShadow.data(), m.rowPitch);

    // CRITICAL: Never free cpuShadow for uncompressed textures (e.g., D3DFMT_A4R4G4B4 font atlases
    // and loading.spr in D3DPOOL_MANAGED) or any texture updated via sub-rect LockRect.
    // Freeing cpuShadow caused subsequent partial LockRect calls to zero-fill the entire atlas,
    // erasing all previously drawn in-game text strings and thrashing RAM during loading.spr.
    const bool releaseStaticShadow = layout_.blockCompressed &&
                                     !m.hasSubRect &&
                                     !desc_.keepCpuShadow &&
                                     !HasUsage(desc_.usage, TextureUsage::Staging) &&
                                     !HasUsage(desc_.usage, TextureUsage::Dynamic);

    if (layout_.unpackToBgra8) {
        uint32_t unpackedPitch = 0;
        if (UnpackSourceRowsToBgra8(desc_.format, m.cpuShadow.data(), m.rowPitch, m.width, m.height, unpackScratch_, unpackedPitch)) {
            ctx->UpdateSubresource(texture_.Get(), level, nullptr, unpackScratch_.data(), unpackedPitch, 0);
        }
        if (releaseStaticShadow) {
            std::vector<uint8_t>().swap(m.cpuShadow);
            std::vector<uint8_t>().swap(unpackScratch_);
        }
    } else if (m.hasSubRect && !layout_.blockCompressed) {
        const uint32_t w = static_cast<uint32_t>(m.subRect.right - m.subRect.left);
        const uint32_t h = static_cast<uint32_t>(m.subRect.bottom - m.subRect.top);
        if (w > 0 && h > 0) {
            D3D11_BOX box{};
            box.left = static_cast<UINT>(m.subRect.left);
            box.top = static_cast<UINT>(m.subRect.top);
            box.right = static_cast<UINT>(m.subRect.right);
            box.bottom = static_cast<UINT>(m.subRect.bottom);
            box.front = 0;
            box.back = 1;
            const uint8_t* src = m.cpuShadow.data() + box.top * m.rowPitch + box.left * layout_.sourceBytesPerPixel;
            ctx->UpdateSubresource(texture_.Get(), level, &box, src, m.rowPitch, 0);
        }
        if (releaseStaticShadow) {
            std::vector<uint8_t>().swap(m.cpuShadow);
        }
    } else {
        ctx->UpdateSubresource(texture_.Get(), level, nullptr, m.cpuShadow.data(), m.rowPitch, 0);
        if (releaseStaticShadow) {
            // CRITICAL: D3DXCreateTextureFromFileInMemoryEx uploads Mip 0 of DXT1/DXT3/DXT5
            // textures and then immediately runs D3DXFilterTexture, which locks Mip 0..N-2
            // with D3DLOCK_READONLY to downsample Mip 1..N-1. Freeing Mip 0's cpuShadow
            // prematurely caused D3DXFilterTexture to read all-zeros and upload all-zero
            // RGBA=(0,0,0,0) Mip 1..N-1 blocks, turning zoomed-out armor/wings into solid
            // metallic envmap color. Defer releasing cpuShadow until the final mip is unlocked.
            if (mips_.size() <= 1u) {
                std::vector<uint8_t>().swap(m.cpuShadow);
            } else if (level + 1u >= mips_.size()) {
                for (auto& mip : mips_) {
                    if (!mip.locked) {
                        std::vector<uint8_t>().swap(mip.cpuShadow);
                    }
                }
            }
        }
    }

    if (mips_.size() > 1 && srv_ && texture_) {
        D3D11_TEXTURE2D_DESC td{};
        texture_->GetDesc(&td);
        if ((td.MiscFlags & D3D11_RESOURCE_MISC_GENERATE_MIPS) != 0) {
            if (level == 0) {
                ctx->GenerateMips(srv_.Get());
            }
        } else if (level > 0 && device_) {
            D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
            srv_->GetDesc(&srvDesc);
            const uint32_t neededMips = level + 1u;
            if (srvDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                srvDesc.Texture2D.MipLevels < neededMips) {
                srvDesc.Texture2D.MipLevels = neededMips;
                Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> expandedSrv;
                if (SUCCEEDED(device_->CreateShaderResourceView(texture_.Get(), &srvDesc, &expandedSrv)) && expandedSrv) {
                    srv_ = expandedSrv;
                }
            }
        }
    }
}

std::shared_ptr<GpuSurface> GpuTexture::GetSurfaceLevel(uint32_t level) {
    if (level >= mips_.size()) return nullptr;
    if (auto existing = cachedSurfaces_[level].lock()) {
        return existing;
    }
    auto wrapped = GpuSurface::WrapTextureLevel(shared_from_this(), level);
    cachedSurfaces_[level] = wrapped;
    return wrapped;
}

const SurfaceSnapshotState* GpuTexture::MipSnapshotState(uint32_t level) const {
    if (level >= mips_.size()) return nullptr;
    return &mips_[level].snapshotState;
}

void GpuTexture::NotifyAllMipsModified() {
    for (auto& m : mips_) {
        m.snapshotState.NotifyModified();
    }
    if (mips_.size() > 1 && srv_ && texture_ && device_) {
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srv_->GetDesc(&srvDesc);
        const uint32_t fullMips = static_cast<uint32_t>(mips_.size());
        if (srvDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
            srvDesc.Texture2D.MipLevels < fullMips) {
            srvDesc.Texture2D.MipLevels = fullMips;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> expandedSrv;
            if (SUCCEEDED(device_->CreateShaderResourceView(texture_.Get(), &srvDesc, &expandedSrv)) && expandedSrv) {
                srv_ = expandedSrv;
            }
        }
    }
}

void BuildD3D11InputElements(const VertexLayoutDesc& layout, std::vector<D3D11_INPUT_ELEMENT_DESC>& outElems) {
    outElems.clear();
    outElems.reserve(layout.count);
    for (uint32_t i = 0; i < layout.count; ++i) {
        const VertexElement& e = layout.elements[i];
        const DXGI_FORMAT fmt = ToDxgiVertexFormat(e.type);
        if (fmt == DXGI_FORMAT_UNKNOWN) continue;
        D3D11_INPUT_ELEMENT_DESC d{};
        d.SemanticName = SemanticNameForUsage(e.usage);
        d.SemanticIndex = (e.usage == VertexUsage::PositionT || e.usage == VertexUsage::Position || e.usage == VertexUsage::Normal)
                              ? 0u
                              : e.usageIndex;
        d.Format = fmt;
        d.InputSlot = e.stream;
        d.AlignedByteOffset = e.offset;
        d.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
        d.InstanceDataStepRate = 0;
        outElems.push_back(d);
    }
}

std::shared_ptr<GpuVertexShader> GpuVertexShader::Create(ID3D11Device* device,
                                                         const void* dxbc,
                                                         size_t dxbcBytes,
                                                         const VertexLayoutDesc& layout,
                                                         std::string* outError,
                                                         bool appendCrowdInstanceStream) {
    if (!device || !dxbc || dxbcBytes == 0) return nullptr;
    auto out = std::make_shared<GpuVertexShader>();
    if (FAILED(device->CreateVertexShader(dxbc, dxbcBytes, nullptr, &out->shader_))) {
        if (outError) *outError = "CreateVertexShader failed";
        return nullptr;
    }
    std::vector<D3D11_INPUT_ELEMENT_DESC> inputElems;
    BuildD3D11InputElements(layout, inputElems);
    if (appendCrowdInstanceStream) {
        D3D11_INPUT_ELEMENT_DESC instElem{};
        instElem.SemanticName = "CROWD_OFFS";
        instElem.SemanticIndex = 0u;
        instElem.Format = DXGI_FORMAT_R32G32_UINT;
        instElem.InputSlot = 1u;
        instElem.AlignedByteOffset = 0u;
        instElem.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
        instElem.InstanceDataStepRate = 1u;
        inputElems.push_back(instElem);
    }
    if (inputElems.empty() ||
        FAILED(device->CreateInputLayout(
            inputElems.data(),
            static_cast<UINT>(inputElems.size()),
            dxbc,
            dxbcBytes,
            &out->inputLayout_))) {
        if (outError) *outError = "CreateInputLayout failed for vertex shader";
        return nullptr;
    }
    return out;
}

std::shared_ptr<GpuPixelShader> GpuPixelShader::Create(ID3D11Device* device,
                                                       const void* dxbc,
                                                       size_t dxbcBytes,
                                                       std::string* outError) {
    if (!device || !dxbc || dxbcBytes == 0) return nullptr;
    auto out = std::make_shared<GpuPixelShader>();
    if (FAILED(device->CreatePixelShader(dxbc, dxbcBytes, nullptr, &out->shader_))) {
        if (outError) *outError = "CreatePixelShader failed";
        return nullptr;
    }
    return out;
}

bool GpuQuery::CreateNativeQuery(ID3D11Device* device) {
    if (!device) return false;
    D3D11_QUERY_DESC qd{};
    switch (type_) {
    case QueryType::Event: qd.Query = D3D11_QUERY_EVENT; break;
    case QueryType::Occlusion: qd.Query = D3D11_QUERY_OCCLUSION; break;
    case QueryType::Timestamp: qd.Query = D3D11_QUERY_TIMESTAMP; break;
    case QueryType::TimestampDisjoint: qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT; break;
    default: return false;
    }
    Microsoft::WRL::ComPtr<ID3D11Query> native;
    if (FAILED(device->CreateQuery(&qd, &native)) || !native) return false;
    device_ = device;
    query_ = native;
    return true;
}

std::shared_ptr<GpuQuery> GpuQuery::Create(ID3D11Device* device, QueryType type) {
    if (!device) return nullptr;
    auto out = std::make_shared<GpuQuery>();
    out->type_ = type;
    if (!out->CreateNativeQuery(device)) return nullptr;
    return out;
}

bool GpuQuery::Begin(ID3D11DeviceContext* ctx) {
    if (!ctx || !query_) return false;
    if (type_ == QueryType::Event || type_ == QueryType::Timestamp) {
        return true;
    }
    ctx->Begin(query_.Get());
    return true;
}

bool GpuQuery::End(ID3D11DeviceContext* ctx) {
    if (!ctx || !query_) return false;
    ctx->End(query_.Get());
    return true;
}

int GpuQuery::GetData(ID3D11DeviceContext* ctx, void* outData, uint32_t outBytes, bool flush) {
    if (!ctx || !query_) return -1;
    const UINT flags = flush ? 0u : D3D11_ASYNC_GETDATA_DONOTFLUSH;
    HRESULT hr = E_FAIL;
    switch (type_) {
    case QueryType::Event: {
        BOOL val = FALSE;
        hr = ctx->GetData(query_.Get(), &val, sizeof(val), flags);
        if (hr == S_OK && outData && outBytes >= sizeof(uint32_t)) {
            const uint32_t v = val ? 1u : 0u;
            std::memcpy(outData, &v, sizeof(v));
        }
        break;
    }
    case QueryType::Occlusion:
    case QueryType::Timestamp: {
        UINT64 val = 0;
        hr = ctx->GetData(query_.Get(), &val, sizeof(val), flags);
        if (hr == S_OK && outData && outBytes >= sizeof(uint64_t)) {
            const uint64_t v = static_cast<uint64_t>(val);
            std::memcpy(outData, &v, sizeof(v));
        }
        break;
    }
    case QueryType::TimestampDisjoint: {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT td{};
        hr = ctx->GetData(query_.Get(), &td, sizeof(td), flags);
        if (hr == S_OK && outData && outBytes >= sizeof(TimestampDisjointData)) {
            TimestampDisjointData res{};
            res.frequency = static_cast<uint64_t>(td.Frequency);
            res.disjoint = td.Disjoint ? 1u : 0u;
            std::memcpy(outData, &res, sizeof(res));
        }
        break;
    }
    default:
        return -1;
    }
    if (hr == S_OK) return 1;
    if (hr == S_FALSE) return 0;
    return -1;
}

void GpuQuery::ReleaseDeviceResources() {
    query_.Reset();
    device_.Reset();
}

bool GpuQuery::Recreate(ID3D11Device* newDevice) {
    ReleaseDeviceResources();
    return CreateNativeQuery(newDevice);
}

} // namespace Synaptix::Renderer
