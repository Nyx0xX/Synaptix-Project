#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <format>
#include <limits>

namespace synaptix::ui
{
// CCashShopBoard purchase cart/gift/currency validation (RF_Online_415.bin.c sub_4A70E0).
CashShopCartValidation UiSystem::ValidateCashShopCart(std::uint64_t unitCashPrice, std::uint32_t quantity,
                                                      std::uint64_t playerCashBalance, bool isGift,
                                                      std::string_view recipientName) noexcept
{
    CashShopCartValidation out{};
    out.isGift = isGift;

    if (quantity == 0u)
    {
        out.failReason = "QUANTITY MUST BE GREATER THAN ZERO";
        return out;
    }

    const std::uint64_t qty64 = static_cast<std::uint64_t>(quantity);
    if (unitCashPrice > 0u && qty64 > (std::numeric_limits<std::uint64_t>::max() / unitCashPrice))
    {
        out.totalCashCost = std::numeric_limits<std::uint64_t>::max();
        out.failReason = "CART TOTAL OVERFLOW";
        return out;
    }
    out.totalCashCost = unitCashPrice * qty64;

    if (isGift)
    {
        const bool hasNonSpace = std::any_of(recipientName.begin(), recipientName.end(),
                                             [](unsigned char ch) { return ch > static_cast<unsigned char>(' '); });
        if (!hasNonSpace)
        {
            out.failReason = "GIFT RECIPIENT NAME REQUIRED";
            return out;
        }
    }

    if (playerCashBalance < out.totalCashCost)
    {
        out.failReason = "INSUFFICIENT CASH BALANCE";
        return out;
    }

    out.valid = true;
    return out;
}

// CGUICashShopBasketWindow basket total calculation (RF_Online_415.bin.c sub_65B630).
std::uint64_t UiSystem::ComputeCashShopBasketTotal(std::span<const CashShopBasketEntryUi> entries) noexcept
{
    std::uint64_t total = 0u;
    constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
    for (const CashShopBasketEntryUi& entry : entries)
    {
        const std::uint64_t lineTotal =
            static_cast<std::uint64_t>(entry.unitCash) * static_cast<std::uint64_t>(entry.quantity);
        if (total > kMax - lineTotal)
        {
            return kMax;
        }
        total += lineTotal;
    }
    return total;
}

// CGUICashLimitedEditionWindow stock & balance purchase check (RF_Online_415.bin.c sub_65D0F0).
bool UiSystem::CanPurchaseCashLimitedEdition(const CashLimitedEditionUi& item, std::uint64_t playerCash) noexcept
{
    return !item.soldOut && item.remainStock > 0u && playerCash >= static_cast<std::uint64_t>(item.unitCash);
}

// CCashShopBoard 3-slot coupon deduction clamped >= 0 (RF_Online_415.bin.c sub_4A6CF0 .c:223707, sub_4A6F90 .c:223774).
std::uint64_t UiSystem::ApplyCashShopCoupons(std::uint64_t basePrice,
                                             std::span<const CashCouponSlotUi> coupons) noexcept
{
    const std::size_t slotCount = std::min<std::size_t>(coupons.size(), 3u);
    std::uint64_t totalFixed = 0u;
    std::uint64_t totalPercent = 0u;
    constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
    for (std::size_t i = 0u; i < slotCount; ++i)
    {
        const CashCouponSlotUi& slot = coupons[i];
        if (slot.isPercent)
        {
            totalPercent += static_cast<std::uint64_t>(slot.value);
        }
        else
        {
            const std::uint64_t fixedVal = static_cast<std::uint64_t>(slot.value);
            totalFixed = (totalFixed > kMax - fixedVal) ? kMax : (totalFixed + fixedVal);
        }
    }

    std::uint64_t result = basePrice;
    if (totalPercent > 0u)
    {
        const std::uint64_t clampedPct = std::min<std::uint64_t>(totalPercent, 100u);
        const std::uint64_t pctDiscount =
            (result / 100u) * clampedPct + ((result % 100u) * clampedPct) / 100u;
        result = (pctDiscount >= result) ? 0u : (result - pctDiscount);
    }
    if (totalFixed > 0u)
    {
        result = (totalFixed >= result) ? 0u : (result - totalFixed);
    }
    return result;
}

namespace detail
{
void BuildSecurityAndShopWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                      std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));

    // 3. Exchange & Tax Hub (CGUIExchangeWindow, CGUIVendingMachineTaxRateWindow, ItemSale, AutoTakeItem, BuffGoodsList)
    if (settings.showExchangeAndTax)
    {
        const float ex = 308.0f;
        const float ey = 342.0f;
        DrawWindowShell(snap, outQuads, hitRects, ex, ey, 286.0f, 186.0f, "EXCHANGE / TAX / LOOT", 29u);
        static constexpr const char* kTabs[5]{"EXCH", "TAX", "SALE", "LOOT", "BUFFS"};
        for (std::uint8_t t = 0u; t < 5u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, ex + 8.0f + static_cast<float>(t) * 54.0f, ey + 26.0f, 50.0f, 18.0f,
                      kTabs[t], UiHitKind::ExchangeTab, t, t == settings.activeExchangeTab, 0.14f, 0.18f, 0.26f);
        }
        const std::uint8_t tab = settings.activeExchangeTab % 5u;
        if (tab == 0u)
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f, "DALANT <-> GOLD EXCHANGE", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 148.0f, 262.0f, 26.0f, "EXCHANGE 100K DALANT",
                      UiHitKind::ExchangeExecute, 0u, false, 0.16f, 0.36f, 0.24f);
        }
        else if (tab == 1u)
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f,
                                 std::format("UTS TAX RATE: {}%", static_cast<unsigned>(snap.utsTaxRatePct)), 0.90f,
                                 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 148.0f, 262.0f, 26.0f, "APPLY UTS TAX RATE",
                      UiHitKind::ExchangeExecute, 1u, false, 0.16f, 0.30f, 0.44f);
        }
        else if (tab == 2u)
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f, "QUICK ITEM SALE CONFIRM", 0.90f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 148.0f, 262.0f, 26.0f, "CONFIRM QUICK SALE",
                      UiHitKind::ExchangeExecute, 2u, false, 0.34f, 0.24f, 0.14f);
        }
        else if (tab == 3u)
        {
            // CGUIAutoTakeItemWindow per-grade/type filter checkboxes (RF_Online_415.bin.c sub_735290).
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 52.0f, 5.5f, 8.5f,
                                 std::format("AUTO-LOOT: {}", snap.autoLootEnabled ? "ENABLED" : "DISABLED"), 0.88f,
                                 0.96f, 0.88f, 1.0f);
            static constexpr const char* kFilterLabels[6]{"NORM", "RARE", "UNIQ", "ORE", "POT", "AMMO"};
            const bool snapFlags[6]{snap.wave8.autoTakeFilter.normal, snap.wave8.autoTakeFilter.rare,
                                    snap.wave8.autoTakeFilter.unique, snap.wave8.autoTakeFilter.ore,
                                    snap.wave8.autoTakeFilter.potion, snap.wave8.autoTakeFilter.ammo};
            for (std::uint32_t f = 0u; f < 6u; ++f)
            {
                const bool checked = ((settings.autoTakeFilterMask & (1u << f)) != 0u) && snapFlags[f];
                const float fx = ex + 12.0f + static_cast<float>(f % 3u) * 88.0f;
                const float fy = ey + 70.0f + static_cast<float>(f / 3u) * 32.0f;
                DrawUiBtn(snap, outQuads, hitRects, fx, fy, 82.0f, 24.0f,
                          std::format("{} {}", checked ? "[X]" : "[ ]", kFilterLabels[f]),
                          UiHitKind::AutoTakeFilterToggle, f, checked, 0.14f, 0.24f, 0.34f);
            }
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 148.0f, 262.0f, 26.0f, "TOGGLE AUTO-LOOT",
                      UiHitKind::ExchangeExecute, 3u, snap.autoLootEnabled, 0.16f, 0.34f, 0.48f);
        }
        else
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f, "BUFF GOODS CATALOG LIST", 0.90f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 148.0f, 262.0f, 26.0f, "REFRESH BUFF GOODS",
                      UiHitKind::ExchangeExecute, 4u, false, 0.16f, 0.34f, 0.48f);
        }
    }

    // 4. Security & Admin Popups (CGUILockLogin/Create/Change/Forget/Window, ChangePasswd, TrunkForget, CashAd/Event, ZoneMaster)
    if (settings.showSecurityHub)
    {
        const float sx = std::min(602.0f, vpW - 280.0f);
        const float sy = 342.0f;
        DrawWindowShell(snap, outQuads, hitRects, sx, sy, 268.0f, 186.0f, "SECURITY & PASSWORDS", 31u);
        static constexpr const char* kTabs[5]{"LOCK", "NEW", "CHGPW", "RESET", "CASH/ZM"};
        for (std::uint8_t t = 0u; t < 5u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, sx + 8.0f + static_cast<float>(t) * 51.0f, sy + 26.0f, 47.0f, 18.0f,
                      kTabs[t], UiHitKind::SecurityTab, t, t == settings.activeSecurityTab, 0.14f, 0.18f, 0.26f);
        }
        const std::uint8_t tab = settings.activeSecurityTab % 5u;
        UiSystem::AppendText(outQuads, sx + 12.0f, sy + 58.0f, 5.5f, 8.5f,
                             std::format("2ND PASS LOCK: {}", snap.secondPassLocked ? "LOCKED" : "OPEN"),
                             snap.secondPassLocked ? 0.96f : 0.45f, snap.secondPassLocked ? 0.45f : 0.96f, 0.45f,
                             1.0f);
        static constexpr const char* kBtn[5]{"UNLOCK 2ND PASS", "CREATE 2ND PASS", "CHANGE PASSWORD", "RESET TRUNK PW",
                                             "OPEN CASH / ZM"};
        DrawUiBtn(snap, outQuads, hitRects, sx + 12.0f, sy + 148.0f, 244.0f, 26.0f, kBtn[tab],
                  UiHitKind::SecurityExecute, tab, false, 0.20f, 0.28f, 0.44f);
    }

    // 5. CGUICashSetPlusEventWindow (RF_Online_415.bin.c sub_65AA40 / sub_659980).
    if (snap.wave8.cashSetPlus.active)
    {
        const CashSetPlusEventUi& ev = snap.wave8.cashSetPlus;
        const float cx = vpW * 0.5f - 144.0f;
        const float cy = 144.0f;
        DrawWindowShell(snap, outQuads, hitRects, cx, cy, 288.0f, 174.0f,
                        ev.eventTitle.empty() ? "CASH SET PLUS EVENT" : ev.eventTitle.substr(0, 28), 0xFFFFFFFFu);
        const std::uint8_t tiers = std::clamp<std::uint8_t>(ev.tierCount, 1u, 5u);
        const float tierW = (264.0f - static_cast<float>(tiers - 1u) * 4.0f) / static_cast<float>(tiers);
        for (std::uint8_t t = 0u; t < tiers; ++t)
        {
            const bool isSel = (t == settings.selectedCashSetTier) || (t == ev.selectedTier);
            DrawUiBtn(snap, outQuads, hitRects, cx + 12.0f + static_cast<float>(t) * (tierW + 4.0f), cy + 30.0f, tierW,
                      22.0f, std::format("T{}", static_cast<unsigned>(t + 1u)), UiHitKind::CashSetPlusClaim, t, isSel,
                      0.18f, 0.24f, 0.38f);
        }
        UiSystem::AppendText(outQuads, cx + 12.0f, cy + 66.0f, 5.5f, 8.5f,
                             ev.rewardSummary.empty() ? "SELECT TIER TO CLAIM BONUS"
                                                      : std::string_view(ev.rewardSummary).substr(0, 42),
                             0.94f, 0.92f, 0.72f, 1.0f);
        UiSystem::AppendText(outQuads, cx + 12.0f, cy + 92.0f, 5.5f, 8.5f,
                             ev.claimable ? "STATUS: REWARD READY" : "STATUS: IN PROGRESS",
                             ev.claimable ? 0.35f : 0.85f, ev.claimable ? 0.96f : 0.80f, 0.45f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, cx + 12.0f, cy + 136.0f, 264.0f, 26.0f, "CLAIM CASH SET BONUS",
                  UiHitKind::CashSetPlusClaim, settings.selectedCashSetTier, ev.claimable, 0.16f, 0.38f, 0.24f);
    }
}
} // namespace detail
} // namespace synaptix::ui
