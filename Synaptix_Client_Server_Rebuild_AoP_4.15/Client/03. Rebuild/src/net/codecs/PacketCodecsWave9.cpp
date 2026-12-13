#include "net/codecs/CodecsWave9.h"

#include "net/codecs/CodecHelpers.h"

namespace synaptix::net
{
using namespace detail;

namespace
{
void PopulateItemActorNotice(ItemActorEffectSpawnEvent& ev) noexcept
{
    ev.effectType = wire::kItemActorSpawnEffectType;
    ev.effectId = wire::kItemActorSpawnEffectId;
    ev.noticeKind = ItemActorNoticeKind::None;
    ev.noticeStringId = 0;
    ev.noticeChannel = 0;
    if (!ev.announce)
    {
        return;
    }

    switch (ev.combinedMode)
    {
    case 0u:
    case 0x100u:
        ev.noticeKind = ItemActorNoticeKind::CountNotice;
        ev.noticeStringId = 0xAF3u;
        ev.noticeChannel = 0u;
        break;
    case 0x340u:
        ev.noticeKind = ItemActorNoticeKind::SkillGradeNotice;
        ev.noticeStringId = 0xC52u;
        ev.noticeChannel = 33u;
        break;
    case 0x140u:
    case 0x240u:
    case 0x440u:
    case 0x540u:
    case 0x640u:
        ev.noticeKind = ItemActorNoticeKind::GeneralNotice;
        ev.noticeStringId = 0xAF4u;
        ev.noticeChannel = 33u;
        break;
    default:
        break;
    }
}
} // namespace

// [7, 23] sub_5665C0 (RF_Online_415.bin.c:331541)
std::vector<std::uint8_t> EncodeItemDeleteUse(const ItemDeleteUseEvent& ev)
{
    return SerializeStruct(wire::ItemDeleteUseZocl{ev.storageCode, ev.itemSerial});
}

core::Result<ItemDeleteUseEvent> DecodeItemDeleteUse(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ItemDeleteUseZocl>(payload, "ItemDeleteUse[7,23]");
    if (!w)
    {
        return w.GetError();
    }
    return ItemDeleteUseEvent{w.Value().storageCode, w.Value().itemSerial};
}

// [7, 58] sub_568700 (RF_Online_415.bin.c:332936)
core::Result<std::vector<std::uint8_t>> EncodeItemActorEffectSpawn(const ItemActorEffectSpawnEvent& ev)
{
    wire::ItemActorEffectSpawnZocl w{};
    w.modeHigh = static_cast<std::uint8_t>((ev.combinedMode >> 8) & 0xFFu);
    w.modeAndCount = static_cast<std::uint8_t>(((ev.countOrLevel & 0x3Fu) << 2) | ((ev.combinedMode >> 6) & 0x03u));
    w.tableCode = ev.tableCode;
    w.itemIndex = ev.itemIndex;
    w.extraItemIndex = ev.extraItemIndex;
    w.skillOrForceIdx = ev.skillOrForceIdx;
    w.actorSerial = ev.actorSerial;
    if (auto rc = CopyFixedField(w.actorName, ev.actorName, "ItemActorEffectSpawn[7,58].actorName", true); !rc)
    {
        return rc.GetError();
    }
    w.announceFlag = ev.announce ? 1u : 0u;
    return SerializeStruct(w);
}

core::Result<ItemActorEffectSpawnEvent> DecodeItemActorEffectSpawn(std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::ItemActorEffectSpawnZocl>(payload, "ItemActorEffectSpawn[7,58]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    const auto& w = wRes.Value();
    ItemActorEffectSpawnEvent ev{};
    ev.combinedMode = static_cast<std::uint16_t>(((w.modeAndCount & 0x03u) << 6) | (w.modeHigh << 8));
    ev.countOrLevel = static_cast<std::uint8_t>((w.modeAndCount >> 2) & 0x3Fu);
    ev.tableCode = w.tableCode;
    ev.itemIndex = w.itemIndex;
    ev.extraItemIndex = w.extraItemIndex;
    ev.skillOrForceIdx = w.skillOrForceIdx;
    ev.actorSerial = w.actorSerial;
    ev.actorName = ReadTrimmedFixedString(w.actorName, sizeof(w.actorName));
    ev.announce = (w.announceFlag != 0u);
    PopulateItemActorNotice(ev);
    return ev;
}

} // namespace synaptix::net
