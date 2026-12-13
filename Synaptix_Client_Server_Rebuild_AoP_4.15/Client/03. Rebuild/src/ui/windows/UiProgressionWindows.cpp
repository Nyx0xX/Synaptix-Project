#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <format>

namespace synaptix::ui
{
// CGUIItemUpgradeWindow bag scan & eligible material matching (RF_Online_415.bin.c sub_5EF3B0 / sub_5EE8D0).
UpgradeMaterialScanResult UiSystem::ScanUpgradeMaterials(std::span<const world::RpgItem> bagItems) noexcept
{
    UpgradeMaterialScanResult res{};
    const std::size_t count = std::min<std::size_t>(bagItems.size(), world::kInventorySlots);
    for (std::size_t i = 0u; i < count; ++i)
    {
        const world::RpgItem& item = bagItems[i];
        if (item.IsEmpty() || item.quantity == 0u || item.locked)
        {
            continue;
        }
        // Item.edf T17 (Resource): indices 0..15 are Talics; indices >= 16 (and T20 Booty) are upgrade Gems/Jewels.
        if (item.tableCode == 17u)
        {
            if (item.itemIndex < 16u)
            {
                res.talicBagSlots.push_back(static_cast<std::uint8_t>(i));
            }
            else
            {
                res.gemBagSlots.push_back(static_cast<std::uint8_t>(i));
            }
        }
        else if (item.tableCode == 20u)
        {
            res.gemBagSlots.push_back(static_cast<std::uint8_t>(i));
        }
    }

    res.eligible = !res.talicBagSlots.empty();
    if (res.eligible)
    {
        const std::uint32_t gemBoostSlots = static_cast<std::uint32_t>(std::min<std::size_t>(res.gemBagSlots.size(), 4u));
        res.feeDalant = 10000u + gemBoostSlots * 2500u;
    }
    return res;
}

// CEventItemCombineBoard multi-slot combine eligibility & output preview (RF_Online_415.bin.c sub_471250).
EventCombinePreviewUi UiSystem::EvaluateEventItemCombine(std::span<const world::RpgItem> slots, std::uint32_t feeDalant)
{
    EventCombinePreviewUi out{};
    out.requiredSlots = 2u;
    out.feeDalant = feeDalant;

    std::uint32_t validCount = 0u;
    bool hasLocked = false;
    for (const world::RpgItem& item : slots)
    {
        if (item.IsEmpty() || item.quantity == 0u)
        {
            continue;
        }
        if (item.locked)
        {
            hasLocked = true;
            continue;
        }
        ++validCount;
    }

    if (hasLocked)
    {
        out.eligible = false;
        out.outputLabel = "LOCKED MATERIAL IN SLOT";
        return out;
    }
    if (validCount < out.requiredSlots)
    {
        out.eligible = false;
        out.outputLabel = std::format("NEED {}+ EVENT ITEMS ({}/{})", out.requiredSlots, validCount, out.requiredSlots);
        return out;
    }
    if (validCount > 5u)
    {
        out.eligible = false;
        out.outputLabel = "TOO MANY COMBINE SLOTS (MAX 5)";
        return out;
    }

    out.eligible = true;
    out.outputLabel = std::format("EVENT COMBINE ({} ITEMS | FEE {}D)", validCount, feeDalant);
    return out;
}

namespace detail
{
void BuildProgressionWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                  std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    // 1. Progression Hub (CGUIClassInitializeWindow, CGUIPvpResetWindow, CGUICasteRewardWindow, CGUIAttackPartWindow)
    if (settings.showProgressionHub)
    {
        const float px = 24.0f;
        const float py = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, px, py, 276.0f, 196.0f, "PROGRESSION & SPECIALS", 27u);
        static constexpr const char* kTabs[4]{"INIT", "PVPRST", "CASTE", "ATKPT"};
        for (std::uint8_t t = 0u; t < 4u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, px + 8.0f + static_cast<float>(t) * 66.0f, py + 26.0f, 62.0f, 18.0f,
                      kTabs[t], UiHitKind::ProgressionTab, t, t == settings.activeProgressionTab, 0.14f, 0.18f, 0.26f);
        }
        static constexpr const char* kDesc[4]{
            "RESET CLASS & REFUND SKILL PT",
            "RESET PVP POINTS & RANKING",
            "CLAIM RACE CASTE RANK REWARD",
            "SELECT TARGET ATTACK PART",
        };
        static constexpr const char* kBtn[4]{"RESET CLASS", "RESET PVP", "CLAIM REWARD", "SET ATTACK PART"};
        const std::uint8_t tab = settings.activeProgressionTab % 4u;
        UiSystem::AppendText(outQuads, px + 12.0f, py + 60.0f, 5.5f, 8.5f, kDesc[tab], 0.90f, 0.94f, 0.98f, 1.0f);
        UiSystem::AppendText(outQuads, px + 12.0f, py + 84.0f, 5.5f, 8.5f,
                             std::format("PVP: {}  GP: {}", snap.pvpPoints, snap.goldPoints), 0.96f, 0.86f, 0.36f,
                             1.0f);
        DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 252.0f, 26.0f, kBtn[tab],
                  UiHitKind::ProgressionExecute, tab, false, 0.18f, 0.34f, 0.26f);
    }

    // 2. Extended Upgrade Hub (CGUIItemEnchantWindow, Gradeup, Levelup, Rankup, LeonCombine, Link, CombineResult)
    if (settings.showUpgradeExtHub)
    {
        const float ux = 308.0f;
        const float uy = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, ux, uy, 286.0f, 196.0f, "EXTENDED ITEM UPGRADE", 28u);
        static constexpr const char* kTabs[5]{"ENCH", "GRADE", "LVLUP", "RANK", "LEON"};
        for (std::uint8_t t = 0u; t < 5u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, ux + 8.0f + static_cast<float>(t) * 54.0f, uy + 26.0f, 50.0f, 18.0f,
                      kTabs[t], UiHitKind::UpgradeExtTab, t, t == settings.activeUpgradeExtTab, 0.14f, 0.18f, 0.26f);
        }
        UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ux + 14.0f, uy + 56.0f, 44.0f,
                                 44.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
        UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, ux + 70.0f, uy + 56.0f, 44.0f,
                                 44.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
        static constexpr const char* kModeLbl[5]{
            "ENCHANT / LINK ITEM",
            "ARMOR / WEAPON GRADE-UP",
            "RELIC / ITEM LEVEL-UP",
            "ITEM RANK-UP & RESULT",
            "LEON WEAPON COMBINE",
        };
        const std::uint8_t tab = settings.activeUpgradeExtTab % 5u;
        UiSystem::AppendText(outQuads, ux + 124.0f, uy + 68.0f, 5.5f, 8.5f, kModeLbl[tab], 0.92f, 0.95f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 158.0f, 262.0f, 26.0f, "EXECUTE UPGRADE",
                  UiHitKind::UpgradeExtExecute, tab, false, 0.34f, 0.24f, 0.14f);
    }
}
} // namespace detail
} // namespace synaptix::ui
