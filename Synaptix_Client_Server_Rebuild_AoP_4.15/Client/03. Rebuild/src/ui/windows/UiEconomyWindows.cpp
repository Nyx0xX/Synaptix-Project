#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <format>
#include <limits>

namespace synaptix::ui
{
// CShopTradeBoard buy/sell cart subtotal, tax, total & summary preview (RF_Online_415.bin.c sub_4B6CB0 / sub_4B75D0).
ShopTradeCartPreview UiSystem::PreviewShopTradeCart(std::uint64_t unitDalant, std::uint32_t quantity,
                                                    std::uint8_t taxRatePct, bool isSell)
{
    ShopTradeCartPreview out{};
    const std::uint8_t clampedTax = std::min<std::uint8_t>(taxRatePct, 100u);
    out.taxRatePct = clampedTax;

    const std::uint64_t qty64 = static_cast<std::uint64_t>(quantity);
    if (unitDalant > 0u && qty64 > (std::numeric_limits<std::uint64_t>::max() / unitDalant))
    {
        out.subtotalDalant = std::numeric_limits<std::uint64_t>::max();
    }
    else
    {
        out.subtotalDalant = unitDalant * qty64;
    }

    out.taxDalant = (out.subtotalDalant / 100u) * static_cast<std::uint64_t>(clampedTax) +
                    ((out.subtotalDalant % 100u) * static_cast<std::uint64_t>(clampedTax)) / 100u;

    if (isSell)
    {
        out.totalDalant = (out.subtotalDalant >= out.taxDalant) ? (out.subtotalDalant - out.taxDalant) : 0u;
    }
    else
    {
        const std::uint64_t maxU64 = std::numeric_limits<std::uint64_t>::max();
        out.totalDalant =
            (out.subtotalDalant > maxU64 - out.taxDalant) ? maxU64 : (out.subtotalDalant + out.taxDalant);
    }

    out.summaryLine = std::format("{} x{} | SUB: {}D | TAX({}%): {}D | TOTAL: {}D", isSell ? "SELL" : "BUY", quantity,
                                  out.subtotalDalant, static_cast<unsigned>(clampedTax), out.taxDalant,
                                  out.totalDalant);
    return out;
}

// CVendingMachineBoard vending item detail, seller & price+tax tooltip formatter (RF_Online_415.bin.c sub_4BF040).
VendingBoardTooltipUi UiSystem::FormatVendingBoardTooltip(std::string_view itemName, std::string_view sellerName,
                                                          std::uint64_t priceDalant, std::uint8_t taxRatePct)
{
    VendingBoardTooltipUi out{};
    const std::uint8_t clampedTax = std::min<std::uint8_t>(taxRatePct, 100u);
    const std::uint64_t taxDalant = (priceDalant / 100u) * static_cast<std::uint64_t>(clampedTax) +
                                    ((priceDalant % 100u) * static_cast<std::uint64_t>(clampedTax)) / 100u;
    const std::uint64_t maxU64 = std::numeric_limits<std::uint64_t>::max();
    const std::uint64_t totalDalant = (priceDalant > maxU64 - taxDalant) ? maxU64 : (priceDalant + taxDalant);

    out.title = itemName.empty() ? "VENDING ITEM" : std::string(itemName);
    out.sellerLine = std::format("SELLER: {}", sellerName.empty() ? "UNKNOWN" : sellerName);
    out.priceTaxLine =
        std::format("PRICE: {}D (+{}% TAX = {}D)", priceDalant, static_cast<unsigned>(clampedTax), totalDalant);
    return out;
}

// Wave 11 item tooltip formatter covering localized prefix header (sub_41F150 .c:148501),
// price & currency mode 0..3 (sub_4201E0 .c:148963), MAU/unit-part (sub_424800 .c:150413),
// weapon/talic (sub_421860 .c:149471), radar/battery (sub_422240 .c:149740),
// equipment (sub_421570 .c:149399), ground-item (sub_4245A0 .c:150347),
// and 4 elemental resist lines (sub_41F000 .c:148442).
UiItemTooltip UiSystem::FormatWave11ItemTooltip(const Wave11TooltipInput& in)
{
    UiItemTooltip tip{};

    // Localized prefix header (sub_41F150 .c:148501).
    const std::string baseName = in.itemName.empty() ? "ITEM" : in.itemName;
    tip.title = in.prefixTag.empty() ? baseName : std::format("{} : {}", in.prefixTag, baseName);

    // Category classification across ground-item (sub_4245A0 .c:150347), MAU/unit-part (sub_424800 .c:150413),
    // weapon/talic (sub_421860 .c:149471), radar/battery (sub_422240 .c:149740), and equipment (sub_421570 .c:149399).
    const char* modeLabel = "GROUND";
    switch (in.mode)
    {
    case 0u: modeLabel = "BUY"; break;
    case 1u: modeLabel = "SELL"; break;
    case 2u: modeLabel = "REPAIR"; break;
    case 3u: modeLabel = "CASH"; break;
    default: modeLabel = "GROUND"; break;
    }

    const char* kindLabel = "EQUIPMENT";
    if (in.mode >= 4u)
    {
        kindLabel = "GROUND ITEM";
    }
    else if (in.ammo > 0u && in.maxDurability > 1u)
    {
        kindLabel = "MAU / UNIT PART";
    }
    else if (in.ammo > 0u)
    {
        kindLabel = "WEAPON / TALIC";
    }
    else if (in.maxDurability > 1u)
    {
        kindLabel = "EQUIPMENT / BATTERY";
    }
    tip.category = std::format("{} | {}", kindLabel, modeLabel);

    // Price & currency mode 0..3 (sub_4201E0 .c:148963); mode 0xFF / >=4 is ground-item inspect (sub_4245A0 .c:150347).
    switch (in.mode)
    {
    case 0u:
        tip.lines.push_back(std::format("BUY PRICE: {}D", in.price));
        break;
    case 1u:
        tip.lines.push_back(std::format("SELL PRICE: {}D", in.price));
        break;
    case 2u:
        tip.lines.push_back(std::format("REPAIR PRICE: {}D", in.price));
        break;
    case 3u:
        tip.lines.push_back(std::format("CASH PRICE: {} CASH", in.price));
        break;
    default:
        tip.lines.push_back("GROUND ITEM");
        break;
    }

    // Durability / radar battery charge (sub_421570 .c:149399, sub_422240 .c:149740, sub_424800 .c:150413).
    const std::uint32_t safeMaxDur = std::max<std::uint32_t>(1u, in.maxDurability);
    const std::uint32_t clampedDur = std::min(in.durability, safeMaxDur);
    const std::uint32_t durPct = static_cast<std::uint32_t>(
        (static_cast<std::uint64_t>(clampedDur) * 100u) / static_cast<std::uint64_t>(safeMaxDur));
    tip.lines.push_back(std::format("DURABILITY: {} / {} ({}%)", in.durability, safeMaxDur, durPct));

    // Weapon/talic & MAU unit ammo counter (sub_421860 .c:149471, sub_424800 .c:150413).
    if (in.ammo > 0u)
    {
        tip.lines.push_back(std::format("AMMO: {}", in.ammo));
    }

    // 4 elemental resist lines: Fire, Water, Terra, Wind (sub_41F000 .c:148442).
    static constexpr std::array<const char*, 4> kElemNames{"FIRE", "WATER", "TERRA", "WIND"};
    for (std::size_t i = 0u; i < in.elemResists.size(); ++i)
    {
        const int val = static_cast<int>(in.elemResists[i]);
        if (val > 0)
        {
            tip.lines.push_back(std::format("{} RESIST: +{}", kElemNames[i], val));
        }
        else
        {
            tip.lines.push_back(std::format("{} RESIST: {}", kElemNames[i], val));
        }
    }

    return tip;
}

namespace detail
{
void BuildEconomyWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));

    // 1. UTS / Auction House (CGUIVendingMachineWindow + CGUIVendingItemWindow: sub_6777B0 / sub_679960 / sub_676EF0 / sub_67C9B0)
    if (settings.showUtsMarket)
    {
        const float ux = 268.0f;
        const float uy = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, ux, uy, 272.0f, 240.0f, "UTS / AUCTION HOUSE", 20u);
        DrawUiBtn(snap, outQuads, hitRects, ux + 10.0f, uy + 26.0f, 122.0f, 18.0f, "BROWSE", UiHitKind::UtsTab, 0u,
                  settings.activeUtsTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, ux + 140.0f, uy + 26.0f, 122.0f, 18.0f, "SELL / REG", UiHitKind::UtsTab, 1u,
                  settings.activeUtsTab == 1u, 0.14f, 0.18f, 0.26f);

        if (settings.activeUtsTab == 0u)
        {
            static constexpr const char* kBrackets[6]{"1-20", "21-30", "31-40", "41-50", "51-60", "61-80"};
            for (std::uint32_t b = 0u; b < 6u; ++b)
            {
                DrawUiBtn(snap, outQuads, hitRects, ux + 8.0f + static_cast<float>(b) * 43.0f, uy + 48.0f, 40.0f,
                          16.0f, kBrackets[b], UiHitKind::VendingBracketSelect, b,
                          settings.activeVendingLevelBracket == b, 0.14f, 0.20f, 0.30f);
            }
            float ry = uy + 70.0f;
            for (std::size_t i = 0u; i < snap.utsListingsUi.size() && i < 5u; ++i)
            {
                const UtsListingUi& row = snap.utsListingsUi[i];
                const bool sel = (i == settings.selectedUtsIdx);
                if (sel)
                {
                    if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, ux + 8.0f, ry - 2.0f,
                                      256.0f, 22.0f, 0.70f, 0.85f, 1.0f, 0.85f))
                    {
                        UiSystem::AppendRect(outQuads, ux + 8.0f, ry - 2.0f, 256.0f, 22.0f, 0.20f, 0.30f, 0.48f, 0.88f);
                    }
                }
                UiSystem::AppendText(outQuads, ux + 12.0f, ry + 2.0f, 5.5f, 8.5f,
                                     std::format("{} - {}D", std::string_view(row.itemName).substr(0, 14),
                                                 row.priceDalant),
                                     0.94f, 0.95f, 0.98f, 1.0f);
                hitRects.push_back(UiHitRect{ux + 8.0f, ry - 2.0f, 256.0f, 22.0f, UiHitKind::UtsListingRow,
                                             static_cast<std::uint32_t>(i)});
                ry += 24.0f;
            }
            const std::uint32_t buyId = (settings.selectedUtsIdx < snap.utsListingsUi.size())
                                            ? snap.utsListingsUi[settings.selectedUtsIdx].listingId
                                            : 0u;
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 206.0f, 120.0f, 24.0f, "BUY ITEM", UiHitKind::UtsBuy,
                      buyId, false, 0.16f, 0.38f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, ux + 140.0f, uy + 206.0f, 120.0f, 24.0f, "CANCEL", UiHitKind::UtsCancel,
                      buyId, false, 0.36f, 0.16f, 0.18f);
        }
        else
        {
            UiSystem::AppendText(outQuads, ux + 12.0f, uy + 52.0f, 5.5f, 8.5f, "VENDING SLOTS (TAX: 5%)", 0.96f, 0.86f,
                                 0.36f, 1.0f);
            float syRow = uy + 70.0f;
            for (std::size_t i = 0u; i < snap.wave8.vendingSlots.size() && i < 4u; ++i)
            {
                const VendingItemSlotUi& vs = snap.wave8.vendingSlots[i];
                UiSystem::AppendText(outQuads, ux + 12.0f, syRow + 4.0f, 5.0f, 8.0f,
                                     std::format("S{}: {} ({}D)", static_cast<unsigned>(vs.slot),
                                                 vs.itemName.empty() ? "EMPTY" : vs.itemName.substr(0, 12),
                                                 vs.priceDalant),
                                     0.92f, 0.95f, 0.98f, 1.0f);
                DrawUiBtn(snap, outQuads, hitRects, ux + 206.0f, syRow, 54.0f, 20.0f, "REG",
                          UiHitKind::VendingSlotRegister, vs.slot, false, 0.16f, 0.34f, 0.48f);
                syRow += 26.0f;
            }
            if (snap.wave8.vendingSlots.empty())
            {
                UiSystem::AppendText(outQuads, ux + 12.0f, uy + 76.0f, 5.5f, 8.5f, "REGISTER SELECTED BAG ITEM", 0.90f,
                                     0.94f, 0.98f, 1.0f);
                DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 100.0f, 120.0f, 22.0f, "REG SLOT 0",
                          UiHitKind::VendingSlotRegister, 0u, false, 0.16f, 0.34f, 0.48f);
            }
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 206.0f, 248.0f, 24.0f, "REGISTER LISTING",
                      UiHitKind::UtsRegister, 0u, false, 0.16f, 0.34f, 0.48f);
        }
    }

    // 2. Craft / Hero Combine / Talic Mix (CGUIItemMakeWindow + CGUIItemCombineWindow + CGUIItemTalikMixingCombineWindow)
    if (settings.showItemCraft)
    {
        const float cx = 548.0f;
        const float cy = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, cx, cy, 256.0f, 206.0f, "CRAFT / COMBINE / TALIC", 21u);
        static constexpr const char* kCraftTabs[3]{"MAKE", "COMBINE", "TALIC"};
        for (std::uint8_t t = 0u; t < 3u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, cx + 10.0f + static_cast<float>(t) * 80.0f, cy + 26.0f, 74.0f, 18.0f,
                      kCraftTabs[t], UiHitKind::CraftTab, t, t == settings.activeCraftTab, 0.14f, 0.18f, 0.26f);
        }
        float ry = cy + 52.0f;
        std::size_t shown = 0u;
        for (std::size_t i = 0u; i < snap.craftRecipesUi.size() && shown < 4u; ++i)
        {
            const CraftRecipeUi& r = snap.craftRecipesUi[i];
            if (r.mode != settings.activeCraftTab)
            {
                continue;
            }
            const bool sel = (i == settings.selectedCraftIdx);
            if (sel)
            {
                if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::SocketState, 0u, 0u, cx + 8.0f, ry - 2.0f,
                                  240.0f, 22.0f, 0.70f, 0.85f, 1.0f, 0.85f))
                {
                    UiSystem::AppendRect(outQuads, cx + 8.0f, ry - 2.0f, 240.0f, 22.0f, 0.20f, 0.30f, 0.48f, 0.88f);
                }
            }
            UiSystem::AppendText(outQuads, cx + 12.0f, ry + 2.0f, 5.5f, 8.5f,
                                 std::format("{} ({}D)", std::string_view(r.name).substr(0, 16), r.feeDalant), 0.94f,
                                 0.95f, 0.98f, 1.0f);
            hitRects.push_back(UiHitRect{cx + 8.0f, ry - 2.0f, 240.0f, 22.0f, UiHitKind::CraftRecipeRow,
                                         static_cast<std::uint32_t>(i)});
            ry += 24.0f;
            ++shown;
        }
        const std::uint32_t recId = (settings.selectedCraftIdx < snap.craftRecipesUi.size())
                                        ? snap.craftRecipesUi[settings.selectedCraftIdx].recipeId
                                        : 0u;
        const char* actLbl = (settings.activeCraftTab == 0u)
                                 ? "MAKE ITEM"
                                 : ((settings.activeCraftTab == 1u) ? "COMBINE" : "MIX TALIC");
        DrawUiBtn(snap, outQuads, hitRects, cx + 12.0f, cy + 172.0f, 232.0f, 24.0f, actLbl, UiHitKind::CraftExecute,
                  recId, false, 0.28f, 0.24f, 0.14f);
    }

    // 3. Ore Processing (CGUIOreProcWindow)
    if (settings.showOreProc)
    {
        const float ox = vpW - 496.0f;
        const float oy = 192.0f;
        DrawWindowShell(snap, outQuads, hitRects, ox, oy, 244.0f, 164.0f, "ORE PROCESSING", 22u);
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, ox + 14.0f, oy + 38.0f, 44.0f, 44.0f))
        {
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ox + 14.0f, oy + 38.0f,
                                     44.0f, 44.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
        }
        UiSystem::AppendText(outQuads, ox + 22.0f, oy + 56.0f, 5.5f, 8.5f, "ORE", 0.95f, 0.88f, 0.45f, 1.0f);
        UiSystem::AppendText(outQuads, ox + 68.0f, oy + 44.0f, 5.5f, 8.5f,
                             std::format("QUEUED ORES: {}", snap.autoMiningOres), 0.90f, 0.95f, 0.98f, 1.0f);
        UiSystem::AppendText(outQuads, ox + 68.0f, oy + 62.0f, 5.5f, 8.5f, "OUTPUT: GEMS / TALICS", 0.72f, 0.88f,
                             0.95f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 12.0f, oy + 124.0f, 220.0f, 26.0f, "PROCESS ORE",
                  UiHitKind::OreProcExecute, 0u, false, 0.16f, 0.34f, 0.48f);
    }
}
} // namespace detail
} // namespace synaptix::ui
