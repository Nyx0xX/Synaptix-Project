#pragma once

#include "renderer/D3D11Types.h"
#include <dxgiformat.h>
#include <cstdint>
#include <vector>

namespace Synaptix::Renderer {

struct FormatLayoutInfo {
    DXGI_FORMAT gpuTextureFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT gpuShaderViewFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT gpuDepthViewFormat = DXGI_FORMAT_UNKNOWN;
    uint32_t sourceBytesPerPixel = 0;
    uint32_t sourceBlockBytes = 0;
    bool blockCompressed = false;
    bool depthStencil = false;
    bool unpackToBgra8 = false;
};

FormatLayoutInfo QueryFormatLayout(PixelFormat format);
DXGI_FORMAT ResolveSrvFormatForTexture(DXGI_FORMAT nativeTexFormat, PixelFormat logicalFormat);
bool AreCopyCompatibleFormats(DXGI_FORMAT a, DXGI_FORMAT b);
DXGI_FORMAT ToDxgiVertexFormat(VertexElementType type);
const char* SemanticNameForUsage(VertexUsage usage);

uint32_t ComputeFullMipCount(uint32_t width, uint32_t height);
uint32_t ComputeSourceRowPitch(PixelFormat format, uint32_t mipWidth);
uint32_t ComputeSourceRowCount(PixelFormat format, uint32_t mipHeight);
uint32_t ComputeSourceSliceSize(PixelFormat format, uint32_t mipWidth, uint32_t mipHeight);

bool UnpackSourceRowsToBgra8(PixelFormat sourceFormat,
                             const uint8_t* src,
                             uint32_t srcPitch,
                             uint32_t width,
                             uint32_t height,
                             std::vector<uint8_t>& outBgra8,
                             uint32_t& outPitch);

} // namespace Synaptix::Renderer
