#include "net/codecs/CodecsEconomy.h"

#include "core/ByteReader.h"
#include "net/CryptFrame.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

core::Result<InvenDownloadEvent> DecodeInvenDownloadResult(std::span<const std::uint8_t> payload)
{
    if (payload.size() < 3)
    {
        return core::MakeError(
            std::format("InvenDownload[3,6]: truncated header ({} bytes)", payload.size()));
    }
    InvenDownloadEvent ev{};
    ev.retCode = payload[0];
    ev.bagCount = payload[1];
    const std::uint8_t count = payload[2];
    const std::size_t avail = payload.size() - 3;
    const std::size_t entryCount = (std::min<std::size_t>)(count, avail / sizeof(wire::InvenItemEntryZocl));
    ev.items.reserve(entryCount);
    for (std::size_t i = 0; i < entryCount; ++i)
    {
        wire::InvenItemEntryZocl w{};
        std::memcpy(&w, payload.data() + 3 + i * sizeof(wire::InvenItemEntryZocl), sizeof(w));
        ev.items.push_back(
            InvenItemData{w.tableCode, w.itemIndex, w.dur, w.clientIndex, w.lv, w.csMethod, w.itemTime});
    }
    return ev;
}

std::vector<std::uint8_t> EncodeLootItemRequest(std::uint16_t itemIndex, std::uint16_t itemSerial)
{
    return PackStructBytes(wire::LootItemRequestClzo{itemIndex, itemSerial});
}

std::vector<std::uint8_t> EncodeDropItemRequest(std::uint8_t storageCode, std::uint16_t itemSerial,
                                                std::uint8_t overlapNum)
{
    return PackStructBytes(wire::DropItemRequestClzo{storageCode, itemSerial, overlapNum});
}

std::vector<std::uint8_t> EncodeUsePotionRequest(std::uint8_t targetId, std::uint16_t targetIndex,
                                                     std::uint32_t targetSerial, std::uint8_t storageCode,
                                                     std::uint16_t itemSerial, std::uint8_t useNum)
{
    return PackStructBytes(
        wire::UsePotionRequestClzo{targetId, targetIndex, targetSerial, storageCode, itemSerial, useNum});
}

std::vector<std::uint8_t> EncodeEquipPartRequest(std::uint8_t storageCode, std::uint16_t itemSerial)
{
    return PackStructBytes(wire::EquipPartRequestClzo{storageCode, itemSerial, 0});
}

std::vector<std::uint8_t> EncodeOffPartRequest(std::uint8_t partType, std::uint16_t itemSerial)
{
    return PackStructBytes(wire::OffPartRequestClzo{partType, itemSerial, 0});
}

std::vector<std::uint8_t> EncodeShopBuyRequest(std::uint32_t storeIndex, std::span<const ShopOrderEntry> orders,
                                               std::uint32_t npcSerial)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(orders.size(), 100));
    wire::ShopBuyHeaderClzo hdr{};
    hdr.storeIndex = storeIndex;
    hdr.buyNum = count;
    hdr.npcSerial = npcSerial;

    std::vector<std::uint8_t> out(sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::ShopBuyEntryClzo), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::ShopBuyEntryClzo entry{};
        entry.storageCode = orders[i].storageCode;
        entry.itemIndex = orders[i].goodIndex;
        entry.amount = orders[i].amount;
        std::memcpy(out.data() + sizeof(hdr) + static_cast<std::size_t>(i) * sizeof(entry), &entry, sizeof(entry));
    }
    return out;
}

std::vector<std::uint8_t> EncodeShopSellRequest(std::uint32_t storeIndex, std::span<const ShopOrderEntry> orders,
                                                std::uint32_t npcSerial)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(orders.size(), 100));
    wire::ShopSellHeaderClzo hdr{};
    hdr.storeIndex = storeIndex;
    hdr.sellNum = count;
    hdr.npcSerial = npcSerial;

    std::vector<std::uint8_t> out(sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::ShopSellEntryClzo), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::ShopSellEntryClzo entry{};
        entry.storageCode = orders[i].storageCode;
        entry.itemSerial = orders[i].goodIndex;
        entry.amount = orders[i].amount;
        std::memcpy(out.data() + sizeof(hdr) + static_cast<std::size_t>(i) * sizeof(entry), &entry, sizeof(entry));
    }
    return out;
}

std::vector<std::uint8_t> EncodeShopRepairRequest(std::uint16_t storeIndex)
{
    return PackStructBytes(storeIndex);
}

std::vector<std::uint8_t> EncodeUnitRepairRequest(std::uint8_t slot, std::uint32_t npcSerial, std::uint16_t part0,
                                                  std::uint16_t part1)
{
    wire::UnitRepairReqClzo w{};
    w.slot = slot;
    w.npcSerial = npcSerial;
    w.parts[0] = part0;
    w.parts[1] = part1;
    return PackStructBytes(w);
}

core::Result<LootResultEvent> DecodeLootItemResult(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("LootItemResult[7,3]: empty payload");
    }
    if (payload[0] != 0 && payload.size() < sizeof(wire::TakeGndItemResultZocl))
    {
        return LootResultEvent{payload[0], 0, 0, 0, 0};
    }
    const auto w = ReadExactStruct<wire::TakeGndItemResultZocl>(payload, "LootItemResult[7,3]");
    if (!w)
    {
        return w.GetError();
    }
    return LootResultEvent{w.Value().errCode, w.Value().itemTable, w.Value().itemRecIndex, w.Value().itemSerial,
                           w.Value().durOrQty};
}

core::Result<EquipResultEvent> DecodeEquipResult(std::span<const std::uint8_t> payload, bool isEquip)
{
    if (payload.empty())
    {
        return core::MakeError("EquipResult[7,10/12/14]: empty payload");
    }
    EquipResultEvent ev{};
    ev.errCode = payload[0];
    ev.isEquip = isEquip;
    if (payload.size() >= 4)
    {
        ev.slot = payload[1];
        std::memcpy(&ev.itemSerial, payload.data() + 2, sizeof(ev.itemSerial));
    }
    return ev;
}

core::Result<ShopResultEvent> DecodeShopBuySuccess(std::span<const std::uint8_t> payload)
{
    const auto hdr = ReadExactStruct<wire::ShopBuySuccessHeaderZocl>(payload, "ShopBuySuccess[12,2]");
    if (!hdr)
    {
        return hdr.GetError();
    }
    const std::size_t expectedMin = sizeof(wire::ShopBuySuccessHeaderZocl) +
                                    static_cast<std::size_t>(hdr.Value().buyNum) * sizeof(wire::ShopBuySuccessEntryZocl);
    if (payload.size() < expectedMin)
    {
        return core::MakeError(
            std::format("ShopBuySuccess[12,2]: truncated items ({} < {} bytes)", payload.size(), expectedMin));
    }
    std::uint16_t firstSerial = 0;
    if (hdr.Value().buyNum > 0)
    {
        wire::ShopBuySuccessEntryZocl first{};
        std::memcpy(&first, payload.data() + sizeof(wire::ShopBuySuccessHeaderZocl), sizeof(first));
        firstSerial = first.newSerial;
    }
    return ShopResultEvent{0, true, false, hdr.Value().dalant, hdr.Value().gold, firstSerial};
}

core::Result<ShopResultEvent> DecodeShopBuyFail(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ShopBuyFailZocl>(payload, "ShopBuyFail[12,3]");
    if (!w)
    {
        return w.GetError();
    }
    const std::uint8_t err = (w.Value().errCode != 0) ? w.Value().errCode : 1u;
    return ShopResultEvent{err, true, false, w.Value().dalant, w.Value().gold, 0};
}

core::Result<ShopResultEvent> DecodeShopSellResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ShopSellResultZocl>(payload, "ShopSellResult[12,5]");
    if (!w)
    {
        return w.GetError();
    }
    const std::uint8_t err = (w.Value().bSuccess == 1) ? 0u : ((w.Value().errCode != 0) ? w.Value().errCode : 1u);
    return ShopResultEvent{err, false, false, w.Value().dalant, w.Value().gold, 0};
}

core::Result<ShopResultEvent> DecodeUnitRepairResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::UnitRepairResZocl>(payload, "UnitRepairResult[23,10]");
    if (!w)
    {
        return w.GetError();
    }
    return ShopResultEvent{w.Value().errCode, false, true, w.Value().dalant, w.Value().gold, 0};
}

core::Result<CurrencyDeltaEvent> DecodeLevelUpInform(std::span<const std::uint8_t> payload, std::uint32_t localSerial)
{
    const auto w = ReadExactStruct<wire::LevelUpInformZocl>(payload, "LevelUpInform[11,1]");
    if (!w)
    {
        return w.GetError();
    }
    CurrencyDeltaEvent ev{};
    if (localSerial == 0 || w.Value().serial == localSerial)
    {
        ev.level = w.Value().newLevel;
    }
    return ev;
}

core::Result<CurrencyDeltaEvent> DecodeAlterExpInform(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::AlterExpInformZocl>(payload, "AlterExpInform[11,4]");
    if (!w)
    {
        return w.GetError();
    }
    CurrencyDeltaEvent ev{};
    ev.exp = static_cast<std::uint64_t>(w.Value().expRate);
    return ev;
}

core::Result<CurrencyDeltaEvent> DecodeAlterMoneyInform(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::AlterMoneyInformZocl>(payload, "AlterMoneyInform[11,19]");
    if (!w)
    {
        return w.GetError();
    }
    CurrencyDeltaEvent ev{};
    ev.dalant = w.Value().dalant;
    ev.gold = w.Value().gold;
    return ev;
}

std::vector<std::uint8_t> EncodeOreCuttingRequest(std::uint16_t oreSerial, std::uint16_t processSerial)
{
    return PackStructBytes(wire::OreCuttingRequestClzo{oreSerial, processSerial});
}

std::vector<std::uint8_t> EncodeStorageMoveRequest(std::uint8_t storageCode, std::uint16_t srcSerial,
                                                       std::uint16_t dstSerial)
{
    return PackStructBytes(wire::StorageMoveRequestClzo{storageCode, srcSerial, dstSerial, 0});
}

std::vector<std::uint8_t> EncodeStorageSplitRequest(std::uint16_t itemSerial, std::uint8_t num)
{
    return PackStructBytes(wire::StorageSplitRequestClzo{itemSerial, num});
}

std::vector<std::uint8_t> EncodeStorageCombineRequest(std::uint8_t a, std::uint8_t b, std::uint8_t num)
{
    return PackStructBytes(wire::StorageCombineRequestClzo{a, b, num});
}

std::vector<std::uint8_t> EncodeTradeOkRequest(const std::array<std::uint32_t, 4>& tradeSeed)
{
    const std::array<std::uint32_t, 4> key = CalcCodeKey(tradeSeed);
    wire::TradeOkRequestClzo w{};
    w.codeKey[0] = key[0];
    w.codeKey[1] = key[1];
    w.codeKey[2] = key[2];
    w.codeKey[3] = key[3];
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeMineStartRequest(std::uint8_t mineArea, std::uint8_t oreType, std::int16_t posCode)
{
    return PackStructBytes(wire::MineStartReqClzo{mineArea, oreType, posCode});
}

core::Result<std::vector<std::uint8_t>> EncodePostSendRequest(std::string_view receiver, std::string_view title,
                                                              std::string_view content, std::uint16_t itemSerial,
                                                              std::uint8_t itemAmount, std::uint32_t gold)
{
    wire::PostSendReqClzo w{};
    if (const auto r = CopyFixedField(w.receiver, receiver, "PostSendRequest.receiver", false); !r)
    {
        return r.GetError();
    }
    if (const auto r = CopyFixedField(w.title, title, "PostSendRequest.title", true); !r)
    {
        return r.GetError();
    }
    if (const auto r = CopyFixedField(w.content, content, "PostSendRequest.content", true); !r)
    {
        return r.GetError();
    }
    w.itemSerial = itemSerial;
    w.itemAmount = itemAmount;
    w.gold = gold;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodePostSerialRequest(std::uint32_t mailSerial)
{
    return PackStructBytes(mailSerial);
}

core::Result<PostEvent> DecodePostPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    PostEvent ev{};
    switch (subType)
    {
    case wire::kSubPostSendRes:
    {
        const auto w = ReadExactStruct<wire::PostSendResZocl>(payload, "PostSendRes[58,2]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PostEvent::Action::SendResult;
        ev.errCode = w.Value().errCode;
        ev.gold = w.Value().newGold;
        return ev;
    }

    case wire::kSubPostListEntryZocl:
    {
        const auto w = ReadExactStruct<wire::PostListEntryZocl>(payload, "PostListEntry[58,4]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PostEvent::Action::ListEntry;
        ev.storageIndex = w.Value().storageIndex;
        ev.mailSerial = w.Value().mailSerial;
        ev.sender = ReadTrimmedFixedString(w.Value().sender, sizeof(w.Value().sender));
        ev.title = ReadTrimmedFixedString(w.Value().title, sizeof(w.Value().title));
        ev.mailType = w.Value().mailType;
        ev.hasAttach = w.Value().hasAttach;
        ev.state = w.Value().state;
        return ev;
    }

    case wire::kSubPostReadRes:
    {
        const auto w = ReadExactStruct<wire::PostReadResZocl>(payload, "PostReadRes[58,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PostEvent::Action::ReadResult;
        ev.errCode = w.Value().errCode;
        ev.mailSerial = w.Value().mailSerial;
        ev.content = ReadTrimmedFixedString(w.Value().content, sizeof(w.Value().content));
        ev.itemTableCode = w.Value().itemTableCode;
        ev.itemRecIndex = w.Value().itemRecIndex;
        ev.dur = w.Value().dur;
        ev.dur2 = w.Value().dur2;
        ev.lv = w.Value().lv;
        ev.gold = w.Value().gold;
        return ev;
    }

    case wire::kSubPostDeleteRes:
    case wire::kSubPostReturnRes:
    {
        const auto err = ReadSingleByte(payload, "PostActionRes");
        if (!err)
        {
            return err.GetError();
        }
        ev.action =
            (subType == wire::kSubPostDeleteRes) ? PostEvent::Action::DeleteResult : PostEvent::Action::ReturnResult;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubPostRecvItemRes:
    {
        const auto w = ReadExactStruct<wire::PostRecvItemResZocl>(payload, "PostRecvItemRes[58,12]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PostEvent::Action::RecvItemResult;
        ev.mailSerial = w.Value().mailSerial;
        ev.errCode = w.Value().errCode;
        return ev;
    }

    case wire::kSubPostNewMailZocl:
    {
        if (payload.size() < 5u)
        {
            return core::MakeError("PostNewMail[58,13]: truncated payload");
        }
        core::ByteReader reader(payload);
        std::uint8_t state = 0;
        std::uint32_t serial = 0;
        if (!reader.Read(state) || !reader.Read(serial))
        {
            return core::MakeError("PostNewMail[58,13]: read failed");
        }
        ev.action = PostEvent::Action::NewMail;
        ev.state = state;
        ev.mailSerial = serial;
        return ev;
    }

    case wire::kSubPostCheckRes:
    {
        const auto w = ReadExactStruct<wire::PostSendResZocl>(payload, "PostCheckRes[58,15]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PostEvent::Action::CheckResult;
        ev.errCode = w.Value().errCode;
        ev.mailSerial = w.Value().newGold;
        return ev;
    }

    default:
        return core::MakeError(std::format("Post: unsupported subType {}", subType));
    }
}

} // namespace synaptix::net
