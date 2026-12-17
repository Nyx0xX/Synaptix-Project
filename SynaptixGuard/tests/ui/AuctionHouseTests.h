#pragma once

#include "protocol/AuctionHouseProtocol.h"
#ifdef _WIN64
#include "mods/AuctionHouse.h"
#endif
#ifdef SYNAPTIX_AUCTIONHOUSE_CLIENT_UI_TESTS
#include "mods/AuctionHouse.h"
#include "ui/windows/CGUIVendingWindows.h"
#include "imgui.h"
#endif
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace AuctionHouseTests {

inline int RunAuctionHouseTests() {
    using namespace AuctionHouseProtocol;
    int failures = 0;

    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            printf("FAIL AuctionHouse: %s\n", msg);
            ++failures;
        }
    };

    // 1. Wire struct sizes & constants
    check(PacketType0 == 85 && PacketType1 == 19, "packet pair [85,19]");
    check(PacketWireType == 0x1355u, "little-endian wire type 0x1355");
    check(SyncConfigRequestOp == 1500 && SyncConfigReplyOp == 1501, "TCP 10005 opcodes 1500/1501");
    check(sizeof(ConfigPayload) == 28, "ConfigPayload == 28B");
    check(sizeof(S2CConfigAndBalancePacket) == 37, "S2CConfigAndBalancePacket == 37B");
    check(sizeof(C2SRequestSyncPacket) == 2, "C2SRequestSyncPacket == 2B");
    check(sizeof(S2CPendingPayClaimedPacket) == 14, "S2CPendingPayClaimedPacket == 14B");
    check(sizeof(S2CErrorNoticePacket) == 6, "S2CErrorNoticePacket == 6B");

    // 2. Currency mode parsing (aliases + fail-closed invalid)
    CurrencyMode mode = CurrencyMode::Racial;
    check(Logic::ParseCurrencyMode("gold", mode) && mode == CurrencyMode::Gold, "parse gold");
    check(Logic::ParseCurrencyMode("GOLD", mode) && mode == CurrencyMode::Gold, "parse GOLD");
    check(Logic::ParseCurrencyMode("racial", mode) && mode == CurrencyMode::Racial, "parse racial");
    check(Logic::ParseCurrencyMode("dalant", mode) && mode == CurrencyMode::Racial, "parse dalant");
    check(Logic::ParseCurrencyMode("cash", mode) && mode == CurrencyMode::Cash, "parse cash");
    check(Logic::ParseCurrencyMode("CashCoin", mode) && mode == CurrencyMode::Cash, "parse CashCoin");
    check(!Logic::ParseCurrencyMode("bitcoin", mode), "reject unknown currency");
    check(!Logic::ParseCurrencyMode("", mode), "reject empty currency");
    check(!Logic::ParseCurrencyMode(nullptr, mode), "reject null currency");

    // 3. Fee, sale tax, net proceeds & price validation
    check(Logic::ValidatePrice(1, MaxAuctionPriceCap), "min price 1 valid");
    check(Logic::ValidatePrice(MaxAuctionPriceCap, MaxAuctionPriceCap), "max price 2B valid");
    check(!Logic::ValidatePrice(0, MaxAuctionPriceCap), "price 0 invalid");
    check(!Logic::ValidatePrice(MaxAuctionPriceCap + 1u, MaxAuctionPriceCap), "price >2B invalid");
    check(!Logic::ValidatePrice(101, 100), "price > custom cap invalid");

    check(Logic::ComputeRegFee(500000, true, 0) == 0, "zeroTax reg fee == 0");
    check(Logic::ComputeRegFee(500000, true, 5) == 5, "flatRegFee overrides zeroTax");
    check(Logic::ComputeRegFee(500000, false, 0) == 500, "native 0.1% reg fee");
    check(Logic::ComputeRegFee(999, false, 0) == 0, "native integer floor reg fee");

    check(Logic::ComputeSaleTax(100000, true, 5) == 0, "zeroTax sale tax == 0");
    check(Logic::ComputeSaleTax(100000, false, 5) == 5000, "5% sale tax");
    check(Logic::ComputeSaleTax(2000000000u, false, 20) == 400000000u, "20% sale tax on 2B without u32 overflow");
    check(Logic::ComputeSaleTax(100000, false, 99) == 20000, "tax rate clamped at 20%");
    check(Logic::ComputeNetProceeds(100000, 5000) == 95000, "net proceeds");
    check(Logic::ComputeNetProceeds(100, 150) == 0, "net proceeds underflow safe");

    // 4. Overflow-safe balance addition
    check(Logic::CanAddBalanceSafe(400000, 100000, 500000), "exact cap fits");
    check(!Logic::CanAddBalanceSafe(400000, 100001, 500000), "cap+1 rejected");
    check(!Logic::CanAddBalanceSafe(UINT64_MAX - 5, 10, UINT64_MAX), "u64 wraparound rejected");

    // 5. ConfigPayload validation
    ConfigPayload cfg{};
    cfg.enabled = 1;
    cfg.crossRace = 1;
    cfg.currencyMode = static_cast<uint8_t>(CurrencyMode::Gold);
    cfg.zeroTax = 1;
    cfg.allowPortable = 1;
    cfg.taxRatePercent = 0;
    cfg.npcButtonId = 157;
    cfg.maxPrice = MaxAuctionPriceCap;
    Logic::CopySafeLabel(cfg.currencyLabel, "Gold");
    check(Logic::ValidateConfigPayload(cfg), "valid ConfigPayload passes");

    ConfigPayload badMode = cfg;
    badMode.currencyMode = 3;
    check(!Logic::ValidateConfigPayload(badMode), "invalid currencyMode rejected");

    ConfigPayload badTax = cfg;
    badTax.taxRatePercent = 21;
    check(!Logic::ValidateConfigPayload(badTax), "taxRatePercent > 20 rejected");

    ConfigPayload badNull = cfg;
    std::memset(badNull.currencyLabel, 'X', sizeof(badNull.currencyLabel));
    check(!Logic::ValidateConfigPayload(badNull), "unterminated currencyLabel rejected");

    // 6. Anti-dupe per-serial in-flight lock + TTL expiry
    Logic::InFlightSerialGuard guard;
    check(!guard.TryAcquire(0, 1000), "serial 0 rejected");
    check(guard.TryAcquire(42, 1000), "first acquire serial 42 succeeds");
    check(!guard.TryAcquire(42, 1500), "concurrent duplicate acquire serial 42 rejected");
    check(guard.IsLocked(42, 2000), "serial 42 locked before TTL");
    check(guard.TryAcquire(42, 31001, 30000), "expired TTL allows re-acquire");
    guard.Release(42);
    check(!guard.IsLocked(42, 31002), "release clears lock");
    check(guard.TryAcquire(77, 1000), "acquire serial 77");
    check(guard.SweepExpired(32000, 30000) == 1, "sweep removes 1 expired lock");
    check(guard.ActiveCount() == 0, "active count 0 after sweep");

#ifdef _WIN64
    // 6b. Server BuyerScopedSerialGuard: per-buyer isolation & failed-buy immediate release
    {
        Mods::AuctionHouse::Detail::BuyerScopedSerialGuard bg;
        const uint32_t batchA[2] = { 101u, 102u };
        const uint32_t batchB[2] = { 201u, 202u };
        const uint32_t overlap[2] = { 301u, 102u };
        const uint32_t dupBatch[2] = { 401u, 401u };
        uint32_t conflict = 0u;

        check(bg.TryAcquireBatch(1001u, batchA, 2, 5000ull), "buyer A acquires {101,102}");
        check(bg.TryAcquireBatch(1002u, batchB, 2, 5000ull), "buyer B acquires {201,202}");
        check(bg.ActiveCount() == 4u, "4 active locks across 2 buyers");

        // Overlapping batch by buyer C must fail atomically AND NOT leave 301 locked!
        check(!bg.TryAcquireBatch(1003u, overlap, 2, 5001ull, 30000ull, &conflict) && conflict == 102u,
              "overlapping batch rejected on serial 102");
        check(!bg.IsLocked(301u, 5001ull), "atomic batch rollback did not leak serial 301");
        check(!bg.TryAcquireBatch(1003u, dupBatch, 2, 5001ull, 30000ull, &conflict) && conflict == 401u,
              "duplicate serial inside single batch rejected");

        // Completing/rolling back buyer A releases ONLY buyer A's serials — buyer B stays locked!
        check(bg.ReleaseByBuyer(1001u) == 2u, "ReleaseByBuyer(A) releases exact 2 serials");
        check(!bg.IsLocked(101u, 5002ull) && !bg.IsLocked(102u, 5002ull),
              "failed/completed buyer A serials immediately unlocked (no 30s DoS)");
        check(bg.IsLocked(201u, 5002ull) && bg.IsLocked(202u, 5002ull),
              "buyer B locks remain intact after buyer A completes");

        // Another buyer can immediately buy serial 101 at nowMs+1
        check(bg.TryAcquire(101u, 1003u, 5002ull), "buyer C immediately acquires released serial 101");
        check(bg.ReleaseByBuyer(1002u) == 2u, "ReleaseByBuyer(B) releases buyer B");
        check(bg.ReleaseByBuyer(1003u) == 1u, "ReleaseByBuyer(C) releases buyer C");
        check(bg.ActiveCount() == 0u, "zero leaked locks");
    }
#endif

    // 7. /ah chat command matching
    check(Logic::IsAuctionHouseChatCommand("/ah"), "/ah matches");
    check(Logic::IsAuctionHouseChatCommand("/AH"), "/AH matches");
    check(Logic::IsAuctionHouseChatCommand("  /Ah  \n"), "whitespace-trimmed /Ah matches");
    check(!Logic::IsAuctionHouseChatCommand("/aha"), "/aha rejected");
    check(!Logic::IsAuctionHouseChatCommand("/ah extra"), "/ah extra rejected");
    check(!Logic::IsAuctionHouseChatCommand("ah"), "missing slash rejected");
    check(!Logic::IsAuctionHouseChatCommand(""), "empty rejected");
    check(!Logic::IsAuctionHouseChatCommand(nullptr), "null rejected");

    // 8. Client return-address scope classifiers (AH vs non-AH callers)
    check(Logic::IsAuctionCurrencyLabelCaller(0x004BF048u), "buy result printer matches label scope");
    check(Logic::IsAuctionCurrencyLabelCaller(0x0057AF80u), "AH history matches label scope");
    check(Logic::IsAuctionCurrencyLabelCaller(0x0067D450u), "vending window row matches label scope");
    check(!Logic::IsAuctionCurrencyLabelCaller(0x00510000u), "non-AH shop/HUD caller excluded");
    check(Logic::IsAuctionMoneySyncCaller(0x0057C070u), "S2C [30,31] buy result matches money sync scope");
    check(!Logic::IsAuctionMoneySyncCaller(0x00585920u), "S2C [11,19] AlterMoneyInform excluded");
    check(Logic::IsAuctionCartCheckCaller(0x004BE510u), "cart-add balance check matches scope");
    check(!Logic::IsAuctionCartCheckCaller(0x004349F0u), "GetDalant self excluded");

    if (failures == 0) {
        printf("PASS AuctionHouse: protocol/math/overflow/guard/buyer-lock/chat/scope tests\n");
    }
    return failures;
}

#ifdef SYNAPTIX_AUCTIONHOUSE_CLIENT_UI_TESTS
template <typename CheckFn>
inline void RunAuctionHouseClientUiTests(ImGuiIO& io, CheckFn&& check) {
    using namespace AuctionHouseProtocol;
    using namespace Mods::AuctionHouseLogic;
    using namespace UI::Windows::CGUIVendingWindows;

    // 1. CGUIVendingWindows: ComputeClampedHeaderBottom
    {
        Params p{};
        p.kind = Kind::Machine;
        p.chrome.shown = true;
        p.chrome.x = 100.0f; p.chrome.y = 80.0f; p.chrome.w = 560.0f; p.chrome.h = 440.0f;
        p.chrome.hasTitle = true;
        p.chrome.title = {104.0f, 80.0f, 552.0f, 28.0f};
        // Combo box starts at y+28 = 108 -> clamped header bottom must be <= 107!
        p.chrome.inputCount = 1;
        p.chrome.inputs[0] = {112.0f, 108.0f, 120.0f, 20.0f};
        const float hdrBot = ComputeClampedHeaderBottom(p);
        check(hdrBot >= p.chrome.title.y + 14.0f && hdrBot <= 107.0f,
              "CGUIVendingWindows ComputeClampedHeaderBottom clears Machine combo boxes at y+28");

        Params pItem{};
        pItem.kind = Kind::Item;
        pItem.chrome.shown = true;
        pItem.chrome.x = 50.0f; pItem.chrome.y = 60.0f; pItem.chrome.w = 320.0f; pItem.chrome.h = 380.0f;
        pItem.chrome.hasTitle = true;
        pItem.chrome.title = {54.0f, 60.0f, 312.0f, 36.0f};
        pItem.chrome.boardCount = 1;
        pItem.chrome.boards[0] = {58.0f, 90.0f, 304.0f, 240.0f}; // ItemListBoard at y+30
        const float itemHdr = ComputeClampedHeaderBottom(pItem);
        check(itemHdr <= 89.0f && itemHdr >= 74.0f,
              "CGUIVendingWindows ComputeClampedHeaderBottom clears ItemListBoard at y+30");
    }

    // 2. CGUIVendingWindows: DeduplicateBoards
    {
        UI::Windows::Rect boards[4] = {
            {10.0f, 20.0f, 200.0f, 40.0f},
            {11.0f, 20.5f, 199.0f, 40.5f}, // Duplicate within tolerance 2.0
            {10.0f, 80.0f, 200.0f, 120.0f},
            {10.0f, 80.0f, 200.0f, 120.0f}, // Exact duplicate
        };
        const int uniqueCount = DeduplicateBoards(boards, 4, 2.0f);
        check(uniqueCount == 2 && boards[0].y == 20.0f && boards[1].y == 80.0f,
              "CGUIVendingWindows DeduplicateBoards removes near & exact Notice double-boards");
        check(DeduplicateBoards(nullptr, 3, 2.0f) == 0, "DeduplicateBoards handles null safely");
    }

    // 3. CGUIVendingWindows: ComputeCurrencyBadgeRect
    {
        const UI::Windows::Rect bounds{100.0f, 100.0f, 400.0f, 300.0f};
        const UI::Windows::Rect anchor{220.0f, 360.0f, 120.0f, 20.0f};
        UI::Windows::Rect badge{};
        check(ComputeCurrencyBadgeRect(anchor, bounds, true, 14.0f, 4.0f, badge),
              "ComputeCurrencyBadgeRect left placement succeeds");
        check(badge.x == 202.0f && badge.w == 14.0f && badge.h == 14.0f &&
              badge.x + badge.w <= anchor.x,
              "ComputeCurrencyBadgeRect left placement non-overlapping");
        check(ComputeCurrencyBadgeRect(anchor, bounds, false, 14.0f, 4.0f, badge),
              "ComputeCurrencyBadgeRect right placement succeeds");
        check(badge.x == 344.0f && badge.x >= anchor.x + anchor.w,
              "ComputeCurrencyBadgeRect right placement non-overlapping");

        // Tight edge anchor -> fails cleanly rather than overflowing outside bounds
        const UI::Windows::Rect tightAnchor{104.0f, 360.0f, 60.0f, 20.0f};
        check(!ComputeCurrencyBadgeRect(tightAnchor, bounds, true, 14.0f, 4.0f, badge),
              "ComputeCurrencyBadgeRect rejects out-of-bounds left placement");
    }

    // 4. CGUIVendingWindows: DrawFrameWithAtlas (0 UserCallbacks, center uncovered, atlasTex==0 & non-zero)
    {
        auto ptInTri = [](ImDrawList& dl, ImVec2 pt) {
            const auto cross = [](ImVec2 a, ImVec2 b, ImVec2 c) {
                return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            };
            for (int i = 0; i + 2 < dl.IdxBuffer.Size; i += 3) {
                const ImVec2 a = dl.VtxBuffer[dl.IdxBuffer[i]].pos;
                const ImVec2 b = dl.VtxBuffer[dl.IdxBuffer[i + 1]].pos;
                const ImVec2 c = dl.VtxBuffer[dl.IdxBuffer[i + 2]].pos;
                const float c1 = cross(a, b, pt), c2 = cross(b, c, pt), c3 = cross(c, a, pt);
                if ((c1 >= 0 && c2 >= 0 && c3 >= 0) || (c1 <= 0 && c2 <= 0 && c3 <= 0)) return true;
            }
            return false;
        };

        Params p{};
        p.kind = Kind::Machine;
        p.activeCurrency = CurrencyBadgeKind::Gold;
        p.chrome.shown = true;
        p.chrome.x = 120.0f; p.chrome.y = 100.0f; p.chrome.w = 520.0f; p.chrome.h = 400.0f;
        p.chrome.hasTitle = true;
        p.chrome.title = {124.0f, 100.0f, 512.0f, 26.0f};
        p.currencyBadgeCount = 1;
        p.currencyBadges[0] = {{480.0f, 468.0f, 14.0f, 14.0f}, CurrencyBadgeKind::Gold};

        const ImVec2 center{p.chrome.x + p.chrome.w * 0.5f, p.chrome.y + p.chrome.h * 0.5f};

        for (ImTextureID tex : {static_cast<ImTextureID>(0), static_cast<ImTextureID>(0x3456789Au)}) {
            ImDrawList dl(ImGui::GetDrawListSharedData());
            dl._ResetForNewFrame();
            dl.PushTexture(io.Fonts->TexRef);
            dl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);
            DrawFrameWithAtlas(&dl, p, tex, nullptr);
            check(dl.VtxBuffer.Size > 0 && dl.IdxBuffer.Size > 0,
                  "CGUIVendingWindows DrawFrameWithAtlas emits frame & badge geometry");
            check(!ptInTri(dl, center),
                  "CGUIVendingWindows DrawFrameWithAtlas leaves window center uncovered");
            int callbacks = 0;
            for (int c = 0; c < dl.CmdBuffer.Size; ++c) {
                if (dl.CmdBuffer[c].UserCallback != nullptr) ++callbacks;
            }
            check(callbacks == 0, "CGUIVendingWindows DrawFrameWithAtlas emits ZERO UserCallbacks");
        }
    }

    // 5. Mods::AuctionHouseLogic: ClampPortableBoardPosition across 1280x720..3840x2160 + avoid-Inventory
    {
        struct Res { int w; int h; };
        const Res resolutions[] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
        const ViewportSafeMargins margins{};
        for (const auto& r : resolutions) {
            // Off-screen negative & far-corner clamp
            const BoardPos pMin = ClampPortableBoardPosition({-200, -150, 560, 440}, r.w, r.h);
            check(pMin.x >= margins.left && pMin.y >= margins.top &&
                  pMin.x + 560 <= r.w - margins.right &&
                  pMin.y + 440 <= r.h - margins.bottom,
                  "ClampPortableBoardPosition clamps off-screen top-left cleanly");

            const BoardPos pMax = ClampPortableBoardPosition({r.w + 300, r.h + 200, 560, 440}, r.w, r.h);
            check(pMax.x >= margins.left && pMax.y >= margins.top &&
                  pMax.x + 560 <= r.w - margins.right &&
                  pMax.y + 440 <= r.h - margins.bottom,
                  "ClampPortableBoardPosition clamps off-screen bottom-right cleanly");

            // Uninitialized (0,0) centers cleanly above bottom HUD bar
            const BoardPos pZero = ClampPortableBoardPosition({0, 0, 560, 440}, r.w, r.h);
            check(pZero.x >= margins.left && pZero.y >= margins.top &&
                  pZero.y + 440 <= r.h - margins.bottom,
                  "ClampPortableBoardPosition centers (0,0) cleanly within safe margins");
        }

        // Avoid open Inventory board when space permits
        const BoardRect invRect{800, 180, 260, 460};
        const BoardPos docked = ClampPortableBoardPosition({700, 200, 520, 420}, 1920, 1080, &invRect);
        check(!RectsOverlapWithGap(docked.x, docked.y, 520, 420, invRect, 8),
              "ClampPortableBoardPosition avoids overlapping open Inventory board");
    }

    // 6. Mods::AuctionHouseLogic: EvaluatePortableLinkState & ShouldReleasePortableLink
    {
        check(EvaluatePortableLinkState(false, 20, false, false) == PortableLinkAction::None,
              "Unowned portable link -> None");
        check(!ShouldReleasePortableLink(false, 20, false, false),
              "Unowned portable link never triggers release");

        // Item board hidden while Machine board stays open -> KeepAsserted (re-assert bUseNpcLink=1)
        check(EvaluatePortableLinkState(true, 20, true, false) == PortableLinkAction::KeepAsserted,
              "Item hide while Machine open -> KeepAsserted");
        check(!ShouldReleasePortableLink(true, 20, true, false),
              "Item hide while Machine open -> do NOT release");
        check(EvaluatePortableLinkState(true, 20, false, true) == PortableLinkAction::KeepAsserted,
              "Machine hide while Item open -> KeepAsserted");

        // Both boards hidden -> Release
        check(EvaluatePortableLinkState(true, 20, false, false) == PortableLinkAction::Release,
              "Both vending boards hidden -> Release");
        check(ShouldReleasePortableLink(true, 20, false, false),
              "ShouldReleasePortableLink true when both hidden");

        // World exit (gameState != 20) -> Release even if flags still true
        check(EvaluatePortableLinkState(true, 10, true, true) == PortableLinkAction::Release,
              "gameState != 20 -> Release");
        check(ShouldReleasePortableLink(true, 0, true, true),
              "ShouldReleasePortableLink true on gameState != 20");
    }

    // 7. Mods::AuctionHouseLogic: ShouldAllowPortableHotkey (blocked when ImGui wants keyboard/text)
    {
        check(ShouldAllowPortableHotkey(true, true, false, true, false, false, true, 20, false, false, false),
              "Ctrl+H allowed in-game with no UI keyboard capture");
        check(!ShouldAllowPortableHotkey(true, true, false, true, false, false, true, 20, false, true, false),
              "Ctrl+H blocked when imguiWantKeyboard == true");
        check(!ShouldAllowPortableHotkey(true, true, false, true, false, false, true, 20, false, false, true),
              "Ctrl+H blocked when imguiWantTextInput == true");
        check(!ShouldAllowPortableHotkey(true, true, false, true, false, false, true, 20, true, false, false),
              "Ctrl+H blocked when nativeEditFocused == true");
        check(!ShouldAllowPortableHotkey(true, true, true, true, false, false, true, 20, false, false, false),
              "Ctrl+H blocked on key repeat");
        check(!ShouldAllowPortableHotkey(true, true, false, true, false, false, true, 10, false, false, false),
              "Ctrl+H blocked outside gameState 20");
    }

    // 8. Mods::AuctionHouseLogic: SanitizeCurrencyLabel, FormatCommaGroupedU64, FormatCurrencyTotal up to MaxAuctionPriceCap
    {
        char buf[64]{};
        check(SanitizeCurrencyLabel("  Gold  ", CurrencyMode::Gold, buf, sizeof(buf)) == 4 &&
              std::string(buf) == "Gold",
              "SanitizeCurrencyLabel trims whitespace");
        check(SanitizeCurrencyLabel("   ", CurrencyMode::Cash, buf, sizeof(buf)) > 0 &&
              std::string(buf) == "Cash",
              "SanitizeCurrencyLabel falls back to mode default on blank");
        check(SanitizeCurrencyLabel("SuperLongCurrencyLabel", CurrencyMode::Gold, buf, sizeof(buf), 8) == 8 &&
              std::string(buf) == "SuperLon",
              "SanitizeCurrencyLabel clamps length to maxDisplayChars (8)");

        check(FormatCommaGroupedU64(0ull, buf, sizeof(buf)) == 1 && std::string(buf) == "0",
              "FormatCommaGroupedU64(0) == 0");
        check(FormatCommaGroupedU64(999ull, buf, sizeof(buf)) == 3 && std::string(buf) == "999",
              "FormatCommaGroupedU64(999) == 999");
        check(FormatCommaGroupedU64(1000000ull, buf, sizeof(buf)) == 9 && std::string(buf) == "1,000,000",
              "FormatCommaGroupedU64(1000000) == 1,000,000");
        check(FormatCommaGroupedU64(static_cast<uint64_t>(MaxAuctionPriceCap), buf, sizeof(buf)) == 13 &&
              std::string(buf) == "2,000,000,000",
              "FormatCommaGroupedU64(MaxAuctionPriceCap) == 2,000,000,000");

        check(FormatCurrencyTotal(static_cast<uint64_t>(MaxAuctionPriceCap), "  Gold ", buf, sizeof(buf), CurrencyMode::Gold) > 0 &&
              std::string(buf) == "2,000,000,000 Gold",
              "FormatCurrencyTotal formats MaxAuctionPriceCap Gold cleanly");
        // Multi-item cart total exceeding 32-bit unsigned max (> 4.29B) without u32 overflow
        const uint64_t bigCartTotal = static_cast<uint64_t>(MaxAuctionPriceCap) * 3ull;
        check(FormatCurrencyTotal(bigCartTotal, "Cash", buf, sizeof(buf), CurrencyMode::Cash) > 0 &&
              std::string(buf) == "6,000,000,000 Cash",
              "FormatCurrencyTotal formats 6B multi-item cart total without u32 overflow");
    }
}
#endif

} // namespace AuctionHouseTests
