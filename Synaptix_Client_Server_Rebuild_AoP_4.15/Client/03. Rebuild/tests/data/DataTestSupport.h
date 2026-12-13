#pragma once

#include "data/EdfContainer.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace synaptix::test
{
inline void Put16(std::vector<std::uint8_t>& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
}

inline void Put32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8)
    {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

inline void PutText(std::vector<std::uint8_t>& out, std::string_view text)
{
    out.insert(out.end(), text.begin(), text.end());
}

inline void PutFixed(std::vector<std::uint8_t>& out, std::string_view text, std::size_t size)
{
    for (std::size_t i = 0; i < size; ++i)
    {
        out.push_back(i < text.size() ? static_cast<std::uint8_t>(text[i]) : 0);
    }
}

inline std::array<std::uint8_t, data::kEdfKeySize> MakeKey(std::uint32_t seed)
{
    std::array<std::uint8_t, data::kEdfKeySize> key{};
    std::uint32_t state = seed * 2654435761u + 12345u;
    for (std::uint8_t& byte : key)
    {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<std::uint8_t>(state >> 24);
    }
    return key;
}

inline std::array<std::uint8_t, data::kEdfMagicSize> MakeMagic()
{
    std::array<std::uint8_t, data::kEdfMagicSize> magic{};
    for (std::size_t i = 0; i < magic.size(); ++i)
    {
        magic[i] = static_cast<std::uint8_t>('A' + i % 26);
    }
    return magic;
}

inline std::vector<std::uint8_t> MakePayload(std::size_t size)
{
    std::vector<std::uint8_t> payload(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        payload[i] = static_cast<std::uint8_t>(i * 131 + 17);
    }
    return payload;
}

inline void PutRecordArray(std::vector<std::uint8_t>& out, std::uint32_t count, std::uint32_t stride,
                           std::uint8_t fill = 0xAB)
{
    Put32(out, count);
    Put32(out, stride);
    out.insert(out.end(), static_cast<std::size_t>(count) * stride, fill);
}
} // namespace synaptix::test
