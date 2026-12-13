#include "net/codecs/CodecsWave7.h"

#include "core/ByteReader.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
core::Result<ObjectDestroyWave7Event> DecodeDestroyByIndex(ObjectDestroyWave7Event::Kind kind,
                                                           std::span<const std::uint8_t> payload,
                                                           std::string_view label)
{
    const auto w = ReadExactStruct<wire::ObjectDestroyByIndexWire>(payload, label);
    if (!w)
    {
        return w.GetError();
    }
    ObjectDestroyWave7Event ev{};
    ev.kind = kind;
    ev.objIndex = w.Value().objIndex;
    ev.serial = w.Value().objSerial;
    ev.codeOrReason = w.Value().destroyCode;
    return ev;
}
} // namespace

// [1,7] sub_55AB50 (RF_Online_415.bin.c:324983)
std::vector<std::uint8_t> EncodeMoveoutUserResult(const MoveoutUserEvent& ev)
{
    return SerializeStruct(wire::MoveoutUserResultZone{ev.retCode, ev.zoneIp, ev.zonePort, ev.zoneKey});
}

core::Result<MoveoutUserEvent> DecodeMoveoutUserResult(std::span<const std::uint8_t> payload)
{
    if (payload.size() == 1u && payload[0] == 0u)
    {
        return MoveoutUserEvent{};
    }
    const auto w = ReadExactStruct<wire::MoveoutUserResultZone>(payload, "MoveoutUserResult[1,7]");
    if (!w)
    {
        return w.GetError();
    }
    return MoveoutUserEvent{w.Value().retCode, w.Value().zoneIp, w.Value().zonePort, w.Value().zoneKey};
}

// [1,16] sub_55E910 (RF_Online_415.bin.c:326881) & ZoneProtocol.gen.h
std::vector<std::uint8_t> EncodeServerNotify(std::uint16_t notifyCode, std::uint32_t pushIp)
{
    return SerializeStruct(wire::ServerNotifyZone{notifyCode, pushIp});
}

core::Result<ServerNotifyEvent> DecodeServerNotify(std::span<const std::uint8_t> payload)
{
    if (payload.size() < sizeof(std::uint16_t))
    {
        return core::MakeError(
            std::format("ServerNotify[1,16]: truncated payload ({} < 2 bytes)", payload.size()));
    }
    ServerNotifyEvent ev{};
    std::memcpy(&ev.notifyCode, payload.data(), sizeof(ev.notifyCode));
    if (payload.size() >= sizeof(wire::ServerNotifyZone))
    {
        std::memcpy(&ev.pushIp, payload.data() + sizeof(ev.notifyCode), sizeof(ev.pushIp));
    }
    return ev;
}

// [1,21] sub_55BA70 / sub_534C00 (RF_Online_415.bin.c:325440, 305039)
core::Result<std::vector<std::uint8_t>> EncodeNotArrangedCharList(std::span<const NotArrangedCharEntry> entries)
{
    if (entries.size() > 255u)
    {
        return core::MakeError(
            std::format("NotArrangedCharList[1,21]: count {} exceeds max 255", entries.size()));
    }
    const std::uint8_t count = static_cast<std::uint8_t>(entries.size());
    std::vector<std::uint8_t> out(1u + static_cast<std::size_t>(count) * sizeof(wire::NotArrangedCharEntryWire), 0u);
    out[0] = count;
    for (std::size_t i = 0; i < count; ++i)
    {
        wire::NotArrangedCharEntryWire w{};
        w.recordNum = entries[i].recordNum;
        w.slotIndex = entries[i].slotIndex;
        w.raceSexCode = entries[i].raceSexCode;
        w.dalant = entries[i].dalant;
        w.gold = entries[i].gold;
        if (const auto r = CopyFixedField(w.avatorName, entries[i].avatorName, "NotArranged[1,21].avatorName", true); !r)
        {
            return r.GetError();
        }
        if (const auto r = CopyFixedField(w.worldName, entries[i].worldName, "NotArranged[1,21].worldName", true); !r)
        {
            return r.GetError();
        }
        if (const auto r = CopyFixedField(w.classCode, entries[i].classCode, "NotArranged[1,21].classCode", true); !r)
        {
            return r.GetError();
        }
        std::memcpy(out.data() + 1u + i * sizeof(w), &w, sizeof(w));
    }
    return out;
}

core::Result<NotArrangedCharListEvent> DecodeNotArrangedCharList(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    std::uint8_t count = 0;
    if (!reader.Read(count))
    {
        return core::MakeError("NotArrangedCharList[1,21]: truncated count");
    }
    const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::NotArrangedCharEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(std::format("NotArrangedCharList[1,21]: truncated entries ({} < {} bytes)",
                                           reader.Remaining(), need));
    }
    NotArrangedCharListEvent ev{};
    ev.entries.reserve(count);
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::NotArrangedCharEntryWire w{};
        if (!reader.Read(w))
        {
            return core::MakeError("NotArrangedCharList[1,21]: read failed");
        }
        ev.entries.push_back(NotArrangedCharEntry{
            w.recordNum,
            w.slotIndex,
            w.raceSexCode,
            w.dalant,
            w.gold,
            ReadTrimmedFixedString(w.avatorName, sizeof(w.avatorName)),
            ReadTrimmedFixedString(w.worldName, sizeof(w.worldName)),
            ReadTrimmedFixedString(w.classCode, sizeof(w.classCode)),
        });
    }
    return ev;
}

// [1,22] sub_55BAD0 (RF_Online_415.bin.c:325461)
core::Result<std::vector<std::uint8_t>> EncodeAliveCharRequest(std::uint8_t slotIndex, std::uint32_t recordNum,
                                                               std::string_view avatorName, std::uint8_t checkFlag)
{
    wire::AliveCharRequestClzo w{};
    w.slotIndex = slotIndex;
    w.recordNum = recordNum;
    w.checkFlag = checkFlag;
    if (const auto r = CopyFixedField(w.avatorName, avatorName, "AliveCharReq[1,22].avatorName", false); !r)
    {
        return r.GetError();
    }
    return SerializeStruct(w);
}

// [1,23] sub_55BBD0 / sub_5353E0 (RF_Online_415.bin.c:325496, 305305)
core::Result<std::vector<std::uint8_t>> EncodeAliveCharResult(const AliveCharResultEvent& ev)
{
    wire::AliveCharResultZone w{};
    w.retCode = ev.retCode;
    w.serial = ev.serial;
    w.recordNum = ev.recordNum;
    w.raceSexCode = ev.raceSexCode;
    w.slotIndex = ev.slotIndex;
    w.level = ev.level;
    w.dalant = ev.dalant;
    w.gold = ev.gold;
    w.baseShape = ev.lookBits;
    w.lastConnTime = ev.lastConnTime;
    if (const auto r = CopyFixedField(w.avatorName, ev.avatorName, "AliveCharRes[1,23].avatorName", true); !r)
    {
        return r.GetError();
    }
    if (const auto r = CopyFixedField(w.classCode, ev.classCode, "AliveCharRes[1,23].classCode", true); !r)
    {
        return r.GetError();
    }
    std::memcpy(w.equipPart, ev.equipPart.data(), sizeof(w.equipPart));
    std::memcpy(w.equipUpgrade, ev.equipUpgrade.data(), sizeof(w.equipUpgrade));
    return SerializeStruct(w);
}

core::Result<AliveCharResultEvent> DecodeAliveCharResult(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("AliveCharResult[1,23]: empty payload");
    }
    if (payload[0] != 0u && payload.size() < sizeof(wire::AliveCharResultZone))
    {
        AliveCharResultEvent err{};
        err.retCode = payload[0];
        return err;
    }
    const auto w = ReadExactStruct<wire::AliveCharResultZone>(payload, "AliveCharResult[1,23]");
    if (!w)
    {
        return w.GetError();
    }
    AliveCharResultEvent ev{};
    ev.retCode = w.Value().retCode;
    ev.serial = w.Value().serial;
    ev.avatorName = ReadTrimmedFixedString(w.Value().avatorName, sizeof(w.Value().avatorName));
    ev.recordNum = w.Value().recordNum;
    ev.raceSexCode = w.Value().raceSexCode;
    ev.slotIndex = w.Value().slotIndex;
    ev.classCode = ReadTrimmedFixedString(w.Value().classCode, sizeof(w.Value().classCode));
    ev.level = w.Value().level;
    ev.dalant = w.Value().dalant;
    ev.gold = w.Value().gold;
    ev.lookBits = w.Value().baseShape;
    std::memcpy(ev.equipPart.data(), w.Value().equipPart, sizeof(w.Value().equipPart));
    std::memcpy(ev.equipUpgrade.data(), w.Value().equipUpgrade, sizeof(w.Value().equipUpgrade));
    ev.lastConnTime = w.Value().lastConnTime;
    return ev;
}

// [3,10] sub_55D700 (RF_Online_415.bin.c:326284)
std::vector<std::uint8_t> EncodeForceDownloadResult(const ForceDownloadEvent& ev)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(ev.forces.size(), 255u));
    const wire::ForceDownloadHeaderZone hdr{ev.retCode, count};
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::ForceDownloadEntryWire), 0u);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::size_t i = 0; i < count; ++i)
    {
        wire::ForceDownloadEntryWire w{};
        w.itemIndex = ev.forces[i].itemIndex;
        w.masteryCumul = ev.forces[i].masteryCumul;
        std::memcpy(w.tail, ev.forces[i].tail.data(), sizeof(w.tail));
        std::memcpy(out.data() + sizeof(hdr) + i * sizeof(w), &w, sizeof(w));
    }
    return out;
}

core::Result<ForceDownloadEvent> DecodeForceDownloadResult(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("ForceDownload[3,10]: empty payload");
    }
    if (payload[0] != 0u && payload.size() < sizeof(wire::ForceDownloadHeaderZone))
    {
        return ForceDownloadEvent{payload[0], {}};
    }
    core::ByteReader reader(payload);
    wire::ForceDownloadHeaderZone hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError("ForceDownload[3,10]: truncated header");
    }
    ForceDownloadEvent ev{};
    ev.retCode = hdr.retCode;
    if (hdr.retCode != 0u)
    {
        return ev;
    }
    const std::size_t need = static_cast<std::size_t>(hdr.count) * sizeof(wire::ForceDownloadEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("ForceDownload[3,10]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }
    ev.forces.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        wire::ForceDownloadEntryWire w{};
        if (!reader.Read(w))
        {
            return core::MakeError("ForceDownload[3,10]: read failed");
        }
        ForceDownloadEntry entry{w.itemIndex, w.masteryCumul, {}};
        std::memcpy(entry.tail.data(), w.tail, sizeof(w.tail));
        ev.forces.push_back(entry);
    }
    return ev;
}

// [3,14] sub_55DC10 (RF_Online_415.bin.c:326450)
std::vector<std::uint8_t> EncodeUnitDownloadResult(std::span<const UnitDownloadEntry> units)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(units.size(), 255u));
    std::vector<std::uint8_t> out(1u + static_cast<std::size_t>(count) * sizeof(wire::UnitDownloadEntryWire), 0u);
    out[0] = count;
    for (std::size_t i = 0; i < count; ++i)
    {
        wire::UnitDownloadEntryWire w{};
        w.keySlot = units[i].keySlot;
        w.listSlotIndex = units[i].listSlotIndex;
        w.frameCode = units[i].frameCode;
        w.hp = units[i].hp;
        std::memcpy(w.partCodes, units[i].partCodes.data(), sizeof(w.partCodes));
        std::memcpy(w.bullets, units[i].bullets.data(), sizeof(w.bullets));
        std::memcpy(w.spares, units[i].spares.data(), sizeof(w.spares));
        w.pullingFee = units[i].pullingFee;
        w.cutTime = units[i].cutTime;
        w.booster = units[i].booster;
        std::memcpy(out.data() + 1u + i * sizeof(w), &w, sizeof(w));
    }
    return out;
}

core::Result<UnitDownloadEvent> DecodeUnitDownloadResult(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    std::uint8_t count = 0;
    if (!reader.Read(count))
    {
        return core::MakeError("UnitDownload[3,14]: truncated count");
    }
    const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::UnitDownloadEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("UnitDownload[3,14]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }
    UnitDownloadEvent ev{};
    ev.units.reserve(count);
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::UnitDownloadEntryWire w{};
        if (!reader.Read(w))
        {
            return core::MakeError("UnitDownload[3,14]: read failed");
        }
        UnitDownloadEntry entry{};
        entry.keySlot = w.keySlot;
        entry.listSlotIndex = w.listSlotIndex;
        entry.frameCode = w.frameCode;
        entry.hp = w.hp;
        std::memcpy(entry.partCodes.data(), w.partCodes, sizeof(w.partCodes));
        std::memcpy(entry.bullets.data(), w.bullets, sizeof(w.bullets));
        std::memcpy(entry.spares.data(), w.spares, sizeof(w.spares));
        entry.pullingFee = w.pullingFee;
        entry.cutTime = w.cutTime;
        entry.booster = w.booster;
        ev.units.push_back(entry);
    }
    return ev;
}

// [3,15] sub_55E010 (RF_Online_415.bin.c:326568)
std::vector<std::uint8_t> EncodeAnimusDownloadResult(std::span<const AnimusDownloadEntry> animuses)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(animuses.size(), 255u));
    std::vector<std::uint8_t> out(1u + static_cast<std::size_t>(count) * sizeof(wire::AnimusDownloadEntryWire), 0u);
    out[0] = count;
    for (std::size_t i = 0; i < count; ++i)
    {
        wire::AnimusDownloadEntryWire w{};
        w.animusType = animuses[i].animusType;
        w.expLo = static_cast<std::uint32_t>(animuses[i].exp & 0xFFFFFFFFull);
        w.expHi = static_cast<std::uint32_t>((animuses[i].exp >> 32) & 0xFFFFFFFFull);
        w.hp = animuses[i].hp;
        w.fp = animuses[i].fp;
        std::memcpy(out.data() + 1u + i * sizeof(w), &w, sizeof(w));
    }
    return out;
}

core::Result<AnimusDownloadEvent> DecodeAnimusDownloadResult(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    std::uint8_t count = 0;
    if (!reader.Read(count))
    {
        return core::MakeError("AnimusDownload[3,15]: truncated count");
    }
    const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::AnimusDownloadEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("AnimusDownload[3,15]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }
    AnimusDownloadEvent ev{};
    ev.animuses.reserve(count);
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::AnimusDownloadEntryWire w{};
        if (!reader.Read(w))
        {
            return core::MakeError("AnimusDownload[3,15]: read failed");
        }
        const std::uint64_t exp = static_cast<std::uint64_t>(w.expLo) | (static_cast<std::uint64_t>(w.expHi) << 32);
        ev.animuses.push_back(AnimusDownloadEntry{w.animusType, exp, w.hp, w.fp});
    }
    return ev;
}

// [3,26] sub_557330 (RF_Online_415.bin.c:323109)
std::vector<std::uint8_t> EncodeAnimusDestroy(std::uint16_t objIndex, std::uint32_t serial, std::uint8_t destroyCode)
{
    return SerializeStruct(wire::ObjectDestroyByIndexWire{objIndex, serial, destroyCode});
}

core::Result<ObjectDestroyWave7Event> DecodeAnimusDestroy(std::span<const std::uint8_t> payload)
{
    return DecodeDestroyByIndex(ObjectDestroyWave7Event::Kind::AnimusDestroy, payload, "AnimusDestroy[3,26]");
}

// [3,27] sub_5574B0 (RF_Online_415.bin.c:323178) & ZoneProtocol.gen.h
std::vector<std::uint8_t> EncodeTowerDestroy(std::uint16_t objIndex, std::uint32_t serial, std::uint8_t destroyCode,
                                             std::uint32_t masterSerial)
{
    return SerializeStruct(wire::TowerDestroyZocl{objIndex, serial, destroyCode, masterSerial});
}

core::Result<ObjectDestroyWave7Event> DecodeTowerDestroy(std::span<const std::uint8_t> payload)
{
    if (payload.size() >= sizeof(wire::TowerDestroyZocl))
    {
        const auto w = ReadExactStruct<wire::TowerDestroyZocl>(payload, "TowerDestroy[3,27]");
        if (!w)
        {
            return w.GetError();
        }
        ObjectDestroyWave7Event ev{};
        ev.kind = ObjectDestroyWave7Event::Kind::TowerDestroy;
        ev.objIndex = w.Value().objIndex;
        ev.serial = w.Value().objSerial;
        ev.codeOrReason = w.Value().destroyCode;
        ev.masterSerial = w.Value().masterSerial;
        return ev;
    }
    return DecodeDestroyByIndex(ObjectDestroyWave7Event::Kind::TowerDestroy, payload, "TowerDestroy[3,27]");
}

// [3,39] sub_558B10 (RF_Online_415.bin.c:323985)
std::vector<std::uint8_t> EncodePlayerMapOut(std::uint8_t reason, std::uint32_t serial, std::uint8_t mapCode)
{
    return SerializeStruct(wire::PlayerMapOutWire{reason, serial, mapCode});
}

core::Result<ObjectDestroyWave7Event> DecodePlayerMapOut(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerMapOutWire>(payload, "PlayerMapOut[3,39]");
    if (!w)
    {
        return w.GetError();
    }
    ObjectDestroyWave7Event ev{};
    ev.kind = ObjectDestroyWave7Event::Kind::PlayerMapOut;
    ev.serial = w.Value().objSerial;
    ev.codeOrReason = w.Value().reason;
    ev.mapCode = w.Value().mapCode;
    return ev;
}

// [3,45] sub_55E270 (RF_Online_415.bin.c:326643)
std::vector<std::uint8_t> EncodeLinkerDownloadResult(const LinkerDownloadEvent& ev)
{
    wire::LinkerDownloadWire w{};
    std::memcpy(w.linkCodes, ev.linkCodes.data(), sizeof(w.linkCodes));
    w.linkLock = ev.linkLock;
    std::memcpy(w.skillWin, ev.skillWin.data(), sizeof(w.skillWin));
    std::memcpy(w.forceWin, ev.forceWin.data(), sizeof(w.forceWin));
    std::memcpy(w.charWin, ev.charWin.data(), sizeof(w.charWin));
    std::memcpy(w.animusWin, ev.animusWin.data(), sizeof(w.animusWin));
    w.invenFlag = ev.invenFlag;
    std::memcpy(w.invenWindow, ev.invenWindow.data(), sizeof(w.invenWindow));
    return SerializeStruct(w);
}

core::Result<LinkerDownloadEvent> DecodeLinkerDownloadResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::LinkerDownloadWire>(payload, "LinkerDownload[3,45]");
    if (!w)
    {
        return w.GetError();
    }
    LinkerDownloadEvent ev{};
    std::memcpy(ev.linkCodes.data(), w.Value().linkCodes, sizeof(w.Value().linkCodes));
    ev.linkLock = w.Value().linkLock;
    std::memcpy(ev.skillWin.data(), w.Value().skillWin, sizeof(w.Value().skillWin));
    std::memcpy(ev.forceWin.data(), w.Value().forceWin, sizeof(w.Value().forceWin));
    std::memcpy(ev.charWin.data(), w.Value().charWin, sizeof(w.Value().charWin));
    std::memcpy(ev.animusWin.data(), w.Value().animusWin, sizeof(w.Value().animusWin));
    ev.invenFlag = w.Value().invenFlag;
    std::memcpy(ev.invenWindow.data(), w.Value().invenWindow, sizeof(w.Value().invenWindow));
    return ev;
}

// [3,50] sub_5579B0 (RF_Online_415.bin.c:323386)
std::vector<std::uint8_t> EncodeMacroDownloadResult(const MacroDownloadEvent& ev)
{
    wire::MacroDownloadWire w{};
    std::memcpy(w.potionItems, ev.potionItems.data(), sizeof(w.potionItems));
    std::memcpy(w.potionThresholds, ev.potionThresholds.data(), sizeof(w.potionThresholds));
    std::memcpy(w.skillMacros, ev.skillMacros.data(), sizeof(w.skillMacros));
    for (std::size_t p = 0; p < 2; ++p)
    {
        for (std::size_t s = 0; s < 5; ++s)
        {
            const std::size_t copyLen = (std::min<std::size_t>)(ev.chatMacros[p][s].size(), 80u);
            if (copyLen > 0)
            {
                std::memcpy(w.chatMacros[p][s], ev.chatMacros[p][s].data(), copyLen);
            }
            w.chatMacros[p][s][80] = '\0';
        }
    }
    return SerializeStruct(w);
}

core::Result<MacroDownloadEvent> DecodeMacroDownloadResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MacroDownloadWire>(payload, "MacroDownload[3,50]");
    if (!w)
    {
        return w.GetError();
    }
    MacroDownloadEvent ev{};
    std::memcpy(ev.potionItems.data(), w.Value().potionItems, sizeof(w.Value().potionItems));
    std::memcpy(ev.potionThresholds.data(), w.Value().potionThresholds, sizeof(w.Value().potionThresholds));
    std::memcpy(ev.skillMacros.data(), w.Value().skillMacros, sizeof(w.Value().skillMacros));
    for (std::size_t p = 0; p < 2; ++p)
    {
        for (std::size_t s = 0; s < 5; ++s)
        {
            ev.chatMacros[p][s] = ReadTrimmedFixedString(w.Value().chatMacros[p][s], sizeof(w.Value().chatMacros[p][s]));
        }
    }
    return ev;
}

// [3,55] sub_559AA0 (RF_Online_415.bin.c:324465)
std::vector<std::uint8_t> EncodeAmpDownloadResult(std::uint8_t ampFlags, std::span<const AmpDownloadEntry> entries)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(entries.size(), 255u));
    const wire::AmpDownloadHeaderWire hdr{ampFlags, count};
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::AmpDownloadEntryWire), 0u);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::size_t i = 0; i < count; ++i)
    {
        const wire::AmpDownloadEntryWire w{entries[i].bagSlot, entries[i].tableCode, entries[i].itemIndex,
                                           entries[i].flagOrQty};
        std::memcpy(out.data() + sizeof(hdr) + i * sizeof(w), &w, sizeof(w));
    }
    return out;
}

core::Result<AmpDownloadEvent> DecodeAmpDownloadResult(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::AmpDownloadHeaderWire hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError("AmpDownload[3,55]: truncated header");
    }
    const std::size_t need = static_cast<std::size_t>(hdr.count) * sizeof(wire::AmpDownloadEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("AmpDownload[3,55]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }
    AmpDownloadEvent ev{};
    ev.ampFlags = hdr.ampFlags;
    ev.entries.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        wire::AmpDownloadEntryWire w{};
        if (!reader.Read(w))
        {
            return core::MakeError("AmpDownload[3,55]: read failed");
        }
        ev.entries.push_back(AmpDownloadEntry{w.bagSlot, w.tableCode, w.itemIndex, w.flagOrQty});
    }
    return ev;
}

// [4,7] sub_59FA50 -> sub_59DD70 (RF_Online_415.bin.c:365339, 364485)
std::vector<std::uint8_t> EncodeAnimusMove(const AnimusMoveEvent& ev)
{
    wire::AnimusMoveZocl w{};
    w.serial = ev.serial;
    w.curPos[0] = ClampInt16(ev.position.x);
    w.curPos[1] = ClampInt16(ev.position.y);
    w.curPos[2] = ClampInt16(ev.position.z);
    w.tarPos[0] = ClampInt16(ev.targetX);
    w.tarPos[1] = ClampInt16(ev.targetZ);
    w.speed = ev.speed;
    return SerializeStruct(w);
}

core::Result<AnimusMoveEvent> DecodeAnimusMove(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::AnimusMoveZocl>(payload, "AnimusMove[4,7]");
    if (!w)
    {
        return w.GetError();
    }
    return AnimusMoveEvent{
        w.Value().serial,
        UnpackInt16Pos(w.Value().curPos),
        static_cast<float>(w.Value().tarPos[0]),
        static_cast<float>(w.Value().tarPos[1]),
        w.Value().speed,
    };
}
} // namespace synaptix::net
