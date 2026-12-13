#pragma once

namespace Synaptix::Client::Renderer {

// Evaluate the material after the game's vertex transform. Reconstructing the
// local-to-view basis per triangle also works for animated rigid submeshes.
inline constexpr char kMantaPixelShader[] = R"(
Texture2D baseMap : register(t0);
Texture2D normalMap : register(t2);
Texture2D surfaceMap : register(t3);
SamplerState surfaceSampler : register(s0);
cbuffer MaterialView : register(b0) {
    row_major float4x4 inverseProjection;
    float4 fogColor;
    float4 fogParams;
};
struct Input {
    float2 uv : TEXCOORD0;
    float3 local : TEXCOORD1;
    float3 normal : TEXCOORD2;
    float3 tangent : TEXCOORD3;
    float4 clipPos : TEXCOORD4;
    float4 screen : SV_POSITION;
};
float3 unit(float3 v) { return v * rsqrt(max(dot(v,v), 1e-18)); }
float4 main(Input i) : SV_TARGET {
    float4 base = baseMap.Sample(surfaceSampler, i.uv);
    float3 mask = surfaceMap.Sample(surfaceSampler, i.uv).rgb;
    float3 bump = normalMap.Sample(surfaceSampler, i.uv).xyz * 2 - 1;
    bump.y = -bump.y; // exported V is inverted relative to the Blender normal map
    float4 homogeneous = mul(i.clipPos, inverseProjection);
    float3 view = homogeneous.xyz / (abs(homogeneous.w) > 1e-6 ? homogeneous.w : 1.0);
    float3 dx = ddx(i.local), dy = ddy(i.local);
    float3 cx = ddx(view), cy = ddy(view);
    float3 localZ = unit(cross(dx,dy)), viewZ = unit(cross(cx,cy));
    float3 localX = unit(dx), viewX = unit(cx);
    float3 localY = cross(localZ,localX), viewY = cross(viewZ,viewX);
    float2 du = ddx(i.uv), dv = ddy(i.uv);
    float det = du.x*dv.y-du.y*dv.x;
    float hand = det < 0 ? -1 : 1;
    float3 N = dot(i.normal,i.normal) > .01 ? unit(i.normal) : localZ;
    float3 T = dot(i.tangent,i.tangent) > .01 ? i.tangent : (dx*dv.y-dy*du.y)*hand;
    T = unit(T-N*dot(N,T));
    float3 B = cross(N,T);
    B *= dot(B,(dy*du.x-dx*dv.x)*hand) < 0 ? -1 : 1;
    float3 mapped = unit(N*bump.z + T*bump.x + B*bump.y);
    float3 n = unit(viewX*dot(mapped,localX) + viewY*dot(mapped,localY) + viewZ*dot(mapped,localZ));
    float3 tangent = unit(viewX*dot(T,localX) + viewY*dot(T,localY) + viewZ*dot(T,localZ));
    float3 V = unit(-view);
    n *= dot(n,V) < 0 ? -1 : 1;
    float3 L = unit(float3(-.48,.67,-.72));
    float3 H = unit(V+L);
    float nl = saturate(dot(n,L)), nv = saturate(dot(n,V)), nh = saturate(dot(n,H));
    float rough = clamp(mask.g,.13,.90);
    float at = max(.06,rough*.84), ab = max(.035,rough*.35);
    float ht = dot(H,tangent)/at, hb = dot(H,unit(cross(n,tangent)))/ab;
    float lobe = exp(-min(64.0,(ht*ht+hb*hb)/max(.02,nh*nh)));
    float fresnel = pow(1-saturate(dot(V,H)),5);
    float3 f0 = lerp(float3(.045,.045,.045),base.rgb,mask.r);
    float3 spec = lerp(f0,float3(1,1,1),fresnel) * lobe * nl / max(.15,4*at*ab);
    float3 rim = float3(.055,.56,.74)*pow(1-nv,3.6)*(.14+.48*mask.r);
    float3 lit = base.rgb*(.38+.71*nl) + spec + rim + 1.45*mask.b*base.rgb;
    float z = abs(view.z);
    float fog = 1;
    if (fogParams.w == 1) fog = exp(-fogParams.z*z);
    if (fogParams.w == 2) fog = exp(-pow(fogParams.z*z,2));
    if (fogParams.w == 3) fog = saturate((fogParams.y-z)/max(.0001,fogParams.y-fogParams.x));
    return float4(lerp(fogColor.rgb,lit,saturate(fog)),base.a);
}
)";

} // namespace Synaptix::Client::Renderer
