#pragma once

#include "renderer/D3D11Types.h"
#include <d3d9.h>
#include <algorithm>
#include <cstring>
#include <vector>

namespace Synaptix::Client::Renderer {

using namespace Synaptix::Renderer;

inline PixelFormat ToPixelFormat(D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_A8R8G8B8: return PixelFormat::B8G8R8A8_UNORM;
    case D3DFMT_X8R8G8B8: return PixelFormat::B8G8R8X8_UNORM;
    case D3DFMT_A8B8G8R8: return PixelFormat::R8G8B8A8_UNORM;
    case D3DFMT_X8B8G8R8: return PixelFormat::R8G8B8X8_UNORM;
    case D3DFMT_R5G6B5:   return PixelFormat::B5G6R5_UNORM;
    case D3DFMT_X1R5G5B5: return PixelFormat::B5G5R5X1_UNORM;
    case D3DFMT_A1R5G5B5: return PixelFormat::B5G5R5A1_UNORM;
    case D3DFMT_A4R4G4B4: return PixelFormat::B4G4R4A4_UNORM;
    case D3DFMT_A8:       return PixelFormat::A8_UNORM;
    case D3DFMT_L8:       return PixelFormat::L8_UNORM;
    case D3DFMT_A8L8:     return PixelFormat::A8L8_UNORM;
    case D3DFMT_DXT1:     return PixelFormat::BC1_UNORM;
    case D3DFMT_DXT3:     return PixelFormat::BC2_UNORM;
    case D3DFMT_DXT5:     return PixelFormat::BC3_UNORM;
    case D3DFMT_D16:
    case D3DFMT_D16_LOCKABLE: return PixelFormat::D16_UNORM;
    case D3DFMT_D24S8:
    case D3DFMT_D24X4S4:
    case D3DFMT_D15S1:    return PixelFormat::D24_UNORM_S8_UINT;
    case D3DFMT_D24X8:    return PixelFormat::D24_UNORM_X8_UINT;
    case D3DFMT_D32:      return PixelFormat::D32_FLOAT;
    default:              return PixelFormat::Unknown;
    }
}

inline D3DFORMAT ToD3DFormat(PixelFormat fmt) {
    switch (fmt) {
    case PixelFormat::B8G8R8A8_UNORM: return D3DFMT_A8R8G8B8;
    case PixelFormat::B8G8R8X8_UNORM: return D3DFMT_X8R8G8B8;
    case PixelFormat::R8G8B8A8_UNORM: return D3DFMT_A8B8G8R8;
    case PixelFormat::R8G8B8X8_UNORM: return D3DFMT_X8B8G8R8;
    case PixelFormat::B5G6R5_UNORM:   return D3DFMT_R5G6B5;
    case PixelFormat::B5G5R5X1_UNORM: return D3DFMT_X1R5G5B5;
    case PixelFormat::B5G5R5A1_UNORM: return D3DFMT_A1R5G5B5;
    case PixelFormat::B4G4R4A4_UNORM: return D3DFMT_A4R4G4B4;
    case PixelFormat::A8_UNORM:       return D3DFMT_A8;
    case PixelFormat::L8_UNORM:       return D3DFMT_L8;
    case PixelFormat::A8L8_UNORM:     return D3DFMT_A8L8;
    case PixelFormat::BC1_UNORM:      return D3DFMT_DXT1;
    case PixelFormat::BC2_UNORM:      return D3DFMT_DXT3;
    case PixelFormat::BC3_UNORM:      return D3DFMT_DXT5;
    case PixelFormat::D16_UNORM:      return D3DFMT_D16;
    case PixelFormat::D24_UNORM_S8_UINT: return D3DFMT_D24S8;
    case PixelFormat::D24_UNORM_X8_UINT: return D3DFMT_D24X8;
    case PixelFormat::D32_FLOAT:      return D3DFMT_D32;
    default:                          return D3DFMT_UNKNOWN;
    }
}

inline TextureUsage ToTextureUsage(DWORD d3dUsage) {
    TextureUsage out = TextureUsage::Default;
    if (d3dUsage & D3DUSAGE_DYNAMIC) out = out | TextureUsage::Dynamic;
    if (d3dUsage & D3DUSAGE_RENDERTARGET) out = out | TextureUsage::RenderTarget;
    if (d3dUsage & D3DUSAGE_DEPTHSTENCIL) out = out | TextureUsage::DepthStencil;
    if (d3dUsage & D3DUSAGE_AUTOGENMIPMAP) out = out | TextureUsage::AutoGenMipMap;
    return out;
}

inline PrimitiveType ToPrimitiveType(D3DPRIMITIVETYPE pt) {
    switch (pt) {
    case D3DPT_POINTLIST: return PrimitiveType::PointList;
    case D3DPT_LINELIST: return PrimitiveType::LineList;
    case D3DPT_LINESTRIP: return PrimitiveType::LineStrip;
    case D3DPT_TRIANGLESTRIP: return PrimitiveType::TriangleStrip;
    case D3DPT_TRIANGLEFAN: return PrimitiveType::TriangleFan;
    case D3DPT_TRIANGLELIST:
    default: return PrimitiveType::TriangleList;
    }
}

inline Float4x4 FromD3DMatrix(const D3DMATRIX& m) {
    Float4x4 out{};
    std::memcpy(out.m, m.m, sizeof(out.m));
    return out;
}

inline D3DMATRIX ToD3DMatrix(const Float4x4& m) {
    D3DMATRIX out{};
    std::memcpy(out.m, m.m, sizeof(out.m));
    return out;
}

inline float SanitizeMaterialFloat(float v, float fallback = 0.0f) {
    return std::isfinite(v) ? v : fallback;
}

inline MaterialDesc FromD3DMaterial(const D3DMATERIAL9& m) {
    MaterialDesc out{};
    out.diffuse = {
        SanitizeMaterialFloat(m.Diffuse.r, 0.0f),
        SanitizeMaterialFloat(m.Diffuse.g, 0.0f),
        SanitizeMaterialFloat(m.Diffuse.b, 0.0f),
        SanitizeMaterialFloat(m.Diffuse.a, 1.0f)
    };
    out.ambient = {
        SanitizeMaterialFloat(m.Ambient.r, 0.0f),
        SanitizeMaterialFloat(m.Ambient.g, 0.0f),
        SanitizeMaterialFloat(m.Ambient.b, 0.0f),
        SanitizeMaterialFloat(m.Ambient.a, 1.0f)
    };
    out.specular = {
        SanitizeMaterialFloat(m.Specular.r, 0.0f),
        SanitizeMaterialFloat(m.Specular.g, 0.0f),
        SanitizeMaterialFloat(m.Specular.b, 0.0f),
        SanitizeMaterialFloat(m.Specular.a, 1.0f)
    };
    out.emissive = {
        SanitizeMaterialFloat(m.Emissive.r, 0.0f),
        SanitizeMaterialFloat(m.Emissive.g, 0.0f),
        SanitizeMaterialFloat(m.Emissive.b, 0.0f),
        SanitizeMaterialFloat(m.Emissive.a, 1.0f)
    };
    out.power = SanitizeMaterialFloat(m.Power, 0.0f);
    return out;
}

inline LightDesc FromD3DLight(const D3DLIGHT9& l) {
    LightDesc out{};
    switch (l.Type) {
    case D3DLIGHT_POINT: out.type = LightType::Point; break;
    case D3DLIGHT_SPOT: out.type = LightType::Spot; break;
    case D3DLIGHT_DIRECTIONAL:
    default: out.type = LightType::Directional; break;
    }
    out.diffuse = {l.Diffuse.r, l.Diffuse.g, l.Diffuse.b, l.Diffuse.a};
    out.specular = {l.Specular.r, l.Specular.g, l.Specular.b, l.Specular.a};
    out.ambient = {l.Ambient.r, l.Ambient.g, l.Ambient.b, l.Ambient.a};
    out.position = {l.Position.x, l.Position.y, l.Position.z};
    out.direction = {l.Direction.x, l.Direction.y, l.Direction.z};
    out.range = l.Range;
    out.falloff = l.Falloff;
    out.attenuation0 = l.Attenuation0;
    out.attenuation1 = l.Attenuation1;
    out.attenuation2 = l.Attenuation2;
    out.theta = l.Theta;
    out.phi = l.Phi;
    return out;
}

inline CompareFunc ToCompareFunc(DWORD value) {
    if (value >= 1 && value <= 8) return static_cast<CompareFunc>(value);
    return CompareFunc::LessEqual;
}

inline BlendFactor ToBlendFactor(DWORD value) {
    if ((value >= 1 && value <= 11) || value == 14 || value == 15) {
        return static_cast<BlendFactor>(value);
    }
    return BlendFactor::One;
}

inline BlendOp ToBlendOp(DWORD value) {
    if (value >= 1 && value <= 5) return static_cast<BlendOp>(value);
    return BlendOp::Add;
}

inline StencilOp ToStencilOp(DWORD value) {
    if (value >= 1 && value <= 8) return static_cast<StencilOp>(value);
    return StencilOp::Keep;
}

inline CullMode ToCullMode(DWORD value) {
    if (value >= 1 && value <= 3) return static_cast<CullMode>(value);
    return CullMode::CCW;
}

inline FillMode ToFillMode(DWORD value) {
    if (value >= 1 && value <= 3) return static_cast<FillMode>(value);
    return FillMode::Solid;
}

inline TextureAddress ToTextureAddress(DWORD value) {
    if (value >= 1 && value <= 5) return static_cast<TextureAddress>(value);
    return TextureAddress::Wrap;
}

inline TextureFilter ToTextureFilter(DWORD value) {
    if (value <= 3) return static_cast<TextureFilter>(value);
    return TextureFilter::Linear;
}

inline TextureOp ToTextureOp(DWORD value) {
    switch (value) {
    case D3DTOP_DISABLE:
    case D3DTOP_SELECTARG1:
    case D3DTOP_SELECTARG2:
    case D3DTOP_MODULATE:
    case D3DTOP_MODULATE2X:
    case D3DTOP_MODULATE4X:
    case D3DTOP_ADD:
    case D3DTOP_ADDSIGNED:
    case D3DTOP_ADDSIGNED2X:
    case D3DTOP_SUBTRACT:
    case D3DTOP_ADDSMOOTH:
    case D3DTOP_BLENDDIFFUSEALPHA:
    case D3DTOP_BLENDTEXTUREALPHA:
    case D3DTOP_BLENDFACTORALPHA:
    case D3DTOP_BLENDTEXTUREALPHAPM:
    case D3DTOP_BLENDCURRENTALPHA:
    case D3DTOP_PREMODULATE:
    case D3DTOP_MODULATEALPHA_ADDCOLOR:
    case D3DTOP_MODULATECOLOR_ADDALPHA:
    case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
    case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
    case D3DTOP_DOTPRODUCT3:
    case D3DTOP_MULTIPLYADD:
    case D3DTOP_LERP:
        return static_cast<TextureOp>(value);
    default:
        return TextureOp::Modulate;
    }
}

inline FogMode ToFogMode(DWORD value) {
    if (value <= 3) return static_cast<FogMode>(value);
    return FogMode::None;
}

inline MaterialSource ToMaterialSource(DWORD value) {
    if (value <= 2) return static_cast<MaterialSource>(value);
    return MaterialSource::Material;
}

inline bool ConvertFvfToLayout(DWORD fvf, VertexLayoutDesc& outLayout, uint32_t& outStride) {
    outLayout = {};
    uint32_t offset = 0;
    const auto push = [&](VertexElementType type, VertexUsage usage, uint8_t idx, uint32_t bytes) {
        if (outLayout.count < kMaxVertexElements) {
            outLayout.elements[outLayout.count++] = {0, static_cast<uint16_t>(offset), type, usage, idx};
        }
        offset += bytes;
    };

    const DWORD posMask = fvf & D3DFVF_POSITION_MASK;
    if (posMask == D3DFVF_XYZ) {
        push(VertexElementType::Float3, VertexUsage::Position, 0, 12);
    } else if (posMask == D3DFVF_XYZRHW) {
        push(VertexElementType::Float4, VertexUsage::PositionT, 0, 16);
    } else if (posMask >= D3DFVF_XYZB1 && posMask <= D3DFVF_XYZB5) {
        push(VertexElementType::Float3, VertexUsage::Position, 0, 12);
        const uint32_t weightCount = ((posMask - D3DFVF_XYZ) >> 1u) - 1u;
        const bool hasLastBeta = (fvf & (D3DFVF_LASTBETA_UBYTE4 | D3DFVF_LASTBETA_D3DCOLOR)) != 0;
        const uint32_t floatWeights = hasLastBeta ? (weightCount > 0 ? weightCount - 1 : 0) : weightCount;
        if (floatWeights == 1) push(VertexElementType::Float1, VertexUsage::BlendWeight, 0, 4);
        else if (floatWeights == 2) push(VertexElementType::Float2, VertexUsage::BlendWeight, 0, 8);
        else if (floatWeights == 3) push(VertexElementType::Float3, VertexUsage::BlendWeight, 0, 12);
        else if (floatWeights >= 4) push(VertexElementType::Float4, VertexUsage::BlendWeight, 0, 16);
        if (hasLastBeta) {
            push((fvf & D3DFVF_LASTBETA_D3DCOLOR) ? VertexElementType::ColorBgra8 : VertexElementType::UByte4,
                 VertexUsage::BlendIndices, 0, 4);
        }
    }

    if (fvf & D3DFVF_NORMAL) {
        push(VertexElementType::Float3, VertexUsage::Normal, 0, 12);
    }
    if (fvf & D3DFVF_PSIZE) {
        push(VertexElementType::Float1, VertexUsage::PointSize, 0, 4);
    }
    if (fvf & D3DFVF_DIFFUSE) {
        push(VertexElementType::ColorBgra8, VertexUsage::Color, 0, 4);
    }
    if (fvf & D3DFVF_SPECULAR) {
        push(VertexElementType::ColorBgra8, VertexUsage::Color, 1, 4);
    }

    const uint32_t texCount = (std::min)(8u, static_cast<uint32_t>((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT));
    for (uint32_t i = 0; i < texCount; ++i) {
        const uint32_t code = (fvf >> (16u + i * 2u)) & 0x3u;
        switch (code) {
        case 3: push(VertexElementType::Float1, VertexUsage::TexCoord, static_cast<uint8_t>(i), 4); break;
        case 1: push(VertexElementType::Float3, VertexUsage::TexCoord, static_cast<uint8_t>(i), 12); break;
        case 2: push(VertexElementType::Float4, VertexUsage::TexCoord, static_cast<uint8_t>(i), 16); break;
        case 0:
        default: push(VertexElementType::Float2, VertexUsage::TexCoord, static_cast<uint8_t>(i), 8); break;
        }
    }

    outStride = offset;
    return outLayout.count > 0;
}

inline bool ConvertDeclToLayout(const D3DVERTEXELEMENT9* elems, size_t count, VertexLayoutDesc& outLayout) {
    outLayout = {};
    if (!elems) return false;
    for (size_t i = 0; i < count; ++i) {
        const D3DVERTEXELEMENT9& e = elems[i];
        if (e.Stream == 0xFF || e.Type == D3DDECLTYPE_UNUSED) break;
        if (outLayout.count >= kMaxVertexElements) break;
        VertexElement dst{};
        dst.stream = e.Stream;
        dst.offset = e.Offset;
        dst.usageIndex = e.UsageIndex;
        dst.type = static_cast<VertexElementType>(e.Type);
        switch (e.Usage) {
        case D3DDECLUSAGE_POSITION: dst.usage = VertexUsage::Position; break;
        case D3DDECLUSAGE_POSITIONT: dst.usage = VertexUsage::PositionT; break;
        case D3DDECLUSAGE_NORMAL: dst.usage = VertexUsage::Normal; break;
        case D3DDECLUSAGE_PSIZE: dst.usage = VertexUsage::PointSize; break;
        case D3DDECLUSAGE_COLOR: dst.usage = VertexUsage::Color; break;
        case D3DDECLUSAGE_TEXCOORD: dst.usage = VertexUsage::TexCoord; break;
        case D3DDECLUSAGE_BLENDWEIGHT: dst.usage = VertexUsage::BlendWeight; break;
        case D3DDECLUSAGE_BLENDINDICES: dst.usage = VertexUsage::BlendIndices; break;
        case D3DDECLUSAGE_TANGENT: dst.usage = VertexUsage::Tangent; break;
        case D3DDECLUSAGE_BINORMAL: dst.usage = VertexUsage::Binormal; break;
        default: dst.usage = VertexUsage::TexCoord; break;
        }
        outLayout.elements[outLayout.count++] = dst;
    }
    return outLayout.count > 0;
}

} // namespace Synaptix::Client::Renderer
