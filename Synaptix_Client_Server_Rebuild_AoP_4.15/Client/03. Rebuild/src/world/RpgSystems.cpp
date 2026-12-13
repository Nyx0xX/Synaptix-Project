#include "world/RpgSystems.h"

#include <algorithm>
#include <cmath>

namespace synaptix::world
{
RpgSystems::RpgSystems() = default;

std::uint32_t RpgSystems::PackUpgradeBits(std::uint8_t sockets, const std::array<std::uint8_t, 7>& talics) noexcept
{
    if (sockets == 0)
    {
        return 0xFFFFFFFFu;
    }
    const std::uint8_t clampedSockets = std::min<std::uint8_t>(sockets, 7);
    std::uint32_t bits = static_cast<std::uint32_t>(clampedSockets) << 28;
    for (std::uint8_t i = 0; i < 7; ++i)
    {
        const std::uint8_t nibble = (i < clampedSockets) ? (talics[i] & 0x0Fu) : 0x0Fu;
        bits |= static_cast<std::uint32_t>(nibble) << (4u * i);
    }
    return bits;
}

std::uint8_t RpgSystems::UnpackSocketCount(std::uint32_t upgradeBits) noexcept
{
    if (upgradeBits == 0xFFFFFFFFu)
    {
        return 0;
    }
    return std::min<std::uint8_t>(static_cast<std::uint8_t>((upgradeBits >> 28) & 0x0Fu), 7);
}

std::uint8_t RpgSystems::UnpackTalicAt(std::uint32_t upgradeBits, std::uint8_t socketIdx) noexcept
{
    if (socketIdx >= UnpackSocketCount(upgradeBits))
    {
        return 0x0Fu;
    }
    return static_cast<std::uint8_t>((upgradeBits >> (4u * socketIdx)) & 0x0Fu);
}

std::uint8_t RpgSystems::UnpackUpgradeLevel(std::uint32_t upgradeBits) noexcept
{
    const std::uint8_t sockets = UnpackSocketCount(upgradeBits);
    std::uint8_t filled = 0;
    for (std::uint8_t i = 0; i < sockets; ++i)
    {
        if (UnpackTalicAt(upgradeBits, i) != 0x0Fu)
        {
            ++filled;
        }
    }
    return filled;
}

std::uint8_t RpgSystems::ComputeMasteryLevel(MasterySlot slot, std::uint32_t pt, bool bellatoOrCoraSpecial) noexcept
{
    const auto idx = static_cast<std::uint8_t>(slot);
    if (idx >= static_cast<std::uint8_t>(MasterySlot::Count))
    {
        return 1;
    }
    double lv = 1.0;
    const double dpt = static_cast<double>(pt);
    if (slot == MasterySlot::Special && bellatoOrCoraSpecial)
    {
        lv = std::sqrt(dpt / 15000.0) + 1.0;
    }
    else if (slot == MasterySlot::Shield)
    {
        const double root = std::sqrt(dpt + 1.0);
        lv = std::sqrt(root + (dpt + 1.0) / 100.0);
    }
    else if (slot == MasterySlot::WeaponCraft || slot == MasterySlot::ArmorCraft)
    {
        lv = std::sqrt((dpt / 1.1) * 3.0 + 1.0);
    }
    else if (slot == MasterySlot::AmmoCraft)
    {
        lv = std::sqrt((dpt / 10.0) * 3.0 + 1.0);
    }
    else
    {
        const double root = std::sqrt(dpt + 1.0);
        lv = std::sqrt(root + (dpt + 1.0) / 1000.0);
    }
    const int clamped = std::clamp(static_cast<int>(lv), 1, 99);
    return static_cast<std::uint8_t>(clamped);
}

std::uint8_t RpgSystems::ComputeSkillOrForceLevel(std::uint32_t pt) noexcept
{
    // Native Skill/Force GM rank thresholds (Lv 1..7)
    if (pt >= 100000u) return 7;
    if (pt >= 50000u) return 6;
    if (pt >= 20000u) return 5;
    if (pt >= 8000u) return 4;
    if (pt >= 3000u) return 3;
    if (pt >= 800u) return 2;
    return 1;
}

void RpgSystems::ApplyBaseDownload(const net::BaseDownloadState&)
{
}

void RpgSystems::ApplyInvenDownload(const net::InvenDownloadEvent& ev)
{
    inventory_.fill(RpgItem{});
    for (const net::InvenItemData& src : ev.items)
    {
        if (src.slotIndex < kInventorySlots)
        {
            RpgItem item;
            item.serial = AllocateSerial();
            item.tableCode = src.tableCode;
            item.itemIndex = src.itemIndex;
            item.quantity = std::max<std::uint32_t>(1, src.dur);
            item.durability = src.dur;
            item.upgradeBits = src.upgradeBits;
            inventory_[src.slotIndex] = item;
        }
    }
}

void RpgSystems::ApplyQuestDownload(const net::QuestDownloadEvent& ev)
{
    quests_.clear();
    for (const net::QuestSlotData& q : ev.quests)
    {
        quests_.push_back(RpgQuestEntry{q.slotIndex, q.questType, q.questIndex, q.counts, q.elapsedSec, false});
    }
}

void RpgSystems::SetBalances(std::uint64_t dalant, std::uint64_t gold) noexcept
{
    dalant_ = dalant;
    gold_ = gold;
}

std::optional<std::uint8_t> RpgSystems::FindFirstFreeBagSlot() const noexcept
{
    for (std::uint8_t i = 0; i < kInventorySlots; ++i)
    {
        if (inventory_[i].IsEmpty())
        {
            return i;
        }
    }
    return std::nullopt;
}

std::uint32_t RpgSystems::OccupiedBagSlots() const noexcept
{
    std::uint32_t count = 0;
    for (const RpgItem& item : inventory_)
    {
        if (!item.IsEmpty())
        {
            ++count;
        }
    }
    return count;
}

bool RpgSystems::AddItemToBag(RpgItem item)
{
    if ((item.itemIndex == 0 && item.serial == 0) || item.quantity == 0)
    {
        return false;
    }
    if (item.serial == 0)
    {
        item.serial = AllocateSerial();
    }
    for (RpgItem& slot : inventory_)
    {
        if (!slot.IsEmpty() && slot.tableCode == item.tableCode && slot.itemIndex == item.itemIndex &&
            slot.maxStack > 1 && slot.quantity + item.quantity <= slot.maxStack)
        {
            slot.quantity += item.quantity;
            return true;
        }
    }
    const auto freeSlot = FindFirstFreeBagSlot();
    if (!freeSlot.has_value())
    {
        return false;
    }
    inventory_[*freeSlot] = item;
    return true;
}

bool RpgSystems::MoveItem(std::uint8_t srcSlot, std::uint8_t dstSlot)
{
    if (srcSlot >= kInventorySlots || dstSlot >= kInventorySlots || srcSlot == dstSlot ||
        inventory_[srcSlot].IsEmpty())
    {
        return false;
    }
    RpgItem& src = inventory_[srcSlot];
    RpgItem& dst = inventory_[dstSlot];
    if (!dst.IsEmpty() && dst.tableCode == src.tableCode && dst.itemIndex == src.itemIndex && dst.maxStack > 1 &&
        dst.quantity + src.quantity <= dst.maxStack)
    {
        dst.quantity += src.quantity;
        src = RpgItem{};
        return true;
    }
    std::swap(src, dst);
    return true;
}

bool RpgSystems::SplitStack(std::uint8_t srcSlot, std::uint8_t dstSlot, std::uint32_t splitCount)
{
    if (srcSlot >= kInventorySlots || dstSlot >= kInventorySlots || srcSlot == dstSlot || splitCount == 0)
    {
        return false;
    }
    RpgItem& src = inventory_[srcSlot];
    RpgItem& dst = inventory_[dstSlot];
    if (src.IsEmpty() || !dst.IsEmpty() || src.quantity <= splitCount)
    {
        return false;
    }
    src.quantity -= splitCount;
    dst = src;
    dst.serial = AllocateSerial();
    dst.quantity = splitCount;
    return true;
}

bool RpgSystems::DropItem(std::uint8_t slot)
{
    if (slot >= kInventorySlots || inventory_[slot].IsEmpty() || inventory_[slot].locked)
    {
        return false;
    }
    inventory_[slot] = RpgItem{};
    return true;
}

void RpgSystems::SetItemLocked(std::uint8_t storageType, std::uint8_t slotIndex, bool locked) noexcept
{
    if (storageType == 0 && slotIndex < kInventorySlots)
    {
        inventory_[slotIndex].locked = locked;
    }
    else if (storageType == 1 && slotIndex < kEquipSlots)
    {
        equipment_[slotIndex].locked = locked;
    }
}

bool RpgSystems::EquipItem(std::uint8_t bagSlot, std::uint8_t equipSlot)
{
    if (bagSlot >= kInventorySlots || equipSlot >= kEquipSlots || inventory_[bagSlot].IsEmpty())
    {
        return false;
    }
    RpgItem& src = inventory_[bagSlot];
    if (src.equipSlotHint != 0xFFu && src.equipSlotHint != equipSlot)
    {
        return false;
    }
    std::swap(src, equipment_[equipSlot]);
    return true;
}

bool RpgSystems::UnequipItem(std::uint8_t equipSlot, std::uint8_t dstBagSlot)
{
    if (equipSlot >= kEquipSlots || equipment_[equipSlot].IsEmpty() || dstBagSlot >= kInventorySlots ||
        !inventory_[dstBagSlot].IsEmpty())
    {
        return false;
    }
    inventory_[dstBagSlot] = equipment_[equipSlot];
    equipment_[equipSlot] = RpgItem{};
    return true;
}

bool RpgSystems::ReconcileEquipResult(bool isEquip, std::uint8_t equipSlot, std::uint16_t itemSerial)
{
    if (isEquip)
    {
        if (equipSlot >= kEquipSlots)
        {
            return false;
        }
        if (itemSerial != 0 && equipment_[equipSlot].serial == itemSerial)
        {
            return true;
        }
        for (std::uint8_t i = 0; i < kInventorySlots; ++i)
        {
            if (!inventory_[i].IsEmpty() && inventory_[i].serial == itemSerial)
            {
                std::swap(inventory_[i], equipment_[equipSlot]);
                return true;
            }
        }
        return false;
    }

    if (equipSlot < kEquipSlots && !equipment_[equipSlot].IsEmpty() &&
        (itemSerial == 0 || equipment_[equipSlot].serial == itemSerial))
    {
        const auto freeSlot = FindFirstFreeBagSlot();
        return freeSlot.has_value() ? UnequipItem(equipSlot, *freeSlot) : false;
    }
    for (std::uint8_t e = 0; e < kEquipSlots; ++e)
    {
        if (itemSerial != 0 && !equipment_[e].IsEmpty() && equipment_[e].serial == itemSerial)
        {
            const auto freeSlot = FindFirstFreeBagSlot();
            return freeSlot.has_value() ? UnequipItem(e, *freeSlot) : false;
        }
    }
    if (itemSerial != 0)
    {
        for (const RpgItem& bag : inventory_)
        {
            if (!bag.IsEmpty() && bag.serial == itemSerial)
            {
                return true;
            }
        }
    }
    return false;
}

bool RpgSystems::UseConsumable(std::uint8_t bagSlot)
{
    if (bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() || !inventory_[bagSlot].isConsumable)
    {
        return false;
    }
    if (inventory_[bagSlot].quantity > 1)
    {
        --inventory_[bagSlot].quantity;
    }
    else
    {
        inventory_[bagSlot] = RpgItem{};
    }
    return true;
}

bool RpgSystems::ShopBuy(std::uint8_t tableCode, std::uint16_t itemIndex, std::uint32_t quantity,
                         std::uint64_t unitPrice)
{
    if (quantity == 0 || itemIndex == 0)
    {
        return false;
    }
    const std::uint64_t totalCost = unitPrice * static_cast<std::uint64_t>(quantity);
    if (dalant_ < totalCost)
    {
        return false;
    }
    RpgItem bought;
    bought.serial = AllocateSerial();
    bought.tableCode = tableCode;
    bought.itemIndex = itemIndex;
    bought.quantity = quantity;
    if (!AddItemToBag(bought))
    {
        return false;
    }
    dalant_ -= totalCost;
    return true;
}

bool RpgSystems::ShopSell(std::uint8_t bagSlot, std::uint32_t quantity, std::uint64_t unitRefund)
{
    if (bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() || inventory_[bagSlot].locked || quantity == 0 ||
        inventory_[bagSlot].quantity < quantity)
    {
        return false;
    }
    if (inventory_[bagSlot].quantity == quantity)
    {
        inventory_[bagSlot] = RpgItem{};
    }
    else
    {
        inventory_[bagSlot].quantity -= quantity;
    }
    dalant_ += unitRefund * static_cast<std::uint64_t>(quantity);
    return true;
}

bool RpgSystems::ShopRepair(std::uint8_t equipSlot, std::uint64_t repairCost)
{
    if (equipSlot >= kEquipSlots || equipment_[equipSlot].IsEmpty() || dalant_ < repairCost)
    {
        return false;
    }
    dalant_ -= repairCost;
    equipment_[equipSlot].durability = equipment_[equipSlot].maxDurability;
    return true;
}

bool RpgSystems::TrunkDepositItem(std::uint8_t bagSlot, std::uint8_t trunkSlot)
{
    if (bagSlot >= kInventorySlots || trunkSlot >= kTrunkSlots || inventory_[bagSlot].IsEmpty() ||
        !trunk_[trunkSlot].IsEmpty())
    {
        return false;
    }
    trunk_[trunkSlot] = inventory_[bagSlot];
    inventory_[bagSlot] = RpgItem{};
    return true;
}

bool RpgSystems::TrunkWithdrawItem(std::uint8_t trunkSlot, std::uint8_t bagSlot)
{
    if (trunkSlot >= kTrunkSlots || bagSlot >= kInventorySlots || trunk_[trunkSlot].IsEmpty() ||
        !inventory_[bagSlot].IsEmpty())
    {
        return false;
    }
    inventory_[bagSlot] = trunk_[trunkSlot];
    trunk_[trunkSlot] = RpgItem{};
    return true;
}

bool RpgSystems::TrunkDepositDalant(std::uint64_t amount)
{
    if (amount == 0 || dalant_ < amount)
    {
        return false;
    }
    dalant_ -= amount;
    trunkDalant_ += amount;
    return true;
}

bool RpgSystems::TrunkWithdrawDalant(std::uint64_t amount)
{
    if (amount == 0 || trunkDalant_ < amount)
    {
        return false;
    }
    trunkDalant_ -= amount;
    dalant_ += amount;
    return true;
}

bool RpgSystems::UpgradeItem(std::uint8_t itemSlot, std::uint8_t talicSlot, std::uint8_t talicCode, bool succeed)
{
    if (itemSlot >= kInventorySlots || talicSlot >= kInventorySlots || itemSlot == talicSlot ||
        inventory_[itemSlot].IsEmpty() || inventory_[talicSlot].IsEmpty() || talicCode > 13)
    {
        return false;
    }
    RpgItem& gear = inventory_[itemSlot];
    const std::uint8_t sockets = UnpackSocketCount(gear.upgradeBits);
    const std::uint8_t filled = UnpackUpgradeLevel(gear.upgradeBits);
    if (sockets == 0 || filled >= sockets)
    {
        return false;
    }
    if (inventory_[talicSlot].quantity > 1)
    {
        --inventory_[talicSlot].quantity;
    }
    else
    {
        inventory_[talicSlot] = RpgItem{};
    }
    if (succeed)
    {
        std::array<std::uint8_t, 7> talics{};
        for (std::uint8_t i = 0; i < sockets; ++i)
        {
            talics[i] = (i == filled) ? talicCode : UnpackTalicAt(gear.upgradeBits, i);
        }
        gear.upgradeBits = PackUpgradeBits(sockets, talics);
    }
    return true;
}

bool RpgSystems::CombineItems(std::uint8_t slotA, std::uint8_t slotB, std::uint16_t resultItemIndex)
{
    if (slotA >= kInventorySlots || slotB >= kInventorySlots || slotA == slotB || inventory_[slotA].IsEmpty() ||
        inventory_[slotB].IsEmpty() || resultItemIndex == 0)
    {
        return false;
    }
    inventory_[slotA] = RpgItem{};
    inventory_[slotB] = RpgItem{};
    RpgItem combined;
    combined.serial = AllocateSerial();
    combined.itemIndex = resultItemIndex;
    combined.quantity = 1;
    inventory_[slotA] = combined;
    return true;
}

bool RpgSystems::ProcessOre(std::uint8_t oreSlot, std::uint16_t outputGemIndex, std::uint32_t outputCount,
                            std::uint64_t feeDalant)
{
    if (oreSlot >= kInventorySlots || inventory_[oreSlot].IsEmpty() || !inventory_[oreSlot].isOre ||
        dalant_ < feeDalant || outputGemIndex == 0 || outputCount == 0)
    {
        return false;
    }
    dalant_ -= feeDalant;
    inventory_[oreSlot] = RpgItem{};
    RpgItem gem;
    gem.serial = AllocateSerial();
    gem.itemIndex = outputGemIndex;
    gem.quantity = outputCount;
    return AddItemToBag(gem);
}

bool RpgSystems::AddOrUpdateQuest(const RpgQuestEntry& q)
{
    for (RpgQuestEntry& existing : quests_)
    {
        if (existing.questIndex == q.questIndex)
        {
            existing = q;
            return true;
        }
    }
    quests_.push_back(q);
    return true;
}

bool RpgSystems::UpdateQuestProgress(std::uint16_t questIndex, std::uint8_t objectiveIdx, std::uint16_t delta)
{
    if (objectiveIdx >= 3)
    {
        return false;
    }
    for (RpgQuestEntry& q : quests_)
    {
        if (q.questIndex == questIndex)
        {
            q.counts[objectiveIdx] = static_cast<std::uint16_t>(q.counts[objectiveIdx] + delta);
            return true;
        }
    }
    return false;
}

void RpgSystems::ReconcileQuestProgress(std::uint8_t questSlot, std::uint32_t questCode, std::uint8_t progressCount,
                                        bool completed)
{
    const std::uint16_t questIndex = static_cast<std::uint16_t>(questCode);
    for (RpgQuestEntry& q : quests_)
    {
        if (q.questIndex == questIndex || (questCode == 0 && q.slotIndex == questSlot))
        {
            q.slotIndex = questSlot;
            if (!completed || progressCount > 0u)
            {
                q.counts[0] = progressCount;
            }
            q.completed = completed;
            return;
        }
    }
    RpgQuestEntry entry{};
    entry.slotIndex = questSlot;
    entry.questIndex = questIndex;
    entry.counts[0] = progressCount;
    entry.completed = completed;
    quests_.push_back(entry);
}

bool RpgSystems::CompleteQuest(std::uint16_t questIndex, std::uint64_t rewardDalant, const RpgItem* rewardItem)
{
    for (RpgQuestEntry& q : quests_)
    {
        if (q.questIndex == questIndex && !q.completed)
        {
            if (rewardItem != nullptr && !AddItemToBag(*rewardItem))
            {
                return false;
            }
            q.completed = true;
            dalant_ += rewardDalant;
            return true;
        }
    }
    return false;
}

bool RpgSystems::BeginTrade(std::uint32_t peerSerial)
{
    if (trade_.active || peerSerial == 0)
    {
        return false;
    }
    trade_ = TradeSessionState{};
    trade_.active = true;
    trade_.peerSerial = peerSerial;
    return true;
}

bool RpgSystems::AddSelfTradeItem(std::uint8_t bagSlot)
{
    if (!trade_.active || trade_.selfLocked || bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() ||
        inventory_[bagSlot].locked)
    {
        return false;
    }
    if (std::find(trade_.selfBagSlots.begin(), trade_.selfBagSlots.end(), bagSlot) != trade_.selfBagSlots.end())
    {
        return false;
    }
    trade_.selfBagSlots.push_back(bagSlot);
    return true;
}

bool RpgSystems::SetSelfTradeDalant(std::uint64_t amount)
{
    if (!trade_.active || trade_.selfLocked || dalant_ < amount)
    {
        return false;
    }
    trade_.selfDalant = amount;
    return true;
}

void RpgSystems::SetPeerTradeOffer(std::vector<RpgItem> items, std::uint64_t dalant, bool locked)
{
    if (!trade_.active)
    {
        return;
    }
    trade_.peerItems = std::move(items);
    trade_.peerDalant = dalant;
    trade_.peerLocked = locked;
}

bool RpgSystems::ConfirmTrade()
{
    if (!trade_.active || !trade_.selfLocked || !trade_.peerLocked || dalant_ < trade_.selfDalant)
    {
        return false;
    }
    // Check free capacity before mutating anything so trade is atomic.
    const std::uint32_t freeAfterGive =
        (kInventorySlots - OccupiedBagSlots()) + static_cast<std::uint32_t>(trade_.selfBagSlots.size());
    if (freeAfterGive < trade_.peerItems.size())
    {
        return false;
    }
    for (const std::uint8_t slot : trade_.selfBagSlots)
    {
        inventory_[slot] = RpgItem{};
    }
    dalant_ = dalant_ - trade_.selfDalant + trade_.peerDalant;
    for (const RpgItem& peerItem : trade_.peerItems)
    {
        (void)AddItemToBag(peerItem);
    }
    trade_ = {};
    return true;
}

bool RpgSystems::ListVendingItem(std::uint8_t bagSlot, std::uint64_t priceDalant)
{
    if (bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() || priceDalant == 0)
    {
        return false;
    }
    vending_.push_back(MarketListing{nextListingId_++, inventory_[bagSlot], priceDalant, false});
    inventory_[bagSlot] = RpgItem{};
    return true;
}

bool RpgSystems::BuyFromVending(std::uint32_t listingId)
{
    for (MarketListing& l : vending_)
    {
        if (l.listingId == listingId && !l.sold && dalant_ >= l.priceDalant)
        {
            if (!AddItemToBag(l.item))
            {
                return false;
            }
            dalant_ -= l.priceDalant;
            l.sold = true;
            return true;
        }
    }
    return false;
}

bool RpgSystems::ListUtsItem(std::uint8_t bagSlot, std::uint64_t priceDalant)
{
    if (bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() || priceDalant == 0)
    {
        return false;
    }
    uts_.push_back(MarketListing{nextListingId_++, inventory_[bagSlot], priceDalant, false});
    inventory_[bagSlot] = RpgItem{};
    return true;
}

bool RpgSystems::BuyUtsItem(std::uint32_t listingId)
{
    for (MarketListing& l : uts_)
    {
        if (l.listingId == listingId && !l.sold && dalant_ >= l.priceDalant)
        {
            if (!AddItemToBag(l.item))
            {
                return false;
            }
            dalant_ -= l.priceDalant;
            l.sold = true;
            return true;
        }
    }
    return false;
}

void RpgSystems::SetMasteryPt(MasterySlot slot, std::uint32_t pt) noexcept
{
    const auto idx = static_cast<std::size_t>(slot);
    if (idx >= static_cast<std::size_t>(MasterySlot::Count))
    {
        return;
    }
    masteryPts_[idx] = pt;
    masteryLevels_[idx] = ComputeMasteryLevel(slot, pt, bellatoOrCoraSpecial_);
}

void RpgSystems::AddMasteryPt(MasterySlot slot, std::uint32_t delta) noexcept
{
    const auto idx = static_cast<std::size_t>(slot);
    if (idx >= static_cast<std::size_t>(MasterySlot::Count))
    {
        return;
    }
    masteryPts_[idx] += delta;
    masteryLevels_[idx] = ComputeMasteryLevel(slot, masteryPts_[idx], bellatoOrCoraSpecial_);
}

std::uint32_t RpgSystems::MasteryPt(MasterySlot slot) const noexcept
{
    const auto idx = static_cast<std::size_t>(slot);
    return (idx < static_cast<std::size_t>(MasterySlot::Count)) ? masteryPts_[idx] : 0u;
}

std::uint8_t RpgSystems::MasteryLevel(MasterySlot slot) const noexcept
{
    const auto idx = static_cast<std::size_t>(slot);
    return (idx < static_cast<std::size_t>(MasterySlot::Count)) ? masteryLevels_[idx] : 1u;
}

void RpgSystems::SetSkillPt(std::uint8_t skillSlot, std::uint32_t pt, bool unlocked) noexcept
{
    if (skillSlot >= kSkillSlotCount)
    {
        return;
    }
    skillPts_[skillSlot].id = skillSlot;
    skillPts_[skillSlot].pt = pt;
    skillPts_[skillSlot].level = ComputeSkillOrForceLevel(pt);
    skillPts_[skillSlot].unlocked = unlocked;
}

void RpgSystems::AddSkillPt(std::uint8_t skillSlot, std::uint32_t delta) noexcept
{
    if (skillSlot >= kSkillSlotCount)
    {
        return;
    }
    skillPts_[skillSlot].id = skillSlot;
    skillPts_[skillSlot].pt += delta;
    skillPts_[skillSlot].level = ComputeSkillOrForceLevel(skillPts_[skillSlot].pt);
    skillPts_[skillSlot].unlocked = true;
}

SkillForceMasteryEntry RpgSystems::SkillProgress(std::uint8_t skillSlot) const noexcept
{
    return (skillSlot < kSkillSlotCount) ? skillPts_[skillSlot] : SkillForceMasteryEntry{};
}

void RpgSystems::SetForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t pt, bool unlocked) noexcept
{
    if (forceMasteryIdx >= kForceMasteryCount)
    {
        return;
    }
    forceMasteryPts_[forceMasteryIdx].id = forceMasteryIdx;
    forceMasteryPts_[forceMasteryIdx].pt = pt;
    forceMasteryPts_[forceMasteryIdx].level = ComputeSkillOrForceLevel(pt);
    forceMasteryPts_[forceMasteryIdx].unlocked = unlocked;
    std::uint64_t totalForcePt = 0;
    for (const SkillForceMasteryEntry& e : forceMasteryPts_)
    {
        totalForcePt += e.pt;
    }
    const std::uint32_t clampedForcePt =
        static_cast<std::uint32_t>(std::min<std::uint64_t>(totalForcePt, 0xFFFFFFFFull));
    SetMasteryPt(MasterySlot::Force, clampedForcePt);
}

void RpgSystems::AddForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t delta) noexcept
{
    if (forceMasteryIdx >= kForceMasteryCount)
    {
        return;
    }
    SetForceMasteryPt(forceMasteryIdx, forceMasteryPts_[forceMasteryIdx].pt + delta, true);
}

SkillForceMasteryEntry RpgSystems::ForceMasteryProgress(std::uint8_t forceMasteryIdx) const noexcept
{
    return (forceMasteryIdx < kForceMasteryCount) ? forceMasteryPts_[forceMasteryIdx] : SkillForceMasteryEntry{};
}

bool RpgSystems::MeetsEquipRequirements(std::uint8_t playerLevel, std::uint8_t reqLevel, MasterySlot reqMastery,
                                          std::uint8_t reqMasteryLevel) const noexcept
{
    if (playerLevel < reqLevel)
    {
        return false;
    }
    if (reqMastery != MasterySlot::Count && reqMasteryLevel > 0)
    {
        return MasteryLevel(reqMastery) >= reqMasteryLevel;
    }
    return true;
}
} // namespace synaptix::world
