#include "world/WorldWave11Items.h"

#include <algorithm>
#include <cctype>

namespace synaptix::world
{
namespace
{
// byte_A9D24C[16] (.c:36801)
constexpr std::array<std::uint8_t, 16> kEquipSlotRequiredTable{
    5u, 1u, 2u, 6u, 4u, 8u, 7u, 3u, 9u, 9u, 10u, 10u, 11u, 11u, 11u, 0xFFu};

// byte_A9D298[7] (.c:36822)
constexpr std::array<std::uint8_t, 7> kCachedEquipSlotMap{10u, 11u, 8u, 9u, 12u, 13u, 14u};

// dword_BAB458[3] (.c:112678)
constexpr std::array<std::int32_t, 3> kRaceCodeResolveMap{0, 1, 3};

[[nodiscard]] bool EqualsCaseInsensitive(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb))
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string_view ResolveRaceTagName(std::int32_t raceId) noexcept
{
    switch (raceId)
    {
    case 0:
        return "Bellato";
    case 1:
        return "Cora";
    case 3:
        return "Accretia";
    default:
        return "Common";
    }
}

[[nodiscard]] std::uint32_t SelectPickupSfx(const CItemData& item) noexcept
{
    // sub_4777B0 (.c:196807): weapon/shield/ammo -> 0x42A81, others -> 0x42A70
    if (item.tableCode == 6u || item.tableCode == 7u || item.tableCode == 15u || item.IsEquippableTable())
    {
        return 0x42A81u;
    }
    return 0x42A70u;
}
} // namespace

// ---------------------------------------------------------------------------
// CEquipBoard
// ---------------------------------------------------------------------------
EquipCheckResult CEquipBoard::CheckEquipEligibility(const CItemData& item, std::uint8_t equipSlot,
                                                    const EquipPlayerContext& player) const noexcept
{
    // sub_00472090 (.c:193496)
    EquipCheckResult out{};
    if (equipSlot >= kTotalEquipSlots)
    {
        return out;
    }
    if (kEquipSlotRequiredTable[equipSlot] != item.tableCode)
    {
        return out;
    }
    if (!item.IsEquippableTable() && (item.tableCode < 9u || item.tableCode > 11u))
    {
        return out;
    }

    // sub_41C090 (.c:146658) level/stat/race/mastery/expert checks
    if (!player.isGmBypass)
    {
        const std::uint8_t raceBit = static_cast<std::uint8_t>(1u << (player.raceCode % 8u));
        if ((item.raceAllowedMask & raceBit) == 0u)
        {
            return out;
        }

        const std::int32_t effectiveMinLevel =
            static_cast<std::int32_t>(player.level) +
            (item.IsEquippableTable() ? static_cast<std::int32_t>(player.levelEquipBonus) : 0);
        if (effectiveMinLevel < static_cast<std::int32_t>(item.equipLevelMin))
        {
            return out;
        }

        const std::int32_t effectiveMaxLevel =
            static_cast<std::int32_t>(player.level) -
            (item.IsEquippableTable() ? static_cast<std::int32_t>(player.levelEquipBonus) : 0);
        if (item.equipLevelMax != 0xFFu && item.equipLevelMax != 0u &&
            effectiveMaxLevel > static_cast<std::int32_t>(item.equipLevelMax))
        {
            return out;
        }

        if (item.tableCode >= 1u && item.tableCode <= 8u)
        {
            for (std::size_t i = 0; i < 2; ++i)
            {
                const std::uint8_t mSlot = item.masterySlots[i];
                const std::uint8_t mReq = item.masteryLevelsReq[i];
                if (mSlot < 9u && mReq != 0xFFu)
                {
                    const std::uint8_t curMastery = std::min(player.masteries[mSlot], player.masteryCaps[mSlot]);
                    if (curMastery < mReq)
                    {
                        return out;
                    }
                }
            }
        }

        if (item.tableCode == 6u && ((item.modelCode & 0xFF00u) >> 8) == 7u && !player.dualWieldUnlocked)
        {
            return out;
        }

        if (item.IsEquippableTable() && static_cast<std::int32_t>(player.expertGrade) < item.expertGradeRequired)
        {
            return out;
        }
    }

    // sub_41D660 (.c:147517) & sub_00472090 (.c:193522): 2H/staff vs shield conflicts
    const CBoardObject& weaponObj = slots[3]; // slot 3 = table 6 (weapon)
    const CBoardObject& shieldObj = slots[6]; // slot 6 = table 7 (shield)

    if (item.tableCode == 6u)
    {
        const std::int8_t handGroup = item.GetAttackHandGroup();
        if ((handGroup == 3 || handGroup == 4) && !shieldObj.IsEmpty())
        {
            out.errorStringId = player.tradeOpen ? 0x15Cu : 0xA5u;
            return out;
        }
    }
    else if (item.tableCode == 7u)
    {
        if (!weaponObj.IsEmpty())
        {
            const std::int8_t wHand = weaponObj.item.GetAttackHandGroup();
            if (wHand == 3 || wHand == 4)
            {
                out.errorStringId = player.tradeOpen ? 0x15Du : 0xA6u;
                return out;
            }
        }
        if (player.hasShieldIncompatibleBuff)
        {
            return out;
        }
    }

    // sub_4BCA90 (.c:236010): trade-lock guard
    if (item.isTradeLocked)
    {
        out.errorStringId = 0x75Cu;
        return out;
    }

    out.eligible = true;
    return out;
}

void CEquipBoard::RefreshEquipSlotIdCache() noexcept
{
    // sub_00470DB0 (.c:192742)
    for (std::size_t i = 0; i < kCachedEquipSlotCount; ++i)
    {
        const std::uint8_t slotIdx = kCachedEquipSlotMap[i];
        if (slotIdx < kTotalEquipSlots && !slots[slotIdx].IsEmpty())
        {
            cachedSlotSerials[i] = static_cast<std::int32_t>(slots[slotIdx].serial);
        }
        else
        {
            cachedSlotSerials[i] = -1;
        }
    }
}

std::uint32_t CEquipBoard::CountMatchingItems(const CItemData& target) const noexcept
{
    // sub_00477820 (.c:196815)
    std::uint32_t total = 0;
    for (const CBoardObject& slotObj : slots)
    {
        if (!slotObj.IsEmpty() && slotObj.item.IsSameItemKind(target))
        {
            total += slotObj.item.quantity;
        }
    }
    return total;
}

float CEquipBoard::GetMaxType11EffectCap(const CItemData& refItem, std::size_t effectIdx) const noexcept
{
    // sub_00477930 (.c:196850)
    if (effectIdx >= refItem.type11Effects.size())
    {
        return 0.0f;
    }
    float bestCap = refItem.type11Effects[effectIdx].maxCap;
    for (const CBoardObject& slotObj : slots)
    {
        if (!slotObj.IsEmpty() && slotObj.item.tableCode == 0x11u &&
            slotObj.item.type11GroupId == refItem.type11GroupId &&
            effectIdx < slotObj.item.type11Effects.size())
        {
            const float candidate = slotObj.item.type11Effects[effectIdx].maxCap;
            if (candidate > bestCap)
            {
                bestCap = candidate;
            }
        }
    }
    return bestCap;
}

float CEquipBoard::GetClampedType11GroupBonus(const CItemData& refItem, std::size_t effectIdx) const noexcept
{
    // sub_00477AA0 (.c:196894)
    std::vector<const CItemData*> seenKinds;
    float totalBonus = 0.0f;
    for (const CBoardObject& slotObj : slots)
    {
        if (slotObj.IsEmpty() || slotObj.item.tableCode != 0x11u)
        {
            continue;
        }
        const bool alreadySeen = std::any_of(seenKinds.begin(), seenKinds.end(), [&](const CItemData* prev) {
            return prev->IsSameItemKind(slotObj.item);
        });
        if (alreadySeen || slotObj.item.type11GroupId != refItem.type11GroupId ||
            effectIdx >= slotObj.item.type11Effects.size())
        {
            continue;
        }
        const std::uint32_t count = CountMatchingItems(slotObj.item);
        float bonus = static_cast<float>(count) * slotObj.item.type11Effects[effectIdx].perItemValue;
        const float maxCap = slotObj.item.type11Effects[effectIdx].maxCap;
        if (bonus > maxCap)
        {
            bonus = maxCap;
        }
        totalBonus += bonus;
        seenKinds.push_back(&slotObj.item);
    }
    return totalBonus;
}

float CEquipBoard::GetTotalType11EffectBonus(std::uint8_t effectType, bool globalSpecialEnabled) const noexcept
{
    // sub_00477D00 (.c:196965)
    std::vector<std::uint32_t> seenGroups;
    float total = 0.0f;
    for (const CBoardObject& slotObj : slots)
    {
        if (slotObj.IsEmpty() || slotObj.item.tableCode != 0x11u)
        {
            continue;
        }
        const bool groupSeen = std::any_of(seenGroups.begin(), seenGroups.end(), [&](std::uint32_t gid) {
            return gid == slotObj.item.type11GroupId;
        });
        if (groupSeen)
        {
            continue;
        }
        if (slotObj.item.isSpecialFlag && !globalSpecialEnabled)
        {
            continue;
        }
        for (std::size_t m = 0; m < slotObj.item.type11Effects.size(); ++m)
        {
            if (slotObj.item.type11Effects[m].effectType == effectType)
            {
                const float groupSum = GetClampedType11GroupBonus(slotObj.item, m);
                const float groupCap = GetMaxType11EffectCap(slotObj.item, m);
                total += std::min(groupSum, groupCap);
                seenGroups.push_back(slotObj.item.type11GroupId);
            }
        }
    }
    return total;
}

bool CEquipBoard::HasMatchingType1CRaceItem(std::int32_t raceQuery, std::uint8_t playerRaceCode) const noexcept
{
    // sub_00478300 (.c:197167)
    std::int32_t resolvedRace = raceQuery;
    if (raceQuery == 10 && playerRaceCode < kRaceCodeResolveMap.size())
    {
        resolvedRace = kRaceCodeResolveMap[playerRaceCode];
    }
    const std::string_view expectedTag = ResolveRaceTagName(resolvedRace);
    for (const CBoardObject& slotObj : slots)
    {
        if (!slotObj.IsEmpty() && slotObj.item.tableCode == 0x1Cu &&
            EqualsCaseInsensitive(slotObj.item.type1CRaceTag, expectedTag))
        {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// CInvenBoard
// ---------------------------------------------------------------------------
CInvenBoard::CInvenBoard() noexcept
{
    cachedBagSerials.fill(-1);
}

void CInvenBoard::RefreshBagIdCache() noexcept
{
    // sub_004738C0 (.c:194344)
    for (std::size_t bag = 0; bag < kBagCount; ++bag)
    {
        for (std::size_t slot = 0; slot < kSlotsPerBag; ++slot)
        {
            const CBoardObject& obj = bags[bag][slot];
            cachedBagSerials[bag * kSlotsPerBag + slot] =
                obj.IsEmpty() ? -1 : static_cast<std::int32_t>(obj.serial);
        }
    }
    cacheStateFlag = 0u;
}

std::optional<std::pair<std::uint8_t, std::uint8_t>> CInvenBoard::FindFirstNonSpecialAmmo(
    bool hasWeaponEquipped) const noexcept
{
    // sub_00478600 (.c:197281)
    if (!hasWeaponEquipped)
    {
        return std::nullopt;
    }
    for (std::size_t bag = 0; bag < kBagCount; ++bag)
    {
        if (!bagUnlocked[bag])
        {
            continue;
        }
        for (std::size_t slot = 0; slot < kSlotsPerBag; ++slot)
        {
            const CBoardObject& obj = bags[bag][slot];
            if (!obj.IsEmpty() && obj.item.tableCode == 15u &&
                (obj.item.ammoSubType < 5u || obj.item.ammoSubType > 10u))
            {
                return std::pair<std::uint8_t, std::uint8_t>{
                    static_cast<std::uint8_t>(bag), static_cast<std::uint8_t>(slot)};
            }
        }
    }
    return std::nullopt;
}

BoardClickOutcome CInvenBoard::QuickUseOrEquip(std::uint8_t bag, std::uint8_t slot, CEquipBoard& equip,
                                               const EquipPlayerContext& player, bool isAvatarBusy) noexcept
{
    // sub_00476ED0 (.c:196492) & sub_477130 (.c:196584)
    BoardClickOutcome out{};
    if (bag >= kBagCount || slot >= kSlotsPerBag)
    {
        return out;
    }
    const CBoardObject& obj = bags[bag][slot];
    if (obj.IsEmpty() || obj.objectType == BoardObjectType::Unit)
    {
        return out;
    }
    if (isAvatarBusy || player.tradeBusy)
    {
        out.errorStringId = player.tradeBusy ? 0x16Du : 0u;
        return out;
    }
    if (!obj.usable)
    {
        return out;
    }

    out.handled = true;
    if (obj.item.tableCode == 0x1Du)
    {
        out.success = true;
        out.sentPacket = true;
        out.packetParamA = static_cast<std::uint16_t>(obj.serial & 0xFFFFu);
        out.packetParamB = 0xFFFFu;
        return out;
    }

    if (player.inCombat && !obj.item.IsEquippableTable())
    {
        out.success = true;
        out.sentPacket = true;
        out.packetParamA = static_cast<std::uint16_t>(obj.item.tableCode);
        out.packetParamB = static_cast<std::uint16_t>(obj.serial & 0xFFFFu);
        return out;
    }

    // Match equip swap or stackable quick-use target
    std::uint16_t swapSerial = 0xFFFFu;
    if (obj.item.stackable)
    {
        for (std::size_t b = 0; b < kBagCount; ++b)
        {
            if (!bagUnlocked[b])
            {
                continue;
            }
            for (std::size_t s = 0; s < kSlotsPerBag; ++s)
            {
                if (b == bag && s == slot)
                {
                    continue;
                }
                const CBoardObject& other = bags[b][s];
                if (!other.IsEmpty() && other.item.IsSameItemKind(obj.item) &&
                    other.item.quantity == obj.item.quantity)
                {
                    swapSerial = static_cast<std::uint16_t>(other.serial & 0xFFFFu);
                    break;
                }
            }
            if (swapSerial != 0xFFFFu)
            {
                break;
            }
        }
    }

    const auto freeSlot = FindFirstFreeSlot();
    if (swapSerial == 0xFFFFu && !freeSlot.has_value())
    {
        out.errorStringId = 0x16Cu;
        return out;
    }

    (void)equip;
    out.success = true;
    out.sentPacket = true;
    out.packetParamA = static_cast<std::uint16_t>(obj.serial & 0xFFFFu);
    out.packetParamB = swapSerial;
    return out;
}

BoardClickOutcome CInvenBoard::PickupAndPlaceFromServer(const CBoardObject& item, std::uint8_t dstBag,
                                                        std::uint8_t dstSlot) noexcept
{
    // sub_004771C0 (.c:196609)
    BoardClickOutcome out{};
    if (item.IsEmpty() || dstBag >= kBagCount || dstSlot >= kSlotsPerBag)
    {
        return out;
    }
    if (!bags[dstBag][dstSlot].IsEmpty())
    {
        out.errorStringId = 0x16Cu;
        return out;
    }
    bags[dstBag][dstSlot] = item;
    out.handled = true;
    out.success = true;
    out.sfxId = SelectPickupSfx(item.item);
    out.infoStringId = 0x16Eu;
    return out;
}

bool CInvenBoard::CanMergeStack(std::uint8_t dstBag, std::uint8_t dstSlot, CBoardObject& srcObj) noexcept
{
    // sub_00479120 (.c:197720)
    if (dstBag >= kBagCount || dstSlot >= kSlotsPerBag || srcObj.IsEmpty())
    {
        return false;
    }
    CBoardObject& dstObj = bags[dstBag][dstSlot];
    if (dstObj.IsEmpty())
    {
        return false;
    }
    if (!dstObj.item.IsSameItemKind(srcObj.item) || !dstObj.item.stackable)
    {
        return false;
    }
    if (dstObj.item.upgradeBits != srcObj.item.upgradeBits)
    {
        return false;
    }
    const std::uint32_t sum = static_cast<std::uint32_t>(dstObj.item.quantity) + srcObj.item.quantity;
    if (sum > 255u)
    {
        return false;
    }
    dstObj.item.quantity = static_cast<std::uint8_t>(sum);
    srcObj.item.quantity = 0u;
    srcObj.objectType = BoardObjectType::None;
    return true;
}

bool CInvenBoard::PlaceObjectInSlot(std::uint8_t bag, std::uint8_t slot, const CBoardObject& obj,
                                    bool isTradeLocked, bool isAuctionLocked) noexcept
{
    // sub_00479200 (.c:197754)
    if (bag >= kBagCount || slot >= kSlotsPerBag || obj.IsEmpty() || !bags[bag][slot].IsEmpty())
    {
        return false;
    }
    CBoardObject placed = obj;
    if (isTradeLocked)
    {
        placed.item.isTradeLocked = true;
    }
    if (isAuctionLocked)
    {
        placed.item.isAuctionLocked = true;
    }
    bags[bag][slot] = placed;
    return true;
}

bool CInvenBoard::CanGrabSlot(std::uint8_t bag, std::uint8_t slot, std::uint8_t activeBoardMode,
                              bool boardLocked) const noexcept
{
    // sub_00479450 (.c:197849)
    if (boardLocked || bag >= kBagCount || slot >= kSlotsPerBag)
    {
        return false;
    }
    if (activeBoardMode == 6u || activeBoardMode == 35u || activeBoardMode == 38u)
    {
        return true;
    }
    if (!bags[bag][slot].IsEmpty())
    {
        if (!cursorItem.has_value() || cursorItem->IsEmpty())
        {
            return false;
        }
        if (!cursorItem->item.stackable || !cursorItem->item.IsSameItemKind(bags[bag][slot].item))
        {
            return false;
        }
    }
    return true;
}

BoardClickOutcome CInvenBoard::ValidateDropTarget(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                  std::uint8_t dstSlot, bool shopOpen) noexcept
{
    // sub_00479550 (.c:197880)
    BoardClickOutcome out{};
    if (!cursorItem.has_value())
    {
        return out;
    }
    if ((dstBoardMode == 6u || dstBoardMode == 35u) && !cursorItem->IsEmpty())
    {
        cursorItem.reset();
        return out;
    }
    if (dstBoardMode == 9u)
    {
        out.routedHandlerMode = 9u;
        return out;
    }
    if (dstBag < kBagCount && dstSlot < kSlotsPerBag && !bags[dstBag][dstSlot].IsEmpty() &&
        bags[dstBag][dstSlot].serial != cursorItem->serial)
    {
        out.errorStringId = 0x170u;
        return out;
    }
    if (shopOpen && dstBoardMode != 0u)
    {
        out.errorStringId = 0x171u;
        return out;
    }
    out.handled = true;
    out.success = true;
    return out;
}

BoardClickOutcome CInvenBoard::ValidateMergeOrSwapTarget(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                         std::uint8_t dstSlot, const EquipPlayerContext& player,
                                                         std::uint32_t activeSkillItemSerial) const noexcept
{
    // sub_004796A0 (.c:197937)
    BoardClickOutcome out{};
    if (dstBag >= kBagCount || dstSlot >= kSlotsPerBag)
    {
        return out;
    }
    if (cursorSrcBoardMode == 5u && dstBoardMode == 15u)
    {
        out.errorStringId = 0x728u;
        return out;
    }
    if (!cursorItem.has_value() || cursorItem->IsEmpty() || bags[dstBag][dstSlot].IsEmpty())
    {
        out.handled = true;
        out.success = true;
        return out;
    }

    const CBoardObject& src = *cursorItem;
    const CBoardObject& dst = bags[dstBag][dstSlot];

    if ((cursorSrcBoardMode == 1u || dstBoardMode == 1u) &&
        (src.item.tableCode == 6u || src.item.tableCode == 7u) && player.inCombat)
    {
        out.errorStringId = 0x15Au;
        return out;
    }
    if (player.isAvatarRestrictState && dst.serial == activeSkillItemSerial &&
        activeSkillItemSerial != kInvalidBoardSerial)
    {
        out.errorStringId = 0x162u;
        return out;
    }
    if (!dst.item.IsSameItemKind(src.item) || dst.item.isTradeLocked || src.item.isTradeLocked ||
        !dst.item.stackable || dst.item.quantity >= kMaxStack)
    {
        return out;
    }

    out.handled = true;
    out.success = true;
    return out;
}

BoardClickOutcome CInvenBoard::RouteEmptySlotClick(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                   std::uint8_t dstSlot) noexcept
{
    // sub_004799E0 (.c:198045)
    BoardClickOutcome out{};
    out.handled = true;
    if (cursorSrcBoardMode == 39u)
    {
        out.success = true;
        out.routedHandlerMode = 39u;
        return out;
    }
    if (!cursorItem.has_value() || cursorItem->IsEmpty())
    {
        return out;
    }
    if (cursorItem->shopSourced)
    {
        out.success = true;
        out.routedHandlerMode = cursorItem->item.tableCode == 0xDu ? 0xDu : 9u;
        return out;
    }
    if (cursorSrcBoardMode == dstBoardMode)
    {
        if (dstBag >= kBagCount || dstSlot >= kSlotsPerBag || !bags[dstBag][dstSlot].IsEmpty())
        {
            return out;
        }
        bags[dstBag][dstSlot] = *cursorItem;
        cursorItem.reset();
        if (cursorSrcBoardMode == 0u)
        {
            out.sfxId = 0x42A70u;
        }
        out.success = true;
        return out;
    }
    if (cursorSrcBoardMode == 5u || cursorSrcBoardMode == 36u || cursorItem->item.tableCode == 0xDu)
    {
        out.success = true;
        out.routedHandlerMode = cursorSrcBoardMode;
        return out;
    }
    return out;
}

BoardClickOutcome CInvenBoard::DispatchSwapOrMerge(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                   std::uint8_t dstSlot) noexcept
{
    // sub_00479B70 (.c:198109)
    BoardClickOutcome out{};
    if (!cursorItem.has_value() || dstBag >= kBagCount || dstSlot >= kSlotsPerBag ||
        bags[dstBag][dstSlot].IsEmpty())
    {
        return out;
    }
    out.handled = true;
    if (cursorItem->serial == bags[dstBag][dstSlot].serial)
    {
        cursorItem.reset();
        out.success = true;
        return out;
    }
    if (!MergeCursorStackCap99(dstBag, dstSlot))
    {
        return out;
    }
    out.success = true;
    if (cursorSrcBoardMode == 5u)
    {
        out.routedHandlerMode = 5u;
    }
    else if (cursorItem.has_value() && cursorItem->item.tableCode == 0xDu)
    {
        out.routedHandlerMode = 0xDu;
    }
    else
    {
        out.routedHandlerMode = dstBoardMode;
    }
    return out;
}

bool CInvenBoard::MergeCursorStackCap99(std::uint8_t dstBag, std::uint8_t dstSlot) noexcept
{
    // sub_00479C40 (.c:198152)
    if (!cursorItem.has_value() || cursorItem->IsEmpty() || dstBag >= kBagCount || dstSlot >= kSlotsPerBag)
    {
        return false;
    }
    CBoardObject& dst = bags[dstBag][dstSlot];
    if (dst.IsEmpty() || !dst.item.IsSameItemKind(cursorItem->item))
    {
        return false;
    }

    const std::int32_t srcQty = static_cast<std::int32_t>(cursorItem->item.quantity);
    const std::int32_t dstQty = static_cast<std::int32_t>(dst.item.quantity);
    std::int32_t moveQty = srcQty;
    if (srcQty + dstQty > static_cast<std::int32_t>(kMaxStack))
    {
        moveQty = static_cast<std::int32_t>(kMaxStack) - dstQty;
    }
    if (moveQty <= 0)
    {
        return false;
    }

    dst.item.quantity = static_cast<std::uint8_t>(dstQty + moveQty);
    if (moveQty < srcQty)
    {
        const std::uint8_t rem = static_cast<std::uint8_t>(srcQty - moveQty);
        cursorItem->item.quantity = rem;
        if (cursorSrcBag < kBagCount && cursorSrcSlot < kSlotsPerBag &&
            bags[cursorSrcBag][cursorSrcSlot].IsEmpty())
        {
            bags[cursorSrcBag][cursorSrcSlot] = *cursorItem;
        }
        cursorItem.reset();
    }
    else
    {
        cursorItem.reset();
    }
    return true;
}

bool CInvenBoard::SplitStackToSlot(std::uint8_t dstBag, std::uint8_t dstSlot, std::uint8_t splitQty) noexcept
{
    // sub_00479F60 (.c:198274)
    if (splitQty == 0u || dstBag >= kBagCount || dstSlot >= kSlotsPerBag || !bags[dstBag][dstSlot].IsEmpty())
    {
        return false;
    }
    if (cursorSrcBag >= kBagCount || cursorSrcSlot >= kSlotsPerBag)
    {
        return false;
    }
    CBoardObject& src = bags[cursorSrcBag][cursorSrcSlot];
    if (src.IsEmpty())
    {
        return false;
    }

    if (splitQty >= src.item.quantity)
    {
        bags[dstBag][dstSlot] = src;
        src = CBoardObject{};
        cursorItem.reset();
        return true;
    }

    CBoardObject splitObj = src;
    splitObj.item.quantity = splitQty;
    src.item.quantity = static_cast<std::uint8_t>(src.item.quantity - splitQty);
    bags[dstBag][dstSlot] = splitObj;
    return true;
}

BoardClickOutcome CInvenBoard::SwapCursorWithSlot(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                  std::uint8_t dstSlot) noexcept
{
    // sub_0047A490 (.c:198481)
    BoardClickOutcome out{};
    if (!cursorItem.has_value() || cursorItem->IsEmpty() || dstBag >= kBagCount || dstSlot >= kSlotsPerBag)
    {
        return out;
    }
    if (bags[dstBag][dstSlot].IsEmpty())
    {
        return out;
    }

    CBoardObject oldTarget = bags[dstBag][dstSlot];
    bags[dstBag][dstSlot] = *cursorItem;
    cursorItem = oldTarget;

    out.handled = true;
    out.success = true;
    if (dstBoardMode == 0u)
    {
        out.sfxId = 0x42A70u;
    }
    else if (dstBoardMode == 1u)
    {
        out.sfxId = 0x42A6Bu;
    }
    return out;
}

BoardClickOutcome CInvenBoard::GuardDestroyOrSell(std::uint8_t bag, std::uint8_t slot, bool shopOpen,
                                                  bool shopBusy) const noexcept
{
    // sub_0047A7D0 (.c:198603)
    BoardClickOutcome out{};
    if (bag >= kBagCount || slot >= kSlotsPerBag)
    {
        return out;
    }
    out.handled = true;
    const CBoardObject& target = bags[bag][slot];
    if (target.locked || target.item.isTradeLocked)
    {
        out.errorStringId = 0x175u;
        return out;
    }
    if ((!cursorItem.has_value() || cursorItem->IsEmpty()) && target.IsEmpty() && shopOpen && !shopBusy)
    {
        out.success = true;
    }
    return out;
}

BoardClickOutcome CInvenBoard::ServerShopEquipSwap(std::uint8_t bag, std::uint8_t slot,
                                                   CBoardObject& shopBoardSlot, bool shopOpen,
                                                   bool shopBusy) noexcept
{
    // sub_0047A9D0 (.c:198693)
    BoardClickOutcome out{};
    if (!shopOpen || shopBusy || shopBoardSlot.IsEmpty() || bag >= kBagCount || slot >= kSlotsPerBag)
    {
        return out;
    }
    cursorItem = shopBoardSlot;
    cursorSrcBoardMode = 9u;
    cursorSrcBag = bag;
    cursorSrcSlot = slot;
    shopBoardSlot = CBoardObject{};
    out.handled = true;
    out.success = true;
    out.routedHandlerMode = 9u;
    return out;
}

std::uint32_t CInvenBoard::RefreshPagePricesAndDurability(
    std::span<const std::uint32_t> tradeBoardSerials) noexcept
{
    // sub_0048B790 (.c:208085)
    std::uint32_t refreshedCount = 0;
    for (std::size_t bag = 0; bag < kBagCount; ++bag)
    {
        for (std::size_t slot = 0; slot < kSlotsPerBag; ++slot)
        {
            CBoardObject& obj = bags[bag][slot];
            if (obj.IsEmpty())
            {
                continue;
            }
            const bool inTrade = std::any_of(tradeBoardSerials.begin(), tradeBoardSerials.end(),
                                             [&](std::uint32_t s) { return s == obj.serial; });
            if (!inTrade && obj.objectType == BoardObjectType::Animus)
            {
                obj.animus.SetHp(obj.item.durability);
                ++refreshedCount;
            }
        }
    }
    return refreshedCount;
}

std::optional<std::pair<std::uint8_t, std::uint8_t>> CInvenBoard::FindFirstFreeSlot() const noexcept
{
    for (std::size_t bag = 0; bag < kBagCount; ++bag)
    {
        if (!bagUnlocked[bag])
        {
            continue;
        }
        for (std::size_t slot = 0; slot < kSlotsPerBag; ++slot)
        {
            if (bags[bag][slot].IsEmpty())
            {
                return std::pair<std::uint8_t, std::uint8_t>{
                    static_cast<std::uint8_t>(bag), static_cast<std::uint8_t>(slot)};
            }
        }
    }
    return std::nullopt;
}
} // namespace synaptix::world
