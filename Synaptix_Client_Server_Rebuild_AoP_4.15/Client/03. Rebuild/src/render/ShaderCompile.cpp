#include "render/ShaderCompile.h"

#include "core/File.h"

#include <array>
#include <format>
#include <optional>
#include <string>

namespace synaptix::render
{
namespace
{
// 1:1 sub_922AA0 (RF_Online_415.bin.c:808876-808880): 134 bytes of unk_B1A260 + 3 zero padding bytes (period 0x89).
inline constexpr std::array<std::uint8_t, kShoXorKeyLength> kShoXorKey = {
    0x2Eu, 0x80u, 0x4Du, 0x76u, 0x2Eu, 0xF8u, 0xD1u, 0xF0u, 0xBDu, 0x3Fu, 0x86u, 0x81u, 0x58u, 0x2Cu, 0x3Fu, 0x3Fu,
    0x2Eu, 0x2Eu, 0x67u, 0x6Fu, 0x3Fu, 0x40u, 0x3Fu, 0x78u, 0x3Cu, 0x3Fu, 0xF1u, 0xC0u, 0xA5u, 0xF6u, 0x3Bu, 0x9Fu,
    0xC1u, 0x20u, 0x3Fu, 0xD7u, 0xC8u, 0xC1u, 0xE9u, 0x85u, 0x86u, 0xBDu, 0xEFu, 0x56u, 0x3Fu, 0xA1u, 0xFBu, 0x2Eu,
    0x87u, 0x86u, 0x61u, 0x4Cu, 0x21u, 0x3Bu, 0x4Eu, 0xB4u, 0x78u, 0x57u, 0xAEu, 0x97u, 0x3Fu, 0x2Eu, 0x4Au, 0x2Eu,
    0x3Fu, 0x4Cu, 0x2Eu, 0x44u, 0xCDu, 0xC5u, 0x5Fu, 0xE8u, 0xE9u, 0xECu, 0xEBu, 0xBDu, 0xBEu, 0xBBu, 0xF7u, 0x6Cu,
    0x2Eu, 0xF2u, 0xE4u, 0x2Eu, 0x3Fu, 0x3Fu, 0x97u, 0x9Fu, 0x9Du, 0xB3u, 0x21u, 0xB9u, 0x76u, 0x65u, 0x54u, 0x3Fu,
    0xE6u, 0xF6u, 0xC6u, 0xF0u, 0x79u, 0xDBu, 0xE2u, 0xB2u, 0x4Bu, 0x2Eu, 0x2Eu, 0xEBu, 0xD3u, 0xD3u, 0xCAu, 0xABu,
    0xEAu, 0xC7u, 0xEDu, 0x9Cu, 0xC7u, 0xD9u, 0xD0u, 0x65u, 0x48u, 0xB4u, 0xFAu, 0x35u, 0x2Eu, 0x2Eu, 0x6Au, 0x9Bu,
    0xAFu, 0x7Eu, 0xD6u, 0xB7u, 0x79u, 0x00u, 0x00u, 0x00u, 0x00u,
};

std::uint32_t CountNewlinesBefore(std::string_view full, std::size_t pos) noexcept
{
    std::uint32_t count = 0;
    const std::size_t limit = (pos <= full.size()) ? pos : full.size();
    for (std::size_t i = 0; i < limit; ++i)
    {
        if (full[i] == '\n')
        {
            ++count;
        }
    }
    return count;
}
} // namespace

std::vector<std::uint8_t> DecryptShoBytes(std::span<const std::uint8_t> encryptedBytes)
{
    std::vector<std::uint8_t> out(encryptedBytes.size());
    for (std::size_t i = 0; i < encryptedBytes.size(); ++i)
    {
        out[i] = static_cast<std::uint8_t>(encryptedBytes[i] ^ kShoXorKey[i % kShoXorKeyLength]);
    }
    return out;
}

ShoShaderSplitResult SplitShoShaderText(std::string_view text, bool wasEncryptedSho)
{
    ShoShaderSplitResult result{};
    result.decryptedFromSho = wasEncryptedSho;

    constexpr std::string_view kVsTag = "[vertex shader]";
    constexpr std::string_view kPsTag = "[pixel shader]";
    constexpr std::string_view kFxTag = "//fx shader//";

    struct Marker
    {
        std::size_t tagPos;
        std::size_t bodyStart;
        std::uint32_t kind; // 0=vs, 1=ps, 2=fx
    };
    std::array<Marker, 3> markers{};
    std::size_t markerCount = 0;

    auto addMarker = [&](std::string_view tag, std::uint32_t kind)
    {
        const std::size_t pos = text.find(tag);
        if (pos != std::string_view::npos)
        {
            std::size_t body = pos + tag.size();
            while (body < text.size() && (text[body] == '\r' || text[body] == '\n'))
            {
                ++body;
            }
            markers[markerCount++] = Marker{pos, body, kind};
        }
    };
    addMarker(kVsTag, 0u);
    addMarker(kPsTag, 1u);
    addMarker(kFxTag, 2u);

    for (std::size_t i = 0; i < markerCount; ++i)
    {
        std::size_t endPos = text.size();
        for (std::size_t j = 0; j < markerCount; ++j)
        {
            if (markers[j].tagPos > markers[i].bodyStart && markers[j].tagPos < endPos)
            {
                endPos = markers[j].tagPos;
            }
        }
        const std::string_view slice = text.substr(markers[i].bodyStart, endPos - markers[i].bodyStart);
        if (markers[i].kind == 0u)
        {
            result.vertexShader.assign(slice);
            result.vertexStartLine = CountNewlinesBefore(text, markers[i].bodyStart);
        }
        else if (markers[i].kind == 1u)
        {
            result.pixelShader.assign(slice);
            result.pixelStartLine = CountNewlinesBefore(text, markers[i].bodyStart);
        }
        else
        {
            result.fxShader.assign(slice);
        }
    }
    return result;
}

core::Result<ShoShaderSplitResult> LoadEncryptedShoShader(const std::filesystem::path& shaderPath)
{
    std::filesystem::path shoPath = shaderPath;
    shoPath.replace_extension(".sho");

    bool usedSho = false;
    std::optional<core::MappedFile> file;
    if (auto f = core::MappedFile::Open(shoPath))
    {
        file = std::move(f).TakeValue();
        usedSho = true;
    }
    else if (auto fallback = core::MappedFile::Open(shaderPath))
    {
        file = std::move(fallback).TakeValue();
        usedSho = (shaderPath.extension() == ".sho" || shaderPath.extension() == ".SHO");
    }
    else
    {
        return core::MakeError(std::format("LoadEncryptedShoShader: failed to open {} or {}", shoPath.string(),
                                           shaderPath.string()));
    }

    const std::span<const std::uint8_t> raw = file->Bytes();
    if (usedSho)
    {
        const std::vector<std::uint8_t> decrypted = DecryptShoBytes(raw);
        return SplitShoShaderText(
            std::string_view(reinterpret_cast<const char*>(decrypted.data()), decrypted.size()), true);
    }
    return SplitShoShaderText(std::string_view(reinterpret_cast<const char*>(raw.data()), raw.size()), false);
}

core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> CompileShader(std::string_view source, const char* entryPoint,
                                                             const char* target)
{
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), "builtin.hlsl", nullptr, nullptr, entryPoint, target,
                                  flags, 0, &code, &errors);
    if (FAILED(hr))
    {
        std::string detail;
        if (errors != nullptr)
        {
            detail.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        }
        return core::MakeError(std::format("D3DCompile {} ({}) failed (HRESULT 0x{:08X}): {}", entryPoint, target,
                                           static_cast<unsigned>(hr), detail));
    }
    return code;
}
} // namespace synaptix::render
