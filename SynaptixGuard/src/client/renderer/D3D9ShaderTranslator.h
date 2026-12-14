#pragma once

#include "renderer/D3D11Types.h"
#include <d3d9.h>
#include <cstdint>
#include <string>
#include <vector>

namespace Synaptix::Client::Renderer {

using Synaptix::Renderer::VertexLayoutDesc;

struct ShaderStageSemantic {
    uint8_t usage = 0;      // D3DDECLUSAGE
    uint8_t usageIndex = 0; // semantic index
};

struct CrowdBaseLayout {
    uint8_t count = 100u;       // Compact base float4 slot count (1..100)
    uint8_t isIdentity = 1u;    // 1 = contiguous c[0..count-1], 0 = sparse remap via regs[0..count-1]
    uint8_t regs[100]{};        // regs[i] = original D3D9 c[r] index for compact slot i
    uint64_t regMaskLo = ~0ull; // bit r (0..63) set if c[r] is read
    uint64_t regMaskHi = 0xFFFFFFFFFull; // bit (r-64) (64..99) set if c[r] is read
};

uint64_t ComputeShaderLayoutSignature(const VertexLayoutDesc& layout);
uint64_t ComputeSemanticsHash(const std::vector<ShaderStageSemantic>& semantics);

std::vector<ShaderStageSemantic> FixedFunctionPixelInputSemantics();

bool ExtractD3D9PixelShaderInputs(const DWORD* tokens,
                                  size_t dwordCount,
                                  std::vector<ShaderStageSemantic>& outInputs,
                                  std::string* outError = nullptr);

bool TranslateD3D9VertexShaderToHlsl(const DWORD* tokens,
                                     size_t dwordCount,
                                     const VertexLayoutDesc& layout,
                                     const std::vector<ShaderStageSemantic>& psInputs,
                                     std::string& outHlsl,
                                     std::string* outError = nullptr,
                                     uint32_t* outMaxConstVecs = nullptr,
                                     bool mantaMaterial = false,
                                     bool crowdInstanced = false,
                                     CrowdBaseLayout* outCrowdBaseLayout = nullptr);

bool TranslateD3D9PixelShaderToHlsl(const DWORD* tokens,
                                    size_t dwordCount,
                                    std::string& outHlsl,
                                    std::string* outError = nullptr,
                                    uint32_t* outMaxConstVecs = nullptr);

} // namespace Synaptix::Client::Renderer
