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
                                     bool mantaMaterial = false);

bool TranslateD3D9PixelShaderToHlsl(const DWORD* tokens,
                                    size_t dwordCount,
                                    std::string& outHlsl,
                                    std::string* outError = nullptr,
                                    uint32_t* outMaxConstVecs = nullptr);

} // namespace Synaptix::Client::Renderer
