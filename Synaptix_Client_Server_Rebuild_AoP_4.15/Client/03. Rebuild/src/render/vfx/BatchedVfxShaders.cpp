#include "render/vfx/BatchedVfxInternal.h"

namespace synaptix::render::vfx_detail
{
const char* const kVfxShaderSource = R"(
cbuffer VfxSceneCB : register(b0)
{
    row_major float4x4 uViewProj;
    float3 uCamRight;
    uint uInstanceOffset;
    float3 uCamUp;
    float uHasVfxTex;
};

struct VfxInstance
{
    float3 pos;
    float size;
    float4 color;
    uint kind;
    float progress;
    float pad0;
    float pad1;
};

StructuredBuffer<VfxInstance> gInstances : register(t0);
Texture2D<float4> gVfxTex : register(t1);
SamplerState gVfxSamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint kind : TEXCOORD1;
    nointerpolation float progress : TEXCOORD2;
};

VSOut vs_main(uint vertId : SV_VertexID, uint instId : SV_InstanceID)
{
    static const float2 kCorners[4] = {
        float2(-1.0f, -1.0f),
        float2( 1.0f, -1.0f),
        float2( 1.0f,  1.0f),
        float2(-1.0f,  1.0f)
    };
    static const float2 kUvs[4] = {
        float2(0.0f, 1.0f),
        float2(1.0f, 1.0f),
        float2(1.0f, 0.0f),
        float2(0.0f, 0.0f)
    };

    VfxInstance inst = gInstances[instId + uInstanceOffset];
    float2 c = kCorners[vertId];
    float3 worldPos;
    if (inst.kind == 2u || inst.kind == 3u || inst.kind == 6u || inst.kind == 7u || inst.kind == 8u ||
        inst.kind == 9u || inst.kind == 10u)
    {
        float scale = (inst.kind == 3u) ? (inst.size * (0.5f + 0.75f * inst.progress))
                    : (inst.kind == 8u) ? (inst.size * (0.25f + 1.15f * inst.progress))
                    : inst.size;
        float yLift = (inst.kind == 9u) ? 0.03f
                    : (inst.kind == 10u) ? 0.09f
                    : ((inst.kind >= 6u) ? 0.08f : 0.05f);
        worldPos = inst.pos + float3(c.x * scale, yLift, c.y * scale);
    }
    else if (inst.kind == 4u || inst.kind == 5u || inst.kind == 11u || inst.kind == 13u)
    {
        float scale = (inst.kind == 11u || inst.kind == 13u) ? inst.size : (inst.size * (1.0f - 0.35f * inst.progress));
        float lengthScale = (inst.pad1 > 0.001f) ? inst.pad1 : 1.0f;
        float2 localC = float2(c.x * lengthScale, c.y);
        float s = sin(inst.pad0);
        float cs = cos(inst.pad0);
        float2 rotC = float2(localC.x * cs - localC.y * s,
                             localC.x * s + localC.y * cs);
        worldPos = inst.pos + uCamRight * (rotC.x * scale) + uCamUp * (rotC.y * scale);
    }
    else if (inst.kind == 12u)
    {
        float scale = inst.size * (0.90f + 0.15f * sin(inst.progress * 6.2831853f));
        worldPos = inst.pos + uCamRight * (c.x * scale) + uCamUp * (c.y * scale);
    }
    else
    {
        float scale = inst.size * (1.0f - 0.35f * inst.progress);
        worldPos = inst.pos + uCamRight * (c.x * scale) + uCamUp * (c.y * scale);
    }

    VSOut o;
    o.pos = mul(float4(worldPos, 1.0f), uViewProj);
    o.uv = kUvs[vertId];
    o.color = inst.color;
    o.kind = inst.kind;
    o.progress = inst.progress;
    return o;
}

float4 ps_main(VSOut input) : SV_TARGET
{
    float2 p = input.uv * 2.0f - 1.0f;
    float r = length(p);
    if (input.kind != 5u && input.kind != 11u && input.kind != 13u && r > 1.0f)
    {
        discard;
    }

    float fade = saturate(1.0f - input.progress);
    float alpha = 0.0f;
    float coreBloom = 0.0f;
    if (input.kind == 3u)
    {
        float dOuter = (r - 0.78f) / 0.075f;
        float outerRing = exp(-dOuter * dOuter);
        float dInner = (r - 0.50f) / 0.09f;
        float innerRing = exp(-dInner * dInner) * 0.45f;
        float edgeFalloff = smoothstep(1.0f, 0.88f, r);
        float ring = saturate(outerRing + innerRing) * edgeFalloff;
        alpha = ring * fade * 0.95f;
        coreBloom = outerRing * 0.35f * fade;
    }
    else if (input.kind == 2u)
    {
        float glow = pow(saturate(1.0f - r), 2.2f);
        float pulse = 0.78f + 0.22f * sin(input.progress * 12.5663706f);
        alpha = glow * fade * pulse * 0.6f;
    }
    else if (input.kind == 0u)
    {
        float halo = exp(-r * r * 4.5f);
        float hotCore = exp(-r * r * 18.0f);
        float life = 0.4f + 0.6f * fade;
        alpha = saturate(halo + hotCore * 0.6f) * life;
        coreBloom = hotCore * life * 1.15f;
    }
    else if (input.kind == 4u)
    {
        float streak = exp(-abs(p.y) * 3.5f) * saturate(1.0f - abs(p.x));
        float core = exp(-r * r * 3.5f);
        float hotSpine = exp(-abs(p.y) * 11.0f) * saturate(1.0f - abs(p.x) * 0.85f);
        float hotCore = exp(-r * r * 14.0f);
        alpha = saturate(streak * 0.85f + core * 0.45f) * fade;
        coreBloom = saturate(hotSpine * 0.75f + hotCore * 0.85f) * fade * 1.05f;
    }
    else if (input.kind == 5u)
    {
        float alongMask = smoothstep(1.0f, 0.55f, abs(p.x));
        float crossCore = exp(-abs(p.y) * 6.5f);
        float crossSheath = exp(-abs(p.y) * 2.4f) * smoothstep(1.0f, 0.70f, abs(p.y));
        float localTrail = saturate(1.0f - input.progress - 0.12f * p.x);
        float taper = localTrail * sqrt(localTrail);
        alpha = saturate(crossSheath * 0.85f + crossCore * 0.55f) * alongMask * taper;
        coreBloom = crossCore * alongMask * taper * fade * 1.15f;
    }
    else if (input.kind == 6u)
    {
        float dOuter = (r - 0.88f) / 0.042f;
        float outerRing = exp(-dOuter * dOuter);
        float dInner = (r - 0.68f) / 0.036f;
        float innerRing = exp(-dInner * dInner) * 0.65f;
        float cardinal = saturate(1.0f - min(abs(p.x), abs(p.y)) / 0.065f) *
                         smoothstep(0.62f, 0.70f, r) * smoothstep(0.98f, 0.90f, r);
        float pulse = 0.84f + 0.16f * sin(input.progress * 6.2831853f);
        float edgeMask = smoothstep(1.0f, 0.95f, r);
        alpha = saturate(outerRing + innerRing + cardinal * 0.95f + smoothstep(0.68f, 0.0f, r) * 0.10f) *
                pulse * edgeMask * 0.95f;
        coreBloom = saturate(outerRing * 0.45f + cardinal * 0.40f) * pulse;
    }
    else if (input.kind == 7u)
    {
        float dRim = (r - 0.92f) / 0.038f;
        float rim = exp(-dRim * dRim);
        float ang = atan2(p.y, p.x) + input.progress * 6.2831853f;
        float dashWave = smoothstep(0.05f, 0.25f, sin(ang * 12.0f));
        float dDash = (r - 0.74f) / 0.055f;
        float dashes = exp(-dDash * dDash) * dashWave * 0.85f;
        float warnPulse = 0.72f + 0.28f * sin(input.progress * 18.849556f);
        float fill = smoothstep(0.92f, 0.15f, r) * (0.12f + 0.14f * saturate(input.progress));
        float edgeMask = smoothstep(1.0f, 0.96f, r);
        alpha = saturate(rim + dashes + fill) * warnPulse * edgeMask * 0.95f;
        coreBloom = saturate(rim * 0.55f + dashes * 0.40f) * warnPulse;
    }
    else if (input.kind == 8u)
    {
        float dShock = (r - 0.84f) / 0.075f;
        float shockRim = exp(-dShock * dShock);
        float dTrail = (r - 0.62f) / 0.11f;
        float trailRim = exp(-dTrail * dTrail) * 0.60f;
        float coreGlow = exp(-r * r * 3.8f) * saturate(1.0f - input.progress * 0.85f);
        float edgeMask = smoothstep(1.0f, 0.92f, r);
        alpha = saturate(shockRim + trailRim + coreGlow * 0.85f) * fade * edgeMask;
        coreBloom = saturate(shockRim * 0.95f + coreGlow * 1.15f) * fade;
    }
    else if (input.kind == 9u)
    {
        float falloff = exp(-r * r * 3.8f) * smoothstep(1.0f, 0.72f, r);
        alpha = saturate(falloff * input.color.a * fade);
        coreBloom = 0.0f;
    }
    else if (input.kind == 10u)
    {
        float dRim = (r - 0.86f) / 0.055f;
        float rim = exp(-dRim * dRim);
        float ang = atan2(p.y, p.x) + input.progress * 6.2831853f + (1.0f - r) * 5.2f;
        float arms = smoothstep(-0.15f, 0.65f, sin(ang * 4.0f)) *
                     smoothstep(0.95f, 0.15f, r) * smoothstep(0.05f, 0.25f, r);
        float interior = smoothstep(0.90f, 0.12f, r) * 0.35f;
        float pulse = 0.85f + 0.15f * sin(input.progress * 6.2831853f);
        float edgeMask = smoothstep(1.0f, 0.92f, r);
        alpha = saturate(rim * 0.95f + arms * 0.70f + interior) * pulse * edgeMask;
        coreBloom = saturate(rim * 0.70f + arms * 0.45f) * pulse;
    }
    else if (input.kind == 11u)
    {
        float alongFade = smoothstep(1.0f, 0.35f, abs(p.x));
        float crossCore = exp(-p.y * p.y * 5.2f);
        float shimmer = 0.75f + 0.25f * sin(input.progress * 6.2831853f);
        alpha = alongFade * crossCore * shimmer;
        coreBloom = crossCore * alongFade * 0.28f;
    }
    else if (input.kind == 12u)
    {
        // Weapon talic enchantment corona + core rune flicker (sub_454800)
        float ang = atan2(p.y, p.x) + input.progress * 6.2831853f;
        float rays = 0.78f + 0.22f * sin(ang * 4.0f);
        float aura = pow(saturate(1.0f - r), 1.85f) * rays;
        float hotCore = exp(-r * r * 12.0f);
        alpha = saturate(aura * 0.85f + hotCore * 0.65f);
        coreBloom = hotCore * 1.10f;
    }
    else if (input.kind == 13u)
    {
        // MAU booster/thruster plasma exhaust plume (sub_457F10)
        float along = smoothstep(1.0f, 0.12f, abs(p.x));
        float radial = exp(-p.y * p.y * 4.4f);
        float nozzleHot = exp(-((p.x + 0.25f) * (p.x + 0.25f) * 3.5f + p.y * p.y * 9.0f));
        float pulse = 0.84f + 0.16f * sin(input.progress * 12.5663706f);
        alpha = saturate(along * radial * 0.85f + nozzleHot * 0.75f) * pulse;
        coreBloom = nozzleHot * 1.20f * pulse;
    }
    else
    {
        float spark = pow(saturate(1.0f - r), 1.6f);
        float hotCore = exp(-r * r * 16.0f);
        alpha = saturate(spark + hotCore * 0.5f) * fade;
        coreBloom = hotCore * fade * 1.25f;
    }

    float3 rgb = input.color.rgb;
    if (uHasVfxTex > 0.5f && input.kind < 6u)
    {
        float spinRate = (input.kind == 5u) ? 0.0f : ((input.kind == 3u) ? 3.14159265f : 6.2831853f);
        float angle = input.progress * spinRate;
        float s = sin(angle);
        float c = cos(angle);
        float2 centeredUv = input.uv - float2(0.5f, 0.5f);
        float2 rotUv = float2(centeredUv.x * c - centeredUv.y * s,
                              centeredUv.x * s + centeredUv.y * c) + float2(0.5f, 0.5f);
        float4 tex = gVfxTex.Sample(gVfxSamp, rotUv);
        float texLum = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
        rgb = input.color.rgb * lerp(float3(1.0f, 1.0f, 1.0f), tex.rgb * 1.4f, 0.65f);
        alpha *= lerp(0.55f, saturate(texLum * 1.35f), 0.75f);
    }

    rgb += float3(1.0f, 0.96f, 0.90f) * coreBloom;
    float finalAlpha = (input.kind == 9u) ? saturate(alpha) : (input.color.a * saturate(alpha));
    return float4(rgb, finalAlpha);
}
)";
} // namespace synaptix::render::vfx_detail
