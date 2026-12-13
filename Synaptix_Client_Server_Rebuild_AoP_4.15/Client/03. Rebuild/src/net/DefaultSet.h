#pragma once

#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace synaptix::net
{
inline constexpr std::size_t kDefaultSetSize = 93; // 0x5D (RF_Online_415.bin.c:617193)

enum class NationCode : std::uint16_t
{
    Korea = 0,
    Brazil = 1,
    China = 2,
    UnitedKingdom = 3,
    Indonesia = 4,
    Japan = 5,
    Philippines = 6,
    Russia = 7,
    Taiwan = 8,
    UnitedStates = 9,
    Thailand = 10,
};

struct DefaultSetData
{
    std::uint32_t serverIp = 0; // in_addr byte order
    std::uint16_t serverPort = 0;
    std::string accountId;
    std::uint32_t accountSerial = 0;
    std::array<std::uint32_t, 4> masterKey{};
    std::uint16_t worldId = 0;
    std::uint32_t accountSerialEcho = 0;
    std::uint32_t premium = 0;
    std::uint32_t adult = 0;
    std::uint16_t nationCode = 0;

    [[nodiscard]] bool IsPersonal() const noexcept { return accountSerialEcho == accountSerial; }
    [[nodiscard]] bool IsAdult() const noexcept { return adult == 1u; }
    [[nodiscard]] std::string FormatIp() const;
};

[[nodiscard]] core::Result<DefaultSetData> DecodeDefaultSet(std::span<const std::uint8_t> bytes,
                                                            std::uint16_t expectedNationCode = 0);
[[nodiscard]] core::Result<DefaultSetData> LoadDefaultSetFile(const std::filesystem::path& path,
                                                              std::uint16_t expectedNationCode = 0);
[[nodiscard]] std::array<std::uint8_t, kDefaultSetSize> EncodeDefaultSet(const DefaultSetData& in) noexcept;
} // namespace synaptix::net
