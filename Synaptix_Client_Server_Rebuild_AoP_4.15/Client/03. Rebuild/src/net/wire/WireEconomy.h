#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Item [7, x], ItemTrade/Shop [12, x], Storage [13, x], Trade [18, x]
inline constexpr std::uint8_t kSubLootItemReq = 2;
inline constexpr std::uint8_t kSubLootItemRes = 3;
inline constexpr std::uint8_t kSubDropItemReq = 5;
inline constexpr std::uint8_t kSubUsePotionReq = 7;
inline constexpr std::uint8_t kSubEquipPartReq = 9;
inline constexpr std::uint8_t kSubEquipPartRes = 10;
inline constexpr std::uint8_t kSubEquipEmbellishReq = 11;
inline constexpr std::uint8_t kSubEquipEmbellishRes = 12;
inline constexpr std::uint8_t kSubOffPartReq = 13;
inline constexpr std::uint8_t kSubOffPartRes = 14;
inline constexpr std::uint8_t kSubOreCuttingReq = 30;
inline constexpr std::uint8_t kSubUpgradeItemReq = 32;

inline constexpr std::uint8_t kSubShopBuyReq = 1;
inline constexpr std::uint8_t kSubShopBuySuccessRes = 2;
inline constexpr std::uint8_t kSubShopBuyFailRes = 3;
inline constexpr std::uint8_t kSubShopSellReq = 4;
inline constexpr std::uint8_t kSubShopSellRes = 5;
inline constexpr std::uint8_t kSubShopRepairReq = 19;

inline constexpr std::uint8_t kSubStorageMoveReq = 2;
inline constexpr std::uint8_t kSubStorageSplitReq = 6;
inline constexpr std::uint8_t kSubStorageCombineReq = 18;

inline constexpr std::uint8_t kSubTradeAskReq = 1;
inline constexpr std::uint8_t kSubTradeSeed = 6;
inline constexpr std::uint8_t kSubTradeCancelReq = 7;
inline constexpr std::uint8_t kSubTradeLockReq = 10;
inline constexpr std::uint8_t kSubTradeAddItemReq = 13;
inline constexpr std::uint8_t kSubTradeSetMoneyReq = 19;
inline constexpr std::uint8_t kSubTradeOkReq = 22;

// Resource [14, x]
inline constexpr std::uint8_t kSubMineStartReq = 1;
inline constexpr std::uint8_t kSubMineStopReq = 3;

// Post / Mail [58, x]
inline constexpr std::uint8_t kSubPostSendReq = 1;
inline constexpr std::uint8_t kSubPostSendRes = 2;
inline constexpr std::uint8_t kSubPostListReq = 3;
inline constexpr std::uint8_t kSubPostListEntryZocl = 4;
inline constexpr std::uint8_t kSubPostReadReq = 5;
inline constexpr std::uint8_t kSubPostReadRes = 6;
inline constexpr std::uint8_t kSubPostDeleteReq = 7;
inline constexpr std::uint8_t kSubPostDeleteRes = 8;
inline constexpr std::uint8_t kSubPostReturnReq = 9;
inline constexpr std::uint8_t kSubPostReturnRes = 10;
inline constexpr std::uint8_t kSubPostRecvItemReq = 11;
inline constexpr std::uint8_t kSubPostRecvItemRes = 12;
inline constexpr std::uint8_t kSubPostNewMailZocl = 13;
inline constexpr std::uint8_t kSubPostCheckReq = 14;
inline constexpr std::uint8_t kSubPostCheckRes = 15;

#pragma pack(push, 1)

struct InvenItemEntryZocl
{
    std::uint8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint32_t dur{};
    std::uint32_t dur2{};
    std::uint8_t clientIndex{};
    std::uint32_t lv{};
    std::uint8_t csMethod{};
    std::uint32_t itemTime{};
};
static_assert(sizeof(InvenItemEntryZocl) == 21);

struct LootItemRequestClzo
{
    std::uint16_t itemIndex{};
    std::uint16_t itemSerial{};
};
static_assert(sizeof(LootItemRequestClzo) == 4);

struct DropItemRequestClzo
{
    std::uint8_t storageCode{};
    std::uint16_t itemSerial{};
    std::uint8_t overlapNum{};
};
static_assert(sizeof(DropItemRequestClzo) == 4);

struct UsePotionRequestClzo
{
    std::uint8_t targetId{};
    std::uint16_t targetIndex{};
    std::uint32_t targetSerial{};
    std::uint8_t storageCode{};
    std::uint16_t itemSerial{};
    std::uint8_t useNum{1};
};
static_assert(sizeof(UsePotionRequestClzo) == 11);

struct EquipPartRequestClzo
{
    std::uint8_t storageCode{};
    std::uint16_t itemSerial{};
    std::uint8_t pad{};
};
static_assert(sizeof(EquipPartRequestClzo) == 4);

struct OffPartRequestClzo
{
    std::uint8_t partType{1};
    std::uint16_t itemSerial{};
    std::uint8_t pad{};
};
static_assert(sizeof(OffPartRequestClzo) == 4);

struct OreCuttingRequestClzo
{
    std::uint16_t oreSerial{};
    std::uint16_t processSerial{};
};
static_assert(sizeof(OreCuttingRequestClzo) == 4);

struct StorageMoveRequestClzo
{
    std::uint8_t storageCode{};
    std::uint16_t srcSerial{};
    std::uint16_t dstSerial{0xFFFFu};
    std::uint8_t pad{};
};
static_assert(sizeof(StorageMoveRequestClzo) == 6);

struct StorageSplitRequestClzo
{
    std::uint16_t itemSerial{};
    std::uint8_t num{};
};
static_assert(sizeof(StorageSplitRequestClzo) == 3);

struct StorageCombineRequestClzo
{
    std::uint8_t bagOrSlotA{};
    std::uint8_t bagOrSlotB{};
    std::uint8_t amount{};
};
static_assert(sizeof(StorageCombineRequestClzo) == 3);

struct TradeOkRequestClzo
{
    std::uint32_t codeKey[4]{};
};
static_assert(sizeof(TradeOkRequestClzo) == 16);

struct MineStartReqClzo
{
    std::uint8_t mineArea{};
    std::uint8_t oreType{};
    std::int16_t posCode{};
};
static_assert(sizeof(MineStartReqClzo) == 4);

struct TakeGndItemResultZocl
{
    std::uint8_t errCode{};
    std::uint8_t itemTable{};
    std::uint16_t itemRecIndex{};
    std::uint32_t durOrQty{};
    std::uint32_t maxDur{};
    std::uint32_t lvBit{};
    std::uint16_t itemSerial{};
    std::uint8_t csMethod{};
    std::uint32_t csTime{};
};
static_assert(sizeof(TakeGndItemResultZocl) == 23);

struct ShopBuyHeaderClzo
{
    std::uint32_t storeIndex{};
    std::uint8_t buyNum{};
    std::uint32_t npcSerial{};
};
static_assert(sizeof(ShopBuyHeaderClzo) == 9);

struct ShopBuyEntryClzo
{
    std::uint8_t storageCode{};
    std::uint32_t itemIndex{};
    std::uint8_t amount{};
};
static_assert(sizeof(ShopBuyEntryClzo) == 6);

struct ShopBuySuccessHeaderZocl
{
    std::uint32_t dalant{};
    std::uint32_t gold{};
    std::uint32_t storeDalant{};
    std::uint32_t storeGold{};
    std::uint32_t pvpPt{};
    std::uint32_t rsv{};
    std::uint32_t goldPt{};
    std::uint32_t procPt{};
    std::uint32_t killPt{};
    std::uint32_t reserved[3]{};
    std::uint8_t discountOrPad{};
    std::uint8_t buyNum{};
};
static_assert(sizeof(ShopBuySuccessHeaderZocl) == 50);

struct ShopBuySuccessEntryZocl
{
    std::uint16_t newSerial{};
    std::uint8_t csMethod{};
    std::uint32_t csTime{};
};
static_assert(sizeof(ShopBuySuccessEntryZocl) == 7);

struct ShopBuyFailZocl
{
    std::uint32_t dalant{};
    std::uint32_t gold{};
    double pvpPt{};
    std::uint32_t goldPt{};
    std::uint32_t procPt{};
    std::uint32_t killPt{};
    std::uint8_t errCode{};
};
static_assert(sizeof(ShopBuyFailZocl) == 29);

struct ShopSellHeaderClzo
{
    std::uint32_t storeIndex{};
    std::uint8_t sellNum{};
    std::uint32_t npcSerial{};
};
static_assert(sizeof(ShopSellHeaderClzo) == 9);

struct ShopSellEntryClzo
{
    std::uint8_t storageCode{};
    std::uint16_t itemSerial{};
    std::uint8_t amount{};
};
static_assert(sizeof(ShopSellEntryClzo) == 4);

struct ShopSellResultZocl
{
    std::uint8_t bSuccess{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
    std::uint32_t storeDalant{};
    std::uint32_t storeGold{};
    std::uint8_t pad{};
    std::uint8_t errCode{};
};
static_assert(sizeof(ShopSellResultZocl) == 19);

// Post / Mail [58, x] (`CNetMsgProcessor_Post`, `sub_59C4F0`)
struct PostSendReqClzo
{
    char receiver[17]{};
    char title[21]{};
    char content[201]{};
    std::uint8_t pad{};
    std::uint16_t itemSerial{0xFFFFu};
    std::uint8_t itemAmount{};
    std::uint32_t gold{};
};
static_assert(sizeof(PostSendReqClzo) == 247);

struct PostSendResZocl
{
    std::uint8_t errCode{};
    std::uint32_t newGold{};
};
static_assert(sizeof(PostSendResZocl) == 5);

struct PostListEntryZocl
{
    std::uint8_t storageIndex{};
    std::uint32_t mailSerial{};
    char sender[17]{};
    char title[21]{};
    std::uint8_t mailType{};
    std::uint8_t hasAttach{};
    std::uint8_t state{};
};
static_assert(sizeof(PostListEntryZocl) == 46);

struct PostReadResZocl
{
    std::uint8_t errCode{};
    std::uint32_t mailSerial{};
    char content[201]{};
    std::uint8_t itemTableCode{};
    std::uint16_t itemRecIndex{0xFFFFu};
    std::uint32_t dur{};
    std::uint32_t dur2{};
    std::uint32_t lv{};
    std::uint32_t gold{};
};
static_assert(sizeof(PostReadResZocl) == 225);

struct PostRecvItemResZocl
{
    std::uint32_t mailSerial{};
    std::uint8_t errCode{};
};
static_assert(sizeof(PostRecvItemResZocl) == 5);

struct PostNewMailZocl
{
    std::uint8_t state{};
    std::uint32_t mailSerial{};
    std::uint8_t tail[258]{};
};
static_assert(sizeof(PostNewMailZocl) == 263);

#pragma pack(pop)
} // namespace synaptix::net::wire
