#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>

namespace synaptix::ui
{
// CNpc::SelectButton / service action code router (RF_Online_415.bin.c sub_4613A0: 150+ NPC service actions).
NpcServiceRouteResult UiSystem::RouteNpcServiceAction(std::uint16_t actionCode) noexcept
{
    NpcServiceRouteResult res{};
    res.actionCode = actionCode;
    if (actionCode == 0u)
    {
        return res;
    }

    auto assign = [&](NpcServiceCategory cat, std::uint16_t baseCode) noexcept {
        res.handled = true;
        res.category = cat;
        res.windowAction = static_cast<std::uint8_t>((actionCode - baseCode) + 1u);
    };

    if (actionCode >= 1u && actionCode <= 24u)
    {
        // Weapon, armor, potion, ammo, sundries, tool, hero, foreign, PvP/gold, buff & event merchants.
        assign(NpcServiceCategory::Shop, 1u);
    }
    else if (actionCode >= 25u && actionCode <= 34u)
    {
        // Ore processing, ore refinement, talic exchange, hero combine, item upgrade & craft.
        assign(NpcServiceCategory::OreProcessing, 25u);
    }
    else if (actionCode >= 35u && actionCode <= 49u)
    {
        // Trunk/bank open, password setup/change/reset, page expand & dalant/gold exchange.
        assign(NpcServiceCategory::TrunkBank, 35u);
    }
    else if (actionCode >= 50u && actionCode <= 69u)
    {
        // Guild creation, disband, emblem, grade-up, guild battle, scramble, hall & master vote.
        assign(NpcServiceCategory::Guild, 50u);
    }
    else if (actionCode >= 70u && actionCode <= 84u)
    {
        // 1st/2nd class change, class reset, cross-class change & skill/force training.
        assign(NpcServiceCategory::ClassChange, 70u);
    }
    else if (actionCode >= 85u && actionCode <= 99u)
    {
        // MAU unit store, tuning, repair, bullet resupply & unit key storage.
        assign(NpcServiceCategory::UnitGarage, 85u);
    }
    else if (actionCode >= 100u && actionCode <= 114u)
    {
        // UTS / vending machine browse, register, cancel, consignment & tax rate.
        assign(NpcServiceCategory::UtsAuction, 100u);
    }
    else if (actionCode >= 115u && actionCode <= 129u)
    {
        // Battle dungeon gates, dark hole, crag mine, training & boss instances.
        assign(NpcServiceCategory::Dungeon, 115u);
    }
    else if (actionCode >= 130u && actionCode <= 144u)
    {
        // Patriarch registration, voting, committee, tax rate, race shout & caste rewards.
        assign(NpcServiceCategory::Patriarch, 130u);
    }
    else if (actionCode >= 145u && actionCode <= 159u)
    {
        // Quest accept, completion, reward preview, daily & tutorial quests.
        assign(NpcServiceCategory::Quest, 145u);
    }
    else if (actionCode >= 160u && actionCode <= 179u)
    {
        // Map portal warp, bind point, HQ return & outpost/settlement teleport.
        assign(NpcServiceCategory::Portal, 160u);
    }

    return res;
}

// CItemBoard drag-drop / split / box-open / trunk-transfer / trade / shop validator
// (RF_Online_415.bin.c sub_474630, sub_4728F0, sub_474040, sub_47AAE0, sub_478720, sub_47A0C0, sub_475900, sub_4761A0).
ItemBoardActionResult UiSystem::RouteItemBoardAction(ItemBoardOpKind op, std::uint8_t srcBoard, std::uint8_t dstBoard,
                                                     std::uint8_t srcSlot, std::uint8_t dstSlot,
                                                     std::uint16_t splitQty) noexcept
{
    ItemBoardActionResult res{};
    res.op = op;
    res.srcBoard = srcBoard;
    res.dstBoard = dstBoard;
    res.srcSlot = srcSlot;
    res.dstSlot = dstSlot;
    res.splitQty = splitQty;

    switch (op)
    {
    case ItemBoardOpKind::MoveInBag:
        // sub_474630 / sub_4728F0: bag-to-bag move requires valid bag slots and a distinct destination.
        res.allowed = (srcSlot < world::kInventorySlots) && (dstSlot < world::kInventorySlots) &&
                      !(srcBoard == dstBoard && srcSlot == dstSlot);
        break;
    case ItemBoardOpKind::EquipFromBag:
        // sub_474040: equip from inventory slot to equipment slot.
        res.allowed = (srcSlot < world::kInventorySlots) && (dstSlot < world::kEquipSlots);
        break;
    case ItemBoardOpKind::UnequipToBag:
        // sub_474040: unequip from equipment slot to inventory slot.
        res.allowed = (srcSlot < world::kEquipSlots) && (dstSlot < world::kInventorySlots);
        break;
    case ItemBoardOpKind::SplitStack:
        // sub_47AAE0: stack split requires valid distinct bag slots and split quantity in [1, 98].
        res.allowed = (srcSlot < world::kInventorySlots) && (dstSlot < world::kInventorySlots) &&
                      !(srcBoard == dstBoard && srcSlot == dstSlot) && (splitQty > 0u) && (splitQty < 99u);
        break;
    case ItemBoardOpKind::OpenBox:
        // sub_478720: open box item from a valid inventory slot.
        res.allowed = (srcSlot < world::kInventorySlots);
        break;
    case ItemBoardOpKind::TransferToTrunk:
        // sub_47A0C0: deposit item from inventory slot to trunk slot.
        res.allowed = (srcSlot < world::kInventorySlots) && (dstSlot < world::kTrunkSlots);
        break;
    case ItemBoardOpKind::TransferFromTrunk:
        // sub_47A0C0: withdraw item from trunk slot to inventory slot.
        res.allowed = (srcSlot < world::kTrunkSlots) && (dstSlot < world::kInventorySlots);
        break;
    case ItemBoardOpKind::StageToTrade:
        // sub_475900: stage inventory item onto one of the 15 P2P trade slots.
        res.allowed = (srcSlot < world::kInventorySlots) && (dstSlot < 15u);
        break;
    case ItemBoardOpKind::SellToShop:
        // sub_4761A0: sell inventory item to NPC merchant.
        res.allowed = (srcSlot < world::kInventorySlots);
        break;
    case ItemBoardOpKind::None:
    default:
        res.allowed = false;
        break;
    }

    return res;
}

// CGUIInventoryWindow::RestoreBagWindowPositions (RF_Online_415.bin.c sub_64B9D0).
BagWindowSavedPosUi UiSystem::DecodeBagWindowPositions(std::uint32_t dwInven,
                                                       const std::array<std::uint32_t, 5>& dwInvenWin)
{
    BagWindowSavedPosUi out{};
    out.valid = true;
    out.dwInven = dwInven;
    out.dwInvenWindow = dwInvenWin;
    for (std::size_t i = 0u; i < 5u; ++i)
    {
        const std::uint32_t packed = dwInvenWin[i];
        if (packed == 0xFFFFFFFFu)
        {
            out.bagOpen[i] = ((dwInven & (1u << i)) != 0u);
            out.bagX[i] = 0.0f;
            out.bagY[i] = 0.0f;
            continue;
        }
        out.bagOpen[i] = ((dwInven & (1u << i)) != 0u) || ((packed & 0x80000000u) != 0u);
        if ((packed & 0x1FFu) == 0u)
        {
            // Native sub_64B9D0 layout: bits 20..30 = X (0..1600, 2047=docked), bits 9..19 = Y (0..1200).
            const std::uint32_t rawX = (packed & 0x7FF00000u) >> 20u;
            const std::uint32_t rawY = (packed & 0x000FFE00u) >> 9u;
            out.bagX[i] = (rawX == 2047u) ? 0.0f : static_cast<float>(rawX);
            out.bagY[i] = (rawX == 2047u) ? 0.0f : static_cast<float>(rawY);
        }
        else
        {
            // Fallback 16-bit packed (low16=X, high15=Y) layout.
            out.bagX[i] = static_cast<float>(packed & 0xFFFFu);
            out.bagY[i] = static_cast<float>((packed >> 16u) & 0x7FFFu);
        }
    }
    return out;
}

UiItemTooltip UiSystem::FormatItemTooltip(const world::RpgItem& item, const data::ItemNames* names,
                                            const data::ItemTables* tables, const world::RpgItem* equippedCompare)
{
    UiItemTooltip tip;
    if (names != nullptr)
    {
        const std::string_view n = names->Name(item.tableCode, item.itemIndex);
        if (!n.empty())
        {
            tip.title.assign(n);
        }
    }
    if (tip.title.empty())
    {
        tip.title = std::format("ITEM #{}:{}", static_cast<unsigned>(item.tableCode), item.itemIndex);
    }

    const std::uint8_t upg = world::RpgSystems::UnpackUpgradeLevel(item.upgradeBits);
    const std::uint8_t socks = world::RpgSystems::UnpackSocketCount(item.upgradeBits);
    if (upg > 0)
    {
        tip.title += std::format(" +{}", static_cast<unsigned>(upg));
    }

    if (item.tableCode < data::kItemTableCount)
    {
        tip.category.assign(data::kItemTableNames[item.tableCode]);
    }
    else
    {
        tip.category = std::format("TABLE {}", static_cast<unsigned>(item.tableCode));
    }

    if (tables != nullptr)
    {
        const data::ItemBaseInfo info = tables->ReadItemInfo(item.tableCode, item.itemIndex);
        if (info.valid)
        {
            if (info.levelLimit > 0u)
            {
                tip.lines.push_back(std::format("LV REQ: {}", static_cast<unsigned>(info.levelLimit)));
            }
            if (info.gaMax > 0)
            {
                tip.lines.push_back(std::format("ATK: {}-{}  RNG: {:.1f}", info.gaMin, info.gaMax, info.range));
            }
            if (info.maMax > 0)
            {
                tip.lines.push_back(std::format("MATK: {}-{}", info.maMin, info.maMax));
            }
            if (info.defFc > 0u)
            {
                tip.lines.push_back(std::format("DEF: {}", info.defFc));
            }
            if (info.stdPrice > 0u)
            {
                tip.lines.push_back(std::format("PRICE: {}D", info.stdPrice));
            }
            if (equippedCompare != nullptr && !equippedCompare->IsEmpty())
            {
                const data::ItemBaseInfo cmp =
                    tables->ReadItemInfo(equippedCompare->tableCode, equippedCompare->itemIndex);
                if (cmp.valid)
                {
                    if (info.gaMax > 0 || cmp.gaMax > 0)
                    {
                        const int delta = info.gaMax - cmp.gaMax;
                        if (delta != 0)
                        {
                            tip.lines.push_back(
                                std::format("[{}{}] VS EQUIPPED ATK", delta > 0 ? "+" : "", delta));
                        }
                    }
                    if (info.maMax > 0 || cmp.maMax > 0)
                    {
                        const int delta = info.maMax - cmp.maMax;
                        if (delta != 0)
                        {
                            tip.lines.push_back(
                                std::format("[{}{}] VS EQUIPPED MATK", delta > 0 ? "+" : "", delta));
                        }
                    }
                    if (info.defFc > 0u || cmp.defFc > 0u)
                    {
                        const std::int64_t delta =
                            static_cast<std::int64_t>(info.defFc) - static_cast<std::int64_t>(cmp.defFc);
                        if (delta != 0)
                        {
                            tip.lines.push_back(
                                std::format("[{}{}] VS EQUIPPED DEF", delta > 0 ? "+" : "", delta));
                        }
                    }
                }
            }
        }
        else
        {
            const auto rowBytes = tables->Row(item.tableCode, item.itemIndex);
            if (!rowBytes.empty())
            {
                tip.lines.push_back(std::format("RECORD BYTES: {} | ID: {}", rowBytes.size(), item.itemIndex));
            }
        }
    }

    tip.lines.push_back(std::format("QTY: {}/{}  DUR: {}/{}", item.quantity, item.maxStack, item.durability,
                                    item.maxDurability));
    if (upg > 0 || socks > 0)
    {
        std::string stars;
        stars.reserve(7);
        for (std::uint8_t st = 0u; st < 7u; ++st)
        {
            stars.push_back((st < upg) ? '*' : '.');
        }
        std::string slotsStr;
        for (std::uint8_t s = 0u; s < socks && s < 7u; ++s)
        {
            const std::uint8_t talic = world::RpgSystems::UnpackTalicAt(item.upgradeBits, s);
            const char* tName = "EMP";
            switch (talic)
            {
            case 0u: tName = "KEEN"; break;
            case 1u: tName = "DEST"; break;
            case 2u: tName = "DARK"; break;
            case 3u: tName = "CHAO"; break;
            case 4u: tName = "HATD"; break;
            case 5u: tName = "FAVR"; break;
            case 6u: tName = "WISD"; break;
            case 7u: tName = "SACR"; break;
            case 8u: tName = "BLIF"; break;
            case 9u: tName = "GRAC"; break;
            case 10u: tName = "MERC"; break;
            case 11u: tName = "IGN"; break;
            case 12u: tName = "GLRY"; break;
            case 13u: tName = "CRED"; break;
            default: tName = (talic == 15u) ? "EMP" : "TAL"; break;
            }
            if (!slotsStr.empty()) slotsStr.push_back(',');
            slotsStr += tName;
        }
        tip.lines.push_back(std::format("UPG: +{} [{}] ({})", static_cast<unsigned>(upg), stars,
                                        slotsStr.empty() ? "0 SOCK" : slotsStr));
    }
    for (const std::string& modLine : ExpandSpecialItemModifiers(item, tables))
    {
        tip.lines.push_back(modLine);
    }
    if (tables != nullptr)
    {
        const data::ItemBaseInfo gradeInfo = tables->ReadItemInfo(item.tableCode, item.itemIndex);
        if (gradeInfo.valid && gradeInfo.itemGrade >= 2u && item.tableCode <= 7u)
        {
            tip.lines.push_back(std::format("SET BONUS: GR.{} (+{}% DEF/HP)", gradeInfo.itemGrade,
                                            gradeInfo.itemGrade * 3u));
        }
    }
    if (item.locked)
    {
        tip.lines.push_back("[LOCKED - DROP GUARD ACTIVE]");
    }
    if (names != nullptr)
    {
        const std::string_view desc = names->Description(item.tableCode, item.itemIndex);
        if (!desc.empty())
        {
            std::size_t pos = 0;
            int lineCount = 0;
            while (pos < desc.size() && lineCount < 3)
            {
                std::size_t len = std::min<std::size_t>(38u, desc.size() - pos);
                tip.lines.emplace_back(desc.substr(pos, len));
                pos += len;
                ++lineCount;
            }
        }
    }
    return tip;
}

// CGUIItemWindow 14-tier stack split calculator (RF_Online_415.bin.c sub_50CE30).
ItemStackSplitTierResult UiSystem::ComputeItemWindowTierSplit(std::uint8_t tierIndex, std::uint16_t stackQty) noexcept
{
    ItemStackSplitTierResult res{};
    res.tierIndex = tierIndex;
    res.remainQty = stackQty;
    if (tierIndex >= 14u || stackQty <= 1u)
    {
        return res;
    }

    static constexpr std::array<std::uint16_t, 13> kSplitTiers{
        1u, 5u, 10u, 20u, 30u, 50u, 100u, 200u, 300u, 500u, 1000u, 2000u, 5000u};
    const std::uint16_t desired =
        (tierIndex < kSplitTiers.size()) ? kSplitTiers[tierIndex] : static_cast<std::uint16_t>(stackQty / 2u);
    const std::uint16_t maxSplit = static_cast<std::uint16_t>(stackQty - 1u);
    const std::uint16_t clamped = std::clamp<std::uint16_t>(desired, 1u, maxSplit);
    res.allowed = true;
    res.splitQty = clamped;
    res.remainQty = static_cast<std::uint16_t>(stackQty - clamped);
    return res;
}

// Belt / bag item activation validator (RF_Online_415.bin.c sub_475510).
bool UiSystem::ActivateBeltOrBagItem(std::uint8_t beltIdx, std::uint8_t slotIdx,
                                     std::uint16_t abilityOrItemId) noexcept
{
    return (beltIdx < 4u) && (slotIdx < 10u) && (abilityOrItemId != 0u);
}

// CGUICharInfoBoard character sheet summary lines (RF_Online_415.bin.c sub_6362A0).
std::vector<std::string> UiSystem::FormatCharInfoBoardLines(const CharInfoBoardUi& info)
{
    std::vector<std::string> lines;
    lines.reserve(5u);
    const std::string_view displayName =
        info.name.empty() ? std::string_view("UNKNOWN") : std::string_view(info.name);
    const std::string_view displayClass =
        info.raceClass.empty() ? std::string_view("NOVICE") : std::string_view(info.raceClass);
    lines.push_back(std::format("{} (LV.{})", displayName, static_cast<unsigned>(info.level)));
    lines.push_back(std::format("CLASS: {}", displayClass));
    lines.push_back(std::format("ATK: {} - {}", info.minAtk, info.maxAtk));
    lines.push_back(std::format("DEF: {}", info.defense));
    lines.push_back(std::format("PVP: {}  CONTRIB: {}", info.pvpPoints, info.contributePoints));
    return lines;
}

// CGUIQuestWindow quest reward tooltip formatter (RF_Online_415.bin.c sub_705380).
std::vector<std::string> UiSystem::FormatQuestWindowRewardTooltip(const QuestRewardPreviewUi& q)
{
    std::vector<std::string> lines;
    if (!q.valid)
    {
        return lines;
    }
    lines.reserve(9u);
    lines.push_back(q.questTitle.empty() ? "QUEST REWARD" : q.questTitle);
    if (q.dalantReward > 0u || q.goldReward > 0u)
    {
        lines.push_back(std::format("DALANT: {}D  GOLD: {}G", q.dalantReward, q.goldReward));
    }
    if (q.expPct > 0.0f || q.pvpReward > 0u)
    {
        lines.push_back(std::format("EXP: +{:.1f}%  PVP: {}P", std::max(0.0f, q.expPct), q.pvpReward));
    }
    for (const std::string& item : q.rewardItems)
    {
        if (!item.empty())
        {
            lines.push_back(std::format("REWARD: {}", item));
        }
    }
    return lines;
}

namespace detail
{
void BuildRpgWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                          std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                          std::optional<UiItemTooltip>& hoveredTooltip)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));
    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;

    if (snap.rpg != nullptr && settings.showInventory)
    {
        float ix = 0.0f;
        float iy = 0.0f;
        WindowPos(settings, 0u, vpW - 236.0f, 192.0f, 220.0f, 224.0f, vpW, vpH, ix, iy);
        char hdr[48]{};
        const int hn = std::snprintf(hdr, sizeof(hdr), "BAG:%u/100 D:%llu", snap.rpg->OccupiedBagSlots(),
                                     static_cast<unsigned long long>(snap.rpg->Dalant()));
        DrawWindowShell(snap, outQuads, hitRects, ix, iy, 220.0f, 224.0f,
                        (hn > 0) ? std::string_view(hdr, hn) : std::string_view("INVENTORY"), 0u);

        for (std::uint8_t b = 0; b < world::kBagCount; ++b)
        {
            const float tx = ix + 10.0f + static_cast<float>(b) * 40.0f;
            const std::string tabLabel = std::format("B{}", static_cast<unsigned>(b + 1u));
            const bool activeTab = (b == settings.activeBagTab);
            if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Inventory, 2u,
                                    activeTab ? 2u : 1u, 2u, 2u, tx, iy + 26.0f, 34.0f, 18.0f, UiHitKind::BagTab, b,
                                    tabLabel, 5.5f, 8.5f))
            {
                DrawUiBtn(snap, outQuads, hitRects, tx, iy + 26.0f, 34.0f, 18.0f, tabLabel, UiHitKind::BagTab, b,
                          activeTab, 0.14f, 0.18f, 0.26f);
            }
        }

        AppendSprite(outQuads, snap, render::UiSpriteSheet::Inventory, 0u, 3u, ix + 6.0f, iy + 48.0f, 208.0f, 168.0f);

        const std::uint8_t baseSlot =
            static_cast<std::uint8_t>((settings.activeBagTab % world::kBagCount) * world::kSlotsPerBag);
        for (std::uint8_t s = 0; s < world::kSlotsPerBag; ++s)
        {
            const std::uint8_t slotIdx = static_cast<std::uint8_t>(baseSlot + s);
            const float sx = ix + 10.0f + static_cast<float>(s % 5) * 40.0f;
            const float sy = iy + 52.0f + static_cast<float>(s / 5) * 40.0f;
            const world::RpgItem& item = snap.rpg->BagSlot(slotIdx);
            const bool occupied = !item.IsEmpty();
            const bool hov = PointInRect(mx, my, sx, sy, 34.0f, 34.0f);
            const std::uint8_t upg = occupied ? world::RpgSystems::UnpackUpgradeLevel(item.upgradeBits) : 0u;
            if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, sx + 1.0f, sy + 1.0f, 32.0f,
                              32.0f))
            {
                UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, sx, sy, 34.0f, 34.0f,
                                         1.0f, 1.0f, 1.0f, 0.96f, occupied ? 0.24f : 0.12f,
                                         occupied ? 0.36f : 0.14f, occupied ? 0.52f : 0.18f, 0.92f);
            }
            if (hov || upg >= 4u)
            {
                if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, sx, sy, 34.0f, 34.0f,
                                  hov ? 1.0f : 0.95f, hov ? 0.95f : 0.80f, 0.40f, 0.95f))
                {
                    UiSystem::AppendRect(outQuads, sx - 1.5f, sy - 1.5f, 37.0f, 37.0f, hov ? 0.96f : 0.95f,
                                         hov ? 0.88f : 0.78f, 0.20f, 0.95f);
                }
            }
            if (occupied)
            {
                if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
                {
                    const std::uint32_t edfIcon =
                        (snap.itemTables != nullptr) ? snap.itemTables->IconIndex(item.tableCode, item.itemIndex) : 0u;
                    const std::uint32_t iconTile =
                        (edfIcon > 0u) ? (edfIcon % snap.iconAtlasCount)
                                       : ((static_cast<std::uint32_t>(item.tableCode) * 7u + item.itemIndex) %
                                          snap.iconAtlasCount);
                    UiSystem::AppendIcon(outQuads, sx + 2.0f, sy + 2.0f, 30.0f, 30.0f, iconTile, snap.iconGridCols,
                                         snap.iconGridRows);
                }
                const std::string qtyStr = std::format("{}", item.quantity);
                UiSystem::AppendText(outQuads, sx + 3.0f, sy + 22.0f, 5.0f, 8.0f, qtyStr, 0.96f, 0.96f, 0.88f, 1.0f);
                if (upg > 0)
                {
                    UiSystem::AppendText(outQuads, sx + 3.0f, sy + 2.0f, 5.0f, 8.0f, std::format("+{}", upg), 1.0f,
                                         0.86f, 0.25f, 1.0f);
                }
                if (hov)
                {
                    const world::RpgItem* eqCmp = (item.equipSlotHint < world::kEquipSlots)
                                                      ? &snap.rpg->EquipSlot(item.equipSlotHint)
                                                      : nullptr;
                    hoveredTooltip = UiSystem::FormatItemTooltip(item, snap.itemNames, snap.itemTables, eqCmp);
                }
            }
            if (item.locked)
            {
                UiSystem::AppendRect(outQuads, sx + 24.0f, sy + 2.0f, 8.0f, 8.0f, 0.95f, 0.22f, 0.22f, 0.95f);
            }
            hitRects.push_back(UiHitRect{sx, sy, 34.0f, 34.0f, UiHitKind::BagSlot, slotIdx});
        }
    }

    if (snap.rpg != nullptr && settings.showCharSheet)
    {
        float csX = 0.0f;
        float csY = 0.0f;
        WindowPos(settings, 1u, 24.0f, 136.0f, 228.0f, 260.0f, vpW, vpH, csX, csY);
        DrawWindowShell(snap, outQuads, hitRects, csX, csY, 228.0f, 260.0f, "CHARACTER & EQUIP", 1u);
        const float hpRatio =
            std::clamp(static_cast<float>(snap.hp) / static_cast<float>(std::max<std::uint32_t>(1u, snap.maxHp)),
                       0.0f, 1.0f);
        const float fpRatio =
            std::clamp(static_cast<float>(snap.fp) / static_cast<float>(std::max<std::uint32_t>(1u, snap.maxFp)),
                       0.0f, 1.0f);
        AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::CharInfo, 1u, 0u, csX + 10.0f, csY + 27.0f,
                            100.0f * hpRatio, 8.0f, 0.0f, 0.0f, hpRatio, 1.0f);
        AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::CharInfo, 1u, 1u, csX + 118.0f, csY + 27.0f,
                            100.0f * fpRatio, 8.0f, 0.0f, 0.0f, fpRatio, 1.0f);
        UiSystem::AppendText(outQuads, csX + 10.0f, csY + 37.0f, 5.5f, 8.5f,
                             std::format("HP {}/{}  FP {}/{}", snap.hp, snap.maxHp, snap.fp, snap.maxFp), 0.88f, 0.94f,
                             0.98f, 1.0f);
        AppendSprite(outQuads, snap, render::UiSpriteSheet::CharInfo, 1u, 2u, csX + 10.0f, csY + 49.0f, 208.0f, 10.0f);
        UiSystem::AppendText(outQuads, csX + 10.0f, csY + 50.0f, 5.5f, 8.5f,
                             std::format("D:{} G:{}", snap.rpg->Dalant(), snap.rpg->Gold()), 0.96f, 0.86f, 0.36f, 1.0f);
        for (std::uint8_t eq = 0; eq < world::kEquipSlots; ++eq)
        {
            const float ex = csX + 12.0f + static_cast<float>(eq % 4) * 52.0f;
            const float ey = csY + 64.0f + static_cast<float>(eq / 4) * 70.0f;
            const world::RpgItem& item = snap.rpg->EquipSlot(eq);
            const bool occupied = !item.IsEmpty();
            const bool hov = PointInRect(mx, my, ex, ey, 46.0f, 46.0f);
            if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, ex, ey, 46.0f, 46.0f))
            {
                UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ex, ey, 46.0f, 46.0f,
                                         1.0f, 1.0f, 1.0f, 0.96f, occupied ? 0.24f : 0.12f,
                                         occupied ? 0.36f : 0.14f, occupied ? 0.52f : 0.18f, 0.92f);
            }
            if (hov)
            {
                if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, ex, ey, 46.0f, 46.0f,
                                  1.0f, 0.95f, 0.40f, 0.95f))
                {
                    UiSystem::AppendRect(outQuads, ex - 1.5f, ey - 1.5f, 49.0f, 49.0f, 0.96f, 0.88f, 0.20f, 0.95f);
                }
            }
            if (occupied && snap.hasIconAtlas && snap.iconAtlasCount > 0u)
            {
                const std::uint32_t edfIcon =
                    (snap.itemTables != nullptr) ? snap.itemTables->IconIndex(item.tableCode, item.itemIndex) : 0u;
                const std::uint32_t iconTile =
                    (edfIcon > 0u) ? (edfIcon % snap.iconAtlasCount)
                                   : ((static_cast<std::uint32_t>(item.tableCode) * 7u + item.itemIndex) %
                                      snap.iconAtlasCount);
                UiSystem::AppendIcon(outQuads, ex + 4.0f, ey + 4.0f, 38.0f, 38.0f, iconTile, snap.iconGridCols,
                                     snap.iconGridRows);
            }
            UiSystem::AppendText(outQuads, ex + 4.0f, ey + 49.0f, 5.0f, 8.0f, EquipSlotShortLabel(eq), 0.78f, 0.86f,
                                 0.96f, 1.0f);
            if (occupied && hov)
            {
                hoveredTooltip = UiSystem::FormatItemTooltip(item, snap.itemNames, snap.itemTables);
            }
            hitRects.push_back(UiHitRect{ex, ey, 46.0f, 46.0f, UiHitKind::EquipSlot, eq});
        }
        static constexpr std::array<const char*, 5> kElemLabels{"FIRE", "WATR", "TERA", "WIND", "PT"};
        for (std::size_t el = 0u; el < 5u; ++el)
        {
            const float rx = csX + 10.0f + static_cast<float>(el) * 42.0f;
            const float ry = csY + 204.0f;
            UiSystem::AppendText(outQuads, rx, ry, 4.5f, 7.5f, kElemLabels[el], 0.78f, 0.86f, 0.96f, 1.0f);
            if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::CharInfo, 2u, el, rx, ry + 10.0f, 38.0f, 10.0f))
            {
                UiSystem::AppendRect(outQuads, rx, ry + 10.0f, 38.0f, 10.0f, 0.16f, 0.22f, 0.34f, 0.85f);
            }
        }
    }

    if (snap.rpg != nullptr && settings.showShop)
    {
        float sx = 0.0f;
        float sy = 0.0f;
        WindowPos(settings, 2u, 268.0f, 136.0f, 240.0f, 204.0f, vpW, vpH, sx, sy);
        DrawWindowShell(snap, outQuads, hitRects, sx, sy, 240.0f, 204.0f, "NPC MERCHANT", 2u);
        for (std::size_t i = 0; i < kShopCatalog.size(); ++i)
        {
            const float ry = sy + 30.0f + static_cast<float>(i) * 28.0f;
            world::RpgItem sample{};
            sample.tableCode = kShopCatalog[i].tableCode;
            sample.itemIndex = kShopCatalog[i].itemIndex;
            std::string itemName(kShopCatalog[i].fallbackName);
            if (snap.itemNames != nullptr)
            {
                const std::string_view edfName = snap.itemNames->Name(sample.tableCode, sample.itemIndex);
                if (!edfName.empty()) itemName.assign(edfName);
            }
            const bool hov = PointInRect(mx, my, sx + 8.0f, ry, 224.0f, 24.0f);
            AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, sx + 8.0f, ry + 1.0f, 22.0f, 22.0f);
            if (hov)
            {
                AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, sx + 8.0f, ry, 224.0f, 24.0f,
                             0.85f, 0.92f, 1.0f, 0.65f);
            }
            UiSystem::AppendText(outQuads, sx + 34.0f, ry + 6.0f, 5.5f, 8.5f,
                                 std::format("{} ({}D)", std::string_view(itemName).substr(0, 12), kShopCatalog[i].price),
                                 0.90f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, sx + 178.0f, ry + 1.0f, 50.0f, 22.0f, "BUY", UiHitKind::ShopBuyRow,
                      static_cast<std::uint32_t>(i), false, 0.16f, 0.36f, 0.24f);
            if (hov)
            {
                hoveredTooltip = UiSystem::FormatItemTooltip(sample, snap.itemNames, snap.itemTables);
            }
        }
        DrawUiBtn(snap, outQuads, hitRects, sx + 10.0f, sy + 148.0f, 104.0f, 24.0f, "REPAIR ALL",
                  UiHitKind::ShopRepairAll, 0u, false, 0.22f, 0.30f, 0.44f);
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, sx + 122.0f, sy + 148.0f, 106.0f,
                          44.0f, 1.0f, 0.82f, 0.78f, 0.92f))
        {
            UiSystem::AppendRect(outQuads, sx + 122.0f, sy + 148.0f, 106.0f, 44.0f, 0.14f, 0.10f, 0.10f, 0.92f);
        }
        UiSystem::AppendText(outQuads, sx + 130.0f, sy + 164.0f, 5.5f, 8.5f, "DROP TO SELL", 0.95f, 0.72f, 0.45f,
                             1.0f);
        hitRects.push_back(UiHitRect{sx + 122.0f, sy + 148.0f, 106.0f, 44.0f, UiHitKind::ShopSellDropZone, 0});
    }

    if (snap.rpg != nullptr && settings.showBank)
    {
        float bx = 0.0f;
        float by = 0.0f;
        WindowPos(settings, 3u, 524.0f, 136.0f, 220.0f, 266.0f, vpW, vpH, bx, by);
        DrawWindowShell(snap, outQuads, hitRects, bx, by, 220.0f, 266.0f,
                        std::format("BANK D:{}", snap.rpg->TrunkDalant()), 3u);
        static constexpr const char* kBankModes[3]{"ITEMS", "PASS", "LOG"};
        for (std::uint8_t m = 0u; m < 3u; ++m)
        {
            DrawUiBtn(snap, outQuads, hitRects, bx + 10.0f + static_cast<float>(m) * 68.0f, by + 26.0f, 64.0f, 16.0f,
                      kBankModes[m], UiHitKind::BankModeTab, m, m == settings.activeBankMode, 0.14f, 0.18f, 0.26f);
        }
        if (settings.activeBankMode == 0u)
        {
            for (std::uint8_t p = 0; p < 5u; ++p)
            {
                DrawUiBtn(snap, outQuads, hitRects, bx + 10.0f + static_cast<float>(p) * 40.0f, by + 46.0f, 34.0f,
                          18.0f, std::format("P{}", static_cast<unsigned>(p + 1u)), UiHitKind::BankTab, p,
                          p == settings.activeBankTab, 0.14f, 0.18f, 0.26f);
            }
            const std::uint8_t baseBank = static_cast<std::uint8_t>((settings.activeBankTab % 5u) * 20u);
            for (std::uint8_t s = 0; s < 20u; ++s)
            {
                const std::uint8_t slotIdx = static_cast<std::uint8_t>(baseBank + s);
                const float tx = bx + 10.0f + static_cast<float>(s % 5) * 40.0f;
                const float ty = by + 72.0f + static_cast<float>(s / 5) * 38.0f;
                const world::RpgItem& item = snap.rpg->TrunkSlot(slotIdx);
                const bool occupied = !item.IsEmpty();
                const bool hov = PointInRect(mx, my, tx, ty, 34.0f, 32.0f);
                if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, tx + 1.0f, ty, 32.0f, 32.0f))
                {
                    UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, tx, ty, 34.0f,
                                             32.0f, 1.0f, 1.0f, 1.0f, 0.96f, occupied ? 0.24f : 0.12f,
                                             occupied ? 0.36f : 0.14f, occupied ? 0.52f : 0.18f, 0.92f);
                }
                if (hov)
                {
                    if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, tx, ty, 34.0f, 32.0f,
                                      1.0f, 0.95f, 0.40f, 0.95f))
                    {
                        UiSystem::AppendRect(outQuads, tx - 1.0f, ty - 1.0f, 36.0f, 34.0f, 0.96f, 0.88f, 0.20f, 0.95f);
                    }
                }
                if (occupied)
                {
                    if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
                    {
                        const std::uint32_t edfIcon = (snap.itemTables != nullptr)
                                                          ? snap.itemTables->IconIndex(item.tableCode, item.itemIndex)
                                                          : 0u;
                        const std::uint32_t iconTile =
                            (edfIcon > 0u) ? (edfIcon % snap.iconAtlasCount)
                                           : ((static_cast<std::uint32_t>(item.tableCode) * 7u + item.itemIndex) %
                                              snap.iconAtlasCount);
                        UiSystem::AppendIcon(outQuads, tx + 2.0f, ty + 1.0f, 30.0f, 30.0f, iconTile,
                                             snap.iconGridCols, snap.iconGridRows);
                    }
                    if (hov)
                    {
                        hoveredTooltip = UiSystem::FormatItemTooltip(item, snap.itemNames, snap.itemTables);
                    }
                }
                hitRects.push_back(UiHitRect{tx, ty, 34.0f, 32.0f, UiHitKind::BankSlot, slotIdx});
            }
            DrawUiBtn(snap, outQuads, hitRects, bx + 10.0f, by + 232.0f, 96.0f, 24.0f, "DEP +10K",
                      UiHitKind::BankDepositDalant, 0u, false, 0.16f, 0.34f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, bx + 114.0f, by + 232.0f, 96.0f, 24.0f, "WDR -10K",
                      UiHitKind::BankWithdrawDalant, 0u, false, 0.30f, 0.24f, 0.16f);
        }
        else if (settings.activeBankMode == 1u)
        {
            UiSystem::AppendText(
                outQuads, bx + 12.0f, by + 58.0f, 5.5f, 8.5f,
                std::format("TRUNK STATUS: {}", snap.trunkUnlocked ? "UNLOCKED" : "LOCKED"),
                snap.trunkUnlocked ? 0.40f : 0.96f, snap.trunkUnlocked ? 0.96f : 0.40f, 0.45f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, bx + 12.0f, by + 92.0f, 196.0f, 26.0f, "UNLOCK TRUNK",
                      UiHitKind::BankAuthSubmit, 0u, false, 0.16f, 0.38f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, bx + 12.0f, by + 128.0f, 196.0f, 26.0f,
                      snap.trunkHasPassword ? "CHANGE PASSWORD" : "CREATE PASSWORD", UiHitKind::BankCreatePassSubmit,
                      0u, false, 0.16f, 0.30f, 0.48f);
        }
        else
        {
            float ly = by + 54.0f;
            for (std::size_t i = 0u; i < snap.trunkLogsUi.size() && i < 7u; ++i)
            {
                const TrunkLogRowUi& row = snap.trunkLogsUi[i];
                UiSystem::AppendText(outQuads, bx + 10.0f, ly, 5.0f, 8.0f,
                                     std::format("{}: {}", row.action, row.detail).substr(0, 34), 0.88f, 0.94f, 0.98f,
                                     1.0f);
                ly += 22.0f;
            }
            if (snap.trunkLogsUi.empty())
            {
                UiSystem::AppendText(outQuads, bx + 12.0f, by + 62.0f, 5.5f, 8.5f, "NO TRUNK TRANSACTIONS", 0.72f,
                                     0.80f, 0.88f, 1.0f);
            }
        }
    }

    if (snap.rpg != nullptr && settings.showUpgrade)
    {
        const float ux = 268.0f;
        const float uy = 354.0f;
        DrawWindowShell(snap, outQuads, hitRects, ux, uy, 240.0f, 120.0f, "HERO UPGRADE", 4u);

        const bool hasItem = snap.upgradeItemBagSlot < world::kInventorySlots;
        const bool hasTalic = snap.upgradeTalicBagSlot < world::kInventorySlots;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, ux + 14.0f, uy + 32.0f, 46.0f, 46.0f))
        {
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ux + 14.0f, uy + 32.0f,
                                     46.0f, 46.0f, 1.0f, 1.0f, 1.0f, 0.96f, hasItem ? 0.26f : 0.12f, 0.18f, 0.26f,
                                     0.94f);
        }
        if (hasItem || PointInRect(mx, my, ux + 14.0f, uy + 32.0f, 46.0f, 46.0f))
        {
            AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, ux + 14.0f, uy + 32.0f, 46.0f,
                         46.0f, 1.0f, 0.92f, 0.45f, 0.90f);
        }
        UiSystem::AppendText(outQuads, ux + 20.0f, uy + 50.0f, 5.5f, 8.5f, "ITEM", 0.92f, 0.92f, 0.98f, 1.0f);
        hitRects.push_back(UiHitRect{ux + 14.0f, uy + 32.0f, 46.0f, 46.0f, UiHitKind::UpgradeItemSlot, 0});

        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, ux + 74.0f, uy + 32.0f, 46.0f, 46.0f))
        {
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ux + 74.0f, uy + 32.0f,
                                     46.0f, 46.0f, 1.0f, 1.0f, 1.0f, 0.96f, hasTalic ? 0.26f : 0.12f, 0.22f, 0.16f,
                                     0.94f);
        }
        if (hasTalic || PointInRect(mx, my, ux + 74.0f, uy + 32.0f, 46.0f, 46.0f))
        {
            AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, ux + 74.0f, uy + 32.0f, 46.0f,
                         46.0f, 1.0f, 0.92f, 0.45f, 0.90f);
        }
        UiSystem::AppendText(outQuads, ux + 78.0f, uy + 50.0f, 5.5f, 8.5f, "TALIC", 0.92f, 0.92f, 0.98f, 1.0f);
        hitRects.push_back(UiHitRect{ux + 74.0f, uy + 32.0f, 46.0f, 46.0f, UiHitKind::UpgradeTalicSlot, 0});

        DrawUiBtn(snap, outQuads, hitRects, ux + 134.0f, uy + 40.0f, 92.0f, 30.0f, "UPGRADE",
                  UiHitKind::UpgradeExecute, 0u, false, 0.36f, 0.24f, 0.12f);
        const float upgFill = (hasItem && hasTalic) ? 1.0f : ((hasItem || hasTalic) ? 0.5f : 0.15f);
        if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::ItemUpgrade, 0u, 1u, ux + 14.0f, uy + 84.0f,
                                 212.0f * upgFill, 10.0f, 0.0f, 0.0f, upgFill, 1.0f))
        {
            UiSystem::AppendRect(outQuads, ux + 14.0f, uy + 84.0f, 212.0f * upgFill, 10.0f, 0.85f, 0.65f, 0.22f, 0.88f);
        }
        UiSystem::AppendText(outQuads, ux + 14.0f, uy + 98.0f, 5.0f, 8.0f, "DRAG ITEM & TALIC FROM BAG", 0.72f, 0.84f,
                             0.95f, 1.0f);
    }

    if (snap.rpg != nullptr && settings.showTrade)
    {
        const float tx = 524.0f;
        const float ty = 392.0f;
        const auto& tr = snap.rpg->Trade();
        DrawWindowShell(snap, outQuads, hitRects, tx, ty, 240.0f, 128.0f,
                        tr.active ? std::format("P2P TRADE (#{})", tr.peerSerial) : "P2P TRADE (IDLE)", 5u);
        UiSystem::AppendText(outQuads, tx + 10.0f, ty + 32.0f, 5.5f, 8.5f,
                             std::format("SELF: {} ITEMS  {}D  {}", tr.selfBagSlots.size(), tr.selfDalant,
                                         tr.selfLocked ? "[LOCKED]" : "[OPEN]"),
                             0.85f, 0.95f, 0.88f, 1.0f);
        UiSystem::AppendText(outQuads, tx + 10.0f, ty + 50.0f, 5.5f, 8.5f,
                             std::format("PEER: {} ITEMS  {}D  {}", tr.peerItems.size(), tr.peerDalant,
                                         tr.peerLocked ? "[LOCKED]" : "[OPEN]"),
                             0.85f, 0.88f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, tx + 10.0f, ty + 86.0f, 68.0f, 26.0f, "LOCK", UiHitKind::TradeLock, 0u,
                  tr.selfLocked, 0.20f, 0.28f, 0.42f);
        DrawUiBtn(snap, outQuads, hitRects, tx + 86.0f, ty + 86.0f, 72.0f, 26.0f, "CONFIRM", UiHitKind::TradeConfirm,
                  0u, false, 0.16f, 0.38f, 0.22f);
        DrawUiBtn(snap, outQuads, hitRects, tx + 166.0f, ty + 86.0f, 64.0f, 26.0f, "CANCEL", UiHitKind::TradeCancel,
                  0u, false, 0.36f, 0.16f, 0.16f);
    }

    if (settings.showNpcDialog)
    {
        const float nx = vpW * 0.5f - 150.0f;
        const float ny = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, nx, ny, 300.0f, 184.0f,
                        snap.npcDialog.npcName.empty() ? "QUEST & PORTAL NPC" : snap.npcDialog.npcName, 7u);
        UiSystem::AppendText(outQuads, nx + 12.0f, ny + 30.0f, 5.5f, 8.5f,
                             std::format("QUEST #{}  |  PORTAL #{}", snap.npcDialog.questIndex,
                                         snap.npcDialog.portalIndex),
                             0.82f, 0.90f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, nx + 12.0f, ny + 52.0f, 132.0f, 28.0f, "OPEN SHOP", UiHitKind::NpcOpenShop,
                  0u, false, 0.16f, 0.30f, 0.46f);
        DrawUiBtn(snap, outQuads, hitRects, nx + 156.0f, ny + 52.0f, 132.0f, 28.0f, "OPEN BANK",
                  UiHitKind::NpcOpenBank, 0u, false, 0.16f, 0.30f, 0.46f);
        DrawUiBtn(snap, outQuads, hitRects, nx + 12.0f, ny + 90.0f, 132.0f, 28.0f, "ACCEPT QUEST",
                  UiHitKind::NpcAcceptQuest, 0u, false, 0.16f, 0.38f, 0.24f);
        DrawUiBtn(snap, outQuads, hitRects, nx + 156.0f, ny + 90.0f, 132.0f, 28.0f, "COMPLETE QUEST",
                  UiHitKind::NpcCompleteQuest, 0u, false, 0.32f, 0.28f, 0.14f);
        DrawUiBtn(snap, outQuads, hitRects, nx + 12.0f, ny + 132.0f, 276.0f, 32.0f, "PORTAL WARP TO DESTINATION",
                  UiHitKind::NpcPortalWarp, 0u, false, 0.24f, 0.20f, 0.48f);
    }

    if (settings.showBuffShop)
    {
        const float bsX = 280.0f;
        const float bsY = 350.0f;
        DrawWindowShell(snap, outQuads, hitRects, bsX, bsY, 260.0f, 178.0f,
                        std::format("CASH / BUFF SHOP ({}C)", snap.cashBalance), 17u);
        float bsRowY = bsY + 30.0f;
        for (std::size_t i = 0u; i < snap.buffShopItemsUi.size() && i < 4u; ++i)
        {
            const BuffShopItemUi& bi = snap.buffShopItemsUi[i];
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, bsX + 10.0f, bsRowY,
                                     28.0f, 28.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
            UiSystem::AppendText(outQuads, bsX + 44.0f, bsRowY + 3.0f, 5.5f, 8.5f,
                                 std::string_view(bi.name).substr(0, 18), 0.95f, 0.95f, 0.98f, 1.0f);
            UiSystem::AppendText(outQuads, bsX + 44.0f, bsRowY + 15.0f, 5.0f, 8.0f,
                                 std::format("{}C  {}M", bi.cashPrice, bi.durationMin), 0.96f, 0.86f, 0.36f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, bsX + 196.0f, bsRowY + 2.0f, 52.0f, 24.0f, "BUY",
                      UiHitKind::BuffShopBuy, bi.itemId, false, 0.16f, 0.38f, 0.24f);
            bsRowY += 34.0f;
        }
    }

    // CGUIItemCombineResultWindow (RF_Online_415.bin.c sub_683300 / sub_684160).
    if (!snap.wave8.combineCandidates.empty())
    {
        const float crX = vpW * 0.5f - 140.0f;
        const float crY = 180.0f;
        DrawWindowShell(snap, outQuads, hitRects, crX, crY, 280.0f, 206.0f, "ITEM COMBINE RESULT", 0xFFFFFFFFu);
        float cyRow = crY + 30.0f;
        for (std::size_t i = 0u; i < snap.wave8.combineCandidates.size() && i < 5u; ++i)
        {
            const CombineCandidateSlotUi& cand = snap.wave8.combineCandidates[i];
            const bool sel = (i == settings.selectedCombineCandidate);
            if (sel)
            {
                if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, crX + 8.0f, cyRow - 2.0f,
                                  264.0f, 22.0f, 0.70f, 0.85f, 1.0f, 0.85f))
                {
                    UiSystem::AppendRect(outQuads, crX + 8.0f, cyRow - 2.0f, 264.0f, 22.0f, 0.20f, 0.32f, 0.50f, 0.88f);
                }
            }
            const std::string line =
                std::format("#{} {} ({}D {:.0f}%)", static_cast<unsigned>(cand.index),
                            cand.itemName.empty() ? "CANDIDATE" : cand.itemName.substr(0, 14), cand.feeDalant,
                            cand.successPct);
            UiSystem::AppendText(outQuads, crX + 12.0f, cyRow + 2.0f, 5.5f, 8.5f,
                                 std::string_view(line).substr(0, 42), 0.94f, 0.95f, 0.98f, 1.0f);
            hitRects.push_back(UiHitRect{crX + 8.0f, cyRow - 2.0f, 264.0f, 22.0f, UiHitKind::CombineCandidateSelect,
                                         static_cast<std::uint32_t>(i)});
            cyRow += 24.0f;
        }
        DrawUiBtn(snap, outQuads, hitRects, crX + 12.0f, crY + 170.0f, 256.0f, 26.0f, "CONFIRM COMBINE RESULT",
                  UiHitKind::CombineResultConfirm, settings.selectedCombineCandidate, false, 0.16f, 0.38f, 0.24f);
    }

    // CGUIQuestPanel reward preview (RF_Online_415.bin.c sub_6FD7C0).
    if (snap.wave8.questReward.valid)
    {
        const QuestRewardPreviewUi& qr = snap.wave8.questReward;
        const float qrX = vpW * 0.5f - 150.0f;
        const float qrY = 330.0f;
        DrawWindowShell(snap, outQuads, hitRects, qrX, qrY, 300.0f, 174.0f,
                        qr.questTitle.empty() ? "QUEST REWARD PREVIEW" : qr.questTitle.substr(0, 28), 0xFFFFFFFFu);
        UiSystem::AppendText(outQuads, qrX + 12.0f, qrY + 30.0f, 5.5f, 8.5f,
                             std::format("DALANT: {}D   GOLD: {}G", qr.dalantReward, qr.goldReward), 0.96f, 0.88f,
                             0.42f, 1.0f);
        UiSystem::AppendText(outQuads, qrX + 12.0f, qrY + 46.0f, 5.5f, 8.5f,
                             std::format("EXP: +{:.1f}%   PVP: {}P", qr.expPct, qr.pvpReward), 0.76f, 0.94f, 0.88f,
                             1.0f);
        float itemY = qrY + 68.0f;
        for (std::size_t r = 0u; r < qr.rewardItems.size(); ++r)
        {
            if (qr.rewardItems[r].empty())
            {
                continue;
            }
            UiSystem::AppendText(outQuads, qrX + 12.0f, itemY, 5.0f, 8.0f,
                                 std::format("- {}", qr.rewardItems[r]).substr(0, 44), 0.90f, 0.94f, 0.98f, 1.0f);
            itemY += 16.0f;
        }
    }
}
} // namespace detail
} // namespace synaptix::ui
