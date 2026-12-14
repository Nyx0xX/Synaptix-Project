#include "renderer/D3D11FixedFunction.h"
#include "renderer/D3D11Formats.h"
#include "renderer/D3D11Resources.h"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace Synaptix::Renderer {

namespace {

uint64_t HashLayoutDesc(const VertexLayoutDesc& desc) {
    uint64_t h = 14695981039346656037ull;
    const auto mix = [&](const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < n; ++i) {
            h ^= p[i];
            h *= 1099511628211ull;
        }
    };
    mix(&desc.count, sizeof(desc.count));
    if (desc.count > 0) {
        mix(desc.elements, sizeof(VertexElement) * (std::min)(desc.count, kMaxVertexElements));
    }
    return h ? h : 1ull;
}

uint32_t DimForElementType(VertexElementType type) {
    switch (type) {
    case VertexElementType::Float1: return 1;
    case VertexElementType::Float2:
    case VertexElementType::Short2:
    case VertexElementType::Short2N:
    case VertexElementType::UShort2N:
    case VertexElementType::Float16_2: return 2;
    case VertexElementType::Float3: return 3;
    default: return 4;
    }
}

const char* HlslTypeForElement(VertexElementType type, uint32_t dim) {
    if (type == VertexElementType::UByte4) return "uint4";
    if (type == VertexElementType::Short2) return "int2";
    if (type == VertexElementType::Short4) return "int4";
    switch (dim) {
    case 1: return "float";
    case 2: return "float2";
    case 3: return "float3";
    default: return "float4";
    }
}

const char* kFixedFunctionPixelShaderHlsl = R"(
Texture2D uTex0 : register(t0);
Texture2D uTex1 : register(t1);
Texture2D uTex2 : register(t2);
Texture2D uTex3 : register(t3);
SamplerState uSamp0 : register(s0);
SamplerState uSamp1 : register(s1);
SamplerState uSamp2 : register(s2);
SamplerState uSamp3 : register(s3);

cbuffer PSConstants : register(b0) {
    uint4 uStageColorOp;
    uint4 uStageColorArg1;
    uint4 uStageColorArg2;
    uint4 uStageColorArg0;
    uint4 uStageAlphaOp;
    uint4 uStageAlphaArg1;
    uint4 uStageAlphaArg2;
    uint4 uStageAlphaArg0;
    uint4 uStageMisc; // low 16 = texBound, high 16 = resultArg
    float4 uTexFactor;
    float4 uFogColor;
    float4 uAlphaTest; // x = enable, y = func, z = ref, w = specularEnable
    uint4 uFogAndFlags; // x = fogEnable
};

struct PSInput {
    float4 diffuse : COLOR0;
    float4 specular : COLOR1;
    float4 tex0 : TEXCOORD0;
    float4 tex1 : TEXCOORD1;
    float4 tex2 : TEXCOORD2;
    float4 tex3 : TEXCOORD3;
    float fogFactor : TEXCOORD8;
    float4 pos : SV_POSITION;
};

float4 SampleStage(int stage, PSInput input) {
    uint bound = uStageMisc[stage] & 0xFFFFu;
    if (bound == 0u) return float4(1.0f, 1.0f, 1.0f, 1.0f);
    if (stage == 0) return uTex0.Sample(uSamp0, input.tex0.xy);
    if (stage == 1) return uTex1.Sample(uSamp1, input.tex1.xy);
    if (stage == 2) return uTex2.Sample(uSamp2, input.tex2.xy);
    return uTex3.Sample(uSamp3, input.tex3.xy);
}

float4 ResolveArg(uint rawArg, float4 diffuseCol, float4 currentCol, float4 texCol, float4 specularCol, float4 tempCol) {
    uint sel = rawArg & 0x0Fu;
    float4 v = currentCol;
    if (sel == 0u) v = diffuseCol;       // D3DTA_DIFFUSE
    else if (sel == 1u) v = currentCol;  // D3DTA_CURRENT
    else if (sel == 2u) v = texCol;      // D3DTA_TEXTURE
    else if (sel == 3u) v = uTexFactor;  // D3DTA_TFACTOR
    else if (sel == 4u) v = specularCol; // D3DTA_SPECULAR
    else if (sel == 5u) v = tempCol;     // D3DTA_TEMP

    if ((rawArg & 0x10u) != 0u) { // D3DTA_COMPLEMENT
        v = 1.0f - v;
    }
    if ((rawArg & 0x20u) != 0u) { // D3DTA_ALPHAREPLICATE
        v = v.aaaa;
    }
    return v;
}

float3 EvalColorOp(uint op, float4 a1, float4 a2, float4 a0, float4 diff, float4 curr, float4 tex) {
    if (op == 2u) return a1.rgb;                                    // SELECTARG1
    if (op == 3u) return a2.rgb;                                    // SELECTARG2
    if (op == 4u) return a1.rgb * a2.rgb;                           // MODULATE
    if (op == 5u) return saturate(a1.rgb * a2.rgb * 2.0f);          // MODULATE2X
    if (op == 6u) return saturate(a1.rgb * a2.rgb * 4.0f);          // MODULATE4X
    if (op == 7u) return saturate(a1.rgb + a2.rgb);                 // ADD
    if (op == 8u) return saturate(a1.rgb + a2.rgb - 0.5f);          // ADDSIGNED
    if (op == 9u) return saturate((a1.rgb + a2.rgb - 0.5f) * 2.0f); // ADDSIGNED2X
    if (op == 10u) return saturate(a1.rgb - a2.rgb);                // SUBTRACT
    if (op == 11u) return saturate(a1.rgb + a2.rgb - a1.rgb * a2.rgb); // ADDSMOOTH
    if (op == 12u) return lerp(a2.rgb, a1.rgb, diff.a);             // BLENDDIFFUSEALPHA
    if (op == 13u) return lerp(a2.rgb, a1.rgb, tex.a);              // BLENDTEXTUREALPHA
    if (op == 14u) return lerp(a2.rgb, a1.rgb, uTexFactor.a);       // BLENDFACTORALPHA
    if (op == 15u) return saturate(a1.rgb + a2.rgb * (1.0f - tex.a)); // BLENDTEXTUREALPHAPM
    if (op == 16u) return lerp(a2.rgb, a1.rgb, curr.a);             // BLENDCURRENTALPHA
    if (op == 17u) return a1.rgb;                                   // PREMODULATE
    if (op == 18u) return saturate(a1.rgb + a1.a * a2.rgb);         // MODULATEALPHA_ADDCOLOR
    if (op == 19u) return saturate(a1.rgb * a2.rgb + a1.a);         // MODULATECOLOR_ADDALPHA
    if (op == 20u) return saturate(a1.rgb + (1.0f - a1.a) * a2.rgb); // MODULATEINVALPHA_ADDCOLOR
    if (op == 21u) return saturate((1.0f - a1.rgb) * a2.rgb + a1.a); // MODULATEINVCOLOR_ADDALPHA
    if (op == 24u) {                                                // DOTPRODUCT3
        float3 v1 = a1.rgb * 2.0f - 1.0f;
        float3 v2 = a2.rgb * 2.0f - 1.0f;
        float d = saturate(dot(v1, v2));
        return float3(d, d, d);
    }
    if (op == 25u) return saturate(a0.rgb + a1.rgb * a2.rgb);       // MULTIPLYADD
    if (op == 26u) return saturate(lerp(a2.rgb, a1.rgb, a0.rgb));   // LERP
    return a1.rgb * a2.rgb;
}

float EvalAlphaOp(uint op, float4 a1, float4 a2, float4 a0, float4 diff, float4 curr, float4 tex) {
    if (op == 1u) return curr.a;                                    // DISABLE
    if (op == 2u) return a1.a;
    if (op == 3u) return a2.a;
    if (op == 4u) return a1.a * a2.a;
    if (op == 5u) return saturate(a1.a * a2.a * 2.0f);
    if (op == 6u) return saturate(a1.a * a2.a * 4.0f);
    if (op == 7u) return saturate(a1.a + a2.a);
    if (op == 8u) return saturate(a1.a + a2.a - 0.5f);
    if (op == 9u) return saturate((a1.a + a2.a - 0.5f) * 2.0f);
    if (op == 10u) return saturate(a1.a - a2.a);
    if (op == 11u) return saturate(a1.a + a2.a - a1.a * a2.a);
    if (op == 12u) return lerp(a2.a, a1.a, diff.a);
    if (op == 13u) return lerp(a2.a, a1.a, tex.a);
    if (op == 14u) return lerp(a2.a, a1.a, uTexFactor.a);
    if (op == 15u) return saturate(a1.a + a2.a * (1.0f - tex.a));
    if (op == 16u) return lerp(a2.a, a1.a, curr.a);
    if (op == 17u || op == 18u || op == 19u || op == 20u || op == 21u) return a1.a;
    if (op == 25u) return saturate(a0.a + a1.a * a2.a);
    if (op == 26u) return saturate(lerp(a2.a, a1.a, a0.a));
    return curr.a;
}

bool PassesAlphaTest(float alpha, int func, float refVal) {
    if (func == 1) return false;                 // NEVER
    if (func == 2) return alpha < refVal;        // LESS
    if (func == 3) return abs(alpha - refVal) < (0.5f / 255.0f); // EQUAL
    if (func == 4) return alpha <= refVal;       // LESSEQUAL
    if (func == 5) return alpha > refVal;        // GREATER
    if (func == 6) return abs(alpha - refVal) >= (0.5f / 255.0f); // NOTEQUAL
    if (func == 7) return alpha >= refVal;       // GREATEREQUAL
    return true;                                 // ALWAYS
}

float4 main(PSInput input) : SV_TARGET {
    float4 currentCol = input.diffuse;
    float4 tempCol = float4(0.0f, 0.0f, 0.0f, 0.0f);

    [unroll]
    for (int s = 0; s < 4; ++s) {
        uint cop = uStageColorOp[s];
        if (cop == 1u) break; // D3DTOP_DISABLE terminates stage chain per D3D9 spec
        float4 texCol = SampleStage(s, input);
        float4 ca1 = ResolveArg(uStageColorArg1[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float4 ca2 = ResolveArg(uStageColorArg2[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float4 ca0 = ResolveArg(uStageColorArg0[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float3 resRgb = EvalColorOp(cop, ca1, ca2, ca0, input.diffuse, currentCol, texCol);

        uint aop = uStageAlphaOp[s];
        float4 aa1 = ResolveArg(uStageAlphaArg1[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float4 aa2 = ResolveArg(uStageAlphaArg2[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float4 aa0 = ResolveArg(uStageAlphaArg0[s], input.diffuse, currentCol, texCol, input.specular, tempCol);
        float resA = EvalAlphaOp(aop, aa1, aa2, aa0, input.diffuse, currentCol, texCol);

        float4 res = float4(resRgb, resA);
        if ((uStageMisc[s] >> 16u) == 5u) tempCol = res;
        else currentCol = res;
    }

    if (uAlphaTest.w > 0.5f) {
        currentCol.rgb = saturate(currentCol.rgb + input.specular.rgb);
    }

    if (uAlphaTest.x > 0.5f) {
        if (!PassesAlphaTest(currentCol.a, (int)(uAlphaTest.y + 0.5f), uAlphaTest.z)) {
            discard;
        }
    }

    if (uFogAndFlags.x != 0u) {
        currentCol.rgb = lerp(uFogColor.rgb, currentCol.rgb, saturate(input.fogFactor));
    }

    return currentCol;
}
)";

std::string ExtractBlobMessage(ID3DBlob* errBlob) {
    if (!errBlob) return {};
    return std::string(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
}

} // namespace

bool D3D11FixedFunction::FFVSKey::operator==(const FFVSKey& other) const {
    return layoutHash == other.layoutHash &&
           lightingActive == other.lightingActive &&
           maxLightCount == other.maxLightCount &&
           hasPointOrSpot == other.hasPointOrSpot &&
           fogMode == other.fogMode &&
           rangeFog == other.rangeFog &&
           activeStageMask == other.activeStageMask &&
           texGenMask == other.texGenMask &&
           texTransformMask == other.texTransformMask &&
           normalizeNormals == other.normalizeNormals;
}

D3D11FixedFunction::FFVSKey D3D11FixedFunction::BuildVSKey(const VertexLayoutDesc& layout,
                                                             const FixedFunctionState& state,
                                                             bool progPsBound) {
    FFVSKey key{};
    key.layoutHash = HashLayoutDesc(layout);
    bool isTransformed = false;
    for (uint32_t i = 0; i < layout.count; ++i) {
        if (layout.elements[i].usage == VertexUsage::PositionT) {
            isTransformed = true;
            break;
        }
    }

    if (!isTransformed) {
        key.lightingActive = state.lightingEnabled ? 1u : 0u;
        if (key.lightingActive) {
            uint8_t maxCount = 0;
            uint8_t hasPosSpot = 0;
            for (uint32_t i = 0; i < kMaxLights; ++i) {
                if (state.lightEnabled[i]) {
                    maxCount = static_cast<uint8_t>(i + 1u);
                    if (state.lights[i].type != LightType::Directional) {
                        hasPosSpot = 1u;
                    }
                }
            }
            key.maxLightCount = maxCount;
            key.hasPointOrSpot = hasPosSpot;
        }

        if (state.fogEnabled) {
            const FogMode activeFog =
                (state.fogVertexMode != FogMode::None) ? state.fogVertexMode : state.fogTableMode;
            key.fogMode = static_cast<uint8_t>(activeFog);
            key.rangeFog = (key.fogMode != 0u && state.rangeFogEnabled) ? 1u : 0u;
        }
    }

    if (progPsBound) {
        key.activeStageMask = 0x0Fu;
    } else {
        for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
            if (state.stages[s].colorOp == TextureOp::Disable) {
                break;
            }
            key.activeStageMask |= static_cast<uint8_t>(1u << s);
        }
    }

    for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
        if ((key.activeStageMask & (1u << s)) == 0u) continue;
        if ((state.stages[s].texCoordIndex & 0xF0000u) != 0u && !isTransformed) {
            key.texGenMask |= static_cast<uint8_t>(1u << s);
        }
        if ((state.stages[s].texTransformFlags & 0xFFu) != 0u) {
            key.texTransformMask |= static_cast<uint8_t>(1u << s);
        }
    }

    if (!isTransformed && state.normalizeNormals && (key.lightingActive || key.texGenMask != 0u)) {
        key.normalizeNormals = 1u;
    }
    return key;
}

uint64_t D3D11FixedFunction::HashVSKey(const FFVSKey& key) {
    uint64_t h = key.layoutHash ^ 0x9E3779B97F4A7C15ull;
    const auto mixByte = [&](uint8_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    mixByte(key.lightingActive);
    mixByte(key.maxLightCount);
    mixByte(key.hasPointOrSpot);
    mixByte(key.fogMode);
    mixByte(key.rangeFog);
    mixByte(key.activeStageMask);
    mixByte(key.texGenMask);
    mixByte(key.texTransformMask);
    mixByte(key.normalizeNormals);
    return h ? h : 1ull;
}

std::string D3D11FixedFunction::BuildFixedFunctionVSHlsl(const VertexLayoutDesc& layout, const FFVSKey& key) {
    bool isTransformed = false;
    bool hasNormal = false;
    bool hasDiffuse = false;
    bool hasSpecular = false;
    bool hasTex[4]{};
    uint32_t texDims[4]{};
    VertexElementType texTypes[4]{};
    VertexElementType posType = VertexElementType::Float3;

    for (uint32_t i = 0; i < layout.count; ++i) {
        const VertexElement& e = layout.elements[i];
        if (e.usage == VertexUsage::PositionT) {
            isTransformed = true;
            posType = e.type;
        } else if (e.usage == VertexUsage::Position && e.usageIndex == 0) {
            posType = e.type;
        } else if (e.usage == VertexUsage::Normal && e.usageIndex == 0) {
            hasNormal = true;
        } else if (e.usage == VertexUsage::Color && e.usageIndex == 0) {
            hasDiffuse = true;
        } else if (e.usage == VertexUsage::Color && e.usageIndex == 1) {
            hasSpecular = true;
        } else if (e.usage == VertexUsage::TexCoord && e.usageIndex < 4) {
            hasTex[e.usageIndex] = true;
            texDims[e.usageIndex] = DimForElementType(e.type);
            texTypes[e.usageIndex] = e.type;
        }
    }

    std::string hlsl;
    hlsl.reserve(4096);
    hlsl += R"(
struct LightData {
    float4 positionRange;
    float4 directionType;
    float4 diffuse;
    float4 specular;
    float4 ambient;
    float4 attenSpot;
    float4 spotAngles;
};

cbuffer VSWorldCB : register(b0) {
    row_major float4x4 uWorld;
};

cbuffer VSPassCB : register(b1) {
    row_major float4x4 uView;
    row_major float4x4 uProj;
    row_major float4x4 uTexTransform[4];
    float4 uViewport;
    float4 uGlobalAmbient;
    float4 uMatDiffuse;
    float4 uMatAmbient;
    float4 uMatSpecular;
    float4 uMatEmissive;
    float4 uFogParams;
    uint4 uFlags;
    uint4 uMatSrc;
    uint4 uTexCoordIndex;
    uint4 uTexTransformFlags;
    uint4 uVertPresence;
    LightData uLights[8];
};

struct VSInput {
)";

    const uint32_t posDim = (std::max)(3u, DimForElementType(posType));
    hlsl += std::string("    ") + HlslTypeForElement(posType, posDim) + " pos : POSITION;\n";
    if (hasNormal) hlsl += "    float3 normal : NORMAL;\n";
    if (hasDiffuse) hlsl += "    float4 diffuse : COLOR0;\n";
    if (hasSpecular) hlsl += "    float4 specular : COLOR1;\n";
    for (uint32_t t = 0; t < 4; ++t) {
        if (hasTex[t]) {
            char buf[96]{};
            std::snprintf(buf, sizeof(buf), "    %s tex%u : TEXCOORD%u;\n",
                          HlslTypeForElement(texTypes[t], texDims[t]), t, t);
            hlsl += buf;
        }
    }

    hlsl += R"(};

struct VSOutput {
    float4 diffuse : COLOR0;
    float4 specular : COLOR1;
    float4 tex0 : TEXCOORD0;
    float4 tex1 : TEXCOORD1;
    float4 tex2 : TEXCOORD2;
    float4 tex3 : TEXCOORD3;
    float fogFactor : TEXCOORD8;
    float4 pos : SV_POSITION;
};

float4 PickMaterialColor(uint srcMode, float4 matCol, float4 vDiff, float4 vSpec) {
    if (uFlags.y != 0u) {
        if (srcMode == 1u && uVertPresence.y != 0u) return vDiff;
        if (srcMode == 2u && uVertPresence.z != 0u) return vSpec;
    }
    return matCol;
}

float3 SafeNormalize3(float3 v, float3 fallback) {
    float lenSq = dot(v, v);
    return (lenSq > 1e-12f) ? (v * rsqrt(lenSq)) : fallback;
}

float4 SelectTexCoord(int stage, float4 raw0, float4 raw1, float4 raw2, float4 raw3) {
    uint idx = uTexCoordIndex[stage] & 0x3u;
    if (idx == 0u) return raw0;
    if (idx == 1u) return raw1;
    if (idx == 2u) return raw2;
    return raw3;
}
)";

    if ((key.texGenMask | key.texTransformMask) != 0u) {
        hlsl += R"(
float4 ComputeTexCoord(int stage, float4 raw0, float4 raw1, float4 raw2, float4 raw3, float3 camPos, float3 camNormal, bool allowTexGen, bool allowTexTransform) {
    uint tci = uTexCoordIndex[stage];
    float4 coord = raw0;
    if (allowTexGen && (tci & 0xF0000u) != 0u) {
        uint mode = tci & 0xF0000u;
        if (mode == 0x10000u) coord = float4(camNormal, 1.0f);
        else if (mode == 0x20000u) coord = float4(camPos, 1.0f);
        else if (mode == 0x40000u) {
            float3 eyeDir = SafeNormalize3(camPos, float3(0.0f, 0.0f, 1.0f));
            float3 refl = reflect(eyeDir, SafeNormalize3(camNormal, float3(0.0f, 0.0f, 1.0f)));
            float m = 2.0f * sqrt(max(refl.x * refl.x + refl.y * refl.y + (refl.z + 1.0f) * (refl.z + 1.0f), 1e-12f));
            coord = float4(refl.x / m + 0.5f, -refl.y / m + 0.5f, 0.0f, 1.0f);
        } else {
            float3 eyeDir = SafeNormalize3(camPos, float3(0.0f, 0.0f, 1.0f));
            float3 refl = reflect(eyeDir, SafeNormalize3(camNormal, float3(0.0f, 0.0f, 1.0f)));
            coord = float4(refl, 1.0f);
        }
    } else {
        uint idx = tci & 0x3u;
        if (idx == 0u) coord = raw0;
        else if (idx == 1u) coord = raw1;
        else if (idx == 2u) coord = raw2;
        else coord = raw3;
    }
    if (allowTexTransform) {
        uint ttf = uTexTransformFlags[stage];
        if ((ttf & 0xFFu) != 0u) {
            coord = mul(coord, uTexTransform[stage]);
        }
        if ((ttf & 256u) != 0u) {
            if ((ttf & 0xFFu) == 3u && abs(coord.z) > 1e-6f) coord.xy /= coord.z;
            else if ((ttf & 0xFFu) == 4u && abs(coord.w) > 1e-6f) coord.xyz /= coord.w;
        }
    }
    return coord;
}
)";
    }

    hlsl += "\nVSOutput main(VSInput input) {\n    VSOutput output;\n";

    if (isTransformed) {
        hlsl += "    float4 inPos = " + std::string(posDim == 4 ? "input.pos;" : "float4(input.pos.xyz, 1.0f);") + "\n";
        hlsl += R"(
    float invW = (abs(inPos.w) > 1e-6f) ? (1.0f / inPos.w) : 1.0f;
    float ndcX = ((inPos.x + 0.5f - uViewport.x) / max(uViewport.z, 1.0f)) * 2.0f - 1.0f;
    float ndcY = 1.0f - ((inPos.y + 0.5f - uViewport.y) / max(uViewport.w, 1.0f)) * 2.0f;
    output.pos = float4(ndcX * invW, ndcY * invW, clamp(inPos.z, 0.0f, 1.0f) * invW, invW);
)";
    } else {
        hlsl += R"(
    float4 worldPos = mul(float4(input.pos.xyz, 1.0f), uWorld);
    float4 viewPos = mul(worldPos, uView);
    output.pos = mul(viewPos, uProj);
    output.pos.x += output.pos.w / max(uViewport.z, 1.0f);
    output.pos.y -= output.pos.w / max(uViewport.w, 1.0f);
)";
    }

    const bool needWorldNormal = !isTransformed && hasNormal && (key.lightingActive != 0u || key.texGenMask != 0u);
    if (needWorldNormal) {
        hlsl += "    float3 worldNormal = mul(float4(input.normal, 0.0f), uWorld).xyz;\n";
        if (key.normalizeNormals) {
            hlsl += "    worldNormal = SafeNormalize3(worldNormal, float3(0.0f, 1.0f, 0.0f));\n";
        }
    }
    if (key.texGenMask != 0u) {
        if (needWorldNormal) {
            hlsl += "    float3 camNormal = SafeNormalize3(mul(float4(worldNormal, 0.0f), uView).xyz, float3(0.0f, 0.0f, 1.0f));\n";
        } else {
            hlsl += "    float3 camNormal = float3(0.0f, 0.0f, 1.0f);\n";
        }
        hlsl += isTransformed
            ? "    float3 camPos = float3(0.0f, 0.0f, 0.0f);\n"
            : "    float3 camPos = viewPos.xyz;\n";
    } else {
        hlsl += "    float3 camNormal = float3(0.0f, 0.0f, 1.0f);\n";
        hlsl += "    float3 camPos = float3(0.0f, 0.0f, 0.0f);\n";
    }

    hlsl += hasDiffuse
        ? "    float4 vDiff = input.diffuse;\n"
        : "    float4 vDiff = float4(1.0f, 1.0f, 1.0f, 1.0f);\n";
    hlsl += hasSpecular
        ? "    float4 vSpec = input.specular;\n"
        : "    float4 vSpec = float4(0.0f, 0.0f, 0.0f, 1.0f);\n";

    if (isTransformed || key.lightingActive == 0u) {
        hlsl += "    output.diffuse = vDiff;\n";
        hlsl += "    output.specular = vSpec;\n";
    } else {
        hlsl += R"(
    float4 mDiff = PickMaterialColor(uMatSrc.x, uMatDiffuse, vDiff, vSpec);
    float4 mSpec = PickMaterialColor(uMatSrc.y, uMatSpecular, vDiff, vSpec);
    float4 mAmb  = PickMaterialColor(uMatSrc.z, uMatAmbient, vDiff, vSpec);
    float4 mEmis = PickMaterialColor(uMatSrc.w, uMatEmissive, vDiff, vSpec);

    float3 totalDiff = mEmis.rgb + mAmb.rgb * uGlobalAmbient.rgb;
    float3 totalSpec = float3(0.0f, 0.0f, 0.0f);
)";
        if (key.maxLightCount > 0u) {
            if (hasNormal) {
                hlsl += key.normalizeNormals
                    ? "    float3 litNormal = worldNormal;\n"
                    : "    float3 litNormal = SafeNormalize3(worldNormal, float3(0.0f, 1.0f, 0.0f));\n";
            }
            char loopHdr[128]{};
            std::snprintf(loopHdr, sizeof(loopHdr),
                          "    %s\n    for (int i = 0; i < %u; ++i) {\n        if (uLights[i].spotAngles.z < 0.5f) continue;\n",
                          (key.maxLightCount <= 2u) ? "[unroll]" : "[loop]",
                          static_cast<unsigned>(key.maxLightCount));
            hlsl += loopHdr;
            if (key.hasPointOrSpot != 0u) {
                hlsl += R"(        int ltype = (int)(uLights[i].directionType.w + 0.5f);
        float3 lvec = -uLights[i].directionType.xyz;
        float att = 1.0f;
        float spot = 1.0f;
        if (ltype != 3) {
            float3 toL = uLights[i].positionRange.xyz - worldPos.xyz;
            float dist = length(toL);
            if (dist > uLights[i].positionRange.w && uLights[i].positionRange.w > 0.0f) continue;
            lvec = (dist > 1e-6f) ? (toL / dist) : float3(0.0f, 1.0f, 0.0f);
            float denom = uLights[i].attenSpot.x + uLights[i].attenSpot.y * dist + uLights[i].attenSpot.z * dist * dist;
            att = (denom > 1e-6f) ? (1.0f / denom) : 1.0f;
            if (ltype == 2) {
                float rho = dot(-lvec, SafeNormalize3(uLights[i].directionType.xyz, float3(0.0f, -1.0f, 0.0f)));
                float cosHalfTheta = uLights[i].spotAngles.x;
                float cosHalfPhi = uLights[i].spotAngles.y;
                if (rho <= cosHalfPhi) spot = 0.0f;
                else if (rho < cosHalfTheta) {
                    spot = pow(saturate((rho - cosHalfPhi) / max(cosHalfTheta - cosHalfPhi, 1e-5f)), uLights[i].attenSpot.w);
                }
            }
        }
)";
            } else {
                hlsl += "        float3 lvec = -uLights[i].directionType.xyz;\n";
                hlsl += "        float att = 1.0f;\n";
                hlsl += "        float spot = 1.0f;\n";
            }
            if (hasNormal) {
                hlsl += "        float ndotl = max(dot(litNormal, lvec), 0.0f);\n";
                hlsl += "        totalDiff += att * spot * (mAmb.rgb * uLights[i].ambient.rgb + ndotl * mDiff.rgb * uLights[i].diffuse.rgb);\n";
            } else {
                hlsl += "        totalDiff += att * spot * (mAmb.rgb * uLights[i].ambient.rgb);\n";
            }
            hlsl += "    }\n";
        }
        hlsl += "    output.diffuse = float4(saturate(totalDiff), mDiff.a);\n";
        hlsl += "    output.specular = float4(saturate(totalSpec), mSpec.a);\n";
    }

    if (key.activeStageMask != 0u) {
        for (uint32_t t = 0; t < 4; ++t) {
            char buf[160]{};
            if (!hasTex[t]) {
                std::snprintf(buf, sizeof(buf), "    float4 rawTex%u = float4(0.0f, 0.0f, 1.0f, 1.0f);\n", t);
            } else if (texDims[t] == 1) {
                std::snprintf(buf, sizeof(buf), "    float4 rawTex%u = float4(input.tex%u, 0.0f, 1.0f, 1.0f);\n", t, t);
            } else if (texDims[t] == 2) {
                std::snprintf(buf, sizeof(buf), "    float4 rawTex%u = float4(input.tex%u, 1.0f, 1.0f);\n", t, t);
            } else if (texDims[t] == 3) {
                std::snprintf(buf, sizeof(buf), "    float4 rawTex%u = float4(input.tex%u, 1.0f);\n", t, t);
            } else {
                std::snprintf(buf, sizeof(buf), "    float4 rawTex%u = input.tex%u;\n", t, t);
            }
            hlsl += buf;
        }
    }

    for (uint32_t t = 0; t < 4; ++t) {
        char buf[192]{};
        if ((key.activeStageMask & (1u << t)) == 0u) {
            std::snprintf(buf, sizeof(buf), "    output.tex%u = float4(0.0f, 0.0f, 1.0f, 1.0f);\n", t);
        } else {
            const bool allowGen = (key.texGenMask & (1u << t)) != 0u;
            const bool allowXform = (key.texTransformMask & (1u << t)) != 0u;
            if (!allowGen && !allowXform) {
                std::snprintf(buf, sizeof(buf), "    output.tex%u = SelectTexCoord(%u, rawTex0, rawTex1, rawTex2, rawTex3);\n", t, t);
            } else {
                std::snprintf(buf, sizeof(buf),
                              "    output.tex%u = ComputeTexCoord(%u, rawTex0, rawTex1, rawTex2, rawTex3, camPos, camNormal, %s, %s);\n",
                              t, t, allowGen ? "true" : "false", allowXform ? "true" : "false");
            }
        }
        hlsl += buf;
    }

    if (isTransformed || key.fogMode == 0u) {
        hlsl += "    output.fogFactor = vSpec.a;\n";
    } else {
        hlsl += key.rangeFog
            ? "    float fogDist = length(viewPos.xyz);\n"
            : "    float fogDist = abs(viewPos.z);\n";
        if (key.fogMode == 3u) {
            hlsl += "    output.fogFactor = saturate((uFogParams.z - fogDist) / max(uFogParams.z - uFogParams.y, 1e-5f));\n";
        } else if (key.fogMode == 2u) {
            hlsl += "    float kFog = fogDist * uFogParams.w;\n";
            hlsl += "    output.fogFactor = saturate(exp(-(kFog * kFog)));\n";
        } else {
            hlsl += "    output.fogFactor = saturate(exp(-(fogDist * uFogParams.w)));\n";
        }
    }

    hlsl += "    return output;\n}\n";
    return hlsl;
}

bool D3D11FixedFunction::Init(ID3D11Device* device, std::string* outError,
                              RendererPerfCounters* perfCounters,
                              bool supportsCbOffsetting) {
    static_assert(sizeof(VSWorldConstantData) % 16 == 0, "VSWorldConstantData alignment");
    static_assert(sizeof(VSPassConstantData) % 16 == 0, "VSPassConstantData alignment");
    static_assert(sizeof(PSConstantData) % 16 == 0, "PSConstantData alignment");
    Shutdown();
    if (!device) return false;
    device_ = device;
    perfCounters_ = perfCounters;
    supportsCbOffsetting_ = supportsCbOffsetting;

    D3D11_BUFFER_DESC worldBd{};
    worldBd.ByteWidth = sizeof(VSWorldConstantData);
    worldBd.Usage = D3D11_USAGE_DYNAMIC;
    worldBd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    worldBd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&worldBd, nullptr, &vsWorldCBuffer_))) {
        if (outError) *outError = "Failed creating VS world constant buffer";
        return false;
    }

    if (supportsCbOffsetting_) {
        D3D11_BUFFER_DESC ringBd{};
        ringBd.ByteWidth = kVsWorldRingBytes;
        ringBd.Usage = D3D11_USAGE_DYNAMIC;
        ringBd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ringBd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&ringBd, nullptr, &vsWorldRingCBuffer_))) {
            vsWorldRingCBuffer_.Reset();
            supportsCbOffsetting_ = false;
        }
    }

    D3D11_BUFFER_DESC passBd{};
    passBd.ByteWidth = sizeof(VSPassConstantData);
    passBd.Usage = D3D11_USAGE_DYNAMIC;
    passBd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    passBd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    for (uint32_t i = 0; i < kPassCbPoolSize; ++i) {
        if (FAILED(device_->CreateBuffer(&passBd, nullptr, &passCbPool_[i].buffer))) {
            if (outError) *outError = "Failed creating VS pass constant buffer";
            return false;
        }
        passCbPool_[i].valid = false;
        passCbPool_[i].lastUsedSeq = 0;
    }
    activeVsPassBuffer_ = passCbPool_[0].buffer.Get();
    passCbUseSeq_ = 0;

    D3D11_BUFFER_DESC psBd{};
    psBd.ByteWidth = sizeof(PSConstantData);
    psBd.Usage = D3D11_USAGE_DYNAMIC;
    psBd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    psBd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&psBd, nullptr, &psCBuffer_))) {
        if (outError) *outError = "Failed creating PS constant buffer";
        return false;
    }

    if (!CompileUberPS(outError)) {
        return false;
    }
    return true;
}

void D3D11FixedFunction::Shutdown() {
    FlushDiskCache();
    vsCache_.clear();
    psCache_.clear();
    uberPS_ = {};
    vsWorldCBuffer_.Reset();
    vsWorldRingCBuffer_.Reset();
    vsWorldRingOffset_ = 0;
    activeVsWorldFirstConst_ = 0;
    activeVsWorldNumConsts_ = 0;
    supportsCbOffsetting_ = false;
    for (auto& slot : passCbPool_) {
        slot.buffer.Reset();
        std::memset(&slot.data, 0, sizeof(slot.data));
        slot.bytes = 0;
        slot.hash = 0;
        slot.lastUsedSeq = 0;
        slot.valid = false;
    }
    activeVsPassBuffer_ = nullptr;
    passCbUseSeq_ = 0;
    psCBuffer_.Reset();
    device_.Reset();
    perfCounters_ = nullptr;
    lastVsLayout_ = {};
    lastVsKey_ = {};
    lastVsLookupPtr_ = nullptr;
    hasLastVsLookup_ = false;
    lastVsLookupPassVersion_ = 0;
    lastVsLookupProgPs_ = false;
    lastPsKey_ = {};
    lastPsLookupPtr_ = nullptr;
    hasLastPsLookup_ = false;
    lastPsLookupVersion_ = 0;
    lastPsLookupTexMask_ = 0;
    for (auto& slot : psLookupCache_) slot = {};
    psLookupCacheNext_ = 0;
    lastPsUsedUber_ = false;
    lastPsTexFactorArgb_ = 0;
    lastPsFogColorArgb_ = 0;
    lastPsAlphaRef_ = 0;
    std::memset(&lastUploadedVsWorld_, 0, sizeof(lastUploadedVsWorld_));
    std::memset(&stagedVsPass_, 0, sizeof(stagedVsPass_));
    std::memset(&lastUploadedPs_, 0, sizeof(lastUploadedPs_));
    std::memset(cachedLights_, 0, sizeof(cachedLights_));
    std::memset(cachedLightEnabled_, 0, sizeof(cachedLightEnabled_));
    lastVsViewport_ = {};
    lastVsFlagsMask_ = 0;
    lastVsWorldVersion_ = 0;
    lastVsPassVersion_ = 0;
    lastPsVersion_ = 0;
    lastPsBoundTexMask_ = 0;
    hasLastVsWorld_ = false;
    hasLastVsPass_ = false;
    hasLastPs_ = false;
}

namespace {

struct DiskShaderKey {
    uint64_t hlslHash = 0;
    uint64_t metaHash = 0;
    uint32_t hlslLength = 0;
    uint32_t compilerVersion = D3D_COMPILER_VERSION;

    bool operator==(const DiskShaderKey& rhs) const noexcept {
        return hlslHash == rhs.hlslHash && metaHash == rhs.metaHash &&
               hlslLength == rhs.hlslLength && compilerVersion == rhs.compilerVersion;
    }
};

struct DiskShaderKeyHash {
    size_t operator()(const DiskShaderKey& k) const noexcept {
        return static_cast<size_t>(k.hlslHash ^ (k.metaHash * 0x9E3779B97F4A7C15ull) ^ k.hlslLength);
    }
};

uint64_t Fnv1a64(const void* data, size_t len, uint64_t seed = 14695981039346656037ull) {
    uint64_t h = seed;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h ? h : 1ull;
}

uint32_t CrcFold32(const void* data, size_t len) {
    const uint64_t h = Fnv1a64(data, len);
    return static_cast<uint32_t>((h >> 32u) ^ (h & 0xFFFFFFFFull));
}

struct ShaderDiskCacheState {
    std::mutex mutex;
    std::wstring customPath;
    bool loaded = false;
    bool dirty = false;
    std::unordered_map<DiskShaderKey, std::vector<uint8_t>, DiskShaderKeyHash> entries;
    std::atomic<uint64_t> hits{0};
    std::atomic<uint64_t> misses{0};
};

ShaderDiskCacheState& GetShaderDiskCache() {
    static ShaderDiskCacheState s_cache;
    return s_cache;
}

std::filesystem::path ResolveShaderCachePath(const ShaderDiskCacheState& state) {
    if (!state.customPath.empty()) {
        return std::filesystem::path(state.customPath);
    }
    wchar_t exe[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return std::filesystem::path(L"Synaptix") / L"Cache" / L"ShaderCache_v1.bin";
    }
    return std::filesystem::path(exe).parent_path() / L"Synaptix" / L"Cache" / L"ShaderCache_v1.bin";
}

constexpr uint32_t kShaderCacheMagic = 0x43535853u; // 'SXSC'
constexpr uint32_t kShaderCacheFormatVersion = 2u;

struct DiskCacheFileHeader {
    uint32_t magic = kShaderCacheMagic;
    uint32_t version = kShaderCacheFormatVersion;
    uint32_t compilerVersion = D3D_COMPILER_VERSION;
    uint32_t entryCount = 0;
};

struct DiskCacheEntryHeader {
    uint64_t hlslHash = 0;
    uint64_t metaHash = 0;
    uint32_t hlslLength = 0;
    uint32_t dxbcSize = 0;
    uint32_t dxbcChecksum = 0;
    uint32_t reserved = 0;
};

bool LoadDiskCacheLocked(ShaderDiskCacheState& state) {
    state.loaded = true;
    const std::filesystem::path path = ResolveShaderCachePath(state);
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;

    DiskCacheFileHeader hdr{};
    if (!in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr))) return false;
    if (hdr.magic != kShaderCacheMagic ||
        hdr.version != kShaderCacheFormatVersion ||
        hdr.compilerVersion != D3D_COMPILER_VERSION ||
        hdr.entryCount > 16384u) {
        return false;
    }

    for (uint32_t i = 0; i < hdr.entryCount; ++i) {
        DiskCacheEntryHeader eh{};
        if (!in.read(reinterpret_cast<char*>(&eh), sizeof(eh))) break;
        if (eh.dxbcSize == 0 || eh.dxbcSize > 4u * 1024u * 1024u) break;
        std::vector<uint8_t> dxbc(eh.dxbcSize);
        if (!in.read(reinterpret_cast<char*>(dxbc.data()), eh.dxbcSize)) break;
        if (CrcFold32(dxbc.data(), dxbc.size()) != eh.dxbcChecksum) continue;
        DiskShaderKey key{eh.hlslHash, eh.metaHash, eh.hlslLength, hdr.compilerVersion};
        state.entries.emplace(key, std::move(dxbc));
    }
    return true;
}

bool FlushDiskCacheLocked(ShaderDiskCacheState& state) {
    if (!state.dirty) return true;
    const std::filesystem::path path = ResolveShaderCachePath(state);
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    const std::filesystem::path tmpPath = path.wstring() + L".tmp";
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;

        DiskCacheFileHeader hdr{};
        hdr.entryCount = static_cast<uint32_t>((std::min<size_t>)(state.entries.size(), 16384u));
        out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        uint32_t written = 0;
        for (const auto& kv : state.entries) {
            if (written >= hdr.entryCount) break;
            if (kv.second.empty() || kv.second.size() > 4u * 1024u * 1024u) continue;
            DiskCacheEntryHeader eh{};
            eh.hlslHash = kv.first.hlslHash;
            eh.metaHash = kv.first.metaHash;
            eh.hlslLength = kv.first.hlslLength;
            eh.dxbcSize = static_cast<uint32_t>(kv.second.size());
            eh.dxbcChecksum = CrcFold32(kv.second.data(), kv.second.size());
            out.write(reinterpret_cast<const char*>(&eh), sizeof(eh));
            out.write(reinterpret_cast<const char*>(kv.second.data()), static_cast<std::streamsize>(kv.second.size()));
            ++written;
        }
        out.flush();
        if (!out.good()) return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    state.dirty = false;
    return true;
}

DiskShaderKey MakeDiskShaderKey(const char* source, size_t length, const char* entryPoint, const char* target) {
    uint64_t mh = Fnv1a64(entryPoint, std::strlen(entryPoint));
    mh = Fnv1a64("|", 1, mh);
    mh = Fnv1a64(target, std::strlen(target), mh);
    return DiskShaderKey{
        Fnv1a64(source, length),
        mh,
        static_cast<uint32_t>(length),
        D3D_COMPILER_VERSION
    };
}

} // namespace

void D3D11FixedFunction::SetDiskCachePath(const wchar_t* filePath) {
    auto& cache = GetShaderDiskCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.customPath = filePath ? filePath : L"";
    cache.loaded = false;
    cache.dirty = false;
    cache.entries.clear();
}

bool D3D11FixedFunction::LoadDiskCache() {
    auto& cache = GetShaderDiskCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    return LoadDiskCacheLocked(cache);
}

bool D3D11FixedFunction::FlushDiskCache() {
    auto& cache = GetShaderDiskCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    return FlushDiskCacheLocked(cache);
}

void D3D11FixedFunction::ClearDiskCacheMemory() {
    auto& cache = GetShaderDiskCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.entries.clear();
    cache.loaded = false;
    cache.dirty = false;
    cache.hits.store(0, std::memory_order_relaxed);
    cache.misses.store(0, std::memory_order_relaxed);
}

size_t D3D11FixedFunction::DiskCacheEntryCount() {
    auto& cache = GetShaderDiskCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    return cache.entries.size();
}

uint64_t D3D11FixedFunction::DiskCacheHits() {
    return GetShaderDiskCache().hits.load(std::memory_order_relaxed);
}

uint64_t D3D11FixedFunction::DiskCacheMisses() {
    return GetShaderDiskCache().misses.load(std::memory_order_relaxed);
}

bool D3D11FixedFunction::CompileHlsl(const char* source,
                                     size_t length,
                                     const char* sourceName,
                                     const char* entryPoint,
                                     const char* target,
                                     ID3DBlob** outBytecode,
                                     std::string* outError) {
    if (!source || length == 0 || !entryPoint || !target || !outBytecode) return false;
    *outBytecode = nullptr;

    const DiskShaderKey key = MakeDiskShaderKey(source, length, entryPoint, target);
    {
        auto& cache = GetShaderDiskCache();
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (!cache.loaded) {
            LoadDiskCacheLocked(cache);
        }
        auto it = cache.entries.find(key);
        if (it != cache.entries.end() && !it->second.empty()) {
            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            if (SUCCEEDED(D3DCreateBlob(it->second.size(), &blob)) && blob) {
                std::memcpy(blob->GetBufferPointer(), it->second.data(), it->second.size());
                *outBytecode = blob.Detach();
                cache.hits.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
        }
    }

    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errs;
    const HRESULT hr = D3DCompile(
        source,
        length,
        sourceName,
        nullptr,
        nullptr,
        entryPoint,
        target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        &code,
        &errs);
    if (FAILED(hr) || !code) {
        if (outError) *outError = ExtractBlobMessage(errs.Get());
        return false;
    }

    {
        auto& cache = GetShaderDiskCache();
        std::lock_guard<std::mutex> lock(cache.mutex);
        cache.misses.fetch_add(1, std::memory_order_relaxed);
        if (cache.entries.size() < 4096u) {
            const uint8_t* ptr = static_cast<const uint8_t*>(code->GetBufferPointer());
            std::vector<uint8_t> bytes(ptr, ptr + code->GetBufferSize());
            cache.entries.emplace(key, std::move(bytes));
            cache.dirty = true;
            FlushDiskCacheLocked(cache);
        }
    }

    *outBytecode = code.Detach();
    return true;
}

void D3D11FixedFunction::PrewarmCommonPermutations() {
    if (!device_) return;

    // 1. Common 2D/UI & 3D character/world vertex layouts
    VertexLayoutDesc uiLayout{};
    uiLayout.count = 3;
    uiLayout.elements[0] = {0, 0, VertexElementType::Float4, VertexUsage::PositionT, 0};
    uiLayout.elements[1] = {0, 16, VertexElementType::ColorBgra8, VertexUsage::Color, 0};
    uiLayout.elements[2] = {0, 20, VertexElementType::Float2, VertexUsage::TexCoord, 0};

    VertexLayoutDesc worldLayout{};
    worldLayout.count = 4;
    worldLayout.elements[0] = {0, 0, VertexElementType::Float3, VertexUsage::Position, 0};
    worldLayout.elements[1] = {0, 12, VertexElementType::Float3, VertexUsage::Normal, 0};
    worldLayout.elements[2] = {0, 24, VertexElementType::ColorBgra8, VertexUsage::Color, 0};
    worldLayout.elements[3] = {0, 28, VertexElementType::Float2, VertexUsage::TexCoord, 0};

    FixedFunctionState ffUi{};
    ffUi.lightingEnabled = false;
    ffUi.fogEnabled = false;
    ffUi.stages[0].colorOp = TextureOp::Modulate;
    ffUi.stages[0].colorArg1 = 2;
    ffUi.stages[0].colorArg2 = 0;
    ffUi.stages[0].alphaOp = TextureOp::Modulate;
    ffUi.stages[0].alphaArg1 = 2;
    ffUi.stages[0].alphaArg2 = 0;

    FixedFunctionState ffWorld{};
    ffWorld.lightingEnabled = true;
    ffWorld.fogEnabled = false;
    ffWorld.stages[0] = ffUi.stages[0];

    FixedFunctionState ffWorldFog = ffWorld;
    ffWorldFog.fogEnabled = true;
    ffWorldFog.fogVertexMode = FogMode::Linear;

    GetOrCreateVS(uiLayout, ffUi, false, nullptr);
    GetOrCreateVS(uiLayout, ffUi, true, nullptr);
    GetOrCreateVS(worldLayout, ffWorld, false, nullptr);
    GetOrCreateVS(worldLayout, ffWorld, true, nullptr);
    GetOrCreateVS(worldLayout, ffWorldFog, false, nullptr);
    GetOrCreateVS(worldLayout, ffWorldFog, true, nullptr);

    // 2. Common pixel shader permutations (UI/World modulate, alpha-test, fog, diffuse-only)
    GetOrCreatePS(ffUi, 1u);
    GetOrCreatePS(ffUi, 0u);
    FixedFunctionState ffAlphaTest = ffUi;
    ffAlphaTest.alphaTestEnabled = true;
    ffAlphaTest.alphaFunc = CompareFunc::GreaterEqual;
    GetOrCreatePS(ffAlphaTest, 1u);
    GetOrCreatePS(ffWorldFog, 1u);

    FlushDiskCache();
}

bool D3D11FixedFunction::CompileUberPS(std::string* outError) {
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    std::string errMsg;
    if (!CompileHlsl(kFixedFunctionPixelShaderHlsl, std::strlen(kFixedFunctionPixelShaderHlsl), "FFUberPS", "main", "ps_4_0", &code, &errMsg)) {
        if (outError) *outError = "FF PS compile failed: " + errMsg;
        return false;
    }
    ++shaderCompileCount_;
    if (FAILED(device_->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &uberPS_.shader))) {
        if (outError) *outError = "CreatePixelShader failed";
        return false;
    }
    uberPS_.isUber = true;
    uberPS_.readsTexFactor = true;
    uberPS_.readsAlphaRef = true;
    uberPS_.readsFogColor = true;
    return true;
}

bool D3D11FixedFunction::FixedFunctionPSKey::operator==(const FixedFunctionPSKey& other) const {
    if (activeStageCount != other.activeStageCount ||
        specularEnable != other.specularEnable ||
        alphaTestEnable != other.alphaTestEnable ||
        alphaFunc != other.alphaFunc ||
        fogEnable != other.fogEnable) {
        return false;
    }
    for (uint8_t s = 0; s < activeStageCount; ++s) {
        const FixedFunctionStagePSKey& a = stages[s];
        const FixedFunctionStagePSKey& b = other.stages[s];
        if (a.colorOp != b.colorOp || a.alphaOp != b.alphaOp ||
            a.colorArg1 != b.colorArg1 || a.colorArg2 != b.colorArg2 || a.colorArg0 != b.colorArg0 ||
            a.alphaArg1 != b.alphaArg1 || a.alphaArg2 != b.alphaArg2 || a.alphaArg0 != b.alphaArg0 ||
            a.texBound != b.texBound || a.writeTemp != b.writeTemp) {
            return false;
        }
    }
    return true;
}

D3D11FixedFunction::FixedFunctionPSKey D3D11FixedFunction::BuildPSKey(const FixedFunctionState& state,
                                                                      uint32_t boundTextureMask) {
    FixedFunctionPSKey key{};
    for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
        const TextureStageStateDesc& st = state.stages[s];
        if (st.colorOp == TextureOp::Disable) {
            break;
        }
        FixedFunctionStagePSKey& out = key.stages[s];
        out.colorOp = static_cast<uint8_t>(st.colorOp);
        out.alphaOp = static_cast<uint8_t>(st.alphaOp);
        out.colorArg1 = static_cast<uint8_t>(st.colorArg1 & 0xFFu);
        out.colorArg2 = static_cast<uint8_t>(st.colorArg2 & 0xFFu);
        out.colorArg0 = static_cast<uint8_t>(st.colorArg0 & 0xFFu);
        out.alphaArg1 = static_cast<uint8_t>(st.alphaArg1 & 0xFFu);
        out.alphaArg2 = static_cast<uint8_t>(st.alphaArg2 & 0xFFu);
        out.alphaArg0 = static_cast<uint8_t>(st.alphaArg0 & 0xFFu);
        out.texBound = ((boundTextureMask & (1u << s)) != 0u) ? 1u : 0u;
        out.writeTemp = (st.resultArg == 5u) ? 1u : 0u;
        key.activeStageCount = static_cast<uint8_t>(s + 1u);
    }
    key.specularEnable = state.specularEnabled ? 1u : 0u;
    key.alphaTestEnable = state.alphaTestEnabled ? 1u : 0u;
    key.alphaFunc = state.alphaTestEnabled ? static_cast<uint8_t>(state.alphaFunc) : 0u;
    key.fogEnable = state.fogEnabled ? 1u : 0u;
    return key;
}

uint64_t D3D11FixedFunction::HashPSKey(const FixedFunctionPSKey& key) {
    uint64_t h = 14695981039346656037ull;
    const auto mixByte = [&](uint8_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    mixByte(key.activeStageCount);
    mixByte(key.specularEnable);
    mixByte(key.alphaTestEnable);
    mixByte(key.alphaFunc);
    mixByte(key.fogEnable);
    for (uint8_t s = 0; s < key.activeStageCount; ++s) {
        const FixedFunctionStagePSKey& st = key.stages[s];
        mixByte(st.colorOp);
        mixByte(st.alphaOp);
        mixByte(st.colorArg1);
        mixByte(st.colorArg2);
        mixByte(st.colorArg0);
        mixByte(st.alphaArg1);
        mixByte(st.alphaArg2);
        mixByte(st.alphaArg0);
        mixByte(st.texBound);
        mixByte(st.writeTemp);
    }
    return h ? h : 1ull;
}

std::string D3D11FixedFunction::BuildPSHlsl(const FixedFunctionPSKey& key,
                                            bool& outReadsTexFactor,
                                            bool& outReadsAlphaRef,
                                            bool& outReadsFogColor) {
    outReadsTexFactor = false;
    outReadsAlphaRef = false;
    outReadsFogColor = false;

    bool stageSampled[kMaxTextureStages]{};
    auto argReadsTex = [](uint8_t rawArg) -> bool { return (rawArg & 0x0Fu) == 2u; };
    auto opReadsArg1 = [](uint8_t op, bool isColor) -> bool {
        if (op == 1u) return false;
        if (op == 3u) return false;
        if (op >= 2u && op <= 26u) return true;
        return isColor; // EvalColorOp default multiplies a1 * a2
    };
    auto opReadsArg2 = [](uint8_t op, bool isColor) -> bool {
        if (op == 1u || op == 2u) return false;
        if (op >= 3u && op <= 26u) return true;
        return isColor;
    };
    auto opReadsArg0 = [](uint8_t op) -> bool { return op == 25u || op == 26u; };

    for (uint8_t s = 0; s < key.activeStageCount; ++s) {
        const FixedFunctionStagePSKey& st = key.stages[s];
        if (!st.texBound) continue;
        const bool needTex =
            st.colorOp == 13u || st.alphaOp == 13u ||
            st.colorOp == 15u || st.alphaOp == 15u ||
            (opReadsArg1(st.colorOp, true) && argReadsTex(st.colorArg1)) ||
            (opReadsArg2(st.colorOp, true) && argReadsTex(st.colorArg2)) ||
            (opReadsArg0(st.colorOp) && argReadsTex(st.colorArg0)) ||
            (opReadsArg1(st.alphaOp, false) && argReadsTex(st.alphaArg1)) ||
            (opReadsArg2(st.alphaOp, false) && argReadsTex(st.alphaArg2)) ||
            (opReadsArg0(st.alphaOp) && argReadsTex(st.alphaArg0));
        stageSampled[s] = needTex;
    }

    std::string hlsl;
    hlsl.reserve(2048);
    for (uint8_t s = 0; s < key.activeStageCount; ++s) {
        if (stageSampled[s]) {
            char buf[96]{};
            std::snprintf(buf, sizeof(buf),
                          "Texture2D uTex%u : register(t%u);\nSamplerState uSamp%u : register(s%u);\n",
                          s, s, s, s);
            hlsl += buf;
        }
    }
    hlsl += R"(
cbuffer PSConstants : register(b0) {
    uint4 uStageColorOp;
    uint4 uStageColorArg1;
    uint4 uStageColorArg2;
    uint4 uStageColorArg0;
    uint4 uStageAlphaOp;
    uint4 uStageAlphaArg1;
    uint4 uStageAlphaArg2;
    uint4 uStageAlphaArg0;
    uint4 uStageMisc;
    float4 uTexFactor;
    float4 uFogColor;
    float4 uAlphaTest;
    uint4 uFogAndFlags;
};

struct PSInput {
    float4 diffuse : COLOR0;
    float4 specular : COLOR1;
    float4 tex0 : TEXCOORD0;
    float4 tex1 : TEXCOORD1;
    float4 tex2 : TEXCOORD2;
    float4 tex3 : TEXCOORD3;
    float fogFactor : TEXCOORD8;
    float4 pos : SV_POSITION;
};

float4 main(PSInput input) : SV_TARGET {
    float4 currentCol = input.diffuse;
    float4 tempCol = float4(0.0f, 0.0f, 0.0f, 0.0f);
)";

    auto evalArg = [&](uint8_t rawArg, const std::string& texVar) -> std::string {
        const uint8_t sel = rawArg & 0x0Fu;
        std::string v = "currentCol";
        if (sel == 0u) v = "input.diffuse";
        else if (sel == 1u) v = "currentCol";
        else if (sel == 2u) v = texVar;
        else if (sel == 3u) {
            v = "uTexFactor";
            outReadsTexFactor = true;
        } else if (sel == 4u) v = "input.specular";
        else if (sel == 5u) v = "tempCol";
        if ((rawArg & 0x10u) != 0u) v = "(1.0f - " + v + ")";
        if ((rawArg & 0x20u) != 0u) v = "(" + v + ").aaaa";
        return v;
    };

    auto emitColorExpr = [&](uint8_t s, const FixedFunctionStagePSKey& st, const std::string& texVar) -> std::string {
        const std::string a1 = opReadsArg1(st.colorOp, true) ? evalArg(st.colorArg1, texVar) : "";
        const std::string a2 = opReadsArg2(st.colorOp, true) ? evalArg(st.colorArg2, texVar) : "";
        const std::string a0 = opReadsArg0(st.colorOp) ? evalArg(st.colorArg0, texVar) : "";
        switch (st.colorOp) {
        case 2u: return a1 + ".rgb";
        case 3u: return a2 + ".rgb";
        case 4u: return a1 + ".rgb * " + a2 + ".rgb";
        case 5u: return "saturate(" + a1 + ".rgb * " + a2 + ".rgb * 2.0f)";
        case 6u: return "saturate(" + a1 + ".rgb * " + a2 + ".rgb * 4.0f)";
        case 7u: return "saturate(" + a1 + ".rgb + " + a2 + ".rgb)";
        case 8u: return "saturate(" + a1 + ".rgb + " + a2 + ".rgb - 0.5f)";
        case 9u: return "saturate((" + a1 + ".rgb + " + a2 + ".rgb - 0.5f) * 2.0f)";
        case 10u: return "saturate(" + a1 + ".rgb - " + a2 + ".rgb)";
        case 11u: return "saturate(" + a1 + ".rgb + " + a2 + ".rgb - " + a1 + ".rgb * " + a2 + ".rgb)";
        case 12u: return "lerp(" + a2 + ".rgb, " + a1 + ".rgb, input.diffuse.a)";
        case 13u: return "lerp(" + a2 + ".rgb, " + a1 + ".rgb, " + texVar + ".a)";
        case 14u:
            outReadsTexFactor = true;
            return "lerp(" + a2 + ".rgb, " + a1 + ".rgb, uTexFactor.a)";
        case 15u: return "saturate(" + a1 + ".rgb + " + a2 + ".rgb * (1.0f - " + texVar + ".a))";
        case 16u: return "lerp(" + a2 + ".rgb, " + a1 + ".rgb, currentCol.a)";
        case 17u: return a1 + ".rgb";
        case 18u: return "saturate(" + a1 + ".rgb + " + a1 + ".a * " + a2 + ".rgb)";
        case 19u: return "saturate(" + a1 + ".rgb * " + a2 + ".rgb + " + a1 + ".a)";
        case 20u: return "saturate(" + a1 + ".rgb + (1.0f - " + a1 + ".a) * " + a2 + ".rgb)";
        case 21u: return "saturate((1.0f - " + a1 + ".rgb) * " + a2 + ".rgb + " + a1 + ".a)";
        case 24u: {
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "dotR%u", s);
            hlsl += "    float " + std::string(buf) + " = saturate(dot(" + a1 + ".rgb * 2.0f - 1.0f, " + a2 + ".rgb * 2.0f - 1.0f));\n";
            return "float3(" + std::string(buf) + ", " + buf + ", " + buf + ")";
        }
        case 25u: return "saturate(" + a0 + ".rgb + " + a1 + ".rgb * " + a2 + ".rgb)";
        case 26u: return "saturate(lerp(" + a2 + ".rgb, " + a1 + ".rgb, " + a0 + ".rgb))";
        default: return a1 + ".rgb * " + a2 + ".rgb";
        }
    };

    auto emitAlphaExpr = [&](const FixedFunctionStagePSKey& st, const std::string& texVar) -> std::string {
        if (st.alphaOp == 1u) return "currentCol.a";
        const std::string a1 = opReadsArg1(st.alphaOp, false) ? evalArg(st.alphaArg1, texVar) : "";
        const std::string a2 = opReadsArg2(st.alphaOp, false) ? evalArg(st.alphaArg2, texVar) : "";
        const std::string a0 = opReadsArg0(st.alphaOp) ? evalArg(st.alphaArg0, texVar) : "";
        switch (st.alphaOp) {
        case 2u: return a1 + ".a";
        case 3u: return a2 + ".a";
        case 4u: return a1 + ".a * " + a2 + ".a";
        case 5u: return "saturate(" + a1 + ".a * " + a2 + ".a * 2.0f)";
        case 6u: return "saturate(" + a1 + ".a * " + a2 + ".a * 4.0f)";
        case 7u: return "saturate(" + a1 + ".a + " + a2 + ".a)";
        case 8u: return "saturate(" + a1 + ".a + " + a2 + ".a - 0.5f)";
        case 9u: return "saturate((" + a1 + ".a + " + a2 + ".a - 0.5f) * 2.0f)";
        case 10u: return "saturate(" + a1 + ".a - " + a2 + ".a)";
        case 11u: return "saturate(" + a1 + ".a + " + a2 + ".a - " + a1 + ".a * " + a2 + ".a)";
        case 12u: return "lerp(" + a2 + ".a, " + a1 + ".a, input.diffuse.a)";
        case 13u: return "lerp(" + a2 + ".a, " + a1 + ".a, " + texVar + ".a)";
        case 14u:
            outReadsTexFactor = true;
            return "lerp(" + a2 + ".a, " + a1 + ".a, uTexFactor.a)";
        case 15u: return "saturate(" + a1 + ".a + " + a2 + ".a * (1.0f - " + texVar + ".a))";
        case 16u: return "lerp(" + a2 + ".a, " + a1 + ".a, currentCol.a)";
        case 17u:
        case 18u:
        case 19u:
        case 20u:
        case 21u: return a1 + ".a";
        case 25u: return "saturate(" + a0 + ".a + " + a1 + ".a * " + a2 + ".a)";
        case 26u: return "saturate(lerp(" + a2 + ".a, " + a1 + ".a, " + a0 + ".a))";
        default: return "currentCol.a";
        }
    };

    for (uint8_t s = 0; s < key.activeStageCount; ++s) {
        const FixedFunctionStagePSKey& st = key.stages[s];
        const std::string texVar = "texCol" + std::to_string(s);
        if (stageSampled[s]) {
            char buf[96]{};
            std::snprintf(buf, sizeof(buf), "    float4 %s = uTex%u.Sample(uSamp%u, input.tex%u.xy);\n",
                          texVar.c_str(), s, s, s);
            hlsl += buf;
        } else {
            hlsl += "    float4 " + texVar + " = float4(1.0f, 1.0f, 1.0f, 1.0f);\n";
        }
        const std::string rgbExpr = emitColorExpr(s, st, texVar);
        const std::string aExpr = emitAlphaExpr(st, texVar);
        const std::string targetVar = st.writeTemp ? "tempCol" : "currentCol";
        hlsl += "    " + targetVar + " = float4(" + rgbExpr + ", " + aExpr + ");\n";
    }

    if (key.specularEnable) {
        hlsl += "    currentCol.rgb = saturate(currentCol.rgb + input.specular.rgb);\n";
    }
    if (key.alphaTestEnable) {
        outReadsAlphaRef = true;
        switch (key.alphaFunc) {
        case 1u: hlsl += "    discard;\n"; break;
        case 2u: hlsl += "    if (!(currentCol.a < uAlphaTest.z)) discard;\n"; break;
        case 3u: hlsl += "    if (!(abs(currentCol.a - uAlphaTest.z) < (0.5f / 255.0f))) discard;\n"; break;
        case 4u: hlsl += "    if (!(currentCol.a <= uAlphaTest.z)) discard;\n"; break;
        case 5u: hlsl += "    if (!(currentCol.a > uAlphaTest.z)) discard;\n"; break;
        case 6u: hlsl += "    if (!(abs(currentCol.a - uAlphaTest.z) >= (0.5f / 255.0f))) discard;\n"; break;
        case 7u: hlsl += "    if (!(currentCol.a >= uAlphaTest.z)) discard;\n"; break;
        default: break; // ALWAYS
        }
    }
    if (key.fogEnable) {
        outReadsFogColor = true;
        hlsl += "    currentCol.rgb = lerp(uFogColor.rgb, currentCol.rgb, saturate(input.fogFactor));\n";
    }
    hlsl += "    return currentCol;\n}\n";
    return hlsl;
}

const D3D11FixedFunction::CompiledPS* D3D11FixedFunction::GetOrCreatePS(const FixedFunctionState& state,
                                                                        uint32_t boundTextureMask) {
    const FixedFunctionPSKey key = BuildPSKey(state, boundTextureMask);
    if (hasLastPsLookup_ && lastPsLookupPtr_ && lastPsKey_ == key) {
        return lastPsLookupPtr_;
    }

    const uint64_t hash = HashPSKey(key);
    auto& bucket = psCache_[hash];
    for (const CompiledPS& existing : bucket) {
        if (existing.key == key) {
            lastPsKey_ = key;
            lastPsLookupPtr_ = &existing;
            hasLastPsLookup_ = true;
            return lastPsLookupPtr_;
        }
    }

    if (psCache_.size() >= 512u) {
        psCache_.clear();
        lastPsLookupPtr_ = nullptr;
        hasLastPsLookup_ = false;
    }

    CompiledPS entry{};
    entry.key = key;
    const std::string hlsl = BuildPSHlsl(key, entry.readsTexFactor, entry.readsAlphaRef, entry.readsFogColor);
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    if (!CompileHlsl(hlsl.c_str(), hlsl.size(), "FFDynamicPS", "main", "ps_4_0", &code, nullptr) ||
        FAILED(device_->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &entry.shader))) {
        return &uberPS_;
    }
    ++shaderCompileCount_;

    auto& targetBucket = psCache_[hash];
    targetBucket.push_back(std::move(entry));
    // Vector reallocation can move existing CompiledPS elements; clear fast-lookup pointers safely.
    for (auto& slot : psLookupCache_) slot = {};
    psLookupCacheNext_ = 0;
    lastPsKey_ = key;
    lastPsLookupPtr_ = &targetBucket.back();
    hasLastPsLookup_ = true;
    return lastPsLookupPtr_;
}

const D3D11FixedFunction::CompiledVS* D3D11FixedFunction::GetOrCreateVS(const VertexLayoutDesc& layout,
                                                                        const FixedFunctionState& state,
                                                                        bool progPsBound,
                                                                        std::string* outError) {
    const FFVSKey key = BuildVSKey(layout, state, progPsBound);
    if (hasLastVsLookup_ && lastVsLookupPtr_ && lastVsKey_ == key && layout == lastVsLayout_) {
        return lastVsLookupPtr_;
    }

    const uint64_t hash = HashVSKey(key);
    auto& bucket = vsCache_[hash];
    for (const CompiledVS& existing : bucket) {
        if (existing.key == key && existing.layout == layout) {
            lastVsLayout_ = layout;
            lastVsKey_ = key;
            lastVsLookupPtr_ = &existing;
            hasLastVsLookup_ = true;
            return lastVsLookupPtr_;
        }
    }

    if (vsCache_.size() >= 512u) {
        vsCache_.clear();
        lastVsLookupPtr_ = nullptr;
        hasLastVsLookup_ = false;
        lastVsLookupPassVersion_ = 0;
    }

    const std::string hlsl = BuildFixedFunctionVSHlsl(layout, key);
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    std::string errMsg;
    if (!CompileHlsl(hlsl.c_str(), hlsl.size(), "FFDynamicVS", "main", "vs_4_0", &code, &errMsg)) {
        if (outError) *outError = "FF VS compile failed: " + errMsg;
        return nullptr;
    }
    ++shaderCompileCount_;

    CompiledVS compiled{};
    compiled.layout = layout;
    compiled.key = key;
    for (uint32_t i = 0; i < layout.count; ++i) {
        const VertexUsage u = layout.elements[i].usage;
        if (u == VertexUsage::PositionT) compiled.isTransformed = true;
        else if (u == VertexUsage::Normal) compiled.hasNormal = true;
        else if (u == VertexUsage::Color && layout.elements[i].usageIndex == 0) compiled.hasDiffuse = true;
        else if (u == VertexUsage::Color && layout.elements[i].usageIndex == 1) compiled.hasSpecular = true;
    }

    if (FAILED(device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &compiled.shader))) {
        if (outError) *outError = "CreateVertexShader failed";
        return nullptr;
    }

    std::vector<D3D11_INPUT_ELEMENT_DESC> inputElems;
    BuildD3D11InputElements(layout, inputElems);

    if (FAILED(device_->CreateInputLayout(
            inputElems.data(),
            static_cast<UINT>(inputElems.size()),
            code->GetBufferPointer(),
            code->GetBufferSize(),
            &compiled.inputLayout))) {
        if (outError) *outError = "CreateInputLayout failed for FVF/VertexDecl";
        return nullptr;
    }

    auto& targetBucket = vsCache_[hash];
    targetBucket.push_back(std::move(compiled));
    lastVsLayout_ = layout;
    lastVsKey_ = key;
    lastVsLookupPtr_ = &targetBucket.back();
    hasLastVsLookup_ = true;
    return lastVsLookupPtr_;
}

void D3D11FixedFunction::UpdateVertexConstantBuffers(ID3D11DeviceContext* ctx,
                                                       const ViewportDesc& viewport,
                                                       const FixedFunctionState& state,
                                                       bool isTransformed,
                                                       bool hasNormal,
                                                       bool hasDiffuse,
                                                       bool hasSpecular,
                                                       uint64_t vsPassVersion,
                                                       uint64_t vsWorldVersion) {
    if (!isTransformed) {
        const bool worldVersionMatch =
            hasLastVsWorld_ && vsWorldVersion != 0 && vsWorldVersion == lastVsWorldVersion_;
        if (!worldVersionMatch) {
            if (!hasLastVsWorld_ ||
                std::memcmp(&state.world, &lastUploadedVsWorld_.world, sizeof(Float4x4)) != 0) {
                if (supportsCbOffsetting_ && vsWorldRingCBuffer_) {
                    D3D11_MAP mapType = D3D11_MAP_WRITE_NO_OVERWRITE;
                    if (vsWorldRingOffset_ + kVsWorldRingAlign > kVsWorldRingBytes) {
                        mapType = D3D11_MAP_WRITE_DISCARD;
                        vsWorldRingOffset_ = 0;
                    }
                    D3D11_MAPPED_SUBRESOURCE worldMap{};
                    if (SUCCEEDED(ctx->Map(vsWorldRingCBuffer_.Get(), 0, mapType, 0, &worldMap))) {
                        std::memcpy(static_cast<uint8_t*>(worldMap.pData) + vsWorldRingOffset_,
                                    &state.world, sizeof(VSWorldConstantData));
                        ctx->Unmap(vsWorldRingCBuffer_.Get(), 0);
                        activeVsWorldFirstConst_ = static_cast<UINT>(vsWorldRingOffset_ / 16u);
                        activeVsWorldNumConsts_ = 16u;
                        vsWorldRingOffset_ += kVsWorldRingAlign;
                        lastUploadedVsWorld_.world = state.world;
                        hasLastVsWorld_ = true;
                        lastVsWorldVersion_ = vsWorldVersion;
                        if (perfCounters_) ++perfCounters_->ffWorldCbMaps;
                    }
                } else {
                    D3D11_MAPPED_SUBRESOURCE worldMap{};
                    if (SUCCEEDED(ctx->Map(vsWorldCBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &worldMap))) {
                        std::memcpy(worldMap.pData, &state.world, sizeof(VSWorldConstantData));
                        ctx->Unmap(vsWorldCBuffer_.Get(), 0);
                        activeVsWorldFirstConst_ = 0;
                        activeVsWorldNumConsts_ = 0;
                        lastUploadedVsWorld_.world = state.world;
                        hasLastVsWorld_ = true;
                        lastVsWorldVersion_ = vsWorldVersion;
                        if (perfCounters_) ++perfCounters_->ffWorldCbMaps;
                    }
                }
            } else {
                lastVsWorldVersion_ = vsWorldVersion;
            }
        }
    }

    const uint32_t flagsMask =
        (isTransformed ? 1u : 0u) |
        (hasNormal ? 2u : 0u) |
        (hasDiffuse ? 4u : 0u) |
        (hasSpecular ? 8u : 0u);
    if (hasLastVsPass_ && activeVsPassBuffer_ && vsPassVersion != 0 && vsPassVersion == lastVsPassVersion_ &&
        lastVsFlagsMask_ == flagsMask &&
        viewport.x == lastVsViewport_.x && viewport.y == lastVsViewport_.y &&
        viewport.width == lastVsViewport_.width && viewport.height == lastVsViewport_.height) {
        return;
    }

    const bool lightingActive = (state.lightingEnabled && !isTransformed);
    if (isTransformed) {
        std::memset(&stagedVsPass_.view, 0, sizeof(stagedVsPass_.view) + sizeof(stagedVsPass_.proj));
    } else {
        stagedVsPass_.view = state.view;
        stagedVsPass_.proj = state.projection;
    }
    for (uint32_t i = 0; i < kMaxTextureStages; ++i) {
        if ((state.stages[i].texTransformFlags & 0xFFu) != 0u) {
            stagedVsPass_.texTransform[i] = state.textureTransform[i];
        } else {
            std::memset(&stagedVsPass_.texTransform[i], 0, sizeof(Float4x4));
        }
        stagedVsPass_.texCoordIndex[i] = state.stages[i].texCoordIndex;
        stagedVsPass_.texTransformFlags[i] = state.stages[i].texTransformFlags;
    }
    stagedVsPass_.viewportParams = {
        static_cast<float>(viewport.x),
        static_cast<float>(viewport.y),
        static_cast<float>(viewport.width),
        static_cast<float>(viewport.height)
    };
    auto sanitizeFloat4 = [](const Float4& c) -> Float4 {
        return {
            std::isfinite(c.x) ? c.x : 0.0f,
            std::isfinite(c.y) ? c.y : 0.0f,
            std::isfinite(c.z) ? c.z : 0.0f,
            std::isfinite(c.w) ? c.w : 1.0f
        };
    };
    if (lightingActive) {
        stagedVsPass_.globalAmbient = UnpackArgbColor(state.ambientColor);
        stagedVsPass_.matDiffuse = sanitizeFloat4(state.material.diffuse);
        stagedVsPass_.matAmbient = sanitizeFloat4(state.material.ambient);
        stagedVsPass_.matSpecular = sanitizeFloat4(state.material.specular);
        stagedVsPass_.matEmissive = sanitizeFloat4(state.material.emissive);
        stagedVsPass_.matEmissive.w = std::isfinite(state.material.power) ? state.material.power : 0.0f;
        stagedVsPass_.flags[0] = 1u;
        stagedVsPass_.flags[1] = state.colorVertexEnabled ? 1u : 0u;
        stagedVsPass_.flags[2] = state.specularEnabled ? 1u : 0u;
        stagedVsPass_.flags[3] = state.normalizeNormals ? 1u : 0u;
        stagedVsPass_.materialSrc[0] = static_cast<uint32_t>(state.diffuseSource);
        stagedVsPass_.materialSrc[1] = static_cast<uint32_t>(state.specularSource);
        stagedVsPass_.materialSrc[2] = static_cast<uint32_t>(state.ambientSource);
        stagedVsPass_.materialSrc[3] = static_cast<uint32_t>(state.emissiveSource);
    } else {
        stagedVsPass_.globalAmbient = {};
        stagedVsPass_.matDiffuse = {};
        stagedVsPass_.matAmbient = {};
        stagedVsPass_.matSpecular = {};
        stagedVsPass_.matEmissive = {};
        std::memset(stagedVsPass_.flags, 0, sizeof(stagedVsPass_.flags));
        std::memset(stagedVsPass_.materialSrc, 0, sizeof(stagedVsPass_.materialSrc));
    }

    if (!isTransformed && state.fogEnabled) {
        const FogMode activeFogMode =
            (state.fogVertexMode != FogMode::None) ? state.fogVertexMode : state.fogTableMode;
        stagedVsPass_.fogParams = {
            static_cast<float>(static_cast<uint32_t>(activeFogMode)),
            state.fogStart,
            state.fogEnd,
            state.fogDensity
        };
    } else {
        stagedVsPass_.fogParams = {};
    }
    stagedVsPass_.vertexPresence[0] = hasNormal ? 1u : 0u;
    stagedVsPass_.vertexPresence[1] = hasDiffuse ? 1u : 0u;
    stagedVsPass_.vertexPresence[2] = hasSpecular ? 1u : 0u;
    stagedVsPass_.vertexPresence[3] = (!isTransformed && state.fogEnabled && state.rangeFogEnabled) ? 1u : 0u;

    if (lightingActive) {
        for (uint32_t i = 0; i < kMaxLights; ++i) {
            if (!state.lightEnabled[i]) {
                stagedVsPass_.lights[i].spotAngles.z = 0.0f;
                cachedLightEnabled_[i] = false;
                continue;
            }
            const LightDesc& l = state.lights[i];
            if (cachedLightEnabled_[i] && std::memcmp(&l, &cachedLights_[i], sizeof(LightDesc)) == 0) {
                continue;
            }
            LightCBData& dst = stagedVsPass_.lights[i];
            dst.positionRange = {l.position.x, l.position.y, l.position.z, l.range};
            const float dLen = std::sqrt(l.direction.x * l.direction.x + l.direction.y * l.direction.y + l.direction.z * l.direction.z);
            const float invD = (dLen > 1e-6f) ? (1.0f / dLen) : 0.0f;
            dst.directionType = {
                l.direction.x * invD,
                l.direction.y * invD,
                l.direction.z * invD,
                static_cast<float>(static_cast<uint32_t>(l.type))
            };
            dst.diffuse = l.diffuse;
            dst.specular = l.specular;
            dst.ambient = l.ambient;
            dst.attenSpot = {l.attenuation0, l.attenuation1, l.attenuation2, l.falloff};
            dst.spotAngles = {std::cos(l.theta * 0.5f), std::cos(l.phi * 0.5f), 1.0f, 0.0f};
            cachedLights_[i] = l;
            cachedLightEnabled_[i] = true;
        }
    }

    constexpr size_t kHeaderBytes = offsetof(VSPassConstantData, lights);
    const size_t uploadBytes = lightingActive ? sizeof(VSPassConstantData) : kHeaderBytes;
    const uint64_t* words = reinterpret_cast<const uint64_t*>(&stagedVsPass_);
    const size_t wordCount = uploadBytes / sizeof(uint64_t);
    uint64_t hash = 14695981039346656037ull;
    for (size_t w = 0; w < wordCount; ++w) {
        hash ^= words[w];
        hash *= 1099511628211ull;
    }

    PassCbSlot* lruSlot = &passCbPool_[0];
    for (uint32_t i = 0; i < kPassCbPoolSize; ++i) {
        PassCbSlot& s = passCbPool_[i];
        if (s.valid && s.hash == hash && s.bytes == uploadBytes &&
            std::memcmp(&stagedVsPass_, &s.data, uploadBytes) == 0) {
            s.lastUsedSeq = ++passCbUseSeq_;
            activeVsPassBuffer_ = s.buffer.Get();
            hasLastVsPass_ = true;
            lastVsPassVersion_ = vsPassVersion;
            lastVsViewport_ = viewport;
            lastVsFlagsMask_ = flagsMask;
            return;
        }
        if (!s.valid) {
            lruSlot = &s;
            break;
        }
        if (s.lastUsedSeq < lruSlot->lastUsedSeq) {
            lruSlot = &s;
        }
    }

    D3D11_MAPPED_SUBRESOURCE vsMap{};
    if (SUCCEEDED(ctx->Map(lruSlot->buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &vsMap))) {
        std::memcpy(vsMap.pData, &stagedVsPass_, uploadBytes);
        ctx->Unmap(lruSlot->buffer.Get(), 0);
        std::memcpy(&lruSlot->data, &stagedVsPass_, uploadBytes);
        lruSlot->bytes = uploadBytes;
        lruSlot->hash = hash;
        lruSlot->lastUsedSeq = ++passCbUseSeq_;
        lruSlot->valid = true;
        activeVsPassBuffer_ = lruSlot->buffer.Get();
        hasLastVsPass_ = true;
        lastVsPassVersion_ = vsPassVersion;
        lastVsViewport_ = viewport;
        lastVsFlagsMask_ = flagsMask;
        if (perfCounters_) ++perfCounters_->ffPassCbMaps;
    }
}

void D3D11FixedFunction::UpdatePixelConstantBuffer(ID3D11DeviceContext* ctx,
                                                     const FixedFunctionState& state,
                                                     uint32_t boundTextureMask,
                                                     uint64_t psVersion) {
    if (hasLastPs_ && psVersion != 0 && psVersion == lastPsVersion_ && boundTextureMask == lastPsBoundTexMask_) {
        return;
    }

    PSConstantData stagedPs{};
    for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
        const TextureStageStateDesc& st = state.stages[s];
        stagedPs.stageColorOp[s] = static_cast<uint32_t>(st.colorOp);
        stagedPs.stageColorArg1[s] = st.colorArg1;
        stagedPs.stageColorArg2[s] = st.colorArg2;
        stagedPs.stageColorArg0[s] = st.colorArg0;
        stagedPs.stageAlphaOp[s] = static_cast<uint32_t>(st.alphaOp);
        stagedPs.stageAlphaArg1[s] = st.alphaArg1;
        stagedPs.stageAlphaArg2[s] = st.alphaArg2;
        stagedPs.stageAlphaArg0[s] = st.alphaArg0;
        const uint32_t texBound = ((boundTextureMask & (1u << s)) != 0u) ? 1u : 0u;
        stagedPs.stageMisc[s] = (texBound & 0xFFFFu) | ((st.resultArg & 0xFFFFu) << 16u);
    }
    stagedPs.texFactor = UnpackArgbColor(state.textureFactor);
    stagedPs.fogColor = UnpackArgbColor(state.fogColor);
    stagedPs.alphaTestParams = {
        state.alphaTestEnabled ? 1.0f : 0.0f,
        static_cast<float>(static_cast<uint32_t>(state.alphaFunc)),
        static_cast<float>(state.alphaRef) / 255.0f,
        state.specularEnabled ? 1.0f : 0.0f
    };
    stagedPs.fogAndStageFlags[0] = state.fogEnabled ? 1u : 0u;

    if (hasLastPs_ && std::memcmp(&stagedPs, &lastUploadedPs_, sizeof(PSConstantData)) == 0) {
        lastPsVersion_ = psVersion;
        lastPsBoundTexMask_ = boundTextureMask;
        return;
    }

    D3D11_MAPPED_SUBRESOURCE psMap{};
    if (SUCCEEDED(ctx->Map(psCBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &psMap))) {
        std::memcpy(psMap.pData, &stagedPs, sizeof(PSConstantData));
        ctx->Unmap(psCBuffer_.Get(), 0);
        lastUploadedPs_ = stagedPs;
        hasLastPs_ = true;
        lastPsVersion_ = psVersion;
        lastPsBoundTexMask_ = boundTextureMask;
        if (perfCounters_) ++perfCounters_->ffPsCbMaps;
    }
}

bool D3D11FixedFunction::PrepareVertexOnly(ID3D11DeviceContext* ctx,
                                           const VertexLayoutDesc& layout,
                                           const ViewportDesc& viewport,
                                           const FixedFunctionState& state,
                                           ResolvedVertexStage& outStage,
                                           uint64_t vsVersion,
                                           std::string* outError,
                                           uint64_t vsWorldVersion,
                                           bool progPsBound) {
    if (!ctx || !vsWorldCBuffer_ || !passCbPool_[0].buffer) return false;
    const CompiledVS* vs = nullptr;
    if (hasLastVsLookup_ && lastVsLookupPtr_ && vsVersion != 0 &&
        vsVersion == lastVsLookupPassVersion_ && progPsBound == lastVsLookupProgPs_ &&
        layout == lastVsLayout_) {
        vs = lastVsLookupPtr_;
    } else {
        vs = GetOrCreateVS(layout, state, progPsBound, outError);
        if (!vs) return false;
        lastVsLookupPassVersion_ = vsVersion;
        lastVsLookupProgPs_ = progPsBound;
    }

    UpdateVertexConstantBuffers(ctx,
                                viewport,
                                state,
                                vs->isTransformed,
                                vs->hasNormal,
                                vs->hasDiffuse,
                                vs->hasSpecular,
                                vsVersion,
                                vsWorldVersion);

    outStage.inputLayout = vs->inputLayout.Get();
    outStage.vertexShader = vs->shader.Get();
    if (supportsCbOffsetting_ && vsWorldRingCBuffer_ && activeVsWorldNumConsts_ != 0) {
        outStage.worldConstantBuffer = vsWorldRingCBuffer_.Get();
        outStage.worldFirstConst = activeVsWorldFirstConst_;
        outStage.worldNumConsts = activeVsWorldNumConsts_;
    } else {
        outStage.worldConstantBuffer = vsWorldCBuffer_.Get();
        outStage.worldFirstConst = 0;
        outStage.worldNumConsts = 0;
    }
    outStage.passConstantBuffer = activeVsPassBuffer_ ? activeVsPassBuffer_ : passCbPool_[0].buffer.Get();
    outStage.isTransformed = vs->isTransformed;
    return true;
}

bool D3D11FixedFunction::PreparePixelOnly(ID3D11DeviceContext* ctx,
                                          const FixedFunctionState& state,
                                          uint32_t boundTextureMask,
                                          ResolvedPixelStage& outStage,
                                          uint64_t psVersion) {
    if (!ctx || !uberPS_.shader || !psCBuffer_) return false;
    const CompiledPS* ps = nullptr;
    if (psVersion != 0) {
        for (uint32_t i = 0; i < kPsLookupCacheSize; ++i) {
            const PsLookupCacheSlot& s = psLookupCache_[i];
            if (s.ptr && s.version == psVersion && s.texMask == boundTextureMask) {
                ps = s.ptr;
                break;
            }
        }
    }
    if (!ps) {
        ps = GetOrCreatePS(state, boundTextureMask);
        if (ps && !ps->isUber && psVersion != 0) {
            PsLookupCacheSlot& dst = psLookupCache_[psLookupCacheNext_ & (kPsLookupCacheSize - 1u)];
            dst.version = psVersion;
            dst.texMask = boundTextureMask;
            dst.ptr = ps;
            ++psLookupCacheNext_;
            lastPsLookupVersion_ = psVersion;
            lastPsLookupTexMask_ = boundTextureMask;
        } else {
            lastPsLookupVersion_ = 0;
        }
    }
    if (!ps || !ps->shader) {
        ps = &uberPS_;
    }

    if (ps->isUber) {
        if (!lastPsUsedUber_) {
            hasLastPs_ = false;
        }
        UpdatePixelConstantBuffer(ctx, state, boundTextureMask, psVersion);
        lastPsUsedUber_ = true;
    } else {
        const bool needTexFactor = ps->readsTexFactor && (state.textureFactor != lastPsTexFactorArgb_);
        const bool needFog = ps->readsFogColor && (state.fogColor != lastPsFogColorArgb_);
        const bool needAlphaRef = ps->readsAlphaRef && (state.alphaRef != lastPsAlphaRef_);
        if (!hasLastPs_ || lastPsUsedUber_ || needTexFactor || needFog || needAlphaRef) {
            lastUploadedPs_.texFactor = UnpackArgbColor(state.textureFactor);
            lastUploadedPs_.fogColor = UnpackArgbColor(state.fogColor);
            lastUploadedPs_.alphaTestParams = {
                state.alphaTestEnabled ? 1.0f : 0.0f,
                static_cast<float>(static_cast<uint32_t>(state.alphaFunc)),
                static_cast<float>(state.alphaRef) / 255.0f,
                state.specularEnabled ? 1.0f : 0.0f
            };
            D3D11_MAPPED_SUBRESOURCE psMap{};
            if (SUCCEEDED(ctx->Map(psCBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &psMap))) {
                std::memcpy(psMap.pData, &lastUploadedPs_, sizeof(PSConstantData));
                ctx->Unmap(psCBuffer_.Get(), 0);
                lastPsTexFactorArgb_ = state.textureFactor;
                lastPsFogColorArgb_ = state.fogColor;
                lastPsAlphaRef_ = state.alphaRef;
                hasLastPs_ = true;
                lastPsUsedUber_ = false;
                if (perfCounters_) ++perfCounters_->ffPsCbMaps;
            }
        }
    }

    outStage.pixelShader = ps->shader.Get();
    outStage.constantBuffer = psCBuffer_.Get();
    return true;
}

bool D3D11FixedFunction::BindVertexOnly(ID3D11DeviceContext* ctx,
                                        const VertexLayoutDesc& layout,
                                        const ViewportDesc& viewport,
                                        const FixedFunctionState& state,
                                        std::string* outError) {
    ResolvedVertexStage stage{};
    if (!PrepareVertexOnly(ctx, layout, viewport, state, stage, 0, outError, 0, false)) {
        return false;
    }
    ctx->IASetInputLayout(stage.inputLayout);
    ctx->VSSetShader(stage.vertexShader, nullptr, 0);
    if (stage.worldNumConsts != 0) {
        Microsoft::WRL::ComPtr<ID3D11DeviceContext1> ctx1;
        if (SUCCEEDED(ctx->QueryInterface(IID_PPV_ARGS(&ctx1))) && ctx1) {
            ctx1->VSSetConstantBuffers1(0, 1, &stage.worldConstantBuffer, &stage.worldFirstConst, &stage.worldNumConsts);
            ctx->VSSetConstantBuffers(1, 1, &stage.passConstantBuffer);
            return true;
        }
    }
    ID3D11Buffer* vsCbs[2] = {stage.worldConstantBuffer, stage.passConstantBuffer};
    ctx->VSSetConstantBuffers(0, 2, vsCbs);
    return true;
}

bool D3D11FixedFunction::BindPixelOnly(ID3D11DeviceContext* ctx,
                                       const FixedFunctionState& state) {
    ResolvedPixelStage stage{};
    if (!PreparePixelOnly(ctx, state, state.boundTextureMask, stage, 0)) {
        return false;
    }
    ctx->PSSetShader(stage.pixelShader, nullptr, 0);
    ID3D11Buffer* psCbs[] = {stage.constantBuffer};
    ctx->PSSetConstantBuffers(0, 1, psCbs);
    return true;
}

bool D3D11FixedFunction::BindPipeline(ID3D11DeviceContext* ctx,
                                      const VertexLayoutDesc& layout,
                                      const ViewportDesc& viewport,
                                      const FixedFunctionState& state,
                                      std::string* outError) {
    return BindVertexOnly(ctx, layout, viewport, state, outError) && BindPixelOnly(ctx, state);
}

} // namespace Synaptix::Renderer
