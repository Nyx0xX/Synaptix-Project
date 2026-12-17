#pragma once
// ============================================================================
// UNIT TESTS: NPC BUFFER (Protocol + Ether of Heaven UI + Client Command Parser)
// ============================================================================
// Designed to be included by tests/ui/ClientTests.cpp (or run standalone).
// Uses the existing Check(bool, const char*) helper from ClientTests.

#include "protocol/NpcBufferProtocol.h"
#include "ui/NpcBufferWindow.h"
#include "mods/NpcBuffer.h"
#include "imgui.h"
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

template <typename CheckFn>
inline void RunNpcBufferTests(ImGuiIO& io, CheckFn&& check) {
    using namespace NpcBufferProtocol;
    io.IniFilename = nullptr; // Ensure headless test runs never create an untracked imgui.ini

    // 1. Wire struct sizes & bit-packing
    check(sizeof(RequestPacket) == 12, "NpcBuffer RequestPacket is 12 bytes");
    check(sizeof(CatalogEntry) == 44, "NpcBuffer CatalogEntry is 44 bytes");
    check(sizeof(ReplyHeader) == 12, "NpcBuffer ReplyHeader is 12 bytes");

    const uint16_t agileKey  = PackBuffKey(EffectCodeForce, 18);       // Bellato Agility
    const uint16_t nimbleKey = PackBuffKey(EffectCodeClassSkill, 471); // Accretia Nimble Joint
    check(agileKey == 0x1012, "PackBuffKey Force 18 == 0x1012");
    check(nimbleKey == 0x21D7, "PackBuffKey ClassSkill 471 == 0x21D7");
    check(UnpackEffectCode(nimbleKey) == EffectCodeClassSkill, "UnpackEffectCode ClassSkill");
    check(UnpackEffectIndex(nimbleKey) == 471, "UnpackEffectIndex 471");

    // 2. Mastery level clamping & validation
    check(ClampBuffLevel(0) == 6, "ClampBuffLevel(0) -> default 6");
    check(ClampBuffLevel(1) == 1, "ClampBuffLevel(1) -> 1");
    check(ClampBuffLevel(7) == 7, "ClampBuffLevel(7) -> 7");
    check(ClampBuffLevel(99) == 7, "ClampBuffLevel(99) -> 7");
    check(!IsValidBuffLevel(0) && IsValidBuffLevel(1) && IsValidBuffLevel(7) && !IsValidBuffLevel(8),
          "IsValidBuffLevel enforces 1..7");

    // 3. Request validation (bounds + reserved byte + op range)
    RequestPacket req{};
    req.byOp        = static_cast<uint8_t>(Op::BuyBuff);
    req.wNpcIndex   = UnknownNpcIndex;
    req.dwNpcSerial = 0x12345678u;
    req.wBuffKey    = agileKey;
    req.byLevel     = 6;
    req.byReserved  = 0;
    check(IsValidRequestPayload(&req, sizeof(req)), "Valid BuyBuff request accepted");
    check(!IsValidRequestPayload(&req, sizeof(req) - 1), "Truncated request rejected");
    req.byReserved = 1;
    check(!IsValidRequestPayload(&req, sizeof(req)), "Non-zero reserved byte rejected");
    req.byReserved = 0;
    req.byOp = 2;
    check(!IsValidRequestPayload(&req, sizeof(req)), "Invalid op code rejected");

    // 4. Reply payload parsing (catalog round-trip & malformed rejection)
    {
        std::vector<uint8_t> pkt(sizeof(ReplyHeader) + 2 * sizeof(CatalogEntry), 0);
        auto* hdr = reinterpret_cast<ReplyHeader*>(pkt.data());
        auto* arr = reinterpret_cast<CatalogEntry*>(pkt.data() + sizeof(ReplyHeader));
        hdr->byOp       = static_cast<uint8_t>(Op::CatalogQuery);
        hdr->byResult   = static_cast<uint8_t>(Result::Ok);
        hdr->byLevel    = 6;
        hdr->byCurrency = static_cast<uint8_t>(Currency::Race);
        hdr->byCount    = 2;
        hdr->byFlags    = RepFlagCharged;

        arr[0].wBuffKey     = agileKey;
        arr[0].byLevel      = 6;
        arr[0].byCurrency   = static_cast<uint8_t>(Currency::Race);
        arr[0].dwCost       = 5000;
        arr[0].wDurationSec = 720;
        arr[0].byRaceMask   = RaceBitBellato;
        strncpy_s(arr[0].szName, sizeof(arr[0].szName), "Agility", _TRUNCATE);

        arr[1].wBuffKey     = PackBuffKey(EffectCodeForce, 19);
        arr[1].byLevel      = 6;
        arr[1].byCurrency   = static_cast<uint8_t>(Currency::Race);
        arr[1].dwCost       = 10000;
        arr[1].wDurationSec = 720;
        arr[1].byRaceMask   = RaceBitBellato;
        strncpy_s(arr[1].szName, sizeof(arr[1].szName), "Aegis", _TRUNCATE);

        ReplyHeader parsed{};
        const CatalogEntry* entries = nullptr;
        check(ParseReplyPayload(pkt.data(), pkt.size(), parsed, entries), "Catalog reply parses cleanly");
        check(parsed.byCount == 2 && entries != nullptr && entries[0].wDurationSec == 720,
              "Parsed catalog entries match");
        check(!ParseReplyPayload(pkt.data(), pkt.size() - 4, parsed, entries),
              "Truncated catalog reply rejected");
        hdr->byCount = MaxCatalogEntries + 1;
        check(!ParseReplyPayload(pkt.data(), pkt.size(), parsed, entries),
              "Over-cap catalog count rejected");
    }

    // 5. Currency / duration / race formatting
    check(std::string(CurrencyLabel(Currency::Race, 0)) == "Dalant", "Bellato racial currency == Dalant");
    check(std::string(CurrencyLabel(Currency::Race, 1)) == "Disena", "Cora racial currency == Disena");
    check(std::string(CurrencyLabel(Currency::Race, 2)) == "CP", "Accretia racial currency == CP");
    check(UI::NpcBufferWindow::FormatDuration(720) == "12m 00s", "FormatDuration(720) == 12m 00s");
    check(UI::NpcBufferWindow::FormatDuration(1080) == "18m 00s", "FormatDuration(1080) == 18m 00s");
    check(UI::NpcBufferWindow::FormatCost(10000, Currency::Race, 0) == "10,000 Dalant",
          "FormatCost formats commas and racial currency");
    check(UI::NpcBufferWindow::FormatCost(0, Currency::Free, 1) == "Free",
          "FormatCost free mode");

    // 6. Slash command detection & native description sanitizer
    check(Mods::NpcBuffer::IsSlashBufferCommand("/buffer"), "/buffer recognized");
    check(Mods::NpcBuffer::IsSlashBufferCommand("  /NPCBUFF  "), "/NPCBUFF case-insensitive trimmed");
    check(!Mods::NpcBuffer::IsSlashBufferCommand("/buffer extra"), "Extra args not matched");
    check(!Mods::NpcBuffer::IsSlashBufferCommand("hello"), "Normal chat not matched");

    check(Mods::NpcBuffer::SanitizeNativeDescription(nullptr).empty(), "SanitizeNativeDescription(nullptr) -> empty");
    check(Mods::NpcBuffer::SanitizeNativeDescription("  \r\n\t  ").empty(), "SanitizeNativeDescription whitespace -> empty");
    check(Mods::NpcBuffer::SanitizeNativeDescription("  Increases   Dodge\r\n\x07\n  by  30% \t\n") ==
          "Increases Dodge\nby 30%",
          "SanitizeNativeDescription strips control chars, collapses spaces & duplicate newlines");

    // 7. EffectKindDisplayLabel, EffectSummary, CurrencyAtlasRegion, BuildBuffTooltipSummary
    {
        using namespace UI::NpcBufferWindow;
        using UI::EtherAtlas::AtlasRegion;

        check(std::string(EffectKindDisplayLabel(EffectCodeSkill)) == "Skill", "EffectKindDisplayLabel Skill");
        check(std::string(EffectKindDisplayLabel(EffectCodeForce)) == "Force", "EffectKindDisplayLabel Force");
        check(std::string(EffectKindDisplayLabel(EffectCodeClassSkill)) == "Class Skill", "EffectKindDisplayLabel Class Skill");
        check(std::string(EffectKindDisplayLabel(99)) == "Enhancement", "EffectKindDisplayLabel unknown -> Enhancement");

        AtlasRegion reg = AtlasRegion::FrameWindow;
        check(CurrencyAtlasRegion(Currency::Gold, reg) && reg == AtlasRegion::IconCurrencyGold,
              "CurrencyAtlasRegion Gold -> IconCurrencyGold");
        check(CurrencyAtlasRegion(Currency::Race, reg) && reg == AtlasRegion::IconCurrencyGold,
              "CurrencyAtlasRegion Race -> IconCurrencyGold");
        check(CurrencyAtlasRegion(Currency::PvpCash, reg) && reg == AtlasRegion::IconCurrencyCash,
              "CurrencyAtlasRegion PvpCash -> IconCurrencyCash");
        check(CurrencyAtlasRegion(Currency::CashUnsupported, reg) && reg == AtlasRegion::IconCurrencyCash,
              "CurrencyAtlasRegion CashUnsupported -> IconCurrencyCash");
        check(!CurrencyAtlasRegion(Currency::Free, reg), "CurrencyAtlasRegion Free -> false");

        BuffRow row{};
        row.buffKey     = agileKey;
        row.effectCode  = EffectCodeForce;
        row.effectIndex = 18;
        row.level       = 6;
        row.raceMask    = RaceBitBellato;
        row.currency    = Currency::Race;
        row.cost        = 5000;
        row.durationSec = 720;
        row.name        = "Agility";

        // Deterministic fallback summary when description is empty
        const std::string fallbackDesc = EffectSummary(row);
        check(fallbackDesc.find("Force") != std::string::npos &&
              fallbackDesc.find("Lv. 6") != std::string::npos &&
              fallbackDesc.find("12m 00s") != std::string::npos,
              "EffectSummary deterministic fallback includes kind, level, duration");

        // Explicit native description overrides fallback
        row.description = "Increases Dodge Rate by 30%.";
        check(EffectSummary(row) == "Increases Dodge Rate by 30%.",
              "EffectSummary returns native description when present");

        // Tooltip summary: Eligible
        State st{};
        st.open            = true;
        st.playerRace      = 0; // Bellato
        st.isCharged       = true;
        st.premiumRequired = false;
        st.playerIsPremium = false;
        const BuffTooltipSummary sElig = BuildBuffTooltipSummary(row, st);
        check(sElig.eligibility == EligibilityStatus::Eligible &&
              sElig.eligibilityLabel == "Eligible" &&
              sElig.displayName == "Agility" &&
              sElig.kindLabel == "Force" &&
              sElig.levelLabel == "Lv. 6" &&
              sElig.durationLabel == "12m 00s" &&
              sElig.costLabel == "5,000 Dalant" &&
              sElig.hasCurrencyIcon && sElig.currencyIcon == AtlasRegion::IconCurrencyGold,
              "BuildBuffTooltipSummary Eligible");

        // Tooltip summary: PremiumRequired
        State stPrem = st;
        stPrem.premiumRequired = true;
        stPrem.playerIsPremium = false;
        const BuffTooltipSummary sPrem = BuildBuffTooltipSummary(row, stPrem);
        check(sPrem.eligibility == EligibilityStatus::PremiumRequired &&
              sPrem.eligibilityLabel == "Premium Required",
              "BuildBuffTooltipSummary PremiumRequired");

        // Tooltip summary: RaceRestricted (Cora player viewing Bellato buff)
        State stRace = st;
        stRace.playerRace = 1; // Cora
        const BuffTooltipSummary sRace = BuildBuffTooltipSummary(row, stRace);
        check(sRace.eligibility == EligibilityStatus::RaceRestricted &&
              sRace.eligibilityLabel.find("Bellato") != std::string::npos,
              "BuildBuffTooltipSummary RaceRestricted");

        // Tooltip summary: CurrencyUnavailable
        BuffRow rowCash = row;
        rowCash.currency = Currency::CashUnsupported;
        const BuffTooltipSummary sCash = BuildBuffTooltipSummary(rowCash, st);
        check(sCash.eligibility == EligibilityStatus::CurrencyUnavailable &&
              sCash.hasCurrencyIcon && sCash.currencyIcon == AtlasRegion::IconCurrencyCash,
              "BuildBuffTooltipSummary CurrencyUnavailable");
    }

    // 8. GetBottomHudSafeMargin & ComputeSafeViewportAnchor across 720p, 1080p, 1440p, 4K
    {
        using namespace UI::NpcBufferWindow;
        struct Res { float w; float h; };
        const Res resolutions[] = {
            {1280.0f,  720.0f},
            {1920.0f, 1080.0f},
            {2560.0f, 1440.0f},
            {3840.0f, 2160.0f},
        };
        check(GetBottomHudSafeMargin(0.0f) >= 116.0f, "GetBottomHudSafeMargin(0) >= 116px");
        for (const auto& r : resolutions) {
            const float botMargin = GetBottomHudSafeMargin(r.h);
            check(botMargin >= 116.0f, "GetBottomHudSafeMargin >= 116px across 720p..4K");

            const ImVec2 pos = ComputeSafeViewportAnchor(
                0.0f, 0.0f, r.w, r.h, kDefaultWindowWidth, kDefaultWindowHeight);
            const float x0 = pos.x;
            const float y0 = pos.y;
            const float x1 = x0 + kDefaultWindowWidth;
            const float y1 = y0 + kDefaultWindowHeight;

            const float chatW  = std::floor(r.w * 0.233f);
            const float gaugeW = 270.0f;
            const float radarX = r.w - 204.0f;

            check(x0 >= 0.0f && y0 >= 0.0f && x1 <= r.w && y1 <= r.h,
                  "SafeViewportAnchor strictly inside viewport");
            check(y1 <= r.h - botMargin + 0.5f,
                  "SafeViewportAnchor clears bottom HUD quickslot bar");
            check(x0 >= gaugeW,
                  "SafeViewportAnchor clears top-left HP/FP/SP gauges");
            check(x0 >= chatW,
                  "SafeViewportAnchor clears bottom-left chat box floor(W*0.233)");
            check(x1 <= radarX,
                  "SafeViewportAnchor clears top-right minimap/radar");
        }
    }

    // 9. Ether of Heaven headless geometry + DrawBuffRowTooltip + full Render (ZERO UserCallbacks)
    {
        UI::NpcBufferWindow::State st{};
        st.open       = true;
        st.playerRace = 0;
        st.clockSec   = 3.5f;
        st.isCharged  = true;

        UI::NpcBufferWindow::BuffRow r0{};
        r0.buffKey     = agileKey;
        r0.effectCode  = EffectCodeForce;
        r0.effectIndex = 18;
        r0.level       = 6;
        r0.raceMask    = RaceBitBellato;
        r0.currency    = Currency::Race;
        r0.cost        = 5000;
        r0.durationSec = 720;
        r0.name        = "Agility";
        r0.description = "Increases Dodge Rate by 30%.";
        st.rows.push_back(r0);

        ImDrawList dl(ImGui::GetDrawListSharedData());
        dl._ResetForNewFrame();
        dl.PushTexture(io.Fonts->TexRef);
        dl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);
        UI::NpcBufferWindow::RenderChromePreview(&dl, {80.0f, 60.0f}, {464.0f, 436.0f}, st);
        check(dl.VtxBuffer.Size > 0 && dl.IdxBuffer.Size > 0,
              "NpcBufferWindow chrome emits EtherKit/EtherAtlas vertices");
        int previewCallbacks = 0;
        for (int i = 0; i < dl.CmdBuffer.Size; ++i) {
            if (dl.CmdBuffer[i].UserCallback != nullptr) ++previewCallbacks;
        }
        check(previewCallbacks == 0, "NpcBufferWindow chrome preview emits ZERO UserCallback");

        // DrawBuffRowTooltip headless verification
        ImDrawList tipDl(ImGui::GetDrawListSharedData());
        tipDl._ResetForNewFrame();
        tipDl.PushTexture(io.Fonts->TexRef);
        tipDl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);
        UI::NpcBufferWindow::DrawBuffRowTooltip(&tipDl, r0, st, {600.0f, 300.0f}, {0.0f, 0.0f}, {1920.0f, 1080.0f});
        check(tipDl.VtxBuffer.Size > 0 && tipDl.IdxBuffer.Size > 0,
              "DrawBuffRowTooltip emits geometry");
        int tipCallbacks = 0;
        for (int i = 0; i < tipDl.CmdBuffer.Size; ++i) {
            if (tipDl.CmdBuffer[i].UserCallback != nullptr) ++tipCallbacks;
        }
        check(tipCallbacks == 0, "DrawBuffRowTooltip emits ZERO UserCallback");

        // Full NpcBufferWindow::Render pass headless verification
        io.DisplaySize = ImVec2(1920.0f, 1080.0f);
        io.DeltaTime   = 1.0f / 60.0f;
        io.MousePos    = ImVec2(20.0f, 20.0f);
        ImGui::NewFrame();
        UI::NpcBufferWindow::Actions acts{};
        UI::NpcBufferWindow::Render(st, acts, 1.0f / 60.0f, 2000u);
        ImGui::Render();

        ImDrawData* dd = ImGui::GetDrawData();
        check(dd != nullptr && dd->CmdListsCount > 0, "NpcBufferWindow::Render emits ImDrawData");
        int renderVerts = 0;
        int renderCallbacks = 0;
        if (dd) {
            for (int i = 0; i < dd->CmdListsCount; ++i) {
                const ImDrawList* cdl = dd->CmdLists[i];
                renderVerts += cdl->VtxBuffer.Size;
                for (int c = 0; c < cdl->CmdBuffer.Size; ++c) {
                    if (cdl->CmdBuffer[c].UserCallback != nullptr) ++renderCallbacks;
                }
            }
        }
        check(renderVerts > 50, "NpcBufferWindow::Render emits rich Ether geometry");
        check(renderCallbacks == 0, "NpcBufferWindow::Render emits ZERO UserCallback (D3D11 fast bridge safe)");
    }
}
