#pragma once

#include "core/Result.h"
#include "net/wire/WireWave3Economy.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
struct TrunkItemEntry
{
    std::uint16_t serial = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t maxDur = 0;
    std::uint32_t lvBit = 0;
    std::uint8_t race = 0;
    std::uint8_t csMethod = 0;
    std::uint32_t csEndTime = 0;
};

struct TrunkEvent
{
    enum class Action : std::uint8_t
    {
        CreatePasswordResult = 0,
        OpenContents,
        ChangePasswordResult,
        ExtendStdResult,
        MergeResult,
        SplitResult,
        MoveResult,
        MoneyIoResult,
        HintIndexResult,
        RecoverPasswordResult,
        CloseResult,
        ExtendExtResult,
    };
    Action action = Action::CreatePasswordResult;
    std::uint8_t errCode = 0;
    std::uint8_t opCodeOrHint = 0;
    std::uint8_t stdPages = 0;
    std::uint8_t extPages = 0;
    std::uint16_t srcSerial = 0;
    std::uint16_t dstSerial = 0;
    std::uint16_t srcQty = 0;
    std::uint16_t dstQty = 0;
    std::uint32_t newDalant = 0;
    std::uint32_t newGold = 0;
    std::uint32_t fee = 0;
    double bankDalant = 0.0;
    double bankGold = 0.0;
    std::string recoveredPassword;
    std::vector<TrunkItemEntry> extItems;
    std::vector<TrunkItemEntry> stdItems;
};

struct TradeP2pEvent
{
    enum class Action : std::uint8_t
    {
        AskResult = 0,
        IncomingRequest,
        AnswerResult,
        SessionStarted,
        CancelResult,
        PeerCanceled,
        LockResult,
        PeerLocked,
        AddItemResult,
        PeerAddedItem,
        DelItemResult,
        PeerDeletedItem,
        SetMoneyResult,
        PeerSetMoney,
        OkResult,
        PeerPressedOk,
        Completed,
        Aborted,
    };
    Action action = Action::AskResult;
    std::uint8_t errCode = 0;
    bool success = false;
    std::uint16_t askerIndex = 0;
    std::uint32_t askerSerial = 0;
    std::uint8_t askerFreeSlots = 0;
    std::uint16_t answerIndex = 0;
    std::uint32_t answerSerial = 0;
    std::uint8_t answerFreeSlots = 0;
    std::array<std::uint8_t, 16> codeKey{};
    std::uint8_t slot = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t maxDur = 0;
    std::uint32_t lvBit = 0;
    std::uint8_t quantity = 0;
    std::uint8_t csMethod = 0;
    std::uint32_t csEndTime = 0;
    std::uint8_t currency = 0;
    std::uint32_t amount = 0;
    std::uint32_t newDalant = 0;
    std::uint32_t newGold = 0;
    std::uint16_t firstSerial = 0;
};

struct UtsSearchEntry
{
    std::uint32_t registSerial = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t maxDur = 0;
    std::uint32_t lvBit = 0;
    std::uint32_t price = 0;
    std::array<std::uint8_t, 25> extra{};
};

struct UtsBuyResultEntry
{
    std::uint8_t itemErr = 0;
    std::uint16_t failParam = 0;
    std::uint16_t newItemSerial = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t maxDur = 0;
    std::uint32_t lvBit = 0;
};

struct UtsShelfEntry
{
    std::uint8_t errCode = 0;
    std::uint8_t stateOrSuccess = 0;
    std::uint16_t itemSerial = 0;
    std::uint32_t price = 0;
    std::uint32_t tax = 0;
    std::uint32_t registSerial = 0;
    std::uint16_t leftTime = 0;
};

struct UtsEvent
{
    enum class Action : std::uint8_t
    {
        StateNotice = 0,
        ItemSold,
        ChangePriceResult,
        CancelResult,
        TaxRateInfo,
        RegisteredList,
        SoldSummary,
        ShelfAdd,
        RegisterSuccess,
        RegisterFailure,
        BuyResult,
        SearchResult,
        ReRegisterAck,
        ReRegisterBatchResult,
        ExpiredReturn,
        TaxSync,
        ShelfStatusNotice,
    };
    Action action = Action::StateNotice;
    std::uint8_t errCode = 0;
    std::uint8_t taxRate = 0;
    std::uint8_t div = 0;
    std::uint8_t cls = 0;
    std::uint8_t subCls = 0;
    std::uint16_t page = 0;
    std::uint16_t total = 0;
    std::uint16_t itemSerial = 0;
    std::uint16_t slotOrSplitSerial = 0;
    std::uint8_t splitRem = 0;
    std::uint32_t registSerial = 0;
    std::uint32_t price = 0;
    std::uint32_t taxOrFee = 0;
    std::uint32_t newDalant = 0;
    std::uint32_t versionOrParam1 = 0;
    std::uint32_t param2 = 0;
    std::string patriarchName;
    std::vector<UtsShelfEntry> shelfEntries;
    std::vector<UtsBuyResultEntry> buyResults;
    std::vector<UtsSearchEntry> searchResults;
};

struct HeroCombineChoice
{
    std::uint8_t subType = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t dur = 0;
    std::uint32_t lvBit = 0;
};

struct ItemCraftEvent
{
    enum class Action : std::uint8_t
    {
        MakeResult = 0,
        TalicUpgradeResult,
        TalicDowngradeResult,
        OpenBoxResult,
        HeroCombineChoices,
        HeroCombineResult,
        LinkerResult,
        RadarResult,
        NpcLinkerResult,
        ServerAddItem,
        ServerDelItem,
        MixResult,
        CashBuffApplied,
        TimedMode,
        TimedBoxResult,
    };
    Action action = Action::MakeResult;
    std::uint8_t errCode = 0;
    std::uint8_t flagOrMode = 0;
    std::uint8_t storageOrTable = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t itemSerial = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t lvBit = 0;
    std::uint32_t value = 0;
    std::uint8_t csMethod = 0;
    std::uint32_t csEndTime = 0;
    std::array<std::uint16_t, 3> stats{};
    std::array<std::uint8_t, 24> mixSlotResults{};
    std::vector<HeroCombineChoice> combineChoices;
};

struct OreProcResultEntry
{
    std::uint16_t bootyIndex = 0;
    std::uint8_t quantity = 0;
};

struct AutoMineItemEntry
{
    std::uint8_t slot = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t slotSerial = 0;
    std::uint8_t quantity = 0;
    std::uint8_t oreTableIndex = 0;
    std::uint32_t dur = 0;
};

struct ResourceEvent
{
    enum class Action : std::uint8_t
    {
        MineStartResult = 0,
        MineStopResult,
        MineTick,
        MineStartBroadcast,
        MineStopBroadcast,
        OreProcResult,
        OreProcPickResult,
        OreProcSellAllResult,
        AutoMineState,
        AutoMineTakeOreResult,
        AutoMineBatteryResult,
        AutoMineOpNotice,
        AutoMineBatteryTick,
        PersonalMineOpenResult,
        PersonalMineInstall,
        PersonalMineUninstall,
        PersonalMineSelectOreResult,
        PersonalMineInsertBatteryResult,
        PersonalMineTakeOreResult,
        PersonalMineSlotEmpty,
        PersonalMineLootTick,
        PersonalMineStackResult,
        PersonalMineStateChange,
        PersonalMineAppear,
        PersonalMineHp,
        PersonalMineError,
        PersonalMineBatteryGauge,
        PersonalMineDead,
        PersonalMineBatteryDrain,
        PersonalMineBatterySync,
        PersonalMineWarning,
        PersonalMineShutdown,
    };
    Action action = Action::MineStartResult;
    std::uint8_t errCode = 0;
    std::uint8_t opCode = 0;
    std::uint8_t flagOrState = 0;
    std::uint8_t oreIndex = 0;
    std::uint8_t quantity = 0;
    std::uint16_t itemOrToolIndex = 0;
    std::uint16_t serial16 = 0;
    std::uint32_t machineOrPlayerSerial = 0;
    std::uint32_t ownerSerial = 0;
    std::uint32_t batteryOrDur = 0;
    std::uint32_t currency = 0;
    std::array<float, 3> pos{};
    std::vector<OreProcResultEntry> oreProcOutputs;
    std::vector<AutoMineItemEntry> machineItems;
};

struct CashShopPurchasedItem
{
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t durOrQty = 0;
    std::uint32_t lvBit = 0;
    std::uint32_t itemSerial = 0;
    std::uint8_t csMethod = 0;
    std::uint32_t csEndTime = 0;
};

struct CashShopScheduleEntry
{
    std::uint8_t tableCode = 0;
    std::uint32_t itemCode = 0;
    std::uint16_t stock = 0;
};

struct CashShopEvent
{
    enum class Action : std::uint8_t
    {
        Error = 0,
        OpenAck,
        PurchaseResult,
        CloseAck,
        EventSchedule,
        LimitedOffer,
        BannerPopup,
        StockUpdate,
    };
    Action action = Action::Error;
    std::uint8_t errOrChannel = 0;
    std::uint8_t subMode = 0;
    std::uint8_t flag0 = 0;
    std::uint8_t flag1 = 0;
    std::uint32_t cashBalance = 0;
    std::uint32_t itemCode = 0;
    std::uint16_t remainStock = 0;
    std::string targetItemCode;
    std::vector<std::uint8_t> promoData;
    std::vector<CashShopPurchasedItem> purchasedItems;
    std::vector<CashShopScheduleEntry> scheduleItems;
};

// [34, x] Trunk encoders & decoder
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeTrunkCreatePasswordRequest(
    std::string_view password, std::uint8_t hintIdx, std::string_view hintAnswer);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeTrunkLoginRequest(std::string_view password);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeTrunkChangePasswordRequest(
    std::string_view oldPassword, std::string_view newPassword, std::uint8_t hintIdx, std::string_view hintAnswer);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkPadByteRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkReorderRequest(std::uint32_t itemSerial, std::uint8_t slotIdx,
                                                                  std::uint8_t storageCode);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkStackOpRequest(std::uint16_t srcSerial,
                                                                  std::uint16_t dstSlotOrSerial, std::uint16_t qty,
                                                                  std::uint8_t storageCode);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkMoveRequest(std::uint8_t srcStore, std::uint8_t dstStore,
                                                               std::uint16_t itemSerial, std::uint8_t dstSlot);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkSwapRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                               std::uint8_t dstStore, std::uint16_t dstSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkStackMoveRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                                    std::uint8_t dstStore, std::uint16_t dstSerial,
                                                                    std::uint16_t qty);
[[nodiscard]] std::vector<std::uint8_t> EncodeTrunkMoneyIoRequest(bool deposit, std::uint32_t dalant, std::uint32_t gold);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeTrunkRecoverPasswordRequest(std::string_view hintAnswer);
[[nodiscard]] core::Result<TrunkEvent> DecodeTrunkPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [18, x] ItemTrade P2P encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeAskRequest(std::uint16_t targetIndex);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeAnswerRequest(std::uint16_t askerIndex, std::uint32_t askerSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradePadRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeAddItemRequest(std::uint8_t storageCode, std::uint32_t itemSerial,
                                                                  std::uint8_t tradeSlot, std::uint8_t quantity);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeDelItemRequest(std::uint8_t tradeSlot);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeSetMoneyRequest(std::uint8_t currency, std::uint32_t amount);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeConfirmRequest(const std::array<std::uint8_t, 16>& codeKey);
[[nodiscard]] core::Result<TradeP2pEvent> DecodeTradeP2pPacket(std::uint8_t subType,
                                                              std::span<const std::uint8_t> payload);

// [30, x] UTS encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsRegisterRequest(std::uint8_t storage, std::uint16_t itemSerial,
                                                                 std::uint8_t qty, std::uint8_t tableCode,
                                                                 std::uint16_t itemIdx, std::uint32_t price,
                                                                 std::uint8_t taxRate, std::uint32_t npcSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsChangePriceRequest(std::uint8_t storage, std::uint16_t itemSerial,
                                                                    std::uint32_t registSerial, std::uint32_t newPrice,
                                                                    std::uint8_t taxRate);
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsCancelRequest(std::uint8_t storage, std::uint16_t itemSerial,
                                                               std::uint32_t registSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsTaxRateRequest();
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsBuyRequest(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                                            std::span<const wire::UtsBuyEntryClzo> items,
                                                            std::uint32_t npcSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsSearchRequest(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                                               std::uint8_t sortMode, std::uint16_t page,
                                                               std::uint32_t version, std::uint32_t npcSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUtsReRegisterRequest(std::uint8_t taxRate,
                                                                   std::span<const wire::UtsReRegEntryClzo> entries);
[[nodiscard]] core::Result<UtsEvent> DecodeUtsPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [7, x] Item Wave-3 encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeItemMakeRequest(std::uint16_t toolSerial, std::uint16_t recipeIdx,
                                                              std::span<const wire::ItemSlotRefWire> materials);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemTalicUpgradeRequest(wire::ItemSlotRefWire item,
                                                                      wire::ItemSlotRefWire talic,
                                                                      wire::ItemSlotRefWire tool,
                                                                      std::span<const wire::ItemSlotRefWire> jewels);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemTalicDowngradeRequest(wire::ItemSlotRefWire item,
                                                                        wire::ItemSlotRefWire talic,
                                                                        wire::ItemSlotRefWire tool);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemOpenBoxRequest(std::uint16_t boxSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemHeroCombinePreviewRequest(
    std::uint32_t npcSerial, std::uint32_t itemSerial, std::span<const wire::ItemSlotRefWire> materials,
    std::int64_t timestamp);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemHeroCombineConfirmRequest(std::uint8_t choiceIdx, std::uint32_t mixId,
                                                                            std::span<const std::uint8_t> slots);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemLinkerRequest(std::uint8_t mode, std::uint32_t itemSerial,
                                                                std::uint8_t slot, std::uint8_t param);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemRadarRequest(std::uint8_t storageCode, std::uint16_t radarSerial,
                                                               std::uint8_t flag);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemNpcLinkerRequest(std::uint8_t storageCode, std::uint16_t linkerSerial);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeItemRecallScrollRequest(std::uint16_t scrollSerial,
                                                                                    std::string_view targetName);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemMixRequest(std::uint8_t mode,
                                                             std::span<const wire::ItemMixSlotWire> slots);
[[nodiscard]] core::Result<ItemCraftEvent> DecodeItemWave3Packet(std::uint8_t subType,
                                                                 std::span<const std::uint8_t> payload);

// [14, x] Resource encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeResourceMineStartRequest(std::uint8_t oreIndex, std::uint8_t batterySlot3,
                                                                       std::uint16_t toolSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePadRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourceOreProcRequest(std::uint8_t storeOrNpc, std::uint16_t oreSerial,
                                                                     std::uint8_t qty);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourceOreProcPickRequest(std::uint16_t itemIdx,
                                                                         std::uint16_t slotSerial,
                                                                         std::uint8_t actionFlag);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourceAutoMineSelectOreRequest(std::uint8_t oreType);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineOpenRequest(std::uint32_t machineSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineInstallRequest(std::uint8_t areaIdx,
                                                                                 std::uint16_t machineItemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineUninstallRequest(std::uint32_t machineSerial,
                                                                                   std::uint16_t itemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineSelectOreRequest(std::uint32_t machineSerial,
                                                                                   std::uint8_t oreIdx);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineInsertBatteryRequest(
    std::uint32_t machineSerial, std::uint8_t storageCode, std::uint16_t batterySerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineTakeOreRequest(std::uint32_t machineSerial,
                                                                                 std::uint8_t bag, std::uint8_t slot);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMineStackRequest(std::uint16_t itemSerial,
                                                                               std::uint8_t qty, std::uint8_t bag,
                                                                               std::uint8_t dstSlot);
[[nodiscard]] std::vector<std::uint8_t> EncodeResourcePersonalMinePowerRequest(bool enable);
[[nodiscard]] core::Result<ResourceEvent> DecodeResourcePacket(std::uint8_t subType,
                                                               std::span<const std::uint8_t> payload);

// [57, x] CashShop encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeCashShopOpenRequest();
[[nodiscard]] std::vector<std::uint8_t> EncodeCashShopBuyRequest(std::uint8_t bundleIdx,
                                                                 std::span<const wire::CashShopBuyEntryWire> items);
[[nodiscard]] core::Result<CashShopEvent> DecodeCashShopPacket(std::uint8_t subType,
                                                               std::span<const std::uint8_t> payload);
} // namespace synaptix::net
