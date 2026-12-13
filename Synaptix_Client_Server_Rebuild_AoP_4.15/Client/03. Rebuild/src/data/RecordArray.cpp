#include "data/RecordArray.h"

namespace synaptix::data
{
bool ReadRecordArray(core::ByteReader& reader, RecordArrayView& out) noexcept
{
    out = RecordArrayView{};
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    const std::uint32_t stride = reader.ReadOr<std::uint32_t>();
    if (reader.Failed())
    {
        return false;
    }
    const std::span<const std::uint8_t> bytes = reader.ReadArrayBytes(count, stride);
    if (reader.Failed())
    {
        return false;
    }
    out.count = count;
    out.stride = stride;
    out.bytes = bytes;
    return true;
}

RecordArrayWalk WalkRecordArrays(std::span<const std::uint8_t> payload)
{
    RecordArrayWalk walk;
    core::ByteReader reader(payload);
    while (reader.Remaining() >= 8)
    {
        core::ByteReader attempt = reader;
        RecordArrayView view;
        if (!ReadRecordArray(attempt, view) || view.stride == 0)
        {
            break;
        }
        reader = attempt;
        walk.blocks.push_back(view);
    }
    walk.consumedBytes = reader.Position();
    walk.consumedExactly = reader.Position() == payload.size() && !walk.blocks.empty();
    return walk;
}
} // namespace synaptix::data
