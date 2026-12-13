#include "data/StringTable.h"

#include "core/ByteReader.h"

#include <format>

namespace synaptix::data
{
core::Result<StringTable> StringTable::Parse(std::span<const std::uint8_t> payload)
{
    StringTable result;
    core::ByteReader reader(payload);
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed())
    {
        return core::MakeError("string table payload is shorter than its count field");
    }
    if (count > reader.Remaining() / 8)
    {
        return core::MakeError(std::format("string table declares {} entries but only {} bytes follow", count,
                                           reader.Remaining()));
    }
    result.entries_.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::int32_t id = reader.ReadOr<std::int32_t>();
        const std::int32_t length = reader.ReadOr<std::int32_t>();
        if (reader.Failed())
        {
            return core::MakeError(std::format("string table entry {} header is truncated", i));
        }
        if (length < 0)
        {
            return core::MakeError(std::format("string table entry {} (id {}) has negative length {}", i, id, length));
        }
        const std::span<const std::uint8_t> text = reader.ReadBytes(static_cast<std::size_t>(length));
        if (reader.Failed())
        {
            return core::MakeError(std::format("string table entry {} (id {}) length {} runs past the payload", i, id,
                                               length));
        }
        std::size_t used = text.size();
        while (used > 0 && text[used - 1] == 0)
        {
            --used;
        }
        result.entries_.try_emplace(id, std::string_view(reinterpret_cast<const char*>(text.data()), used));
    }
    result.count_ = count;
    result.consumedExactly_ = reader.Remaining() == 0;
    return result;
}

std::optional<std::string_view> StringTable::Find(std::int32_t id) const
{
    const auto found = entries_.find(id);
    if (found == entries_.end())
    {
        return std::nullopt;
    }
    return found->second;
}

core::Result<std::unique_ptr<LoadedStringTable>> LoadStringTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedStringTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<StringTable> table = StringTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace synaptix::data
