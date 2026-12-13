#include "data/MapTable.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <algorithm>
#include <format>

namespace synaptix::data
{
namespace
{
bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

core::Error Overrun(const char* file, const char* what, std::size_t map, std::size_t offset)
{
    return core::MakeError(std::format("{}: {} of map {} at offset {} runs past the payload", file, what, map, offset));
}

core::Result<void> ReadAreaBlock(core::ByteReader& m, core::ByteReader& n, MapAreaBlock& out, std::size_t which)
{
    const std::uint32_t areaCount = m.ReadOr<std::uint32_t>();
    out.ndWord = n.ReadOr<std::uint32_t>();
    if (m.Failed() || n.Failed() || areaCount > m.Remaining() / 16)
    {
        return core::MakeError(std::format("Map/NDMap area block {} header (count {}) runs past the payload", which, areaCount));
    }
    out.areas.reserve(areaCount);
    for (std::uint32_t i = 0; i < areaCount; ++i)
    {
        MapArea area;
        area.value0 = m.ReadOr<std::uint32_t>();
        area.value1 = m.ReadOr<std::uint32_t>();
        area.name = ReadLengthText(m);
        const std::uint32_t subCount = m.ReadOr<std::uint32_t>();
        if (m.Failed() || subCount > m.Remaining() / 16)
        {
            return core::MakeError(std::format("Map.edf area block {} area {} runs past the payload", which, i));
        }
        area.subs.reserve(subCount);
        for (std::uint32_t s = 0; s < subCount; ++s)
        {
            MapAreaSub sub;
            for (std::uint32_t& value : sub.values)
            {
                value = m.ReadOr<std::uint32_t>();
            }
            sub.text = ReadLengthText(n);
            area.subs.push_back(sub);
        }
        const std::uint32_t blobLength = m.ReadOr<std::uint32_t>();
        area.blob = m.ReadBytes(blobLength);
        if (m.Failed() || n.Failed())
        {
            return core::MakeError(std::format("Map/NDMap area block {} area {} runs past the payload", which, i));
        }
        out.areas.push_back(std::move(area));
    }
    return {};
}
} // namespace

core::Result<MapTable> MapTable::Parse(std::span<const std::uint8_t> mapPayload, std::span<const std::uint8_t> ndMapPayload)
{
    MapTable result;
    core::ByteReader m(mapPayload);
    core::ByteReader n(ndMapPayload);

    const std::uint32_t mapCount = m.ReadOr<std::uint32_t>();
    const std::uint32_t ndCount = n.ReadOr<std::uint32_t>();
    if (m.Failed() || n.Failed())
    {
        return core::MakeError("Map/NDMap: payload too short for the map count");
    }
    if (mapCount != ndCount)
    {
        return core::MakeError(std::format("Map.edf holds {} maps but NDMap.edf holds {}", mapCount, ndCount));
    }
    if (mapCount > m.Remaining() / (4 + 32 + 128 + 128 + 2 + 4 + 4 + 4 + kMapTailBytes))
    {
        return core::MakeError(std::format("Map.edf map count {} cannot fit the payload", mapCount));
    }
    result.maps_.reserve(mapCount);
    for (std::uint32_t i = 0; i < mapCount; ++i)
    {
        MapEntry entry;
        entry.index = m.ReadOr<std::uint32_t>();
        entry.code = FixedText(m.ReadBytes(32));
        entry.name = FixedText(n.ReadBytes(64));
        entry.bspPath = FixedText(m.ReadBytes(128));
        entry.minimapSprite = FixedText(m.ReadBytes(128));
        entry.word = m.ReadOr<std::uint16_t>();
        const std::uint32_t portalCount = m.ReadOr<std::uint32_t>();
        const std::span<const std::uint8_t> portals = m.ReadArrayBytes(portalCount, kMapPortalStride);
        if (m.Failed() || n.Failed())
        {
            return Overrun("Map/NDMap", "header or portal array", i, m.Position());
        }
        entry.portals.reserve(portalCount);
        for (std::uint32_t p = 0; p < portalCount; ++p)
        {
            MapPortal portal;
            portal.record = portals.subspan(static_cast<std::size_t>(p) * kMapPortalStride, kMapPortalStride);
            portal.name = FixedText(n.ReadBytes(64));
            const std::uint8_t extraCount = portal.record[kMapPortalExtraCountOffset];
            if (extraCount != 0)
            {
                portal.extra = m.ReadBytes(8u * extraCount);
            }
            if (m.Failed() || n.Failed())
            {
                return Overrun("Map/NDMap", "portal", i, m.Position());
            }
            entry.portals.push_back(portal);
        }
        entry.records96Count = m.ReadOr<std::uint32_t>();
        entry.records96 = m.ReadArrayBytes(entry.records96Count, kMapRecord96Stride);
        entry.records84Count = m.ReadOr<std::uint32_t>();
        entry.records84 = m.ReadArrayBytes(entry.records84Count, kMapRecord84Stride);
        if (m.Failed() || entry.records84Count > n.Remaining() / 64)
        {
            return Overrun("Map/NDMap", "record arrays", i, m.Position());
        }
        entry.records84Names.reserve(entry.records84Count);
        for (std::uint32_t r = 0; r < entry.records84Count; ++r)
        {
            entry.records84Names.push_back(FixedText(n.ReadBytes(64)));
        }
        entry.tail = m.ReadBytes(kMapTailBytes);
        if (m.Failed() || n.Failed())
        {
            return Overrun("Map/NDMap", "tail", i, m.Position());
        }
        result.maps_.push_back(std::move(entry));
    }

    for (std::size_t which = 0; which < 2; ++which)
    {
        core::Result<void> block = ReadAreaBlock(m, n, result.areaBlocks_[which], which);
        if (!block)
        {
            return block.GetError();
        }
    }
    if (m.Remaining() != 0 || n.Remaining() != 0)
    {
        return core::MakeError(std::format("Map.edf leaves {} bytes and NDMap.edf {} bytes unread", m.Remaining(),
                                           n.Remaining()));
    }
    return result;
}

MapPortalInfo DecodeMapPortal(const MapPortal& portal) noexcept
{
    MapPortalInfo info;
    if (portal.record.size() < kMapPortalStride)
    {
        return info;
    }

    core::ByteReader r(portal.record);
    info.mapIndex = r.ReadOr<std::uint32_t>();
    info.portalIndex = r.ReadOr<std::uint32_t>();
    for (float& v : info.bboxMin)
    {
        v = r.ReadOr<float>();
    }
    for (float& v : info.bboxMax)
    {
        v = r.ReadOr<float>();
    }

    if (!r.Seek(80))
    {
        return info;
    }
    for (float& v : info.position)
    {
        v = r.ReadOr<float>();
    }

    if (!r.Seek(96))
    {
        return info;
    }
    info.portalType = r.ReadOr<std::uint32_t>();
    info.usable = r.ReadOr<std::uint32_t>() != 0;

    std::uint8_t raceMask = 0;
    for (std::size_t i = 0; i < info.raceUsable.size(); ++i)
    {
        const std::uint8_t flag = r.ReadOr<std::uint8_t>();
        info.raceUsable[i] = flag;
        if (flag != 0)
        {
            raceMask = static_cast<std::uint8_t>(raceMask | (1u << i));
        }
    }
    info.raceMask = raceMask;

    info.code = r.ReadFixedString(64);
    const std::string_view recordName = r.ReadFixedString(64);
    info.name = !portal.name.empty() ? portal.name : recordName;
    info.linkCount = r.ReadOr<std::uint8_t>();

    if (!r.Seek(244))
    {
        return info;
    }
    info.minLevel = r.ReadOr<std::int32_t>(-1);
    info.maxLevel = r.ReadOr<std::int32_t>(-1);
    info.reqItemCount = r.ReadOr<std::uint8_t>();

    if (!r.Seek(272))
    {
        return info;
    }
    info.showOnHud = r.ReadOr<std::uint32_t>() != 0;

    if (r.Failed())
    {
        return info;
    }

    const std::size_t availableLinks = portal.extra.size() / 8;
    const std::size_t totalLinks = std::min<std::size_t>(info.linkCount, availableLinks);
    const std::size_t storeLinks = std::min<std::size_t>(totalLinks, kMapPortalMaxLinks);
    core::ByteReader extraReader(portal.extra);
    for (std::size_t i = 0; i < storeLinks; ++i)
    {
        MapPortalLink link;
        link.destMapIndex = extraReader.ReadOr<std::uint32_t>(kInvalidMapPortalIndex);
        link.destPortalIndex = extraReader.ReadOr<std::uint32_t>(kInvalidMapPortalIndex);
        if (extraReader.Failed())
        {
            break;
        }
        info.links[i] = link;
        info.decodedLinkCount = static_cast<std::uint8_t>(i + 1);
    }
    if (info.decodedLinkCount > 0)
    {
        info.destMapIndex = info.links[0].destMapIndex;
        info.destPortalIndex = info.links[0].destPortalIndex;
    }

    info.valid = true;
    return info;
}

const MapEntry* MapTable::FindMapByIndex(std::uint32_t mapIndex) const noexcept
{
    if (mapIndex < maps_.size() && maps_[mapIndex].index == mapIndex)
    {
        return &maps_[mapIndex];
    }
    for (const MapEntry& entry : maps_)
    {
        if (entry.index == mapIndex)
        {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::size_t> MapTable::FindByCode(std::string_view code) const noexcept
{
    for (std::size_t i = 0; i < maps_.size(); ++i)
    {
        if (EqualsIgnoreCase(maps_[i].code, code))
        {
            return i;
        }
    }
    return std::nullopt;
}

MapPortalInfo MapTable::DecodePortal(std::size_t mapIndex, std::size_t portalIndex) const noexcept
{
    if (mapIndex >= maps_.size() || portalIndex >= maps_[mapIndex].portals.size())
    {
        return {};
    }
    MapPortalInfo info = DecodeMapPortal(maps_[mapIndex].portals[portalIndex]);
    if (info.valid && info.destMapIndex < maps_.size())
    {
        info.destMapCode = maps_[info.destMapIndex].code;
    }
    return info;
}

core::Result<std::unique_ptr<LoadedMapTable>> LoadMapTable(const std::filesystem::path& mapPath,
                                                           const std::filesystem::path& ndMapPath)
{
    core::Result<EdfDecoded> map = LoadEdf(mapPath);
    if (!map)
    {
        return map.GetError();
    }
    core::Result<EdfDecoded> ndMap = LoadEdf(ndMapPath);
    if (!ndMap)
    {
        return ndMap.GetError();
    }
    auto loaded = std::make_unique<LoadedMapTable>();
    loaded->map = std::move(map).TakeValue();
    loaded->ndMap = std::move(ndMap).TakeValue();
    core::Result<MapTable> table = MapTable::Parse(loaded->map.payload, loaded->ndMap.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace synaptix::data
