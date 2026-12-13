#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace synaptix::ui
{
NameplateStyleArgB UiSystem::ResolveNameplateColor(std::uint8_t relationKind, bool isParty, bool isGuild,
                                                   bool isStealthed, bool isWanted) noexcept
{
    // Native RF 4.15 nameplate ARGB priority (RF_Online_415.bin.c sub_451F10 / sub_4520F0):
    // 1. Stealthed enemy suppressed/dimmed; 2. Wanted PK -> Crimson; 3. Party -> Bright Blue;
    // 4. Guild -> Emerald Green; 5. Enemy/Monster -> Red; 6. NPC -> Gold; 7. Ally -> Cyan/White.
    if (isStealthed)
    {
        return {0.55f, 0.55f, 0.65f, 0.45f};
    }
    if (isWanted)
    {
        return {1.0f, 0.12f, 0.18f, 1.0f};
    }
    if (isParty)
    {
        return {0.25f, 0.62f, 1.0f, 1.0f};
    }
    if (isGuild)
    {
        return {0.25f, 0.92f, 0.42f, 1.0f};
    }
    switch (relationKind)
    {
    case 1u: return {0.96f, 0.22f, 0.22f, 1.0f}; // Monster / Hostile
    case 2u: return {1.0f, 0.86f, 0.24f, 1.0f};  // NPC
    case 3u: return {0.30f, 0.90f, 1.0f, 1.0f};  // Same-race ally
    default: return {0.95f, 0.95f, 0.98f, 1.0f};
    }
}

std::uint8_t UiSystem::ResolvePvpGradeBadgeTier(std::uint8_t grade) noexcept
{
    // Native RF 4.15 PvP rank tier (RF_Online_415.bin.c sub_419760 / sub_451A10): grade / 16.
    return static_cast<std::uint8_t>(grade / 16u);
}

namespace detail
{
namespace
{
void UnpackArgb(std::uint32_t argb, float& r, float& g, float& b, float& a) noexcept
{
    a = static_cast<float>((argb >> 24) & 0xFFu) / 255.0f;
    r = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
    g = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
    b = static_cast<float>(argb & 0xFFu) / 255.0f;
}
} // namespace

void BuildWave7WindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                              std::optional<UiItemTooltip>& hoveredTooltip)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));
    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;

    // 1. 2-Layer Guild Emblem (sub_451AC0 / sub_40A960) & PvP Grade Badge (sub_419760 / sub_451A10) on Player Frame
    if (snap.wave7.guildEmblem.valid)
    {
        float br = 0.0f, bg = 0.0f, bb = 0.0f, ba = 1.0f;
        float fr = 1.0f, fg = 1.0f, fb = 1.0f, fa = 1.0f;
        UnpackArgb(snap.wave7.guildEmblem.bgColor, br, bg, bb, ba);
        UnpackArgb(snap.wave7.guildEmblem.fgColor, fr, fg, fb, fa);
        UiSystem::AppendRect(outQuads, 268.0f, 18.0f, 18.0f, 18.0f, br, bg, bb, ba);
        UiSystem::AppendRect(outQuads, 272.0f, 22.0f, 10.0f, 10.0f, fr, fg, fb, fa);
    }
    if (snap.wave7.pvpGrade > 0u)
    {
        const std::uint8_t tier = UiSystem::ResolvePvpGradeBadgeTier(snap.wave7.pvpGrade);
        UiSystem::AppendRect(outQuads, 244.0f, 18.0f, 20.0f, 14.0f, 0.16f, 0.20f, 0.32f, 0.92f);
        UiSystem::AppendText(outQuads, 246.0f, 21.0f, 5.0f, 8.0f, std::format("R{}", static_cast<unsigned>(tier)),
                             1.0f, 0.86f, 0.25f, 1.0f);
    }

    // 2. 16-State Minimap Radar Taxonomy (sub_453760 w/ stealth suppression 16) + Rich Minimap Hover Tooltip (sub_6D10C0)
    if (settings.showMinimap && !snap.wave7.minimapBlips.empty())
    {
        const float mapX = vpW - 176.0f;
        const float mapY = 16.0f;
        const float rcx = mapX + 80.0f;
        const float rcy = mapY + 71.0f;
        const float halfExtent = std::max(10.0f, snap.minimapWorldHalfExtent);
        const float scaleX = 72.0f / halfExtent;
        const float scaleY = 63.0f / halfExtent;

        for (const MinimapBlipUi& blip : snap.wave7.minimapBlips)
        {
            if (blip.kind == MinimapRadarBlipKind::None ||
                blip.kind == MinimapRadarBlipKind::StealthedSuppressed)
            {
                continue;
            }
            const float dx = (blip.worldX - snap.localPos.x) * scaleX;
            const float dy = -(blip.worldZ - snap.localPos.z) * scaleY;
            const float px = std::clamp(rcx + dx, mapX + 6.0f, mapX + 152.0f);
            const float py = std::clamp(rcy + dy, mapY + 6.0f, mapY + 134.0f);

            float r = 0.30f, g = 0.90f, b = 1.0f;
            switch (blip.kind)
            {
            case MinimapRadarBlipKind::PartyMember: r = 0.20f; g = 0.60f; b = 1.0f; break;
            case MinimapRadarBlipKind::GuildMember: r = 0.25f; g = 0.95f; b = 0.45f; break;
            case MinimapRadarBlipKind::EnemyPlayer:
            case MinimapRadarBlipKind::Monster:
            case MinimapRadarBlipKind::BossMonster: r = 0.98f; g = 0.22f; b = 0.22f; break;
            case MinimapRadarBlipKind::Npc:
            case MinimapRadarBlipKind::MerchantNpc: r = 1.0f; g = 0.84f; b = 0.22f; break;
            case MinimapRadarBlipKind::Portal: r = 0.72f; g = 0.42f; b = 1.0f; break;
            case MinimapRadarBlipKind::ControlChip:
            case MinimapRadarBlipKind::HolyKeeper: r = 1.0f; g = 0.55f; b = 0.15f; break;
            default: break;
            }
            UiSystem::AppendRect(outQuads, px - 2.0f, py - 2.0f, 4.0f, 4.0f, r, g, b, 1.0f);
            if (!blip.label.empty() && PointInRect(mx, my, px - 5.0f, py - 5.0f, 10.0f, 10.0f))
            {
                UiItemTooltip mTip{};
                mTip.title = blip.label;
                mTip.category = "MINIMAP RADAR";
                mTip.lines.push_back(std::format("POS: ({:.0f}, {:.0f})", blip.worldX, blip.worldZ));
                hoveredTooltip = std::move(mTip);
            }
        }
    }

    // 3. World-Map Party/Guild Blips (sub_453990)
    if (settings.showWorldMap && settings.activeWorldMapTab == 0u && !snap.wave7.minimapBlips.empty())
    {
        const float wx = vpW * 0.5f - 160.0f;
        const float wy = 112.0f;
        const float halfExtent = std::max(10.0f, snap.minimapWorldHalfExtent);
        for (const MinimapBlipUi& blip : snap.wave7.minimapBlips)
        {
            if (blip.kind != MinimapRadarBlipKind::PartyMember &&
                blip.kind != MinimapRadarBlipKind::GuildMember &&
                blip.kind != MinimapRadarBlipKind::Portal)
            {
                continue;
            }
            const float nx = std::clamp(0.5f + (blip.worldX - snap.localPos.x) / (2.0f * halfExtent), 0.05f, 0.95f);
            const float nz = std::clamp(0.5f - (blip.worldZ - snap.localPos.z) / (2.0f * halfExtent), 0.05f, 0.95f);
            const float bx = wx + 16.0f + nx * 288.0f;
            const float by = wy + 56.0f + nz * 128.0f;
            const bool isParty = (blip.kind == MinimapRadarBlipKind::PartyMember);
            const bool isGuild = (blip.kind == MinimapRadarBlipKind::GuildMember);
            UiSystem::AppendRect(outQuads, bx - 3.0f, by - 3.0f, 6.0f, 6.0f, isParty ? 0.25f : (isGuild ? 0.25f : 0.78f),
                                 isParty ? 0.62f : (isGuild ? 0.95f : 0.45f), isParty ? 1.0f : (isGuild ? 0.45f : 1.0f),
                                 1.0f);
        }
    }

    // 4. Target Mob Hover Tooltip (sub_64E580) & Live Buff-Icon Bar
    if (snap.targetUi.hasTarget && PointInRect(mx, my, 308.0f, 16.0f, 224.0f, 44.0f))
    {
        const TargetMobDetailUi& det = snap.wave7.targetMobDetail;
        if (!det.raceName.empty() || !det.gradeName.empty() || !det.elementalWeakness.empty() ||
            !det.activeDebuffs.empty())
        {
            UiItemTooltip mobTip{};
            mobTip.title = snap.targetUi.label.empty() ? std::format("TARGET #{}", snap.targetUi.serial)
                                                       : snap.targetUi.label;
            mobTip.category = det.gradeName.empty() ? "TARGET INFO" : det.gradeName;
            if (!det.raceName.empty()) mobTip.lines.push_back(std::format("RACE: {}", det.raceName));
            if (!det.elementalWeakness.empty())
                mobTip.lines.push_back(std::format("WEAKNESS: {}", det.elementalWeakness));
            for (std::size_t i = 0u; i < det.activeDebuffs.size() && i < 3u; ++i)
            {
                mobTip.lines.push_back(std::format("DEBUFF: {}", det.activeDebuffs[i]));
            }
            hoveredTooltip = std::move(mobTip);
        }
    }
    if (!snap.wave7.activeBuffs.empty())
    {
        float bx = 308.0f;
        const float by = 66.0f;
        for (std::size_t i = 0u; i < snap.wave7.activeBuffs.size() && i < 8u; ++i)
        {
            const ActiveBuffIconUi& bf = snap.wave7.activeBuffs[i];
            UiSystem::AppendRect(outQuads, bx - 1.0f, by - 1.0f, 24.0f, 24.0f, bf.isDebuff ? 0.95f : 0.30f,
                                 bf.isDebuff ? 0.22f : 0.78f, bf.isDebuff ? 0.22f : 0.95f, 0.95f);
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, bx, by, 22.0f, 22.0f,
                                     1.0f, 1.0f, 1.0f, 0.96f, 0.12f, 0.16f, 0.24f, 0.92f);
            if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
            {
                UiSystem::AppendIcon(outQuads, bx + 2.0f, by + 2.0f, 18.0f, 18.0f,
                                     bf.iconIndex % snap.iconAtlasCount, snap.iconGridCols, snap.iconGridRows);
            }
            if (bf.remainingSec > 0.0f)
            {
                UiSystem::AppendText(outQuads, bx + 2.0f, by + 13.0f, 4.5f, 7.0f,
                                     std::format("{}", static_cast<unsigned>(std::ceil(bf.remainingSec))), 1.0f,
                                     0.95f, 0.55f, 1.0f);
            }
            if (PointInRect(mx, my, bx, by, 22.0f, 22.0f) && !bf.name.empty())
            {
                UiItemTooltip bTip{};
                bTip.title = bf.name;
                bTip.category = bf.isDebuff ? "DEBUFF" : "ACTIVE BUFF";
                bTip.lines.push_back(std::format("REMAINING: {:.1f}S", bf.remainingSec));
                hoveredTooltip = std::move(bTip);
            }
            bx += 26.0f;
        }
    }

    // 5. Full Options Panel Extension (CGUIOptionWindow sub_6D9440 / sub_6DB900)
    if (settings.open && settings.activeOptionsTab == 0u)
    {
        const float ox = vpW * 0.5f - 124.0f;
        const float oy = vpH * 0.5f + 102.0f;
        DrawWindowShell(snap, outQuads, hitRects, ox, oy, 248.0f, 140.0f, "GRAPHICS & SOCIAL BLOCKS", 0xFFFFFFFFu);
        UiSystem::AppendText(outQuads, ox + 10.0f, oy + 28.0f, 5.0f, 8.0f,
                             std::format("GAMMA:{:.1f} SHD:{} FOG:{} SCL:{:.1f}", snap.wave7.optionsExt.gamma,
                                         static_cast<unsigned>(snap.wave7.optionsExt.shadowDetail),
                                         static_cast<unsigned>(snap.wave7.optionsExt.weatherFogLod),
                                         snap.wave7.optionsExt.uiScale),
                             0.90f, 0.94f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 10.0f, oy + 46.0f, 52.0f, 20.0f, "GAM+", UiHitKind::OptionSettingDelta,
                  0u, false, 0.14f, 0.22f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 68.0f, oy + 46.0f, 52.0f, 20.0f, "SHD+", UiHitKind::OptionSettingDelta,
                  1u, false, 0.14f, 0.22f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 126.0f, oy + 46.0f, 52.0f, 20.0f, "FOG+",
                  UiHitKind::OptionSettingDelta, 2u, false, 0.14f, 0.22f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 184.0f, oy + 46.0f, 52.0f, 20.0f, "SCL+",
                  UiHitKind::OptionSettingDelta, 3u, false, 0.14f, 0.22f, 0.34f);

        DrawUiBtn(snap, outQuads, hitRects, ox + 10.0f, oy + 76.0f, 110.0f, 22.0f,
                  snap.wave7.optionsExt.blockWhisper ? "BLK WHISP: ON" : "BLK WHISP: OFF", UiHitKind::OptionBlockFlag,
                  0u, snap.wave7.optionsExt.blockWhisper, 0.16f, 0.24f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 126.0f, oy + 76.0f, 110.0f, 22.0f,
                  snap.wave7.optionsExt.blockTrade ? "BLK TRADE: ON" : "BLK TRADE: OFF", UiHitKind::OptionBlockFlag,
                  1u, snap.wave7.optionsExt.blockTrade, 0.16f, 0.24f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 10.0f, oy + 104.0f, 110.0f, 22.0f,
                  snap.wave7.optionsExt.blockParty ? "BLK PARTY: ON" : "BLK PARTY: OFF", UiHitKind::OptionBlockFlag,
                  2u, snap.wave7.optionsExt.blockParty, 0.16f, 0.24f, 0.34f);
        DrawUiBtn(snap, outQuads, hitRects, ox + 126.0f, oy + 104.0f, 110.0f, 22.0f,
                  snap.wave7.optionsExt.blockGuild ? "BLK GUILD: ON" : "BLK GUILD: OFF", UiHitKind::OptionBlockFlag,
                  3u, snap.wave7.optionsExt.blockGuild, 0.16f, 0.24f, 0.34f);
    }

    // 6. Emote / EXP-Recovery / PvP-Reset Panel (settings.showEmoteExpPanel)
    if (settings.showEmoteExpPanel)
    {
        float ex = 0.0f;
        float ey = 0.0f;
        WindowPos(settings, 34u, 24.0f, 376.0f, 256.0f, 178.0f, vpW, vpH, ex, ey);
        DrawWindowShell(snap, outQuads, hitRects, ex, ey, 256.0f, 178.0f, "EMOTE / EXP / PVP", 34u);
        static constexpr const char* kTabs[3]{"EMOTE", "EXPREC", "PVPRST"};
        for (std::uint8_t t = 0u; t < 3u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, ex + 8.0f + static_cast<float>(t) * 82.0f, ey + 26.0f, 76.0f, 18.0f,
                      kTabs[t], UiHitKind::EmoteExpTab, t, t == settings.activeEmoteExpTab, 0.14f, 0.18f, 0.26f);
        }
        const std::uint8_t tab = settings.activeEmoteExpTab % 3u;
        if (tab == 0u)
        {
            static constexpr const char* kEmotes[4]{"WAVE", "CHEER", "TAUNT", "SIT"};
            for (std::uint32_t e = 0u; e < 4u; ++e)
            {
                DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f + static_cast<float>(e % 2u) * 118.0f,
                          ey + 58.0f + static_cast<float>(e / 2u) * 34.0f, 110.0f, 26.0f, kEmotes[e],
                          UiHitKind::EmoteTrigger, e, false, 0.16f, 0.28f, 0.42f);
            }
        }
        else if (tab == 1u)
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f, "RECOVER LOST DEATH EXP", 0.92f, 0.95f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 136.0f, 232.0f, 26.0f, "RECOVER EXP",
                      UiHitKind::ExpRecoveryConfirm, 0u, false, 0.16f, 0.38f, 0.24f);
        }
        else
        {
            UiSystem::AppendText(outQuads, ex + 12.0f, ey + 60.0f, 5.5f, 8.5f, "RESET PVP POINTS", 0.96f, 0.88f, 0.42f,
                                 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ex + 12.0f, ey + 136.0f, 232.0f, 26.0f, "CONFIRM PVP RESET",
                      UiHitKind::PvpResetConfirm, 0u, false, 0.36f, 0.18f, 0.20f);
        }
    }
}
} // namespace detail
} // namespace synaptix::ui
