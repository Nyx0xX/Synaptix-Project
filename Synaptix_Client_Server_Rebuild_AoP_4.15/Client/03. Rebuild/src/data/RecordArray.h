#pragma once

#include "core/ByteReader.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::data
{
struct RecordArrayView
{
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    std::span<const std::uint8_t> bytes;

    [[nodiscard]] std::span<const std::uint8_t> Row(std::uint32_t index) const noexcept
    {
        if (index >= count || stride == 0)
        {
            return {};
        }
        return bytes.subspan(static_cast<std::size_t>(index) * stride, stride);
    }
};

// [u32 count][u32 stride][count * stride bytes]; overflow-checked. Returns false and leaves the reader failed.
[[nodiscard]] bool ReadRecordArray(core::ByteReader& reader, RecordArrayView& out) noexcept;

struct RecordArrayWalk
{
    std::vector<RecordArrayView> blocks;
    std::size_t consumedBytes = 0;
    bool consumedExactly = false;
};

// Reads arrays back to back until one does not fit or has a zero stride (an empty table with a real stride is
// accepted; a zero stride would let zero padding parse as endless empty arrays).
[[nodiscard]] RecordArrayWalk WalkRecordArrays(std::span<const std::uint8_t> payload);
} // namespace synaptix::data
