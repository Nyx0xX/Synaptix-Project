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
template <class WireEntry, class Fn>
[[nodiscard]] core::Result<void> ReadArrayEntries(std::span<const std::uint8_t> payload, std::size_t offset,
                                                  std::size_t declaredCount, std::size_t maxCount,
                                                  std::string_view label, Fn&& fn)
{
    if (payload.size() < offset)
    {
        return core::MakeError(std::format("{}: truncated header ({} < {} bytes)", label, payload.size(), offset));
    }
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

[[nodiscard]] core::Result<TradeP2pEvent> MakeSimpleTradeResult(TradeP2pEvent::Action action,
                                                                std::span<const std::uint8_t> payload,
                                                                std::string_view label, bool isSlot = false)
{
    const auto b = ReadSingleByte(payload, label);
    if (!b)
    {
        return b.GetError();
    }
    TradeP2pEvent ev{};
    ev.action = action;
    if (isSlot)
    {
        ev.slot = b.Value();
    }
    else
    {
        ev.errCode = b.Value();
    }
    return ev;
}

[[nodiscard]] core::Result<UtsEvent> MakeSimpleUtsResult(UtsEvent::Action action, std::span<const std::uint8_t> payload,
                                                         std::string_view label, bool isTax = false)
{
    const auto b = ReadSingleByte(payload, label);
    if (!b)
    {
        return b.GetError();
    }
    UtsEvent ev{};
    ev.action = action;
    if (isTax)
    {
        ev.taxRate = b.Value();
    }
    else
    {
        ev.errCode = b.Value();
    }
    return ev;
}
} // namespace

// --- [18, x] ItemTrade P2P encoders & decoder ---
std::vector<std::uint8_t> EncodeTradeAskRequest(std::uint16_t targetIndex)
{
    return SerializeStruct(targetIndex);
}

std::vector<std::uint8_t> EncodeTradeAnswerRequest(std::uint16_t askerIndex, std::uint32_t askerSerial)
{
    return SerializeStruct(wire::TradeAskerWire{askerIndex, askerSerial});
}

std::vector<std::uint8_t> EncodeTradePadRequest(std::uint8_t pad)
{
    return SerializeStruct(pad);
}

std::vector<std::uint8_t> EncodeTradeAddItemRequest(std::uint8_t storageCode, std::uint32_t itemSerial,
                                                    std::uint8_t tradeSlot, std::uint8_t quantity)
{
    return SerializeStruct(wire::TradeAddItemReqClzo{storageCode, itemSerial, tradeSlot, quantity});
}

std::vector<std::uint8_t> EncodeTradeDelItemRequest(std::uint8_t tradeSlot)
{
    return SerializeStruct(tradeSlot);
}

std::vector<std::uint8_t> EncodeTradeSetMoneyRequest(std::uint8_t currency, std::uint32_t amount)
{
    return SerializeStruct(wire::TradeMoneyWire{currency, amount});
}

std::vector<std::uint8_t> EncodeTradeConfirmRequest(const std::array<std::uint8_t, 16>& codeKey)
{
    std::vector<std::uint8_t> out(codeKey.size());
    std::memcpy(out.data(), codeKey.data(), codeKey.size());
    return out;
}

core::Result<TradeP2pEvent> DecodeTradeP2pPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    TradeP2pEvent ev{};
    switch (subType)
    {
    case wire::kSubTradeAskRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::AskResult, payload, "TradeAskRes[18,2]");
    case wire::kSubTradeAnswerRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::AnswerResult, payload, "TradeAnswerRes[18,5]");
    case wire::kSubTradeCancelRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::CancelResult, payload, "TradeCancelRes[18,8]");
    case wire::kSubTradeLockRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::LockResult, payload, "TradeLockRes[18,11]");
    case wire::kSubTradeAddItemRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::AddItemResult, payload, "TradeAddItemRes[18,14]");
    case wire::kSubTradeDelItemRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::DelItemResult, payload, "TradeDelItemRes[18,17]");
    case wire::kSubTradeDeletedItemZocl:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::PeerDeletedItem, payload, "TradeDelItemZocl[18,18]", true);
    case wire::kSubTradeSetMoneyRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::SetMoneyResult, payload, "TradeSetMoneyRes[18,20]");
    case wire::kSubTradeOkRes:
        return MakeSimpleTradeResult(TradeP2pEvent::Action::OkResult, payload, "TradeOkRes[18,23]");
    case wire::kSubTradeAskedZocl:
    {
        const auto w = ReadExactStruct<wire::TradeAskerWire>(payload, "TradeAsked[18,3]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TradeP2pEvent::Action::IncomingRequest;
        ev.askerIndex = w.Value().wIndex;
        ev.askerSerial = w.Value().dwSerial;
        return ev;
    }
    case wire::kSubTradeSeed:
    {
        const auto w = ReadExactStruct<wire::TradeSeedZocl>(payload, "TradeSeed[18,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TradeP2pEvent::Action::SessionStarted;
        ev.askerIndex = w.Value().wAskerIdx;
        ev.askerSerial = w.Value().dwAskerSerial;
        ev.askerFreeSlots = w.Value().byAskerFreeSlots;
        ev.answerIndex = w.Value().wAnsIdx;
        ev.answerSerial = w.Value().dwAnsSerial;
        ev.answerFreeSlots = w.Value().byAnsFreeSlots;
        std::memcpy(ev.codeKey.data(), w.Value().byCodeKey, ev.codeKey.size());
        return ev;
    }
    case wire::kSubTradeCanceledZocl:
        ev.action = TradeP2pEvent::Action::PeerCanceled;
        return ev;
    case wire::kSubTradeLockedZocl:
        ev.action = TradeP2pEvent::Action::PeerLocked;
        return ev;
    case wire::kSubTradeOkZocl:
        ev.action = TradeP2pEvent::Action::PeerPressedOk;
        return ev;
    case wire::kSubTradeAbortedZocl:
        ev.action = TradeP2pEvent::Action::Aborted;
        return ev;
    case wire::kSubTradeAddedItemZocl:
    {
        const auto w = ReadExactStruct<wire::TradeAddedItemZocl>(payload, "TradeAddedItem[18,15]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TradeP2pEvent::Action::PeerAddedItem;
        ev.slot = w.Value().bySlot;
        ev.tableCode = w.Value().byTableCode;
        ev.itemIndex = w.Value().wItemIdx;
        ev.durOrQty = w.Value().dwDur;
        ev.maxDur = w.Value().dwMaxDur;
        ev.lvBit = w.Value().dwLvBit;
        ev.quantity = w.Value().byQty;
        ev.csMethod = w.Value().byCsMethod;
        ev.csEndTime = w.Value().dwCsEndTime;
        return ev;
    }
    case wire::kSubTradeMoneyZocl:
    {
        const auto w = ReadExactStruct<wire::TradeMoneyWire>(payload, "TradeMoneyZocl[18,21]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TradeP2pEvent::Action::PeerSetMoney;
        ev.currency = w.Value().byCurrency;
        ev.amount = w.Value().dwAmount;
        return ev;
    }
    case wire::kSubTradeCompleteZocl:
    {
        const auto w = ReadExactStruct<wire::TradeCompleteZocl>(payload, "TradeComplete[18,25]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TradeP2pEvent::Action::Completed;
        ev.newDalant = w.Value().dwNewDalant;
        ev.newGold = w.Value().dwNewGold;
        ev.firstSerial = w.Value().wFirstSerial;
        ev.success = w.Value().bSuccess != 0;
        return ev;
    }
    default:
        return core::MakeError(std::format("TradeP2P[18,{}]: unsupported subtype", subType));
    }
}

// --- [30, x] UTS encoders & decoder ---
std::vector<std::uint8_t> EncodeUtsRegisterRequest(std::uint8_t storage, std::uint16_t itemSerial, std::uint8_t qty,
                                                   std::uint8_t tableCode, std::uint16_t itemIdx, std::uint32_t price,
                                                   std::uint8_t taxRate, std::uint32_t npcSerial)
{
    return SerializeStruct(
        wire::UtsRegisterReqClzo{storage, itemSerial, qty, tableCode, itemIdx, price, taxRate, npcSerial});
}

std::vector<std::uint8_t> EncodeUtsChangePriceRequest(std::uint8_t storage, std::uint16_t itemSerial,
                                                      std::uint32_t registSerial, std::uint32_t newPrice,
                                                      std::uint8_t taxRate)
{
    return SerializeStruct(wire::UtsChangePriceReqClzo{storage, itemSerial, registSerial, newPrice, taxRate});
}

std::vector<std::uint8_t> EncodeUtsCancelRequest(std::uint8_t storage, std::uint16_t itemSerial,
                                                 std::uint32_t registSerial)
{
    return SerializeStruct(wire::UtsCancelReqClzo{storage, itemSerial, registSerial});
}

std::vector<std::uint8_t> EncodeUtsTaxRateRequest()
{
    return {};
}

std::vector<std::uint8_t> EncodeUtsBuyRequest(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                              std::span<const wire::UtsBuyEntryClzo> items, std::uint32_t npcSerial)
{
    wire::UtsBuyReqClzo w{};
    w.byDiv = div;
    w.byClass = cls;
    w.bySubClass = subCls;
    const std::size_t count = (std::min<std::size_t>)(items.size(), 10u);
    w.byCount = static_cast<std::uint8_t>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        w.items[i] = items[i];
    }
    w.dwNpcSerial = npcSerial;
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeUtsSearchRequest(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                                 std::uint8_t sortMode, std::uint16_t page, std::uint32_t version,
                                                 std::uint32_t npcSerial)
{
    return SerializeStruct(wire::UtsSearchReqClzo{div, cls, subCls, sortMode, page, version, npcSerial});
}

std::vector<std::uint8_t> EncodeUtsReRegisterRequest(std::uint8_t taxRate,
                                                     std::span<const wire::UtsReRegEntryClzo> entries)
{
    wire::UtsReRegisterReqClzo w{};
    const std::size_t count = (std::min<std::size_t>)(entries.size(), 10u);
    w.byCount = static_cast<std::uint8_t>(count);
    w.byTaxRate = taxRate;
    for (std::size_t i = 0; i < count; ++i)
    {
        w.entries[i] = entries[i];
    }
    return SerializeStruct(w);
}

core::Result<UtsEvent> DecodeUtsPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    UtsEvent ev{};
    switch (subType)
    {
    case wire::kSubUtsStateNoticeZocl:
        return MakeSimpleUtsResult(UtsEvent::Action::StateNotice, payload, "UtsState[30,6]");
    case wire::kSubUtsCancelRes:
        return MakeSimpleUtsResult(UtsEvent::Action::CancelResult, payload, "UtsCancelRes[30,12]");
    case wire::kSubUtsRegisterErrZocl:
        return MakeSimpleUtsResult(UtsEvent::Action::RegisterFailure, payload, "UtsRegisterErr[30,29]");
    case wire::kSubUtsReRegisterAckZocl:
        return MakeSimpleUtsResult(UtsEvent::Action::ReRegisterAck, payload, "UtsReRegisterAck[30,36]", true);
    case wire::kSubUtsTaxSyncZocl:
        return MakeSimpleUtsResult(UtsEvent::Action::TaxSync, payload, "UtsTaxSync[30,39]", true);
    case wire::kSubUtsShelfStatusZocl:
    {
        if (payload.empty())
        {
            return core::MakeError("UtsShelfStatus[30,40]: empty payload");
        }
        ev.action = UtsEvent::Action::ShelfStatusNotice;
        if (payload.size() >= 6u)
        {
            std::memcpy(&ev.slotOrSplitSerial, payload.data() + 4, sizeof(ev.slotOrSplitSerial));
        }
        else
        {
            ev.errCode = payload[0];
        }
        return ev;
    }
    case wire::kSubUtsSoldZocl:
    {
        const auto w = ReadExactStruct<wire::UtsSoldZocl>(payload, "UtsSold[30,9]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UtsEvent::Action::ItemSold;
        ev.itemSerial = w.Value().wItemSerial;
        ev.price = w.Value().dwSoldPrice;
        ev.taxOrFee = w.Value().dwTax;
        ev.newDalant = w.Value().dwNewDalant;
        return ev;
    }
    case wire::kSubUtsChangePriceRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UtsChangePriceRes[30,10]: empty payload");
        }
        if (payload[0] != 0 && payload.size() < sizeof(wire::UtsChangePriceResZocl))
        {
            ev.action = UtsEvent::Action::ChangePriceResult;
            ev.errCode = payload[0];
            return ev;
        }
        const auto w = ReadExactStruct<wire::UtsChangePriceResZocl>(payload, "UtsChangePriceRes[30,10]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UtsEvent::Action::ChangePriceResult;
        ev.errCode = w.Value().byErr;
        ev.newDalant = w.Value().dwNewDalant;
        ev.taxOrFee = w.Value().dwFee;
        ev.price = w.Value().dwNewPrice;
        ev.registSerial = w.Value().dwRegistSerial;
        return ev;
    }
    case wire::kSubUtsTaxRateRes:
    {
        const auto w = ReadExactStruct<wire::UtsTaxRateResZocl>(payload, "UtsTaxRate[30,24]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UtsEvent::Action::TaxRateInfo;
        ev.taxRate = w.Value().byTaxRate;
        ev.versionOrParam1 = w.Value().dwParam1;
        ev.param2 = w.Value().dwParam2;
        ev.patriarchName = ReadTrimmedFixedString(w.Value().szPatriarchName, sizeof(w.Value().szPatriarchName));
        return ev;
    }
    case wire::kSubUtsRegisteredListZocl:
    {
        const auto cnt = ReadSingleByte(payload, "UtsRegisteredList[30,25]");
        if (!cnt)
        {
            return cnt.GetError();
        }
        ev.action = UtsEvent::Action::RegisteredList;
        const auto arr = ReadArrayEntries<wire::UtsRegisteredEntryZocl>(
            payload, 1u, cnt.Value(), 50u, "UtsRegisteredList",
            [&](const wire::UtsRegisteredEntryZocl& e) {
                ev.shelfEntries.push_back(
                    UtsShelfEntry{0u, e.byState, e.wItemSerial, e.dwPrice, 0u, e.dwRegistSerial, e.wLeftTime});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubUtsSoldSummaryZocl:
    {
        const auto hdr = ReadExactStruct<wire::UtsSoldSummaryHeaderZocl>(payload, "UtsSoldSummary[30,26]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        ev.action = UtsEvent::Action::SoldSummary;
        ev.price = hdr.Value().dwTotalPrice;
        ev.taxOrFee = hdr.Value().dwTotalTax;
        ev.newDalant = hdr.Value().dwNewDalant;
        const auto arr = ReadArrayEntries<wire::UtsSoldSummaryEntryZocl>(
            payload, sizeof(wire::UtsSoldSummaryHeaderZocl), hdr.Value().byCount, 50u, "UtsSoldSummary",
            [&](const wire::UtsSoldSummaryEntryZocl& e) {
                ev.shelfEntries.push_back(UtsShelfEntry{0u, 0u, e.wItemSerial, e.dwSoldPrice, e.dwTax, 0u, 0u});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubUtsShelfAddZocl:
    {
        const auto w = ReadExactStruct<wire::UtsShelfAddZocl>(payload, "UtsShelfAdd[30,27]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UtsEvent::Action::ShelfAdd;
        ev.itemSerial = w.Value().wItemSerial;
        ev.price = w.Value().dwPrice;
        ev.registSerial = w.Value().dwRegistSerial;
        return ev;
    }
    case wire::kSubUtsRegisterRes:
    {
        const auto w = ReadExactStruct<wire::UtsRegisterResZocl>(payload, "UtsRegisterRes[30,28]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UtsEvent::Action::RegisterSuccess;
        ev.itemSerial = w.Value().wItemSerial;
        ev.price = w.Value().dwPrice;
        ev.registSerial = w.Value().dwRegistSerial;
        ev.slotOrSplitSerial = w.Value().wSplitSerial;
        ev.splitRem = w.Value().bySplitRem;
        ev.newDalant = w.Value().dwNewDalant;
        return ev;
    }
    case wire::kSubUtsBuyRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UtsBuyRes[30,31]: empty payload");
        }
        if (payload[0] != 0 && payload[0] != 0xFFu && payload.size() < sizeof(wire::UtsBuyResultHeaderZocl))
        {
            ev.action = UtsEvent::Action::BuyResult;
            ev.errCode = payload[0];
            return ev;
        }
        const auto hdr = ReadExactStruct<wire::UtsBuyResultHeaderZocl>(payload, "UtsBuyRes[30,31]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        ev.action = UtsEvent::Action::BuyResult;
        ev.errCode = hdr.Value().byErr;
        ev.newDalant = hdr.Value().dwNewDalant;
        const auto arr = ReadArrayEntries<wire::UtsBuyResultEntryWire>(
            payload, sizeof(wire::UtsBuyResultHeaderZocl), hdr.Value().byCount, 10u, "UtsBuyResultEntries",
            [&](const wire::UtsBuyResultEntryWire& b) {
                ev.buyResults.push_back(UtsBuyResultEntry{b.byItemErr, b.wFailParam, b.wNewItemSerial, b.byTableCode,
                                                          b.wItemIndex, b.dwDurOrQty, b.dwMaxDur, b.dwLvBit});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubUtsSearchRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UtsSearchRes[30,33]: empty payload");
        }
        if (payload[0] != 0 && payload.size() < sizeof(wire::UtsSearchResultHeaderZocl))
        {
            ev.action = UtsEvent::Action::SearchResult;
            ev.errCode = payload[0];
            return ev;
        }
        const auto hdrRes = ReadExactStruct<wire::UtsSearchResultHeaderZocl>(payload, "UtsSearchRes[30,33]");
        if (!hdrRes)
        {
            return hdrRes.GetError();
        }
        const auto& hdr = hdrRes.Value();
        ev.action = UtsEvent::Action::SearchResult;
        ev.errCode = hdr.byErr;
        ev.page = hdr.wPage;
        ev.total = hdr.wTotal;
        ev.div = hdr.byDiv;
        ev.cls = hdr.byClass;
        ev.subCls = hdr.bySubClass;
        ev.versionOrParam1 = hdr.dwVersion;
        const auto arr = ReadArrayEntries<wire::UtsSearchEntryWire>(
            payload, sizeof(wire::UtsSearchResultHeaderZocl), hdr.byCount, 10u, "UtsSearchEntries",
            [&](const wire::UtsSearchEntryWire& s) {
                UtsSearchEntry entry{};
                entry.registSerial = s.dwRegistSerial;
                entry.itemIndex = s.wItemIndex;
                entry.durOrQty = s.dwDurOrQty;
                entry.maxDur = s.dwMaxDur;
                entry.lvBit = s.dwLvBit;
                entry.price = s.dwPrice;
                std::memcpy(entry.extra.data(), s.byExtra, entry.extra.size());
                ev.searchResults.push_back(entry);
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubUtsReRegisterBatchRes:
    {
        const auto hdr = ReadExactStruct<wire::UtsReRegBatchHeaderZocl>(payload, "UtsReRegBatch[30,37]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        ev.action = UtsEvent::Action::ReRegisterBatchResult;
        ev.newDalant = hdr.Value().dwNewDalant;
        const auto arr = ReadArrayEntries<wire::UtsReRegBatchEntryZocl>(
            payload, sizeof(wire::UtsReRegBatchHeaderZocl), hdr.Value().byCount, 10u, "UtsReRegBatch",
            [&](const wire::UtsReRegBatchEntryZocl& e) {
                ev.shelfEntries.push_back(UtsShelfEntry{e.byErr, e.bSuccess, e.wItemSerial, e.dwPrice, 0u,
                                                        e.dwRegistSerial, e.wLeftTime});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubUtsExpiredReturnZocl:
    {
        if (payload.size() < 2u)
        {
            return core::MakeError("UtsExpiredReturn[30,38]: truncated header");
        }
        ev.action = UtsEvent::Action::ExpiredReturn;
        const auto arr = ReadArrayEntries<wire::UtsExpiredReturnEntryZocl>(
            payload, 2u, payload[1], 50u, "UtsExpiredReturn",
            [&](const wire::UtsExpiredReturnEntryZocl& e) {
                ev.shelfEntries.push_back(UtsShelfEntry{0u, 0u, e.wItemSerial, e.dwPrice, 0u, e.dwRegistSerial, 0u});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    default:
        return core::MakeError(std::format("UTS[30,{}]: unsupported subtype", subType));
    }
}

// --- [57, x] CashShop encoders & decoder ---
std::vector<std::uint8_t> EncodeCashShopOpenRequest()
{
    return SerializeStruct(std::uint8_t{0});
}

std::vector<std::uint8_t> EncodeCashShopBuyRequest(std::uint8_t bundleIdx,
                                                   std::span<const wire::CashShopBuyEntryWire> items)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min<std::size_t>)(items.size(), 20u));
    wire::CashShopBuyHeaderClzo hdr{};
    hdr.byCount = count;
    hdr.byBundleIdx = bundleIdx;
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::CashShopBuyEntryWire), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (count > 0)
    {
        std::memcpy(out.data() + sizeof(hdr), items.data(),
                    static_cast<std::size_t>(count) * sizeof(wire::CashShopBuyEntryWire));
    }
    return out;
}

core::Result<CashShopEvent> DecodeCashShopPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    CashShopEvent ev{};
    switch (subType)
    {
    case wire::kSubCashShopErrorZocl:
    {
        const auto err = ReadSingleByte(payload, "CashShopError[57,0]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = CashShopEvent::Action::Error;
        ev.errOrChannel = err.Value();
        return ev;
    }
    case wire::kSubCashShopOpenRes:
    {
        const auto hdr = ReadExactStruct<wire::CashShopOpenHeaderZocl>(payload, "CashShopOpen[57,2]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        ev.action = CashShopEvent::Action::OpenAck;
        ev.cashBalance = hdr.Value().dwCashBalance;
        ev.flag0 = hdr.Value().byFlag4;
        ev.flag1 = hdr.Value().byFlag5;
        if (hdr.Value().bHasPromo != 0 && payload.size() > sizeof(wire::CashShopOpenHeaderZocl))
        {
            ev.promoData.assign(payload.begin() + sizeof(wire::CashShopOpenHeaderZocl), payload.end());
        }
        return ev;
    }
    case wire::kSubCashShopBuyRes:
    {
        const auto hdr = ReadExactStruct<wire::CashShopBuyResHeaderZocl>(payload, "CashShopBuyRes[57,4]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        ev.action = CashShopEvent::Action::PurchaseResult;
        ev.cashBalance = hdr.Value().dwNewCashBalance;
        const auto arr = ReadArrayEntries<wire::CashShopPurchasedItemWire>(
            payload, sizeof(wire::CashShopBuyResHeaderZocl), hdr.Value().byItemCount, 20u, "CashShopPurchasedItems",
            [&](const wire::CashShopPurchasedItemWire& p) {
                ev.purchasedItems.push_back(CashShopPurchasedItem{
                    p.byTableCode, p.wItemIndex, p.dwDurOrQty, p.dwLvBit, p.dwItemSerial, p.byCsMethod, p.dwCsEndTime});
            });
        if (!arr)
        {
            return arr.GetError();
        }
        return ev;
    }
    case wire::kSubCashShopCloseZocl:
    {
        ev.action = CashShopEvent::Action::CloseAck;
        ev.errOrChannel = payload.empty() ? 0u : payload[0];
        return ev;
    }
    case wire::kSubCashShopEventScheduleZocl:
    case wire::kSubCashShopLimitedOfferZocl:
    {
        if (payload.size() < 2u)
        {
            return core::MakeError("CashShopSchedule[57,7/8]: truncated payload");
        }
        ev.action = (subType == wire::kSubCashShopEventScheduleZocl) ? CashShopEvent::Action::EventSchedule
                                                                      : CashShopEvent::Action::LimitedOffer;
        ev.errOrChannel = payload[0];
        ev.subMode = payload[1];
        if (payload.size() >= sizeof(wire::CashShopScheduleHeaderZocl))
        {
            wire::CashShopScheduleHeaderZocl hdr{};
            std::memcpy(&hdr, payload.data(), sizeof(hdr));
            ev.flag0 = hdr.byDiscountRate;
            if (ev.errOrChannel == 2u && ev.subMode == 2u)
            {
                const auto arr = ReadArrayEntries<wire::CashShopScheduleEntryWire>(
                    payload, sizeof(wire::CashShopScheduleHeaderZocl), hdr.byItemCount, 64u, "CashShopScheduleItems",
                    [&](const wire::CashShopScheduleEntryWire& s) {
                        ev.scheduleItems.push_back(
                            CashShopScheduleEntry{s.byTableCode, s.dwItemCode, s.wStock});
                    });
                if (!arr)
                {
                    return arr.GetError();
                }
            }
        }
        return ev;
    }
    case wire::kSubCashShopBannerZocl:
    {
        if (payload.size() < 2u)
        {
            return core::MakeError("CashShopBanner[57,9]: truncated payload");
        }
        ev.action = CashShopEvent::Action::BannerPopup;
        ev.errOrChannel = payload[0];
        ev.subMode = payload[1];
        if (payload.size() > 2u)
        {
            ev.targetItemCode =
                ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 2), payload.size() - 2u);
        }
        if (payload.size() >= sizeof(wire::CashShopBannerHeaderZocl))
        {
            ev.flag0 = payload[10];
        }
        return ev;
    }
    case wire::kSubCashShopStockZocl:
    {
        const auto w = ReadExactStruct<wire::CashShopStockZocl>(payload, "CashShopStock[57,10]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = CashShopEvent::Action::StockUpdate;
        ev.flag0 = w.Value().byTableCode;
        ev.itemCode = w.Value().dwItemCode;
        ev.remainStock = w.Value().wRemainStock;
        return ev;
    }
    default:
        return core::MakeError(std::format("CashShop[57,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
