#include "assets/DdsFile.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::assets
{
const std::array<std::uint8_t, kDdsHeaderBytes> kDdsHeaderKey = {
    0x2E, 0x80, 0x4D, 0x76, 0x2E, 0xF8, 0xD1, 0xF0, 0xBD, 0x3F, 0x86, 0x81, 0x58, 0x2C, 0x3F, 0x3F, 0x2E, 0x2E, 0x67, 0x6F, 0x3F, 0x40,
    0x3F, 0x78, 0x3C, 0x3F, 0xF1, 0xC0, 0xA5, 0xF6, 0x3B, 0x9F, 0xC1, 0x20, 0x3F, 0xD7, 0xC8, 0xC1, 0xE9, 0x85, 0x86, 0xBD, 0xEF, 0x56,
    0x3F, 0xA1, 0xFB, 0x2E, 0x87, 0x86, 0x61, 0x4C, 0x21, 0x3B, 0x4E, 0xB4, 0x78, 0x57, 0xAE, 0x97, 0x3F, 0x2E, 0x4A, 0x2E, 0x3F, 0x4C,
    0x2E, 0x44, 0xCD, 0xC5, 0x5F, 0xE8, 0xE9, 0xEC, 0xEB, 0xBD, 0xBE, 0xBB, 0xF7, 0x6C, 0x2E, 0xF2, 0xE4, 0x2E, 0x3F, 0x3F, 0x97, 0x9F,
    0x9D, 0xB3, 0x21, 0xB9, 0x76, 0x65, 0x54, 0x3F, 0xE6, 0xF6, 0xC6, 0xF0, 0x79, 0xDB, 0xE2, 0xB2, 0x4B, 0x2E, 0x2E, 0xEB, 0xD3, 0xD3,
    0xCA, 0xAB, 0xEA, 0xC7, 0xED, 0x9C, 0xC7, 0xD9, 0xD0, 0x65, 0x48, 0xB4, 0xFA, 0x35, 0x2E, 0x2E, 0x6A, 0x9B};

namespace
{
constexpr std::uint32_t kMagic = MakeFourCC('D', 'D', 'S', ' ');

std::uint32_t U32(const std::uint8_t* header, std::size_t offset) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, header + offset, 4);
    return value;
}
} // namespace

void UnlockDdsHeader(std::span<std::uint8_t, kDdsHeaderBytes> header) noexcept
{
    for (std::size_t i = 0; i < kDdsHeaderBytes; ++i)
    {
        header[i] = static_cast<std::uint8_t>(header[i] ^ kDdsHeaderKey[i]);
    }
}

core::Result<DdsInfo> InspectDds(std::span<const std::uint8_t> file)
{
    if (file.size() < kDdsHeaderBytes)
    {
        return core::MakeError(std::format("DDS: {} bytes is shorter than the 128-byte header", file.size()));
    }
    std::array<std::uint8_t, kDdsHeaderBytes> header{};
    std::memcpy(header.data(), file.data(), kDdsHeaderBytes);
    DdsInfo info;
    if (U32(header.data(), 0) != kMagic)
    {
        UnlockDdsHeader(header);
        if (U32(header.data(), 0) != kMagic)
        {
            return core::MakeError("DDS: neither a plain nor a locked DDS header");
        }
        info.wasLocked = true;
    }
    if (U32(header.data(), 4) != 124)
    {
        return core::MakeError(std::format("DDS: header dwSize {} is not 124", U32(header.data(), 4)));
    }
    info.height = U32(header.data(), 12);
    info.width = U32(header.data(), 16);
    info.mipCount = std::max(1u, U32(header.data(), 28));
    const std::uint32_t pixelFlags = U32(header.data(), 80);
    info.fourCC = (pixelFlags & 0x4u) != 0 ? U32(header.data(), 84) : 0u;
    info.rgbBitCount = U32(header.data(), 88);
    info.rMask = U32(header.data(), 92);
    info.gMask = U32(header.data(), 96);
    info.bMask = U32(header.data(), 100);
    info.aMask = U32(header.data(), 104);
    info.cubeMap = (U32(header.data(), 112) & 0x200u) != 0;
    if (info.width == 0 || info.height == 0 || info.mipCount > 32)
    {
        return core::MakeError(std::format("DDS: invalid dimensions {}x{} or mip count {}", info.width, info.height, info.mipCount));
    }
    std::size_t blockBytes = 0;
    if (info.fourCC == MakeFourCC('D', 'X', 'T', '1'))
    {
        blockBytes = 8;
    }
    else if (info.fourCC == MakeFourCC('D', 'X', 'T', '2') || info.fourCC == MakeFourCC('D', 'X', 'T', '3') ||
             info.fourCC == MakeFourCC('D', 'X', 'T', '4') || info.fourCC == MakeFourCC('D', 'X', 'T', '5'))
    {
        blockBytes = 16;
    }
    else if (info.fourCC != 0 || info.rgbBitCount == 0 || info.rgbBitCount % 8 != 0)
    {
        return core::MakeError(std::format("DDS: unsupported pixel format (fourCC 0x{:08X}, {} bits)", info.fourCC, info.rgbBitCount));
    }
    std::uint64_t total = 0;
    for (std::uint32_t mip = 0; mip < info.mipCount; ++mip)
    {
        const std::uint64_t w = std::max(1u, info.width >> mip);
        const std::uint64_t h = std::max(1u, info.height >> mip);
        total += blockBytes != 0 ? std::max<std::uint64_t>(1, (w + 3) / 4) * std::max<std::uint64_t>(1, (h + 3) / 4) * blockBytes
                                 : w * h * (info.rgbBitCount / 8);
    }
    total *= info.cubeMap ? 6u : 1u;
    if (file.size() - kDdsHeaderBytes < total)
    {
        return core::MakeError(std::format("DDS: body {} bytes is shorter than the declared {} bytes", file.size() - kDdsHeaderBytes, total));
    }
    info.expectedDataBytes = static_cast<std::size_t>(total);
    return info;
}

std::vector<std::uint8_t> UnlockedCopy(std::span<const std::uint8_t> file)
{
    std::vector<std::uint8_t> copy(file.begin(), file.end());
    std::uint32_t magic = 0;
    if (copy.size() >= kDdsHeaderBytes && (std::memcpy(&magic, copy.data(), 4), magic != kMagic))
    {
        UnlockDdsHeader(std::span<std::uint8_t, kDdsHeaderBytes>(copy.data(), kDdsHeaderBytes));
    }
    return copy;
}
} // namespace synaptix::assets
