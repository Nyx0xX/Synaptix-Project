#pragma once

#include "core/Result.h"

#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::render
{
inline constexpr std::size_t kShoXorKeyLength = 0x89u;

struct ShoShaderSplitResult
{
    std::string vertexShader;
    std::string pixelShader;
    std::string fxShader;
    std::uint32_t vertexStartLine = 0;
    std::uint32_t pixelStartLine = 0;
    bool decryptedFromSho = false;
};

// Decrypts native R3Engine .sho bytes using the 137-byte periodic XOR table (sub_922AA0, RF_Online_415.bin.c:808876).
[[nodiscard]] std::vector<std::uint8_t> DecryptShoBytes(std::span<const std::uint8_t> encryptedBytes);
// Splits decrypted/plain shader source on [vertex shader], [pixel shader], and //fx shader// blocks (sub_922AA0).
[[nodiscard]] ShoShaderSplitResult SplitShoShaderText(std::string_view text, bool wasEncryptedSho = false);
// Loads <stem>.sho (or literal path fallback), decrypts if .sho, and splits shader sections (sub_922AA0).
[[nodiscard]] core::Result<ShoShaderSplitResult> LoadEncryptedShoShader(const std::filesystem::path& shaderPath);
inline constexpr std::string_view kBuiltinHlsl = R"hlsl(
struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

FullscreenOut VsFullscreen(uint id : SV_VertexID)
{
    FullscreenOut output;
    float2 uv = float2((id << 1) & 2, id & 2);
    output.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    output.uv = uv;
    return output;
}

Texture2D sourceTexture : register(t0);
SamplerState sourceSampler : register(s0);

float4 PsBlit(FullscreenOut input) : SV_Target
{
    return sourceTexture.Sample(sourceSampler, input.uv);
}

float4 PsChecker(FullscreenOut input) : SV_Target
{
    uint2 cell = uint2(input.position.xy) / 32;
    float shade = ((cell.x + cell.y) & 1) != 0 ? 0.20 : 0.10;
    return float4(shade, shade, shade * 1.25, 1.0);
}

struct TriangleIn
{
    float3 position : POSITION;
    float4 color : COLOR0;
};

struct TriangleOut
{
    float4 position : SV_Position;
    float4 color : COLOR0;
};

TriangleOut VsTriangle(TriangleIn input)
{
    TriangleOut output;
    output.position = float4(input.position, 1.0);
    output.color = input.color;
    return output;
}

float4 PsTriangle(TriangleOut input) : SV_Target
{
    return input.color;
}
)hlsl";

[[nodiscard]] core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> CompileShader(std::string_view source,
                                                                           const char* entryPoint,
                                                                           const char* target);
} // namespace synaptix::render
