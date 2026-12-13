#pragma once

#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace synaptix::data
{
inline constexpr std::size_t kEdfMagicSize = 29;
inline constexpr std::size_t kEdfKeySize = 256;

struct EdfDecoded
{
    std::array<std::uint8_t, kEdfMagicSize> magic{};
    std::vector<std::uint8_t> payload;
    std::size_t trailingBytes = 0;
};

// Layout: magic[29], u32 payloadLength, payload, key[256]. Bytes after the key are counted, not an error.
[[nodiscard]] core::Result<EdfDecoded> DecodeEdf(std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<EdfDecoded> LoadEdf(const std::filesystem::path& path);

// Inverse of DecodeEdf; workingKey is the restored key (what the payload cipher uses).
[[nodiscard]] std::vector<std::uint8_t> EncodeEdf(std::span<const std::uint8_t> payload,
                                                  const std::array<std::uint8_t, kEdfKeySize>& workingKey,
                                                  const std::array<std::uint8_t, kEdfMagicSize>& magic);
} // namespace synaptix::data
