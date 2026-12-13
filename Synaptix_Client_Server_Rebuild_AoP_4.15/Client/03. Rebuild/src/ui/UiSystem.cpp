#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include "core/Clock.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace synaptix::ui
{
UiSystem::UiSystem()
{
    // CGUIHotKeyBoard (sub_640C30): initialize 4 belts x 10 slots and sync active belt 0.
    for (std::size_t b = 0; b < hotbarBelts_.size(); ++b)
    {
        for (std::size_t i = 0; i < hotbarBelts_[b].size(); ++i)
        {
            hotbarBelts_[b][i].abilityId = static_cast<std::uint16_t>(b * 10u + i + 1u);
            hotbarBelts_[b][i].label = (b == 0u) ? std::format("F{}", i + 1u) : std::format("B{}F{}", b + 1u, i + 1u);
        }
    }
    activeBelt_ = 0u;
    hotbar_ = hotbarBelts_[0];
}

void UiSystem::PushChatMessage(std::uint8_t channel, std::string_view sender, std::string_view text)
{
    if (chatHistory_.size() >= 64)
    {
        chatHistory_.pop_front();
    }
    chatHistory_.push_back(ChatLogLine{channel, std::string(sender), std::string(text)});
}

void UiSystem::ShowGmNotice(std::string_view text, float durationSec)
{
    gmNoticeText_.assign(text);
    gmNoticeRemainingSec_ = std::max(0.5f, durationSec);
}

void UiSystem::ConfigureHotbarSlot(std::size_t index, std::uint16_t abilityId, std::string_view label)
{
    if (index < hotbar_.size())
    {
        hotbar_[index].abilityId = abilityId;
        hotbar_[index].label.assign(label);
        const std::size_t belt = static_cast<std::size_t>(activeBelt_ % hotbarBelts_.size());
        hotbarBelts_[belt][index] = hotbar_[index];
    }
}

void UiSystem::OnHotkey(UiHotkey key) noexcept
{
    switch (key)
    {
    case UiHotkey::ToggleChatInput:
        chatInputFocused_ = !chatInputFocused_;
        break;
    case UiHotkey::ToggleMinimap:
        settings_.showMinimap = !settings_.showMinimap;
        break;
    case UiHotkey::ToggleSettings:
        settings_.open = !settings_.open;
        break;
    case UiHotkey::ToggleInventory:
        settings_.showInventory = !settings_.showInventory;
        break;
    case UiHotkey::ToggleQuestLog:
        settings_.showQuestLog = !settings_.showQuestLog;
        break;
    case UiHotkey::TogglePartyGuild:
        settings_.showPartyGuild = !settings_.showPartyGuild;
        break;
    case UiHotkey::ToggleChipWarHud:
        settings_.showChipWarHud = !settings_.showChipWarHud;
        break;
    case UiHotkey::ToggleCharSheet:
        settings_.showCharSheet = !settings_.showCharSheet;
        break;
    case UiHotkey::ToggleShop:
        settings_.showShop = !settings_.showShop;
        break;
    case UiHotkey::ToggleBank:
        settings_.showBank = !settings_.showBank;
        break;
    case UiHotkey::ToggleUpgrade:
        settings_.showUpgrade = !settings_.showUpgrade;
        break;
    case UiHotkey::ToggleTrade:
        settings_.showTrade = !settings_.showTrade;
        break;
    case UiHotkey::ToggleNpcDialog:
        settings_.showNpcDialog = !settings_.showNpcDialog;
        break;
    case UiHotkey::ToggleRaceSpecials:
        settings_.showRaceSpecials = !settings_.showRaceSpecials;
        break;
    case UiHotkey::ToggleSkillForce:
        settings_.showSkillForce = !settings_.showSkillForce;
        break;
    case UiHotkey::ToggleGuildWindow:
        settings_.showGuildWindow = !settings_.showGuildWindow;
        break;
    case UiHotkey::ToggleBuddyList:
        settings_.showBuddyList = !settings_.showBuddyList;
        break;
    case UiHotkey::ToggleMailBox:
        settings_.showMailBox = !settings_.showMailBox;
        break;
    case UiHotkey::TogglePatriarchVote:
        settings_.showPatriarchVote = !settings_.showPatriarchVote;
        break;
    case UiHotkey::ToggleClassChange:
        settings_.showClassChange = !settings_.showClassChange;
        break;
    case UiHotkey::ToggleDungeonGate:
        settings_.showDungeonGate = !settings_.showDungeonGate;
        break;
    case UiHotkey::ToggleBuffShop:
        settings_.showBuffShop = !settings_.showBuffShop;
        break;
    case UiHotkey::ToggleAutoMining:
        settings_.showAutoMining = !settings_.showAutoMining;
        break;
    case UiHotkey::ToggleUnitControl:
        settings_.showUnitControl = !settings_.showUnitControl;
        break;
    case UiHotkey::ToggleUtsMarket:
        settings_.showUtsMarket = !settings_.showUtsMarket;
        break;
    case UiHotkey::ToggleItemCraft:
        settings_.showItemCraft = !settings_.showItemCraft;
        break;
    case UiHotkey::ToggleOreProc:
        settings_.showOreProc = !settings_.showOreProc;
        break;
    case UiHotkey::ToggleWorldMap:
        settings_.showWorldMap = !settings_.showWorldMap;
        break;
    case UiHotkey::ToggleTargetContext:
        settings_.showTargetContext = !settings_.showTargetContext;
        break;
    case UiHotkey::TogglePvpRanking:
        settings_.showPvpRanking = !settings_.showPvpRanking;
        break;
    case UiHotkey::ToggleBattleHud:
        settings_.showBattleHud = !settings_.showBattleHud;
        break;
    case UiHotkey::ToggleProgressionHub:
        settings_.showProgressionHub = !settings_.showProgressionHub;
        break;
    case UiHotkey::ToggleUpgradeExtHub:
        settings_.showUpgradeExtHub = !settings_.showUpgradeExtHub;
        break;
    case UiHotkey::ToggleExchangeAndTax:
        settings_.showExchangeAndTax = !settings_.showExchangeAndTax;
        break;
    case UiHotkey::TogglePoliticsExt:
        settings_.showPoliticsExt = !settings_.showPoliticsExt;
        break;
    case UiHotkey::ToggleSecurityHub:
        settings_.showSecurityHub = !settings_.showSecurityHub;
        break;
    case UiHotkey::ToggleDebugOverlay:
        settings_.showDebugOverlay = !settings_.showDebugOverlay;
        break;
    case UiHotkey::ToggleUtilityHub:
        settings_.showUtilityHub = !settings_.showUtilityHub;
        break;
    case UiHotkey::ToggleEmoteExpPanel:
        settings_.showEmoteExpPanel = !settings_.showEmoteExpPanel;
        break;
    case UiHotkey::TabTarget:
        break;
    default:
        {
            const std::size_t idx = static_cast<std::size_t>(key) - static_cast<std::size_t>(UiHotkey::Hotbar0);
            if (idx < hotbar_.size())
            {
                lastActivatedSlot_ = static_cast<std::uint8_t>(idx);
            }
        }
        break;
    }
}

void UiSystem::Step(float dtSeconds, const world::CombatSystem* combat)
{
    if (dtSeconds > 0.0f && gmNoticeRemainingSec_ > 0.0f)
    {
        gmNoticeRemainingSec_ = std::max(0.0f, gmNoticeRemainingSec_ - dtSeconds);
        if (gmNoticeRemainingSec_ <= 0.0f)
        {
            gmNoticeText_.clear();
        }
    }
    if (combat != nullptr)
    {
        const auto syncBeltCooldowns = [&](std::array<HotbarSlotState, 10>& belt)
        {
            for (HotbarSlotState& slot : belt)
            {
                slot.cooldownRemainingSec = combat->CooldownRemaining(slot.abilityId);
                if (slot.cooldownRemainingSec > slot.cooldownTotalSec)
                {
                    slot.cooldownTotalSec = slot.cooldownRemainingSec;
                }
                else if (slot.cooldownRemainingSec <= 0.0f)
                {
                    slot.cooldownTotalSec = 0.0f;
                }
            }
        };
        syncBeltCooldowns(hotbar_);
        const std::size_t activeIdx = static_cast<std::size_t>(activeBelt_ % hotbarBelts_.size());
        hotbarBelts_[activeIdx] = hotbar_;
        for (std::size_t b = 0; b < hotbarBelts_.size(); ++b)
        {
            if (b != activeIdx)
            {
                syncBeltCooldowns(hotbarBelts_[b]);
            }
        }
    }
}

void UiSystem::AppendRect(std::vector<render::UiQuadInstance>& out, float x, float y, float w, float h, float r,
                          float g, float b, float a)
{
    if (out.size() >= render::kMaxUiQuadInstances)
    {
        return;
    }
    out.push_back(render::UiQuadInstance{x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, r, g, b, a, 0u, 0u, 0u, 0u});
}

float UiSystem::MeasureTextWidth(std::string_view text, float charW, float charH) noexcept
{
    (void)charW;
    const auto& metrics = render::GetFontGlyphMetrics();
    const float effH = std::max(charH * 1.85f, 16.0f);
    float width = 0.0f;
    for (const char rawCh : text)
    {
        const unsigned char ch = static_cast<unsigned char>(rawCh);
        if (ch >= 32u && ch < 128u)
        {
            width += effH * metrics[ch - 32u].advanceRatio;
        }
        else
        {
            width += effH * metrics[0].advanceRatio;
        }
    }
    return width;
}

void UiSystem::AppendText(std::vector<render::UiQuadInstance>& out, float x, float y, float charW, float charH,
                          std::string_view text, float r, float g, float b, float a)
{
    (void)charW;
    const auto& metrics = render::GetFontGlyphMetrics();
    const float effH = std::max(charH * 1.85f, 16.0f);
    const float drawY = y - (effH - charH) * 0.35f;
    float cx = x;
    for (const char rawCh : text)
    {
        if (out.size() >= render::kMaxUiQuadInstances)
        {
            break;
        }
        const unsigned char ch = static_cast<unsigned char>(rawCh);
        if (ch >= 32u && ch < 128u)
        {
            const render::FontGlyphMetric& m = metrics[ch - 32u];
            if (ch != ' ')
            {
                out.push_back(render::UiQuadInstance{cx, drawY, effH * m.widthRatio, effH, m.u0, m.v0, m.u1, m.v1, r,
                                                     g, b, a, 1u, 0u, 0u, 0u});
            }
            cx += effH * m.advanceRatio;
        }
        else
        {
            cx += effH * metrics[0].advanceRatio;
        }
    }
}

void UiSystem::AppendIcon(std::vector<render::UiQuadInstance>& out, float x, float y, float w, float h,
                          std::uint32_t iconIndex, std::uint32_t gridCols, std::uint32_t gridRows)
{
    if (out.size() >= render::kMaxUiQuadInstances)
    {
        return;
    }
    const std::uint32_t cols = std::max<std::uint32_t>(1u, gridCols);
    const std::uint32_t rows = std::max<std::uint32_t>(1u, gridRows);
    const std::uint32_t tile = iconIndex % (cols * rows);
    const float col = static_cast<float>(tile % cols);
    const float row = static_cast<float>(tile / cols);
    const float invCols = 1.0f / static_cast<float>(cols);
    const float invRows = 1.0f / static_cast<float>(rows);
    const float u0 = col * invCols;
    const float v0 = row * invRows;
    const float u1 = (col + 1.0f) * invCols;
    const float v1 = (row + 1.0f) * invRows;
    out.push_back(
        render::UiQuadInstance{x, y, w, h, u0, v0, u1, v1, 1.0f, 1.0f, 1.0f, 1.0f, 2u, 0u, 0u, 0u});
}

void UiSystem::AppendSkinQuad(std::vector<render::UiQuadInstance>& out, const render::UiSkinAtlasInfo& atlas,
                              render::UiSkinPart part, float x, float y, float w, float h, float r, float g, float b,
                              float a, float fbR, float fbG, float fbB, float fbA)
{
    if (out.size() >= render::kMaxUiQuadInstances || w <= 0.0f || h <= 0.0f)
    {
        return;
    }
    const std::size_t idx = static_cast<std::size_t>(part);
    if (!atlas.loaded || idx >= atlas.parts.size() || !atlas.parts[idx].valid)
    {
        AppendRect(out, x, y, w, h, fbR, fbG, fbB, fbA);
        return;
    }
    const render::UiSkinRect& rect = atlas.parts[idx];
    out.push_back(
        render::UiQuadInstance{x, y, w, h, rect.u0, rect.v0, rect.u1, rect.v1, r, g, b, a, 4u, rect.slice, 0u, 0u});
}

void UiSystem::AppendSkinNineSlice(std::vector<render::UiQuadInstance>& out, const render::UiSkinAtlasInfo& atlas,
                                   render::UiSkinPart part, float x, float y, float w, float h, float borderPx,
                                   float r, float g, float b, float a, float fbR, float fbG, float fbB, float fbA)
{
    if (out.size() >= render::kMaxUiQuadInstances || w <= 0.0f || h <= 0.0f)
    {
        return;
    }
    const std::size_t idx = static_cast<std::size_t>(part);
    if (!atlas.loaded || idx >= atlas.parts.size() || !atlas.parts[idx].valid)
    {
        AppendRect(out, x, y, w, h, fbR, fbG, fbB, fbA);
        return;
    }
    const render::UiSkinRect& rect = atlas.parts[idx];
    if (rect.width <= 4u || rect.height <= 4u || borderPx <= 0.5f)
    {
        AppendSkinQuad(out, atlas, part, x, y, w, h, r, g, b, a, fbR, fbG, fbB, fbA);
        return;
    }
    const float bx = std::min(borderPx, w * 0.45f);
    const float by = std::min(borderPx, h * 0.45f);
    const float du = (rect.u1 - rect.u0) * std::min(0.40f, borderPx / static_cast<float>(rect.width));
    const float dv = (rect.v1 - rect.v0) * std::min(0.40f, borderPx / static_cast<float>(rect.height));

    const float xs[4]{x, x + bx, x + w - bx, x + w};
    const float ys[4]{y, y + by, y + h - by, y + h};
    const float us[4]{rect.u0, rect.u0 + du, rect.u1 - du, rect.u1};
    const float vs[4]{rect.v0, rect.v0 + dv, rect.v1 - dv, rect.v1};

    for (int row = 0; row < 3; ++row)
    {
        const float ch = ys[row + 1] - ys[row];
        if (ch <= 0.0f)
        {
            continue;
        }
        for (int col = 0; col < 3; ++col)
        {
            const float cw = xs[col + 1] - xs[col];
            if (cw <= 0.0f || out.size() >= render::kMaxUiQuadInstances)
            {
                continue;
            }
            out.push_back(render::UiQuadInstance{
                xs[col], ys[row], cw, ch, us[col], vs[row], us[col + 1], vs[row + 1], r, g, b, a, 4u, rect.slice, 0u,
                0u});
        }
    }
}

UiBuildMetrics UiSystem::BuildFrameQuads(const HudSnapshot& snap,
                                         std::vector<render::UiQuadInstance>& outQuads) const
{
    const std::uint64_t t0 = core::Clock::NowNanoseconds();
    outQuads.clear();
    hitRects_.clear();
    UiBuildMetrics metrics{};

    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));

    // CGUILoadingWindow (RF_Online_415.bin.c sub_73A5D0 / sub_73A8D0 / sub_73AA80)
    if (snap.wave7.loading.active)
    {
        const float p01 = std::clamp(snap.wave7.loading.progress01, 0.0f, 1.0f);
        const std::string_view mapTitle =
            snap.wave7.loading.mapTitle.empty() ? std::string_view("LOADING ZONE...") : snap.wave7.loading.mapTitle;
        const std::string_view tipText =
            snap.wave7.loading.tipText.empty() ? std::string_view("SYNAPTIX 4.15 LOADING...") : snap.wave7.loading.tipText;
        if (snap.hasLoadingBackdrop)
        {
            outQuads.push_back(
                render::UiQuadInstance{0.0f, 0.0f, vpW, vpH, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 5u, 0u, 0u, 0u});
            if (snap.hasMapLoadingFrame)
            {
                outQuads.push_back(render::UiQuadInstance{0.0f, 0.0f, vpW, vpH, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                                          0.32f, 9u, 0u, 0u, 0u});
            }
            AppendRect(outQuads, 0.0f, vpH - 148.0f, vpW, 148.0f, 0.02f, 0.04f, 0.08f, 0.82f);
            AppendRect(outQuads, 0.0f, vpH - 148.0f, vpW, 2.0f, 0.25f, 0.72f, 0.98f, 0.90f);

            const float lx = 48.0f;
            const float ly = vpH - 128.0f;
            const float lw = std::max(200.0f, vpW - 96.0f);
            AppendText(outQuads, lx, ly, 9.0f, 14.0f, mapTitle, 0.98f, 0.90f, 0.45f, 1.0f);
            const std::string pctLabel = std::format("LOADING {}%", static_cast<int>(p01 * 100.0f + 0.5f));
            const float pctW = MeasureTextWidth(pctLabel, 7.5f, 11.0f);
            AppendText(outQuads, lx + lw - pctW, ly + 2.0f, 7.5f, 11.0f, pctLabel, 0.55f, 0.92f, 1.0f, 1.0f);

            AppendRect(outQuads, lx, ly + 32.0f, lw, 16.0f, 0.08f, 0.11f, 0.18f, 0.95f);
            AppendRect(outQuads, lx + 2.0f, ly + 34.0f, (lw - 4.0f) * p01, 12.0f, 0.20f, 0.78f, 1.0f, 0.98f);
            AppendRect(outQuads, lx + 2.0f, ly + 34.0f, (lw - 4.0f) * p01, 3.0f, 0.70f, 0.96f, 1.0f, 0.95f);
            AppendText(outQuads, lx, ly + 62.0f, 6.5f, 10.0f, tipText, 0.88f, 0.94f, 0.98f, 1.0f);
        }
        else
        {
            AppendRect(outQuads, 0.0f, 0.0f, vpW, vpH, 0.03f, 0.05f, 0.09f, 0.94f);
            const float lw = std::min(560.0f, vpW - 40.0f);
            const float lx = (vpW - lw) * 0.5f;
            const float ly = vpH * 0.5f - 60.0f;
            detail::DrawWindowShell(snap, outQuads, hitRects_, lx, ly, lw, 120.0f, mapTitle, 0xFFFFFFFFu);
            AppendRect(outQuads, lx + 20.0f, ly + 44.0f, lw - 40.0f, 18.0f, 0.12f, 0.14f, 0.20f, 0.95f);
            AppendRect(outQuads, lx + 22.0f, ly + 46.0f, (lw - 44.0f) * p01, 14.0f, 0.22f, 0.68f, 0.98f, 0.98f);
            AppendText(outQuads, lx + 20.0f, ly + 74.0f, 5.5f, 8.5f, tipText, 0.88f, 0.94f, 0.98f, 1.0f);
        }
        metrics.totalQuads = static_cast<std::uint32_t>(outQuads.size());
        metrics.buildMs = static_cast<double>(core::Clock::NowNanoseconds() - t0) * 1e-6;
        return metrics;
    }

    if (screen_ != UiScreen::InGameHud)
    {
        BuildLobbyQuads(snap, outQuads);
        metrics.totalQuads = static_cast<std::uint32_t>(outQuads.size());
        metrics.buildMs = static_cast<double>(core::Clock::NowNanoseconds() - t0) * 1e-6;
        return metrics;
    }

    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;
    std::optional<UiItemTooltip> hoveredTooltip;

    BuildNameplatesAndPopups(snap, outQuads, metrics.nameplatesProjected);
    detail::BuildHudAndMinimapQuads(snap, settings_, chatHistory_, gmNoticeText_, gmNoticeRemainingSec_,
                                    chatInputFocused_, hotbar_, outQuads, hitRects_, hoveredTooltip);
    detail::BuildRpgWindowsQuads(snap, settings_, outQuads, hitRects_, hoveredTooltip);
    detail::BuildSocialWindowsQuads(snap, settings_, hotbar_, outQuads, hitRects_);
    detail::BuildEndgameWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildEconomyWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildMapAndPvpWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildProgressionWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildSecurityAndShopWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildPoliticsAndEventWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildLegacyAndUtilityWindowsQuads(snap, settings_, outQuads, hitRects_);
    detail::BuildWave7WindowsQuads(snap, settings_, outQuads, hitRects_, hoveredTooltip);

    // Floating Drag Ghost & Clamped .EDF Item Tooltip
    if (drag_.active && mx >= 0.0f && my >= 0.0f)
    {
        if (!detail::AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 7u, 8u, mx + 6.0f, my + 6.0f, 96.0f,
                                  22.0f))
        {
            AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, mx + 6.0f, my + 6.0f, 96.0f, 22.0f,
                           1.0f, 1.0f, 1.0f, 0.94f, 0.16f, 0.24f, 0.38f, 0.90f);
        }
        AppendText(outQuads, mx + 10.0f, my + 12.0f, 5.5f, 8.5f, std::string_view(drag_.label).substr(0, 15), 1.0f,
                   0.95f, 0.65f, 1.0f);
    }
    else if (hoveredTooltip.has_value() && mx >= 0.0f && my >= 0.0f)
    {
        const float tw = 248.0f;
        const float th = 42.0f + static_cast<float>(hoveredTooltip->lines.size()) * 14.0f;
        const float tx = std::clamp(mx + 14.0f, 4.0f, std::max(4.0f, vpW - tw - 4.0f));
        const float ty = std::clamp(my + 14.0f, 4.0f, std::max(4.0f, vpH - th - 4.0f));
        if (!detail::AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 12u, 5u, tx, ty, tw, th, 0.96f, 0.96f,
                                  0.96f, 0.95f))
        {
            AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, tx, ty, tw, th, 8.0f, 1.0f,
                                1.0f, 1.0f, 0.96f, 0.04f, 0.06f, 0.10f, 0.95f);
        }
        AppendText(outQuads, tx + 8.0f, ty + 8.0f, 6.0f, 9.5f, std::string_view(hoveredTooltip->title).substr(0, 36),
                   1.0f, 0.88f, 0.36f, 1.0f);
        AppendText(outQuads, tx + 8.0f, ty + 22.0f, 5.5f, 8.0f,
                   std::string_view(hoveredTooltip->category).substr(0, 38), 0.62f, 0.86f, 0.96f, 1.0f);
        float ly = ty + 36.0f;
        for (const std::string& line : hoveredTooltip->lines)
        {
            if (line.find('<') != std::string::npos)
            {
                const std::vector<TooltipColorSpan> spans = ParseRichTooltipMarkup(line);
                float sx = tx + 8.0f;
                std::size_t remainingChars = 38u;
                for (const TooltipColorSpan& span : spans)
                {
                    if (remainingChars == 0u)
                    {
                        break;
                    }
                    const std::string_view seg = std::string_view(span.text).substr(0, remainingChars);
                    AppendText(outQuads, sx, ly, 5.5f, 8.0f, seg, span.r, span.g, span.b, span.a);
                    sx += static_cast<float>(seg.size()) * 5.5f;
                    remainingChars -= seg.size();
                }
            }
            else
            {
                float lr = 0.90f;
                float lg = 0.92f;
                float lb = 0.96f;
                if (line.rfind("[+", 0) == 0)
                {
                    lr = 0.35f;
                    lg = 0.96f;
                    lb = 0.45f;
                }
                else if (line.rfind("[-", 0) == 0)
                {
                    lr = 0.98f;
                    lg = 0.35f;
                    lb = 0.35f;
                }
                AppendText(outQuads, tx + 8.0f, ly, 5.5f, 8.0f, std::string_view(line).substr(0, 38), lr, lg, lb,
                           1.0f);
            }
            ly += 14.0f;
        }
    }

    metrics.totalQuads = static_cast<std::uint32_t>(outQuads.size());
    metrics.buildMs = static_cast<double>(core::Clock::NowNanoseconds() - t0) * 1e-6;
    return metrics;
}

// Rich-text <font color=#RRGGBB>...</font> parser (RF_Online_415.bin.c sub_62F560).
std::vector<TooltipColorSpan> UiSystem::ParseRichTooltipMarkup(std::string_view markup)
{
    struct ColorRgba
    {
        float r = 0.92f;
        float g = 0.94f;
        float b = 0.98f;
        float a = 1.0f;
    };

    const auto iequalsPrefix = [](std::string_view s, std::string_view prefix) noexcept -> bool
    {
        if (s.size() < prefix.size())
        {
            return false;
        }
        for (std::size_t i = 0; i < prefix.size(); ++i)
        {
            const int a = std::tolower(static_cast<unsigned char>(s[i]));
            const int b = std::tolower(static_cast<unsigned char>(prefix[i]));
            if (a != b)
            {
                return false;
            }
        }
        return true;
    };

    const auto hexVal = [](char c) noexcept -> int
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };

    const auto parseColorAttr = [&](std::string_view tagBody, ColorRgba fallback) noexcept -> ColorRgba
    {
        for (std::size_t i = 0; i + 6u <= tagBody.size(); ++i)
        {
            if (iequalsPrefix(tagBody.substr(i), "color="))
            {
                std::size_t p = i + 6u;
                while (p < tagBody.size() && (tagBody[p] == ' ' || tagBody[p] == '"' || tagBody[p] == '\''))
                {
                    ++p;
                }
                if (p < tagBody.size() && tagBody[p] == '#')
                {
                    ++p;
                }
                else if (p + 1u < tagBody.size() && tagBody[p] == '0' &&
                         (tagBody[p + 1u] == 'x' || tagBody[p + 1u] == 'X'))
                {
                    p += 2u;
                }
                if (p + 6u <= tagBody.size())
                {
                    int nibbles[6]{};
                    bool ok = true;
                    for (int k = 0; k < 6; ++k)
                    {
                        nibbles[k] = hexVal(tagBody[p + static_cast<std::size_t>(k)]);
                        if (nibbles[k] < 0)
                        {
                            ok = false;
                            break;
                        }
                    }
                    if (ok)
                    {
                        const float r = static_cast<float>((nibbles[0] << 4) | nibbles[1]) / 255.0f;
                        const float g = static_cast<float>((nibbles[2] << 4) | nibbles[3]) / 255.0f;
                        const float b = static_cast<float>((nibbles[4] << 4) | nibbles[5]) / 255.0f;
                        return ColorRgba{r, g, b, 1.0f};
                    }
                }
                break;
            }
        }
        return fallback;
    };

    std::vector<TooltipColorSpan> out;
    std::vector<ColorRgba> colorStack;
    colorStack.push_back(ColorRgba{});
    std::string current;

    const auto flushCurrent = [&]()
    {
        if (!current.empty())
        {
            const ColorRgba c = colorStack.back();
            out.push_back(TooltipColorSpan{std::move(current), c.r, c.g, c.b, c.a});
            current.clear();
        }
    };

    std::size_t i = 0u;
    while (i < markup.size())
    {
        if (markup[i] == '<')
        {
            const std::size_t closePos = markup.find('>', i + 1u);
            if (closePos != std::string_view::npos)
            {
                const std::string_view tag = markup.substr(i + 1u, closePos - i - 1u);
                if (iequalsPrefix(tag, "font") &&
                    (tag.size() == 4u || tag[4] == ' ' || tag[4] == '\t'))
                {
                    flushCurrent();
                    colorStack.push_back(parseColorAttr(tag.substr(4u), colorStack.back()));
                    i = closePos + 1u;
                    continue;
                }
                if (iequalsPrefix(tag, "/font"))
                {
                    flushCurrent();
                    if (colorStack.size() > 1u)
                    {
                        colorStack.pop_back();
                    }
                    i = closePos + 1u;
                    continue;
                }
            }
        }
        current.push_back(markup[i]);
        ++i;
    }
    flushCurrent();
    return out;
}

// SkillForce.edf ability tooltip formatter (RF_Online_415.bin.c sub_6237A0 / sub_62B5C0).
UiItemTooltip UiSystem::FormatSkillForceTooltip(const SkillForceTooltipInput& input)
{
    UiItemTooltip tip{};
    const std::string baseName = input.name.empty() ? std::format("SKILL #{}", input.abilityId) : input.name;
    tip.title = std::format("{} LV.{}", baseName, static_cast<unsigned>(input.level));
    tip.category = std::format("MASTERY TIER {} | ID {}", static_cast<unsigned>(input.masteryTier), input.abilityId);
    if (input.fpCost > 0u || input.spCost > 0u)
    {
        tip.lines.push_back(std::format("COST: FP {}  SP {}", input.fpCost, input.spCost));
    }
    tip.lines.push_back(std::format("CAST: {:.1f}s  CD: {:.1f}s", std::max(0.0f, input.castTimeSec),
                                    std::max(0.0f, input.cooldownSec)));
    if (input.rangeMeters > 0.0f)
    {
        tip.lines.push_back(std::format("RANGE: {:.1f}m", input.rangeMeters));
    }
    if (!input.effectSummary.empty())
    {
        tip.lines.push_back(std::format("EFFECT: {}", input.effectSummary));
    }
    return tip;
}

// MAU / Unit Frame tooltip formatter (RF_Online_415.bin.c sub_629AD0).
UiItemTooltip UiSystem::FormatMauUnitTooltip(const MauUnitTooltipInput& input)
{
    UiItemTooltip tip{};
    tip.title = input.frameName.empty() ? "MAU UNIT" : input.frameName;
    tip.category = "MAU UNIT FRAME";
    tip.lines.push_back(std::format("HP: {} / {}", input.hp, std::max<std::uint32_t>(1u, input.maxHp)));
    tip.lines.push_back(std::format("ATK: {}  DEF: {}", input.attack, input.defense));
    tip.lines.push_back(std::format("AMMO: {} / {}", input.ammo, std::max<std::uint32_t>(1u, input.maxAmmo)));
    tip.lines.push_back(std::format("BOOSTER: {:.1f}s", std::max(0.0f, input.boosterSec)));
    if (input.repairFeeDalant > 0u)
    {
        tip.lines.push_back(std::format("REPAIR FEE: {}D", input.repairFeeDalant));
    }
    return tip;
}

// Animus / Guard Tower / Trap tooltip formatter (RF_Online_415.bin.c sub_62C4D0).
UiItemTooltip UiSystem::FormatAnimusTowerTooltip(const AnimusTowerTooltipInput& input)
{
    const char* kindLabel = "SUMMON";
    switch (input.kind)
    {
    case 0u: kindLabel = "ANIMUS"; break;
    case 1u: kindLabel = "GUARD TOWER"; break;
    case 2u: kindLabel = "TRAP"; break;
    default: break;
    }

    UiItemTooltip tip{};
    const std::string baseName = input.name.empty() ? std::string(kindLabel) : input.name;
    tip.title = std::format("{} LV.{}", baseName, static_cast<unsigned>(input.level));
    tip.category = kindLabel;
    tip.lines.push_back(std::format("HP: {} / {}", input.hp, std::max<std::uint32_t>(1u, input.maxHp)));
    if (input.kind == 0u || input.fp > 0u || input.maxFp > 1u)
    {
        tip.lines.push_back(std::format("FP: {} / {}", input.fp, std::max<std::uint32_t>(1u, input.maxFp)));
    }
    tip.lines.push_back(std::format("ATK: {}", input.attack));
    if (!input.deployReq.empty())
    {
        tip.lines.push_back(std::format("REQ: {}", input.deployReq));
    }
    return tip;
}

// Special item / talic / upgrade / elemental modifier expander (RF_Online_415.bin.c sub_622D00 / sub_624590).
std::vector<std::string> UiSystem::ExpandSpecialItemModifiers(const world::RpgItem& item,
                                                              const data::ItemTables* tables)
{
    std::vector<std::string> lines;
    const std::uint8_t upg = world::RpgSystems::UnpackUpgradeLevel(item.upgradeBits);
    const std::uint8_t socks = world::RpgSystems::UnpackSocketCount(item.upgradeBits);

    if (upg > 0u || socks > 0u)
    {
        std::array<std::uint8_t, 14> talicCounts{};
        const std::uint8_t slotLimit = std::min<std::uint8_t>(socks, 7u);
        for (std::uint8_t s = 0u; s < slotLimit; ++s)
        {
            const std::uint8_t talic = world::RpgSystems::UnpackTalicAt(item.upgradeBits, s);
            if (talic < talicCounts.size())
            {
                ++talicCounts[talic];
            }
        }
        if (talicCounts[0] > 0u) lines.push_back(std::format("[+{}% ATK] KEEN x{}", talicCounts[0] * 10u, talicCounts[0]));
        if (talicCounts[1] > 0u) lines.push_back(std::format("[+{}% CRIT] DESTRUCTION x{}", talicCounts[1] * 5u, talicCounts[1]));
        if (talicCounts[2] > 0u) lines.push_back(std::format("[+{}% VAMPIRE] DARKNESS x{}", talicCounts[2] * 4u, talicCounts[2]));
        if (talicCounts[3] > 0u) lines.push_back(std::format("[+{}% STUN] CHAOS x{}", talicCounts[3] * 5u, talicCounts[3]));
        if (talicCounts[4] > 0u) lines.push_back(std::format("[+{} RNG] HATRED x{}", talicCounts[4] * 10u, talicCounts[4]));
        if (talicCounts[5] > 0u) lines.push_back(std::format("[+{}% DEF] FAVOR x{}", talicCounts[5] * 10u, talicCounts[5]));
        if (talicCounts[6] > 0u) lines.push_back(std::format("[+{}% DEBUFF RES] WISDOM x{}", talicCounts[6] * 6u, talicCounts[6]));
        if (talicCounts[7] > 0u) lines.push_back(std::format("[+{} FIRE RES] SACRED FIRE x{}", talicCounts[7] * 8u, talicCounts[7]));
        if (talicCounts[8] > 0u) lines.push_back(std::format("[+{} WATER RES] BELIEF x{}", talicCounts[8] * 8u, talicCounts[8]));
        if (talicCounts[9] > 0u) lines.push_back(std::format("[+{} TERRA RES] GUARD x{}", talicCounts[9] * 8u, talicCounts[9]));
        if (talicCounts[10] > 0u) lines.push_back(std::format("[+{} WIND RES] GLORY x{}", talicCounts[10] * 8u, talicCounts[10]));
        if (talicCounts[11] > 0u) lines.push_back(std::format("[+{} ACC] GRACE x{}", talicCounts[11] * 5u, talicCounts[11]));
        if (talicCounts[12] > 0u) lines.push_back(std::format("[+{} DODGE] MERCY x{}", talicCounts[12] * 5u, talicCounts[12]));
        if (talicCounts[13] > 0u) lines.push_back(std::format("[+{}% HP/FP REC] RESTORATION x{}", talicCounts[13] * 5u, talicCounts[13]));
    }

    if (tables != nullptr)
    {
        const data::ItemBaseInfo info = tables->ReadItemInfo(item.tableCode, item.itemIndex);
        if (info.valid)
        {
            if (info.itemGrade > 0u)
            {
                lines.push_back(std::format("GRADE: TIER {} ({} SLOTS)", info.itemGrade, info.upgradeSlots));
            }
            if (info.element >= 0 && info.element <= 3)
            {
                static constexpr const char* kElemNames[4]{"FIRE", "WATER", "TERRA", "WIND"};
                lines.push_back(std::format("ELEMENT: {}", kElemNames[info.element]));
            }
            if (info.elemResist[0] != 0 || info.elemResist[1] != 0 || info.elemResist[2] != 0 ||
                info.elemResist[3] != 0)
            {
                lines.push_back(std::format("RES F:{} W:{} T:{} A:{}", info.elemResist[0], info.elemResist[1],
                                            info.elemResist[2], info.elemResist[3]));
            }
            if (info.attackDelayMs != 0)
            {
                lines.push_back(std::format("ATK DELAY: {}ms", info.attackDelayMs));
            }
        }
        if (item.tableCode == 17u)
        {
            const data::ResourceItemInfo res = tables->ReadResourceInfo(item.itemIndex);
            if (res.valid && res.upgradeEffectCount > 0u)
            {
                static constexpr const char* kEffectNames[12]{
                    "HP%", "FP%", "SP%", "ATK%", "DEF%", "CRIT", "DODGE", "VAMPIRE", "MOVESPD", "RANGE", "CASTSPD",
                    "OPT"};
                const std::uint8_t count = std::min<std::uint8_t>(res.upgradeEffectCount, 10u);
                for (std::uint8_t idx = 0u; idx < count; ++idx)
                {
                    const data::ResourceUpgradeEffect& eff = res.effects[idx];
                    if (eff.effectCode == 0xFFu)
                    {
                        continue;
                    }
                    const char* effName = (eff.effectCode < 11u) ? kEffectNames[eff.effectCode] : kEffectNames[11];
                    lines.push_back(std::format("[+{:.1f}] {} (E{})", eff.valueA, effName,
                                                static_cast<unsigned>(eff.effectCode)));
                }
            }
        }
    }
    return lines;
}

// Packed item/skill ID (a2 >> 28) -> .spr icon sheet page & 8x8 (col, row) cell resolver (RF_Online_415.bin.c sub_747400).
PackedIconCellUi UiSystem::ResolvePackedIconCell(std::uint32_t packedId) noexcept
{
    PackedIconCellUi out{};
    if (packedId == 0u)
    {
        return out;
    }
    out.sheetPage = static_cast<std::uint8_t>((packedId >> 28u) & 0x0Fu);
    out.cellIndex = packedId & 0x3Fu; // 8x8 = 64 cells per sheet page
    out.col = static_cast<std::uint8_t>(out.cellIndex % 8u);
    out.row = static_cast<std::uint8_t>(out.cellIndex / 8u);
    out.valid = true;
    return out;
}

// CChatBubble channel color table (1..0x22) in 0xAARRGGBB format (RF_Online_415.bin.c sub_44CB40).
std::uint32_t UiSystem::ResolveChatBubbleColorArgb(std::uint8_t channel) noexcept
{
    switch (channel)
    {
    case 1u:  return 0xFFFFFFFFu; // Normal: white
    case 2u:  return 0xFF55AAFFu; // Party: blue
    case 3u:  return 0xFF44EE66u; // Guild: green
    case 4u:  return 0xFFFF66EEu; // Whisper: magenta
    case 5u:  return 0xFFFF5533u; // System / Notice: red-orange
    case 6u:  return 0xFFFFCC33u; // Race / Nation: gold
    case 7u:  return 0xFF66EEFFu; // Trade / Market: cyan
    case 8u:  return 0xFF88FF99u; // Guild Alliance: light green
    case 9u:
    case 10u: return 0xFFFFD700u; // Archon / Patriarch: gold
    case 11u:
    case 12u:
    case 13u:
    case 14u:
    case 15u: return 0xFFFF3333u; // GM / Emergency Notice: red
    default:
        break;
    }
    if (channel >= 16u && channel <= 20u)
    {
        return 0xFF66BBFFu; // Extended party/squad: blue
    }
    if (channel >= 21u && channel <= 25u)
    {
        return 0xFFEE77FFu; // Extended whisper/PM: magenta
    }
    if (channel >= 26u && channel <= 30u)
    {
        return 0xFFFFCC44u; // Extended race/archon shout: gold
    }
    if (channel >= 31u && channel <= 0x22u)
    {
        return 0xFFFF4422u; // Extended GM/notice (0x1F..0x22): red-orange
    }
    return 0xFFFFFFFFu;
}

// CBoardObject inspect/weapon/armor/skill tooltips
// (RF_Online_415.bin.c sub_41F6E0, sub_4230E0, sub_422C90, sub_41FB80).
UiItemTooltip UiSystem::FormatBoardObjectInspectTooltip(std::uint8_t kind, std::string_view title,
                                                        std::uint32_t statA, std::uint32_t statB)
{
    UiItemTooltip tip{};
    switch (kind)
    {
    case 1u: // sub_4230E0: Weapon ATK tooltip
        tip.title = title.empty() ? "WEAPON" : std::string(title);
        tip.category = "WEAPON";
        tip.lines.push_back(std::format("ATK: {} - {}", statA, statB));
        break;
    case 2u: // sub_422C90: Armor DEF tooltip
        tip.title = title.empty() ? "ARMOR" : std::string(title);
        tip.category = "ARMOR";
        tip.lines.push_back(std::format("DEF: {}  DUR: {}", statA, statB));
        break;
    case 3u: // sub_41FB80: Skill/Force tooltip
        tip.title = title.empty() ? "SKILL / FORCE" : std::string(title);
        tip.category = "SKILL / FORCE";
        tip.lines.push_back(std::format("FP COST: {}  COOLDOWN: {}s", statA, statB));
        break;
    case 0u: // sub_41F6E0: Generic inspect tooltip
    default:
        tip.title = title.empty() ? "INSPECT" : std::string(title);
        tip.category = "INSPECT";
        tip.lines.push_back(std::format("STAT A: {}  STAT B: {}", statA, statB));
        break;
    }
    return tip;
}
} // namespace synaptix::ui
