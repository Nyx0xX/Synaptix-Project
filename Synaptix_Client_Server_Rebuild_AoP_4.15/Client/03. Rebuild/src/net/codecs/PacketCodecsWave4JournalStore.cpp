#include "net/codecs/CodecsWave4InvStore.h"

#include "core/ByteReader.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

// --- [24, x] Journal Wave-4 C2S encoders & decoder ---
std::vector<std::uint8_t> EncodeQuestRewardSelectRequest(std::uint8_t questSlot, std::uint8_t actIndex,
                                                         std::uint8_t rewardChoiceIdx)
{
    return SerializeStruct(wire::QuestRewardSelectReqClzo{questSlot, actIndex, rewardChoiceIdx});
}

std::vector<std::uint8_t> EncodeQuestCodeRequest(std::uint32_t questCode)
{
    return SerializeStruct(questCode);
}

std::vector<std::uint8_t> EncodeQuestSlotRequest(std::uint8_t questSlot)
{
    return SerializeStruct(questSlot);
}

std::vector<std::uint8_t> EncodeNpcQuestAcceptRequest(std::uint32_t npcSerial, std::uint32_t questIdx)
{
    return SerializeStruct(wire::QuestAcceptReqClzo{npcSerial, questIdx});
}

std::vector<std::uint8_t> EncodeNpcQuestListRequest(std::uint32_t npcSerial)
{
    return SerializeStruct(npcSerial);
}

core::Result<JournalWave4Event> DecodeJournalWave4Packet(std::uint8_t subType,
                                                         std::span<const std::uint8_t> payload)
{
    JournalWave4Event ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubQuestStartInform:
    case wire::kSubQuestStartInformAlt:
    {
        const auto w = ReadExactStruct<wire::QuestStartInformZocl>(payload, "JournalStart[24,1/111]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = JournalWave4Event::Action::StartInform;
        ev.questSlot = w.Value().slot;
        ev.questType = w.Value().questType;
        ev.questIndex = w.Value().questIndex;
        return ev;
    }

    case wire::kSubQuestTimerSyncZocl:
    {
        const auto w = ReadExactStruct<wire::QuestTimerSyncZocl>(payload, "JournalTimerSync[24,2]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = JournalWave4Event::Action::TimerSync;
        ev.questSlot = w.Value().byQuestSlot;
        ev.remainSec = w.Value().dwRemainSec;
        return ev;
    }

    case wire::kSubQuestReservedZocl:
        ev.action = JournalWave4Event::Action::Reserved;
        return ev;

    case wire::kSubQuestCompleteInform:
    {
        const auto slot = ReadSingleByte(payload, "JournalComplete[24,5]");
        if (!slot)
        {
            return slot.GetError();
        }
        ev.action = JournalWave4Event::Action::CompleteInform;
        ev.questSlot = slot.Value();
        ev.success = true;
        return ev;
    }

    case wire::kSubQuestProgressInform:
    {
        const auto w = ReadExactStruct<wire::QuestProgressInformZocl>(payload, "JournalProgress[24,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = JournalWave4Event::Action::ProgressInform;
        ev.questSlot = w.Value().slot;
        ev.actIndex = w.Value().actIndex;
        ev.progressCount = w.Value().count;
        return ev;
    }

    case wire::kSubQuestFailInform:
    {
        const auto w = ReadExactStruct<wire::QuestFailInformZocl>(payload, "JournalFail[24,7]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = JournalWave4Event::Action::FailInform;
        ev.failReason = w.Value().byFailReason;
        ev.questSlot = w.Value().byQuestSlot;
        return ev;
    }

    case wire::kSubQuestRewardPrompt:
    {
        const auto slot = ReadSingleByte(payload, "JournalRewardPrompt[24,8]");
        if (!slot)
        {
            return slot.GetError();
        }
        ev.action = JournalWave4Event::Action::RewardPrompt;
        ev.questSlot = slot.Value();
        return ev;
    }

    case wire::kSubQuestItemGrantNoticeZocl:
    {
        const auto w = ReadExactStruct<wire::QuestItemGrantNoticeZocl>(payload, "JournalItemGrant[24,15]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = JournalWave4Event::Action::ItemGrantNotice;
        ev.tableCode = w.Value().byTableCode;
        ev.questIndex = w.Value().wItemIndex;
        return ev;
    }

    case wire::kSubQuestAcceptRes:
    {
        const auto ok = ReadSingleByte(payload, "JournalNpcAcceptRes[24,18]");
        if (!ok)
        {
            return ok.GetError();
        }
        ev.action = JournalWave4Event::Action::NpcAcceptResult;
        ev.success = (ok.Value() != 0);
        return ev;
    }

    case wire::kSubQuestTimerStateZocl:
    {
        const auto slot = ReadSingleByte(payload, "JournalTimerState[24,19]");
        if (!slot)
        {
            return slot.GetError();
        }
        ev.action = JournalWave4Event::Action::TimerState;
        ev.questSlot = slot.Value();
        if (payload.size() > 1u)
        {
            const auto tail = payload.subspan(1u);
            ev.timerKey = ReadTrimmedFixedString(reinterpret_cast<const char*>(tail.data()), tail.size());
        }
        return ev;
    }

    case wire::kSubNpcQuestListZocl:
    {
        const auto count = ReadSingleByte(payload, "JournalNpcQuestList[24,21]");
        if (!count)
        {
            return count.GetError();
        }
        const std::size_t need = 1u + static_cast<std::size_t>(count.Value()) * sizeof(std::uint32_t);
        if (payload.size() < need)
        {
            return core::MakeError(
                std::format("JournalNpcQuestList[24,21]: truncated entries ({} < {} bytes)", payload.size(), need));
        }
        ev.action = JournalWave4Event::Action::NpcQuestList;
        ev.npcQuestIndices.reserve(count.Value());
        core::ByteReader reader(payload.subspan(1u));
        for (std::uint8_t i = 0; i < count.Value(); ++i)
        {
            std::uint32_t qIdx = 0;
            if (!reader.Read(qIdx))
            {
                return core::MakeError("JournalNpcQuestList[24,21]: truncated entry");
            }
            ev.npcQuestIndices.push_back(qIdx);
        }
        return ev;
    }

    case wire::kSubQuestGiveUpRes:
    {
        const auto slot = ReadSingleByte(payload, "JournalGiveUpRes[24,50]");
        if (!slot)
        {
            return slot.GetError();
        }
        ev.action = JournalWave4Event::Action::GiveUpResult;
        ev.questSlot = slot.Value();
        ev.success = (slot.Value() != 0xFFu);
        return ev;
    }

    default:
        return core::MakeError(std::format("Journal[24,{}]: unknown subType", subType));
    }
}

// --- [12, x] ItemTrade / NPC Store Wave-4 C2S encoders & decoder ---
std::vector<std::uint8_t> EncodeStoreBuyCartRequest(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                    std::span<const StoreBuyCartEntry> entries)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min)(entries.size(), std::size_t{100}));
    const wire::ShopBuyHeaderClzo hdr{storeIdx, count, npcSerial};
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::ShopBuyEntryClzo), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        const wire::ShopBuyEntryClzo w{entries[i].storeSlot, entries[i].itemIndex, entries[i].qty};
        std::memcpy(out.data() + sizeof(hdr) + static_cast<std::size_t>(i) * sizeof(w), &w, sizeof(w));
    }
    return out;
}

std::vector<std::uint8_t> EncodeStoreSellCartRequest(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                     std::span<const StoreSellCartEntry> entries)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min)(entries.size(), std::size_t{100}));
    const wire::ShopSellHeaderClzo hdr{storeIdx, count, npcSerial};
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::ShopSellEntryClzo), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        const wire::ShopSellEntryClzo w{entries[i].storage, entries[i].itemSerial, entries[i].qty};
        std::memcpy(out.data() + sizeof(hdr) + static_cast<std::size_t>(i) * sizeof(w), &w, sizeof(w));
    }
    return out;
}

std::vector<std::uint8_t> EncodeStoreEmptyRequest()
{
    return {};
}

std::vector<std::uint8_t> EncodeStoreCurrencyExchangeRequest(std::uint32_t amount)
{
    return SerializeStruct(amount);
}

std::vector<std::uint8_t> EncodeStoreLimitedStockRequest(std::uint32_t npcSerial)
{
    return SerializeStruct(npcSerial);
}

std::vector<std::uint8_t> EncodeStoreBuffBuyRequest(std::uint32_t goodsIndex, std::uint8_t option)
{
    return SerializeStruct(wire::StoreBuffBuyReqClzo{goodsIndex, option});
}

core::Result<StoreWave4Event> DecodeStoreWave4Packet(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    StoreWave4Event ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubShopBuySuccessRes:
    {
        const auto hdr = ReadExactStruct<wire::ShopBuySuccessHeaderZocl>(payload, "StoreBuySuccess[12,2]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        const std::size_t need = sizeof(wire::ShopBuySuccessHeaderZocl) +
                                 static_cast<std::size_t>(hdr.Value().buyNum) * sizeof(wire::ShopBuySuccessEntryZocl);
        if (payload.size() < need)
        {
            return core::MakeError(
                std::format("StoreBuySuccess[12,2]: truncated items ({} < {} bytes)", payload.size(), need));
        }
        ev.action = StoreWave4Event::Action::BuySuccess;
        ev.success = true;
        ev.dalant = hdr.Value().dalant;
        ev.gold = hdr.Value().gold;
        ev.storeDalant = hdr.Value().storeDalant;
        ev.storeGold = hdr.Value().storeGold;
        ev.pvpPoints = hdr.Value().pvpPt;
        ev.pointValues = {hdr.Value().goldPt, hdr.Value().procPt, hdr.Value().killPt};
        ev.padByte = hdr.Value().discountOrPad;
        ev.boughtItems.reserve(hdr.Value().buyNum);
        core::ByteReader reader(payload.subspan(sizeof(wire::ShopBuySuccessHeaderZocl)));
        for (std::uint8_t i = 0; i < hdr.Value().buyNum; ++i)
        {
            wire::ShopBuySuccessEntryZocl item{};
            if (!reader.Read(item))
            {
                return core::MakeError("StoreBuySuccess[12,2]: truncated item entry");
            }
            ev.boughtItems.push_back(StoreBoughtItem{item.newSerial, item.csMethod, item.csTime});
        }
        return ev;
    }

    case wire::kSubShopBuyFailRes:
    {
        const auto w = ReadExactStruct<wire::ShopBuyFailZocl>(payload, "StoreBuyFail[12,3]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = StoreWave4Event::Action::BuyFail;
        ev.success = false;
        ev.dalant = w.Value().dalant;
        ev.gold = w.Value().gold;
        ev.pvpPointsDouble = w.Value().pvpPt;
        ev.pointValues = {w.Value().goldPt, w.Value().procPt, w.Value().killPt};
        ev.errCode = (w.Value().errCode != 0) ? w.Value().errCode : 1u;
        return ev;
    }

    case wire::kSubShopSellRes:
    {
        const auto w = ReadExactStruct<wire::ShopSellResultZocl>(payload, "StoreSellRes[12,5]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = StoreWave4Event::Action::SellResult;
        ev.success = (w.Value().bSuccess == 1u);
        ev.dalant = w.Value().dalant;
        ev.gold = w.Value().gold;
        ev.storeDalant = w.Value().storeDalant;
        ev.storeGold = w.Value().storeGold;
        ev.padByte = w.Value().pad;
        ev.errCode = (w.Value().bSuccess == 1u) ? 0u : ((w.Value().errCode != 0) ? w.Value().errCode : 1u);
        return ev;
    }

    case wire::kSubStoreListRes:
    {
        const auto count = ReadSingleByte(payload, "StoreList[12,9]");
        if (!count)
        {
            return count.GetError();
        }
        const std::size_t need = 1u + static_cast<std::size_t>(count.Value()) * sizeof(wire::StorePosEntryZocl);
        if (payload.size() < need)
        {
            return core::MakeError(
                std::format("StoreList[12,9]: truncated entries ({} < {} bytes)", payload.size(), need));
        }
        ev.action = StoreWave4Event::Action::StoreList;
        ev.storePositions.reserve(count.Value());
        core::ByteReader reader(payload.subspan(1u));
        for (std::uint8_t i = 0; i < count.Value(); ++i)
        {
            wire::StorePosEntryZocl entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError("StoreList[12,9]: truncated entry");
            }
            ev.storePositions.push_back(
                StorePositionEntry{entry.dwStoreIdx, {entry.fPos[0], entry.fPos[1], entry.fPos[2]}});
        }
        return ev;
    }

    case wire::kSubStoreExchangeRes:
    {
        const auto w = ReadExactStruct<wire::StoreExchangeResZocl>(payload, "StoreExchangeRes[12,13]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = StoreWave4Event::Action::ExchangeResult;
        ev.errCode = w.Value().byErr;
        ev.success = (w.Value().byErr == 0);
        ev.dalant = w.Value().dwNewDalant;
        ev.gold = w.Value().dwNewGold;
        return ev;
    }

    case wire::kSubStoreExchangeHistoryZocl:
    {
        const auto w = ReadExactStruct<wire::StoreExchangeHistoryZocl>(payload, "StoreExchangeHistory[12,14]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = StoreWave4Event::Action::ExchangeHistory;
        for (std::size_t r = 0; r < 3; ++r)
        {
            for (std::size_t c = 0; c < 12; ++c)
            {
                ev.raceHistory[r][c] = w.Value().wRaceHistory[r][c];
            }
        }
        return ev;
    }

    case wire::kSubStoreExchangeRatesZocl:
    {
        const auto w = ReadExactStruct<wire::StoreExchangeRatesZocl>(payload, "StoreExchangeRates[12,15]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = StoreWave4Event::Action::ExchangeRates;
        ev.skipRaceRates = (w.Value().bSkipRaceRates != 0);
        ev.goldRate = w.Value().fGoldRate;
        ev.dalantRate = w.Value().fDalantRate;
        ev.taxRate = w.Value().wTaxRate;
        ev.raceRates = {w.Value().wRaceRate[0], w.Value().wRaceRate[1], w.Value().wRaceRate[2]};
        ev.feeRate = w.Value().fFeeRate;
        return ev;
    }

    case wire::kSubStoreLimitedStockZocl:
    {
        const auto hdr = ReadExactStruct<wire::StoreLimitedStockHeaderZocl>(payload, "StoreLimitedStock[12,18]");
        if (!hdr)
        {
            return hdr.GetError();
        }
        const std::size_t need = sizeof(wire::StoreLimitedStockHeaderZocl) +
                                 static_cast<std::size_t>(hdr.Value().byCount) * sizeof(wire::StoreLimitedStockEntryZocl);
        if (payload.size() < need)
        {
            return core::MakeError(
                std::format("StoreLimitedStock[12,18]: truncated entries ({} < {} bytes)", payload.size(), need));
        }
        ev.action = StoreWave4Event::Action::LimitedStock;
        ev.npcSerial = hdr.Value().dwNpcSerial;
        ev.stockEntries.reserve(hdr.Value().byCount);
        core::ByteReader reader(payload.subspan(sizeof(wire::StoreLimitedStockHeaderZocl)));
        for (std::uint8_t i = 0; i < hdr.Value().byCount; ++i)
        {
            wire::StoreLimitedStockEntryZocl entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError("StoreLimitedStock[12,18]: truncated entry");
            }
            ev.stockEntries.push_back(StoreStockEntry{entry.dwItemSlotKey, entry.byRemainStock});
        }
        return ev;
    }

    case wire::kSubStoreBuffCatalogZocl:
    {
        const auto pad = ReadSingleByte(payload, "StoreBuffCatalog[12,20]");
        if (!pad)
        {
            return pad.GetError();
        }
        ev.action = StoreWave4Event::Action::BuffCatalog;
        ev.padByte = pad.Value();
        if (payload.size() > 1u)
        {
            ev.buffCatalogData.assign(payload.begin() + 1, payload.end());
        }
        return ev;
    }

    case wire::kSubStoreBuffBuyRes:
    {
        const auto err = ReadSingleByte(payload, "StoreBuffBuyRes[12,22]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = StoreWave4Event::Action::BuffBuyResult;
        ev.errCode = err.Value();
        ev.success = (err.Value() == 0);
        return ev;
    }

    default:
        return core::MakeError(std::format("Store[12,{}]: unknown subType", subType));
    }
}
} // namespace synaptix::net
