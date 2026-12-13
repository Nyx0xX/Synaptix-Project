#include "renderer/D3D11Formats.h"

#include <algorithm>
#include <cstring>

namespace Synaptix::Renderer {

namespace {

inline uint8_t Replicate4To8(uint32_t v4) {
    const uint32_t c = v4 & 0xFu;
    return static_cast<uint8_t>((c << 4u) | c);
}

inline uint8_t Replicate5To8(uint32_t v5) {
    const uint32_t c = v5 & 0x1Fu;
    return static_cast<uint8_t>((c << 3u) | (c >> 2u));
}

inline uint8_t Replicate6To8(uint32_t v6) {
    const uint32_t c = v6 & 0x3Fu;
    return static_cast<uint8_t>((c << 2u) | (c >> 4u));
}

} // namespace

FormatLayoutInfo QueryFormatLayout(PixelFormat format) {
    FormatLayoutInfo info{};
    switch (format) {
    case PixelFormat::B8G8R8A8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.sourceBytesPerPixel = 4;
        break;
    case PixelFormat::B8G8R8X8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8X8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8X8_UNORM;
        info.sourceBytesPerPixel = 4;
        break;
    case PixelFormat::R8G8B8A8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        info.sourceBytesPerPixel = 4;
        break;
    case PixelFormat::R8G8B8X8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        info.sourceBytesPerPixel = 4;
        info.unpackToBgra8 = false;
        break;
    case PixelFormat::B5G6R5_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.sourceBytesPerPixel = 2;
        info.unpackToBgra8 = true;
        break;
    case PixelFormat::B5G5R5X1_UNORM:
    case PixelFormat::B5G5R5A1_UNORM:
    case PixelFormat::B4G4R4A4_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.sourceBytesPerPixel = 2;
        info.unpackToBgra8 = true;
        break;
    case PixelFormat::A8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_A8_UNORM;
        info.sourceBytesPerPixel = 1;
        break;
    case PixelFormat::L8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.sourceBytesPerPixel = 1;
        info.unpackToBgra8 = true;
        break;
    case PixelFormat::A8L8_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        info.sourceBytesPerPixel = 2;
        info.unpackToBgra8 = true;
        break;
    case PixelFormat::BC1_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_BC1_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_BC1_UNORM;
        info.sourceBlockBytes = 8;
        info.blockCompressed = true;
        break;
    case PixelFormat::BC2_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_BC2_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_BC2_UNORM;
        info.sourceBlockBytes = 16;
        info.blockCompressed = true;
        break;
    case PixelFormat::BC3_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_BC3_UNORM;
        info.gpuShaderViewFormat = DXGI_FORMAT_BC3_UNORM;
        info.sourceBlockBytes = 16;
        info.blockCompressed = true;
        break;
    case PixelFormat::D16_UNORM:
        info.gpuTextureFormat = DXGI_FORMAT_R16_TYPELESS;
        info.gpuShaderViewFormat = DXGI_FORMAT_R16_UNORM;
        info.gpuDepthViewFormat = DXGI_FORMAT_D16_UNORM;
        info.sourceBytesPerPixel = 2;
        info.depthStencil = true;
        break;
    case PixelFormat::D24_UNORM_S8_UINT:
    case PixelFormat::D24_UNORM_X8_UINT:
        info.gpuTextureFormat = DXGI_FORMAT_R24G8_TYPELESS;
        info.gpuShaderViewFormat = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        info.gpuDepthViewFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        info.sourceBytesPerPixel = 4;
        info.depthStencil = true;
        break;
    case PixelFormat::D32_FLOAT:
        info.gpuTextureFormat = DXGI_FORMAT_R32_TYPELESS;
        info.gpuShaderViewFormat = DXGI_FORMAT_R32_FLOAT;
        info.gpuDepthViewFormat = DXGI_FORMAT_D32_FLOAT;
        info.sourceBytesPerPixel = 4;
        info.depthStencil = true;
        break;
    default:
        break;
    }
    return info;
}

DXGI_FORMAT ResolveSrvFormatForTexture(DXGI_FORMAT nativeTexFormat, PixelFormat logicalFormat) {
    switch (nativeTexFormat) {
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return QueryFormatLayout(logicalFormat).gpuShaderViewFormat;
    default:
        return nativeTexFormat;
    }
}

bool AreCopyCompatibleFormats(DXGI_FORMAT a, DXGI_FORMAT b) {
    return a != DXGI_FORMAT_UNKNOWN && a == b;
}

uint32_t ComputeFullMipCount(uint32_t width, uint32_t height) {
    uint32_t levels = 1;
    uint32_t dim = (std::max)(width, height);
    while (dim > 1) {
        dim >>= 1u;
        ++levels;
    }
    return levels;
}

uint32_t ComputeSourceRowPitch(PixelFormat format, uint32_t mipWidth) {
    const FormatLayoutInfo info = QueryFormatLayout(format);
    if (info.blockCompressed) {
        const uint32_t blocksW = (std::max)(1u, (mipWidth + 3u) / 4u);
        return blocksW * info.sourceBlockBytes;
    }
    return (std::max)(1u, mipWidth) * info.sourceBytesPerPixel;
}

uint32_t ComputeSourceRowCount(PixelFormat format, uint32_t mipHeight) {
    const FormatLayoutInfo info = QueryFormatLayout(format);
    if (info.blockCompressed) {
        return (std::max)(1u, (mipHeight + 3u) / 4u);
    }
    return (std::max)(1u, mipHeight);
}

uint32_t ComputeSourceSliceSize(PixelFormat format, uint32_t mipWidth, uint32_t mipHeight) {
    return ComputeSourceRowPitch(format, mipWidth) * ComputeSourceRowCount(format, mipHeight);
}

bool UnpackSourceRowsToBgra8(PixelFormat sourceFormat,
                             const uint8_t* src,
                             uint32_t srcPitch,
                             uint32_t width,
                             uint32_t height,
                             std::vector<uint8_t>& outBgra8,
                             uint32_t& outPitch) {
    if (!src || width == 0 || height == 0) return false;
    outPitch = width * 4u;
    outBgra8.resize(static_cast<size_t>(outPitch) * height);

    if (sourceFormat == PixelFormat::B4G4R4A4_UNORM) {
        for (uint32_t y = 0; y < height; ++y) {
            const uint16_t* sRow = reinterpret_cast<const uint16_t*>(src + static_cast<size_t>(y) * srcPitch);
            uint8_t* dRow = outBgra8.data() + static_cast<size_t>(y) * outPitch;
            for (uint32_t x = 0; x < width; ++x) {
                const uint16_t p = sRow[x];
                dRow[x * 4u + 0] = Replicate4To8(p);
                dRow[x * 4u + 1] = Replicate4To8(p >> 4u);
                dRow[x * 4u + 2] = Replicate4To8(p >> 8u);
                dRow[x * 4u + 3] = Replicate4To8(p >> 12u);
            }
        }
        return true;
    }

    if (sourceFormat == PixelFormat::B5G6R5_UNORM) {
        for (uint32_t y = 0; y < height; ++y) {
            const uint16_t* sRow = reinterpret_cast<const uint16_t*>(src + static_cast<size_t>(y) * srcPitch);
            uint8_t* dRow = outBgra8.data() + static_cast<size_t>(y) * outPitch;
            for (uint32_t x = 0; x < width; ++x) {
                const uint16_t p = sRow[x];
                dRow[x * 4u + 0] = Replicate5To8(p);
                dRow[x * 4u + 1] = Replicate6To8(p >> 5u);
                dRow[x * 4u + 2] = Replicate5To8(p >> 11u);
                dRow[x * 4u + 3] = 255u;
            }
        }
        return true;
    }

    if (sourceFormat == PixelFormat::B5G5R5A1_UNORM || sourceFormat == PixelFormat::B5G5R5X1_UNORM) {
        const bool opaque = (sourceFormat == PixelFormat::B5G5R5X1_UNORM);
        for (uint32_t y = 0; y < height; ++y) {
            const uint16_t* sRow = reinterpret_cast<const uint16_t*>(src + static_cast<size_t>(y) * srcPitch);
            uint8_t* dRow = outBgra8.data() + static_cast<size_t>(y) * outPitch;
            for (uint32_t x = 0; x < width; ++x) {
                const uint16_t p = sRow[x];
                dRow[x * 4u + 0] = Replicate5To8(p);
                dRow[x * 4u + 1] = Replicate5To8(p >> 5u);
                dRow[x * 4u + 2] = Replicate5To8(p >> 10u);
                dRow[x * 4u + 3] = opaque ? 255u : ((p & 0x8000u) ? 255u : 0u);
            }
        }
        return true;
    }

    if (sourceFormat == PixelFormat::L8_UNORM) {
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* sRow = src + static_cast<size_t>(y) * srcPitch;
            uint8_t* dRow = outBgra8.data() + static_cast<size_t>(y) * outPitch;
            for (uint32_t x = 0; x < width; ++x) {
                const uint8_t l = sRow[x];
                dRow[x * 4u + 0] = l;
                dRow[x * 4u + 1] = l;
                dRow[x * 4u + 2] = l;
                dRow[x * 4u + 3] = 255u;
            }
        }
        return true;
    }

    if (sourceFormat == PixelFormat::A8L8_UNORM) {
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* sRow = src + static_cast<size_t>(y) * srcPitch;
            uint8_t* dRow = outBgra8.data() + static_cast<size_t>(y) * outPitch;
            for (uint32_t x = 0; x < width; ++x) {
                const uint8_t l = sRow[x * 2u + 0];
                const uint8_t a = sRow[x * 2u + 1];
                dRow[x * 4u + 0] = l;
                dRow[x * 4u + 1] = l;
                dRow[x * 4u + 2] = l;
                dRow[x * 4u + 3] = a;
            }
        }
        return true;
    }

    return false;
}

DXGI_FORMAT ToDxgiVertexFormat(VertexElementType type) {
    switch (type) {
    case VertexElementType::Float1: return DXGI_FORMAT_R32_FLOAT;
    case VertexElementType::Float2: return DXGI_FORMAT_R32G32_FLOAT;
    case VertexElementType::Float3: return DXGI_FORMAT_R32G32B32_FLOAT;
    case VertexElementType::Float4: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case VertexElementType::ColorBgra8: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case VertexElementType::UByte4: return DXGI_FORMAT_R8G8B8A8_UINT;
    case VertexElementType::Short2: return DXGI_FORMAT_R16G16_SINT;
    case VertexElementType::Short4: return DXGI_FORMAT_R16G16B16A16_SINT;
    case VertexElementType::UByte4N: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case VertexElementType::Short2N: return DXGI_FORMAT_R16G16_SNORM;
    case VertexElementType::Short4N: return DXGI_FORMAT_R16G16B16A16_SNORM;
    case VertexElementType::UShort2N: return DXGI_FORMAT_R16G16_UNORM;
    case VertexElementType::UShort4N: return DXGI_FORMAT_R16G16B16A16_UNORM;
    case VertexElementType::Float16_2: return DXGI_FORMAT_R16G16_FLOAT;
    case VertexElementType::Float16_4: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

const char* SemanticNameForUsage(VertexUsage usage) {
    switch (usage) {
    case VertexUsage::Position:
    case VertexUsage::PositionT: return "POSITION";
    case VertexUsage::Normal: return "NORMAL";
    case VertexUsage::Color: return "COLOR";
    case VertexUsage::TexCoord: return "TEXCOORD";
    case VertexUsage::BlendWeight: return "BLENDWEIGHT";
    case VertexUsage::BlendIndices: return "BLENDINDICES";
    case VertexUsage::PointSize: return "PSIZE";
    case VertexUsage::Tangent: return "TANGENT";
    case VertexUsage::Binormal: return "BINORMAL";
    default: return "TEXCOORD";
    }
}

} // namespace Synaptix::Renderer
