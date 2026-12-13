#pragma once

#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::assets
{
inline constexpr std::size_t kDdsHeaderBytes = 128;

// The fixed 128-byte key that XOR-locks the first 128 bytes of most .rft/.dds bodies (copied from the Blender add-on
// rf_shared.py:26-39; confirmed on 5,096 shipped bodies, evidence/GM-2/characters/textures_survey.txt).
extern const std::array<std::uint8_t, kDdsHeaderBytes> kDdsHeaderKey;

struct DdsInfo
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mipCount = 1;
    std::uint32_t fourCC = 0; // 0 when uncompressed
    std::uint32_t rgbBitCount = 0;
    std::uint32_t rMask = 0, gMask = 0, bMask = 0, aMask = 0;
    bool wasLocked = false;
    bool cubeMap = false;
    std::size_t dataOffset = kDdsHeaderBytes;
    std::size_t expectedDataBytes = 0; // bodies may carry more (missing mip levels; R-XREF-01 #14)
};

[[nodiscard]] constexpr std::uint32_t MakeFourCC(char a, char b, char c, char d) noexcept
{
    return static_cast<std::uint32_t>(static_cast<std::uint8_t>(a)) | (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16) | (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24);
}

// Locking and unlocking are the same XOR.
void UnlockDdsHeader(std::span<std::uint8_t, kDdsHeaderBytes> header) noexcept;
// Accepts a plain ("DDS ") or a locked header; never modifies the input.
[[nodiscard]] core::Result<DdsInfo> InspectDds(std::span<const std::uint8_t> file);
// A copy with the header unlocked (unchanged when already plain).
[[nodiscard]] std::vector<std::uint8_t> UnlockedCopy(std::span<const std::uint8_t> file);
} // namespace synaptix::assets
