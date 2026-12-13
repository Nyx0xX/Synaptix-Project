#pragma once

#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace synaptix::render
{
[[nodiscard]] std::uint32_t Crc32(std::span<const std::uint8_t> data) noexcept;
[[nodiscard]] std::uint32_t Adler32(std::span<const std::uint8_t> data) noexcept;
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePng(std::uint32_t width, std::uint32_t height,
                                                                std::span<const std::uint8_t> rgba);
[[nodiscard]] core::Result<void> WritePng(const std::filesystem::path& path, std::uint32_t width,
                                          std::uint32_t height, std::span<const std::uint8_t> rgba);
} // namespace synaptix::render
