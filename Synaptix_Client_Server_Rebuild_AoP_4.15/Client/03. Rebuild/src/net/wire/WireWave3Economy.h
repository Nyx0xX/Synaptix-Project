#pragma once

#include "net/wire/WireCore.h"
#include "net/wire/WireEconomy.h"

#include <cstdint>

namespace synaptix::net::wire
{
// Wave-3 Part B Economy processors: Trunk (34), ItemTrade P2P (18), UTS (30), Item (7 ext), Resource (14), CashShop (57).
inline constexpr std::uint8_t kTypeCashShop = 57;

// Trunk [34, x] (`CNetMsgProcessor_Trunk`, `sub_56F7B0`)
inline constexpr std::uint8_t kSubTrunkCreatePwReq = 1;
inline constexpr std::uint8_t kSubTrunkCreatePwRes = 2;
inline constexpr std::uint8_t kSubTrunkLoginReq = 3;
inline constexpr std::uint8_t kSubTrunkOpenRes = 4;
inline constexpr std::uint8_t kSubTrunkChangePwReq = 5;
inline constexpr std::uint8_t kSubTrunkChangePwRes = 6;
inline constexpr std::uint8_t kSubTrunkExtendStdReq = 7;
inline constexpr std::uint8_t kSubTrunkExtendStdRes = 8;
inline constexpr std::uint8_t kSubTrunkReorderReq = 9;
inline constexpr std::uint8_t kSubTrunkMergeReq = 10;
inline constexpr std::uint8_t kSubTrunkMergeRes = 11;
inline constexpr std::uint8_t kSubTrunkSplitReq = 12;
inline constexpr std::uint8_t kSubTrunkSplitRes = 13;
inline constexpr std::uint8_t kSubTrunkMoveReq = 14;
inline constexpr std::uint8_t kSubTrunkSwapReq = 15;
inline constexpr std::uint8_t kSubTrunkStackMoveReq = 16;
inline constexpr std::uint8_t kSubTrunkMoveRes = 17;
inline constexpr std::uint8_t kSubTrunkMoneyIoReq = 18;
inline constexpr std::uint8_t kSubTrunkMoneyIoRes = 19;
inline constexpr std::uint8_t kSubTrunkHintReq = 20;
inline constexpr std::uint8_t kSubTrunkHintRes = 21;
inline constexpr std::uint8_t kSubTrunkRecoverPwReq = 22;
inline constexpr std::uint8_t kSubTrunkRecoverPwRes = 23;
inline constexpr std::uint8_t kSubTrunkCloseReq = 24;
inline constexpr std::uint8_t kSubTrunkCloseRes = 25;
inline constexpr std::uint8_t kSubTrunkExtendExtRes = 26;

// ItemTrade P2P [18, x] (`CNetMsgProcessor_ItemTrade`, `sub_5786D0`)
// kSubTradeAskReq(1), kSubTradeSeed(6), kSubTradeCancelReq(7), kSubTradeLockReq(10),
// kSubTradeAddItemReq(13), kSubTradeSetMoneyReq(19), kSubTradeOkReq(22) are in WireEconomy.h.
inline constexpr std::uint8_t kSubTradeAskRes = 2;
inline constexpr std::uint8_t kSubTradeAskedZocl = 3;
inline constexpr std::uint8_t kSubTradeAnswerReq = 4;
inline constexpr std::uint8_t kSubTradeAnswerRes = 5;
inline constexpr std::uint8_t kSubTradeCancelRes = 8;
inline constexpr std::uint8_t kSubTradeCanceledZocl = 9;
inline constexpr std::uint8_t kSubTradeLockRes = 11;
inline constexpr std::uint8_t kSubTradeLockedZocl = 12;
inline constexpr std::uint8_t kSubTradeAddItemRes = 14;
inline constexpr std::uint8_t kSubTradeAddedItemZocl = 15;
inline constexpr std::uint8_t kSubTradeDelItemReq = 16;
inline constexpr std::uint8_t kSubTradeDelItemRes = 17;
inline constexpr std::uint8_t kSubTradeDeletedItemZocl = 18;
inline constexpr std::uint8_t kSubTradeSetMoneyRes = 20;
inline constexpr std::uint8_t kSubTradeMoneyZocl = 21;
inline constexpr std::uint8_t kSubTradeOkRes = 23;
inline constexpr std::uint8_t kSubTradeOkZocl = 24;
inline constexpr std::uint8_t kSubTradeCompleteZocl = 25;
inline constexpr std::uint8_t kSubTradeAbortedZocl = 26;

// UTS / Auction House [30, x] (`CNetMsgProcessor_ItemTrade`, `sub_5799A0`)
inline constexpr std::uint8_t kSubUtsRegisterReq = 3;
inline constexpr std::uint8_t kSubUtsStateNoticeZocl = 6;
inline constexpr std::uint8_t kSubUtsChangePriceReq = 9;
inline constexpr std::uint8_t kSubUtsSoldZocl = 9;
inline constexpr std::uint8_t kSubUtsChangePriceRes = 10;
inline constexpr std::uint8_t kSubUtsCancelReq = 11;
inline constexpr std::uint8_t kSubUtsCancelRes = 12;
inline constexpr std::uint8_t kSubUtsTaxRateReq = 23;
inline constexpr std::uint8_t kSubUtsTaxRateRes = 24;
inline constexpr std::uint8_t kSubUtsRegisteredListZocl = 25;
inline constexpr std::uint8_t kSubUtsSoldSummaryZocl = 26;
inline constexpr std::uint8_t kSubUtsShelfAddZocl = 27;
inline constexpr std::uint8_t kSubUtsRegisterRes = 28;
inline constexpr std::uint8_t kSubUtsRegisterErrZocl = 29;
inline constexpr std::uint8_t kSubUtsBuyReq = 30;
inline constexpr std::uint8_t kSubUtsBuyRes = 31;
inline constexpr std::uint8_t kSubUtsSearchReq = 32;
inline constexpr std::uint8_t kSubUtsSearchRes = 33;
inline constexpr std::uint8_t kSubUtsReRegisterReq = 34;
inline constexpr std::uint8_t kSubUtsReRegisterAckZocl = 36;
inline constexpr std::uint8_t kSubUtsReRegisterBatchRes = 37;
inline constexpr std::uint8_t kSubUtsExpiredReturnZocl = 38;
inline constexpr std::uint8_t kSubUtsTaxSyncZocl = 39;
inline constexpr std::uint8_t kSubUtsShelfStatusZocl = 40;

// Item Wave-3 [7, x] (`CNetMsgProcessor_Item`, `sub_5648F0`)
// kSubOreCuttingReq(30), kSubUpgradeItemReq(32) are in WireEconomy.h.
inline constexpr std::uint8_t kSubItemMakeReq = 15;
inline constexpr std::uint8_t kSubItemMakeRes = 16;
inline constexpr std::uint8_t kSubItemTalicUpgradeReq = 17;
inline constexpr std::uint8_t kSubItemTalicUpgradeRes = 18;
inline constexpr std::uint8_t kSubItemTalicDowngradeReq = 19;
inline constexpr std::uint8_t kSubItemTalicDowngradeRes = 20;
inline constexpr std::uint8_t kSubItemOpenBoxReq = 21;
inline constexpr std::uint8_t kSubItemOpenBoxRes = 22;
inline constexpr std::uint8_t kSubItemHeroCombineReq = 32;
inline constexpr std::uint8_t kSubItemHeroCombineRes = 33;
inline constexpr std::uint8_t kSubItemHeroCombineConfirmReq = 35;
inline constexpr std::uint8_t kSubItemHeroCombineConfirmRes = 36;
inline constexpr std::uint8_t kSubItemLinkerReq = 45;
inline constexpr std::uint8_t kSubItemLinkerRes = 46;
inline constexpr std::uint8_t kSubItemRadarReq = 49;
inline constexpr std::uint8_t kSubItemRadarRes = 50;
inline constexpr std::uint8_t kSubItemNpcLinkerReq = 59;
inline constexpr std::uint8_t kSubItemNpcLinkerRes = 60;
inline constexpr std::uint8_t kSubItemRecallScrollReq = 63;
inline constexpr std::uint8_t kSubItemServerAddZocl = 69;
inline constexpr std::uint8_t kSubItemServerDelZocl = 71;
inline constexpr std::uint8_t kSubItemMixReq = 75;
inline constexpr std::uint8_t kSubItemMixRes = 76;
inline constexpr std::uint8_t kSubItemCashBuffApplyZocl = 108;
inline constexpr std::uint8_t kSubItemTimedModeZocl = 109;
inline constexpr std::uint8_t kSubItemTimedBoxResultZocl = 110;

// Resource [14, x] (`CNetMsgProcessor_Resource`, `sub_588D90`)
// kSubMineStartReq(1), kSubMineStopReq(3) are in WireEconomy.h.
inline constexpr std::uint8_t kSubMineStartRes = 2;
inline constexpr std::uint8_t kSubMineStopRes = 4;
inline constexpr std::uint8_t kSubMineTickZocl = 6;
inline constexpr std::uint8_t kSubMineStartBcastZocl = 7;
inline constexpr std::uint8_t kSubMineStopBcastZocl = 8;
inline constexpr std::uint8_t kSubOreProcReq = 9;
inline constexpr std::uint8_t kSubOreProcRes = 10;
inline constexpr std::uint8_t kSubOreProcPickReq = 11;
inline constexpr std::uint8_t kSubOreProcPickRes = 12;
inline constexpr std::uint8_t kSubOreProcSellAllReq = 13;
inline constexpr std::uint8_t kSubOreProcSellAllRes = 14;
inline constexpr std::uint8_t kSubAutoMineOpenReq = 15;
inline constexpr std::uint8_t kSubAutoMineStateZocl = 16;
inline constexpr std::uint8_t kSubAutoMineOnReq = 17;
inline constexpr std::uint8_t kSubAutoMineOffReq = 18;
inline constexpr std::uint8_t kSubAutoMineStopReq = 19;
inline constexpr std::uint8_t kSubAutoMineSelectOreReq = 20;
inline constexpr std::uint8_t kSubAutoMineTakeOreReq = 21;
inline constexpr std::uint8_t kSubAutoMineTakeOreRes = 22;
inline constexpr std::uint8_t kSubAutoMineStartReq = 23;
inline constexpr std::uint8_t kSubAutoMineBatteryReq = 24;
inline constexpr std::uint8_t kSubAutoMineBatteryRes = 25;
inline constexpr std::uint8_t kSubAutoMineOpNoticeZocl = 27;
inline constexpr std::uint8_t kSubAutoMineBatteryTickZocl = 28;
inline constexpr std::uint8_t kSubPersonalMineOpenReq = 42;
inline constexpr std::uint8_t kSubPersonalMineOpenRes = 43;
inline constexpr std::uint8_t kSubPersonalMineInstallReq = 44;
inline constexpr std::uint8_t kSubPersonalMineInstallZocl = 45;
inline constexpr std::uint8_t kSubPersonalMineUninstallReq = 46;
inline constexpr std::uint8_t kSubPersonalMineUninstallZocl = 47;
inline constexpr std::uint8_t kSubPersonalMineSelectOreReq = 48;
inline constexpr std::uint8_t kSubPersonalMineSelectOreRes = 49;
inline constexpr std::uint8_t kSubPersonalMineInsertBatReq = 50;
inline constexpr std::uint8_t kSubPersonalMineInsertBatRes = 51;
inline constexpr std::uint8_t kSubPersonalMineTakeOreReq = 52;
inline constexpr std::uint8_t kSubPersonalMineTakeOreRes = 53;
inline constexpr std::uint8_t kSubPersonalMineSlotEmptyZocl = 54;
inline constexpr std::uint8_t kSubPersonalMineLootTickZocl = 55;
inline constexpr std::uint8_t kSubPersonalMineStackReq = 56;
inline constexpr std::uint8_t kSubPersonalMineStackRes = 57;
inline constexpr std::uint8_t kSubPersonalMineStateZocl = 58;
inline constexpr std::uint8_t kSubPersonalMineAppearZocl = 59;
inline constexpr std::uint8_t kSubPersonalMineHpZocl = 60;
inline constexpr std::uint8_t kSubPersonalMinePowerOnReq = 61;
inline constexpr std::uint8_t kSubPersonalMineErrZocl = 62;
inline constexpr std::uint8_t kSubPersonalMinePowerOffReq = 63;
inline constexpr std::uint8_t kSubPersonalMineBatGaugeZocl = 64;
inline constexpr std::uint8_t kSubPersonalMineDeadZocl = 65;
inline constexpr std::uint8_t kSubPersonalMineBatDrainZocl = 66;
inline constexpr std::uint8_t kSubPersonalMineBatSyncZocl = 67;
inline constexpr std::uint8_t kSubPersonalMineWarnZocl = 68;
inline constexpr std::uint8_t kSubPersonalMineShutdownZocl = 69;

// CashShop [57, x] (`CNetMsgProcessor_CashShop`, `sub_574770`)
inline constexpr std::uint8_t kSubCashShopErrorZocl = 0;
inline constexpr std::uint8_t kSubCashShopOpenReq = 1;
inline constexpr std::uint8_t kSubCashShopOpenRes = 2;
inline constexpr std::uint8_t kSubCashShopBuyReq = 3;
inline constexpr std::uint8_t kSubCashShopBuyRes = 4;
inline constexpr std::uint8_t kSubCashShopCloseZocl = 6;
inline constexpr std::uint8_t kSubCashShopEventScheduleZocl = 7;
inline constexpr std::uint8_t kSubCashShopLimitedOfferZocl = 8;
inline constexpr std::uint8_t kSubCashShopBannerZocl = 9;
inline constexpr std::uint8_t kSubCashShopStockZocl = 10;

#pragma pack(push, 1)

// --- Trunk [34, x] ---
struct TrunkItemWire { std::uint16_t wSerial{}; std::uint8_t byTableCode{}; std::uint16_t wItemIndex{}; std::uint32_t dwDurOrQty{}; std::uint32_t dwMaxDur{}; std::uint8_t byPad{}; std::uint32_t dwLvBit{}; std::uint8_t byRace{}; std::uint8_t byCsMethod{}; std::uint32_t dwCsEndTime{}; };
static_assert(sizeof(TrunkItemWire) == 24);

struct TrunkCreatePwReqClzo { char szPassword[13]{}; std::uint8_t byHintIdx{}; char szHintAns[17]{}; };
static_assert(sizeof(TrunkCreatePwReqClzo) == 31);

struct TrunkCreatePwResZocl { std::uint8_t byErr{}; std::uint32_t dwNewDalant{}; };
static_assert(sizeof(TrunkCreatePwResZocl) == 5);

struct TrunkLoginReqClzo { char szPassword[13]{}; };
static_assert(sizeof(TrunkLoginReqClzo) == 13);

struct TrunkOpenHeaderZocl { std::uint8_t byErr{}; double dBankDalant{}; double dBankGold{}; std::uint8_t byStdItemCnt{}; std::uint8_t byStdPages{}; std::uint8_t byExtItemCnt{}; std::uint8_t byExtPages{}; };
static_assert(sizeof(TrunkOpenHeaderZocl) == 21);

struct TrunkChangePwReqClzo { char szOldPw[13]{}; char szNewPw[13]{}; std::uint8_t byHintIdx{}; char szHintAns[17]{}; };
static_assert(sizeof(TrunkChangePwReqClzo) == 44);

struct TrunkExtendStdResZocl { std::uint8_t byErr{}; std::uint8_t byNewPages{}; std::uint32_t dwNewDalant{}; };
static_assert(sizeof(TrunkExtendStdResZocl) == 6);

struct TrunkReorderReqClzo { std::uint32_t dwItemSerial{}; std::uint8_t bySlotIdx{}; std::uint8_t byStorageCode{}; };
static_assert(sizeof(TrunkReorderReqClzo) == 6);

struct TrunkStackOpReqClzo { std::uint16_t wSrcSerial{}; std::uint16_t wDstSlotOrSerial{}; std::uint16_t wQty{}; std::uint8_t byStorageCode{}; };
static_assert(sizeof(TrunkStackOpReqClzo) == 7);

struct TrunkMergeResZocl { std::uint8_t byErr{}; std::uint16_t wSrcSerial{}; std::uint8_t bySrcRem{}; std::uint8_t pad[3]{}; std::uint16_t wDstQty{}; };
static_assert(sizeof(TrunkMergeResZocl) == 9);

struct TrunkSplitResZocl { std::uint8_t byErr{}; std::uint16_t wSrcSerial{}; std::uint16_t wNewSerial{}; std::uint16_t wSrcRem{}; std::uint16_t wNewQty{}; };
static_assert(sizeof(TrunkSplitResZocl) == 9);

struct TrunkMoveReqClzo { std::uint8_t bySrcStore{}; std::uint8_t byDstStore{}; std::uint16_t wItemSerial{}; std::uint8_t byDstSlot{}; };
static_assert(sizeof(TrunkMoveReqClzo) == 5);

struct TrunkSwapReqClzo { std::uint8_t bySrcStore{}; std::uint16_t wSrcSerial{}; std::uint8_t byDstStore{}; std::uint16_t wDstSerial{}; };
static_assert(sizeof(TrunkSwapReqClzo) == 6);

struct TrunkStackMoveReqClzo { std::uint8_t bySrcStore{}; std::uint16_t wSrcSerial{}; std::uint8_t byDstStore{}; std::uint16_t wDstSerial{}; std::uint16_t wQty{}; };
static_assert(sizeof(TrunkStackMoveReqClzo) == 8);

struct TrunkMoveResZocl { std::uint8_t byOpCode{}; std::uint8_t byErr{}; std::uint32_t dwNewDalant{}; };
static_assert(sizeof(TrunkMoveResZocl) == 6);

struct TrunkMoneyIoReqClzo { std::uint8_t bDeposit{}; std::uint32_t dwDalant{}; std::uint32_t dwGold{}; };
static_assert(sizeof(TrunkMoneyIoReqClzo) == 9);

struct TrunkMoneyIoResZocl { std::uint8_t byErr{}; double dBankDalant{}; double dBankGold{}; std::uint32_t dwInvDalant{}; std::uint32_t dwInvGold{}; std::uint32_t dwFee{}; };
static_assert(sizeof(TrunkMoneyIoResZocl) == 29);

struct TrunkHintResZocl { std::uint8_t byErr{}; std::uint8_t byHintIdx{}; };
static_assert(sizeof(TrunkHintResZocl) == 2);

struct TrunkRecoverPwReqClzo { char szHintAns[17]{}; };
static_assert(sizeof(TrunkRecoverPwReqClzo) == 17);

struct TrunkRecoverPwResZocl { std::uint8_t byErr{}; char szPassword[13]{}; };
static_assert(sizeof(TrunkRecoverPwResZocl) == 14);

struct TrunkExtendExtResZocl { std::uint8_t byErr{}; std::uint8_t byReserved{}; std::uint8_t byAddedExtPages{}; };
static_assert(sizeof(TrunkExtendExtResZocl) == 3);

// --- ItemTrade P2P [18, x] ---
struct TradeAskerWire { std::uint16_t wIndex{}; std::uint32_t dwSerial{}; };
static_assert(sizeof(TradeAskerWire) == 6);

struct TradeSeedZocl { std::uint16_t wAskerIdx{}; std::uint32_t dwAskerSerial{}; std::uint8_t byAskerFreeSlots{}; std::uint16_t wAnsIdx{}; std::uint32_t dwAnsSerial{}; std::uint8_t byAnsFreeSlots{}; std::uint8_t byCodeKey[16]{}; };
static_assert(sizeof(TradeSeedZocl) == 30);

struct TradeAddItemReqClzo { std::uint8_t byStorageCode{}; std::uint32_t dwItemSerial{}; std::uint8_t byTradeSlot{}; std::uint8_t byQuantity{}; };
static_assert(sizeof(TradeAddItemReqClzo) == 7);

struct TradeAddedItemZocl { std::uint8_t bySlot{}; std::uint8_t byTableCode{}; std::uint16_t wItemIdx{}; std::uint32_t dwDur{}; std::uint32_t dwMaxDur{}; std::uint32_t dwLvBit{}; std::uint8_t byQty{}; std::uint8_t byPad{}; std::uint8_t byCsMethod{}; std::uint32_t dwCsEndTime{}; };
static_assert(sizeof(TradeAddedItemZocl) == 23);

struct TradeMoneyWire { std::uint8_t byCurrency{}; std::uint32_t dwAmount{}; };
static_assert(sizeof(TradeMoneyWire) == 5);

struct TradeCompleteZocl { std::uint32_t dwNewDalant{}; std::uint32_t dwNewGold{}; std::uint16_t wFirstSerial{}; std::uint8_t bSuccess{}; };
static_assert(sizeof(TradeCompleteZocl) == 11);

// --- UTS [30, x] ---
struct UtsRegisterReqClzo { std::uint8_t byStorage{}; std::uint16_t wItemSerial{}; std::uint8_t byQty{}; std::uint8_t byTableCode{}; std::uint16_t wItemIdx{}; std::uint32_t dwPrice{}; std::uint8_t byTaxRate{}; std::uint32_t dwNpcSerial{}; };
static_assert(sizeof(UtsRegisterReqClzo) == 16);

struct UtsChangePriceReqClzo { std::uint8_t byStorage{}; std::uint16_t wItemSerial{}; std::uint32_t dwRegistSerial{}; std::uint32_t dwNewPrice{}; std::uint8_t byTaxRate{}; };
static_assert(sizeof(UtsChangePriceReqClzo) == 12);

struct UtsCancelReqClzo { std::uint8_t byStorage{}; std::uint16_t wItemSerial{}; std::uint32_t dwRegistSerial{}; };
static_assert(sizeof(UtsCancelReqClzo) == 7);

struct UtsBuyEntryClzo { std::uint32_t dwRegistSerial{}; std::uint32_t dwPrice{}; };
static_assert(sizeof(UtsBuyEntryClzo) == 8);

struct UtsBuyReqClzo { std::uint8_t byDiv{}; std::uint8_t byClass{}; std::uint8_t bySubClass{}; std::uint8_t pad[5]{}; std::uint8_t byCount{}; UtsBuyEntryClzo items[10]{}; std::uint32_t dwNpcSerial{}; };
static_assert(sizeof(UtsBuyReqClzo) == 93);

struct UtsSearchReqClzo { std::uint8_t byDiv{}; std::uint8_t byClass{}; std::uint8_t bySubClass{}; std::uint8_t bySortMode{}; std::uint16_t wPage{}; std::uint32_t dwVersion{}; std::uint32_t dwNpcSerial{}; };
static_assert(sizeof(UtsSearchReqClzo) == 14);

struct UtsReRegEntryClzo { std::uint8_t bReReg{}; std::uint16_t wSerial{}; std::uint8_t byQty{}; std::uint8_t byTableCode{}; std::uint16_t wItemIdx{}; std::uint32_t dwNewPrice{}; std::uint32_t dwRegistSerial{}; };
static_assert(sizeof(UtsReRegEntryClzo) == 15);

struct UtsReRegisterReqClzo { std::uint8_t byCount{}; std::uint8_t byTaxRate{}; UtsReRegEntryClzo entries[10]{}; };
static_assert(sizeof(UtsReRegisterReqClzo) == 152);

struct UtsSoldZocl { std::uint16_t wItemSerial{}; std::uint32_t dwSoldPrice{}; std::uint32_t dwTax{}; std::uint32_t dwNewDalant{}; };
static_assert(sizeof(UtsSoldZocl) == 14);

struct UtsChangePriceResZocl { std::uint8_t byErr{}; std::uint8_t pad{}; std::uint32_t dwNewDalant{}; std::uint32_t dwFee{}; std::uint16_t pad2{}; std::uint32_t dwNewPrice{}; std::uint32_t dwRegistSerial{}; };
static_assert(sizeof(UtsChangePriceResZocl) == 20);

struct UtsTaxRateResZocl { std::uint8_t byTaxRate{}; std::uint32_t dwParam1{}; std::uint32_t dwParam2{}; char szPatriarchName[17]{}; };
static_assert(sizeof(UtsTaxRateResZocl) == 26);

struct UtsRegisteredEntryZocl { std::uint8_t byPad{}; std::uint8_t byState{}; std::uint16_t wItemSerial{}; std::uint32_t dwPrice{}; std::uint32_t dwRegistSerial{}; std::uint32_t dwReserved{}; std::uint16_t wLeftTime{}; std::uint8_t byTailPad{}; };
static_assert(sizeof(UtsRegisteredEntryZocl) == 19);

struct UtsSoldSummaryHeaderZocl { std::uint8_t byCount{}; std::uint32_t dwTotalPrice{}; std::uint32_t dwTotalTax{}; std::uint32_t dwNewDalant{}; };
static_assert(sizeof(UtsSoldSummaryHeaderZocl) == 13);

struct UtsSoldSummaryEntryZocl { std::uint16_t wItemSerial{}; std::uint32_t dwSoldPrice{}; std::uint32_t dwTax{}; };
static_assert(sizeof(UtsSoldSummaryEntryZocl) == 10);

struct UtsShelfAddZocl { std::uint8_t byPad{}; std::uint16_t wItemSerial{}; std::uint32_t dwPrice{}; std::uint32_t dwRegistSerial{}; };
static_assert(sizeof(UtsShelfAddZocl) == 11);

struct UtsRegisterResZocl { std::uint16_t wItemSerial{}; std::uint32_t dwPrice{}; std::uint32_t dwRegistSerial{}; std::uint16_t wSlot{}; std::uint8_t pad[6]{}; std::uint32_t dwNewDalant{}; std::uint16_t wSplitSerial{}; std::uint8_t bySplitRem{}; };
static_assert(sizeof(UtsRegisterResZocl) == 25);

struct UtsBuyResultHeaderZocl { std::uint8_t byErr{}; std::uint32_t dwRsv{}; std::uint32_t dwNewDalant{}; std::uint8_t byCount{}; };
static_assert(sizeof(UtsBuyResultHeaderZocl) == 10);

struct UtsBuyResultEntryWire { std::uint8_t byItemErr{}; std::uint16_t wFailParam{}; std::uint16_t wPad3{}; std::uint16_t wNewItemSerial{}; std::uint8_t byTableCode{}; std::uint16_t wItemIndex{}; std::uint32_t dwDurOrQty{}; std::uint32_t dwMaxDur{}; std::uint32_t dwLvBit{}; };
static_assert(sizeof(UtsBuyResultEntryWire) == 22);

struct UtsSearchResultHeaderZocl { std::uint8_t byErr{}; std::uint16_t wPage{}; std::uint16_t wTotal{}; std::uint8_t byDiv{}; std::uint8_t byClass{}; std::uint8_t bySubClass{}; std::uint8_t pad{}; std::uint32_t dwVersion{}; std::uint8_t rsv[5]{}; std::uint8_t byCount{}; };
static_assert(sizeof(UtsSearchResultHeaderZocl) == 19);

struct UtsSearchEntryWire { std::uint32_t dwRegistSerial{}; std::uint8_t byPad4{}; std::uint16_t wItemIndex{}; std::uint32_t dwDurOrQty{}; std::uint32_t dwMaxDur{}; std::uint32_t dwLvBit{}; std::uint32_t dwPrice{}; std::uint8_t byExtra[25]{}; };
static_assert(sizeof(UtsSearchEntryWire) == 48);

struct UtsReRegBatchHeaderZocl { std::uint32_t dwNewDalant{}; std::uint8_t byCount{}; };
static_assert(sizeof(UtsReRegBatchHeaderZocl) == 5);

struct UtsReRegBatchEntryZocl { std::uint8_t byErr{}; std::uint8_t bSuccess{}; std::uint16_t wItemSerial{}; std::uint32_t dwPrice{}; std::uint32_t dwRegistSerial{}; std::uint16_t wLeftTime{}; std::uint8_t pad[6]{}; };
static_assert(sizeof(UtsReRegBatchEntryZocl) == 20);

struct UtsExpiredReturnEntryZocl { std::uint16_t wItemSerial{}; std::uint32_t dwPrice{}; std::uint32_t dwRegistSerial{}; };
static_assert(sizeof(UtsExpiredReturnEntryZocl) == 10);

// --- Item Wave-3 [7, x] ---
struct ItemSlotRefWire { std::uint8_t byStore{}; std::uint16_t wSerial{}; std::uint8_t byPad{}; };
static_assert(sizeof(ItemSlotRefWire) == 4);

struct ItemCraftHeaderClzo { std::uint8_t byPad{}; std::uint16_t wToolSerial{}; std::uint8_t pad3{}; std::uint16_t wRecipeIdx{}; std::uint8_t byMatCnt{}; };
static_assert(sizeof(ItemCraftHeaderClzo) == 7);

struct ItemUpgradeHeaderClzo { ItemSlotRefWire item{}; ItemSlotRefWire talic{}; ItemSlotRefWire tool{}; std::uint8_t byJewelCnt{}; };
static_assert(sizeof(ItemUpgradeHeaderClzo) == 13);

struct ItemDowngradeReqClzo { ItemSlotRefWire item{}; ItemSlotRefWire talic{}; ItemSlotRefWire tool{}; };
static_assert(sizeof(ItemDowngradeReqClzo) == 12);

struct ItemHeroCombineReqClzo { std::uint32_t dwNpcSerial{}; std::uint8_t byMatCnt{}; ItemSlotRefWire mats[5]{}; std::uint32_t dwItemSerial{}; std::int64_t llTimestamp{}; };
static_assert(sizeof(ItemHeroCombineReqClzo) == 37);

struct ItemHeroCombineHeaderZocl { std::uint8_t byErr{}; std::uint8_t byFlag{}; std::uint8_t pad[4]{}; std::uint32_t dwMixId{}; std::uint8_t byRsv{}; std::uint8_t byChoiceCnt{}; };
static_assert(sizeof(ItemHeroCombineHeaderZocl) == 12);

struct ItemHeroCombineChoiceWire { std::uint8_t bySubType{}; std::uint8_t byTableCode{}; std::uint16_t wItemIdx{}; std::uint32_t dwDur{}; std::uint32_t dwLvBit{}; };
static_assert(sizeof(ItemHeroCombineChoiceWire) == 12);

struct ItemHeroCombineConfirmClzo { std::uint8_t byChoiceIdx{}; std::uint32_t dwMixId{}; std::uint8_t bySlotCnt{}; std::uint8_t bySlots[24]{}; };
static_assert(sizeof(ItemHeroCombineConfirmClzo) == 30);

struct ItemLinkerReqClzo { std::uint8_t byMode{}; std::uint32_t dwItemSerial{}; std::uint8_t bySlot{}; std::uint8_t byParam{}; };
static_assert(sizeof(ItemLinkerReqClzo) == 7);

struct ItemLinkerResZocl { std::uint8_t byMode{}; std::uint32_t dwItemSerial{}; std::uint8_t byFlag{}; };
static_assert(sizeof(ItemLinkerResZocl) == 6);

struct ItemRadarReqClzo { std::uint8_t byStore{}; std::uint16_t wRadarSerial{}; std::uint8_t byFlag{}; std::uint8_t pad[6]{}; };
static_assert(sizeof(ItemRadarReqClzo) == 10);

struct ItemRadarResZocl { std::uint8_t byErr{}; std::uint16_t wPad{}; std::uint32_t dwRemainMs{}; };
static_assert(sizeof(ItemRadarResZocl) == 7);

struct ItemNpcLinkerReqClzo { std::uint8_t byStore{}; std::uint16_t wLinkerSerial{}; std::uint8_t byPad{}; };
static_assert(sizeof(ItemNpcLinkerReqClzo) == 4);

struct ItemNpcLinkerResZocl { std::uint8_t byErr{}; std::uint8_t byPad{}; std::uint16_t wLinkerSerial{}; };
static_assert(sizeof(ItemNpcLinkerResZocl) == 4);

struct ItemRecallScrollReqClzo { std::uint8_t byStore{}; std::uint16_t wScrollSerial{}; std::uint8_t byPad{}; char szTarget[17]{}; };
static_assert(sizeof(ItemRecallScrollReqClzo) == 21);

struct ItemServerAddZocl { std::uint8_t byTableCode{}; std::uint16_t wItemIdx{}; std::uint32_t dwDurOrQty{}; std::uint32_t dwLvBit{}; std::uint32_t dwItemSerial{}; std::uint8_t byCsMethod{}; std::uint32_t dwCsEndTime{}; };
static_assert(sizeof(ItemServerAddZocl) == 20);

struct ItemServerDelZocl { std::uint8_t byStorageCode{}; std::uint16_t wItemSerial{}; };
static_assert(sizeof(ItemServerDelZocl) == 3);

struct ItemMixSlotWire { std::uint16_t wSerial{}; std::uint8_t byQty{}; };
static_assert(sizeof(ItemMixSlotWire) == 3);

struct ItemMixReqClzo { std::uint8_t byMode{}; ItemMixSlotWire slots[24]{}; };
static_assert(sizeof(ItemMixReqClzo) == 73);

struct ItemMixResZocl { std::uint8_t byErr{}; std::uint8_t bySlotResult[24]{}; };
static_assert(sizeof(ItemMixResZocl) == 25);

struct ItemCashBuffApplyZocl { std::uint8_t byErr{}; std::uint16_t wPotionIdx{}; std::uint8_t pad[10]{}; std::uint32_t dwTargetSerial{}; std::uint16_t wStat0{}; std::uint16_t wStat1{}; std::uint16_t wStat2{}; };
static_assert(sizeof(ItemCashBuffApplyZocl) == 23);

// --- Resource [14, x] ---
struct MineStartWave3ReqClzo { std::uint8_t byOreIndex{}; std::uint8_t byBatterySlot3{}; std::uint16_t wToolSerial{}; };
static_assert(sizeof(MineStartWave3ReqClzo) == 4);

struct MineTickZocl { std::uint8_t byErr{}; std::uint16_t wBatteryDur{}; std::uint8_t byOreTable{}; std::uint16_t wOreIdx{}; std::uint16_t wNewSerial{}; std::uint8_t byQty{}; };
static_assert(sizeof(MineTickZocl) == 9);

struct MineBcastZocl { std::uint32_t dwPlayerSerial{}; std::uint16_t wToolOrRsv{}; };
static_assert(sizeof(MineBcastZocl) == 6);

struct OreProcReqClzo { std::uint8_t byStoreOrNpc{}; std::uint16_t wOreSerial{}; std::uint8_t byQty{}; };
static_assert(sizeof(OreProcReqClzo) == 4);

struct OreProcResultHeaderZocl { std::uint8_t byErr{}; std::uint8_t byRemainOreQty{}; std::uint32_t dwNewDalant{}; std::uint32_t dwRsv{}; std::uint8_t byResultCnt{}; };
static_assert(sizeof(OreProcResultHeaderZocl) == 11);

struct OreProcOutputWire { std::uint16_t wBootyIdx{}; std::uint8_t byQty{}; };
static_assert(sizeof(OreProcOutputWire) == 3);

struct OreProcPickReqClzo { std::uint16_t wItemIdx{}; std::uint16_t wSlotSerial{}; std::uint8_t byActionFlag{}; };
static_assert(sizeof(OreProcPickReqClzo) == 5);

struct OreProcPickResZocl { std::uint8_t byErr{}; std::uint16_t wItemIdx{}; std::uint8_t byQty{}; std::uint32_t dwNewDalantOrGold{}; };
static_assert(sizeof(OreProcPickResZocl) == 8);

struct OreProcSellAllResZocl { std::uint32_t dwNewGold{}; std::uint8_t byErr{}; };
static_assert(sizeof(OreProcSellAllResZocl) == 5);

struct AutoMineStateHeaderZocl { std::uint8_t rsv[10]{}; std::uint8_t byRunning{}; std::uint8_t bySelectedOre{}; std::uint32_t dwBattery{}; std::uint8_t byCount{}; };
static_assert(sizeof(AutoMineStateHeaderZocl) == 17);

struct AutoMineOreEntryWire { std::uint8_t bySlot{}; std::uint8_t pad1[3]{}; std::uint8_t byQty{}; std::uint8_t byOreTableIdx{}; std::uint16_t wItemIdx{}; std::uint8_t byDurOrFlag{}; std::uint8_t pad9[3]{}; };
static_assert(sizeof(AutoMineOreEntryWire) == 12);

struct AutoMineTakeOreResZocl { std::uint8_t byErr{}; std::uint16_t wNewSerial{}; };
static_assert(sizeof(AutoMineTakeOreResZocl) == 3);

struct AutoMineBatteryResZocl { std::uint8_t byMode{}; std::uint32_t dwBattery{}; std::uint8_t byParam0{}; std::uint8_t byParam1{}; std::uint8_t byParam2{}; std::uint16_t wParam3{}; };
static_assert(sizeof(AutoMineBatteryResZocl) == 10);

struct PersonalMineInstallReqClzo { std::uint8_t byAreaIdx{}; std::uint16_t wMachineItemSerial{}; };
static_assert(sizeof(PersonalMineInstallReqClzo) == 3);

struct PersonalMineInstallZocl { std::uint32_t dwMachineSerial{}; std::uint16_t wMachineIdx{}; std::uint32_t dwOwnerSerial{}; std::uint16_t wModelIdx{}; std::uint16_t wItemSerial{}; float pos[3]{}; std::uint8_t byFlag{}; };
static_assert(sizeof(PersonalMineInstallZocl) == 27);

struct PersonalMineUninstallReqClzo { std::uint32_t dwMachineSerial{}; std::uint16_t wItemSerial{}; };
static_assert(sizeof(PersonalMineUninstallReqClzo) == 6);

struct PersonalMineUninstallHeaderZocl { std::uint32_t dwRsv{}; std::uint8_t bFail{}; std::uint32_t dwOwnerSerial{}; std::uint16_t wItemSerial{}; std::uint8_t byCount{}; };
static_assert(sizeof(PersonalMineUninstallHeaderZocl) == 12);

struct PersonalMineUninstallEntryWire { std::uint32_t dwDur{}; std::uint16_t wSlotSerial{}; };
static_assert(sizeof(PersonalMineUninstallEntryWire) == 6);

struct PersonalMineSelectOreReqClzo { std::uint32_t dwMachineSerial{}; std::uint8_t byOreIdx{}; };
static_assert(sizeof(PersonalMineSelectOreReqClzo) == 5);

struct PersonalMineInsertBatReqClzo { std::uint32_t dwMachineSerial{}; std::uint8_t byStorageCode{}; std::uint16_t wBatterySerial{}; };
static_assert(sizeof(PersonalMineInsertBatReqClzo) == 7);

struct PersonalMineInsertBatResZocl { std::uint32_t dwMachineSerial{}; std::uint32_t dwOwnerSerial{}; std::uint16_t wBatterySerial{}; };
static_assert(sizeof(PersonalMineInsertBatResZocl) == 10);

struct PersonalMineTakeOreReqClzo { std::uint32_t dwMachineSerial{}; std::uint8_t byBag{}; std::uint8_t bySlot{}; std::uint8_t pad[5]{}; };
static_assert(sizeof(PersonalMineTakeOreReqClzo) == 11);

struct PersonalMineTakeOreResZocl { std::uint8_t rsv[6]{}; std::uint32_t dwRemainDur{}; std::uint8_t bEmpty{}; };
static_assert(sizeof(PersonalMineTakeOreResZocl) == 11);

struct PersonalMineLootHeaderZocl { std::uint8_t rsv[9]{}; std::uint8_t byCount{}; };
static_assert(sizeof(PersonalMineLootHeaderZocl) == 10);

struct PersonalMineLootEntryWire { std::uint16_t wOreIdx{}; std::uint8_t byQty{}; std::uint8_t pad[3]{}; std::uint16_t wSlotSerial{}; };
static_assert(sizeof(PersonalMineLootEntryWire) == 8);

struct PersonalMineStackReqClzo { std::uint16_t wItemSerial{}; std::uint8_t byQty{}; std::uint8_t byBag{}; std::uint8_t byDstSlot{}; };
static_assert(sizeof(PersonalMineStackReqClzo) == 5);

struct PersonalMineStackResZocl { std::uint16_t wItemSerial{}; std::uint8_t byRemainQty{}; };
static_assert(sizeof(PersonalMineStackResZocl) == 3);

struct PersonalMineStateZocl { std::uint32_t dwMachineSerial{}; std::uint32_t dwOwnerSerial{}; std::uint8_t byState{}; std::uint16_t wItemSerial{}; };
static_assert(sizeof(PersonalMineStateZocl) == 11);

struct PersonalMineAppearZocl { std::uint32_t dwMachineSerial{}; std::uint16_t wMachineIdx{}; float pos[3]{}; std::uint8_t byRunState{}; std::uint16_t wModelIdx{}; std::uint16_t pad{}; std::uint32_t dwOwnerSerial{}; };
static_assert(sizeof(PersonalMineAppearZocl) == 27);

struct PersonalMineHpZocl { std::uint32_t dwMachineSerial{}; std::uint16_t wHpRate10k{}; };
static_assert(sizeof(PersonalMineHpZocl) == 6);

struct PersonalMineBatGaugeZocl { std::uint32_t dwRsv{}; std::uint32_t dwBattery0{}; std::uint32_t dwBattery1{}; };
static_assert(sizeof(PersonalMineBatGaugeZocl) == 12);

struct PersonalMineDeadZocl { std::uint32_t dwMachineSerial{}; std::uint8_t byDeadFlag{}; };
static_assert(sizeof(PersonalMineDeadZocl) == 5);

struct PersonalMineBatSyncZocl { std::uint16_t wBatterySerial{}; std::uint8_t byState{}; std::uint32_t dwRemainDur{}; };
static_assert(sizeof(PersonalMineBatSyncZocl) == 7);

// --- CashShop [57, x] ---
struct CashShopOpenHeaderZocl { std::uint32_t dwCashBalance{}; std::uint8_t byFlag4{}; std::uint8_t byFlag5{}; std::uint8_t bHasPromo{}; };
static_assert(sizeof(CashShopOpenHeaderZocl) == 7);

struct CashShopBuyHeaderClzo { std::uint8_t byCount{}; std::uint8_t byBundleIdx{}; std::uint8_t byRsv{}; std::uint8_t pad[12]{}; };
static_assert(sizeof(CashShopBuyHeaderClzo) == 15);

struct CashShopBuyEntryWire { std::uint32_t dwPrice{}; std::uint8_t byEventFlag{}; std::uint8_t byTableCode{}; std::uint16_t wItemIndex{}; std::uint16_t wAmountOrOption{}; std::uint8_t byTimeFlag{}; char szItemCode[32]{}; std::uint8_t byBuyType{}; };
static_assert(sizeof(CashShopBuyEntryWire) == 44);

struct CashShopBuyResHeaderZocl { std::uint32_t dwNewCashBalance{}; std::uint8_t byItemCount{}; std::uint8_t byPad{}; };
static_assert(sizeof(CashShopBuyResHeaderZocl) == 6);

struct CashShopPurchasedItemWire { std::uint8_t byTableCode{}; std::uint16_t wItemIndex{}; std::uint32_t dwDurOrQty{}; std::uint32_t dwLvBit{}; std::uint32_t dwItemSerial{}; std::uint8_t byCsMethod{}; std::uint32_t dwCsEndTime{}; };
static_assert(sizeof(CashShopPurchasedItemWire) == 20);

struct CashShopScheduleHeaderZocl { std::uint8_t byMode{}; std::uint8_t byEventState{}; std::uint16_t wStartYear{}; std::uint16_t wEndYear{}; std::uint8_t scheduleBytes[8]{}; std::uint8_t byItemCount{}; std::uint8_t byDiscountRate{}; };
static_assert(sizeof(CashShopScheduleHeaderZocl) == 16);

struct CashShopScheduleEntryWire { std::uint8_t byTableCode{}; std::uint32_t dwItemCode{}; std::uint16_t wStock{}; };
static_assert(sizeof(CashShopScheduleEntryWire) == 7);

struct CashShopBannerHeaderZocl { std::uint8_t byChannel{}; std::uint8_t byAction{}; std::uint8_t pad[8]{}; std::uint8_t byValue{}; };
static_assert(sizeof(CashShopBannerHeaderZocl) == 11);

struct CashShopStockZocl { std::uint8_t byTableCode{}; std::uint32_t dwItemCode{}; std::uint16_t wRemainStock{}; };
static_assert(sizeof(CashShopStockZocl) == 7);

#pragma pack(pop)
} // namespace synaptix::net::wire
