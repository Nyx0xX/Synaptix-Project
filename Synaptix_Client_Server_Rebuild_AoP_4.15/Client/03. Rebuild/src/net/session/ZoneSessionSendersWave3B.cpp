#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace synaptix::net
{
core::Result<void> ZoneSession::SendPartyApply(std::uint16_t bossIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyApply requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyApplyReq, EncodePartyApplyRequest(bossIndex));
}

core::Result<void> ZoneSession::SendPartyJoinAccept(std::uint16_t applicantIndex, std::uint32_t applicantSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyJoinAccept requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyApplyAcceptReq,
                         EncodePartyJoinAcceptRequest(applicantIndex, applicantSerial));
}

core::Result<void> ZoneSession::SendPartyKick(std::uint32_t targetSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyKick requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyKickReq, EncodePartyKickRequest(targetSerial));
}

core::Result<void> ZoneSession::SendPartyLeaderTransfer(std::uint32_t newLeaderSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyLeaderTransfer requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyLeaderTransferReq,
                         EncodePartyLeaderTransferRequest(newLeaderSerial));
}

core::Result<void> ZoneSession::SendPartyLock(bool locked)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyLock requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyLockReq, EncodePartyLockRequest(locked));
}

core::Result<void> ZoneSession::SendPartyLootShare(std::uint8_t lootShareMode)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyLootShare requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyLootShareReq, EncodePartyLootShareRequest(lootShareMode));
}

core::Result<void> ZoneSession::SendPartyRemoteInvite(std::string_view targetName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyRemoteInvite requires FieldReady state");
    }
    const auto payload = EncodePartyRemoteInviteRequest(targetName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyRemoteInviteReq, payload.Value());
}

core::Result<void> ZoneSession::SendPartyRemoteInviteAnswer(bool accept, std::uint16_t bossIndex,
                                                            std::uint32_t bossSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyRemoteInviteAnswer requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyRemoteInviteAnswerReq,
                         EncodePartyRemoteInviteAnswerRequest(accept, bossIndex, bossSerial));
}

core::Result<void> ZoneSession::SendHskMineWarp()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendHskMineWarp requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeHolySys, wire::kSubHolyMineWarpReq, EncodeHskMineWarpRequest());
}

core::Result<void> ZoneSession::SendBattleDungeonOpenGate(std::uint32_t keyItemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBattleDungeonOpenGate requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeBattleDungeon, wire::kSubBattleDungeonOpenGateReq,
                         EncodeBattleDungeonOpenGateRequest(keyItemSerial));
}

core::Result<void> ZoneSession::SendBattleDungeonEnter(std::uint16_t gateIndex, std::uint32_t gateSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBattleDungeonEnter requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeBattleDungeon, wire::kSubBattleDungeonEnterReq,
                         EncodeBattleDungeonEnterRequest(gateIndex, gateSerial));
}

core::Result<void> ZoneSession::SendTrunkCreatePassword(std::string_view password, std::uint8_t hintIdx,
                                                        std::string_view hintAnswer)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkCreatePassword requires FieldReady state");
    }
    const auto payload = EncodeTrunkCreatePasswordRequest(password, hintIdx, hintAnswer);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkCreatePwReq, payload.Value());
}

core::Result<void> ZoneSession::SendTrunkLogin(std::string_view password)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkLogin requires FieldReady state");
    }
    const auto payload = EncodeTrunkLoginRequest(password);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkLoginReq, payload.Value());
}

core::Result<void> ZoneSession::SendTrunkChangePassword(std::string_view oldPassword, std::string_view newPassword,
                                                        std::uint8_t hintIdx, std::string_view hintAnswer)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkChangePassword requires FieldReady state");
    }
    const auto payload = EncodeTrunkChangePasswordRequest(oldPassword, newPassword, hintIdx, hintAnswer);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkChangePwReq, payload.Value());
}

core::Result<void> ZoneSession::SendTrunkExtend()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkExtend requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkExtendStdReq, EncodeTrunkPadByteRequest());
}

core::Result<void> ZoneSession::SendTrunkMove(std::uint8_t srcStore, std::uint8_t dstStore, std::uint16_t itemSerial,
                                              std::uint8_t dstSlot)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkMove requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkMoveReq,
                         EncodeTrunkMoveRequest(srcStore, dstStore, itemSerial, dstSlot));
}

core::Result<void> ZoneSession::SendTrunkSwap(std::uint8_t srcStore, std::uint16_t srcSerial, std::uint8_t dstStore,
                                              std::uint16_t dstSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkSwap requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkSwapReq,
                         EncodeTrunkSwapRequest(srcStore, srcSerial, dstStore, dstSerial));
}

core::Result<void> ZoneSession::SendTrunkMoneyIo(bool deposit, std::uint32_t dalant, std::uint32_t gold)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkMoneyIo requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkMoneyIoReq,
                         EncodeTrunkMoneyIoRequest(deposit, dalant, gold));
}

core::Result<void> ZoneSession::SendTrunkClose()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTrunkClose requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrunk, wire::kSubTrunkCloseReq, EncodeTrunkPadByteRequest());
}

core::Result<void> ZoneSession::SendTradeAsk(std::uint16_t targetIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeAsk requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeAskReq, EncodeTradeAskRequest(targetIndex));
}

core::Result<void> ZoneSession::SendTradeAnswer(std::uint16_t askerIndex, std::uint32_t askerSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeAnswer requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeAnswerReq, EncodeTradeAnswerRequest(askerIndex, askerSerial));
}

core::Result<void> ZoneSession::SendTradeCancel()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeCancel requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeCancelReq, EncodeTradePadRequest());
}

core::Result<void> ZoneSession::SendTradeLock()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeLock requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeLockReq, EncodeTradePadRequest());
}

core::Result<void> ZoneSession::SendTradeAddItem(std::uint8_t storageCode, std::uint32_t itemSerial,
                                                 std::uint8_t tradeSlot, std::uint8_t quantity)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeAddItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeAddItemReq,
                         EncodeTradeAddItemRequest(storageCode, itemSerial, tradeSlot, quantity));
}

core::Result<void> ZoneSession::SendTradeDelItem(std::uint8_t tradeSlot)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeDelItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeDelItemReq, EncodeTradeDelItemRequest(tradeSlot));
}

core::Result<void> ZoneSession::SendTradeSetMoney(std::uint8_t currency, std::uint32_t amount)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeSetMoney requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeSetMoneyReq, EncodeTradeSetMoneyRequest(currency, amount));
}

core::Result<void> ZoneSession::SendTradeConfirm()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeConfirm requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeOkReq, EncodeTradeConfirmRequest(pendingTradeCodeKey_));
}

core::Result<void> ZoneSession::SendUtsTaxRateQuery()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsTaxRateQuery requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsTaxRateReq, EncodeUtsTaxRateRequest());
}

core::Result<void> ZoneSession::SendUtsRegister(std::uint8_t storage, std::uint16_t itemSerial, std::uint8_t qty,
                                                std::uint8_t tableCode, std::uint16_t itemIdx, std::uint32_t price,
                                                std::uint8_t taxRate, std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsRegister requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsRegisterReq,
                         EncodeUtsRegisterRequest(storage, itemSerial, qty, tableCode, itemIdx, price, taxRate,
                                                  npcSerial));
}

core::Result<void> ZoneSession::SendUtsChangePrice(std::uint8_t storage, std::uint16_t itemSerial,
                                                   std::uint32_t registSerial, std::uint32_t newPrice,
                                                   std::uint8_t taxRate)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsChangePrice requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsChangePriceReq,
                         EncodeUtsChangePriceRequest(storage, itemSerial, registSerial, newPrice, taxRate));
}

core::Result<void> ZoneSession::SendUtsCancel(std::uint8_t storage, std::uint16_t itemSerial,
                                              std::uint32_t registSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsCancel requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsCancelReq,
                         EncodeUtsCancelRequest(storage, itemSerial, registSerial));
}

core::Result<void> ZoneSession::SendUtsBuy(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                           std::span<const wire::UtsBuyEntryClzo> items, std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsBuy requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsBuyReq, EncodeUtsBuyRequest(div, cls, subCls, items, npcSerial));
}

core::Result<void> ZoneSession::SendUtsSearch(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                              std::uint8_t sortMode, std::uint16_t page, std::uint32_t version,
                                              std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUtsSearch requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUts, wire::kSubUtsSearchReq,
                         EncodeUtsSearchRequest(div, cls, subCls, sortMode, page, version, npcSerial));
}

core::Result<void> ZoneSession::SendItemMake(std::uint16_t toolSerial, std::uint16_t recipeIdx,
                                             std::span<const wire::ItemSlotRefWire> materials)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemMake requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemMakeReq, EncodeItemMakeRequest(toolSerial, recipeIdx, materials));
}

core::Result<void> ZoneSession::SendItemTalicUpgrade(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                     wire::ItemSlotRefWire tool,
                                                     std::span<const wire::ItemSlotRefWire> jewels)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemTalicUpgrade requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemTalicUpgradeReq,
                         EncodeItemTalicUpgradeRequest(item, talic, tool, jewels));
}

core::Result<void> ZoneSession::SendItemTalicDowngrade(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                       wire::ItemSlotRefWire tool)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemTalicDowngrade requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemTalicDowngradeReq,
                         EncodeItemTalicDowngradeRequest(item, talic, tool));
}

core::Result<void> ZoneSession::SendItemHeroCombinePreview(std::uint32_t npcSerial, std::uint32_t itemSerial,
                                                           std::span<const wire::ItemSlotRefWire> materials,
                                                           std::int64_t timestamp)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemHeroCombinePreview requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemHeroCombineReq,
                         EncodeItemHeroCombinePreviewRequest(npcSerial, itemSerial, materials, timestamp));
}

core::Result<void> ZoneSession::SendItemHeroCombineConfirm(std::uint8_t choiceIdx, std::uint32_t mixId,
                                                           std::span<const std::uint8_t> slots)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemHeroCombineConfirm requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemHeroCombineConfirmReq,
                         EncodeItemHeroCombineConfirmRequest(choiceIdx, mixId, slots));
}

core::Result<void> ZoneSession::SendItemMix(std::uint8_t mode, std::span<const wire::ItemMixSlotWire> slots)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemMix requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemMixReq, EncodeItemMixRequest(mode, slots));
}

core::Result<void> ZoneSession::SendResourceOreProc(std::uint8_t storeOrNpc, std::uint16_t oreSerial, std::uint8_t qty)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendResourceOreProc requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubOreProcReq,
                         EncodeResourceOreProcRequest(storeOrNpc, oreSerial, qty));
}

core::Result<void> ZoneSession::SendResourceOreProcPick(std::uint16_t itemIdx, std::uint16_t slotSerial,
                                                        std::uint8_t actionFlag)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendResourceOreProcPick requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubOreProcPickReq,
                         EncodeResourceOreProcPickRequest(itemIdx, slotSerial, actionFlag));
}

core::Result<void> ZoneSession::SendResourceOreProcSellAll()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendResourceOreProcSellAll requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubOreProcSellAllReq, EncodeResourcePadRequest());
}

core::Result<void> ZoneSession::SendResourcePersonalMineOpen(std::uint32_t machineSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendResourcePersonalMineOpen requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubPersonalMineOpenReq,
                         EncodeResourcePersonalMineOpenRequest(machineSerial));
}

core::Result<void> ZoneSession::SendResourcePersonalMinePower(bool enable)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendResourcePersonalMinePower requires FieldReady state");
    }
    return SendEncrypted(
        wire::kTypeResource, enable ? wire::kSubPersonalMinePowerOnReq : wire::kSubPersonalMinePowerOffReq,
        EncodeResourcePersonalMinePowerRequest(enable));
}

core::Result<void> ZoneSession::SendCashShopOpen()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendCashShopOpen requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeCashShop, wire::kSubCashShopOpenReq, EncodeCashShopOpenRequest());
}

core::Result<void> ZoneSession::SendCashShopBuy(std::uint8_t bundleIdx,
                                                std::span<const wire::CashShopBuyEntryWire> items)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendCashShopBuy requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeCashShop, wire::kSubCashShopBuyReq, EncodeCashShopBuyRequest(bundleIdx, items));
}
} // namespace synaptix::net
