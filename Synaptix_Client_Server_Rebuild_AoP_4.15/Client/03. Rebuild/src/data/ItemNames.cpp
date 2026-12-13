#include "data/ItemNames.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <format>

namespace synaptix::data
{
core::Result<ItemNames> ItemNames::Parse(std::span<const std::uint8_t> payload)
{
    ItemNames result;
    core::ByteReader reader(payload);

    for (std::size_t section = 0; section < kNameSectionLimit; ++section)
    {
        const std::size_t start = reader.Position();
        const std::uint32_t count = reader.ReadOr<std::uint32_t>();
        const std::span<const std::uint8_t> bytes = reader.ReadArrayBytes(count, kItemNameBytes);
        if (reader.Failed())
        {
            return core::MakeError(
                std::format("NDItem name section {} at offset {} (count {}) runs past the payload", section, start, count));
        }
        result.names_.push_back(NameBlock{count, bytes});
    }

    for (std::size_t section = 0; section < kDescriptionSectionLimit; ++section)
    {
        const std::size_t start = reader.Position();
        const std::uint32_t count = reader.ReadOr<std::uint32_t>();
        if (reader.Failed() || count > reader.Remaining() / 12)
        {
            return core::MakeError(std::format("NDItem description section {} at offset {} (count {}) runs past the payload",
                                               section, start, count));
        }
        std::vector<DescriptionEntry> entries;
        entries.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const std::uint32_t id = reader.ReadOr<std::uint32_t>();
            (void)reader.ReadOr<std::uint32_t>();
            const std::string_view text = ReadLengthText(reader);
            if (reader.Failed())
            {
                return core::MakeError(
                    std::format("NDItem description section {} entry {} runs past the payload", section, i));
            }
            entries.push_back(DescriptionEntry{id, text});
        }
        result.descriptions_.push_back(std::move(entries));
    }

    const std::size_t extraStart = reader.Position();
    const std::uint32_t extraCount = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || extraCount > reader.Remaining() / (8 + kExtraTextKeyBytes))
    {
        return core::MakeError(std::format("NDItem extra text section at offset {} (count {}) runs past the payload",
                                           extraStart, extraCount));
    }
    result.extra_.reserve(extraCount);
    for (std::uint32_t i = 0; i < extraCount; ++i)
    {
        ExtraText entry;
        entry.id = reader.ReadOr<std::uint32_t>();
        entry.key = FixedText(reader.ReadBytes(kExtraTextKeyBytes));
        entry.text = ReadLengthText(reader);
        if (reader.Failed())
        {
            return core::MakeError(std::format("NDItem extra text entry {} runs past the payload", i));
        }
        result.extra_.push_back(entry);
    }

    result.consumedBytes_ = reader.Position();
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("NDItem leaves {} bytes unread after offset {}", reader.Remaining(),
                                           reader.Position()));
    }
    return result;
}

std::string_view ItemNames::Name(std::uint32_t table, std::uint32_t row) const noexcept
{
    if (table >= names_.size() || row >= names_[table].count)
    {
        return {};
    }
    return FixedText(names_[table].bytes.subspan(static_cast<std::size_t>(row) * kItemNameBytes, kItemNameBytes));
}

std::string_view ItemNames::Description(std::uint32_t table, std::uint32_t itemId) const noexcept
{
    if (table >= descriptions_.size())
    {
        return {};
    }
    for (const DescriptionEntry& entry : descriptions_[table])
    {
        if (entry.id == itemId)
        {
            return entry.text;
        }
    }
    return {};
}

core::Result<std::unique_ptr<LoadedItemNames>> LoadItemNames(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemNames>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemNames> names = ItemNames::Parse(loaded->edf.payload);
    if (!names)
    {
        return names.GetError();
    }
    loaded->names = std::move(names).TakeValue();
    return loaded;
}
} // namespace synaptix::data
