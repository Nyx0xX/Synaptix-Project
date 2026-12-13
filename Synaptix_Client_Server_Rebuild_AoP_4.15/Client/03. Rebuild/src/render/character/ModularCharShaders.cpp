#include "render/character/ModularCharInternal.h"

#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include <cstddef>
#include <iterator>

using Microsoft::WRL::ComPtr;

namespace synaptix::render
{
namespace
{
constexpr const char* kSkinnedCharShader = R"(
cbuffer FrameCB : register(b0)
{
    row_major float4x4 gViewProj;
    float gElapsed;
    float gFogEnabled;
    float gFogStart;
    float gFogEnd;
    float4 gFogColor;
    float4 gCameraPos;
    float4 gEnvSunTint;
    float4 gEnvAmbientTint;
    float4 gEnvSunDir;
};

cbuffer PointLightCB : register(b2)
{
    float4 gPointLightMeta;
    float4 gPointLightPosRadius[8];
    float4 gPointLightColorIntensity[8];
};

struct BoneMat
{
    row_major float4x4 m;
};

StructuredBuffer<BoneMat> gSharedBonePalette : register(t1);
StructuredBuffer<BoneMat> gLod0BonePalette : register(t2);
Texture2D gDiffuseTex : register(t0);
SamplerState gSampler : register(s0);

struct VSIn
{
    float3 pos : POSITION;
    float3 norm : NORMAL;
    float2 uv : TEXCOORD0;
    uint4 bones : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
    float4 iRow0 : INSTANCE0;
    float4 iRow1 : INSTANCE1;
    float4 iRow2 : INSTANCE2;
    uint4 iMeta : INSTANCE3; // x=poseBaseBone, y=upgradeLevel, z=asuint(glowPhase), w=flags (bit0=isLod0, bit1=cloak, bit2=shield)
};

struct PSIn
{
    float4 pos : SV_POSITION;
    float3 norm : TEXCOORD0;
    float2 uv : TEXCOORD1;
    nointerpolation uint upgradeLevel : TEXCOORD2;
    nointerpolation float glowPhase : TEXCOORD3;
    float3 worldPos : TEXCOORD4;
    nointerpolation uint partFlags : TEXCOORD5;
};

PSIn VSMain(VSIn input)
{
    uint baseBone = input.iMeta.x;
    uint isLod0 = input.iMeta.w & 1u;
    float4 p = float4(input.pos, 1.0);
    float3 n = input.norm;

    float4x4 m0 = (isLod0 != 0u) ? gLod0BonePalette[baseBone + input.bones.x].m : gSharedBonePalette[baseBone + input.bones.x].m;
    float4x4 m1 = (isLod0 != 0u) ? gLod0BonePalette[baseBone + input.bones.y].m : gSharedBonePalette[baseBone + input.bones.y].m;
    float4x4 m2 = (isLod0 != 0u) ? gLod0BonePalette[baseBone + input.bones.z].m : gSharedBonePalette[baseBone + input.bones.z].m;
    float4x4 m3 = (isLod0 != 0u) ? gLod0BonePalette[baseBone + input.bones.w].m : gSharedBonePalette[baseBone + input.bones.w].m;

    float4 skinnedPos =
        mul(p, m0) * input.weights.x +
        mul(p, m1) * input.weights.y +
        mul(p, m2) * input.weights.z +
        mul(p, m3) * input.weights.w;

    float3 skinnedNorm =
        mul(n, (float3x3)m0) * input.weights.x +
        mul(n, (float3x3)m1) * input.weights.y +
        mul(n, (float3x3)m2) * input.weights.z +
        mul(n, (float3x3)m3) * input.weights.w;

    float3 worldPos;
    worldPos.x = dot(skinnedPos, input.iRow0);
    worldPos.y = dot(skinnedPos, input.iRow1);
    worldPos.z = dot(skinnedPos, input.iRow2);

    float3 worldNorm;
    worldNorm.x = dot(skinnedNorm, input.iRow0.xyz);
    worldNorm.y = dot(skinnedNorm, input.iRow1.xyz);
    worldNorm.z = dot(skinnedNorm, input.iRow2.xyz);

    float glowPhase = asfloat(input.iMeta.z);
    float3 unitWorldNorm = worldNorm * rsqrt(max(dot(worldNorm, worldNorm), 1e-6));
    if ((input.iMeta.w & 2u) != 0u)
    {
        float capeWeight = saturate(input.uv.y * 1.15 - 0.15);
        float flutterTime = gElapsed * 3.2 + glowPhase * 1.7;
        float waveA = sin(flutterTime + input.uv.y * 4.5 + input.uv.x * 3.14159);
        float waveB = cos(flutterTime * 1.37 - input.uv.x * 5.0 + input.uv.y * 2.5);
        float flutter = (waveA * 0.65 + waveB * 0.35) * (capeWeight * capeWeight) * 0.35;
        worldPos += unitWorldNorm * flutter;
        worldPos.y += abs(waveA) * (capeWeight * capeWeight) * 0.08;
    }

    PSIn output;
    output.pos = mul(float4(worldPos, 1.0), gViewProj);
    output.norm = unitWorldNorm;
    output.uv = input.uv;
    output.upgradeLevel = input.iMeta.y;
    output.glowPhase = glowPhase;
    output.worldPos = worldPos;
    output.partFlags = input.iMeta.w;
    return output;
}

float3 UpgradeGlowColor(uint lv)
{
    if (lv == 1) return float3(0.85, 0.90, 1.00);
    if (lv == 2) return float3(0.25, 0.85, 1.00);
    if (lv == 3) return float3(0.20, 0.45, 1.00);
    if (lv == 4) return float3(0.75, 0.25, 1.00);
    if (lv == 5) return float3(1.00, 0.80, 0.20);
    if (lv == 6) return float3(1.00, 0.22, 0.18);
    if (lv >= 7) return float3(0.25, 1.00, 0.55);
    return float3(0.0, 0.0, 0.0);
}

float3 AcesFilmic(float3 x)
{
    float3 v = max(x, 0.0) * 1.15;
    return saturate((v * (2.51 * v + 0.03)) / (v * (2.43 * v + 0.59) + 0.14));
}

float4 PSMain(PSIn input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET
{
    float4 tex = gDiffuseTex.Sample(gSampler, input.uv);
    if (tex.a < 0.1) discard;

    float3 n = normalize(input.norm);
    if (!isFrontFace)
    {
        n = -n;
    }
    float hemiT = n.y * 0.5 + 0.5;
    float groundAo = lerp(0.68, 1.02, smoothstep(-0.55, 0.45, n.y));
    float3 hemiAmbient = lerp(float3(0.22, 0.20, 0.24), float3(0.44, 0.50, 0.60), hemiT) * groundAo;

    float3 sunDir = float3(0.424264, 0.848528, 0.318198);
    if (gEnvAmbientTint.w > 0.5)
    {
        sunDir = gEnvSunDir.xyz;
    }
    float ndl = saturate(dot(n, sunDir));
    float3 sunDiffuse = float3(1.00, 0.93, 0.82) * (ndl * 0.74 * lerp(0.86, 1.0, smoothstep(-0.65, 0.20, n.y)));

    float3 toCam = gCameraPos.xyz - input.worldPos;
    float camDistSq = dot(toCam, toCam);
    float invCamDist = rsqrt(max(camDistSq, 1e-6));
    float3 viewDir = toCam * invCamDist;

    float3 halfVecRaw = sunDir + viewDir;
    float3 halfVec = halfVecRaw * rsqrt(max(dot(halfVecRaw, halfVecRaw), 1e-6));
    float ndh = saturate(dot(n, halfVec));
    float s2 = ndh * ndh;
    float s4 = s2 * s2;
    float s8 = s4 * s4;
    float spec = (s8 * s8) * (0.26 * saturate(ndl * 4.0));
    float3 sunSpec = float3(1.00, 0.95, 0.86) * spec;

    float invNdv = 1.0 - saturate(dot(n, viewDir));
    float fresnel = invNdv * invNdv * invNdv;
    float rimWeight = 0.28 * saturate(n.y * 0.45 + 0.55);
    float3 rimLight = float3(0.48, 0.62, 0.84) * (fresnel * rimWeight);

    // Metallic hemisphere Fresnel sheen on armor/weapons (exclude cloth cloak bit 2).
    float3 metallicSheen = float3(0.0, 0.0, 0.0);
    if ((input.partFlags & 2u) == 0u)
    {
        float f4 = fresnel * invNdv;
        float3 envSheenTint = lerp(float3(0.18, 0.16, 0.20), float3(0.55, 0.65, 0.80), hemiT);
        float metalWeight = ((input.partFlags & 4u) != 0u) ? 0.26 : 0.16;
        if (input.upgradeLevel > 0u)
        {
            metalWeight += 0.04;
        }
        metallicSheen = envSheenTint * lerp(tex.rgb, float3(1.0, 1.0, 1.0), 0.35) * (f4 * metalWeight);
    }

    if ((input.partFlags & 4u) != 0u)
    {
        sunSpec *= 1.55;
        rimLight *= 1.50;
    }
    if (gEnvAmbientTint.w > 0.5)
    {
        float3 envSunScale = gEnvSunTint.rgb * gEnvSunTint.w;
        hemiAmbient *= gEnvAmbientTint.rgb;
        sunDiffuse *= envSunScale;
        sunSpec *= envSunScale;
        rimLight *= gEnvAmbientTint.rgb;
        metallicSheen *= gEnvAmbientTint.rgb;
    }

    float3 lit = tex.rgb * (hemiAmbient + sunDiffuse) + sunSpec + rimLight + metallicSheen;

    uint numLights = min((uint)gPointLightMeta.x, 8u);
    [loop]
    for (uint li = 0u; li < numLights; ++li)
    {
        float4 lp = gPointLightPosRadius[li];
        float3 toLight = lp.xyz - input.worldPos;
        float dSq = dot(toLight, toLight);
        float atten = saturate(1.0 - dSq * lp.w);
        if (atten > 0.0)
        {
            atten *= atten;
            float ndlPt = saturate(dot(n, toLight * rsqrt(max(dSq, 1e-5))) * 0.65 + 0.35);
            lit += tex.rgb * gPointLightColorIntensity[li].rgb * (atten * ndlPt);
        }
    }

    if (input.upgradeLevel > 0)
    {
        float pulse = max(0.25, abs(sin(input.glowPhase * 3.14159)));
        float lvNorm = float(min(input.upgradeLevel, 7u)) / 11.0;
        float energyWave = (input.upgradeLevel >= 4u)
            ? (0.78 + 0.22 * sin(input.worldPos.y * 0.45 - gElapsed * 5.5))
            : 1.0;
        float strength = lvNorm * pulse * energyWave;
        float nyRim = 1.0 - abs(n.y);
        float rim = (nyRim * nyRim) * 0.55 + fresnel * 0.35 + 0.35;
        lit += UpgradeGlowColor(input.upgradeLevel) * (strength * rim * 1.40);
    }

    uint auraKind = (input.partFlags >> 3) & 3u;
    if (auraKind != 0u)
    {
        float auraPulse = 0.72 + 0.28 * sin(gElapsed * 4.2 + input.glowPhase * 2.0);
        float auraRim = saturate(fresnel * 1.65 + (1.0 - abs(n.y)) * 0.25);
        float3 auraColor = (auraKind == 1u)
            ? lerp(float3(1.00, 0.80, 0.28), float3(0.32, 0.88, 1.00), saturate(n.y * 0.5 + 0.5))
            : lerp(float3(0.68, 0.14, 0.92), float3(1.00, 0.18, 0.24), saturate(0.5 + 0.5 * sin(input.worldPos.y * 0.35 - gElapsed * 5.0)));
        lit += auraColor * (auraRim * auraPulse * 0.85);
    }

    float hitFlash = float((input.partFlags >> 8) & 0xFFu) / 255.0;
    if (hitFlash > 0.004)
    {
        float flashRim = 0.42 + 0.95 * saturate(fresnel * 1.4 + (1.0 - saturate(dot(n, viewDir))) * 0.35);
        float3 flashColor = lerp(float3(1.00, 0.48, 0.20), float3(1.00, 0.96, 0.90), saturate(0.35 + fresnel));
        lit += flashColor * (hitFlash * flashRim);
    }

    float stealthAlpha = float((input.partFlags >> 16) & 0xFFu) / 255.0;
    if (stealthAlpha < 0.995)
    {
        lit += float3(0.50, 0.78, 1.00) * (fresnel * 0.55 * (1.0 - stealthAlpha));
    }

    float dist = camDistSq * invCamDist;
    float aerial = saturate(dist * 0.00045);
    float3 aerialTint = (gFogEnabled > 0.5) ? gFogColor.rgb : float3(0.56, 0.69, 0.86);
    lit = lerp(lit, aerialTint, aerial * 0.20);
    if (gFogEnabled > 0.5)
    {
        float fogFactor = saturate((dist - gFogStart) / max(1.0, gFogEnd - gFogStart));
        lit = lerp(lit, gFogColor.rgb, fogFactor * 0.85);
    }
    float outAlpha = (stealthAlpha < 0.995) ? saturate(tex.a * stealthAlpha) : 1.0;
    return float4(saturate(lit), outAlpha);
}
)";
} // namespace

core::Result<void> ModularCharacterRenderer::CreateShadersAndStates()
{
    ID3D11Device* dev = NativeDevice(device_);
    if (dev == nullptr)
    {
        return core::MakeError("ModularCharacterRenderer: null D3D11 device");
    }
    auto vsBlob = CompileShader(kSkinnedCharShader, "VSMain", "vs_5_0");
    if (!vsBlob)
    {
        return vsBlob.GetError();
    }
    auto psBlob = CompileShader(kSkinnedCharShader, "PSMain", "ps_5_0");
    if (!psBlob)
    {
        return psBlob.GetError();
    }
    if (FAILED(dev->CreateVertexShader(vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(), nullptr,
                                       &gpu_->vs)) ||
        FAILED(dev->CreatePixelShader(psBlob.Value()->GetBufferPointer(), psBlob.Value()->GetBufferSize(), nullptr,
                                      &gpu_->ps)))
    {
        return core::MakeError("ModularCharacterRenderer: shader creation failed");
    }

    const D3D11_INPUT_ELEMENT_DESC elems[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(char_detail::SkinnedVertexGpu, x),
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(char_detail::SkinnedVertexGpu, nx),
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(char_detail::SkinnedVertexGpu, u),
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, offsetof(char_detail::SkinnedVertexGpu, bones),
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(char_detail::SkinnedVertexGpu, weights),
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INSTANCE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(char_detail::ModularInstanceGpu, row0),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(char_detail::ModularInstanceGpu, row1),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(char_detail::ModularInstanceGpu, row2),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 3, DXGI_FORMAT_R32G32B32A32_UINT, 1, offsetof(char_detail::ModularInstanceGpu, poseBaseBone),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(dev->CreateInputLayout(elems, static_cast<UINT>(std::size(elems)), vsBlob.Value()->GetBufferPointer(),
                                      vsBlob.Value()->GetBufferSize(), &gpu_->layout)))
    {
        return core::MakeError("ModularCharacterRenderer: input layout creation failed");
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(char_detail::FrameConstantsGpu);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&cbDesc, nullptr, &gpu_->frameCb)))
    {
        return core::MakeError("ModularCharacterRenderer: frame CB creation failed");
    }

    D3D11_BUFFER_DESC plDesc{};
    plDesc.ByteWidth = sizeof(PointLightCBConstants);
    plDesc.Usage = D3D11_USAGE_DYNAMIC;
    plDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    plDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&plDesc, nullptr, &gpu_->pointLightCb)))
    {
        return core::MakeError("ModularCharacterRenderer: point light CB creation failed");
    }
    impl_->pointLightsDirty = true;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    dev->CreateSamplerState(&sd, &gpu_->sampler);

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    dev->CreateRasterizerState(&rd, &gpu_->rs);

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    dev->CreateDepthStencilState(&dsd, &gpu_->dss);

    D3D11_BLEND_DESC bsd{};
    bsd.RenderTarget[0].BlendEnable = TRUE;
    bsd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bsd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bsd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bsd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bsd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    dev->CreateBlendState(&bsd, &gpu_->bs);
    return {};
}

bool ModularCharacterRenderer::UploadGpuMeshesAndBuffers()
{
    ID3D11Device* dev = NativeDevice(device_);
    if (dev == nullptr)
    {
        return false;
    }
    gpu_->vb.Reset();
    gpu_->ib.Reset();
    gpu_->sharedBoneBuffer.Reset();
    gpu_->sharedBoneSrv.Reset();
    gpu_->lod0BoneBuffer.Reset();
    gpu_->lod0BoneSrv.Reset();
    gpu_->sharedBoneSlotCapacity = 0;
    gpu_->lod0BoneSlotCapacity = 0;
    impl_->sharedBoneGpuDirty = true;
    gpu_->textureSrvs.clear();

    if (!impl_->mergedVertices.empty() && !impl_->mergedIndices.empty())
    {
        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = static_cast<UINT>(impl_->mergedVertices.size() * sizeof(char_detail::SkinnedVertexGpu));
        vbd.Usage = D3D11_USAGE_IMMUTABLE;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vsd{impl_->mergedVertices.data(), 0, 0};
        if (FAILED(dev->CreateBuffer(&vbd, &vsd, &gpu_->vb)))
        {
            return false;
        }

        D3D11_BUFFER_DESC ibd{};
        ibd.ByteWidth = static_cast<UINT>(impl_->mergedIndices.size() * sizeof(std::uint32_t));
        ibd.Usage = D3D11_USAGE_IMMUTABLE;
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA isd{impl_->mergedIndices.data(), 0, 0};
        if (FAILED(dev->CreateBuffer(&ibd, &isd, &gpu_->ib)))
        {
            return false;
        }
    }

    gpu_->textureSrvs.resize(impl_->textures.size());
    for (std::size_t i = 0; i < impl_->textures.size(); ++i)
    {
        const char_detail::CpuTextureData& td = impl_->textures[i];
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = td.width;
        desc.Height = td.height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = td.format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{td.pixels.data(), td.rowPitch, 0};
        ComPtr<ID3D11Texture2D> tex;
        if (SUCCEEDED(dev->CreateTexture2D(&desc, &init, &tex)))
        {
            (void)dev->CreateShaderResourceView(tex.Get(), nullptr, &gpu_->textureSrvs[i]);
        }
    }
    return true;
}

void ModularCharacterRenderer::OnDeviceLost() noexcept
{
    gpu_->vs.Reset();
    gpu_->ps.Reset();
    gpu_->layout.Reset();
    gpu_->vb.Reset();
    gpu_->ib.Reset();
    gpu_->frameCb.Reset();
    gpu_->pointLightCb.Reset();
    gpu_->sharedBoneBuffer.Reset();
    gpu_->sharedBoneSrv.Reset();
    gpu_->lod0BoneBuffer.Reset();
    gpu_->lod0BoneSrv.Reset();
    gpu_->instanceBuffer.Reset();
    gpu_->sharedBoneSlotCapacity = 0;
    gpu_->lod0BoneSlotCapacity = 0;
    gpu_->instanceCapacity = 0;
    gpu_->textureSrvs.clear();
    gpu_->sampler.Reset();
    gpu_->rs.Reset();
    gpu_->dss.Reset();
    gpu_->bs.Reset();
}

bool ModularCharacterRenderer::OnDeviceRestored(RenderDevice& device)
{
    (void)device;
    if (!CreateShadersAndStates())
    {
        return false;
    }
    return UploadGpuMeshesAndBuffers();
}
} // namespace synaptix::render
