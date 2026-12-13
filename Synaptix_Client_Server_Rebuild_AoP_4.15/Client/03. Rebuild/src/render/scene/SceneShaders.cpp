#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render::scene_detail
{
const std::string_view kPreviewHlsl = R"hlsl(
Texture2D diffuseTex : register(t0);
Texture2D lightmapTex : register(t1);
Texture2D detailTex : register(t2);
SamplerState wrapSampler : register(s0);
SamplerState clampSampler : register(s1);

cbuffer PreviewConstants : register(b0)
{
    row_major float4x4 viewProjection;
    row_major float4x4 world;
    float4 lightDir;
    float4 params; // x = mode (0=map, 1=char, 2=skybox), y = lightmapScale, z = alphaCutoff
    float4 fogColor; // rgb = fog color, a = enabled (0/1)
    float4 fogParams; // x = fogStart, y = fogEnd
    float4 cameraPos; // xyz = camera world pos
    float4 timeParams; // x = elapsedSeconds, y = lightCount
    float4 envSunTint; // xyz = sun tint, w = sunIntensity
    float4 envSkyTint; // xyz = sky/ambient tint, w = envEnabled (0/1)
};

cbuffer MaterialAnimCB : register(b1)
{
    float4 uvOffsetRot;      // xy = scroll offset, z = rotate rad, w = scale
    float4 lavaAndSheet;     // x = lavaWave, y = lavaSpeed, z = sheetInvDivU, w = sheetInvDivV
    float4 sheetOffsetTint;  // x = sheetAddU, y = sheetAddV, z = alphaMult, w = animFlags (bit0=uvXform, bit1=lava, bit2=overlayUnlit, bit3=waterMat, bit4=texClamp, bit5=useDetailTex, bit6=useLightmap, bit7=uvEnv)
    float4 layerColorDetail; // rgb = layer ARGB tint, w = alphaCutoff
    float4 extraParams;      // x = detailScale, y = layer ARGB alpha
};

cbuffer PointLightCB : register(b2)
{
    float4 gPointLightMeta;              // x = lightCount
    float4 gPointLightPosRadius[8];      // xyz = pos, w = 1.0 / (r * r)
    float4 gPointLightColorIntensity[8]; // rgb = color * intensity, w = radius
};

struct VsIn
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv0      : TEXCOORD0;
    float2 uv1      : TEXCOORD1;
    float4 color    : COLOR0;
};

struct VsInInstanced
{
    float3 position     : POSITION;
    float3 normal       : NORMAL;
    float2 uv0          : TEXCOORD0;
    float2 uv1          : TEXCOORD1;
    float4 color        : COLOR0;
    float4 instRow0     : INSTANCE0;
    float4 instRow1     : INSTANCE1;
    float4 instRow2     : INSTANCE2;
    float4 instRow3     : INSTANCE3;
    float4 instTintFade : INSTANCE4;
};

struct VsOut
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv0      : TEXCOORD0;
    float2 uv1      : TEXCOORD1;
    float4 color    : COLOR0;
    float3 worldPos : TEXCOORD2;
};

float3 SafeNormalize(float3 v, float3 fallback)
{
    float lenSq = dot(v, v);
    return (lenSq > 1e-8) ? (v * rsqrt(lenSq)) : fallback;
}

VsOut ComputePreviewOut(float3 pos, float3 nrm, float2 uv0, float2 uv1, float4 color, float4x4 worldMat)
{
    VsOut output;
    float4 worldPos = mul(float4(pos, 1.0), worldMat);
    output.position = mul(worldPos, viewProjection);
    output.normal = mul(float4(nrm, 0.0), worldMat).xyz;

    float2 uv = uv0;
    uint animFlags = (uint)sheetOffsetTint.w;
    if ((animFlags & 128u) != 0u)
    {
        float3 viewVec = SafeNormalize(worldPos.xyz - cameraPos.xyz, float3(0.0, 0.0, 1.0));
        float3 worldN = SafeNormalize(output.normal, float3(0.0, 1.0, 0.0));
        float3 refl = reflect(viewVec, worldN);
        uv = refl.xy * 0.5 + float2(0.5, 0.5);
    }
    if ((animFlags & 1u) != 0u)
    {
        uv -= float2(0.5, 0.5);
        uv *= uvOffsetRot.w;
        float sr = sin(uvOffsetRot.z);
        float cr = cos(uvOffsetRot.z);
        uv = float2(uv.x * cr - uv.y * sr, uv.x * sr + uv.y * cr);
        uv += float2(0.5, 0.5) + uvOffsetRot.xy;
        uv = uv * lavaAndSheet.zw + sheetOffsetTint.xy;
    }

    output.uv0 = uv;
    output.uv1 = uv1;
    output.color = color;
    output.worldPos = worldPos.xyz;
    return output;
}

VsOut VsPreview(VsIn input)
{
    return ComputePreviewOut(input.position, input.normal, input.uv0, input.uv1, input.color, world);
}

VsOut VsPreviewInstanced(VsInInstanced input)
{
    float4x4 instWorld = float4x4(input.instRow0, input.instRow1, input.instRow2, input.instRow3);
    return ComputePreviewOut(input.position, input.normal, input.uv0, input.uv1, input.color * input.instTintFade, instWorld);
}

float4 PsPreview(VsOut input) : SV_Target
{
    uint animFlags = (uint)sheetOffsetTint.w;
    float2 sampleUv = input.uv0;
    if ((animFlags & 2u) != 0u)
    {
        float tLava = timeParams.x * lavaAndSheet.y;
        float waveScale = lavaAndSheet.x * 0.125;
        sampleUv.x += sin(tLava + input.uv0.y * 20.0) * 0.15 * waveScale;
        sampleUv.y += cos(tLava + input.uv0.x * 20.0) * 0.14 * waveScale;
    }

    float4 diff = ((animFlags & 16u) != 0u)
        ? diffuseTex.Sample(clampSampler, sampleUv)
        : diffuseTex.Sample(wrapSampler, sampleUv);
    if (layerColorDetail.w > 0.0 && diff.a < layerColorDetail.w)
    {
        discard;
    }

    float3 albedo = diff.rgb * input.color.rgb * layerColorDetail.rgb;
    float outAlpha = saturate(diff.a * input.color.a * sheetOffsetTint.z * extraParams.y);
    if (params.x >= 1.5)
    {
        return float4(saturate(albedo), outAlpha);
    }

    float3 lightVec = SafeNormalize(-lightDir.xyz, float3(0.45, 0.55, -0.70));
    float3 viewVec = cameraPos.xyz - input.worldPos;
    float viewDistSq = dot(viewVec, viewVec);
    float invViewDist = (viewDistSq > 1e-8) ? rsqrt(viewDistSq) : 0.0;
    float3 viewDir = (viewDistSq > 1e-8) ? (viewVec * invViewDist) : float3(0.0, 0.0, -1.0);
    float3 surfaceN = SafeNormalize(input.normal, float3(0.0, 1.0, 0.0));
    float3 baseColor = albedo;

    if ((animFlags & 4u) != 0u)
    {
        baseColor = saturate(albedo);
    }
    else if (params.x < 0.5)
    {
        if ((animFlags & 64u) != 0u)
        {
            float3 lgt = lightmapTex.Sample(clampSampler, input.uv1).rgb;
            baseColor = albedo * lgt * params.y;
        }
        else
        {
            baseColor = albedo;
        }

        if ((animFlags & 32u) != 0u)
        {
            float3 det = detailTex.Sample(wrapSampler, sampleUv * extraParams.x).rgb;
            baseColor *= det * 2.0;
        }

        if (envSkyTint.w > 0.5)
        {
            baseColor *= lerp(envSkyTint.rgb, envSunTint.rgb * envSunTint.w, 0.45);
        }

        if ((animFlags & 8u) != 0u || (input.color.a < 0.97 && abs(surfaceN.y) > 0.75))
        {
            float t = timeParams.x;
            float p1 = input.worldPos.x * 0.055 + input.worldPos.z * 0.038 + t * 1.45;
            float p2 = input.worldPos.x * -0.041 + input.worldPos.z * 0.062 - t * 1.15;
            float w1 = sin(p1);
            float w2 = cos(p2);
            float3 waterN = SafeNormalize(
                surfaceN + float3(w1 * 0.06 + w2 * 0.045, 0.0, w2 * 0.06 - w1 * 0.045),
                surfaceN);
            surfaceN = waterN;

            float ndv = saturate(dot(waterN, viewDir));
            float oneMinusNdv = 1.0 - ndv;
            float f2 = oneMinusNdv * oneMinusNdv;
            float fresnel = 0.04 + 0.96 * (f2 * f2);

            float3 skyReflect = (fogColor.a > 0.5)
                ? lerp(fogColor.rgb, float3(0.72, 0.84, 0.96), 0.35)
                : float3(0.55, 0.70, 0.86);

            float3 waterHalf = SafeNormalize(lightVec + viewDir, lightVec);
            float wndh = saturate(dot(waterN, waterHalf));
            float ws2 = wndh * wndh;
            float ws4 = ws2 * ws2;
            float ws8 = ws4 * ws4;
            float ws16 = ws8 * ws8;
            float waterSpec = (ws16 * ws16) * 0.55;
            float shimmerWave = 0.5 + 0.5 * (w1 * w2);
            float2 scrollUv = sampleUv + float2(t * 0.028, t * 0.018) + float2(w1, w2) * 0.012;
            float3 scrolledSample = diffuseTex.SampleLevel(wrapSampler, scrollUv, 0.0).rgb * input.color.rgb * layerColorDetail.rgb;
            float3 lgtScale = ((animFlags & 64u) != 0u)
                ? max(lightmapTex.Sample(clampSampler, input.uv1).rgb * params.y, 0.55)
                : float3(0.85, 0.85, 0.85);
            float3 waterBase = lerp(baseColor, scrolledSample * lgtScale, 0.42);

            float3 waterColor = lerp(waterBase, lerp(float3(0.42, 0.58, 0.76), skyReflect, fresnel), fresnel * 0.48);
            waterColor += float3(0.95, 0.97, 1.0) * (waterSpec + shimmerWave * 0.045);
            baseColor = saturate(waterColor);
        }
    }
    else
    {
        float3 n = surfaceN;
        float3 halfVec = SafeNormalize(lightVec + viewDir, lightVec);

        float hemiT = saturate(n.y * 0.5 + 0.5);
        float groundAo = lerp(0.70, 1.0, smoothstep(-0.35, 0.45, n.y));
        float3 hemiAmbient = lerp(float3(0.19, 0.20, 0.25), float3(0.44, 0.49, 0.58), hemiT) * groundAo;
        float ndl = saturate(dot(n, lightVec));
        float shadowContrast = lerp(0.84, 1.03, smoothstep(0.0, 0.52, ndl));
        float3 keyLight = float3(0.72, 0.68, 0.62) * ndl;
        if (envSkyTint.w > 0.5)
        {
            hemiAmbient *= envSkyTint.rgb;
            keyLight *= envSunTint.rgb * envSunTint.w;
        }

        float ndh = saturate(dot(n, halfVec));
        float s2 = ndh * ndh;
        float s4 = s2 * s2;
        float s8 = s4 * s4;
        float s16 = s8 * s8;
        float spec = (s16 * s16) * 0.22 * smoothstep(0.0, 0.2, ndl);
        float3 specColor = float3(1.0, 0.96, 0.90) * spec;

        baseColor = saturate(albedo * (hemiAmbient + keyLight) * shadowContrast + specColor);
    }

    if ((animFlags & 4u) == 0u)
    {
        uint lightCount = min((uint)max(gPointLightMeta.x, 0.0), 8u);
        if (lightCount > 0u)
        {
            float3 pointAccum = float3(0.0, 0.0, 0.0);
            [loop]
            for (uint i = 0u; i < lightCount; ++i)
            {
                float4 posRad = gPointLightPosRadius[i];
                float3 toLight = posRad.xyz - input.worldPos;
                float distSq = dot(toLight, toLight);
                float atten = saturate(1.0 - distSq * posRad.w);
                if (atten > 0.0)
                {
                    atten *= atten;
                    float ndlPoint = saturate(dot(surfaceN, toLight) * rsqrt(max(distSq, 1e-4)) * 0.70 + 0.30);
                    pointAccum += gPointLightColorIntensity[i].rgb * (atten * ndlPoint);
                }
            }
            baseColor = saturate(baseColor + albedo * pointAccum);
        }
    }

    if (fogColor.a > 0.5)
    {
        float dist = viewDistSq * invViewDist;
        float fogFactor = saturate((dist - fogParams.x) / max(1.0, fogParams.y - fogParams.x));
        baseColor = lerp(baseColor, fogColor.rgb, fogFactor);
    }
    return float4(saturate(baseColor), outAlpha);
}
)hlsl";

bool CreateTexture2DWithMips(ID3D11Device* device, const CpuTexture& cpu,
                             Microsoft::WRL::ComPtr<ID3D11Texture2D>& outTex,
                             Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outSrv) noexcept
{
    if (device == nullptr)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = cpu.width;
    td.Height = cpu.height;
    td.ArraySize = 1;
    td.Format = cpu.format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    if (!cpu.mips.empty())
    {
        td.MipLevels = static_cast<UINT>(cpu.mips.size());
        std::vector<D3D11_SUBRESOURCE_DATA> subresources(cpu.mips.size());
        for (std::size_t i = 0; i < cpu.mips.size(); ++i)
        {
            subresources[i].pSysMem = cpu.mips[i].pixels.data();
            subresources[i].SysMemPitch = cpu.mips[i].rowPitch;
        }
        if (FAILED(device->CreateTexture2D(&td, subresources.data(), &outTex)))
        {
            return false;
        }
    }
    else
    {
        td.MipLevels = 1;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = cpu.pixels.data();
        init.SysMemPitch = cpu.rowPitch;
        if (FAILED(device->CreateTexture2D(&td, &init, &outTex)))
        {
            return false;
        }
    }

    return SUCCEEDED(device->CreateShaderResourceView(outTex.Get(), nullptr, &outSrv));
}
} // namespace synaptix::render::scene_detail

namespace synaptix::render
{
using namespace scene_detail;

AssetPreviewScene::AssetPreviewScene(RenderDevice& device)
    : device_(device), registry_(device.Registry()), impl_(std::make_unique<Impl>())
{
    impl_->EnsureDefaultTextures();
    registry_->Register(this);
}

AssetPreviewScene::~AssetPreviewScene()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

core::Result<void> AssetPreviewScene::CreateShadersAndStates()
{
    if (gpu_ == nullptr)
    {
        gpu_ = std::make_unique<Gpu>();
    }
    ID3D11Device* device = NativeDevice(device_);
    auto vsBlobRes = CompileShader(kPreviewHlsl, "VsPreview", "vs_5_0");
    if (!vsBlobRes)
    {
        return vsBlobRes.GetError();
    }
    auto vsInstBlobRes = CompileShader(kPreviewHlsl, "VsPreviewInstanced", "vs_5_0");
    if (!vsInstBlobRes)
    {
        return vsInstBlobRes.GetError();
    }
    auto psBlobRes = CompileShader(kPreviewHlsl, "PsPreview", "ps_5_0");
    if (!psBlobRes)
    {
        return psBlobRes.GetError();
    }
    const auto& vsBlob = vsBlobRes.Value();
    const auto& vsInstBlob = vsInstBlobRes.Value();
    const auto& psBlob = psBlobRes.Value();
    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &gpu_->vs)) ||
        FAILED(device->CreateVertexShader(vsInstBlob->GetBufferPointer(), vsInstBlob->GetBufferSize(), nullptr,
                                          &gpu_->vsInstanced)) ||
        FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &gpu_->ps)))
    {
        return core::MakeError("AssetPreviewScene: shader creation failed");
    }

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PreviewVertex, px), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PreviewVertex, nx), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PreviewVertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PreviewVertex, lu), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, offsetof(PreviewVertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(layout, static_cast<UINT>(std::size(layout)), vsBlob->GetBufferPointer(),
                                         vsBlob->GetBufferSize(), &gpu_->inputLayout)))
    {
        return core::MakeError("AssetPreviewScene: input layout creation failed");
    }

    const D3D11_INPUT_ELEMENT_DESC instancedLayout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PreviewVertex, px), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PreviewVertex, nx), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PreviewVertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PreviewVertex, lu), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, offsetof(PreviewVertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INSTANCE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(EbpInstanceGpu, worldRow0),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(EbpInstanceGpu, worldRow1),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(EbpInstanceGpu, worldRow2),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(EbpInstanceGpu, worldRow3),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(EbpInstanceGpu, tintFade),
         D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(instancedLayout, static_cast<UINT>(std::size(instancedLayout)),
                                         vsInstBlob->GetBufferPointer(), vsInstBlob->GetBufferSize(),
                                         &gpu_->inputLayoutInstanced)))
    {
        return core::MakeError("AssetPreviewScene: instanced input layout creation failed");
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.ByteWidth = sizeof(PreviewConstants);
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbDesc, nullptr, &gpu_->constants)))
    {
        return core::MakeError("AssetPreviewScene: constant buffer creation failed");
    }
    D3D11_BUFFER_DESC matCbDesc{};
    matCbDesc.Usage = D3D11_USAGE_DYNAMIC;
    matCbDesc.ByteWidth = sizeof(MaterialAnimConstants);
    matCbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    matCbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&matCbDesc, nullptr, &gpu_->materialAnimCb)))
    {
        return core::MakeError("AssetPreviewScene: material animation constant buffer creation failed");
    }
    D3D11_BUFFER_DESC plCbDesc{};
    plCbDesc.Usage = D3D11_USAGE_DYNAMIC;
    plCbDesc.ByteWidth = sizeof(PointLightCBConstants);
    plCbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    plCbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&plCbDesc, nullptr, &gpu_->pointLightCb)))
    {
        return core::MakeError("AssetPreviewScene: point light constant buffer creation failed");
    }
    impl_->pointLightsDirty = true;
    gpu_->states.Init(device);
    return {};
}

core::Result<void> AssetPreviewScene::Initialize()
{
    if (auto res = CreateShadersAndStates(); !res)
    {
        return res;
    }
    if (!UploadGpuAssets())
    {
        return core::MakeError("AssetPreviewScene: GPU asset upload failed");
    }
    return {};
}

bool AssetPreviewScene::UploadGpuAssets()
{
    if (gpu_ == nullptr || device_.IsDeviceLost())
    {
        return false;
    }
    ID3D11Device* device = NativeDevice(device_);
    gpu_->textures.clear();
    gpu_->srvs.clear();
    gpu_->mapVb.Reset();
    gpu_->mapIb.Reset();
    gpu_->skyVb.Reset();
    gpu_->skyIb.Reset();
    gpu_->skyDomeVb.Reset();
    gpu_->skyDomeIb.Reset();
    gpu_->ebpVb.Reset();
    gpu_->ebpIb.Reset();
    gpu_->ebpInstanceVb.Reset();
    gpu_->ebpInstanceCap = 0;
    gpu_->charVb.Reset();
    gpu_->charIb.Reset();
    gpu_->animVb.Reset();
    gpu_->animIb.Reset();
    gpu_->effectVb.Reset();
    gpu_->effectIb.Reset();

    gpu_->textures.resize(impl_->textures.size());
    gpu_->srvs.resize(impl_->textures.size());
    for (std::size_t i = 0; i < impl_->textures.size(); ++i)
    {
        if (!CreateTexture2DWithMips(device, impl_->textures[i], gpu_->textures[i], gpu_->srvs[i]))
        {
            return false;
        }
    }

    const auto createBuffer = [&](const void* data, std::size_t bytes, UINT bindFlag,
                                  Microsoft::WRL::ComPtr<ID3D11Buffer>& out) -> bool
    {
        if (bytes == 0)
        {
            return true;
        }
        D3D11_BUFFER_DESC bd{};
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.ByteWidth = static_cast<UINT>(bytes);
        bd.BindFlags = bindFlag;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = data;
        return SUCCEEDED(device->CreateBuffer(&bd, &init, &out));
    };

    if (!createBuffer(impl_->mapVertices.data(), impl_->mapVertices.size() * sizeof(PreviewVertex), D3D11_BIND_VERTEX_BUFFER,
                      gpu_->mapVb) ||
        !createBuffer(impl_->mapIndices.data(), impl_->mapIndices.size() * sizeof(std::uint32_t), D3D11_BIND_INDEX_BUFFER,
                      gpu_->mapIb) ||
        !createBuffer(impl_->skyVertices.data(), impl_->skyVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->skyVb) ||
        !createBuffer(impl_->skyIndices.data(), impl_->skyIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->skyIb) ||
        !createBuffer(impl_->skyDomeVertices.data(), impl_->skyDomeVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->skyDomeVb) ||
        !createBuffer(impl_->skyDomeIndices.data(), impl_->skyDomeIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->skyDomeIb) ||
        !createBuffer(impl_->ebpVertices.data(), impl_->ebpVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->ebpVb) ||
        !createBuffer(impl_->ebpIndices.data(), impl_->ebpIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->ebpIb) ||
        !createBuffer(impl_->charVertices.data(), impl_->charVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->charVb) ||
        !createBuffer(impl_->charIndices.data(), impl_->charIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->charIb) ||
        !createBuffer(impl_->animVertices.data(), impl_->animVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->animVb) ||
        !createBuffer(impl_->animIndices.data(), impl_->animIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->animIb) ||
        !createBuffer(impl_->effectVertices.data(), impl_->effectVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, gpu_->effectVb) ||
        !createBuffer(impl_->effectIndices.data(), impl_->effectIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, gpu_->effectIb))
    {
        return false;
    }

    impl_->dirtyGpu = false;
    impl_->dirtyEffectGpu = false;
    impl_->pointLightsDirty = true;
    return true;
}

void AssetPreviewScene::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        gpu_->states.Shutdown();
    }
    gpu_.reset();
}

bool AssetPreviewScene::OnDeviceRestored(RenderDevice&)
{
    return Initialize().Ok();
}
} // namespace synaptix::render
