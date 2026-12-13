#pragma once

#include "ui/UiSystem.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::ui::detail
{
struct ShopCatalogItem
{
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint64_t price = 0;
    const char* fallbackName = "ITEM";
};

inline constexpr std::array<ShopCatalogItem, 4> kShopCatalog{{
    {0u, 1u, 1200u, "ARMOR"},
    {4u, 1u, 800u, "WEAPON"},
    {17u, 1u, 250u, "POTION"},
    {18u, 1u, 500u, "ORE/GEM"},
}};

inline bool PointInRect(float x, float y, float rx, float ry, float rw, float rh) noexcept
{
    return x >= rx && y >= ry && x <= (rx + rw) && y <= (ry + rh);
}

inline const char* EquipSlotShortLabel(std::size_t idx) noexcept
{
    static constexpr const char* kLabels[8]{"HLM", "UPP", "LOW", "GLV", "BOT", "WPN", "SHD", "CLK"};
    return (idx < 8) ? kLabels[idx] : "EQP";
}

inline void AppendSkinSubRect(std::vector<render::UiQuadInstance>& out, const render::UiSkinAtlasInfo& atlas,
                              render::UiSkinPart part, float x, float y, float w, float h, float subU0, float subV0,
                              float subU1, float subV1, float r, float g, float b, float a, float fbR, float fbG,
                              float fbB, float fbA)
{
    if (out.size() >= render::kMaxUiQuadInstances || w <= 0.0f || h <= 0.0f)
    {
        return;
    }
    const std::size_t idx = static_cast<std::size_t>(part);
    if (!atlas.loaded || idx >= atlas.parts.size() || !atlas.parts[idx].valid)
    {
        UiSystem::AppendRect(out, x, y, w, h, fbR, fbG, fbB, fbA);
        return;
    }
    const render::UiSkinRect& rect = atlas.parts[idx];
    const float u0 = rect.u0 + (rect.u1 - rect.u0) * subU0;
    const float v0 = rect.v0 + (rect.v1 - rect.v0) * subV0;
    const float u1 = rect.u0 + (rect.u1 - rect.u0) * subU1;
    const float v1 = rect.v0 + (rect.v1 - rect.v0) * subV1;
    out.push_back(render::UiQuadInstance{x, y, w, h, u0, v0, u1, v1, r, g, b, a, 4u, rect.slice, 0u, 0u});
}

inline bool AppendSprite(std::vector<render::UiQuadInstance>& out, const HudSnapshot& snap,
                         render::UiSpriteSheet sheet, std::size_t act, std::size_t frm, float x, float y, float w,
                         float h, float r = 1.0f, float g = 1.0f, float b = 1.0f, float a = 1.0f)
{
    if (out.size() >= render::kMaxUiQuadInstances || snap.spriteAtlas == nullptr || w <= 0.0f || h <= 0.0f)
    {
        return false;
    }
    const render::UiSpriteRect* rect = snap.spriteAtlas->Find(sheet, act, frm);
    if (rect == nullptr)
    {
        return false;
    }
    out.push_back(render::UiQuadInstance{x, y, w, h, rect->u0, rect->v0, rect->u1, rect->v1, r, g, b, a, 4u,
                                         rect->slice, 0u, 0u});
    return true;
}

inline bool AppendSpriteSubRect(std::vector<render::UiQuadInstance>& out, const HudSnapshot& snap,
                                render::UiSpriteSheet sheet, std::size_t act, std::size_t frm, float x, float y,
                                float w, float h, float subU0, float subV0, float subU1, float subV1, float r = 1.0f,
                                float g = 1.0f, float b = 1.0f, float a = 1.0f)
{
    if (out.size() >= render::kMaxUiQuadInstances || snap.spriteAtlas == nullptr || w <= 0.0f || h <= 0.0f)
    {
        return false;
    }
    const render::UiSpriteRect* rect = snap.spriteAtlas->Find(sheet, act, frm);
    if (rect == nullptr)
    {
        return false;
    }
    const float u0 = rect->u0 + (rect->u1 - rect->u0) * subU0;
    const float v0 = rect->v0 + (rect->v1 - rect->v0) * subV0;
    const float u1 = rect->u0 + (rect->u1 - rect->u0) * subU1;
    const float v1 = rect->v0 + (rect->v1 - rect->v0) * subV1;
    out.push_back(render::UiQuadInstance{x, y, w, h, u0, v0, u1, v1, r, g, b, a, 4u, rect->slice, 0u, 0u});
    return true;
}

inline bool AppendSpriteNineSlice(std::vector<render::UiQuadInstance>& out, const HudSnapshot& snap,
                                  render::UiSpriteSheet sheet, std::size_t act, std::size_t frm, float x, float y,
                                  float w, float h, float borderPx, float r = 1.0f, float g = 1.0f, float b = 1.0f,
                                  float a = 1.0f)
{
    if (out.size() >= render::kMaxUiQuadInstances || snap.spriteAtlas == nullptr || w <= 0.0f || h <= 0.0f)
    {
        return false;
    }
    const render::UiSpriteRect* rect = snap.spriteAtlas->Find(sheet, act, frm);
    if (rect == nullptr)
    {
        return false;
    }
    if (rect->width == 0u || rect->height == 0u || borderPx <= 0.0f || w <= borderPx * 2.0f || h <= borderPx * 2.0f)
    {
        return AppendSprite(out, snap, sheet, act, frm, x, y, w, h, r, g, b, a);
    }
    const float bu = (std::min)(0.45f, borderPx / static_cast<float>(rect->width));
    const float bv = (std::min)(0.45f, borderPx / static_cast<float>(rect->height));
    const std::array<float, 4> xs{x, x + borderPx, x + w - borderPx, x + w};
    const std::array<float, 4> ys{y, y + borderPx, y + h - borderPx, y + h};
    const std::array<float, 4> us{0.0f, bu, 1.0f - bu, 1.0f};
    const std::array<float, 4> vs{0.0f, bv, 1.0f - bv, 1.0f};
    for (std::size_t row = 0u; row < 3u; ++row)
    {
        for (std::size_t col = 0u; col < 3u; ++col)
        {
            AppendSpriteSubRect(out, snap, sheet, act, frm, xs[col], ys[row], xs[col + 1u] - xs[col],
                                ys[row + 1u] - ys[row], us[col], vs[row], us[col + 1u], vs[row + 1u], r, g, b, a);
        }
    }
    return true;
}

inline bool AppendSpriteButton(std::vector<render::UiQuadInstance>& out, std::vector<UiHitRect>& hitRects,
                               const HudSnapshot& snap, render::UiSpriteSheet sheet, std::size_t act,
                               std::size_t frmN, std::size_t frmH, std::size_t frmP, float x, float y, float w, float h,
                               UiHitKind kind, std::uint32_t param, std::string_view label = {}, float fontW = 6.0f,
                               float fontH = 9.0f, float tintR = 1.0f, float tintG = 1.0f, float tintB = 1.0f,
                               float tintA = 1.0f)
{
    const bool hov = PointInRect(snap.pointer.mouseX, snap.pointer.mouseY, x, y, w, h);
    const bool pressed = hov && snap.pointer.lmbDown;
    const std::size_t frm = pressed ? frmP : (hov ? frmH : frmN);
    const bool drew = AppendSprite(out, snap, sheet, act, frm, x, y, w, h, tintR, tintG, tintB, tintA) ||
                      AppendSprite(out, snap, sheet, act, frmN, x, y, w, h, tintR, tintG, tintB, tintA);
    if (!drew)
    {
        return false;
    }
    if (!label.empty())
    {
        const float tw = UiSystem::MeasureTextWidth(label, fontW, fontH);
        const float tx = x + (std::max)(3.0f, (w - tw) * 0.5f);
        const float ty = y + (h - fontH) * 0.5f;
        UiSystem::AppendText(out, tx, ty, fontW, fontH, label, hov ? 1.0f : 0.96f, hov ? 0.95f : 0.96f,
                             hov ? 0.72f : 1.0f, 1.0f);
    }
    hitRects.push_back(UiHitRect{x, y, w, h, kind, param});
    return true;
}

inline void DrawUiBtn(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& outQuads,
                      std::vector<UiHitRect>& hitRects, float x, float y, float w, float h, std::string_view label,
                      UiHitKind kind, std::uint32_t param, bool active, float br, float bg, float bb)
{
    if (AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Common, 1u, active ? 1u : 0u, 1u, 2u, x, y,
                           w, h, kind, param, label, 5.5f, 8.5f, active ? 1.0f : 0.94f, active ? 0.96f : 0.94f,
                           active ? 0.84f : 0.98f, 1.0f))
    {
        return;
    }
    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;
    const bool hov = PointInRect(mx, my, x, y, w, h);
    const bool pressed = hov && snap.pointer.lmbDown;
    const render::UiSkinPart btnPart = pressed ? render::UiSkinPart::ButtonPressed
                                               : ((hov || active) ? render::UiSkinPart::ButtonHover
                                                                  : render::UiSkinPart::ButtonNormal);
    UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, btnPart, x, y, w, h, 5.0f, 1.0f, 1.0f, 1.0f, 0.96f,
                                  active ? br + 0.12f : br, active ? bg + 0.12f : bg, active ? bb + 0.14f : bb, 0.94f);
    const float tw = UiSystem::MeasureTextWidth(label, 5.5f, 8.5f);
    const float tx = x + std::max(3.0f, (w - tw) * 0.5f);
    UiSystem::AppendText(outQuads, tx, y + (h - 8.5f) * 0.5f, 5.5f, 8.5f, label, 0.96f, 0.96f, 0.99f, 1.0f);
    hitRects.push_back(UiHitRect{x, y, w, h, kind, param});
}

inline void WindowPos(const UiSettingsState& settings, std::uint32_t winId, float baseX, float baseY, float w,
                      float h, float vpW, float vpH, float& outX, float& outY) noexcept
{
    float x = baseX;
    float y = baseY;
    if (winId < settings.windowOffsets.size())
    {
        x += settings.windowOffsets[winId].dx;
        y += settings.windowOffsets[winId].dy;
    }
    outX = std::clamp(x, 4.0f, std::max(4.0f, vpW - w - 4.0f));
    outY = std::clamp(y, 4.0f, std::max(4.0f, vpH - h - 4.0f));
}

inline void DrawWindowShell(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& outQuads,
                            std::vector<UiHitRect>& hitRects, float wx, float wy, float ww, float wh,
                            std::string_view title, std::uint32_t closeId)
{
    if (!AppendSpriteNineSlice(outQuads, snap, render::UiSpriteSheet::Common, 12u, 5u, wx, wy, ww, wh, 10.0f, 1.0f,
                               1.0f, 1.0f, 0.96f))
    {
        UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, wx, wy, ww, wh, 10.0f,
                                      1.0f, 1.0f, 1.0f, 0.96f, 0.04f, 0.06f, 0.10f, 0.90f);
    }
    if (!AppendSpriteNineSlice(outQuads, snap, render::UiSpriteSheet::Common, 4u, 0u, wx + 2.0f, wy + 2.0f, ww - 4.0f,
                               22.0f, 6.0f, 1.0f, 1.0f, 1.0f, 0.98f))
    {
        UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowHeader, wx + 2.0f, wy + 2.0f,
                                      ww - 4.0f, 22.0f, 6.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.08f, 0.12f, 0.20f, 0.95f);
    }
    UiSystem::AppendText(outQuads, wx + 8.0f, wy + 8.0f, 6.0f, 9.0f, title, 0.95f, 0.88f, 0.45f, 1.0f);
    if (closeId < 36u)
    {
        hitRects.push_back(UiHitRect{wx, wy, std::max(16.0f, ww - 30.0f), 24.0f, UiHitKind::WindowTitleBar, closeId});
    }
    if (closeId != 0xFFFFFFFFu)
    {
        if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Common, 0u, 0u, 1u, 2u,
                                wx + ww - 28.0f, wy + 5.0f, 24.0f, 14.0f, UiHitKind::WindowClose, closeId))
        {
            DrawUiBtn(snap, outQuads, hitRects, wx + ww - 26.0f, wy + 5.0f, 18.0f, 16.0f, "X", UiHitKind::WindowClose,
                      closeId, false, 0.36f, 0.14f, 0.16f);
        }
    }
}

void BuildHudAndMinimapQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                             const std::deque<ChatLogLine>& chatHistory, const std::string& gmNoticeText,
                             float gmNoticeRemainingSec, bool chatInputFocused, std::span<const HotbarSlotState> hotbar,
                             std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                             std::optional<UiItemTooltip>& hoveredTooltip);

void BuildRpgWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                          std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                          std::optional<UiItemTooltip>& hoveredTooltip);

void BuildSocialWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                             std::span<const HotbarSlotState> hotbar, std::vector<render::UiQuadInstance>& outQuads,
                             std::vector<UiHitRect>& hitRects);

void BuildEndgameWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildEconomyWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildMapAndPvpWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildProgressionWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                  std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildSecurityAndShopWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                      std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildPoliticsAndEventWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                        std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildLegacyAndUtilityWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                       std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects);

void BuildWave7WindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                              std::optional<UiItemTooltip>& hoveredTooltip);
} // namespace synaptix::ui::detail
