#pragma once

#include "core/ByteReader.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net::detail
{
inline constexpr std::size_t kMaxAttackTargets = 32;
inline constexpr std::size_t kMaxItemLockEntries = 256;

template <class T>
[[nodiscard]] inline core::Result<T> ReadExactStruct(std::span<const std::uint8_t> payload, std::string_view label)
{
    if (payload.size() < sizeof(T))
    {
        return core::MakeError(
            std::format("{}: truncated payload ({} < {} bytes)", label, payload.size(), sizeof(T)));
    }
    core::ByteReader reader(payload);
    T value{};
    if (!reader.Read(value))
    {
        return core::MakeError(std::format("{}: read failed", label));
    }
    return value;
}

template <class T>
[[nodiscard]] inline std::vector<std::uint8_t> SerializeStruct(const T& value)
{
    std::vector<std::uint8_t> out(sizeof(T));
    std::memcpy(out.data(), &value, sizeof(T));
    return out;
}

template <typename T>
[[nodiscard]] inline std::vector<std::uint8_t> PackStructBytes(const T& value)
{
    return SerializeStruct(value);
}

[[nodiscard]] inline std::string ReadTrimmedFixedString(const char* buffer, std::size_t capacity)
{
    if (buffer == nullptr || capacity == 0)
    {
        return {};
    }
    const void* nul = std::memchr(buffer, 0, capacity);
    const std::size_t len =
        nul != nullptr ? static_cast<std::size_t>(static_cast<const char*>(nul) - buffer) : capacity;
    return std::string(buffer, len);
}

[[nodiscard]] inline core::Vec3 UnpackInt16Pos(const std::int16_t pos[3]) noexcept
{
    return {static_cast<float>(pos[0]), static_cast<float>(pos[1]), static_cast<float>(pos[2])};
}

[[nodiscard]] inline std::int16_t ClampInt16(float value) noexcept
{
    const long rounded = std::lround(value);
    return static_cast<std::int16_t>(std::clamp(rounded, -32768L, 32767L));
}

[[nodiscard]] inline std::uint16_t ClampCastUint16(float value) noexcept
{
    return static_cast<std::uint16_t>(ClampInt16(value));
}

template <std::size_t N>
[[nodiscard]] inline core::Result<void> CopyFixedField(char (&dst)[N], std::string_view src, std::string_view label,
                                                       bool allowEmpty)
{
    if ((!allowEmpty && src.empty()) || src.size() >= N)
    {
        return core::MakeError(std::format("{}: invalid length {} (max {})", label, src.size(), N - 1));
    }
    std::memset(dst, 0, N);
    if (!src.empty())
    {
        std::memcpy(dst, src.data(), src.size());
    }
    return {};
}

[[nodiscard]] inline core::Result<std::string> ReadLengthPrefixedString(core::ByteReader& reader, std::size_t maxLen,
                                                                        std::string_view label)
{
    std::uint8_t len = 0;
    if (!reader.Read(len))
    {
        return core::MakeError(std::format("{}: truncated string length", label));
    }
    if (len > maxLen)
    {
        return core::MakeError(std::format("{}: string length {} exceeds limit {}", label, len, maxLen));
    }
    const std::span<const std::uint8_t> bytes = reader.ReadBytes(len);
    if (reader.Failed())
    {
        return core::MakeError(std::format("{}: truncated string bytes ({} bytes)", label, len));
    }
    return ReadTrimmedFixedString(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

[[nodiscard]] inline core::Result<std::uint8_t> ReadSingleByte(std::span<const std::uint8_t> payload,
                                                               std::string_view label)
{
    if (payload.empty())
    {
        return core::MakeError(std::format("{}: truncated 1-byte payload", label));
    }
    return payload[0];
}
} // namespace synaptix::net::detail
