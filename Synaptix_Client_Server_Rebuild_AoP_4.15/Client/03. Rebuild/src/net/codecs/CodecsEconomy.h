#pragma once

#include "core/Result.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
struct InvenItemData
{
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t dur = 0;
    std::uint8_t slotIndex = 0; // 0..99 (5 bags x 20 slots)
    std::uint32_t upgradeBits = 0xFFFFFFFFu;
    std::uint8_t csMethod = 0;
    std::uint32_t itemTime = 0;
};

struct InvenDownloadEvent
{
    std::uint8_t retCode = 0;
    std::uint8_t bagCount = 0;
    std::vector<InvenItemData> items;
};

struct ShopOrderEntry
{
    std::uint8_t storageCode = 0;
    std::uint16_t goodIndex = 0;
    std::uint8_t amount = 1;
};

struct LootResultEvent
{
    std::uint8_t errCode = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t itemSerial = 0;
    std::uint32_t quantityOrDur = 0;
};

struct EquipResultEvent
{
    std::uint8_t errCode = 0;
    bool isEquip = true;
    std::uint8_t slot = 0;
    std::uint16_t itemSerial = 0;
};

struct ShopResultEvent
{
    std::uint8_t errCode = 0;
    bool isBuy = true;
    bool isRepair = false;
    std::uint32_t newDalant = 0;
    std::uint32_t newGold = 0;
    std::uint16_t itemSerial = 0;
};

struct CurrencyDeltaEvent
{
    std::optional<std::uint32_t> dalant;
    std::optional<std::uint32_t> gold;
    std::optional<std::uint64_t> exp;
    std::optional<std::uint8_t> level;
};

struct PostEvent
{
    enum class Action : std::uint8_t
    {
        SendResult = 0,
        ListEntry,
        ReadResult,
        DeleteResult,
        ReturnResult,
        RecvItemResult,
        NewMail,
        CheckResult,
    };
    Action action = Action::SendResult;
    std::uint8_t errCode = 0;
    std::uint32_t mailSerial = 0;
    std::uint8_t storageIndex = 0;
    std::uint8_t mailType = 0;
    std::uint8_t hasAttach = 0;
    std::uint8_t state = 0;
    std::string sender;
    std::string title;
    std::string content;
    std::uint8_t itemTableCode = 0;
    std::uint16_t itemRecIndex = 0xFFFFu;
    std::uint32_t dur = 0;
    std::uint32_t dur2 = 0;
    std::uint32_t lv = 0;
    std::uint32_t gold = 0;
};

// [3,6], [7,x], [11,1/4/19], [12,x], [13,x], [14,x], [18,22], [23,9/10] Inventory & Economy codecs
[[nodiscard]] core::Result<InvenDownloadEvent> DecodeInvenDownloadResult(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeLootItemRequest(std::uint16_t itemIndex, std::uint16_t itemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeDropItemRequest(std::uint8_t storageCode, std::uint16_t itemSerial,
                                                              std::uint8_t overlapNum = 1);
[[nodiscard]] std::vector<std::uint8_t> EncodeUsePotionRequest(std::uint8_t targetId, std::uint16_t targetIndex,
                                                                   std::uint32_t targetSerial, std::uint8_t storageCode,
                                                                   std::uint16_t itemSerial, std::uint8_t useNum = 1);
[[nodiscard]] std::vector<std::uint8_t> EncodeEquipPartRequest(std::uint8_t storageCode, std::uint16_t itemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeOffPartRequest(std::uint8_t partType, std::uint16_t itemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeShopBuyRequest(std::uint32_t storeIndex,
                                                                 std::span<const ShopOrderEntry> orders,
                                                                 std::uint32_t npcSerial = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeShopSellRequest(std::uint32_t storeIndex,
                                                                  std::span<const ShopOrderEntry> orders,
                                                                  std::uint32_t npcSerial = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeShopRepairRequest(std::uint16_t storeIndex);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitRepairRequest(std::uint8_t slot, std::uint32_t npcSerial,
                                                                    std::uint16_t part0 = 0xFFFFu,
                                                                    std::uint16_t part1 = 0xFFFFu);
[[nodiscard]] core::Result<LootResultEvent> DecodeLootItemResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<EquipResultEvent> DecodeEquipResult(std::span<const std::uint8_t> payload, bool isEquip);
[[nodiscard]] core::Result<ShopResultEvent> DecodeShopBuySuccess(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ShopResultEvent> DecodeShopBuyFail(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ShopResultEvent> DecodeShopSellResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ShopResultEvent> DecodeUnitRepairResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<CurrencyDeltaEvent> DecodeLevelUpInform(std::span<const std::uint8_t> payload,
                                                                   std::uint32_t localSerial = 0);
[[nodiscard]] core::Result<CurrencyDeltaEvent> DecodeAlterExpInform(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<CurrencyDeltaEvent> DecodeAlterMoneyInform(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeOreCuttingRequest(std::uint16_t oreSerial, std::uint16_t processSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeMineStartRequest(std::uint8_t mineArea, std::uint8_t oreType,
                                                                std::int16_t posCode);
[[nodiscard]] std::vector<std::uint8_t> EncodeStorageMoveRequest(std::uint8_t storageCode, std::uint16_t srcSerial,
                                                                     std::uint16_t dstSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeStorageSplitRequest(std::uint16_t itemSerial, std::uint8_t num);
[[nodiscard]] std::vector<std::uint8_t> EncodeStorageCombineRequest(std::uint8_t a, std::uint8_t b, std::uint8_t num);
[[nodiscard]] std::vector<std::uint8_t> EncodeTradeOkRequest(const std::array<std::uint32_t, 4>& tradeSeed);

// [58, x] Post / Mail codecs
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePostSendRequest(std::string_view receiver,
                                                                          std::string_view title,
                                                                          std::string_view content,
                                                                          std::uint16_t itemSerial = 0xFFFFu,
                                                                          std::uint8_t itemAmount = 0,
                                                                          std::uint32_t gold = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodePostSerialRequest(std::uint32_t mailSerial);
[[nodiscard]] core::Result<PostEvent> DecodePostPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);
} // namespace synaptix::net
