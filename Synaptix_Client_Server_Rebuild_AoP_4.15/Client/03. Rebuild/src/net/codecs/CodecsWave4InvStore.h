#pragma once

#include "core/Result.h"
#include "net/wire/WireWave4InventoryAndStore.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
// --- ItemArrangement + UILock [13, x] sub-structs & event ---
struct InvSlotMoveEntry
{
    std::uint8_t storage = 0;
    std::uint32_t serial = 0;
    std::uint8_t clientSlot = 0;
};

struct InvLinkSlotEntry
{
    std::uint8_t slotIdx = 0;
    std::uint8_t linkType = 0;
    std::uint16_t linkKey = 0;
};

struct InvSocialListEntry
{
    std::string name;
    std::uint8_t flag = 0;
    std::uint8_t rank = 0;
    std::string extra;
    std::uint8_t status = 0;
};

struct InvPvpRankEntry
{
    std::uint8_t race = 0;
    std::string name;
    std::uint8_t grade = 0;
    std::string guildName;
};

struct InvRaceRankEntry
{
    std::uint8_t race = 0;
    std::string name;
    std::uint8_t grade = 0;
    std::uint32_t score = 0;
};

struct InvTargetBuffEntry
{
    std::uint8_t contType = 0;
    std::uint16_t effectIndex = 0;
    std::uint8_t level = 0;
};

struct ItemArrangementEvent
{
    enum class Action : std::uint8_t
    {
        ForceStorageMoveResult = 0,
        AnimusStorageMoveResult,
        BagSplitResult,
        BagMergeResult,
        ExtSplitResult,
        ExtMergeResult,
        SocialListOpen,
        SocialListData,
        GestureBroadcast,
        SocialStatus,
        TargetInfoResult,
        TargetHpUpdate,
        ChipHudShow,
        ChipHudHide,
        PvpRankBoard,
        RaceRankBoard,
        RankVersion,
        TargetBuffs,
        TargetBuffsEx,
        RaceCouncil,
        TaxPool,
        PatriarchNotices,
        BeaconAdd,
        BeaconDelete,
        BeaconUpdate,
        SpecialNotice,
        MinimapPing,
        PatriarchCandidate,
        PatriarchVoteCast,
        PatriarchTax,
        PatriarchVoteResult,
        PatriarchResult,
        WarRatio,
        PvpStats,
        PvpStatsHide,
        PvpPointDelta,
        UiLockCreateResult,
        UiLockCertifyResult,
        UiLockChangePwResult,
        UiLockInform,
        UiLockForgetPwResult,
        UiLockResetHintResult,
        FatigueState,
        BonusTime,
        BonusNotice,
        UpgradeBroadcast,
    };

    Action action = Action::ForceStorageMoveResult;
    std::uint8_t subType = 0;
    std::uint8_t errCode = 0;
    std::uint8_t flagOrState = 0;
    std::uint8_t objId = 0;
    std::uint8_t page = 0;
    std::uint8_t tab = 0;
    std::uint8_t hintIdx = 0;
    std::uint8_t failCount = 0;
    std::uint8_t hintFailCount = 0;
    bool hasLock = false;
    bool hasSelf = false;
    std::uint8_t upgradeLevel = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t serial16 = 0;
    std::uint16_t newSerial16 = 0;
    std::uint8_t qtyOrRem = 0;
    std::uint8_t newQty = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t hpRate10k = 0;
    std::uint32_t serial32 = 0;
    std::uint32_t version = 0;
    std::uint32_t kills = 0;
    std::uint32_t deaths = 0;
    std::uint32_t remainSec = 0;
    std::uint64_t taxPool = 0;
    double pvpPoints = 0.0;
    double tempPoints = 0.0;
    double deltaPoints = 0.0;
    float hpRatio = 0.0f;
    std::array<float, 3> chipHpRatios{};
    std::array<float, 3> position{};
    std::string text;
    std::string recoveredPassword;
    std::uint8_t warLeftMax = 0;
    std::uint8_t warLeftCur = 0;
    std::uint32_t warRightMax = 0;
    std::uint32_t warRightCur = 0;
    std::vector<InvSocialListEntry> socialEntries;
    std::vector<InvPvpRankEntry> pvpRanks;
    InvPvpRankEntry selfPvpRank;
    std::vector<InvRaceRankEntry> raceRanks;
    InvRaceRankEntry selfRaceRank;
    std::vector<InvTargetBuffEntry> buffs;
    std::array<std::string, 13> councilNames;
    std::array<std::string, 10> notices;
};

// --- Journal [24, x] Wave-4 event ---
struct JournalWave4Event
{
    enum class Action : std::uint8_t
    {
        StartInform = 0,
        TimerSync,
        Reserved,
        CompleteInform,
        ProgressInform,
        FailInform,
        RewardPrompt,
        ItemGrantNotice,
        NpcAcceptResult,
        TimerState,
        NpcQuestList,
        GiveUpResult,
    };

    Action action = Action::StartInform;
    std::uint8_t subType = 0;
    std::uint8_t questSlot = 0;
    std::uint8_t questType = 0;
    std::uint8_t actIndex = 0;
    std::uint8_t failReason = 0;
    std::uint8_t tableCode = 0;
    bool success = false;
    std::uint16_t questIndex = 0;
    std::uint16_t progressCount = 0;
    std::uint32_t remainSec = 0;
    std::string timerKey;
    std::vector<std::uint32_t> npcQuestIndices;
};

// --- ItemTrade / NPC Store [12, x] Wave-4 sub-structs & event ---
struct StoreBuyCartEntry
{
    std::uint8_t storeSlot = 0;
    std::uint32_t itemIndex = 0;
    std::uint8_t qty = 1;
};

struct StoreSellCartEntry
{
    std::uint8_t storage = 0;
    std::uint16_t itemSerial = 0;
    std::uint8_t qty = 1;
};

struct StoreBoughtItem
{
    std::uint16_t newSerial = 0;
    std::uint8_t csMethod = 0;
    std::uint32_t csEndTime = 0;
};

struct StorePositionEntry
{
    std::uint32_t storeIndex = 0;
    std::array<float, 3> pos{};
};

struct StoreStockEntry
{
    std::uint32_t itemSlotKey = 0;
    std::uint8_t remainStock = 0;
};

struct StoreWave4Event
{
    enum class Action : std::uint8_t
    {
        BuySuccess = 0,
        BuyFail,
        SellResult,
        StoreList,
        ExchangeResult,
        ExchangeHistory,
        ExchangeRates,
        LimitedStock,
        BuffCatalog,
        BuffBuyResult,
    };

    Action action = Action::BuySuccess;
    std::uint8_t subType = 0;
    std::uint8_t errCode = 0;
    bool success = false;
    bool skipRaceRates = false;
    std::uint8_t padByte = 0;
    std::uint16_t taxRate = 0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::uint32_t storeDalant = 0;
    std::uint32_t storeGold = 0;
    std::uint32_t pvpPoints = 0;
    double pvpPointsDouble = 0.0;
    std::uint32_t npcSerial = 0;
    std::array<std::uint32_t, 3> pointValues{};
    std::array<std::uint16_t, 3> raceRates{};
    float goldRate = 0.0f;
    float dalantRate = 0.0f;
    float feeRate = 0.0f;
    std::array<std::array<std::uint16_t, 12>, 3> raceHistory{};
    std::vector<StoreBoughtItem> boughtItems;
    std::vector<StorePositionEntry> storePositions;
    std::vector<StoreStockEntry> stockEntries;
    std::vector<std::uint8_t> buffCatalogData;
};

// --- [13, x] ItemArrangement & UILock C2S encoders & decoder ---
[[nodiscard]] std::vector<std::uint8_t> EncodeInvStorageMoveRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                                    std::uint16_t dstSerial = 0xFFFFu);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvStackSplitRequest(std::uint16_t itemSerial, std::uint8_t splitQty);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvStackMergeRequest(std::uint16_t srcSerial, std::uint16_t dstSerial,
                                                                   std::uint8_t moveQty);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvAlterSlotRequest(std::span<const InvSlotMoveEntry> moves);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvLinkBoardSaveRequest(std::uint8_t activePage,
                                                                      std::span<const InvLinkSlotEntry> links);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvSocialListRequest(std::uint8_t listType, std::uint8_t param,
                                                                   std::uint8_t page);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvCombatModeRequest(std::uint8_t combatMode, std::uint8_t subFlag = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvGestureRequest(std::uint8_t gestureId);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvUiOptionSaveRequest(const wire::InvUiOptionSaveReqClzo& options);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvTargetInfoRequest(bool isKeeper, std::uint8_t objId,
                                                                   std::uint16_t objIdx, std::uint32_t objSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvSingleByteRequest(std::uint8_t value = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvToggleOptionRequest(bool enable);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvRankQueryRequest(std::uint32_t version, std::uint8_t tab);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvBeaconSetRequest(std::uint8_t markType, std::uint8_t objId,
                                                                  std::uint16_t objIdx, std::uint32_t objSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvBeaconClearRequest(std::uint8_t markType);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvMinimapPingRequest(std::uint8_t pingType, float worldX, float worldZ);
[[nodiscard]] std::vector<std::uint8_t> EncodeInvPatriarchVoteRequest(std::uint8_t candidateIdx);

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUiLockCreateRequest(std::string_view password,
                                                                                  std::string_view confirmPassword,
                                                                                  std::uint8_t hintIdx,
                                                                                  std::string_view hintAnswer);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUiLockCertifyRequest(std::string_view password);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUiLockChangePasswordRequest(
    std::string_view oldPassword, std::string_view newPassword, std::string_view confirmPassword, std::uint8_t hintIdx,
    std::string_view hintAnswer);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUiLockHintAnswerRequest(std::string_view hintAnswer);

[[nodiscard]] core::Result<ItemArrangementEvent> DecodeItemArrangementPacket(
    std::uint8_t subType, std::span<const std::uint8_t> payload);

// --- [24, x] Journal Wave-4 C2S encoders & decoder ---
[[nodiscard]] std::vector<std::uint8_t> EncodeQuestRewardSelectRequest(std::uint8_t questSlot, std::uint8_t actIndex,
                                                                       std::uint8_t rewardChoiceIdx);
[[nodiscard]] std::vector<std::uint8_t> EncodeQuestCodeRequest(std::uint32_t questCode);
[[nodiscard]] std::vector<std::uint8_t> EncodeQuestSlotRequest(std::uint8_t questSlot);
[[nodiscard]] std::vector<std::uint8_t> EncodeNpcQuestAcceptRequest(std::uint32_t npcSerial, std::uint32_t questIdx);
[[nodiscard]] std::vector<std::uint8_t> EncodeNpcQuestListRequest(std::uint32_t npcSerial);

[[nodiscard]] core::Result<JournalWave4Event> DecodeJournalWave4Packet(std::uint8_t subType,
                                                                       std::span<const std::uint8_t> payload);

// --- [12, x] Store Wave-4 C2S encoders & decoder ---
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreBuyCartRequest(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                                  std::span<const StoreBuyCartEntry> entries);
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreSellCartRequest(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                                   std::span<const StoreSellCartEntry> entries);
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreEmptyRequest();
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreCurrencyExchangeRequest(std::uint32_t amount);
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreLimitedStockRequest(std::uint32_t npcSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeStoreBuffBuyRequest(std::uint32_t goodsIndex, std::uint8_t option);

[[nodiscard]] core::Result<StoreWave4Event> DecodeStoreWave4Packet(std::uint8_t subType,
                                                                     std::span<const std::uint8_t> payload);
} // namespace synaptix::net
