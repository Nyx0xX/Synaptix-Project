#pragma once

#include "net/PacketCodecs.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace synaptix::world
{
inline constexpr std::uint8_t kBagCount = 5;
inline constexpr std::uint8_t kSlotsPerBag = 20;
inline constexpr std::uint8_t kInventorySlots = kBagCount * kSlotsPerBag; // 100
inline constexpr std::uint8_t kEquipSlots = 8;
inline constexpr std::uint8_t kTrunkSlots = 100;
inline constexpr std::uint8_t kTrunkSlotsPerPage = 20;
inline constexpr std::uint8_t kTrunkMaxPages = 5;
inline constexpr std::uint8_t kSkillSlotCount = 48;
inline constexpr std::uint8_t kForceMasteryCount = 24;

// Native CAvatar 9 mastery categories (sub_41AD70 / sub_41BBB0 at 0x0041BBB0)
enum class MasterySlot : std::uint8_t
{
    Melee = 0,
    Range = 1,
    Special = 2,
    Force = 3,
    Shield = 4,
    Defense = 5,
    WeaponCraft = 6,
    ArmorCraft = 7,
    AmmoCraft = 8,
    Count = 9
};

struct SkillForceMasteryEntry
{
    std::uint16_t id = 0;
    std::uint32_t pt = 0;
    std::uint8_t level = 1;
    bool unlocked = false;
};

struct RpgItem
{
    std::uint16_t serial = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t quantity = 1;
    std::uint32_t maxStack = 99;
    std::uint32_t durability = 100;
    std::uint32_t maxDurability = 100;
    std::uint32_t upgradeBits = 0xFFFFFFFFu;
    std::uint8_t equipSlotHint = 0xFFu; // 0..7 for equippable gear, 0xFF otherwise
    bool isConsumable = false;
    bool isOre = false;
    bool locked = false;

    [[nodiscard]] bool IsEmpty() const noexcept { return serial == 0 && itemIndex == 0; }
};

struct RpgQuestEntry
{
    std::uint8_t slotIndex = 0;
    std::uint8_t questType = 0;
    std::uint16_t questIndex = 0;
    std::array<std::uint16_t, 3> counts{};
    std::uint32_t elapsedSec = 0;
    bool completed = false;
};

struct MarketListing
{
    std::uint32_t listingId = 0;
    RpgItem item{};
    std::uint64_t priceDalant = 0;
    bool sold = false;
    std::string sellerName;
    std::uint8_t category = 0;
    std::uint8_t minLevel = 1;
    std::uint8_t grade = 0;
    std::uint32_t remainingSec = 86400;
    bool cancelled = false;
};

struct UtsSearchFilter
{
    std::optional<std::uint8_t> category;
    std::string nameQuery;
    std::uint8_t minLevel = 1;
    std::uint8_t maxLevel = 99;
    std::uint64_t maxPriceDalant = 0; // 0 = no limit
};

struct TrunkLogEntry
{
    std::uint8_t actionCode = 0; // 1=DepositItem, 2=WithdrawItem, 3=DepositMoney, 4=WithdrawMoney, 5=ExtendPage
    std::uint8_t tableCode = 0xFFu;
    std::uint16_t itemIndex = 0;
    std::uint64_t amount = 0;
    std::uint8_t pageIndex = 0;
    std::string summary;
};

struct CraftIngredient
{
    std::uint8_t bagSlot = 0;
    std::uint32_t quantity = 1;
};

struct TradeSessionState
{
    bool active = false;
    std::uint32_t peerSerial = 0;
    bool selfLocked = false;
    bool peerLocked = false;
    std::vector<std::uint8_t> selfBagSlots;
    std::uint64_t selfDalant = 0;
    std::vector<RpgItem> peerItems;
    std::uint64_t peerDalant = 0;
    bool pendingIncomingRequest = false;
    std::uint16_t requesterIndex = 0;
    std::string requesterName;
    bool selfConfirmed = false;
    bool peerConfirmed = false;
    std::uint64_t selfGold = 0;
    std::uint64_t peerGold = 0;
    std::uint8_t lastErrorCode = 0;
};

// Manages 5-bag inventory, equipment, trunk/bank, NPC shop, upgrade/combine, ore cutting, quests, P2P trade, and UTS.
class RpgSystems
{
public:
    RpgSystems();

    [[nodiscard]] static std::uint32_t PackUpgradeBits(std::uint8_t sockets,
                                                       const std::array<std::uint8_t, 7>& talics) noexcept;
    [[nodiscard]] static std::uint8_t UnpackSocketCount(std::uint32_t upgradeBits) noexcept;
    [[nodiscard]] static std::uint8_t UnpackTalicAt(std::uint32_t upgradeBits, std::uint8_t socketIdx) noexcept;
    [[nodiscard]] static std::uint8_t UnpackUpgradeLevel(std::uint32_t upgradeBits) noexcept;
    [[nodiscard]] static std::uint8_t ComputeMasteryLevel(MasterySlot slot, std::uint32_t pt,
                                                          bool bellatoOrCoraSpecial = true) noexcept;
    [[nodiscard]] static std::uint8_t ComputeSkillOrForceLevel(std::uint32_t pt) noexcept;

    void ApplyBaseDownload(const net::BaseDownloadState& base);
    void ApplyInvenDownload(const net::InvenDownloadEvent& ev);
    void ApplyQuestDownload(const net::QuestDownloadEvent& ev);

    void SetBalances(std::uint64_t dalant, std::uint64_t gold) noexcept;
    [[nodiscard]] std::uint64_t Dalant() const noexcept { return dalant_; }
    [[nodiscard]] std::uint64_t Gold() const noexcept { return gold_; }
    [[nodiscard]] std::uint64_t TrunkDalant() const noexcept { return trunkDalant_; }
    [[nodiscard]] std::uint64_t TrunkGold() const noexcept { return trunkGold_; }
    [[nodiscard]] bool HasTrunkPassword() const noexcept { return !trunkPassword_.empty(); }
    [[nodiscard]] bool IsTrunkUnlocked() const noexcept { return trunkUnlocked_; }
    [[nodiscard]] std::uint8_t TrunkUnlockedPages() const noexcept { return trunkOpenPages_; }
    [[nodiscard]] const std::vector<TrunkLogEntry>& TrunkLogs() const noexcept { return trunkLogs_; }
    [[nodiscard]] std::uint8_t UtsTaxRatePercent() const noexcept { return utsTaxRatePercent_; }
    [[nodiscard]] std::uint64_t UtsTaxCollected() const noexcept { return utsTaxCollected_; }
    [[nodiscard]] std::uint8_t LastCraftErrorCode() const noexcept { return lastCraftErrCode_; }

    [[nodiscard]] std::optional<std::uint8_t> FindFirstFreeBagSlot() const noexcept;
    [[nodiscard]] std::uint32_t OccupiedBagSlots() const noexcept;
    [[nodiscard]] const RpgItem& BagSlot(std::uint8_t slot) const noexcept { return inventory_[slot]; }
    [[nodiscard]] const RpgItem& EquipSlot(std::uint8_t slot) const noexcept { return equipment_[slot]; }
    [[nodiscard]] const RpgItem& TrunkSlot(std::uint8_t slot) const noexcept { return trunk_[slot]; }
    [[nodiscard]] const std::vector<RpgQuestEntry>& Quests() const noexcept { return quests_; }
    [[nodiscard]] const TradeSessionState& Trade() const noexcept { return trade_; }
    [[nodiscard]] const std::vector<MarketListing>& VendingListings() const noexcept { return vending_; }
    [[nodiscard]] const std::vector<MarketListing>& UtsListings() const noexcept { return uts_; }

    bool AddItemToBag(RpgItem item);
    bool MoveItem(std::uint8_t srcSlot, std::uint8_t dstSlot);
    bool SplitStack(std::uint8_t srcSlot, std::uint8_t dstSlot, std::uint32_t splitCount);
    bool DropItem(std::uint8_t slot);
    void SetItemLocked(std::uint8_t storageType, std::uint8_t slotIndex, bool locked) noexcept;
    bool EquipItem(std::uint8_t bagSlot, std::uint8_t equipSlot);
    bool UnequipItem(std::uint8_t equipSlot, std::uint8_t dstBagSlot);
    bool ReconcileEquipResult(bool isEquip, std::uint8_t equipSlot, std::uint16_t itemSerial);
    bool UseConsumable(std::uint8_t bagSlot);

    bool ShopBuy(std::uint8_t tableCode, std::uint16_t itemIndex, std::uint32_t quantity, std::uint64_t unitPrice);
    bool ShopSell(std::uint8_t bagSlot, std::uint32_t quantity, std::uint64_t unitRefund);
    bool ShopRepair(std::uint8_t equipSlot, std::uint64_t repairCost);
    bool ApplyEquipmentDurability(std::uint8_t equipSlot, std::uint32_t newDurability) noexcept;

    bool TrunkDepositItem(std::uint8_t bagSlot, std::uint8_t trunkSlot);
    bool TrunkWithdrawItem(std::uint8_t trunkSlot, std::uint8_t bagSlot);
    bool TrunkDepositDalant(std::uint64_t amount);
    bool TrunkWithdrawDalant(std::uint64_t amount);
    bool CreateTrunkPassword(std::string_view password);
    bool LoginTrunk(std::string_view password);
    bool ChangeTrunkPassword(std::string_view oldPassword, std::string_view newPassword);
    void LockTrunk() noexcept { trunkUnlocked_ = false; }
    bool ExtendTrunkPages(std::uint8_t newPageCount, std::uint64_t feeDalant = 0);
    bool TrunkDepositGold(std::uint64_t amount);
    bool TrunkWithdrawGold(std::uint64_t amount);
    bool TrunkDepositItemChecked(std::uint8_t bagSlot, std::uint8_t trunkSlot);
    bool TrunkWithdrawItemChecked(std::uint8_t trunkSlot, std::uint8_t bagSlot);
    void ApplyTrunkDownload(std::uint64_t dalant, std::uint64_t gold, std::uint8_t unlockedPages,
                            std::span<const std::pair<std::uint8_t, RpgItem>> items);

    bool UpgradeItem(std::uint8_t itemSlot, std::uint8_t talicSlot, std::uint8_t talicCode, bool succeed);
    bool CombineItems(std::uint8_t slotA, std::uint8_t slotB, std::uint16_t resultItemIndex);
    bool ProcessOre(std::uint8_t oreSlot, std::uint16_t outputGemIndex, std::uint32_t outputCount,
                    std::uint64_t feeDalant);
    bool ProcessOreWithTable(std::uint8_t oreSlot, std::uint8_t outputTableCode, std::uint16_t outputGemIndex,
                             std::uint32_t outputCount, std::uint64_t feeDalant);
    bool CraftItem(const std::vector<CraftIngredient>& ingredients, std::uint8_t outTableCode,
                   std::uint16_t outItemIndex, std::uint32_t outQuantity, std::uint64_t feeDalant, bool succeed);
    bool MixTalicOrCombine(std::uint8_t primaryBagSlot, std::uint8_t catalystBagSlot,
                           const std::vector<std::uint8_t>& extraBagSlots, std::uint8_t outTableCode,
                           std::uint16_t outItemIndex, std::uint32_t outUpgradeBits, std::uint64_t feeDalant,
                           bool succeed);

    bool AddOrUpdateQuest(const RpgQuestEntry& q);
    bool UpdateQuestProgress(std::uint16_t questIndex, std::uint8_t objectiveIdx, std::uint16_t delta);
    void ReconcileQuestProgress(std::uint8_t questSlot, std::uint32_t questCode, std::uint8_t progressCount,
                                bool completed);
    bool CompleteQuest(std::uint16_t questIndex, std::uint64_t rewardDalant, const RpgItem* rewardItem = nullptr);

    bool BeginTrade(std::uint32_t peerSerial);
    void RecordIncomingTradeRequest(std::uint16_t peerIndex, std::uint32_t peerSerial, std::string_view peerName);
    bool AcceptIncomingTrade(bool accept);
    bool AddSelfTradeItem(std::uint8_t bagSlot);
    bool RemoveSelfTradeItem(std::uint8_t bagSlot);
    bool SetSelfTradeDalant(std::uint64_t amount);
    bool SetSelfTradeGold(std::uint64_t amount);
    void SetPeerTradeOffer(std::vector<RpgItem> items, std::uint64_t dalant, bool locked);
    void SetPeerTradeGold(std::uint64_t gold) noexcept;
    void LockSelfTrade() noexcept { trade_.selfLocked = true; }
    void ConfirmSelfTrade() noexcept;
    void SetPeerTradeConfirmed(bool confirmed) noexcept;
    bool ConfirmTrade();
    bool ConfirmTradeExtended();
    void AbortTradeWithError(std::uint8_t errCode) noexcept;
    void CancelTrade() noexcept { trade_ = {}; }

    bool ListVendingItem(std::uint8_t bagSlot, std::uint64_t priceDalant);
    bool BuyFromVending(std::uint32_t listingId);
    bool ListUtsItem(std::uint8_t bagSlot, std::uint64_t priceDalant);
    bool RegisterUtsListing(std::uint8_t bagSlot, std::uint64_t priceDalant, std::string_view sellerName,
                            std::uint8_t category = 0, std::uint8_t minLevel = 1, std::uint8_t grade = 0);
    void SetUtsTaxRate(std::uint8_t taxPercent) noexcept;
    bool CancelUtsListing(std::uint32_t listingId);
    [[nodiscard]] std::vector<MarketListing> QueryUtsListings(const UtsSearchFilter& filter) const;
    bool BuyUtsItem(std::uint32_t listingId);
    bool BuyUtsListingWithTax(std::uint32_t listingId);

    void ApplyTrunkEvent(const net::TrunkEvent& ev);
    void ApplyTradeP2pEvent(const net::TradeP2pEvent& ev);
    void ApplyUtsEvent(const net::UtsEvent& ev);
    void ApplyItemCraftEvent(const net::ItemCraftEvent& ev);

    // Skill / Force PT & Mastery progression (CAvatar sub_41AD70 / sub_41BBB0 / sub_41C090)
    void SetBellatoOrCoraSpecial(bool enabled) noexcept { bellatoOrCoraSpecial_ = enabled; }
    void SetMasteryPt(MasterySlot slot, std::uint32_t pt) noexcept;
    void AddMasteryPt(MasterySlot slot, std::uint32_t delta) noexcept;
    [[nodiscard]] std::uint32_t MasteryPt(MasterySlot slot) const noexcept;
    [[nodiscard]] std::uint8_t MasteryLevel(MasterySlot slot) const noexcept;

    void SetSkillPt(std::uint8_t skillSlot, std::uint32_t pt, bool unlocked = true) noexcept;
    void AddSkillPt(std::uint8_t skillSlot, std::uint32_t delta) noexcept;
    [[nodiscard]] SkillForceMasteryEntry SkillProgress(std::uint8_t skillSlot) const noexcept;

    void SetForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t pt, bool unlocked = true) noexcept;
    void AddForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t delta) noexcept;
    [[nodiscard]] SkillForceMasteryEntry ForceMasteryProgress(std::uint8_t forceMasteryIdx) const noexcept;

    [[nodiscard]] bool MeetsEquipRequirements(std::uint8_t playerLevel, std::uint8_t reqLevel,
                                              MasterySlot reqMastery = MasterySlot::Count,
                                              std::uint8_t reqMasteryLevel = 0) const noexcept;

private:
    std::uint16_t AllocateSerial() noexcept { return nextSerial_++; }

    std::array<RpgItem, kInventorySlots> inventory_{};
    std::array<RpgItem, kEquipSlots> equipment_{};
    std::array<RpgItem, kTrunkSlots> trunk_{};
    std::vector<RpgQuestEntry> quests_;
    std::vector<MarketListing> vending_;
    std::vector<MarketListing> uts_;
    TradeSessionState trade_{};

    std::uint64_t dalant_ = 0;
    std::uint64_t gold_ = 0;
    std::uint64_t trunkDalant_ = 0;
    std::uint64_t trunkGold_ = 0;
    std::string trunkPassword_;
    bool trunkUnlocked_ = false;
    std::uint8_t trunkOpenPages_ = 1;
    std::vector<TrunkLogEntry> trunkLogs_;
    std::uint8_t utsTaxRatePercent_ = 5;
    std::uint64_t utsTaxCollected_ = 0;
    std::uint8_t lastCraftErrCode_ = 0;
    std::uint16_t nextSerial_ = 100;
    std::uint32_t nextListingId_ = 1;

    bool bellatoOrCoraSpecial_ = true;
    std::array<std::uint32_t, static_cast<std::size_t>(MasterySlot::Count)> masteryPts_{};
    std::array<std::uint8_t, static_cast<std::size_t>(MasterySlot::Count)> masteryLevels_{1, 1, 1, 1, 1, 1, 1, 1, 1};
    std::array<SkillForceMasteryEntry, kSkillSlotCount> skillPts_{};
    std::array<SkillForceMasteryEntry, kForceMasteryCount> forceMasteryPts_{};
};
} // namespace synaptix::world
