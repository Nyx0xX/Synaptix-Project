#include "data/LocaleTexts.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <format>

namespace synaptix::data
{
namespace
{
core::Error Overrun(const char* file, const char* what, std::size_t index, std::size_t offset)
{
    return core::MakeError(std::format("{}: {} {} at offset {} runs past the payload", file, what, index, offset));
}

core::Result<void> RequireEnd(const core::ByteReader& reader, const char* file)
{
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("{} leaves {} bytes unread after offset {}", file, reader.Remaining(), reader.Position()));
    }
    return {};
}
} // namespace

core::Result<std::vector<StoreText>> ParseStoreTexts(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || count > reader.Remaining() / (4 + 64 + 64 + 4))
    {
        return core::MakeError(std::format("NDStore.edf: count {} cannot fit the payload", count));
    }
    std::vector<StoreText> rows;
    rows.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        StoreText row;
        row.index = reader.ReadOr<std::uint32_t>();
        row.label = FixedText(reader.ReadBytes(64));
        row.name = FixedText(reader.ReadBytes(64));
        row.text = ReadLengthText(reader);
        if (reader.Failed())
        {
            return Overrun("NDStore.edf", "row", i, reader.Position());
        }
        rows.push_back(row);
    }
    if (auto end = RequireEnd(reader, "NDStore.edf"); !end)
    {
        return end.GetError();
    }
    return rows;
}

core::Result<QuestTexts> ParseQuestTexts(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    QuestTexts result;
    const std::uint32_t nameCount = reader.ReadOr<std::uint32_t>();
    (void)reader.ReadOr<std::uint32_t>();
    const std::span<const std::uint8_t> names = reader.ReadArrayBytes(nameCount, 32);
    if (reader.Failed())
    {
        return core::MakeError(std::format("NDQuest.edf: name block (count {}) runs past the payload", nameCount));
    }
    result.itemNames.reserve(nameCount);
    for (std::uint32_t i = 0; i < nameCount; ++i)
    {
        result.itemNames.push_back(FixedText(names.subspan(static_cast<std::size_t>(i) * 32, 32)));
    }
    if (!ReadRecordArray(reader, result.entries) || result.entries.stride < 12)
    {
        return core::MakeError("NDQuest.edf: entry record array is missing, truncated or narrower than 12 bytes");
    }
    result.entryTexts.reserve(result.entries.count);
    for (std::uint32_t i = 0; i < result.entries.count; ++i)
    {
        const std::uint32_t length = LoadU32(result.entries.Row(i), 8);
        result.entryTexts.push_back(BodyText(reader.ReadBytes(length)));
        if (reader.Failed())
        {
            return Overrun("NDQuest.edf", "entry text", i, reader.Position());
        }
    }
    if (auto end = RequireEnd(reader, "NDQuest.edf"); !end)
    {
        return end.GetError();
    }
    return result;
}

core::Result<EventShipTexts> ParseEventShipTexts(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    EventShipTexts result;
    for (std::size_t block = 0; block < 3; ++block)
    {
        const std::uint32_t count = reader.ReadOr<std::uint32_t>();
        (void)reader.ReadOr<std::uint32_t>();
        const std::span<const std::uint8_t> names = reader.ReadArrayBytes(count, 64);
        if (reader.Failed())
        {
            return Overrun("NDEventShip.edf", "name block", block, reader.Position());
        }
        for (std::uint32_t i = 0; i < count; ++i)
        {
            result.names[block].push_back(FixedText(names.subspan(static_cast<std::size_t>(i) * 64, 64)));
        }
    }
    if (!ReadRecordArray(reader, result.table))
    {
        return core::MakeError("NDEventShip.edf: record array is missing or truncated");
    }
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || count == 0 || count > reader.Remaining() / 8)
    {
        return core::MakeError(std::format("NDEventShip.edf: text count {} is zero or cannot fit the payload", count));
    }
    result.texts.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint32_t length = reader.ReadOr<std::uint32_t>();
        if (!reader.Failed() && length == 0)
        {
            return core::MakeError(std::format("NDEventShip.edf: text {} has zero length (native treats this as failure)", i));
        }
        EventShipText text;
        text.text = BodyText(reader.ReadBytes(length));
        text.value = reader.ReadOr<std::uint32_t>();
        if (reader.Failed())
        {
            return Overrun("NDEventShip.edf", "text", i, reader.Position());
        }
        result.texts.push_back(text);
    }
    if (auto end = RequireEnd(reader, "NDEventShip.edf"); !end)
    {
        return end.GetError();
    }
    return result;
}

core::Result<MonsterMessages> ParseMonsterMessages(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    MonsterMessages result;
    if (!ReadRecordArray(reader, result.rows) || result.rows.stride < 88)
    {
        return core::MakeError("NDMsgMonster.edf: record array is missing, truncated or narrower than 88 bytes");
    }
    result.messages.resize(result.rows.count);
    for (std::uint32_t i = 0; i < result.rows.count; ++i)
    {
        const std::span<const std::uint8_t> row = result.rows.Row(i);
        const std::uint32_t count = LoadU32(row, 84);
        if (count > kMonsterMessageSlots)
        {
            return core::MakeError(std::format("NDMsgMonster.edf: row {} declares {} messages (limit 10)", i, count));
        }
        for (std::uint32_t j = 0; j < count; ++j)
        {
            result.messages[i].push_back(BodyText(reader.ReadBytes(LoadU32(row, 4 + 4 * j))));
            if (reader.Failed())
            {
                return Overrun("NDMsgMonster.edf", "message of row", i, reader.Position());
            }
        }
    }
    if (auto end = RequireEnd(reader, "NDMsgMonster.edf"); !end)
    {
        return end.GetError();
    }
    return result;
}

core::Result<UiHelp> ParseUiHelp(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    UiHelp result;
    while (reader.Remaining() != 0)
    {
        const std::size_t slot = result.slots.size();
        const std::uint32_t nodeCount = reader.ReadOr<std::uint32_t>();
        if (reader.Failed() || nodeCount > reader.Remaining() / 13)
        {
            return Overrun("UIHelp.edf", "slot", slot, reader.Position());
        }
        std::vector<UiHelpNode> nodes(nodeCount);
        for (UiHelpNode& node : nodes)
        {
            for (std::uint32_t& value : node.values)
            {
                value = reader.ReadOr<std::uint32_t>();
            }
            const std::uint8_t entryCount = reader.ReadOr<std::uint8_t>();
            for (std::uint8_t e = 0; e < entryCount; ++e)
            {
                UiHelpEntry entry;
                entry.header = reader.ReadBytes(12);
                const std::uint16_t length = reader.ReadOr<std::uint16_t>();
                entry.text = BodyText(reader.ReadBytes(length));
                node.entries.push_back(entry);
            }
            if (reader.Failed())
            {
                return Overrun("UIHelp.edf", "node of slot", slot, reader.Position());
            }
        }
        result.slots.push_back(std::move(nodes));
    }
    if (result.slots.empty())
    {
        return core::MakeError("UIHelp.edf: empty payload");
    }
    return result;
}
} // namespace synaptix::data
