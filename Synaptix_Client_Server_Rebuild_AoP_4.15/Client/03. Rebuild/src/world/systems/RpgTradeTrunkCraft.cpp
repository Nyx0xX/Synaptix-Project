#include "world/RpgSystems.h"

#include <algorithm>

namespace synaptix::world
{
bool RpgSystems::CreateTrunkPassword(std::string_view password)
{
    if (password.empty() || password.size() > 12 || !trunkPassword_.empty())
    {
        return false;
    }
    trunkPassword_.assign(password);
    trunkUnlocked_ = true;
    return true;
}

bool RpgSystems::LoginTrunk(std::string_view password)
{
    if (trunkPassword_.empty() || password != trunkPassword_)
    {
        return false;
    }
    trunkUnlocked_ = true;
    return true;
}

bool RpgSystems::ChangeTrunkPassword(std::string_view oldPassword, std::string_view newPassword)
{
    if (trunkPassword_.empty() || oldPassword != trunkPassword_ || newPassword.empty() || newPassword.size() > 12)
    {
        return false;
    }
    trunkPassword_.assign(newPassword);
    return true;
}

bool RpgSystems::ExtendTrunkPages(std::uint8_t newPageCount, std::uint64_t feeDalant)
{
    if (newPageCount <= trunkOpenPages_ || newPageCount > kTrunkMaxPages || dalant_ < feeDalant)
    {
        return false;
    }
    dalant_ -= feeDalant;
    trunkOpenPages_ = newPageCount;
    trunkLogs_.push_back(TrunkLogEntry{5u, 0xFFu, 0u, feeDalant, newPageCount, "Extend trunk pages"});
    return true;
}

bool RpgSystems::TrunkDepositGold(std::uint64_t amount)
{
    if (!trunkUnlocked_ || amount == 0 || gold_ < amount)
    {
        return false;
    }
    gold_ -= amount;
    trunkGold_ += amount;
    trunkLogs_.push_back(TrunkLogEntry{3u, 0xFFu, 0u, amount, 0u, "Deposit Gold"});
    return true;
}

bool RpgSystems::TrunkWithdrawGold(std::uint64_t amount)
{
    if (!trunkUnlocked_ || amount == 0 || trunkGold_ < amount)
    {
        return false;
    }
    trunkGold_ -= amount;
    gold_ += amount;
    trunkLogs_.push_back(TrunkLogEntry{4u, 0xFFu, 0u, amount, 0u, "Withdraw Gold"});
    return true;
}

bool RpgSystems::TrunkDepositItemChecked(std::uint8_t bagSlot, std::uint8_t trunkSlot)
{
    if (!trunkUnlocked_ || trunkSlot >= static_cast<std::uint8_t>(trunkOpenPages_ * kTrunkSlotsPerPage))
    {
        return false;
    }
    if (!TrunkDepositItem(bagSlot, trunkSlot))
    {
        return false;
    }
    const RpgItem& stored = trunk_[trunkSlot];
    const auto page = static_cast<std::uint8_t>(trunkSlot / kTrunkSlotsPerPage);
    trunkLogs_.push_back(TrunkLogEntry{1u, stored.tableCode, stored.itemIndex, stored.quantity, page, "Deposit item"});
    return true;
}

bool RpgSystems::TrunkWithdrawItemChecked(std::uint8_t trunkSlot, std::uint8_t bagSlot)
{
    if (!trunkUnlocked_ || trunkSlot >= static_cast<std::uint8_t>(trunkOpenPages_ * kTrunkSlotsPerPage))
    {
        return false;
    }
    const RpgItem moved = trunk_[trunkSlot];
    if (!TrunkWithdrawItem(trunkSlot, bagSlot))
    {
        return false;
    }
    const auto page = static_cast<std::uint8_t>(trunkSlot / kTrunkSlotsPerPage);
    trunkLogs_.push_back(TrunkLogEntry{2u, moved.tableCode, moved.itemIndex, moved.quantity, page, "Withdraw item"});
    return true;
}

void RpgSystems::ApplyTrunkDownload(std::uint64_t dalant, std::uint64_t gold, std::uint8_t unlockedPages,
                                    std::span<const std::pair<std::uint8_t, RpgItem>> items)
{
    trunkDalant_ = dalant;
    trunkGold_ = gold;
    trunkOpenPages_ = std::clamp<std::uint8_t>(unlockedPages, 1u, kTrunkMaxPages);
    trunkUnlocked_ = true;
    trunk_.fill(RpgItem{});
    for (const auto& [slot, item] : items)
    {
        if (slot < kTrunkSlots)
        {
            trunk_[slot] = item;
        }
    }
}

bool RpgSystems::ProcessOreWithTable(std::uint8_t oreSlot, std::uint8_t outputTableCode, std::uint16_t outputGemIndex,
                                     std::uint32_t outputCount, std::uint64_t feeDalant)
{
    if (oreSlot >= kInventorySlots || inventory_[oreSlot].IsEmpty() || !inventory_[oreSlot].isOre ||
        dalant_ < feeDalant || outputGemIndex == 0 || outputCount == 0)
    {
        return false;
    }
    dalant_ -= feeDalant;
    if (inventory_[oreSlot].quantity > 1u)
    {
        --inventory_[oreSlot].quantity;
    }
    else
    {
        inventory_[oreSlot] = RpgItem{};
    }
    RpgItem gem;
    gem.serial = AllocateSerial();
    gem.tableCode = outputTableCode;
    gem.itemIndex = outputGemIndex;
    gem.quantity = outputCount;
    return AddItemToBag(gem);
}

bool RpgSystems::CraftItem(const std::vector<CraftIngredient>& ingredients, std::uint8_t outTableCode,
                           std::uint16_t outItemIndex, std::uint32_t outQuantity, std::uint64_t feeDalant,
                           bool succeed)
{
    if (ingredients.empty() || dalant_ < feeDalant || outItemIndex == 0 || outQuantity == 0)
    {
        return false;
    }
    for (const CraftIngredient& ing : ingredients)
    {
        if (ing.bagSlot >= kInventorySlots || inventory_[ing.bagSlot].IsEmpty() || ing.quantity == 0 ||
            inventory_[ing.bagSlot].quantity < ing.quantity)
        {
            return false;
        }
    }
    dalant_ -= feeDalant;
    for (const CraftIngredient& ing : ingredients)
    {
        RpgItem& slotItem = inventory_[ing.bagSlot];
        if (slotItem.quantity > ing.quantity)
        {
            slotItem.quantity -= ing.quantity;
        }
        else
        {
            slotItem = RpgItem{};
        }
    }
    if (!succeed)
    {
        return true;
    }
    RpgItem crafted;
    crafted.serial = AllocateSerial();
    crafted.tableCode = outTableCode;
    crafted.itemIndex = outItemIndex;
    crafted.quantity = outQuantity;
    return AddItemToBag(crafted);
}

bool RpgSystems::MixTalicOrCombine(std::uint8_t primaryBagSlot, std::uint8_t catalystBagSlot,
                                   const std::vector<std::uint8_t>& extraBagSlots, std::uint8_t outTableCode,
                                   std::uint16_t outItemIndex, std::uint32_t outUpgradeBits, std::uint64_t feeDalant,
                                   bool succeed)
{
    if (primaryBagSlot >= kInventorySlots || catalystBagSlot >= kInventorySlots || primaryBagSlot == catalystBagSlot ||
        inventory_[primaryBagSlot].IsEmpty() || inventory_[catalystBagSlot].IsEmpty() || dalant_ < feeDalant)
    {
        return false;
    }
    for (const std::uint8_t extraSlot : extraBagSlots)
    {
        if (extraSlot >= kInventorySlots || extraSlot == primaryBagSlot || extraSlot == catalystBagSlot ||
            inventory_[extraSlot].IsEmpty())
        {
            return false;
        }
    }
    dalant_ -= feeDalant;
    auto consumeOne = [this](std::uint8_t slot)
    {
        if (inventory_[slot].quantity > 1u)
        {
            --inventory_[slot].quantity;
        }
        else
        {
            inventory_[slot] = RpgItem{};
        }
    };
    consumeOne(catalystBagSlot);
    for (const std::uint8_t extraSlot : extraBagSlots)
    {
        consumeOne(extraSlot);
    }
    if (!succeed)
    {
        return true;
    }
    consumeOne(primaryBagSlot);
    RpgItem result;
    result.serial = AllocateSerial();
    result.tableCode = outTableCode;
    result.itemIndex = outItemIndex;
    result.upgradeBits = outUpgradeBits;
    result.quantity = 1;
    return AddItemToBag(result);
}

void RpgSystems::RecordIncomingTradeRequest(std::uint16_t peerIndex, std::uint32_t peerSerial,
                                            std::string_view peerName)
{
    if (trade_.active || peerSerial == 0)
    {
        return;
    }
    trade_ = TradeSessionState{};
    trade_.pendingIncomingRequest = true;
    trade_.requesterIndex = peerIndex;
    trade_.peerSerial = peerSerial;
    trade_.requesterName.assign(peerName);
}

bool RpgSystems::AcceptIncomingTrade(bool accept)
{
    if (!trade_.pendingIncomingRequest || trade_.peerSerial == 0)
    {
        return false;
    }
    trade_.pendingIncomingRequest = false;
    if (!accept)
    {
        trade_ = {};
        return true;
    }
    trade_.active = true;
    return true;
}

bool RpgSystems::RemoveSelfTradeItem(std::uint8_t bagSlot)
{
    if (!trade_.active || trade_.selfLocked)
    {
        return false;
    }
    const auto it = std::find(trade_.selfBagSlots.begin(), trade_.selfBagSlots.end(), bagSlot);
    if (it == trade_.selfBagSlots.end())
    {
        return false;
    }
    trade_.selfBagSlots.erase(it);
    return true;
}

bool RpgSystems::SetSelfTradeGold(std::uint64_t amount)
{
    if (!trade_.active || trade_.selfLocked || gold_ < amount)
    {
        return false;
    }
    trade_.selfGold = amount;
    return true;
}

void RpgSystems::SetPeerTradeGold(std::uint64_t gold) noexcept
{
    if (trade_.active)
    {
        trade_.peerGold = gold;
    }
}

void RpgSystems::ConfirmSelfTrade() noexcept
{
    if (trade_.active && trade_.selfLocked)
    {
        trade_.selfConfirmed = true;
    }
}

void RpgSystems::SetPeerTradeConfirmed(bool confirmed) noexcept
{
    if (trade_.active)
    {
        trade_.peerConfirmed = confirmed;
    }
}

bool RpgSystems::ConfirmTradeExtended()
{
    if (!trade_.active || !trade_.selfLocked || !trade_.peerLocked || !trade_.selfConfirmed ||
        !trade_.peerConfirmed || dalant_ < trade_.selfDalant || gold_ < trade_.selfGold)
    {
        return false;
    }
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
    gold_ = gold_ - trade_.selfGold + trade_.peerGold;
    for (const RpgItem& peerItem : trade_.peerItems)
    {
        (void)AddItemToBag(peerItem);
    }
    trade_ = {};
    return true;
}

void RpgSystems::AbortTradeWithError(std::uint8_t errCode) noexcept
{
    trade_ = TradeSessionState{};
    trade_.lastErrorCode = errCode;
}

bool RpgSystems::RegisterUtsListing(std::uint8_t bagSlot, std::uint64_t priceDalant, std::string_view sellerName,
                                      std::uint8_t category, std::uint8_t minLevel, std::uint8_t grade)
{
    if (bagSlot >= kInventorySlots || inventory_[bagSlot].IsEmpty() || priceDalant == 0)
    {
        return false;
    }
    MarketListing listing{};
    listing.listingId = nextListingId_++;
    listing.item = inventory_[bagSlot];
    listing.priceDalant = priceDalant;
    listing.sellerName.assign(sellerName);
    listing.category = category;
    listing.minLevel = minLevel;
    listing.grade = grade;
    uts_.push_back(std::move(listing));
    inventory_[bagSlot] = RpgItem{};
    return true;
}

void RpgSystems::SetUtsTaxRate(std::uint8_t taxPercent) noexcept
{
    utsTaxRatePercent_ = std::min<std::uint8_t>(taxPercent, static_cast<std::uint8_t>(30u));
}

bool RpgSystems::CancelUtsListing(std::uint32_t listingId)
{
    for (MarketListing& l : uts_)
    {
        if (l.listingId == listingId && !l.sold && !l.cancelled)
        {
            if (!AddItemToBag(l.item))
            {
                return false;
            }
            l.cancelled = true;
            return true;
        }
    }
    return false;
}

std::vector<MarketListing> RpgSystems::QueryUtsListings(const UtsSearchFilter& filter) const
{
    std::vector<MarketListing> results;
    for (const MarketListing& l : uts_)
    {
        if (l.sold || l.cancelled)
        {
            continue;
        }
        if (filter.category.has_value() && l.category != *filter.category)
        {
            continue;
        }
        if (l.minLevel < filter.minLevel || l.minLevel > filter.maxLevel)
        {
            continue;
        }
        if (filter.maxPriceDalant > 0 && l.priceDalant > filter.maxPriceDalant)
        {
            continue;
        }
        if (!filter.nameQuery.empty() && l.sellerName.find(filter.nameQuery) == std::string::npos)
        {
            continue;
        }
        results.push_back(l);
    }
    return results;
}

bool RpgSystems::BuyUtsListingWithTax(std::uint32_t listingId)
{
    for (MarketListing& l : uts_)
    {
        if (l.listingId == listingId && !l.sold && !l.cancelled)
        {
            const std::uint64_t tax = (l.priceDalant * static_cast<std::uint64_t>(utsTaxRatePercent_)) / 100ull;
            const std::uint64_t totalCost = l.priceDalant + tax;
            if (dalant_ < totalCost || !AddItemToBag(l.item))
            {
                return false;
            }
            dalant_ -= totalCost;
            utsTaxCollected_ += tax;
            l.sold = true;
            return true;
        }
    }
    return false;
}

void RpgSystems::ApplyTrunkEvent(const net::TrunkEvent& ev)
{
    using Action = net::TrunkEvent::Action;
    switch (ev.action)
    {
    case Action::CreatePasswordResult:
        if (ev.errCode == 0u)
        {
            trunkUnlocked_ = true;
        }
        break;
    case Action::OpenContents:
        if (ev.errCode == 0u)
        {
            const std::uint8_t pages =
                std::clamp<std::uint8_t>(static_cast<std::uint8_t>(ev.stdPages + ev.extPages), 1u, kTrunkMaxPages);
            std::vector<std::pair<std::uint8_t, RpgItem>> entries;
            std::uint8_t nextSlot = 0;
            const auto appendItems = [&](const std::vector<net::TrunkItemEntry>& src) {
                for (const net::TrunkItemEntry& e : src)
                {
                    if (nextSlot >= kTrunkSlots)
                    {
                        break;
                    }
                    RpgItem item;
                    item.serial = e.serial;
                    item.tableCode = e.tableCode;
                    item.itemIndex = e.itemIndex;
                    item.quantity = std::max<std::uint32_t>(1u, e.durOrQty);
                    item.durability = e.durOrQty;
                    item.maxDurability = e.maxDur;
                    item.upgradeBits = e.lvBit;
                    entries.emplace_back(nextSlot++, item);
                }
            };
            appendItems(ev.stdItems);
            appendItems(ev.extItems);
            ApplyTrunkDownload(static_cast<std::uint64_t>(ev.bankDalant), static_cast<std::uint64_t>(ev.bankGold),
                               pages, entries);
        }
        break;
    case Action::ExtendStdResult:
    case Action::ExtendExtResult:
        if (ev.errCode == 0u)
        {
            dalant_ = ev.newDalant;
            gold_ = ev.newGold;
            if (ev.stdPages + ev.extPages > 0u)
            {
                trunkOpenPages_ = std::clamp<std::uint8_t>(static_cast<std::uint8_t>(ev.stdPages + ev.extPages), 1u,
                                                           kTrunkMaxPages);
            }
        }
        break;
    case Action::MoneyIoResult:
        if (ev.errCode == 0u)
        {
            dalant_ = ev.newDalant;
            gold_ = ev.newGold;
            trunkDalant_ = static_cast<std::uint64_t>(ev.bankDalant);
            trunkGold_ = static_cast<std::uint64_t>(ev.bankGold);
        }
        break;
    case Action::CloseResult:
        if (ev.errCode == 0u)
        {
            LockTrunk();
        }
        break;
    case Action::ChangePasswordResult:
    case Action::MergeResult:
    case Action::SplitResult:
    case Action::MoveResult:
    case Action::HintIndexResult:
    case Action::RecoverPasswordResult:
        break;
    }
}

void RpgSystems::ApplyTradeP2pEvent(const net::TradeP2pEvent& ev)
{
    using Action = net::TradeP2pEvent::Action;
    switch (ev.action)
    {
    case Action::IncomingRequest:
        RecordIncomingTradeRequest(ev.askerIndex, ev.askerSerial, {});
        break;
    case Action::AnswerResult:
        if (!ev.success || ev.errCode != 0u)
        {
            AbortTradeWithError(ev.errCode);
        }
        break;
    case Action::SessionStarted:
        (void)BeginTrade(ev.answerSerial != 0u ? ev.answerSerial : ev.askerSerial);
        break;
    case Action::CancelResult:
    case Action::PeerCanceled:
        CancelTrade();
        break;
    case Action::Aborted:
        AbortTradeWithError(ev.errCode);
        break;
    case Action::LockResult:
        if (ev.errCode == 0u)
        {
            LockSelfTrade();
        }
        else
        {
            trade_.lastErrorCode = ev.errCode;
        }
        break;
    case Action::PeerLocked:
        trade_.peerLocked = true;
        break;
    case Action::PeerAddedItem:
    {
        RpgItem item;
        item.serial = AllocateSerial();
        item.tableCode = ev.tableCode;
        item.itemIndex = ev.itemIndex;
        item.quantity = std::max<std::uint32_t>(1u, static_cast<std::uint32_t>(ev.quantity));
        item.durability = ev.durOrQty;
        item.maxDurability = ev.maxDur;
        item.upgradeBits = ev.lvBit;
        if (ev.slot < trade_.peerItems.size())
        {
            trade_.peerItems[ev.slot] = item;
        }
        else
        {
            trade_.peerItems.push_back(item);
        }
        break;
    }
    case Action::PeerDeletedItem:
        if (ev.slot < trade_.peerItems.size())
        {
            trade_.peerItems.erase(trade_.peerItems.begin() + static_cast<std::ptrdiff_t>(ev.slot));
        }
        break;
    case Action::SetMoneyResult:
        if (ev.errCode == 0u)
        {
            if (ev.currency == 0u)
            {
                trade_.selfDalant = ev.amount;
            }
            else
            {
                trade_.selfGold = ev.amount;
            }
        }
        else
        {
            trade_.lastErrorCode = ev.errCode;
        }
        break;
    case Action::PeerSetMoney:
        if (ev.currency == 0u)
        {
            trade_.peerDalant = ev.amount;
        }
        else
        {
            trade_.peerGold = ev.amount;
        }
        break;
    case Action::OkResult:
        if (ev.errCode == 0u)
        {
            ConfirmSelfTrade();
        }
        else
        {
            trade_.lastErrorCode = ev.errCode;
        }
        break;
    case Action::PeerPressedOk:
        SetPeerTradeConfirmed(true);
        break;
    case Action::Completed:
        if (ev.errCode == 0u)
        {
            if (!ConfirmTradeExtended())
            {
                for (const RpgItem& item : trade_.peerItems)
                {
                    (void)AddItemToBag(item);
                }
                trade_ = {};
            }
            dalant_ = ev.newDalant;
            gold_ = ev.newGold;
        }
        else
        {
            AbortTradeWithError(ev.errCode);
        }
        break;
    case Action::AskResult:
    case Action::AddItemResult:
    case Action::DelItemResult:
        if (ev.errCode != 0u)
        {
            trade_.lastErrorCode = ev.errCode;
        }
        break;
    }
}

void RpgSystems::ApplyUtsEvent(const net::UtsEvent& ev)
{
    using Action = net::UtsEvent::Action;
    switch (ev.action)
    {
    case Action::TaxRateInfo:
    case Action::TaxSync:
        SetUtsTaxRate(ev.taxRate);
        break;
    case Action::SearchResult:
        uts_.clear();
        for (const net::UtsSearchEntry& s : ev.searchResults)
        {
            MarketListing listing;
            listing.listingId = s.registSerial;
            listing.item.itemIndex = s.itemIndex;
            listing.item.quantity = std::max<std::uint32_t>(1u, s.durOrQty);
            listing.item.durability = s.durOrQty;
            listing.item.maxDurability = s.maxDur;
            listing.item.upgradeBits = s.lvBit;
            listing.priceDalant = s.price;
            listing.category = ev.div;
            uts_.push_back(std::move(listing));
        }
        break;
    case Action::RegisteredList:
        uts_.clear();
        for (const net::UtsShelfEntry& e : ev.shelfEntries)
        {
            MarketListing listing;
            listing.listingId = e.registSerial;
            listing.item.serial = e.itemSerial;
            listing.priceDalant = e.price;
            listing.remainingSec = e.leftTime;
            uts_.push_back(std::move(listing));
        }
        break;
    case Action::RegisterSuccess:
    {
        MarketListing listing;
        listing.listingId = ev.registSerial != 0u ? ev.registSerial : nextListingId_++;
        listing.item.serial = ev.itemSerial;
        listing.priceDalant = ev.price;
        uts_.push_back(std::move(listing));
        utsTaxCollected_ += ev.taxOrFee;
        break;
    }
    case Action::BuyResult:
        if (ev.errCode == 0u)
        {
            dalant_ = ev.newDalant;
            for (const net::UtsBuyResultEntry& b : ev.buyResults)
            {
                if (b.itemErr == 0u)
                {
                    RpgItem item;
                    item.serial = b.newItemSerial;
                    item.tableCode = b.tableCode;
                    item.itemIndex = b.itemIndex;
                    item.quantity = std::max<std::uint32_t>(1u, b.durOrQty);
                    item.durability = b.durOrQty;
                    item.maxDurability = b.maxDur;
                    item.upgradeBits = b.lvBit;
                    (void)AddItemToBag(item);
                }
            }
        }
        break;
    case Action::CancelResult:
        if (ev.errCode == 0u)
        {
            (void)CancelUtsListing(ev.registSerial);
        }
        break;
    case Action::ItemSold:
        for (MarketListing& l : uts_)
        {
            if (l.listingId == ev.registSerial)
            {
                l.sold = true;
                break;
            }
        }
        if (ev.newDalant > 0u)
        {
            dalant_ = ev.newDalant;
        }
        break;
    case Action::ChangePriceResult:
        if (ev.errCode == 0u)
        {
            for (MarketListing& l : uts_)
            {
                if (l.listingId == ev.registSerial)
                {
                    l.priceDalant = ev.price;
                    break;
                }
            }
        }
        break;
    case Action::StateNotice:
    case Action::SoldSummary:
    case Action::ShelfAdd:
    case Action::RegisterFailure:
    case Action::ReRegisterAck:
    case Action::ReRegisterBatchResult:
    case Action::ExpiredReturn:
    case Action::ShelfStatusNotice:
        break;
    }
}

void RpgSystems::ApplyItemCraftEvent(const net::ItemCraftEvent& ev)
{
    lastCraftErrCode_ = ev.errCode;
    using Action = net::ItemCraftEvent::Action;
    switch (ev.action)
    {
    case Action::ServerAddItem:
    {
        RpgItem item;
        item.serial = static_cast<std::uint16_t>(ev.itemSerial & 0xFFFFu);
        item.tableCode = ev.storageOrTable;
        item.itemIndex = ev.itemIndex;
        item.quantity = std::max<std::uint32_t>(1u, ev.durOrQty);
        item.durability = ev.durOrQty;
        item.upgradeBits = ev.lvBit;
        (void)AddItemToBag(item);
        break;
    }
    case Action::ServerDelItem:
    {
        const auto targetSerial = static_cast<std::uint16_t>(ev.itemSerial & 0xFFFFu);
        for (RpgItem& slot : inventory_)
        {
            if (slot.serial == targetSerial)
            {
                slot = RpgItem{};
                break;
            }
        }
        break;
    }
    case Action::TalicUpgradeResult:
    case Action::TalicDowngradeResult:
        if (ev.errCode == 0u)
        {
            const auto targetSerial = static_cast<std::uint16_t>(ev.itemSerial & 0xFFFFu);
            for (RpgItem& slot : inventory_)
            {
                if (slot.serial == targetSerial)
                {
                    slot.upgradeBits = ev.lvBit;
                    break;
                }
            }
        }
        break;
    case Action::MakeResult:
    case Action::OpenBoxResult:
    case Action::HeroCombineResult:
    case Action::TimedBoxResult:
        if (ev.errCode == 0u && ev.itemIndex != 0u)
        {
            RpgItem item;
            item.serial = ev.itemSerial != 0u ? static_cast<std::uint16_t>(ev.itemSerial & 0xFFFFu) : AllocateSerial();
            item.tableCode = ev.storageOrTable;
            item.itemIndex = ev.itemIndex;
            item.quantity = std::max<std::uint32_t>(1u, ev.durOrQty);
            item.durability = ev.durOrQty;
            item.upgradeBits = ev.lvBit;
            (void)AddItemToBag(item);
        }
        break;
    case Action::HeroCombineChoices:
    case Action::LinkerResult:
    case Action::RadarResult:
    case Action::NpcLinkerResult:
    case Action::MixResult:
    case Action::CashBuffApplied:
    case Action::TimedMode:
        break;
    }
}

bool RpgSystems::ApplyEquipmentDurability(std::uint8_t equipSlot, std::uint32_t newDurability) noexcept
{
    if (equipSlot >= kEquipSlots || equipment_[equipSlot].IsEmpty())
    {
        return false;
    }
    equipment_[equipSlot].durability = std::min(newDurability, equipment_[equipSlot].maxDurability);
    return true;
}
} // namespace synaptix::world
