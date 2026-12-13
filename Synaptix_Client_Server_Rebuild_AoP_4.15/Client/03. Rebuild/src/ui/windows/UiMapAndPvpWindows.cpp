#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace synaptix::ui
{
// CGUITransShipRoute evenly spaced waypoints: count = max(2, int(dist / 12.0f) + 1) (RF_Online_415.bin.c sub_6CA9B0 .c:493424).
std::vector<ShipRouteWaypointUi> UiSystem::BuildShipRouteWaypoints(float x0, float y0, float x1, float y1)
{
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float dist = std::hypot(dx, dy);
    const int count = std::max(2, static_cast<int>(dist / 12.0f) + 1);
    std::vector<ShipRouteWaypointUi> out;
    out.reserve(static_cast<std::size_t>(count));
    const float denom = static_cast<float>(count - 1);
    for (int i = 0; i < count; ++i)
    {
        const float t = static_cast<float>(i) / denom;
        out.push_back(ShipRouteWaypointUi{x0 + dx * t, y0 + dy * t});
    }
    return out;
}
} // namespace synaptix::ui

namespace synaptix::ui::detail
{
void BuildMapAndPvpWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));

    // 4. World Map & Portal Selector (CGUIWorldMap + CGUIMapMoveWindow)
    if (settings.showWorldMap)
    {
        const float wx = vpW * 0.5f - 160.0f;
        const float wy = 112.0f;
        DrawWindowShell(snap, outQuads, hitRects, wx, wy, 320.0f, 224.0f, "WORLD MAP & PORTALS", 23u);
        DrawUiBtn(snap, outQuads, hitRects, wx + 10.0f, wy + 26.0f, 146.0f, 18.0f, "WORLD MAP",
                  UiHitKind::WorldMapTab, 0u, settings.activeWorldMapTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, wx + 164.0f, wy + 26.0f, 146.0f, 18.0f, "PORTALS",
                  UiHitKind::WorldMapTab, 1u, settings.activeWorldMapTab == 1u, 0.14f, 0.18f, 0.26f);

        if (settings.activeWorldMapTab == 0u)
        {
            UiSystem::AppendRect(outQuads, wx + 12.0f, wy + 52.0f, 296.0f, 136.0f, 0.06f, 0.10f, 0.16f, 0.94f);
            if (snap.hasMinimapRadar && outQuads.size() < render::kMaxUiQuadInstances)
            {
                outQuads.push_back(render::UiQuadInstance{wx + 16.0f, wy + 56.0f, 288.0f, 128.0f, 0.0f, 0.0f, 1.0f,
                                                          1.0f, 1.0f, 1.0f, 1.0f, 0.92f, 3u, 0u, 0u, 0u});
            }
            UiSystem::AppendText(outQuads, wx + 18.0f, wy + 196.0f, 5.5f, 8.5f,
                                 std::format("CURRENT MAP #{} ({:.0f}, {:.0f})", snap.mapIndex, snap.localPos.x,
                                             snap.localPos.z),
                                 0.88f, 0.94f, 0.98f, 1.0f);
        }
        else
        {
            float py = wy + 52.0f;
            for (std::size_t i = 0u; i < snap.worldPortalsUi.size() && i < 5u; ++i)
            {
                const WorldPortalUi& wp = snap.worldPortalsUi[i];
                const bool sel = (i == settings.selectedPortalIdx);
                if (sel)
                {
                    UiSystem::AppendRect(outQuads, wx + 10.0f, py - 2.0f, 300.0f, 22.0f, 0.20f, 0.30f, 0.48f, 0.88f);
                }
                UiSystem::AppendText(outQuads, wx + 14.0f, py + 2.0f, 5.5f, 8.5f,
                                     std::format("{} LV{}+ {}D", wp.mapName, static_cast<unsigned>(wp.minLevel),
                                                 wp.feeDalant),
                                     0.94f, 0.95f, 0.98f, 1.0f);
                hitRects.push_back(UiHitRect{wx + 10.0f, py - 2.0f, 300.0f, 22.0f, UiHitKind::WorldMapPortalRow,
                                             static_cast<std::uint32_t>(i)});
                py += 24.0f;
            }
            const std::uint32_t portalId = (settings.selectedPortalIdx < snap.worldPortalsUi.size())
                                               ? snap.worldPortalsUi[settings.selectedPortalIdx].portalIndex
                                               : 0u;
            DrawUiBtn(snap, outQuads, hitRects, wx + 12.0f, wy + 190.0f, 296.0f, 24.0f, "WARP TO PORTAL",
                      UiHitKind::WorldMapWarp, portalId, false, 0.22f, 0.24f, 0.48f);
        }
    }

    // 5. Target Right-Click Context Menu (CGUISelectedCharMenu)
    if (settings.showTargetContext && snap.targetUi.hasTarget)
    {
        const float cx = 308.0f;
        const float cy = 64.0f;
        DrawWindowShell(snap, outQuads, hitRects, cx, cy, 156.0f, 178.0f,
                        snap.targetUi.label.empty() ? "TARGET MENU" : snap.targetUi.label, 24u);
        static constexpr const char* kCtxLabels[6]{"WHISPER", "PARTY INVITE", "TRADE", "ADD BUDDY", "GUILD INVITE",
                                                   "INSPECT"};
        for (std::uint32_t i = 0u; i < 6u; ++i)
        {
            DrawUiBtn(snap, outQuads, hitRects, cx + 10.0f, cy + 26.0f + static_cast<float>(i) * 24.0f, 136.0f, 20.0f,
                      kCtxLabels[i], UiHitKind::TargetCtxAction, i, false, 0.14f, 0.20f, 0.30f);
        }
    }

    // 6. PvP / GP / PP / KP & Kill Counter / Ranking (CGUIPvpViewWindow + CGUIKillingCounter + CGUIRankingWindow)
    if (settings.showPvpRanking)
    {
        const float px = 24.0f;
        const float py = 376.0f;
        DrawWindowShell(snap, outQuads, hitRects, px, py, 248.0f, 204.0f, "PVP & RANKING", 25u);
        DrawUiBtn(snap, outQuads, hitRects, px + 10.0f, py + 26.0f, 110.0f, 18.0f, "PVP STATS", UiHitKind::PvpTab, 0u,
                  settings.activePvpTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, px + 128.0f, py + 26.0f, 110.0f, 18.0f, "RANKING", UiHitKind::PvpTab, 1u,
                  settings.activePvpTab == 1u, 0.14f, 0.18f, 0.26f);

        if (settings.activePvpTab == 0u)
        {
            UiSystem::AppendText(outQuads, px + 14.0f, py + 58.0f, 5.5f, 8.5f,
                                 std::format("KILLS: {}", snap.pvpKills), 0.96f, 0.88f, 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, px + 14.0f, py + 80.0f, 5.5f, 8.5f,
                                 std::format("PVP PTS (PP): {}", snap.pvpPoints), 0.88f, 0.94f, 0.98f, 1.0f);
            UiSystem::AppendText(outQuads, px + 14.0f, py + 102.0f, 5.5f, 8.5f,
                                 std::format("GOLD PTS (GP): {}", snap.goldPoints), 0.96f, 0.86f, 0.36f, 1.0f);
            UiSystem::AppendText(outQuads, px + 14.0f, py + 124.0f, 5.5f, 8.5f,
                                 std::format("KILL PTS (KP): {}", snap.killPoints), 0.95f, 0.45f, 0.45f, 1.0f);
        }
        else
        {
            float ry = py + 54.0f;
            for (std::size_t i = 0u; i < snap.pvpRankingUi.size() && i < 6u; ++i)
            {
                const PvpRankingRowUi& r = snap.pvpRankingUi[i];
                UiSystem::AppendText(outQuads, px + 12.0f, ry, 5.5f, 8.5f,
                                     std::format("#{} {} ({}K / {}P)", r.rank, r.name, r.kills, r.pvpPoints), 0.92f,
                                     0.94f, 0.98f, 1.0f);
                ry += 20.0f;
            }
        }
    }

    // 7. Chip War / Battle Dungeon HUD (CGUIBattleTime + CGUIBriefingWindow + CGUIMissionStateWin)
    if (settings.showBattleHud)
    {
        const float bx = vpW * 0.5f - 150.0f;
        const float by = 344.0f;
        DrawWindowShell(snap, outQuads, hitRects, bx, by, 300.0f, 152.0f, "BATTLE / MISSION BRIEFING", 26u);
        UiSystem::AppendText(outQuads, bx + 12.0f, by + 30.0f, 5.5f, 8.5f,
                             std::format("TIMER: {}S   SCORE: {} VS {}", snap.battleRemainingSec, snap.battleScoreA,
                                         snap.battleScoreB),
                             0.96f, 0.88f, 0.42f, 1.0f);
        UiSystem::AppendText(outQuads, bx + 12.0f, by + 54.0f, 5.5f, 8.5f,
                             snap.battleBriefingText.empty()
                                 ? "CAPTURE & DEFEND OBJECTIVE"
                                 : std::string_view(snap.battleBriefingText).substr(0, 44),
                             0.88f, 0.94f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, bx + 12.0f, by + 114.0f, 276.0f, 26.0f, "READY / DEPLOY",
                  UiHitKind::BattleBriefingReady, 0u, false, 0.16f, 0.38f, 0.24f);
    }

    // 8. CGUIBattleScene banner (sub_6EC9D0) & CGUIMissionStateWin tracker (sub_6EBB20 / sub_6ECE40).
    const BattleMissionHudUi& bm = snap.wave8.battleMission;
    if (bm.bannerActive)
    {
        const float alpha = std::clamp(bm.bannerAlpha, 0.0f, 1.0f);
        const float bnx = vpW * 0.5f - 180.0f;
        const float bny = 108.0f;
        UiSystem::AppendRect(outQuads, bnx, bny, 360.0f, 36.0f, 0.06f, 0.08f, 0.14f, 0.85f * alpha);
        UiSystem::AppendRect(outQuads, bnx, bny, 360.0f, 2.0f, 0.96f, 0.78f, 0.24f, alpha);
        UiSystem::AppendRect(outQuads, bnx, bny + 34.0f, 360.0f, 2.0f, 0.96f, 0.78f, 0.24f, alpha);
        const std::string_view title = bm.bannerTitle.empty() ? std::string_view("BATTLE START") : bm.bannerTitle;
        UiSystem::AppendText(outQuads, bnx + 16.0f, bny + 12.0f, 7.0f, 11.0f, title.substr(0, 44), 0.98f, 0.90f, 0.42f,
                             alpha);
    }
    if (bm.missionActive)
    {
        const float msX = vpW - 260.0f;
        const float msY = 200.0f;
        DrawWindowShell(snap, outQuads, hitRects, msX, msY, 244.0f, 108.0f,
                        bm.missionTitle.empty() ? "MISSION STATE" : bm.missionTitle.substr(0, 24), 0xFFFFFFFFu);
        const std::uint32_t target = std::max<std::uint32_t>(1u, bm.targetKills);
        const float ratio = std::clamp(static_cast<float>(bm.kills) / static_cast<float>(target), 0.0f, 1.0f);
        UiSystem::AppendText(outQuads, msX + 12.0f, msY + 30.0f, 5.5f, 8.5f,
                             std::format("WAVE #{}   TIME: {}S", bm.waveNumber, bm.remainingSec), 0.96f, 0.88f, 0.42f,
                             1.0f);
        UiSystem::AppendText(outQuads, msX + 12.0f, msY + 50.0f, 5.5f, 8.5f,
                             std::format("KILLS: {} / {}", bm.kills, target), 0.90f, 0.95f, 0.98f, 1.0f);
        UiSystem::AppendRect(outQuads, msX + 12.0f, msY + 72.0f, 220.0f, 12.0f, 0.10f, 0.12f, 0.18f, 0.95f);
        UiSystem::AppendRect(outQuads, msX + 12.0f, msY + 72.0f, 220.0f * ratio, 12.0f, 0.24f, 0.78f, 0.42f, 0.95f);
    }

    // 9. CGUITransportShipWindow & CGUITransShipRoute (RF_Online_415.bin.c sub_75B350 .c:558037, sub_6CA9B0 .c:493424).
    if (!snap.wave11.shipRoutes.empty())
    {
        const float tsX = vpW * 0.5f - 160.0f;
        const float tsY = 344.0f;
        DrawWindowShell(snap, outQuads, hitRects, tsX, tsY, 320.0f, 168.0f, "TRANSPORT SHIP ROUTES", 0xFFFFFFFFu);
        static constexpr const char* kRaceTags[3]{"BEL", "COR", "ACC"};
        float rowY = tsY + 30.0f;
        for (std::size_t i = 0u; i < snap.wave11.shipRoutes.size() && i < 4u; ++i)
        {
            const TransportShipRouteUi& rt = snap.wave11.shipRoutes[i];
            const char* raceTag = (rt.raceCode < 3u) ? kRaceTags[rt.raceCode] : "NEU";
            const std::uint32_t intervalSec = rt.departureIntervalMs / 1000u;
            const std::string_view rName =
                rt.routeName.empty() ? std::string_view("SHUTTLE") : std::string_view(rt.routeName);
            UiSystem::AppendRect(outQuads, tsX + 10.0f, rowY - 2.0f, 300.0f, 22.0f, 0.10f, 0.14f, 0.22f, 0.88f);
            UiSystem::AppendText(
                outQuads, tsX + 14.0f, rowY + 3.0f, 5.2f, 8.2f,
                std::format("[{}] {} ({}S)", raceTag, rName.substr(0, 24), intervalSec).substr(0, 46), 0.92f, 0.95f,
                0.99f, 1.0f);
            rowY += 25.0f;
        }
        const auto waypoints = UiSystem::BuildShipRouteWaypoints(tsX + 18.0f, tsY + 146.0f, tsX + 302.0f, tsY + 146.0f);
        for (const ShipRouteWaypointUi& wp : waypoints)
        {
            UiSystem::AppendRect(outQuads, wp.x - 1.5f, wp.y - 1.5f, 3.0f, 3.0f, 0.96f, 0.84f, 0.34f, 0.95f);
        }
    }

    // 10. CObserverModeBoard spectator/observer list (RF_Online_415.bin.c sub_4E9700 .c:263146, sub_4E9450 .c:263032,
    //     sub_4E9640 .c:263112, sub_4E9570 .c:263080).
    if (!snap.wave11.observers.empty())
    {
        const float obX = vpW - 260.0f;
        const float obY = 316.0f;
        DrawWindowShell(snap, outQuads, hitRects, obX, obY, 244.0f, 168.0f, "OBSERVER MODE", 0xFFFFFFFFu);
        float rowY = obY + 30.0f;
        for (std::size_t i = 0u; i < snap.wave11.observers.size() && i < 5u; ++i)
        {
            const ObserverEntryUi& obs = snap.wave11.observers[i];
            UiSystem::AppendRect(outQuads, obX + 10.0f, rowY - 2.0f, 224.0f, 22.0f, 0.12f, 0.14f, 0.22f, 0.88f);
            const std::string_view obsName =
                obs.name.empty() ? std::string_view("OBSERVER") : std::string_view(obs.name);
            UiSystem::AppendText(
                outQuads, obX + 14.0f, rowY + 3.0f, 5.2f, 8.2f,
                std::format("T{} {} #{}", static_cast<unsigned>(obs.type), obsName.substr(0, 14), obs.serial)
                    .substr(0, 36),
                0.88f, 0.94f, 0.98f, 1.0f);
            rowY += 25.0f;
        }
    }
}
} // namespace synaptix::ui::detail

namespace synaptix::ui
{
// CGUITransShipRoute signed bearing angle (-180..180 deg relative to north (0,-1)) (RF_Online_415.bin.c sub_6CBEA0 .c:493930).
double ComputeShipRouteBearingDeg(float x0, float y0, float x1, float y1) noexcept
{
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-6f)
    {
        return 0.0;
    }
    const double dot = std::clamp(static_cast<double>(-dy / len), -1.0, 1.0);
    const double angleDeg = std::acos(dot) * 180.0 / 3.14159265358979323846;
    const float unitX = dx / len;
    return (-unitX <= 0.0f) ? angleDeg : -angleDeg;
}
} // namespace synaptix::ui
