#include "TestHarness.h"
#include "ui/UiSystem.h"

#include <array>
#include <vector>

namespace synaptix::ui::tests
{
SYN_TEST(UiSystem, Wave11NuclearMarkerCouponsShipRoutesPatriarchTaxAndTooltips)
{
    using namespace synaptix::ui;

    // 1. CGUIRadarMap nuclear bomb marker projection (sub_6D4060 .c:497511)
    const NuclearBombMarkerUi nuc = UiSystem::ProjectNuclearBombMarker(360.0f, -240.0f, 0.0f, 0.0f, 1200.0f);
    SYN_CHECK(nuc.active);
    SYN_CHECK(nuc.mapNormX > 0.5f);
    SYN_CHECK(nuc.mapNormY > 0.5f);
    SYN_CHECK(!nuc.coordLabel.empty());

    // 2. CNoticeBoard 59-byte chunking (sub_45E960 .c:182653)
    const std::string longNotice(130u, 'A');
    const auto chunks = UiSystem::SplitNoticeBoardChunks(longNotice);
    SYN_CHECK_EQ(chunks.size(), 3u);
    SYN_CHECK_EQ(chunks[0].size(), 59u);
    SYN_CHECK_EQ(chunks[1].size(), 59u);
    SYN_CHECK_EQ(chunks[2].size(), 12u);

    // 3. Localized duration formatter (sub_5C4270 .c:374412) & Resurrection prompt (sub_494070 .c:212839)
    const std::string durStr = UiSystem::FormatLocalizedDuration(3725u);
    SYN_CHECK(durStr.find('1') != std::string::npos);
    const std::string resStr = UiSystem::FormatResurrectionPrompt(75u);
    SYN_CHECK(!resStr.empty());

    // 4. CCashShopBoard 3-slot coupons (sub_4A6CF0 .c:223707)
    const std::array<CashCouponSlotUi, 2> coupons{{{true, 10u, 0u}, {false, 100u, 1u}}};
    const std::uint64_t discounted = UiSystem::ApplyCashShopCoupons(1000u, coupons);
    SYN_CHECK_EQ(discounted, 800u);

    // 5. CGUITransShipRoute waypoints (sub_6CA9B0 .c:493424)
    const auto wps = UiSystem::BuildShipRouteWaypoints(0.0f, 0.0f, 120.0f, 0.0f);
    SYN_CHECK(wps.size() >= 10u);

    // 6. PatriarchTaxDistributionContainer bubble-sort descending (sub_730690 .c:538110)
    std::vector<PatriarchTaxShareUi> shares{
        {0u, "Archon", 1000u},
        {1u, "Striker", 5000u},
        {2u, "Support", 2500u},
    };
    UiSystem::SortPatriarchTaxShares(shares);
    SYN_CHECK_EQ(shares[0].shareDalant, 5000u);
    SYN_CHECK_EQ(shares[1].shareDalant, 2500u);
    SYN_CHECK_EQ(shares[2].shareDalant, 1000u);

    // 7. Wave 11 Item Tooltip (sub_41F150 / sub_4201E0 / sub_41F000)
    Wave11TooltipInput tipIn{};
    tipIn.mode = 0u;
    tipIn.itemName = "Beam Saber";
    tipIn.prefixTag = "STRONG";
    tipIn.price = 15000u;
    tipIn.durability = 80u;
    tipIn.maxDurability = 100u;
    tipIn.elemResists = {10, 5, 0, 15};
    const UiItemTooltip tip = UiSystem::FormatWave11ItemTooltip(tipIn);
    SYN_CHECK(tip.title.find("Beam Saber") != std::string::npos);
    SYN_CHECK(tip.lines.size() >= 2u);

    // 8. CChatBlockList BlockData.dat parser (sub_4C52B0) & 10-slot deduplicated MRU (sub_437DD0)
    const auto blocked = UiSystem::ParseChatBlockDataDat("Spammer1\nSpammer2\r\n");
    SYN_CHECK_EQ(blocked.size(), 2u);
    std::vector<std::string> mru;
    for (int i = 0; i < 12; ++i)
    {
        UiSystem::PushChatMruHistory(mru, "Line" + std::to_string(i));
    }
    SYN_CHECK_EQ(mru.size(), 10u);

    // 9. HUD rendering for Wave 11 (nuclear marker, MAU tuning slots, ship routes, observers, event queue)
    UiSystem ui;
    ui.SetScreen(UiScreen::InGameHud);
    HudSnapshot snap{};
    snap.viewportWidth = 1280u;
    snap.viewportHeight = 720u;
    snap.wave11.nuclearMarker = nuc;
    const std::vector<MauTuningSlotUi> mauSlots{{0u, 1u, "Goliath Arm", 90u, 100u, 2500u}};
    const std::vector<TransportShipRouteUi> routes{{0u, "HQ -> Ether", 60000u}};
    const std::vector<ObserverEntryUi> observers{{101u, 1u, "DuelistA"}};
    const std::vector<EventQueueItemUi> events{{1u, 0u, "Party Invite"}};
    snap.wave11.mauTuningSlots = mauSlots;
    snap.wave11.shipRoutes = routes;
    snap.wave11.observers = observers;
    snap.wave11.eventQueue = events;
    ui.Settings().showUnitControl = true;
    ui.Settings().showWorldMap = true;
    ui.Settings().showPoliticsExt = true;
    std::vector<render::UiQuadInstance> quads;
    SYN_CHECK(ui.BuildFrameQuads(snap, quads).totalQuads > 10u);

    // 10. Final 3-function 100% IDA closeout (sub_5E1440, sub_6CBEA0, sub_730470)
    const std::array<QuestMapMarkerEntry, 3> qMarkers{{
        {1u, 0u, 10.0f, 20.0f},
        {2u, 1u, 30.0f, 40.0f},
        {3u, 0u, 50.0f, 60.0f},
    }};
    const auto map0Markers = FilterQuestMarkersByMap(qMarkers, 0u);
    SYN_CHECK_EQ(map0Markers.size(), 2u);
    SYN_CHECK_EQ(map0Markers[0].questId, 1u);
    SYN_CHECK_EQ(map0Markers[1].questId, 3u);

    // Bearing relative to north (0, -1)
    SYN_CHECK(ComputeShipRouteBearingDeg(0.0f, 0.0f, 0.0f, -10.0f) < 0.01);
    const double eastDeg = ComputeShipRouteBearingDeg(0.0f, 0.0f, 10.0f, 0.0f);
    SYN_CHECK(eastDeg > 89.9 && eastDeg < 90.1);
    const double westDeg = ComputeShipRouteBearingDeg(0.0f, 0.0f, -10.0f, 0.0f);
    SYN_CHECK(westDeg < -89.9 && westDeg > -90.1);

    // PatriarchTaxDistributionContainer 5-slot guild adder (sub_730470)
    PatriarchTaxDistState taxState{};
    taxState.remainingPoolPct = 10u;
    const auto r1 = AddPatriarchTaxDistributionGuild(taxState, "Vanguard");
    SYN_CHECK(r1.added);
    SYN_CHECK_EQ(taxState.rates[0], 5u);
    SYN_CHECK_EQ(taxState.remainingPoolPct, 5u);

    taxState.activeSlot = 1u;
    const auto rDup = AddPatriarchTaxDistributionGuild(taxState, "vanguard");
    SYN_CHECK(!rDup.added);
    SYN_CHECK_EQ(rDup.errorCode, 0xD33u);

    taxState.remainingPoolPct = 0u;
    const auto rPool = AddPatriarchTaxDistributionGuild(taxState, "Shadow");
    SYN_CHECK(!rPool.added);
    SYN_CHECK_EQ(rPool.errorCode, 0xD32u);
}

SYN_TEST(UiSystem, BootLoadingPureAndLobbyMenuButtons)
{
    using namespace synaptix::ui;

    UiSystem ui;
    HudSnapshot snap{};
    snap.viewportWidth = 1920u;
    snap.viewportHeight = 1080u;
    snap.hasBootLoading = true;
    snap.hasTitleLogo = true;
    snap.bootLoadingProgress = 0.55f;
    snap.bootLoadingStage = "SHOULD NOT APPEAR";

    ui.SetScreen(UiScreen::BootLoading);
    std::vector<render::UiQuadInstance> quads;
    (void)ui.BuildFrameQuads(snap, quads);
    SYN_CHECK_EQ(quads.size(), 1u);
    SYN_CHECK_EQ(quads[0].textured, 6u);

    ui.SetScreen(UiScreen::LobbyMenu);
    (void)ui.BuildFrameQuads(snap, quads);
    bool hasLogoQuad = false;
    for (const auto& q : quads)
    {
        if (q.textured == 7u)
        {
            hasLogoQuad = true;
            break;
        }
    }
    SYN_CHECK(hasLogoQuad);

    bool hasStart = false;
    bool hasCredits = false;
    bool hasExit = false;
    for (const UiHitRect& r : ui.LastHitRects())
    {
        if (r.kind == UiHitKind::LoginSubmit) hasStart = true;
        if (r.kind == UiHitKind::LobbyCreditsToggle) hasCredits = true;
        if (r.kind == UiHitKind::LoginQuit) hasExit = true;
    }
    SYN_CHECK(hasStart);
    SYN_CHECK(hasCredits);
    SYN_CHECK(hasExit);
}
} // namespace synaptix::ui::tests
