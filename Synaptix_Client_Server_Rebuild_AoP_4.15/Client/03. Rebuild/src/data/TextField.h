#pragma once

#include "core/ByteReader.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace synaptix::data
{
// A fixed char[N] field: the bytes up to the first NUL (the whole field when it has none).
[[nodiscard]] inline std::string_view FixedText(std::span<const std::uint8_t> field) noexcept
{
    const void* terminator = std::memchr(field.data(), 0, field.size());
    const std::size_t length =
        terminator != nullptr ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(terminator) - field.data())
                              : field.size();
    return std::string_view(reinterpret_cast<const char*>(field.data()), length);
}

// A length-prefixed text body: the bytes without trailing NULs.
[[nodiscard]] inline std::string_view BodyText(std::span<const std::uint8_t> body) noexcept
{
    std::size_t used = body.size();
    while (used > 0 && body[used - 1] == 0)
    {
        --used;
    }
    return std::string_view(reinterpret_cast<const char*>(body.data()), used);
}

// Reads [u32 length][length bytes]. Leaves the reader failed when the body does not fit.
[[nodiscard]] inline std::string_view ReadLengthText(core::ByteReader& reader) noexcept
{
    const std::uint32_t length = reader.ReadOr<std::uint32_t>();
    return BodyText(reader.ReadBytes(length));
}

[[nodiscard]] inline std::uint32_t LoadU32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    std::uint32_t value = 0;
    if (offset + sizeof(value) <= bytes.size())
    {
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
    }
    return value;
}
} // namespace synaptix::data
