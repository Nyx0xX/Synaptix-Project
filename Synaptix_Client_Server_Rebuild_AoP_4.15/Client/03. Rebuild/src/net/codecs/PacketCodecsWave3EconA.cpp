#include "net/codecs/CodecsWave3Economy.h"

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
[[nodiscard]] TrunkItemEntry UnpackTrunkItem(const wire::TrunkItemWire& w) noexcept
{
    return TrunkItemEntry{w.wSerial, w.byTableCode, w.wItemIndex, w.dwDurOrQty, w.dwMaxDur,
                          w.dwLvBit, w.byRace,      w.byCsMethod, w.dwCsEndTime};
}

template <class WireEntry, class Fn>
[[nodiscard]] core::Result<void> ReadArrayEntries(std::span<const std::uint8_t> payload, std::size_t offset,
                                                  std::size_t declaredCount, std::size_t maxCount,
                                                  std::string_view label, Fn&& fn)
{
    if (payload.size() < offset)
        return core::MakeError(std::format("{}: truncated header ({} < {} bytes)", label, payload.size(), offset));
    const std::size_t avail = payload.size() - offset;
    const std::size_t bounded = (std::min)(declaredCount, maxCount);
    const std::size_t count = (std::min)(bounded, avail / sizeof(WireEntry));
    for (std::size_t i = 0; i < count; ++i)
    {
        WireEntry entry{};
        std::memcpy(&entry, payload.data() + offset + i * sizeof(WireEntry), sizeof(entry));
        fn(entry);
    }
    return {};
}

template <class WireHeader, class Elem>
[[nodiscard]] std::vector<std::uint8_t> SerializeHeaderWithTail(const WireHeader& hdr, std::span<const Elem> elems,
                                                                std::size_t count)
{
    const std::size_t safeCount = (std::min)(count, elems.size());
    std::vector<std::uint8_t> out(sizeof(hdr) + safeCount * sizeof(Elem), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (safeCount > 0)
        std::memcpy(out.data() + sizeof(hdr), elems.data(), safeCount * sizeof(Elem));
    return out;
}

[[nodiscard]] core::Result<ItemCraftEvent> MakeSimpleItemResult(ItemCraftEvent::Action action,
                                                                std::span<const std::uint8_t> payload,
                                                                std::string_view label)
{
    const auto err = ReadSingleByte(payload, label);
    if (!err) return err.GetError();
    ItemCraftEvent ev{};
    ev.action = action;
    ev.errCode = err.Value();
    return ev;
}

[[nodiscard]] core::Result<ResourceEvent> MakeSimpleResourceResult(ResourceEvent::Action action,
                                                                   std::span<const std::uint8_t> payload,
                                                                   std::string_view label)
{
    const auto err = ReadSingleByte(payload, label);
    if (!err) return err.GetError();
    ResourceEvent ev{};
    ev.action = action;
    ev.errCode = err.Value();
    return ev;
}
} // namespace

// --- [34, x] Trunk encoders & decoder ---
core::Result<std::vector<std::uint8_t>> EncodeTrunkCreatePasswordRequest(
    std::string_view password, std::uint8_t hintIdx, std::string_view hintAnswer)
{
    wire::TrunkCreatePwReqClzo w{};
    if (const auto r = CopyFixedField(w.szPassword, password, "TrunkCreatePw.password", false); !r) return r.GetError();
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "TrunkCreatePw.hintAnswer", false); !r) return r.GetError();
    w.byHintIdx = hintIdx;
    return SerializeStruct(w);
}

core::Result<std::vector<std::uint8_t>> EncodeTrunkLoginRequest(std::string_view password)
{
    wire::TrunkLoginReqClzo w{};
    if (const auto r = CopyFixedField(w.szPassword, password, "TrunkLogin.password", false); !r) return r.GetError();
    return SerializeStruct(w);
}

core::Result<std::vector<std::uint8_t>> EncodeTrunkChangePasswordRequest(
    std::string_view oldPassword, std::string_view newPassword, std::uint8_t hintIdx, std::string_view hintAnswer)
{
    wire::TrunkChangePwReqClzo w{};
    if (const auto r = CopyFixedField(w.szOldPw, oldPassword, "TrunkChangePw.oldPassword", false); !r) return r.GetError();
    if (const auto r = CopyFixedField(w.szNewPw, newPassword, "TrunkChangePw.newPassword", false); !r) return r.GetError();
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "TrunkChangePw.hintAnswer", false); !r) return r.GetError();
    w.byHintIdx = hintIdx;
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeTrunkPadByteRequest(std::uint8_t pad) { return SerializeStruct(pad); }

std::vector<std::uint8_t> EncodeTrunkReorderRequest(std::uint32_t itemSerial, std::uint8_t slotIdx,
                                                    std::uint8_t storageCode)
{
    return SerializeStruct(wire::TrunkReorderReqClzo{itemSerial, slotIdx, storageCode});
}

std::vector<std::uint8_t> EncodeTrunkStackOpRequest(std::uint16_t srcSerial, std::uint16_t dstSlotOrSerial,
                                                    std::uint16_t qty, std::uint8_t storageCode)
{
    return SerializeStruct(wire::TrunkStackOpReqClzo{srcSerial, dstSlotOrSerial, qty, storageCode});
}

std::vector<std::uint8_t> EncodeTrunkMoveRequest(std::uint8_t srcStore, std::uint8_t dstStore,
                                                 std::uint16_t itemSerial, std::uint8_t dstSlot)
{
    return SerializeStruct(wire::TrunkMoveReqClzo{srcStore, dstStore, itemSerial, dstSlot});
}

std::vector<std::uint8_t> EncodeTrunkSwapRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                 std::uint8_t dstStore, std::uint16_t dstSerial)
{
    return SerializeStruct(wire::TrunkSwapReqClzo{srcStore, srcSerial, dstStore, dstSerial});
}

std::vector<std::uint8_t> EncodeTrunkStackMoveRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                      std::uint8_t dstStore, std::uint16_t dstSerial, std::uint16_t qty)
{
    return SerializeStruct(wire::TrunkStackMoveReqClzo{srcStore, srcSerial, dstStore, dstSerial, qty});
}

std::vector<std::uint8_t> EncodeTrunkMoneyIoRequest(bool deposit, std::uint32_t dalant, std::uint32_t gold)
{
    return SerializeStruct(wire::TrunkMoneyIoReqClzo{static_cast<std::uint8_t>(deposit ? 1u : 0u), dalant, gold});
}

core::Result<std::vector<std::uint8_t>> EncodeTrunkRecoverPasswordRequest(std::string_view hintAnswer)
{
    wire::TrunkRecoverPwReqClzo w{};
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "TrunkRecoverPw.hintAnswer", false); !r) return r.GetError();
    return SerializeStruct(w);
}

core::Result<TrunkEvent> DecodeTrunkPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    TrunkEvent ev{};
    switch (subType)
    {
    case wire::kSubTrunkCreatePwRes:
    {
        const auto w = ReadExactStruct<wire::TrunkCreatePwResZocl>(payload, "TrunkCreatePwRes[34,2]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::CreatePasswordResult;
        ev.errCode = w.Value().byErr;
        ev.newDalant = w.Value().dwNewDalant;
        return ev;
    }
    case wire::kSubTrunkOpenRes:
    {
        if (payload.empty()) return core::MakeError("TrunkOpen[34,4]: empty payload");
        if (payload[0] != 0 && payload.size() < sizeof(wire::TrunkOpenHeaderZocl))
        {
            ev.action = TrunkEvent::Action::OpenContents;
            ev.errCode = payload[0];
            return ev;
        }
        const auto hdrRes = ReadExactStruct<wire::TrunkOpenHeaderZocl>(payload, "TrunkOpen[34,4]");
        if (!hdrRes) return hdrRes.GetError();
        const auto& hdr = hdrRes.Value();
        ev.action = TrunkEvent::Action::OpenContents;
        ev.errCode = hdr.byErr;
        ev.bankDalant = hdr.dBankDalant;
        ev.bankGold = hdr.dBankGold;
        ev.stdPages = hdr.byStdPages;
        ev.extPages = hdr.byExtPages;
        constexpr std::size_t kExtOffset = sizeof(wire::TrunkOpenHeaderZocl);
        constexpr std::size_t kStdOffset = kExtOffset + 40u * sizeof(wire::TrunkItemWire);
        constexpr std::size_t kFullSize = kStdOffset + 100u * sizeof(wire::TrunkItemWire);
        if (hdr.byErr != 0 && payload.size() < kFullSize) return ev;
        if (payload.size() < kFullSize)
            return core::MakeError(std::format("TrunkOpen[34,4]: truncated body ({} < {} bytes)", payload.size(), kFullSize));
        const auto extRes = ReadArrayEntries<wire::TrunkItemWire>(
            payload, kExtOffset, hdr.byExtItemCnt, 40u, "TrunkOpen.ext",
            [&](const wire::TrunkItemWire& item) { ev.extItems.push_back(UnpackTrunkItem(item)); });
        if (!extRes) return extRes.GetError();
        const auto stdRes = ReadArrayEntries<wire::TrunkItemWire>(
            payload, kStdOffset, hdr.byStdItemCnt, 100u, "TrunkOpen.std",
            [&](const wire::TrunkItemWire& item) { ev.stdItems.push_back(UnpackTrunkItem(item)); });
        if (!stdRes) return stdRes.GetError();
        return ev;
    }
    case wire::kSubTrunkChangePwRes:
    case wire::kSubTrunkCloseRes:
    {
        const auto err = ReadSingleByte(payload, "TrunkSimpleRes");
        if (!err) return err.GetError();
        ev.action = (subType == wire::kSubTrunkChangePwRes) ? TrunkEvent::Action::ChangePasswordResult
                                                            : TrunkEvent::Action::CloseResult;
        ev.errCode = err.Value();
        return ev;
    }
    case wire::kSubTrunkExtendStdRes:
    {
        const auto w = ReadExactStruct<wire::TrunkExtendStdResZocl>(payload, "TrunkExtendStd[34,8]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::ExtendStdResult;
        ev.errCode = w.Value().byErr;
        ev.stdPages = w.Value().byNewPages;
        ev.newDalant = w.Value().dwNewDalant;
        return ev;
    }
    case wire::kSubTrunkMergeRes:
    {
        const auto w = ReadExactStruct<wire::TrunkMergeResZocl>(payload, "TrunkMerge[34,11]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::MergeResult;
        ev.errCode = w.Value().byErr;
        ev.srcSerial = w.Value().wSrcSerial;
        ev.srcQty = w.Value().bySrcRem;
        ev.dstQty = w.Value().wDstQty;
        return ev;
    }
    case wire::kSubTrunkSplitRes:
    {
        const auto w = ReadExactStruct<wire::TrunkSplitResZocl>(payload, "TrunkSplit[34,13]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::SplitResult;
        ev.errCode = w.Value().byErr;
        ev.srcSerial = w.Value().wSrcSerial;
        ev.dstSerial = w.Value().wNewSerial;
        ev.srcQty = w.Value().wSrcRem;
        ev.dstQty = w.Value().wNewQty;
        return ev;
    }
    case wire::kSubTrunkMoveRes:
    {
        const auto w = ReadExactStruct<wire::TrunkMoveResZocl>(payload, "TrunkMoveRes[34,17]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::MoveResult;
        ev.opCodeOrHint = w.Value().byOpCode;
        ev.errCode = w.Value().byErr;
        ev.newDalant = w.Value().dwNewDalant;
        return ev;
    }
    case wire::kSubTrunkMoneyIoRes:
    {
        const auto w = ReadExactStruct<wire::TrunkMoneyIoResZocl>(payload, "TrunkMoneyIo[34,19]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::MoneyIoResult;
        ev.errCode = w.Value().byErr;
        ev.bankDalant = w.Value().dBankDalant;
        ev.bankGold = w.Value().dBankGold;
        ev.newDalant = w.Value().dwInvDalant;
        ev.newGold = w.Value().dwInvGold;
        ev.fee = w.Value().dwFee;
        return ev;
    }
    case wire::kSubTrunkHintRes:
    {
        const auto w = ReadExactStruct<wire::TrunkHintResZocl>(payload, "TrunkHint[34,21]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::HintIndexResult;
        ev.errCode = w.Value().byErr;
        ev.opCodeOrHint = w.Value().byHintIdx;
        return ev;
    }
    case wire::kSubTrunkRecoverPwRes:
    {
        const auto w = ReadExactStruct<wire::TrunkRecoverPwResZocl>(payload, "TrunkRecoverPw[34,23]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::RecoverPasswordResult;
        ev.errCode = w.Value().byErr;
        ev.recoveredPassword = ReadTrimmedFixedString(w.Value().szPassword, sizeof(w.Value().szPassword));
        return ev;
    }
    case wire::kSubTrunkExtendExtRes:
    {
        const auto w = ReadExactStruct<wire::TrunkExtendExtResZocl>(payload, "TrunkExtendExt[34,26]");
        if (!w) return w.GetError();
        ev.action = TrunkEvent::Action::ExtendExtResult;
        ev.errCode = w.Value().byErr;
        ev.extPages = w.Value().byAddedExtPages;
        return ev;
    }
    default:
        return core::MakeError(std::format("Trunk[34,{}]: unsupported subtype", subType));
    }
}

// --- [7, x] Item Wave-3 encoders & decoder ---
std::vector<std::uint8_t> EncodeItemMakeRequest(std::uint16_t toolSerial, std::uint16_t recipeIdx,
                                                std::span<const wire::ItemSlotRefWire> materials)
{
    const std::size_t count = (std::min<std::size_t>)(materials.size(), 100u);
    const wire::ItemCraftHeaderClzo hdr{0u, toolSerial, 0u, recipeIdx, static_cast<std::uint8_t>(count)};
    return SerializeHeaderWithTail(hdr, materials, count);
}

std::vector<std::uint8_t> EncodeItemTalicUpgradeRequest(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                        wire::ItemSlotRefWire tool,
                                                        std::span<const wire::ItemSlotRefWire> jewels)
{
    const std::size_t count = (std::min<std::size_t>)(jewels.size(), 4u);
    const wire::ItemUpgradeHeaderClzo hdr{item, talic, tool, static_cast<std::uint8_t>(count)};
    return SerializeHeaderWithTail(hdr, jewels, count);
}

std::vector<std::uint8_t> EncodeItemTalicDowngradeRequest(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                          wire::ItemSlotRefWire tool)
{
    return SerializeStruct(wire::ItemDowngradeReqClzo{item, talic, tool});
}

std::vector<std::uint8_t> EncodeItemOpenBoxRequest(std::uint16_t boxSerial) { return SerializeStruct(boxSerial); }

std::vector<std::uint8_t> EncodeItemHeroCombinePreviewRequest(std::uint32_t npcSerial, std::uint32_t itemSerial,
                                                              std::span<const wire::ItemSlotRefWire> materials,
                                                              std::int64_t timestamp)
{
    wire::ItemHeroCombineReqClzo w{};
    w.dwNpcSerial = npcSerial;
    const std::size_t count = (std::min<std::size_t>)(materials.size(), 5u);
    w.byMatCnt = static_cast<std::uint8_t>(count);
    for (std::size_t i = 0; i < count; ++i) w.mats[i] = materials[i];
    w.dwItemSerial = itemSerial;
    w.llTimestamp = timestamp;
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeItemHeroCombineConfirmRequest(std::uint8_t choiceIdx, std::uint32_t mixId,
                                                              std::span<const std::uint8_t> slots)
{
    wire::ItemHeroCombineConfirmClzo w{};
    w.byChoiceIdx = choiceIdx;
    w.dwMixId = mixId;
    const std::size_t count = (std::min<std::size_t>)(slots.size(), 24u);
    w.bySlotCnt = static_cast<std::uint8_t>(count);
    std::memset(w.bySlots, 0xFF, sizeof(w.bySlots));
    if (count > 0) std::memcpy(w.bySlots, slots.data(), count);
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeItemLinkerRequest(std::uint8_t mode, std::uint32_t itemSerial, std::uint8_t slot,
                                                  std::uint8_t param)
{
    return SerializeStruct(wire::ItemLinkerReqClzo{mode, itemSerial, slot, param});
}

std::vector<std::uint8_t> EncodeItemRadarRequest(std::uint8_t storageCode, std::uint16_t radarSerial,
                                                 std::uint8_t flag)
{
    wire::ItemRadarReqClzo w{};
    w.byStore = storageCode;
    w.wRadarSerial = radarSerial;
    w.byFlag = flag;
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeItemNpcLinkerRequest(std::uint8_t storageCode, std::uint16_t linkerSerial)
{
    return SerializeStruct(wire::ItemNpcLinkerReqClzo{storageCode, linkerSerial, 0u});
}

core::Result<std::vector<std::uint8_t>> EncodeItemRecallScrollRequest(std::uint16_t scrollSerial,
                                                                      std::string_view targetName)
{
    wire::ItemRecallScrollReqClzo w{};
    w.wScrollSerial = scrollSerial;
    if (const auto r = CopyFixedField(w.szTarget, targetName, "ItemRecallScroll.targetName", true); !r)
        return r.GetError();
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeItemMixRequest(std::uint8_t mode, std::span<const wire::ItemMixSlotWire> slots)
{
    wire::ItemMixReqClzo w{};
    w.byMode = mode;
    const std::size_t count = (std::min<std::size_t>)(slots.size(), 24u);
    for (std::size_t i = 0; i < count; ++i) w.slots[i] = slots[i];
    return SerializeStruct(w);
}

core::Result<ItemCraftEvent> DecodeItemWave3Packet(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    ItemCraftEvent ev{};
    switch (subType)
    {
    case wire::kSubItemMakeRes:
        return MakeSimpleItemResult(ItemCraftEvent::Action::MakeResult, payload, "ItemMakeRes[7,16]");
    case wire::kSubItemTalicUpgradeRes:
        return MakeSimpleItemResult(ItemCraftEvent::Action::TalicUpgradeResult, payload, "ItemUpgradeRes[7,18]");
    case wire::kSubItemTalicDowngradeRes:
        return MakeSimpleItemResult(ItemCraftEvent::Action::TalicDowngradeResult, payload, "ItemDowngradeRes[7,20]");
    case wire::kSubItemOpenBoxRes:
        return MakeSimpleItemResult(ItemCraftEvent::Action::OpenBoxResult, payload, "ItemOpenBoxRes[7,22]");
    case wire::kSubItemHeroCombineConfirmRes:
        return MakeSimpleItemResult(ItemCraftEvent::Action::HeroCombineResult, payload, "ItemHeroCombineRes[7,36]");
    case wire::kSubItemHeroCombineRes:
    {
        if (payload.empty()) return core::MakeError("ItemHeroCombinePreview[7,33]: empty payload");
        if (payload[0] != 0 && payload.size() < sizeof(wire::ItemHeroCombineHeaderZocl))
        {
            ev.action = ItemCraftEvent::Action::HeroCombineChoices;
            ev.errCode = payload[0];
            return ev;
        }
        const auto hdrRes = ReadExactStruct<wire::ItemHeroCombineHeaderZocl>(payload, "ItemHeroCombinePreview[7,33]");
        if (!hdrRes) return hdrRes.GetError();
        const auto& hdr = hdrRes.Value();
        ev.action = ItemCraftEvent::Action::HeroCombineChoices;
        ev.errCode = hdr.byErr;
        ev.flagOrMode = hdr.byFlag;
        ev.value = hdr.dwMixId;
        if (hdr.byErr == 0)
        {
            const auto arrRes = ReadArrayEntries<wire::ItemHeroCombineChoiceWire>(
                payload, sizeof(wire::ItemHeroCombineHeaderZocl), hdr.byChoiceCnt, 24u, "HeroCombineChoices",
                [&](const wire::ItemHeroCombineChoiceWire& c) {
                    ev.combineChoices.push_back(
                        HeroCombineChoice{c.bySubType, c.byTableCode, c.wItemIdx, c.dwDur, c.dwLvBit});
                });
            if (!arrRes) return arrRes.GetError();
        }
        return ev;
    }
    case wire::kSubItemLinkerRes:
    {
        const auto w = ReadExactStruct<wire::ItemLinkerResZocl>(payload, "ItemLinkerRes[7,46]");
        if (!w) return w.GetError();
        ev.action = ItemCraftEvent::Action::LinkerResult;
        ev.flagOrMode = w.Value().byMode;
        ev.itemSerial = w.Value().dwItemSerial;
        ev.storageOrTable = w.Value().byFlag;
        return ev;
    }
    case wire::kSubItemRadarRes:
    {
        if (payload.empty()) return core::MakeError("ItemRadarRes[7,50]: empty payload");
        ev.action = ItemCraftEvent::Action::RadarResult;
        if (payload.size() < sizeof(wire::ItemRadarResZocl))
        {
            ev.errCode = payload[0];
            return ev;
        }
        const auto w = ReadExactStruct<wire::ItemRadarResZocl>(payload, "ItemRadarRes[7,50]");
        if (!w) return w.GetError();
        ev.errCode = w.Value().byErr;
        ev.value = w.Value().dwRemainMs;
        return ev;
    }
    case wire::kSubItemNpcLinkerRes:
    {
        if (payload.empty()) return core::MakeError("ItemNpcLinkerRes[7,60]: empty payload");
        ev.action = ItemCraftEvent::Action::NpcLinkerResult;
        if (payload.size() < sizeof(wire::ItemNpcLinkerResZocl))
        {
            ev.errCode = payload[0];
            return ev;
        }
        const auto w = ReadExactStruct<wire::ItemNpcLinkerResZocl>(payload, "ItemNpcLinkerRes[7,60]");
        if (!w) return w.GetError();
        ev.errCode = w.Value().byErr;
        ev.itemSerial = w.Value().wLinkerSerial;
        return ev;
    }
    case wire::kSubItemServerAddZocl:
    {
        const auto w = ReadExactStruct<wire::ItemServerAddZocl>(payload, "ItemServerAdd[7,69]");
        if (!w) return w.GetError();
        ev.action = ItemCraftEvent::Action::ServerAddItem;
        ev.storageOrTable = w.Value().byTableCode;
        ev.itemIndex = w.Value().wItemIdx;
        ev.durOrQty = w.Value().dwDurOrQty;
        ev.lvBit = w.Value().dwLvBit;
        ev.itemSerial = w.Value().dwItemSerial;
        ev.csMethod = w.Value().byCsMethod;
        ev.csEndTime = w.Value().dwCsEndTime;
        return ev;
    }
    case wire::kSubItemServerDelZocl:
    {
        const auto w = ReadExactStruct<wire::ItemServerDelZocl>(payload, "ItemServerDel[7,71]");
        if (!w) return w.GetError();
        ev.action = ItemCraftEvent::Action::ServerDelItem;
        ev.storageOrTable = w.Value().byStorageCode;
        ev.itemSerial = w.Value().wItemSerial;
        return ev;
    }
    case wire::kSubItemMixRes:
    {
        if (payload.empty()) return core::MakeError("ItemMixRes[7,76]: empty payload");
        ev.action = ItemCraftEvent::Action::MixResult;
        if (payload[0] != 0 && payload.size() < sizeof(wire::ItemMixResZocl))
        {
            ev.errCode = payload[0];
            return ev;
        }
        const auto w = ReadExactStruct<wire::ItemMixResZocl>(payload, "ItemMixRes[7,76]");
        if (!w) return w.GetError();
        ev.errCode = w.Value().byErr;
        std::memcpy(ev.mixSlotResults.data(), w.Value().bySlotResult, ev.mixSlotResults.size());
        return ev;
    }
    case wire::kSubItemCashBuffApplyZocl:
    {
        const auto w = ReadExactStruct<wire::ItemCashBuffApplyZocl>(payload, "ItemCashBuffApply[7,108]");
        if (!w) return w.GetError();
        ev.action = ItemCraftEvent::Action::CashBuffApplied;
        ev.errCode = w.Value().byErr;
        ev.itemIndex = w.Value().wPotionIdx;
        ev.itemSerial = w.Value().dwTargetSerial;
        ev.stats = {w.Value().wStat0, w.Value().wStat1, w.Value().wStat2};
        return ev;
    }
    case wire::kSubItemTimedModeZocl:
    {
        const auto w = ReadExactStruct<std::uint16_t>(payload, "ItemTimedMode[7,109]");
        if (!w) return w.GetError();
        ev.action = ItemCraftEvent::Action::TimedMode;
        ev.itemIndex = w.Value();
        return ev;
    }
    case wire::kSubItemTimedBoxResultZocl:
    {
        if (payload.empty()) return core::MakeError("ItemTimedBoxResult[7,110]: empty payload");
        ev.action = ItemCraftEvent::Action::TimedBoxResult;
        ev.flagOrMode = payload[0];
        ev.errCode = payload.size() >= 2 ? payload[1] : 0u;
        return ev;
    }
    default:
        return core::MakeError(std::format("ItemWave3[7,{}]: unsupported subtype", subType));
    }
}

// --- [14, x] Resource encoders & decoder ---
std::vector<std::uint8_t> EncodeResourceMineStartRequest(std::uint8_t oreIndex, std::uint8_t batterySlot3,
                                                         std::uint16_t toolSerial)
{
    return SerializeStruct(wire::MineStartWave3ReqClzo{oreIndex, batterySlot3, toolSerial});
}

std::vector<std::uint8_t> EncodeResourcePadRequest(std::uint8_t pad) { return SerializeStruct(pad); }

std::vector<std::uint8_t> EncodeResourceOreProcRequest(std::uint8_t storeOrNpc, std::uint16_t oreSerial,
                                                       std::uint8_t qty)
{
    return SerializeStruct(wire::OreProcReqClzo{storeOrNpc, oreSerial, qty});
}

std::vector<std::uint8_t> EncodeResourceOreProcPickRequest(std::uint16_t itemIdx, std::uint16_t slotSerial,
                                                           std::uint8_t actionFlag)
{
    return SerializeStruct(wire::OreProcPickReqClzo{itemIdx, slotSerial, actionFlag});
}

std::vector<std::uint8_t> EncodeResourceAutoMineSelectOreRequest(std::uint8_t oreType) { return SerializeStruct(oreType); }

std::vector<std::uint8_t> EncodeResourcePersonalMineOpenRequest(std::uint32_t machineSerial)
{
    return SerializeStruct(machineSerial);
}

std::vector<std::uint8_t> EncodeResourcePersonalMineInstallRequest(std::uint8_t areaIdx,
                                                                   std::uint16_t machineItemSerial)
{
    return SerializeStruct(wire::PersonalMineInstallReqClzo{areaIdx, machineItemSerial});
}

std::vector<std::uint8_t> EncodeResourcePersonalMineUninstallRequest(std::uint32_t machineSerial,
                                                                     std::uint16_t itemSerial)
{
    return SerializeStruct(wire::PersonalMineUninstallReqClzo{machineSerial, itemSerial});
}

std::vector<std::uint8_t> EncodeResourcePersonalMineSelectOreRequest(std::uint32_t machineSerial, std::uint8_t oreIdx)
{
    return SerializeStruct(wire::PersonalMineSelectOreReqClzo{machineSerial, oreIdx});
}

std::vector<std::uint8_t> EncodeResourcePersonalMineInsertBatteryRequest(std::uint32_t machineSerial,
                                                                         std::uint8_t storageCode,
                                                                         std::uint16_t batterySerial)
{
    return SerializeStruct(wire::PersonalMineInsertBatReqClzo{machineSerial, storageCode, batterySerial});
}

std::vector<std::uint8_t> EncodeResourcePersonalMineTakeOreRequest(std::uint32_t machineSerial, std::uint8_t bag,
                                                                   std::uint8_t slot)
{
    return SerializeStruct(wire::PersonalMineTakeOreReqClzo{machineSerial, bag, slot, {}});
}

std::vector<std::uint8_t> EncodeResourcePersonalMineStackRequest(std::uint16_t itemSerial, std::uint8_t qty,
                                                                 std::uint8_t bag, std::uint8_t dstSlot)
{
    return SerializeStruct(wire::PersonalMineStackReqClzo{itemSerial, qty, bag, dstSlot});
}

std::vector<std::uint8_t> EncodeResourcePersonalMinePowerRequest(bool enable)
{
    return SerializeStruct(static_cast<std::uint8_t>(enable ? 1u : 0u));
}

core::Result<ResourceEvent> DecodeResourcePacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    ResourceEvent ev{};
    switch (subType)
    {
    case wire::kSubMineStartRes:
        return MakeSimpleResourceResult(ResourceEvent::Action::MineStartResult, payload, "MineStartRes[14,2]");
    case wire::kSubMineStopRes:
        return MakeSimpleResourceResult(ResourceEvent::Action::MineStopResult, payload, "MineStopRes[14,4]");
    case wire::kSubPersonalMineErrZocl:
        return MakeSimpleResourceResult(ResourceEvent::Action::PersonalMineError, payload, "PersonalMineErr[14,62]");
    case wire::kSubPersonalMineWarnZocl:
        return MakeSimpleResourceResult(ResourceEvent::Action::PersonalMineWarning, payload, "PersonalMineWarn[14,68]");
    case wire::kSubPersonalMineShutdownZocl:
        return MakeSimpleResourceResult(ResourceEvent::Action::PersonalMineShutdown, payload,
                                        "PersonalMineShutdown[14,69]");
    case wire::kSubMineTickZocl:
    {
        if (payload.empty()) return core::MakeError("MineTick[14,6]: empty payload");
        ev.action = ResourceEvent::Action::MineTick;
        if (payload[0] != 0 && payload.size() < sizeof(wire::MineTickZocl))
        {
            ev.errCode = payload[0];
            return ev;
        }
        const auto w = ReadExactStruct<wire::MineTickZocl>(payload, "MineTick[14,6]");
        if (!w) return w.GetError();
        ev.errCode = w.Value().byErr;
        ev.batteryOrDur = w.Value().wBatteryDur;
        ev.oreIndex = w.Value().byOreTable;
        ev.itemOrToolIndex = w.Value().wOreIdx;
        ev.serial16 = w.Value().wNewSerial;
        ev.quantity = w.Value().byQty;
        return ev;
    }
    case wire::kSubMineStartBcastZocl:
    case wire::kSubMineStopBcastZocl:
    {
        const auto w = ReadExactStruct<wire::MineBcastZocl>(payload, "MineBcast[14,7/8]");
        if (!w) return w.GetError();
        ev.action = (subType == wire::kSubMineStartBcastZocl) ? ResourceEvent::Action::MineStartBroadcast
                                                              : ResourceEvent::Action::MineStopBroadcast;
        ev.machineOrPlayerSerial = w.Value().dwPlayerSerial;
        ev.itemOrToolIndex = w.Value().wToolOrRsv;
        return ev;
    }
    case wire::kSubOreProcRes:
    {
        if (payload.empty()) return core::MakeError("OreProcRes[14,10]: empty payload");
        if (payload[0] != 0 && payload.size() < sizeof(wire::OreProcResultHeaderZocl))
        {
            ev.action = ResourceEvent::Action::OreProcResult;
            ev.errCode = payload[0];
            return ev;
        }
        const auto hdr = ReadExactStruct<wire::OreProcResultHeaderZocl>(payload, "OreProcRes[14,10]");
        if (!hdr) return hdr.GetError();
        ev.action = ResourceEvent::Action::OreProcResult;
        ev.errCode = hdr.Value().byErr;
        ev.quantity = hdr.Value().byRemainOreQty;
        ev.currency = hdr.Value().dwNewDalant;
        const auto arr = ReadArrayEntries<wire::OreProcOutputWire>(
            payload, sizeof(wire::OreProcResultHeaderZocl), hdr.Value().byResultCnt, 100u, "OreProcOutputs",
            [&](const wire::OreProcOutputWire& out) { ev.oreProcOutputs.push_back(OreProcResultEntry{out.wBootyIdx, out.byQty}); });
        if (!arr) return arr.GetError();
        return ev;
    }
    case wire::kSubOreProcPickRes:
    {
        const auto w = ReadExactStruct<wire::OreProcPickResZocl>(payload, "OreProcPickRes[14,12]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::OreProcPickResult;
        ev.errCode = w.Value().byErr;
        ev.itemOrToolIndex = w.Value().wItemIdx;
        ev.quantity = w.Value().byQty;
        ev.currency = w.Value().dwNewDalantOrGold;
        return ev;
    }
    case wire::kSubOreProcSellAllRes:
    {
        const auto w = ReadExactStruct<wire::OreProcSellAllResZocl>(payload, "OreProcSellAllRes[14,14]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::OreProcSellAllResult;
        ev.currency = w.Value().dwNewGold;
        ev.errCode = w.Value().byErr;
        return ev;
    }
    case wire::kSubAutoMineStateZocl:
    {
        const auto hdr = ReadExactStruct<wire::AutoMineStateHeaderZocl>(payload, "AutoMineState[14,16]");
        if (!hdr) return hdr.GetError();
        ev.action = ResourceEvent::Action::AutoMineState;
        ev.flagOrState = hdr.Value().byRunning;
        ev.oreIndex = hdr.Value().bySelectedOre;
        ev.batteryOrDur = hdr.Value().dwBattery;
        const auto arr = ReadArrayEntries<wire::AutoMineOreEntryWire>(
            payload, sizeof(wire::AutoMineStateHeaderZocl), hdr.Value().byCount, 100u, "AutoMineItems",
            [&](const wire::AutoMineOreEntryWire& item) {
                ev.machineItems.push_back(
                    AutoMineItemEntry{item.bySlot, item.wItemIdx, 0u, item.byQty, item.byOreTableIdx, item.byDurOrFlag});
            });
        if (!arr) return arr.GetError();
        return ev;
    }
    case wire::kSubAutoMineTakeOreRes:
    {
        const auto w = ReadExactStruct<wire::AutoMineTakeOreResZocl>(payload, "AutoMineTakeOre[14,22]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::AutoMineTakeOreResult;
        ev.errCode = w.Value().byErr;
        ev.serial16 = w.Value().wNewSerial;
        return ev;
    }
    case wire::kSubAutoMineBatteryRes:
    {
        const auto w = ReadExactStruct<wire::AutoMineBatteryResZocl>(payload, "AutoMineBattery[14,25]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::AutoMineBatteryResult;
        ev.flagOrState = w.Value().byMode;
        ev.batteryOrDur = w.Value().dwBattery;
        ev.itemOrToolIndex = w.Value().wParam3;
        return ev;
    }
    case wire::kSubAutoMineOpNoticeZocl:
    {
        if (payload.size() < 2u) return core::MakeError("AutoMineOpNotice[14,27]: truncated payload");
        ev.action = ResourceEvent::Action::AutoMineOpNotice;
        ev.opCode = payload[0];
        ev.errCode = payload[1];
        return ev;
    }
    case wire::kSubAutoMineBatteryTickZocl:
    {
        const auto bat = ReadExactStruct<std::uint32_t>(payload, "AutoMineBatteryTick[14,28]");
        if (!bat) return bat.GetError();
        ev.action = ResourceEvent::Action::AutoMineBatteryTick;
        ev.batteryOrDur = bat.Value();
        return ev;
    }
    case wire::kSubPersonalMineOpenRes:
    {
        if (payload.size() < 8u) return core::MakeError("PersonalMineOpen[14,43]: truncated payload");
        ev.action = ResourceEvent::Action::PersonalMineOpenResult;
        std::memcpy(&ev.currency, payload.data() + 4, sizeof(ev.currency));
        return ev;
    }
    case wire::kSubPersonalMineInstallZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineInstallZocl>(payload, "PersonalMineInstall[14,45]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineInstall;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.itemOrToolIndex = w.Value().wMachineIdx;
        ev.ownerSerial = w.Value().dwOwnerSerial;
        ev.serial16 = w.Value().wItemSerial;
        ev.pos = {w.Value().pos[0], w.Value().pos[1], w.Value().pos[2]};
        ev.flagOrState = w.Value().byFlag;
        return ev;
    }
    case wire::kSubPersonalMineUninstallZocl:
    {
        const auto hdr = ReadExactStruct<wire::PersonalMineUninstallHeaderZocl>(payload, "PersonalMineUninstall[14,47]");
        if (!hdr) return hdr.GetError();
        ev.action = ResourceEvent::Action::PersonalMineUninstall;
        ev.errCode = hdr.Value().bFail;
        ev.ownerSerial = hdr.Value().dwOwnerSerial;
        ev.serial16 = hdr.Value().wItemSerial;
        const auto arr = ReadArrayEntries<wire::PersonalMineUninstallEntryWire>(
            payload, sizeof(wire::PersonalMineUninstallHeaderZocl), hdr.Value().byCount, 100u, "PersonalMineUninstall",
            [&](const wire::PersonalMineUninstallEntryWire& entry) {
                ev.machineItems.push_back(AutoMineItemEntry{0u, 0u, entry.wSlotSerial, 0u, 0u, entry.dwDur});
            });
        if (!arr) return arr.GetError();
        return ev;
    }
    case wire::kSubPersonalMineSelectOreRes:
    case wire::kSubPersonalMineSlotEmptyZocl:
    {
        if (payload.size() < 5u) return core::MakeError("PersonalMineByte[14,49/54]: truncated payload");
        ev.action = (subType == wire::kSubPersonalMineSelectOreRes) ? ResourceEvent::Action::PersonalMineSelectOreResult
                                                                   : ResourceEvent::Action::PersonalMineSlotEmpty;
        ev.oreIndex = payload[4];
        return ev;
    }
    case wire::kSubPersonalMineInsertBatRes:
    {
        const auto w = ReadExactStruct<wire::PersonalMineInsertBatResZocl>(payload, "PersonalMineInsertBat[14,51]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineInsertBatteryResult;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.ownerSerial = w.Value().dwOwnerSerial;
        ev.serial16 = w.Value().wBatterySerial;
        return ev;
    }
    case wire::kSubPersonalMineTakeOreRes:
    {
        const auto w = ReadExactStruct<wire::PersonalMineTakeOreResZocl>(payload, "PersonalMineTakeOre[14,53]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineTakeOreResult;
        ev.batteryOrDur = w.Value().dwRemainDur;
        ev.flagOrState = w.Value().bEmpty;
        return ev;
    }
    case wire::kSubPersonalMineLootTickZocl:
    {
        const auto hdr = ReadExactStruct<wire::PersonalMineLootHeaderZocl>(payload, "PersonalMineLoot[14,55]");
        if (!hdr) return hdr.GetError();
        ev.action = ResourceEvent::Action::PersonalMineLootTick;
        const auto arr = ReadArrayEntries<wire::PersonalMineLootEntryWire>(
            payload, sizeof(wire::PersonalMineLootHeaderZocl), hdr.Value().byCount, 100u, "PersonalMineLoot",
            [&](const wire::PersonalMineLootEntryWire& entry) {
                ev.machineItems.push_back(AutoMineItemEntry{0u, entry.wOreIdx, entry.wSlotSerial, entry.byQty, 0u, 0u});
            });
        if (!arr) return arr.GetError();
        return ev;
    }
    case wire::kSubPersonalMineStackRes:
    {
        const auto w = ReadExactStruct<wire::PersonalMineStackResZocl>(payload, "PersonalMineStack[14,57]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineStackResult;
        ev.serial16 = w.Value().wItemSerial;
        ev.quantity = w.Value().byRemainQty;
        return ev;
    }
    case wire::kSubPersonalMineStateZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineStateZocl>(payload, "PersonalMineState[14,58]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineStateChange;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.ownerSerial = w.Value().dwOwnerSerial;
        ev.flagOrState = w.Value().byState;
        ev.serial16 = w.Value().wItemSerial;
        return ev;
    }
    case wire::kSubPersonalMineAppearZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineAppearZocl>(payload, "PersonalMineAppear[14,59]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineAppear;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.itemOrToolIndex = w.Value().wMachineIdx;
        ev.pos = {w.Value().pos[0], w.Value().pos[1], w.Value().pos[2]};
        ev.flagOrState = w.Value().byRunState;
        ev.ownerSerial = w.Value().dwOwnerSerial;
        return ev;
    }
    case wire::kSubPersonalMineHpZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineHpZocl>(payload, "PersonalMineHp[14,60]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineHp;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.batteryOrDur = w.Value().wHpRate10k;
        return ev;
    }
    case wire::kSubPersonalMineBatGaugeZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineBatGaugeZocl>(payload, "PersonalMineBatGauge[14,64]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineBatteryGauge;
        ev.batteryOrDur = w.Value().dwBattery0;
        ev.currency = w.Value().dwBattery1;
        return ev;
    }
    case wire::kSubPersonalMineDeadZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineDeadZocl>(payload, "PersonalMineDead[14,65]");
        if (!w) return w.GetError();
        ev.action = ResourceEvent::Action::PersonalMineDead;
        ev.machineOrPlayerSerial = w.Value().dwMachineSerial;
        ev.flagOrState = w.Value().byDeadFlag;
        return ev;
    }
    case wire::kSubPersonalMineBatDrainZocl:
    case wire::kSubPersonalMineBatSyncZocl:
    {
        const auto w = ReadExactStruct<wire::PersonalMineBatSyncZocl>(payload, "PersonalMineBatSync[14,66/67]");
        if (!w) return w.GetError();
        ev.action = (subType == wire::kSubPersonalMineBatDrainZocl) ? ResourceEvent::Action::PersonalMineBatteryDrain
                                                                     : ResourceEvent::Action::PersonalMineBatterySync;
        ev.serial16 = w.Value().wBatterySerial;
        ev.flagOrState = w.Value().byState;
        ev.batteryOrDur = w.Value().dwRemainDur;
        return ev;
    }
    default:
        return core::MakeError(std::format("Resource[14,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
