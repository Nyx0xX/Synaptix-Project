#include "core/Globals.h"
#include "core/FlatDwordMap.h"
#include "hooks/DisplayConfigCodec.h"
#include "nativefix/WarFrameGovernor.h"
#include "nativefix/SynaptixThreadPool.h"
#include "nativefix/RfsAsyncCache.h"
#include "CodecTests.h"
#include "NpcButtonHookTests.h"
#include "BuffExtensionTests.h"
#include "NpcBufferTests.h"
#include "EtherAtlasTests.h"
#define SYNAPTIX_ITEMCOLLECTION_CLIENT_UI_TESTS
#include "ItemCollectionTests.h"
#define SYNAPTIX_AUCTIONHOUSE_CLIENT_UI_TESTS
#include "AuctionHouseTests.h"
#include "PartySizeExpansionTests.h"
#include "mods/ItemLock.h"
#include "mods/GradeVisuals.h"
#include "mods/ItemFormat455Codec.h"
#include "net/UIConfig.h"
#include "net/SocketIO.h"
#include "ui/RecreateLobby.h"
#include "ui/RecreateCharacterSelection.h"
#include "ui/RecreateCharacterCreation.h"
#include "ui/RecreateHudGauges.h"
#include "ui/RecreateWindowChrome.h"
#include "ui/windows/CGUISelectedWindows.h"
#include "ui/windows/CGUIPartyWindow.h"
#include "ui/windows/CGUIAttackPartWindow.h"
#include "ui/windows/CGUIMiniMapWindow.h"
#include "ui/windows/CGUIChatInputWindow.h"
#include "ui/windows/CGUIAutoTakeItemWindow.h"
#include "ui/windows/CGUITrunkWindow.h"
#include "ui/windows/CGUILockWindow.h"
#include "ui/windows/CGUITradeWindow.h"
#include "ui/windows/CGUIPopWindow.h"
#include "ui/windows/CGUIVendingWindows.h"
#include "ui/windows/CGUIExchangeWindow.h"
#include "ui/windows/CGUICashShopWindows.h"
#include "ui/windows/CGUIItemCraftWindows.h"
#include "ui/windows/CGUIClassWindows.h"
#include "ui/windows/CGUIPortalWindows.h"
#include "ui/windows/CGUIGuildWindows.h"
#include "ui/windows/CGUIPatriarchWindows.h"
#include "ui/windows/CGUIRankingVoteWindows.h"
#include "ui/windows/CGUIChipWarWindows.h"
#include "ui/windows/CGUIBattleWindows.h"
#include "ui/windows/CGUIEventNoticeWindows.h"
#include "ui/windows/CGUIUnitWindows.h"
#include "ui/windows/CGUIMiningWindows.h"
#include "ui/windows/CGUISystemWindows.h"
#include <memory>
#include "ui/RadarMarkerGeometry.h"
#include "ui/RadarMapRegistry.h"
#include "ui/ChatCopy.h"
#include "ui/ChatEmotes.h"
#include <sstream>
#include "addresses/RecreateHudGauges.h"
#include "addresses/NativeFont.h"
#include "addresses/RecreateWindowChrome.h"
#include <map>
#include "mods/RecreateLobby.h"
#include <thread>
#include <chrono>
#include <algorithm>
namespace Core { void Log(const char*,...) {} }
namespace Hooks {
namespace NpcButtonHook {
bool RegisterHandler(uint32_t, Callback) { return true; }
void UnregisterHandler(uint32_t) {}
} // namespace NpcButtonHook
} // namespace Hooks
namespace Mods {
ModItemLock& ModItemLock::Get() { static ModItemLock inst; return inst; }
void ModItemLock::Init() {}
void ModItemLock::Shutdown() {}
void ModItemLock::OnPacket(unsigned short, const char*, int) {}
bool ModItemLock::IsSlotLocked(uint8_t, uint8_t) const { return false; }
bool ModItemLock::IsSlotUnlocking(uint8_t, uint8_t, uint32_t&) const { return false; }
bool ModItemLock::IsSerialLocked(uint32_t) const { return false; }
bool ModItemLock::IsSerialUnlocking(uint32_t, uint32_t&) const { return false; }
} // namespace Mods
struct Peer {
    SOCKET listener=INVALID_SOCKET;unsigned short port=0;std::thread worker;
    template<class F> explicit Peer(F reply) {
        listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);Check(listener!=INVALID_SOCKET,"listener");
        sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        Check(bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0,"bind");
        int size=sizeof(address);getsockname(listener,reinterpret_cast<sockaddr*>(&address),&size);port=ntohs(address.sin_port);
        listen(listener,1);
        worker=std::thread([this,reply]{SOCKET client=accept(listener,nullptr,nullptr);if(client!=INVALID_SOCKET){reply(client);closesocket(client);}});
    }
    ~Peer(){closesocket(listener);if(worker.joinable())worker.join();}
};
void Header(SOCKET socket) {
    SynPacketHeader h{};UIConfigProtocol::Request q{};const auto deadline=GetTickCount64()+2000;
    Check(Core::Network::SocketIO::Transfer(socket,reinterpret_cast<char*>(&h),8,false,deadline),"request header");
    Check(h.opcode==1200 && h.length==4,"request identity");
    Check(Core::Network::SocketIO::Transfer(socket,reinterpret_cast<char*>(&q),4,false,deadline),"request body");
}
static void RunModularWindowTests(ImGuiIO& io) {
    auto ptInTri = [](ImDrawList& dl, ImVec2 p) {
        const auto cross = [](ImVec2 a, ImVec2 b, ImVec2 c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        for (int i = 0; i + 2 < dl.IdxBuffer.Size; i += 3) {
            const ImVec2 a = dl.VtxBuffer[dl.IdxBuffer[i]].pos;
            const ImVec2 b = dl.VtxBuffer[dl.IdxBuffer[i + 1]].pos;
            const ImVec2 c = dl.VtxBuffer[dl.IdxBuffer[i + 2]].pos;
            const float c1 = cross(a, b, p), c2 = cross(b, c, p), c3 = cross(c, a, p);
            if ((c1 >= 0 && c2 >= 0 && c3 >= 0) || (c1 <= 0 && c2 <= 0 && c3 <= 0)) return true;
        }
        return false;
    };
    auto testWin = [&](auto fnBg, auto fnFg, auto& p, const char* label) {
        p.chrome.shown = true;
        if (p.chrome.w <= 0) p.chrome.w = 220;
        if (p.chrome.h <= 0) p.chrome.h = 260;
        ImDrawList bg(ImGui::GetDrawListSharedData()), fg(ImGui::GetDrawListSharedData());
        bg._ResetForNewFrame(); bg.PushTexture(io.Fonts->TexRef); bg.PushClipRect({0, 0}, io.DisplaySize);
        fg._ResetForNewFrame(); fg.PushTexture(io.Fonts->TexRef); fg.PushClipRect({0, 0}, io.DisplaySize);
        fnBg(&bg, p);
        fnFg(&fg, p, nullptr);
        Check(bg.VtxBuffer.Size > 0 && fg.VtxBuffer.Size > 0, label);
        Check(!ptInTri(fg, {p.chrome.x + p.chrome.w * 0.5f, p.chrome.y + p.chrome.h * 0.5f}), label);
    };

    // Phase 1 (10 modules)
    {
        auto p = std::make_unique<UI::Windows::CGUISelectedWindows::Params>();
        p->kind = UI::Windows::CGUISelectedWindows::Kind::MobTarget;
        p->hasSubtitle = true;
        p->chrome.x = 50; p->chrome.y = 40; p->chrome.w = 240; p->chrome.h = 68;
        p->chrome.gaugeCount = 1; p->chrome.gauges[0] = {{89, 59, 162, 10}, 0.72f, true};
        testWin(UI::Windows::CGUISelectedWindows::DrawBackdrop, UI::Windows::CGUISelectedWindows::DrawFrame, *p, "Phase1 SelectedWindows MobTarget");

        ImDrawList drops(ImGui::GetDrawListSharedData());
        drops._ResetForNewFrame(); drops.PushTexture(io.Fonts->TexRef); drops.PushClipRect({0, 0}, io.DisplaySize);
        p->dropCount = 3;
        for (int i = 0; i < 3; ++i) p->drops[i] = {105.0f + i * 24.0f, 98.0f, 20.0f, 20.0f};
        UI::Windows::CGUISelectedWindows::DrawFrame(&drops, *p, nullptr);
        for (int i = 0; i < 3; ++i) {
            const auto& slot = p->drops[i];
            Check(!ptInTri(drops, {slot.x + slot.w * 0.5f, slot.y + slot.h * 0.5f}),
                  "selected mob drop frames preserve item icon centers");
        }

        p->kind = UI::Windows::CGUISelectedWindows::Kind::OverheadPlayer;
        p->chrome.w = 104; p->chrome.h = 16;
        p->chrome.gaugeCount = 3;
        p->chrome.gauges[0] = {{50, 40, 100, 5}, 1.0f, true};
        p->chrome.gauges[1] = {{50, 45, 100, 5}, 0.8f, true};
        p->chrome.gauges[2] = {{50, 50, 100, 5}, 0.6f, true};
        testWin(UI::Windows::CGUISelectedWindows::DrawBackdrop, UI::Windows::CGUISelectedWindows::DrawFrame, *p, "Phase1 SelectedWindows OverheadPlayer");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIPartyWindow::Params>();
        p->chrome.x = 20; p->chrome.y = 140; p->chrome.w = 180; p->chrome.h = 480;
        for (int count : {0, 1, 7}) {
            p->memberCount = count; p->extraGaugeCount = count * 3;
            p->chrome.boardCount = count;
            for (int i = 0; i < count; ++i) {
                const float y = 165.0f + i * 60.0f;
                p->chrome.boards[i] = {28, y, 164, 56};
                for (int g = 0; g < 3; ++g) {
                    const int idx = i * 3 + g;
                    p->extraGauges[idx] = {{46, y + 19.0f + g * 12.0f, 47, 10}, g == 0 ? 0.0f : (g == 1 ? 0.5f : 1.0f), true};
                    p->extraGaugeColors[idx] = IM_COL32(180, 100, 100, 255);
                }
            }
            testWin(UI::Windows::CGUIPartyWindow::DrawBackdrop, UI::Windows::CGUIPartyWindow::DrawFrame, *p, "PartyWindow zero, one and seven members");
        }
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIAttackPartWindow::Params>();
        p->chrome.compact = true; p->chrome.x = 240; p->chrome.y = 140; p->chrome.w = 120; p->chrome.h = 131;
        p->chrome.buttonCount = 5;
        for (int i = 0; i < 5; ++i) p->chrome.buttons[i] = {{242, 145.0f + i * 24.0f, 116, 22}, i == 0, false, false, i == 1};
        testWin(UI::Windows::CGUIAttackPartWindow::DrawBackdrop, UI::Windows::CGUIAttackPartWindow::DrawFrame, *p, "Phase1 AttackPartWindow");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIMiniMapWindow::Params>();
        p->chrome.x = 400; p->chrome.y = 40; p->chrome.w = 210; p->chrome.h = 240;
        testWin(UI::Windows::CGUIMiniMapWindow::DrawBackdrop, UI::Windows::CGUIMiniMapWindow::DrawFrame, *p, "Phase1 MiniMapWindow");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIChatInputWindow::Params>();
        p->chrome.compact = true; p->chrome.x = 20; p->chrome.y = 660; p->chrome.w = 275; p->chrome.h = 22;
        testWin(UI::Windows::CGUIChatInputWindow::DrawBackdrop, UI::Windows::CGUIChatInputWindow::DrawFrame, *p, "Phase1 ChatInputWindow");
        ImDrawList compact(ImGui::GetDrawListSharedData());
        compact._ResetForNewFrame(); compact.PushTexture(io.Fonts->TexRef); compact.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::CGUIChatInputWindow::DrawFrame(&compact, *p, nullptr);
        for (const auto& command : compact.CmdBuffer)
            if (command.ElemCount)
                Check(command.ClipRect.y >= p->chrome.y &&
                      command.ClipRect.w <= p->chrome.y + p->chrome.h,
                      "compact chat frame leaves history above untouched");
        p->chrome.shown = false;
        ImDrawList hidden(ImGui::GetDrawListSharedData());
        hidden._ResetForNewFrame(); hidden.PushTexture(io.Fonts->TexRef); hidden.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::CGUIChatInputWindow::DrawBackdrop(&hidden, *p);
        UI::Windows::CGUIChatInputWindow::DrawFrame(&hidden, *p, nullptr);
        Check(hidden.VtxBuffer.empty(), "inactive compact chat produces no overlay");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIAutoTakeItemWindow::Params>();
        p->chrome.x = 320; p->chrome.y = 320; p->chrome.w = 220; p->chrome.h = 260;
        p->chrome.checkCount = 2; p->chrome.checks[0] = {{340, 360, 14, 14}, true, false, true};
        testWin(UI::Windows::CGUIAutoTakeItemWindow::DrawBackdrop, UI::Windows::CGUIAutoTakeItemWindow::DrawFrame, *p, "Phase1 AutoTakeItemWindow");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUITrunkWindow::Params>();
        p->chrome.x = 560; p->chrome.y = 140; p->chrome.w = 230; p->chrome.h = 340;
        p->chrome.slotCount = 2; p->chrome.slots[0] = {{580, 200, 34, 34}, true, false, false};
        testWin(UI::Windows::CGUITrunkWindow::DrawBackdrop, UI::Windows::CGUITrunkWindow::DrawFrame, *p, "Phase1 TrunkWindow");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUILockWindow::Params>();
        p->chrome.x = 400; p->chrome.y = 320; p->chrome.w = 220; p->chrome.h = 180;
        p->chrome.inputCount = 1; p->chrome.inputs[0] = {440, 380, 140, 20};
        testWin(UI::Windows::CGUILockWindow::DrawBackdrop, UI::Windows::CGUILockWindow::DrawFrame, *p, "Phase1 LockWindow");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUITradeWindow::Params>();
        p->chrome.x = 600; p->chrome.y = 120; p->chrome.w = 228; p->chrome.h = 574;
        p->chrome.slotCount = 30;
        for (int side = 0; side < 2; ++side) for (int i = 0; i < 15; ++i) {
            const int n = side * 15 + i;
            p->chrome.slots[n] = {{622.0f + 38.0f * (i % 5), 183.0f + side * 276.0f + 38.0f * (i / 5), 34, 34}, n == 0, n == 16, n == 17};
        }
        p->chrome.inputCount = 2;
        p->chrome.inputs[0] = {633, 593, 105, 12}; p->chrome.inputs[1] = {633, 622, 105, 12};
        testWin(UI::Windows::CGUITradeWindow::DrawBackdrop, UI::Windows::CGUITradeWindow::DrawFrame, *p, "TradeWindow: 30 slots, currency fields and selection");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIPopWindow::Params>();
        p->chrome.x = 120; p->chrome.y = 120; p->chrome.w = 180; p->chrome.h = 220;
        p->hasClip = true; p->clip = {120, 120, 180, 200};
        testWin(UI::Windows::CGUIPopWindow::DrawBackdrop, UI::Windows::CGUIPopWindow::DrawFrame, *p, "Phase1 PopWindow");
    }

    // Phase 2 (10 modules)
    { auto p = std::make_unique<UI::Windows::CGUIVendingWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.slotCount = 1; p->chrome.slots[0] = {{120, 150, 34, 34}, true, false, false}; testWin(UI::Windows::CGUIVendingWindows::DrawBackdrop, UI::Windows::CGUIVendingWindows::DrawFrame, *p, "Phase2 VendingWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIExchangeWindow::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.inputCount = 1; p->chrome.inputs[0] = {120, 150, 100, 18}; testWin(UI::Windows::CGUIExchangeWindow::DrawBackdrop, UI::Windows::CGUIExchangeWindow::DrawFrame, *p, "Phase2 ExchangeWindow"); }
    { auto p = std::make_unique<UI::Windows::CGUICashShopWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 420; p->chrome.h = 380; testWin(UI::Windows::CGUICashShopWindows::DrawBackdrop, UI::Windows::CGUICashShopWindows::DrawFrame, *p, "Phase2 CashShopWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIItemCraftWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 240; p->chrome.h = 310; testWin(UI::Windows::CGUIItemCraftWindows::DrawBackdrop, UI::Windows::CGUIItemCraftWindows::DrawFrame, *p, "Phase2 ItemCraftWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIClassWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 320; p->chrome.h = 360; testWin(UI::Windows::CGUIClassWindows::DrawBackdrop, UI::Windows::CGUIClassWindows::DrawFrame, *p, "Phase2 ClassWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIPortalWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIPortalWindows::DrawBackdrop, UI::Windows::CGUIPortalWindows::DrawFrame, *p, "Phase2 PortalWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIGuildWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 340; p->chrome.h = 400; testWin(UI::Windows::CGUIGuildWindows::DrawBackdrop, UI::Windows::CGUIGuildWindows::DrawFrame, *p, "Phase2 GuildWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIPatriarchWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIPatriarchWindows::DrawBackdrop, UI::Windows::CGUIPatriarchWindows::DrawFrame, *p, "Phase2 PatriarchWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIRankingVoteWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIRankingVoteWindows::DrawBackdrop, UI::Windows::CGUIRankingVoteWindows::DrawFrame, *p, "Phase2 RankingVoteWindows"); }
    {
        auto p = std::make_unique<UI::Windows::CGUIChipWarWindows::Params>();
        p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 240; p->chrome.h = 180;
        p->chrome.gaugeCount = 3;
        for (int i = 0; i < 3; ++i) p->chrome.gauges[i] = {{120, 140.0f + i * 16.0f, 180, 10}, 0.65f, true};
        testWin(UI::Windows::CGUIChipWarWindows::DrawBackdrop, UI::Windows::CGUIChipWarWindows::DrawFrame, *p, "Phase2 ChipWarWindows");
    }

    // Phase 3 (5 modules)
    { auto p = std::make_unique<UI::Windows::CGUIBattleWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIBattleWindows::DrawBackdrop, UI::Windows::CGUIBattleWindows::DrawFrame, *p, "Phase3 BattleWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIEventNoticeWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIEventNoticeWindows::DrawBackdrop, UI::Windows::CGUIEventNoticeWindows::DrawFrame, *p, "Phase3 EventNoticeWindows"); }
    {
        using namespace UI::Windows::CGUIEventNoticeWindows;
        Params p{}; p.chrome.shown = true; p.event = true;
        p.itemCount = 3;
        p.totalCount = 3;
        for (int i = 0; i < 3; ++i) {
            p.itemHitboxes[i] = {800.0f, 50.0f + 45.0f*i, 40.0f, 40.0f};
            p.items[i] = {809.0f, 59.0f + 45.0f*i, 22.0f, 22.0f};
        }
        p.hasInfo = true; p.info = {540.0f, 60.0f, 250.0f, 64.0f};
        p.buttonCount = 2;
        p.buttons[0].rect = {690.0f, 96.0f, 38.0f, 16.0f};
        p.buttons[1].rect = {735.0f, 96.0f, 38.0f, 16.0f};
        ImDrawList frame(ImGui::GetDrawListSharedData());
        frame._ResetForNewFrame(); frame.PushTexture(io.Fonts->TexRef); frame.PushClipRect({0, 0}, io.DisplaySize);
        DrawFrame(&frame, p, nullptr);
        ImDrawList panel(ImGui::GetDrawListSharedData());
        panel._ResetForNewFrame(); panel.PushTexture(io.Fonts->TexRef); panel.PushClipRect({0, 0}, io.DisplaySize);
        DrawBackdrop(&panel, p);
        Check(panel.VtxBuffer.Size > 0, "event list panel draws behind native icons");
        for (const auto& item : p.items)
            Check(!ptInTri(frame, {item.x + item.w/2, item.y + item.h/2}), "event item art stays visible");
        Check(!ptInTri(frame, {600.0f, 78.0f}), "event message stays visible");
        for (const auto& button : p.buttons)
            Check(!ptInTri(frame, {button.rect.x+button.rect.w/2, button.rect.y+button.rect.h/2}),
                  "event response labels stay visible");
        p.event = false; p.notice = true; p.chrome.x = 300; p.chrome.y = 180;
        p.chrome.w = 350; p.chrome.h = 30; p.hasNoticeIcon = true;
        p.noticeIcon = {305, 187, 15, 15}; p.noticeClose.rect = {630, 188, 14, 13};
        ImDrawList notice(ImGui::GetDrawListSharedData());
        notice._ResetForNewFrame(); notice.PushTexture(io.Fonts->TexRef); notice.PushClipRect({0, 0}, io.DisplaySize);
        DrawFrame(&notice, p, nullptr);
        Check(!ptInTri(notice, {450, 195}), "notice text stays visible");
        Check(!ptInTri(notice, {312.5f, 194.5f}), "notice icon stays visible");
        Check(!ptInTri(notice, {637, 194.5f}), "notice close icon stays visible");
    }
    { auto p = std::make_unique<UI::Windows::CGUIUnitWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; p->chrome.w = 300; p->chrome.h = 340; testWin(UI::Windows::CGUIUnitWindows::DrawBackdrop, UI::Windows::CGUIUnitWindows::DrawFrame, *p, "Phase3 UnitWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUIMiningWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUIMiningWindows::DrawBackdrop, UI::Windows::CGUIMiningWindows::DrawFrame, *p, "Phase3 MiningWindows"); }
    { auto p = std::make_unique<UI::Windows::CGUISystemWindows::Params>(); p->chrome.x = 100; p->chrome.y = 100; testWin(UI::Windows::CGUISystemWindows::DrawBackdrop, UI::Windows::CGUISystemWindows::DrawFrame, *p, "Phase3 SystemWindows"); }
    {
        UI::Windows::StandardChrome noHdr{};
        noHdr.shown = true; noHdr.hasTitle = false; noHdr.compact = false;
        noHdr.x = 100.0f; noHdr.y = 100.0f; noHdr.w = 220.0f; noHdr.h = 200.0f;
        ImDrawList noHdrBg(ImGui::GetDrawListSharedData());
        noHdrBg._ResetForNewFrame(); noHdrBg.PushTexture(io.Fonts->TexRef); noHdrBg.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::DrawStandardBackdrop(&noHdrBg, noHdr);
        bool hasFakeHeaderBand = false;
        for (const auto& v : noHdrBg.VtxBuffer) {
            if (std::abs(v.pos.y - 128.0f) < 0.6f) hasFakeHeaderBand = true;
        }
        Check(!hasFakeHeaderBand, "untitled non-compact panel omits fake 28px header band");
    }
    {
        UI::Windows::StandardChrome sb{};
        sb.shown = true; sb.drawWindowShell = false;
        sb.x = 100.0f; sb.y = 100.0f; sb.w = 200.0f; sb.h = 60.0f;
        sb.buttonCount = 1;
        sb.buttons[0] = {{110.0f, 110.0f, 32.0f, 32.0f}, true, false, false, false, true};
        ImDrawList sbBg(ImGui::GetDrawListSharedData()), sbFg(ImGui::GetDrawListSharedData());
        sbBg._ResetForNewFrame(); sbBg.PushTexture(io.Fonts->TexRef); sbBg.PushClipRect({0, 0}, io.DisplaySize);
        sbFg._ResetForNewFrame(); sbFg.PushTexture(io.Fonts->TexRef); sbFg.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::DrawStandardBackdrop(&sbBg, sb);
        UI::Windows::DrawStandardFrame(&sbFg, sb, nullptr);
        Check(sbBg.VtxBuffer.Size == 0, "spriteBacked button emits zero backdrop fill vertices");
        Check(sbFg.VtxBuffer.Size > 0, "spriteBacked button renders foreground hover/active rim");
        Check(!ptInTri(sbFg, {126.0f, 126.0f}), "spriteBacked button center stays uncovered in foreground");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIMiniMapWindow::Params>();
        p->chrome.shown = true; p->chrome.x = 400.0f; p->chrome.y = 40.0f; p->chrome.w = 210.0f; p->chrome.h = 240.0f;
        p->chrome.hasTitle = true; p->chrome.title = {405.0f, 44.0f, 200.0f, 18.0f};
        p->hasViewport = true; p->viewport = {402.0f, 64.0f, 206.0f, 214.0f};
        ImDrawList mmBg(ImGui::GetDrawListSharedData()), mmFg(ImGui::GetDrawListSharedData());
        mmBg._ResetForNewFrame(); mmBg.PushTexture(io.Fonts->TexRef); mmBg.PushClipRect({0, 0}, io.DisplaySize);
        mmFg._ResetForNewFrame(); mmFg.PushTexture(io.Fonts->TexRef); mmFg.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::CGUIMiniMapWindow::DrawBackdrop(&mmBg, *p);
        UI::Windows::CGUIMiniMapWindow::DrawFrame(&mmFg, *p, nullptr);
        Check(mmBg.VtxBuffer.Size > 0 && mmFg.VtxBuffer.Size > 0, "MiniMap draws header backdrop and frame");
        Check(!ptInTri(mmBg, {505.0f, 170.0f}) && !ptInTri(mmFg, {505.0f, 170.0f}),
              "MiniMap viewport center stays transparent in both backdrop and frame");
    }
    {
        auto p = std::make_unique<UI::Windows::CGUIMiningWindows::Params>();
        p->chrome.shown = true; p->chrome.x = 100.0f; p->chrome.y = 100.0f; p->chrome.w = 340.0f; p->chrome.h = 470.0f;
        p->chrome.slotCount = 48;
        p->extraSlotCount = 32;
        for (int i = 0; i < 80; ++i) {
            const float sx = 118.0f + static_cast<float>(i % 8) * 38.0f;
            const float sy = 145.0f + static_cast<float>(i / 8) * 38.0f;
            const UI::Windows::Slot sl{{sx, sy, 34.0f, 34.0f}, (i % 3) == 0, false, i == 79};
            if (i < 48) p->chrome.slots[i] = sl;
            else p->extraSlots[i - 48] = sl;
        }
        ImDrawList amBg(ImGui::GetDrawListSharedData()), amFg(ImGui::GetDrawListSharedData());
        amBg._ResetForNewFrame(); amBg.PushTexture(io.Fonts->TexRef); amBg.PushClipRect({0, 0}, io.DisplaySize);
        amFg._ResetForNewFrame(); amFg.PushTexture(io.Fonts->TexRef); amFg.PushClipRect({0, 0}, io.DisplaySize);
        UI::Windows::CGUIMiningWindows::DrawBackdrop(&amBg, *p);
        UI::Windows::CGUIMiningWindows::DrawFrame(&amFg, *p, nullptr);
        const auto& s79 = p->extraSlots[31].rect;
        Check(amBg.VtxBuffer.Size > 0 && amFg.VtxBuffer.Size > 0, "AutoMining 80-slot grid renders both passes");
        Check(!ptInTri(amFg, {s79.x + s79.w * 0.5f, s79.y + s79.h * 0.5f}),
              "AutoMining 80th slot center stays uncovered in foreground");
    }
    std::cout << "PASS ModularWindows: all 25 modular window renderers across Phases 1-3 verified\n";
}

static void RunItemFormat455Tests() {
    auto pushU16 = [](std::vector<uint8_t>& b, uint16_t v) {
        b.push_back(static_cast<uint8_t>(v & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    };
    auto pushU32 = [](std::vector<uint8_t>& b, uint32_t v) {
        b.push_back(static_cast<uint8_t>(v & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    };
    auto readU16 = [](const uint8_t* p) -> uint16_t {
        uint16_t v = 0; memcpy(&v, p, sizeof(v)); return v;
    };
    auto readU32 = [](const uint8_t* p) -> uint32_t {
        uint32_t v = 0; memcpy(&v, p, sizeof(v)); return v;
    };
    auto readF32 = [](const uint8_t* p) -> float {
        float v = 0.0f; memcpy(&v, p, sizeof(v)); return v;
    };
    auto appendF1Table = [&](std::vector<uint8_t>& out, uint16_t id, const std::vector<std::vector<uint8_t>>& rows, uint32_t rowSize) {
        const uint32_t own = static_cast<uint32_t>(out.size());
        const uint32_t len = 8u + static_cast<uint32_t>(rows.size()) * rowSize;
        pushU16(out, id);
        pushU32(out, len);
        pushU32(out, own);
        pushU32(out, static_cast<uint32_t>(rows.size()));
        pushU32(out, rowSize);
        for (const auto& r : rows) {
            Check(r.size() == rowSize, "test fixture row size");
            out.insert(out.end(), r.begin(), r.end());
        }
    };

    // 1. Native 4.15 Item.edf must NOT trigger 4.55 conversion.
    {
        std::vector<uint8_t> edf415;
        for (uint16_t t = 0; t < 46; ++t) {
            uint32_t rs = 120;
            if (t == 1) rs = 240;
            else if (t == 8) rs = 244;
            else if (t == 11) rs = 232;
            else if (t == 35) rs = 180;
            else if (t == 43) rs = 240;
            std::vector<uint8_t> row(rs, static_cast<uint8_t>(t));
            appendF1Table(edf415, static_cast<uint16_t>(0xF100u + t), {row}, rs);
        }
        const uint32_t rawOwn = static_cast<uint32_t>(edf415.size());
        pushU16(edf415, 0xF12Fu);
        pushU32(edf415, 368u);
        pushU32(edf415, rawOwn);
        edf415.insert(edf415.end(), 368, 0xAA);
        Check(!Mods::Item455Codec::IsItemEdf455(edf415.data(), edf415.size()), "AoP 4.15 Item.edf not misdetected as 4.55");
    }

    // 2. Full RF 4.55 Item.edf -> 4.15 conversion + MountItem extraction.
    Mods::Item455Codec::MountItemRegistryData registry;
    {
        std::vector<uint8_t> edf455;
        for (uint16_t t = 0; t < 46; ++t) {
            uint32_t rs = 120;
            if (t == 1 || t == 2 || t == 3 || t == 4 || t == 5 || t == 7) rs = 244;
            else if (t == 8) rs = 248;
            else if (t == 11) rs = 240;
            else if (t == 35) rs = 212;
            else if (t == 43) rs = 252;

            std::vector<uint8_t> row(rs, 0);
            if (t == 1) {
                row[152] = Mods::GradeVisuals::kGradeMythic; // Grade 11 Absolute Zero [Mythic]
            }
            if (t == 8) {
                row[152] = Mods::GradeVisuals::kGradeMythic;
                float boost = 9.5f;
                memcpy(row.data() + 240, &boost, 4);
                row[244] = 0x5A;
                // 2 native cloak rows so nativeCloakCount == 2.
                std::vector<uint8_t> row1 = row;
                appendF1Table(edf455, static_cast<uint16_t>(0xF100u + t), {row, row1}, rs);
                continue;
            }
            if (t == 11) {
                row[224] = 0x3C;
                row[239] = 0x4D;
            } else if (t == 35) {
                row[160] = 0x12;
                const uint32_t bigVal = 300;
                memcpy(row.data() + 164, &bigVal, 4);
                const uint32_t okVal = 42;
                memcpy(row.data() + 168, &okVal, 4);
                row[204] = 0x77;
            }
            appendF1Table(edf455, static_cast<uint16_t>(0xF100u + t), {row}, rs);
        }

        // Table 46: MountItem (204B/row) with ivevb01 Jet Ski (0xC4150101).
        std::vector<uint8_t> mount(204, 0);
        const uint32_t clcode = 0xC4150101u;
        const uint32_t model = 0x00180001u;
        const uint32_t icon = 999u;
        const int32_t descId = 7;
        const float moveSpd = 12.5f;
        const float eff0 = 0.20f, eff1 = 0.30f;
        memcpy(mount.data() + 4, &clcode, 4);
        memcpy(mount.data() + 8, "FallbackName", 13);
        memcpy(mount.data() + 72, &model, 4);
        memcpy(mount.data() + 76, &icon, 4);
        mount[80] = 1; mount[81] = 1;
        mount[88] = 46;
        memcpy(mount.data() + 132, &descId, 4);
        memcpy(mount.data() + 168, &moveSpd, 4);
        mount[176] = 2; mount[177] = 6; mount[178] = 7;
        memcpy(mount.data() + 184, &eff0, 4);
        memcpy(mount.data() + 188, &eff1, 4);
        appendF1Table(edf455, 0xF12Fu, {mount}, 204);

        // Trailing 0xF130 raw block (400B) -> must become 0xF12F capped at 368B.
        const uint32_t rawOwn = static_cast<uint32_t>(edf455.size());
        pushU16(edf455, 0xF130u);
        pushU32(edf455, 400u);
        pushU32(edf455, rawOwn);
        edf455.insert(edf455.end(), 400, 0x55);

        std::vector<uint8_t> out415;
        Check(Mods::Item455Codec::IsItemEdf455(edf455.data(), edf455.size()), "RF 4.55 Item.edf detected");
        Check(Mods::Item455Codec::ConvertItemEdf455To415(edf455.data(), edf455.size(), out415, registry), "Item.edf 4.55->4.15 conversion succeeds");
        Check(registry.nativeCloakCount == 2 && registry.mounts.size() == 1, "extracted MountItem count & cloak base");
        Check(registry.mounts[0].itemCode == "ivevb01" && registry.mounts[0].assignedCloakIndex == 2, "MountItem clcode decoded & assigned index");
        Check(registry.mounts[0].proxyCloakRow[88] == 8, "proxy Cloak row ListID == 8");
        int32_t proxyExist = 0, proxyUpLim = 0;
        memcpy(&proxyExist, registry.mounts[0].proxyCloakRow.data() + 136, 4);
        memcpy(&proxyUpLim, registry.mounts[0].proxyCloakRow.data() + 148, 4);
        Check(proxyExist == 1, "proxy Cloak IsExist forced to 1 when source is 0");
        Check(proxyUpLim == -1, "proxy Cloak UpLevelLim normalized to -1 when source is 0");
        Check(registry.mounts[0].proxyCloakRow[172] >= 1, "proxy Cloak LevelLim >= 1 when UpLevelLim <= 0");
        Check(registry.mounts[0].proxyCloakRow[173] == 0xFF && registry.mounts[0].proxyCloakRow[175] == 0xFF, "proxy Cloak Expert sentinel 0xFF");
        Check(readF32(registry.mounts[0].proxyCloakRow.data() + 236) == 12.5f, "proxy Cloak BoostSpd preserved");
        Check(registry.mounts[0].proxyCloakRow[184] == 2 && registry.mounts[0].proxyCloakRow[185] == 6 && readF32(registry.mounts[0].proxyCloakRow.data() + 196) == 0.30f, "proxy Cloak effects mapped");

        // Verify all 4 Eff1..4 slots copy even when src[176] == 2 (Jet Ski [Supreme] pattern).
        {
            uint8_t srcSup[Synaptix::Mount455::kMountItem455RowSize] = {};
            uint8_t dstSup[Synaptix::Mount455::kCloakItem415RowSize] = {};
            const float supMoveSpd = 12.50f;
            memcpy(srcSup + 168, &supMoveSpd, 4);
            srcSup[152] = Mods::GradeVisuals::kGradeMythic; // Verify Grade 11 survives Mount proxy conversion
            srcSup[176] = 2; // active flag, NOT effect count
            srcSup[177] = 6; srcSup[178] = 7; srcSup[179] = 5; srcSup[180] = 19;
            const float supFloats[4] = {0.20f, 0.30f, 0.20f, 20.0f};
            memcpy(srcSup + 184, supFloats, sizeof(supFloats));
            Synaptix::Mount455::ConvertMount204ToCloak244Proxy(srcSup, 5, static_cast<int32_t>(Synaptix::Mount455::kMountDescTag | 100u), dstSup);
            Check(dstSup[152] == Mods::GradeVisuals::kGradeMythic, "Mount proxy preserves +152 ItemGrade == 11");
            Check(dstSup[172] == 1, "Supreme proxy LevelLim == 1");
            Check(dstSup[184] == 4, "Supreme proxy copies all 4 effects when src[176]==2");
            Check(dstSup[185] == 6 && dstSup[186] == 7 && dstSup[187] == 5 && dstSup[188] == 19, "Supreme Eff1..4 codes preserved");
            Check(readF32(dstSup + 192) == 0.20f && readF32(dstSup + 196) == 0.30f &&
                  readF32(dstSup + 200) == 0.20f && readF32(dstSup + 204) == 20.0f,
                  "Supreme Eff1..4 floats preserved");
            Check(readF32(dstSup + 236) == 12.50f, "Supreme BoostSpd == 12.50");
        }

        // Verify emitted 4.15 blocks: 46 tables + 1 F1Raw (0xF12F @ 368B).
        size_t pos = 0, bIdx = 0;
        while (pos + 10 <= out415.size()) {
            const uint16_t fid = readU16(out415.data() + pos);
            const uint32_t len = readU32(out415.data() + pos + 2);
            const uint32_t own = readU32(out415.data() + pos + 6);
            Check(own == pos, "emitted F1 own_offset matches stream pos");
            if (bIdx < 46) {
                const uint32_t rs = readU32(out415.data() + pos + 14);
                const uint8_t* r0 = out415.data() + pos + 18;
                if (bIdx == 1) Check(rs == 240 && r0[152] == Mods::GradeVisuals::kGradeMythic, "UpperItem 244->240 preserves +152 ItemGrade == 11");
                if (bIdx == 8) { Check(rs == 244 && r0[152] == Mods::GradeVisuals::kGradeMythic && readF32(r0 + 236) == 9.5f && r0[240] == 0x5A, "CloakItem 248->244 BoostSpd shifted and preserves +152 ItemGrade == 11"); }
                if (bIdx == 11) { Check(rs == 232 && r0[216] == 0x3C && r0[231] == 0x4D, "BulletItem 240->232 tail preserved"); }
                if (bIdx == 35) { Check(rs == 180 && r0[156] == 0x12 && r0[160] == 255 && r0[161] == 42 && r0[172] == 0x77, "NPCLinkItem 212->180 clamped"); }
                if (bIdx == 43) Check(rs == 240, "UnitBullet 252->240");
            } else {
                Check(bIdx == 46 && fid == 0xF12Fu && len == 368u, "0xF130 became 0xF12F capped at 368B");
            }
            pos += 10 + len;
            ++bIdx;
        }
        Check(bIdx == 47 && pos == out415.size(), "exact 47 output blocks");
    }

    // 3. RF 4.55 NDItem.edf (93 sections) -> 91 sections + Mount names & tooltips.
    {
        std::vector<uint8_t> nd455;
        for (size_t s = 0; s < 93; ++s) {
            if (s <= 44) {
                if (s == 44) {
                    pushU32(nd455, 1u);
                    char name[64] = "Jet Ski MK-II";
                    nd455.insert(nd455.end(), name, name + 64);
                } else {
                    pushU32(nd455, 0u);
                }
            } else if (s <= 91) {
                if (s == 91) {
                    pushU32(nd455, 1u);
                    pushU32(nd455, 7u);
                    pushU32(nd455, 1614893089u); // packed/non-sequential reserved dword in 4.55 NDItem s91
                    const char* txt = "High speed hydro-mount";
                    const uint32_t tlen = static_cast<uint32_t>(strlen(txt));
                    pushU32(nd455, tlen);
                    nd455.insert(nd455.end(), txt, txt + tlen);
                } else {
                    pushU32(nd455, 0u);
                }
            } else {
                pushU32(nd455, 0u);
            }
        }
        std::vector<uint8_t> nd415;
        Check(Mods::Item455Codec::IsNdItemEdf455(nd455.data(), nd455.size()), "RF 4.55 NDItem.edf detected");
        Check(Mods::Item455Codec::ConvertNdItemEdf455To415(nd455.data(), nd455.size(), nd415, registry), "NDItem.edf 93->91 conversion succeeds");
        Check(!Mods::Item455Codec::IsNdItemEdf455(nd415.data(), nd415.size()), "Converted 91-section NDItem.edf not misdetected as 4.55");
        Check(std::string(reinterpret_cast<const char*>(registry.mounts[0].proxyCloakRow.data() + 8)) == "Jet Ski MK-II", "NDItem section 44 synced onto proxyCloakRow");
        Check(registry.descByDescId[7] == "High speed hydro-mount", "NDItem section 91 description extracted");
    }

    // 4. RF 4.55 ItemCombine.edf (128B/row) -> 124B/row.
    {
        std::vector<uint8_t> comb455;
        pushU32(comb455, 1u);
        pushU32(comb455, 128u);
        std::vector<uint8_t> row(128, 0);
        row[0] = 0x11; row[7] = 0x22;
        row[8] = 0xEE; // dropped 4B
        const uint32_t commit = 50000u;
        memcpy(row.data() + 12, &commit, 4);
        row[124] = 3; // material count
        comb455.insert(comb455.end(), row.begin(), row.end());
        pushU32(comb455, 0u); pushU32(comb455, 1208u); // block 1

        std::vector<uint8_t> comb415;
        Check(Mods::Item455Codec::IsItemCombineEdf455(comb455.data(), comb455.size()), "4.55 ItemCombine.edf detected");
        Check(Mods::Item455Codec::ConvertItemCombineEdf455To415(comb455.data(), comb455.size(), comb415), "ItemCombine.edf 128->124 conversion succeeds");
        Check(readU32(comb415.data() + 4) == 124u, "ItemCombine output row_size == 124");
        Check(comb415[8] == 0x11 && comb415[15] == 0x22, "ItemCombine prefix 0..8 preserved");
        Check(readU32(comb415.data() + 16) == 50000u && comb415[8 + 120] == 3, "ItemCombine Commit/+120 shifted cleanly");
        Check(readU32(comb415.data() + 8 + 124 + 4) == 1208u, "ItemCombine block 1 preserved");
    }

    // 5. TW 4.55 91-section NDItem.edf (en-ph): detected cleanly without conversion,
    // detects Name64 shortages against Item.edf, and falls back Big5/empty Mount names to itemCode + fallbackDesc.
    {
        std::vector<uint8_t> edfBig5;
        for (size_t t = 0; t < 46; ++t) {
            uint32_t rs = 120u;
            if (t == 1 || t == 2 || t == 3 || t == 4 || t == 5 || t == 7) rs = 244u;
            else if (t == 6) rs = 240u;
            else if (t == 8) rs = 248u;
            else if (t == 11) rs = 240u;
            else if (t == 35) rs = 212u;
            else if (t == 43) rs = 252u;
            std::vector<uint8_t> r0(rs, 0), r1(rs, 0);
            if (t == 6) {
                const uint32_t c0 = 0xC6000001u, c1 = 0xC6000002u;
                memcpy(r0.data() + 4, &c0, 4);
                memcpy(r1.data() + 4, &c1, 4);
                appendF1Table(edfBig5, static_cast<uint16_t>(0xF100u + t), {r0, r1}, rs);
            } else {
                appendF1Table(edfBig5, static_cast<uint16_t>(0xF100u + t), {r0}, rs);
            }
        }
        std::vector<uint8_t> mountBig5(204, 0);
        const uint32_t clcode = 0xC4150101u; // ivevb01
        memcpy(mountBig5.data() + 4, &clcode, 4);
        // Simulate raw Big5 non-ASCII bytes in 4.55 Item.edf Name[64]
        const uint8_t big5Bytes[] = {0xAA, 0xDF, 0xB8, 0xD5, 0x00};
        memcpy(mountBig5.data() + 8, big5Bytes, sizeof(big5Bytes));
        mountBig5[88] = 46;
        const int32_t descId = 7;
        memcpy(mountBig5.data() + 132, &descId, 4);
        appendF1Table(edfBig5, 0xF12Fu, {mountBig5}, 204);
        const uint32_t rawOwnBig5 = static_cast<uint32_t>(edfBig5.size());
        pushU16(edfBig5, 0xF130u); pushU32(edfBig5, 8u); pushU32(edfBig5, rawOwnBig5);
        edfBig5.insert(edfBig5.end(), 8, 0);

        Mods::Item455Codec::MountItemRegistryData reg91;
        std::vector<uint8_t> outItem91;
        Check(Mods::Item455Codec::ConvertItemEdf455To415(edfBig5.data(), edfBig5.size(), outItem91, reg91),
              "91-sec test: 4.55 Item.edf converted");
        Check(reg91.tableRowCounts[6] == 2u, "tableRowCounts[6] recorded == 2");

        // Build 91-section NDItem.edf: s=0..43 Name64 (s=6 has only 1 entry < 2), s=44..89 Desc, s=90 Dungeon Desc.
        std::vector<uint8_t> nd91;
        for (size_t s = 0; s < 91; ++s) {
            if (s <= 43) {
                if (s == 6) {
                    pushU32(nd91, 1u);
                    char wname[64] = "WeaponZero";
                    nd91.insert(nd91.end(), wname, wname + 64);
                } else {
                    pushU32(nd91, 0u);
                }
            } else {
                pushU32(nd91, 0u);
            }
        }

        Mods::Item455Codec::NdItemInspection insp91{};
        Check(!Mods::Item455Codec::IsNdItemEdf455(nd91.data(), nd91.size()), "91-sec NDItem not flagged as 93-sec 4.55");
        Check(Mods::Item455Codec::InspectNdItemEdf(nd91.data(), nd91.size(), insp91), "InspectNdItemEdf accepts 91-sec");
        Check(insp91.layout == Mods::Item455Codec::NdItemLayout::Sections91, "NdItemLayout::Sections91 detected");

        std::vector<uint8_t> passthroughOut;
        bool wasConverted = true;
        Check(Mods::Item455Codec::ProcessNdItemEdf(nd91.data(), nd91.size(), passthroughOut, reg91, insp91, wasConverted),
              "ProcessNdItemEdf handles 91-sec");
        Check(!wasConverted && passthroughOut.empty(), "91-sec NDItem passed through without rewrite");
        Check(reg91.ndLayout == Mods::Item455Codec::NdItemLayout::Sections91, "registry recorded Sections91");
        Check(reg91.ndNameCounts[6] == 1u && reg91.ndNameCounts[6] < reg91.tableRowCounts[6],
              "NDItem section 6 shortage detected (1 < 2)");
        const std::string fallbackMountName(reinterpret_cast<const char*>(reg91.mounts[0].proxyCloakRow.data() + 8));
        Check(fallbackMountName == "ivevb01", "Non-ASCII Big5 rawRow+8 falls back to decoded itemCode ivevb01");
        Check(!reg91.mounts[0].fallbackDesc.empty(), "91-sec NDItem populates Mount fallbackDesc");
        Check(Synaptix::Mount455::DecodeClCode(0xD2130C75u, "iw") == "iwstm75", "Weapon clcode decodes iwstm75 for OOB fallback");
    }

    // 6. 93-section ProcessNdItemEdf populates section counts and converts cleanly.
    {
        std::vector<uint8_t> nd93;
        for (size_t s = 0; s < 93; ++s) {
            if (s == 6) {
                pushU32(nd93, 2u);
                char w0[64] = "W0", w1[64] = "W1";
                nd93.insert(nd93.end(), w0, w0 + 64);
                nd93.insert(nd93.end(), w1, w1 + 64);
            } else if (s == 44) {
                pushU32(nd93, 1u);
                char m0[64] = "Jet Ski ZH";
                nd93.insert(nd93.end(), m0, m0 + 64);
            } else {
                pushU32(nd93, 0u);
            }
        }
        Mods::Item455Codec::MountItemRegistryData reg93 = registry;
        Mods::Item455Codec::NdItemInspection insp93{};
        std::vector<uint8_t> conv91;
        bool wasConverted = false;
        Check(Mods::Item455Codec::ProcessNdItemEdf(nd93.data(), nd93.size(), conv91, reg93, insp93, wasConverted),
              "ProcessNdItemEdf converts 93-sec");
        Check(wasConverted && !conv91.empty() && insp93.layout == Mods::Item455Codec::NdItemLayout::Sections93,
              "93-sec NDItem flagged converted with Sections93 layout");
        Check(reg93.ndNameCounts[6] == 2u, "93-sec ndNameCounts[6] == 2");
        Check(std::string(reinterpret_cast<const char*>(reg93.mounts[0].proxyCloakRow.data() + 8)) == "Jet Ski ZH",
              "93-sec Mount name overrides fallback");
    }

    std::cout << "PASS ItemFormat455Tests: Item.edf 4.55->4.15, Grade 11 preservation, NDItem 91/93, Big5/OOB fallback, ItemCombine 128->124, MountItem Jet Ski proxy\n";
}

static void RunGradeVisualsTests() {
    using GV = Mods::GradeVisuals;
    static_assert(GV::kMaxDisplayGrade == 11, "kMaxDisplayGrade must be 11");
    static_assert(GV::kGradeCount == 12, "kGradeCount must be 12");
    static_assert(GV::kGradeInfernal == 10, "kGradeInfernal must be 10");
    static_assert(GV::kGradeMythic == 11, "kGradeMythic must be 11");

    const D3DCOLOR expected[GV::kGradeCount] = {
        0xFFC8D9FF, // 0
        0xFFFFFF80, // 1
        0xFFBD91FF, // 2
        0xFFFC9D07, // 3
        0xFF0099FF, // 4
        0xFFFFCCFF, // 5
        0xFF9AF0FC, // 6
        0xFF66FF66, // 7
        0xFF66FF66, // 8
        0xFFECD0A6, // 9
        0xFFFF2400, // 10 - Blood-Hellfire Crimson
        0xFF2E6BFF  // 11 - Deep Abyssal Electric Cobalt
    };

    for (BYTE g = 0; g < GV::kGradeCount; ++g) {
        Check(GV::GetGradeColor(g) == expected[g], "GradeVisuals::GetGradeColor exact ARGB 0..11");
    }

    // Out-of-range grades (12, 18 legacy Card/Test items, 255) fall back cleanly to Grade 0.
    for (BYTE invalid : {BYTE(12), BYTE(18), BYTE(127), BYTE(255)}) {
        Check(GV::GetGradeColor(invalid) == expected[0], "Out-of-range grade falls back to Grade 0");
        Check(!GV::IsValidDisplayGrade(invalid), "Out-of-range grade is not a valid display grade");
        Check(!GV::HasShimmerBorder(invalid), "Out-of-range grade does not shimmer");
    }

    // IsValidDisplayGrade: strictly 1..11.
    Check(!GV::IsValidDisplayGrade(0), "Grade 0 is not a graded display border");
    for (BYTE g = 1; g <= GV::kMaxDisplayGrade; ++g) {
        Check(GV::IsValidDisplayGrade(g), "Grades 1..11 are valid display grades");
    }

    // HasShimmerBorder: strictly 10 and 11.
    for (BYTE g = 0; g < GV::kGradeCount; ++g) {
        const bool expectedShimmer = (g == 10 || g == 11);
        Check(GV::HasShimmerBorder(g) == expectedShimmer, "HasShimmerBorder strictly true for Grades 10 and 11");
    }

    // Helper verifying a 3-stop shimmer color stays within [min(trough,mid,peak), max(trough,mid,peak)] per RGB channel with alpha == 0xFF.
    auto checkChannelBounds3 = [](D3DCOLOR col, D3DCOLOR c0, D3DCOLOR c1, D3DCOLOR c2, const char* msg) {
        const BYTE a = static_cast<BYTE>((col >> 24) & 0xFFu);
        const BYTE r = static_cast<BYTE>((col >> 16) & 0xFFu);
        const BYTE g = static_cast<BYTE>((col >> 8) & 0xFFu);
        const BYTE b = static_cast<BYTE>(col & 0xFFu);
        const BYTE rMin = (std::min)((std::min)(static_cast<BYTE>((c0 >> 16) & 0xFFu), static_cast<BYTE>((c1 >> 16) & 0xFFu)), static_cast<BYTE>((c2 >> 16) & 0xFFu));
        const BYTE rMax = (std::max)((std::max)(static_cast<BYTE>((c0 >> 16) & 0xFFu), static_cast<BYTE>((c1 >> 16) & 0xFFu)), static_cast<BYTE>((c2 >> 16) & 0xFFu));
        const BYTE gMin = (std::min)((std::min)(static_cast<BYTE>((c0 >> 8) & 0xFFu), static_cast<BYTE>((c1 >> 8) & 0xFFu)), static_cast<BYTE>((c2 >> 8) & 0xFFu));
        const BYTE gMax = (std::max)((std::max)(static_cast<BYTE>((c0 >> 8) & 0xFFu), static_cast<BYTE>((c1 >> 8) & 0xFFu)), static_cast<BYTE>((c2 >> 8) & 0xFFu));
        const BYTE bMin = (std::min)((std::min)(static_cast<BYTE>(c0 & 0xFFu), static_cast<BYTE>(c1 & 0xFFu)), static_cast<BYTE>(c2 & 0xFFu));
        const BYTE bMax = (std::max)((std::max)(static_cast<BYTE>(c0 & 0xFFu), static_cast<BYTE>(c1 & 0xFFu)), static_cast<BYTE>(c2 & 0xFFu));
        Check(a == 0xFF && r >= rMin && r <= rMax && g >= gMin && g <= gMax && b >= bMin && b <= bMax, msg);
    };

    // Grade 10 (Infernal Dragonborn): 3-stop dual opposing comets, period = 1500 ms.
    Check(GV::EvaluateShimmerColor(10, 0, 0.0f) == GV::kShimmerInfernalPeak, "Grade 10 comet hits peak at t=0");
    Check(GV::EvaluateShimmerColor(10, 375, 0.0f) == GV::kShimmerInfernalTrough, "Grade 10 comet hits dark blood trough at quarter-period");
    Check(GV::EvaluateShimmerColor(10, 750, 0.0f) == GV::kShimmerInfernalPeak, "Grade 10 opposing comet hits peak at half-period");
    Check(GV::EvaluateShimmerColor(10, 0, 0.0f) == GV::EvaluateShimmerColor(10, 1500, 0.0f), "Grade 10 exact 1500ms periodicity");
    for (ULONGLONG t = 0; t <= 1500; t += 30) {
        const D3DCOLOR c = GV::EvaluateShimmerColor(10, t, 0.0f);
        checkChannelBounds3(c, GV::kShimmerInfernalTrough, GV::kShimmerInfernalMid, GV::kShimmerInfernalPeak, "Grade 10 shimmer stays in 3-stop RGB bounds");
        Check(c == GV::EvaluateShimmerColor(10, t + 1500, 0.0f), "Grade 10 shimmer periodic across cycles");
    }

    // Grade 11 (Absolute Zero [Mythic]): 3-stop dual opposing comets, period = 1350 ms.
    Check(GV::EvaluateShimmerColor(11, 0, 0.0f) == GV::kShimmerMythicPeak, "Grade 11 comet hits lightning peak at t=0");
    Check(GV::EvaluateShimmerColor(11, 675, 0.0f) == GV::kShimmerMythicPeak, "Grade 11 opposing comet hits lightning peak at half-period");
    Check(GV::EvaluateShimmerColor(11, 0, GV::kHalfPi) == GV::kShimmerMythicTrough, "Grade 11 perpendicular phase hits abyssal navy trough");
    Check(GV::EvaluateShimmerColor(11, 0, 0.0f) == GV::EvaluateShimmerColor(11, 1350, 0.0f), "Grade 11 exact 1350ms periodicity");
    for (ULONGLONG t = 0; t <= 1350; t += 27) {
        const D3DCOLOR c = GV::EvaluateShimmerColor(11, t, 0.0f);
        checkChannelBounds3(c, GV::kShimmerMythicTrough, GV::kShimmerMythicMid, GV::kShimmerMythicPeak, "Grade 11 shimmer stays in 3-stop RGB bounds");
        Check(c == GV::EvaluateShimmerColor(11, t + 1350, 0.0f), "Grade 11 shimmer periodic across cycles");
    }

    // EvaluateShimmerCorners & EvaluateShimmerPerimeter8: opposing corners match (2 opposing comets), adjacent corners oppose.
    {
        D3DCOLOR tl = 0, tr = 0, br = 0, bl = 0;
        GV::EvaluateShimmerCorners(10, 0, tl, tr, br, bl);
        Check(tl == GV::kShimmerInfernalPeak && br == GV::kShimmerInfernalPeak, "Grade 10 opposing TL/BR comets peak together at t=0");
        Check(tr == GV::kShimmerInfernalTrough && bl == GV::kShimmerInfernalTrough, "Grade 10 opposing TR/BL plunge to dark blood trough at t=0");

        GV::EvaluateShimmerCorners(11, 0, tl, tr, br, bl);
        Check(tl == GV::kShimmerMythicPeak && br == GV::kShimmerMythicPeak, "Grade 11 opposing TL/BR comets peak together at t=0");
        Check(tr == GV::kShimmerMythicTrough && bl == GV::kShimmerMythicTrough, "Grade 11 opposing TR/BL plunge to abyssal navy trough at t=0");

        D3DCOLOR pts[8]{};
        GV::EvaluateShimmerPerimeter8(11, 120, pts);
        Check(pts[0] == pts[4] && pts[1] == pts[5] && pts[2] == pts[6] && pts[3] == pts[7],
              "8-point perimeter has exact dual opposing comet symmetry");

        // Non-shimmer grades return uniform static grade color across all 4 corners.
        GV::EvaluateShimmerCorners(4, 500, tl, tr, br, bl);
        Check(tl == expected[4] && tr == expected[4] && br == expected[4] && bl == expected[4], "Non-shimmer corners stay static");
    }

    // LerpColorArgb & ClipAxisAlignedQuad: CPU quad clipping + bilinear ARGB interpolation.
    {
        auto nearEq = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };

        // 1. LerpColorArgb boundary clamping and mid-channel interpolation.
        const D3DCOLOR cA = D3DCOLOR_ARGB(0xFF, 0x00, 0x40, 0x80);
        const D3DCOLOR cB = D3DCOLOR_ARGB(0x00, 0xFF, 0x80, 0x40);
        Check(GV::LerpColorArgb(cA, cB, -0.5f) == cA, "LerpColorArgb clamps t < 0 to c0");
        Check(GV::LerpColorArgb(cA, cB, 0.0f) == cA, "LerpColorArgb t == 0 returns c0");
        Check(GV::LerpColorArgb(cA, cB, 1.0f) == cB, "LerpColorArgb t == 1 returns c1");
        Check(GV::LerpColorArgb(cA, cB, 1.5f) == cB, "LerpColorArgb clamps t > 1 to c1");
        Check(GV::LerpColorArgb(cA, cB, 0.5f) == D3DCOLOR_ARGB(0x80, 0x80, 0x60, 0x60),
              "LerpColorArgb t == 0.5 interpolates A, R, G, B cleanly");
        Check(GV::LerpColorArgb(D3DCOLOR_ARGB(0xFF, 0x10, 0x20, 0x30),
                                D3DCOLOR_ARGB(0x00, 0x10, 0x20, 0x30), 0.25f) ==
                  D3DCOLOR_ARGB(0xBF, 0x10, 0x20, 0x30),
              "LerpColorArgb t == 0.25 alpha fade precision");

        // 2. Unclipped passthrough (pClipRect == nullptr).
        GV::ClippedQuad q{};
        const D3DCOLOR kTL = D3DCOLOR_ARGB(0xFF, 0xFF, 0x24, 0x00);
        const D3DCOLOR kTR = D3DCOLOR_ARGB(0x80, 0xFF, 0x7A, 0x00);
        const D3DCOLOR kBL = D3DCOLOR_ARGB(0x40, 0x00, 0x55, 0xFF);
        const D3DCOLOR kBR = D3DCOLOR_ARGB(0x00, 0x88, 0xE8, 0xFF);
        Check(GV::ClipAxisAlignedQuad(10.5f, 20.5f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, nullptr, q),
              "ClipAxisAlignedQuad unclipped passthrough succeeds");
        Check(nearEq(q.x, 10.5f) && nearEq(q.y, 20.5f) && nearEq(q.w, 32.0f) && nearEq(q.h, 32.0f),
              "ClipAxisAlignedQuad unclipped preserves exact geometry");
        Check(q.cTL == kTL && q.cTR == kTR && q.cBL == kBL && q.cBR == kBR,
              "ClipAxisAlignedQuad unclipped preserves exact corner colors");

        // 3. Fully inside clip rect preserves exact geometry and colors.
        const RECT enclosingClip{0, 0, 100, 100};
        Check(GV::ClipAxisAlignedQuad(10.5f, 20.5f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &enclosingClip, q),
              "ClipAxisAlignedQuad fully inside clip succeeds");
        Check(nearEq(q.x, 10.5f) && nearEq(q.y, 20.5f) && nearEq(q.w, 32.0f) && nearEq(q.h, 32.0f) &&
              q.cTL == kTL && q.cTR == kTR && q.cBL == kBL && q.cBR == kBR,
              "ClipAxisAlignedQuad fully inside clip preserves exact rect and colors");

        // 4. Fully outside clip rect (all 4 sides + touching edge) culled.
        const RECT outsideLeft{0, 0, 10, 100};
        const RECT outsideRight{60, 0, 100, 100};
        const RECT outsideTop{0, 0, 100, 20};
        const RECT outsideBottom{0, 60, 100, 100};
        const RECT touchingEdge{0, 0, 100, 20};
        Check(!GV::ClipAxisAlignedQuad(10.0f, 20.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &outsideLeft, q),
              "ClipAxisAlignedQuad culls quad outside right of clip");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 20.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &outsideRight, q),
              "ClipAxisAlignedQuad culls quad outside left of clip");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 20.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &outsideTop, q),
              "ClipAxisAlignedQuad culls quad below clip");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 20.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &outsideBottom, q),
              "ClipAxisAlignedQuad culls quad above clip");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 20.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &touchingEdge, q),
              "ClipAxisAlignedQuad culls zero-area edge touch");

        // 5. Degenerate / inverted clip rects & zero/negative quads rejected.
        const RECT zeroClip{10, 10, 10, 40};
        const RECT invertedXClip{50, 10, 20, 40};
        const RECT invertedYClip{10, 50, 40, 20};
        Check(!GV::ClipAxisAlignedQuad(10.0f, 10.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &zeroClip, q),
              "ClipAxisAlignedQuad rejects zero-width clip rect");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 10.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &invertedXClip, q),
              "ClipAxisAlignedQuad rejects inverted-X clip rect");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 10.0f, 32.0f, 32.0f, kTL, kTR, kBL, kBR, &invertedYClip, q),
              "ClipAxisAlignedQuad rejects inverted-Y clip rect");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 10.0f, 0.0f, 32.0f, kTL, kTR, kBL, kBR, nullptr, q),
              "ClipAxisAlignedQuad rejects zero-width quad");
        Check(!GV::ClipAxisAlignedQuad(10.0f, 10.0f, 32.0f, -2.0f, kTL, kTR, kBL, kBR, nullptr, q),
              "ClipAxisAlignedQuad rejects negative-height quad");

        // 6. Half-clipped Top, Bottom, Left, Right with exact diagonal-alpha interpolation (0xFF -> 0x00 at 50% == 0x80).
        const D3DCOLOR solid = D3DCOLOR_ARGB(0xFF, 0xFF, 0x24, 0x00);
        const D3DCOLOR clear = D3DCOLOR_ARGB(0x00, 0xFF, 0x24, 0x00);
        const D3DCOLOR halfA = D3DCOLOR_ARGB(0x80, 0xFF, 0x24, 0x00);

        // Top half clipped off (y=[100..140], clip top=120 -> keeps [120..140]).
        const RECT clipTop{90, 120, 150, 160};
        Check(GV::ClipAxisAlignedQuad(100.0f, 100.0f, 40.0f, 40.0f, solid, solid, clear, clear, &clipTop, q),
              "ClipAxisAlignedQuad top-half clip succeeds");
        Check(nearEq(q.x, 100.0f) && nearEq(q.y, 120.0f) && nearEq(q.w, 40.0f) && nearEq(q.h, 20.0f),
              "ClipAxisAlignedQuad top-half clamps y and h");
        Check(q.cTL == halfA && q.cTR == halfA && q.cBL == clear && q.cBR == clear,
              "ClipAxisAlignedQuad top-half interpolates top edge alpha to 0x80");

        // Bottom half clipped off (y=[100..140], clip bottom=120 -> keeps [100..120]).
        const RECT clipBottom{90, 90, 150, 120};
        Check(GV::ClipAxisAlignedQuad(100.0f, 100.0f, 40.0f, 40.0f, solid, solid, clear, clear, &clipBottom, q),
              "ClipAxisAlignedQuad bottom-half clip succeeds");
        Check(nearEq(q.x, 100.0f) && nearEq(q.y, 100.0f) && nearEq(q.w, 40.0f) && nearEq(q.h, 20.0f),
              "ClipAxisAlignedQuad bottom-half clamps h");
        Check(q.cTL == solid && q.cTR == solid && q.cBL == halfA && q.cBR == halfA,
              "ClipAxisAlignedQuad bottom-half interpolates bottom edge alpha to 0x80");

        // Left half clipped off (x=[100..140], clip left=120 -> keeps [120..140]).
        const RECT clipLeft{120, 90, 160, 150};
        Check(GV::ClipAxisAlignedQuad(100.0f, 100.0f, 40.0f, 40.0f, solid, clear, solid, clear, &clipLeft, q),
              "ClipAxisAlignedQuad left-half clip succeeds");
        Check(nearEq(q.x, 120.0f) && nearEq(q.y, 100.0f) && nearEq(q.w, 20.0f) && nearEq(q.h, 40.0f),
              "ClipAxisAlignedQuad left-half clamps x and w");
        Check(q.cTL == halfA && q.cBL == halfA && q.cTR == clear && q.cBR == clear,
              "ClipAxisAlignedQuad left-half interpolates left edge alpha to 0x80");

        // Right half clipped off (x=[100..140], clip right=120 -> keeps [100..120]).
        const RECT clipRight{90, 90, 120, 150};
        Check(GV::ClipAxisAlignedQuad(100.0f, 100.0f, 40.0f, 40.0f, solid, clear, solid, clear, &clipRight, q),
              "ClipAxisAlignedQuad right-half clip succeeds");
        Check(nearEq(q.x, 100.0f) && nearEq(q.y, 100.0f) && nearEq(q.w, 20.0f) && nearEq(q.h, 40.0f),
              "ClipAxisAlignedQuad right-half clamps w");
        Check(q.cTL == solid && q.cBL == solid && q.cTR == halfA && q.cBR == halfA,
              "ClipAxisAlignedQuad right-half interpolates right edge alpha to 0x80");

        // 7. Simultaneous 2D clip (bilinear RGB + Alpha across X and Y) + Forged Energy Frame bounds check.
        const RECT clip2D{110, 110, 130, 130}; // center [0.25..0.75] x [0.25..0.75] of [100..140]
        const D3DCOLOR bTL = D3DCOLOR_ARGB(0xFF, 0x00, 0x00, 0x00);
        const D3DCOLOR bTR = D3DCOLOR_ARGB(0xFF, 0xFF, 0x00, 0x00);
        const D3DCOLOR bBL = D3DCOLOR_ARGB(0x00, 0x00, 0xFF, 0x00);
        const D3DCOLOR bBR = D3DCOLOR_ARGB(0x00, 0xFF, 0xFF, 0x00);
        Check(GV::ClipAxisAlignedQuad(100.0f, 100.0f, 40.0f, 40.0f, bTL, bTR, bBL, bBR, &clip2D, q),
              "ClipAxisAlignedQuad 2D clip succeeds");
        Check(nearEq(q.x, 110.0f) && nearEq(q.y, 110.0f) && nearEq(q.w, 20.0f) && nearEq(q.h, 20.0f),
              "ClipAxisAlignedQuad 2D clip clamps all 4 edges");
        Check(q.cTL == D3DCOLOR_ARGB(0xBF, 0x40, 0x40, 0x00) &&
              q.cTR == D3DCOLOR_ARGB(0xBF, 0xBF, 0x40, 0x00) &&
              q.cBL == D3DCOLOR_ARGB(0x40, 0x40, 0xBF, 0x00) &&
              q.cBR == D3DCOLOR_ARGB(0x40, 0xBF, 0xBF, 0x00),
              "ClipAxisAlignedQuad 2D bilinear ARGB interpolation exact");

        // Shimmer comet strip clipped at scroll boundary stays within 3-stop RGB bounds and clip bounds.
        D3DCOLOR pts11[8]{};
        GV::EvaluateShimmerPerimeter8(11, 225, pts11);
        const RECT scrollClip{200, 300, 234, 318};
        Check(GV::ClipAxisAlignedQuad(200.5f, 300.5f, 2.0f, 32.0f, pts11[0], pts11[0], pts11[6], pts11[6], &scrollClip, q),
              "ClipAxisAlignedQuad clips Grade 11 Forged Energy Frame edge at scroll boundary");
        Check(q.x >= scrollClip.left && q.y >= scrollClip.top &&
              (q.x + q.w) <= scrollClip.right && (q.y + q.h) <= scrollClip.bottom,
              "Clipped shimmer quad stays strictly inside scroll clip rect");
        checkChannelBounds3(q.cTL, GV::kShimmerMythicTrough, GV::kShimmerMythicMid, GV::kShimmerMythicPeak,
                            "Clipped Grade 11 cTL stays in 3-stop RGB bounds");
        checkChannelBounds3(q.cBL, GV::kShimmerMythicTrough, GV::kShimmerMythicMid, GV::kShimmerMythicPeak,
                            "Clipped Grade 11 cBL stays in 3-stop RGB bounds");
    }

    std::cout << "PASS GradeVisualsTests: palette 0..11, fallback >=12, display/shimmer guards, 3-stop dual-comet bounds & periodicity, CPU quad clipping\n";
}
int main(int argc,char**argv) {
 try {
    RunGradeVisualsTests();
    RunItemFormat455Tests();
    {
      using namespace UI::ChatCopy;
      const Segment parts[]={{"User: ",6},{"hello world",11}};
      std::string line;
      Check(Compose(parts,2,0,4,line) && line=="User: hello","chat copy joins styled segments and respects wrapped line boundary");
      Check(Compose(parts+1,1,6,10,line) && line=="world","chat copy selects a continuation line");
      Check(!Compose(parts,2,0,99,line) && line.empty(),"chat copy rejects invalid bounds");
      const Segment zero[]={{"a\0b",3}};
      Check(!Compose(zero,1,0,2,line),"chat copy rejects embedded NUL");
    }
    Check(argc==3,"args fixtures repoRoot");CodecTests(argv[1]);
    {
      using namespace UI::RadarMapRegistry;Bounds bounds{-10,-20,30,40};
      std::istringstream in("MapA -10 -20 30 40 first.spr\nMapB -10 -20 30 40 second.spr\n");
      Check(Select(in,"mapb",bounds)=="second.spr","radar registry selects exact map name and bounds");
      std::istringstream ambiguous("MapA -10 -20 30 40 first.spr\nMapB -10 -20 30 40 second.spr\n");
      Check(Select(ambiguous,"unknown",bounds).empty(),"radar registry rejects ambiguous bounds");
      std::istringstream unique("MapA -10 -20 30 40 first.spr\nMapB -10 -20 30 40 first.spr\n");
      Check(Select(unique,"unknown",bounds)=="first.spr","radar registry accepts shared geometry");
      std::istringstream bad("MapA -10 -20 30 40 ../escape.spr\n");Check(Select(bad,"MapA",bounds).empty(),"radar registry rejects unsafe paths");
      std::cout<<"PASS Radar map registry selection and safe fallback\n";
    }

    {
      using UI::RadarMarkerGeometry::Classify;
      const auto center=Classify(0,0,137,117,2,2);Check(center.valid && center.inside,"radar square centre");
      const auto corner=Classify(60,50,137,117,2,2);Check(corner.valid && corner.inside,"radar square corner beyond native circle");
      const auto right=Classify(100,25,137,117,2,2);Check(right.valid && !right.inside && std::abs(right.edgeX-66.5f)<.001f && std::abs(right.edgeY-16.625f)<.001f,"radar right edge ray intersection");
      const auto top=Classify(-10,-100,137,117,2,2);Check(top.valid && !top.inside && std::abs(top.edgeY+56.5f)<.001f,"radar top edge ray intersection");
      Check(!Classify(0,0,3,3,2,2).valid && !Classify(NAN,0,137,117,2,2).valid,"radar invalid geometry fallback");
      for(float dx:{-200.f,-60.f,0.f,60.f,200.f})for(float dy:{-200.f,-50.f,0.f,50.f,200.f}) {
        const auto r=Classify(dx,dy,137,117,6,6);Check(r.valid,"radar finite sample valid");
        if(dx!=0 || dy!=0){Check(std::abs(r.edgeX)<=62.501f && std::abs(r.edgeY)<=52.501f,"radar edge remains inside board");
          Check(std::abs(std::abs(r.edgeX)-62.5f)<.002f || std::abs(std::abs(r.edgeY)-52.5f)<.002f,"direction reaches rectangle edge");
          Check(std::abs(r.edgeX*dy-r.edgeY*dx)<.01f,"direction retains ray angle");}
      }

      std::cout<<"PASS Radar marker rectangle and direction intersections\n";
    }

    {
      namespace A=Addresses::RecreateWindowChrome;
      Check(A::TitleMatches(true,215,6,217,22,210,0,228),"Force live 217px strip at x+5 y+6 is accepted");
      Check(A::TitleMatches(true,107,6,217,22,100,0,232),"Help live 217px strip at x+7 y+6 inside 232px window is accepted");
      Check(!A::TitleMatches(false,107,6,217,22,100,0,232),"Help 7px inset still rejected when narrowTitle is false");
      Check(A::TitleMatches(true,5,6,218,22,0,0,228),"Skill standard strip is accepted");
      Check(A::TitleMatches(false,6,6,308,22,0,0,320),"Macro six-pixel title inset retained");
      Check(!A::TitleMatches(false,215,6,217,22,210,0,228) && !A::TitleMatches(true,215,36,217,22,210,0,228),"title tolerance limited to Skill/Force dimensions and actual title band");
      char text[8]{};float ratio=-1;
      const uint8_t zero[]={0,11,0,0,10},four[]={4,11,0,0,10},twelve[]={1,2,11,0,0,10},full[]={9,9,11,9,9,10},hundred[]={1,0,0,11,0,0,10};
      Check(A::DecodeSkillForceExp(zero,5,text,ratio) && std::string(text)=="0.00%" && ratio==0,"decode zero native EXP glyphs");
      Check(A::DecodeSkillForceExp(four,5,text,ratio) && std::string(text)=="4.00%" && std::abs(ratio-400.0f/9999)<0.00001f,"decode low native EXP exactly");
      Check(A::DecodeSkillForceExp(twelve,6,text,ratio) && std::string(text)=="12.00%" && std::abs(ratio-1200.0f/9999)<0.00001f,"decode multi-digit EXP");
      Check(A::DecodeSkillForceExp(full,6,text,ratio) && std::string(text)=="99.99%" && ratio==1,"native full EXP normalization retained");
      Check(A::DecodeSkillForceExp(hundred,7,text,ratio) && std::string(text)=="100.00%" && ratio==1,"preserve displayed percent with bounded fill");
      const uint8_t invalid[]={0,11,255,0,10},wrongPoint[]={0,12,0,0,10};
      Check(!A::DecodeSkillForceExp(invalid,5,text,ratio) && !A::DecodeSkillForceExp(wrongPoint,5,text,ratio) && !A::DecodeSkillForceExp(zero,4,text,ratio) && !A::DecodeSkillForceExp(zero,8,text,ratio) && !A::DecodeSkillForceExp(nullptr,5,text,ratio),"unknown glyphs and lengths retain native EXP path");
      std::cout<<"PASS Skill/Force native title geometry and exact EXP glyph decoding\n";
    }
    {
      namespace N=Addresses::NativeFont;
      constexpr uintptr_t image=0x400000;
      Check(N::UseReplacement(image+N::PrimaryFontRva,image,1,"Tahoma",true),"native primary Latin Tahoma is replaced");
      Check(!N::UseReplacement(image+N::SymbolFontRva,image,1,"Tahoma",true) && !N::UseReplacement(image+N::LargeSymbolFontRva,image,1,"Tahoma",true),"native symbol fonts stay untouched");
      Check(!N::UseReplacement(image+N::PrimaryFontRva,image,128,"Tahoma",true),"native non-Latin charset keeps glyph coverage");
      Check(!N::UseReplacement(image+N::PrimaryFontRva,image,1,"Tahoma",false),"native font disable retains original");
      Check(!N::UseReplacement(image+N::PrimaryFontRva,image,1,nullptr,true) && !N::UseReplacement(image+N::PrimaryFontRva,image,1,"MS Gothic",true),"unknown or null native face passes through");
      std::cout<<"PASS NativeFont policy: primary Latin only, symbol/charset/disable/unknown passthrough\n";
    }
    Mods::RecreateLobby::PressLease press;
    {
      using Lobby=Mods::RecreateLobby;
      Lobby::RearmGate rearm;
      constexpr uintptr_t first=0xFF011C;
      for(unsigned i=0;i<3;++i) {
        uintptr_t owner=first+300*i;
        Check(Lobby::ReleaseOwnedPress(owner,first) && !owner,"cancel clears exact lobby native press owner");
      }
      uintptr_t other=first+1;
      Check(!Lobby::ReleaseOwnedPress(other,first) && other==first+1,"other control ownership is preserved");
      uintptr_t none=0;
      Check(!Lobby::ReleaseOwnedPress(none,first),"empty ownership is unchanged");
      // Intro press is polled even with callbacks detached. Clearing only its
      // flags would leave this owner stranded and reject every subsequent down.
      uintptr_t owner=first;
      Check(!rearm.Observe(false,false,false),"intro press cannot arm callbacks");
      Check(Lobby::ReleaseOwnedPress(owner,first),"intro cancellation releases native ownership");
      Check(!rearm.Observe(true,false,true),"held mouse waits for release");
      Check(!rearm.Observe(true,true,false),"cached native press delays rearm");
      Check(!rearm.Observe(true,true,true),"first clean update keeps observers detached");
      Check(rearm.Observe(true,true,true),"complete clean update restores callbacks");
      press.Arm(first,7,3,true);
      Check(press.Consume(first,7,3,true),"fresh press after intro cancellation activates once");
      rearm.Reset(); press.Cancel();
      Check(!press.Consume(first,7,3,true),"old release after focus loss cannot activate");
      Check(!rearm.Observe(true,true,true),"focus loss resets clean update history");
      Check(!rearm.Observe(false,true,true),"blocked update resets rearm history");
      Check(!rearm.Observe(true,true,true) && rearm.Observe(true,true,true),"focus recovery waits for another complete update");
      std::cout<<"PASS Lobby native ownership cancellation and post-poll release rearm\n";
    }
    press.Arm(412,7,3,true);Check(press.Consume(412,7,3,true),"one complete press");
    Check(!press.Consume(412,7,3,true),"duplicate action rejected");
    press.Arm(412,7,3,true);Check(!press.Consume(412,7,4,true),"focus epoch rejects delayed release");
    press.Arm(412,7,3,true);Check(!press.Consume(412,8,3,true),"resized layout rejects delayed release");
    press.Arm(412,7,3,true);Check(!press.Consume(712,7,3,true),"different sender rejected");
    press.Arm(412,7,3,true);Check(!press.Consume(412,7,3,false),"drag out/disabled/modal rejected");
    press.Arm(412,7,3,true);press.Cancel();Check(!press.Consume(412,7,3,true),"cancel cannot replay");
    Mods::RecreateLobby::RoutingGate routing;
    for(int i=0;i<3;++i){routing.Begin(true);routing.Plain();routing.Title();routing.End();}
    Check(routing.Ready(),"three correct frames unlock routing");
    routing.Begin(true);routing.Title();routing.Plain();routing.End();Check(!routing.Ready(),"wrong render ordering fails closed");
    for(int i=0;i<3;++i){routing.Begin(true);routing.Plain();routing.Title();routing.End();}
    routing.Begin(false);routing.End();Check(!routing.Ready(),"new state/dimension mismatch fails closed");
    Mods::RecreateLobby::LifecycleEpochs lifecycle;
    const auto visualLease=lifecycle.Layout(), inputLease=lifecycle.Input();
    press.Arm(412,7,inputLease,true);
    lifecycle.FocusLost();
    Check(lifecycle.Layout()==visualLease,"Alt-Tab preserves visual ownership");
    Check(lifecycle.Input()!=inputLease && !press.Consume(412,7,lifecycle.Input(),true),"Alt-Tab rejects held click");
    const auto focusedInput=lifecycle.Input();lifecycle.LayoutChanged();
    Check(lifecycle.Layout()!=visualLease && lifecycle.Input()!=focusedInput,"resize/reset invalidates both ownerships");
    std::cout<<"PASS production native press lease and three-frame routing/focus gates\n";
    {
      using Lobby=Mods::RecreateLobby;
      Lobby::RearmGate rearm;
      Check(Lobby::CanRetainLayout(10,true),"Credits retains the custom lobby layout");
      routing.Begin(false);routing.End();
      Check(!routing.Ready() && Lobby::CanRetainLayout(9,true),"first frame back retains the layout before routing revalidates");
      Check(!rearm.Observe(false,false,true) && !rearm.Observe(true,false,true),"held Credits Back cannot rearm lobby input");
      Check(!rearm.Observe(true,true,true) && rearm.Observe(true,true,true),"release and clean updates rearm lobby input");
      Check(!Lobby::CanRetainLayout(12,true) && !Lobby::CanRetainLayout(10,false),"character selection and lost readiness release the layout");
      std::cout<<"PASS Credits return retains the lobby layout and requires fresh input\n";
    }

    WSADATA startup{};Check(WSAStartup(MAKEWORD(2,2),&startup)==0,"WSA startup");
    {
      Peer peer([](SOCKET client){Header(client);UIConfigProtocol::LobbyText text;text.text[0]="Configured Lobby";text.flags=0;
        const auto body=UIConfigProtocol::Encode(text);SynPacketHeader h{SYN_PACKET_MAGIC,1201,static_cast<uint32_t>(body.size())};
        std::vector<char> bytes(reinterpret_cast<char*>(&h),reinterpret_cast<char*>(&h)+8);bytes.insert(bytes.end(),body.begin(),body.end());
        for(size_t offset=0;offset<bytes.size();) {
          const size_t chunk=offset==0?3:(std::min)(static_cast<size_t>(32),bytes.size()-offset);
          send(client,bytes.data()+offset,static_cast<int>(chunk),0);offset+=chunk;
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }});
      Check(Core::Network::UIConfig::Fetch("127.0.0.1",peer.port),"fragmented response");
      Check(Core::Network::UIConfig::Acquire().text[0]=="Configured Lobby","published text");
    }
    {
      Peer peer([](SOCKET client){Header(client);SynPacketHeader h{SYN_PACKET_MAGIC,1201,16385};send(client,reinterpret_cast<char*>(&h),8,0);});
      Check(!Core::Network::UIConfig::Fetch("127.0.0.1",peer.port),"oversized header reject");
      Check(Core::Network::UIConfig::Acquire().text[0]=="Configured Lobby","failed fetch retains snapshot");
    }
    {
      Peer peer([](SOCKET client){Header(client);std::this_thread::sleep_for(std::chrono::milliseconds(1800));});
      const auto begin=GetTickCount64();Check(!Core::Network::UIConfig::Fetch("127.0.0.1",peer.port),"deadline reject");
      Check(GetTickCount64()-begin<1750,"total deadline");
    }
    std::cout<<"PASS client transport: split I/O, oversize, immutable fallback, bounded timeout\n";
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const std::string fonts=std::string(argv[2])+"/content/client/Synaptix/Fonts/";
    auto* controls=io.Fonts->AddFontFromFileTTF((fonts+"bahnschrift.ttf").c_str(),18);
    auto* title=io.Fonts->AddFontFromFileTTF((fonts+"Cinzel.ttf").c_str(),44);
    Check(controls && title && io.Fonts->Build(),"actual font atlas");UI::RecreateLobby::BindFonts(title,controls);
    const int modes[][2]={{1024,768},{1280,720},{1366,768},{1920,1080}};
    for(const auto& mode:modes){
      const auto layout=UI::RecreateLobby::CalculateLayout(mode[0],mode[1]);
      Check(layout.valid && UI::RecreateLobby::Prepare(layout,UIConfigProtocol::LobbyText()),"default text layout fit");
      io.DisplaySize=ImVec2(static_cast<float>(mode[0]),static_cast<float>(mode[1]));io.DeltaTime=1.0f/60;
      ImGui::NewFrame();UI::RecreateLobby::Presentation p;p.layout=layout;UI::RecreateLobby::Render(p);ImGui::Render();
      Check(ImGui::GetDrawData()->TotalVtxCount>0,"draw geometry");
    }
    Check(!UI::RecreateLobby::ControlsRevealed(0),"controls hidden while intro holds");
    Check(!UI::RecreateLobby::CalculateLayout(800,600).valid,"unsupported mode fallback");
    UIConfigProtocol::LobbyText longText;longText.text[0]=std::string(128,'W');longText.text[3]=std::string(48,'W');
    Check(UI::RecreateLobby::Prepare(UI::RecreateLobby::CalculateLayout(1366,768),longText),"long text fallback fit");
    const auto benchmarkLayout=UI::RecreateLobby::CalculateLayout(1366,768);
    Check(UI::RecreateLobby::Prepare(benchmarkLayout,UIConfigProtocol::LobbyText()),"benchmark layout");
    io.DisplaySize=ImVec2(1366,768);std::vector<double> renderMilliseconds;
    for(int i=0;i<550;++i){
      const auto start=std::chrono::steady_clock::now();
      ImGui::NewFrame();UI::RecreateLobby::Presentation frame;frame.layout=benchmarkLayout;
      UI::RecreateLobby::Render(frame);UI::RecreateLobby::RenderWatermark(1366,768);ImGui::Render();
      if(i>=50)renderMilliseconds.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    }
    Check(UI::RecreateLobby::ControlsRevealed(0),"intro reveals controls");
    std::sort(renderMilliseconds.begin(),renderMilliseconds.end());
    std::cout<<"CPU ImGui+UI median_ms="<<renderMilliseconds[250]<<" p95_ms="<<renderMilliseconds[475]
      <<" vertices="<<ImGui::GetDrawData()->TotalVtxCount<<" (headless CPU measurement; excludes native hooks/GPU)\n";
    std::cout<<"PASS actual ImGui font/layout/draw: four modes + oversize-text/native-size fallback\n";
    {
      namespace Lobby=UI::RecreateLobby;
      auto veilFrame=[&](bool waiting,bool relog){
        ImGui::NewFrame();
        const bool drawn=Lobby::Veil(1366,768,waiting,relog);
        ImGui::Render();
        return drawn;
      };
      Check(!veilFrame(false,false),"ordinary re-entry keeps the short lobby transition");
      Check(veilFrame(true,true),"gameplay relog covers the server wait even after the first intro");
      Check(veilFrame(false,true),"gameplay relog covers the first native lobby frame");
      const auto* veil=ImGui::GetDrawData()->CmdLists[0];
      Check(veil->VtxBuffer.Size>=4 && veil->VtxBuffer[0].pos.x==0 && veil->VtxBuffer[0].pos.y==0 &&
        veil->VtxBuffer[2].pos.x==1366 && veil->VtxBuffer[2].pos.y==768 &&
        (veil->VtxBuffer[0].col>>IM_COL32_A_SHIFT)==255,"relog veil is opaque and full-screen on lobby arrival");
      io.DeltaTime=.75f;
      for(int i=0;i<4;++i) Check(veilFrame(false,true),"slow frames count against the routing warm-up budget");
      Check(!veilFrame(false,true),"stalled routing still reveals the native fallback");
      io.DeltaTime=1.0f/60;
      ImGui::NewFrame();ImGui::Render();
      Check(veilFrame(false,true),"later relog gets a new warm-up budget");
      std::cout<<"PASS lobby relog veil: opaque return frame, bounded fallback, repeated relog\n";
    }
    // Character Selection V2: the custom deck fits every supported mode, and the entrance reveals the controls.
    namespace CS=UI::RecreateCharacterSelection;
    CS::BindFonts(title,controls);
    Check(!CS::CalculateLayout(800,600).valid,"selection unsupported mode fallback");
    CS::Presentation selection;selection.data.slots[0].occupied=true;selection.data.race=2;selection.data.level=55;selection.data.currency=1234567;
    selection.data.gold=890;selection.data.name=std::string(16,'W');selection.data.currencyLabel="CP";selection.data.goldLabel="GOLD";selection.data.serial=1;
    selection.top=selection.bottom=1;selection.shown.fill(true);
    // The first entrance of the session holds, then plays in full.
    const auto first=CS::CalculateLayout(1366,768);
    Check(first.valid && CS::Prepare(first),"selection layout fit");
    io.DisplaySize=ImVec2(1366,768);selection.layout=first;selection.entry=1;
    int frames=0;
    for(;frames<240 && !CS::ControlsRevealed(selection.entry);++frames){
      ImGui::NewFrame();CS::Render(selection);ImGui::Render();
      if(frames==3)Check(!CS::ControlsRevealed(selection.entry),"selection controls hidden while the entrance holds");
    }
    Check(CS::ControlsRevealed(selection.entry) && frames>=90,"selection first entrance reveals after the hold");
    for(const auto& mode:modes){
      const auto layout=CS::CalculateLayout(mode[0],mode[1]);const auto& c=layout.controls;
      Check(layout.valid && CS::Prepare(layout),"selection layout fit");
      Check(c[3].x+c[3].w<c[0].x && c[0].x+c[0].w<c[4].x && c[4].x+c[4].w<c[1].x && c[1].x+c[1].w<mode[0]-layout.card.x-220*layout.scale,"selection deck order");
      Check(layout.card.y+layout.card.h<c[4].y && layout.card.x+layout.card.w<=mode[0]/2-220*layout.scale && c[5].y+c[5].h<layout.card.y,"selection card clear");
      io.DisplaySize=ImVec2(static_cast<float>(mode[0]),static_cast<float>(mode[1]));
      selection.layout=layout;selection.custom=(&mode!=&modes[0]);selection.entry+=1;selection.data.serial+=1;
      for(int i=0;i<4;++i){ImGui::NewFrame();CS::Render(selection);ImGui::Render();}
      Check(ImGui::GetDrawData()->TotalVtxCount>0,"selection draw geometry");
    }
    // A re-entry (Prev/Next, back from Creation) starts at the card cue.
    selection.entry+=1;int again=0;
    for(;again<240 && !CS::ControlsRevealed(selection.entry);++again){ImGui::NewFrame();CS::Render(selection);ImGui::Render();}
    Check(CS::ControlsRevealed(selection.entry) && again<frames/2,"selection re-entry is short");
    std::cout<<"PASS character selection V2 layout/draw: four modes, fallback plates, entrance "<<frames<<" frames, re-entry "<<again<<" frames\n";
    // Character Creation V1: each screen draws on synthetic native rectangles, never over the native pieces it keeps (card, class
    // icons, name well), and empty or undrawable native labels take the fallback text.
    namespace CC=UI::RecreateCharacterCreation;
    CC::BindFonts(title,controls);Check(CC::Ready(),"creation fonts ready");
    io.DisplaySize=ImVec2(1366,768);
    auto creationFrames=[&](const CC::Presentation& p,int count){for(int i=0;i<count;++i){ImGui::NewFrame();CC::Render(p);ImGui::Render();}return ImGui::GetDrawData()->TotalVtxCount;};
    // Any visible triangle over the point (the kept native pieces must stay uncovered).
    auto covered=[](float x,float y){
      const ImDrawData* data=ImGui::GetDrawData();
      for(int l=0;l<data->CmdListsCount;++l){
        const ImDrawList* list=data->CmdLists[l];
        for(const auto& cmd:list->CmdBuffer)for(unsigned i=0;i+2<cmd.ElemCount;i+=3){
          const ImDrawVert* v[3];bool clear=true;
          for(unsigned k=0;k<3;++k){v[k]=&list->VtxBuffer[cmd.VtxOffset+list->IdxBuffer[cmd.IdxOffset+i+k]];if((v[k]->col>>IM_COL32_A_SHIFT)&255)clear=false;}
          if(clear)continue;
          auto side=[&](const ImDrawVert* a,const ImDrawVert* b){return (b->pos.x-a->pos.x)*(y-a->pos.y)-(b->pos.y-a->pos.y)*(x-a->pos.x);};
          const float s0=side(v[0],v[1]),s1=side(v[1],v[2]),s2=side(v[2],v[0]);
          if((s0>=0&&s1>=0&&s2>=0)||(s0<=0&&s1<=0&&s2<=0))if(s0!=0||s1!=0||s2!=0)return true;
        }
      }
      return false;
    };
    auto control=[](int x,int y,int w,int h,const char* label){CC::Control c;c.rect={x,y,w,h};c.shown=true;c.label=label;return c;};
    auto line=[](int x,int y,int w,int h,const char* text){CC::Line l;l.rect={x,y,w,h};l.text=text;l.shown=true;return l;};
    // Race (13): native containers 464x135 and the bottom bar, tabs 143x38, footer buttons 220x36.
    CC::Presentation race;race.width=1366;race.height=768;race.entries={1,1,1,1};
    auto& r=race.race;r.shown=true;r.top={451,10,464,135};r.bottom={573,640,220,118};r.card={493,160,380,440};r.cardShown=true;
    r.tabs={{control(457,95,143,38,"BELLATO"),control(612,95,143,38,"CORA"),control(767,95,143,38,"ACCRETIA")}};r.selected=1;
    r.ok=control(573,664,220,36,"OK");r.cancel=control(573,710,220,36,"CANCEL");
    Check(creationFrames(race,60)>0,"creation race geometry");
    Check(!covered(683,380) && !covered(500,170) && !covered(866,590),"creation race card art stays uncovered");
    // Fallbacks: empty or undrawable native labels give the same plates as the English names (no plate shows an empty label).
    r.ok.shown=r.cancel.shown=false;r.selected=-1;
    const int named=creationFrames(race,2);
    for(auto& tab:r.tabs)tab.label.clear();
    Check(creationFrames(race,2)==named,"creation empty tab labels fall back");
    for(auto& tab:r.tabs)tab.label="\xE4\xB8\xAD\xE6\x96\x87";
    Check(creationFrames(race,2)==named,"creation undrawable tab labels fall back");
    // Attribute (16), window 211x466 at the right edge: three or four class icons (Accretia has three) sit in holes.
    CC::Presentation attribute;attribute.width=1366;attribute.height=768;attribute.entries={1,1,1,1};
    auto& a=attribute.attribute;a.shown=true;a.window={1125,150,211,466};a.title="CREATE CHARACTER";a.heading=line(1135,186,191,14,"CLASS");
    for(int i=0;i<4;++i)a.icons[static_cast<size_t>(i)]=control(1137+48*i,206,40,40,"");
    a.selected=2;a.name=line(1135,256,191,16,"RANGER");a.note=line(1135,274,191,14,"RANGED COMBAT");
    for(int i=0;i<3;++i)a.sections[static_cast<size_t>(i)]=line(1135,296+(i==0?0:(i==1?66:166)),191,14,"");
    for(int i=0;i<12;++i){auto& b=a.bars[static_cast<size_t>(i)];const int y=312+16*i+(i>=3?16:0)+(i>=9?16:0);b.label=line(1141,y,60,12,"");b.track={1210,y+2,110,8};b.value=.1f*static_cast<float>(i%10);b.shown=true;}
    a.ok=control(1135,570,92,30,"OK");a.cancel=control(1234,570,92,30,"CANCEL");
    Check(creationFrames(attribute,60)>0,"creation attribute geometry");
    for(int i=0;i<4;++i)Check(!covered(1157.0f+48*i,226) && !covered(1137.5f+48*i,206.5f) && !covered(1176.5f+48*i,245.5f),"creation class icons stay uncovered");
    a.icons[3].shown=false;creationFrames(attribute,2);
    Check(covered(1157.0f+48*3,226) && !covered(1157.0f+48*2,226),"creation removed icon is panel, kept icons stay open");
    // Create (17), window 178x326: seven rows (gender 29 px label, the others 71 px) and the name well.
    CC::Presentation create;create.width=1366;create.height=768;create.entries={1,1,1,1};
    auto& c=create.create;c.shown=true;c.window={1158,180,178,326};c.title="CREATE CHARACTER";c.heading=line(1168,216,158,14,"APPEARANCE");
    for(int j=0;j<7;++j){auto& row=c.rows[static_cast<size_t>(j)];const int y=236+24*j,lw=j==0?29:71,lx=1247-lw/2;
      row.shown=true;row.left=control(lx-23,y,21,17,"");row.right=control(lx+lw+2,y,21,17,"");row.value=line(lx,y,lw,17,j==0?"FEMALE":"HAIR 3");}
    c.nameLabel=line(1168,412,158,14,"NAME");const CC::Rect edit{1180,432,134,18};c.well=CC::Grow(edit,CC::NameWellX,CC::NameWellY);c.wellShown=true;
    c.ok=control(1168,466,75,28,"OK");c.cancel=control(1251,466,75,28,"CANCEL");
    Check(creationFrames(create,60)>0,"creation create geometry");
    Check(!covered(1247,441),"creation name box centre stays uncovered");
    Check(!covered(1180.5f,432.5f) && !covered(1313.5f,449.5f),"creation name box corners stay uncovered");
    // Rotate (17): two plates on the native buttons over the bottom gradient.
    CC::Presentation rotate;rotate.width=1366;rotate.height=768;rotate.entries={1,1,1,1};
    rotate.rotate.shown=true;rotate.rotate.bar={453,712,460,46};rotate.rotate.left=control(458,717,220,36,"");rotate.rotate.right=control(688,717,220,36,"");
    Check(creationFrames(rotate,60)>0,"creation rotate geometry");
    // Everything together, under a modal (calm), at the smallest supported mode.
    create.race=race.race;create.attribute={};create.rotate=rotate.rotate;create.modal=true;io.DisplaySize=ImVec2(1024,768);create.width=1024;
    Check(creationFrames(create,30)>0,"creation combined modal geometry");
    // V2 custom layout: header top left, action row scrim, at the supported modes. Native pieces stay uncovered; header text is drawn.
    {
      const int modes[4][2]={{1024,768},{1280,720},{1366,768},{1920,1080}};
      for(const auto& mode:modes){
        io.DisplaySize=ImVec2(static_cast<float>(mode[0]),static_cast<float>(mode[1]));
        CC::Presentation v=attribute;a.icons[3].shown=true;v=attribute;v.width=mode[0];v.height=mode[1];v.custom={false,true,true,true};
        v.attribute.window={mode[0]-241,60,211,466};
        const int plain=creationFrames(v,2);v.custom={false,false,false,false};const int legacy=creationFrames(v,2);v.custom={false,true,true,true};
        Check(creationFrames(v,60)>0 && creationFrames(v,2)!=legacy && plain>0,"creation V2 attribute header differs from V1 and draws");
        CC::Presentation c2=create;c2.width=mode[0];c2.height=mode[1];c2.custom={false,true,true,true};
        Check(creationFrames(c2,60)>0,"creation V2 create geometry");
        CC::Presentation r2=race;r2.width=mode[0];r2.height=mode[1];r2.custom={true,false,false,false};r2.race.selected=1;r2.race.ok.shown=r2.race.cancel.shown=true;
        const int moved=creationFrames(r2,60);r2.custom={};Check(moved>0 && moved!=creationFrames(r2,2) && !covered(683,380),"creation V2 race header moves and card stays uncovered");
      }
      io.DisplaySize=ImVec2(1366,768);
    }
    std::cout<<"PASS character creation V1 draw: race/attribute/create/rotate, kept native pieces uncovered, label fallbacks\n";
    {
      namespace H=UI::RecreateHudGauges;
      {
        namespace A=Addresses::RecreateHudGauges;
        Check(A::IsQuickNumberStrip(0x400000+A::SpriteObjectVtableRva,0x400000,4,1,1),"verified ten-number sprite is replaceable");
        Check(!A::IsQuickNumberStrip(0x400000+A::SpriteObjectVtableRva,0x400000,4,1,0),"row background cannot be suppressed as numbers");
        Check(!A::IsQuickNumberStrip(0x400000+A::SpriteObjectVtableRva,0x400000,6,1,1),"inventory sprite cannot be suppressed as numbers");
        Check(!A::IsQuickNumberStrip(0x123456,0x400000,4,1,1),"unexpected sprite class retains native drawing");
        std::map<uintptr_t,uintptr_t> memory;
        constexpr uintptr_t window=0x10000, rootHead=0x40000, pageHead=0x50000;
        const auto row=[&](unsigned i){return window+A::LinkRows+A::LinkRowStride*i;};
        const auto setList=[&](uintptr_t owner,uintptr_t head,std::initializer_list<uintptr_t> children){
          memory[owner+92]=head;memory[owner+96]=children.size();
          uintptr_t at=head;unsigned i=0;
          for(const auto child:children){const uintptr_t next=head+16+16*i++;memory[at]=next;memory[next+8]=child;at=next;}
          memory[at]=head;
        };
        const auto read=[&](uintptr_t at){auto it=memory.find(at);return it==memory.end()?uintptr_t(0):it->second;};
        memory[window+A::LinkPage+A::Visible]=1;
        for(unsigned i=0;i<5;++i)memory[row(i)+A::Visible]=1;
        setList(window,rootHead,{window+A::LinkPage,row(1),row(2),row(3),row(4)});
        setList(window+A::LinkPage,pageHead,{row(0)});
        Check(A::AttachedQuickRows(window,read)==31,"all five attached quick rows");
        setList(window,rootHead,{window+A::LinkPage,row(1),row(3),row(4)});
        Check(A::AttachedQuickRows(window,read)==27,"closed row excluded despite visible flag and stale rectangle");
        setList(window,rootHead,{window+A::LinkPage});
        Check(A::AttachedQuickRows(window,read)==1,"collapsed board only draws active page row");
        setList(window+A::LinkPage,pageHead,{row(4)});
        Check(A::AttachedQuickRows(window,read)==16,"active row follows page switch");
        setList(window,rootHead,{window+A::LinkPage,row(0),row(1),row(2),row(3)});
        Check(A::AttachedQuickRows(window,read)==31,"reopening restores all rows with different active row");
        memory[window+96]=1000;
        Check(A::AttachedQuickRows(window,read)==0,"corrupt list falls back without unbounded traversal");
        std::cout<<"PASS quick row lifecycle: close, collapse, active switch, reopen, corrupt list\n";
      }
      H::BindFonts(io.Fonts->Fonts[0],io.Fonts->Fonts[0]);
      for(int glyph=0;glyph<6;++glyph){
        ImGui::NewFrame();H::Prewarm();
        ImDrawList draw(ImGui::GetDrawListSharedData());draw._ResetForNewFrame();
        draw.PushTexture(io.Fonts->TexRef);draw.PushClipRect({0,0},io.DisplaySize);
        H::QuickControls p;p.count=1;auto& control=p.controls[0];
        control.x=443;control.y=710;control.w=20;control.h=22;control.number=5;
        control.glyph=static_cast<H::QuickGlyph>(glyph);control.active=true;
        H::DrawQuickControls(&draw,p);
        Check(draw.VtxBuffer.Size>0,"quick control emits geometry");
        for(const auto& cmd:draw.CmdBuffer)if(cmd.ElemCount){
          Check(cmd.ClipRect.x>=443 && cmd.ClipRect.y>=710 && cmd.ClipRect.z<=463 && cmd.ClipRect.w<=732,"quick control cannot cover adjacent native cells");
        }
        ImGui::EndFrame();
      }
      ImGui::NewFrame();ImDrawList draw(ImGui::GetDrawListSharedData());draw._ResetForNewFrame();
      draw.PushTexture(io.Fonts->TexRef);draw.PushClipRect({0,0},io.DisplaySize);
      H::QuickControls invalid;invalid.count=1;invalid.controls[0].w=0;invalid.controls[0].h=22;
      H::DrawQuickControls(&draw,invalid);Check(draw.VtxBuffer.Size==0,"invalid quick control draws nothing");ImGui::EndFrame();
      {
        ImGui::NewFrame();ImDrawList labels(ImGui::GetDrawListSharedData());labels._ResetForNewFrame();
        labels.PushTexture(io.Fonts->TexRef);labels.PushClipRect({0,0},io.DisplaySize);
        H::QuickControls p;
        for(int row=0;row<5;++row)for(int col=0;col<10;++col){auto& s=p.slots[p.slotCount++];s.x=487.0f+44*col;s.y=500.0f+46*row;s.w=s.h=38;s.number=col+1;s.active=row==0;}
        H::DrawQuickControls(&labels,p);
        int caps=0;
        for(const auto& cmd:labels.CmdBuffer)if(cmd.ElemCount){
          bool fits=false;
          for(int i=0;i<p.slotCount;++i){const auto& s=p.slots[i];const auto& clip=cmd.ClipRect;
            if(clip.x==s.x+1 && clip.y==s.y+1 && clip.z<=s.x+17 && clip.w<=s.y+13)fits=true;
          }
          Check(fits,"slot labels leave centre cooldown and bottom item quantity open");++caps;
        }
        Check(caps==50,"five by ten labels including two-digit tenth slot");ImGui::EndFrame();
        ImGui::NewFrame();ImDrawList hidden(ImGui::GetDrawListSharedData());hidden._ResetForNewFrame();
        hidden.PushTexture(io.Fonts->TexRef);hidden.PushClipRect({0,0},io.DisplaySize);
        p.slotCount=0;H::DrawQuickControls(&hidden,p);Check(hidden.VtxBuffer.Size==0,"no labels when native rows are absent");ImGui::EndFrame();
      }
      std::cout<<"PASS quick slot controls: glyph clipping, 50 ordinal labels, centre/quantity clearance, hidden rows\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      W::BindFonts(io.Fonts->Fonts[0]);
      for(int selected=0;selected<3;++selected){
        ImGui::NewFrame();W::Prewarm();
        ImDrawList d(ImGui::GetDrawListSharedData());d._ResetForNewFrame();d.PushTexture(io.Fonts->TexRef);d.PushClipRect({0,0},io.DisplaySize);
        W::ChromeParams p;
        const char* labels[]={"Auto Potion","Auto Action","Auto Chat"};
        for(int i=0;i<3;++i){auto& t=p.macroTabs[i];t.shown=true;t.active=i==selected;t.x=19.0f+95*i;t.y=188;t.w=92;t.h=22;strncpy_s(t.label,labels[i],_TRUNCATE);}
        W::DrawMacroTabs(&d,p);Check(d.VtxBuffer.Size>0,"Macro tabs emit geometry");
        int drawn=0;
        for(const auto& cmd:d.CmdBuffer)if(cmd.ElemCount){
          bool fits=false;for(const auto& t:p.macroTabs)if(cmd.ClipRect.x>=t.x && cmd.ClipRect.y>=t.y && cmd.ClipRect.z<=t.x+t.w && cmd.ClipRect.w<=t.y+t.h)fits=true;
          Check(fits,"Macro tabs cannot cover page controls or extend hit rectangles");++drawn;
        }
        Check(drawn==3,"all three Macro tabs are drawn independently");ImGui::EndFrame();
      }
      ImGui::NewFrame();ImDrawList empty(ImGui::GetDrawListSharedData());empty._ResetForNewFrame();empty.PushTexture(io.Fonts->TexRef);empty.PushClipRect({0,0},io.DisplaySize);
      W::ChromeParams absent;W::DrawMacroTabs(&empty,absent);Check(empty.VtxBuffer.Size==0,"other Window Chrome windows have no Macro overlay");ImGui::EndFrame();
      std::cout<<"PASS Macro tabs: three selections, native-rectangle clipping, absent-window fallback\n";
      for(int page=0;page<3;++page){
        W::ChromeParams p;p.macroGroupCount=page==2?2:3;
        for(int i=0;i<p.macroGroupCount;++i){auto& g=p.macroGroups[i];g.x=27;g.y=100.0f+(page==2?142.0f:110.0f)*i;g.w=272;g.h=page==2?142.0f:110.0f;g.expanded=true;g.accent=page==0?i:page==1?3:4;
          g.wellCount=2;g.wells[0]={g.x+8,g.y+28,32,32};g.wells[1]={g.x+64,g.y+29,190,15};}
        ImGui::NewFrame();ImDrawList foreground(ImGui::GetDrawListSharedData());foreground._ResetForNewFrame();foreground.PushTexture(io.Fonts->TexRef);foreground.PushClipRect({0,0},io.DisplaySize);
        W::DrawMacroGroups(&foreground,p,true);Check(foreground.VtxBuffer.Size>0,"Macro group frame geometry");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int j=0;j<foreground.IdxBuffer.Size;j+=3){const ImVec2 a=foreground.VtxBuffer[foreground.IdxBuffer[j]].pos,b=foreground.VtxBuffer[foreground.IdxBuffer[j+1]].pos,c=foreground.VtxBuffer[foreground.IdxBuffer[j+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          for(int g=0;g<p.macroGroupCount;++g)for(int k=0;k<p.macroGroups[g].wellCount;++k){const auto& w=p.macroGroups[g].wells[k];const ImVec2 point{w.x+w.w/2,w.y+w.h/2};
            const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);
            Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"Macro foreground cannot cover native AUTO/icon/input/value centres");
          }
        }
        ImGui::EndFrame();
        ImGui::NewFrame();ImDrawList collapsed(ImGui::GetDrawListSharedData());collapsed._ResetForNewFrame();collapsed.PushTexture(io.Fonts->TexRef);collapsed.PushClipRect({0,0},io.DisplaySize);
        p.macroGroupCount=1;p.macroGroups[0].h=18;p.macroGroups[0].expanded=false;
        W::DrawMacroGroups(&collapsed,p,false);W::DrawMacroGroups(&collapsed,p,true);
        for(const auto& cmd:collapsed.CmdBuffer)if(cmd.ElemCount)Check(cmd.ClipRect.w<=118,"collapsed Macro group draws header only");
        ImGui::EndFrame();
      }
      std::cout<<"PASS Macro interiors: three page layouts, native content clearance, collapsed header-only clip\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int state=0;state<4;++state) {
        ImGui::NewFrame();
        W::ChromeParams p;p.macroGroupCount=3;
        for(int i=0;i<3;++i) {
          auto& g=p.macroGroups[i];g.x=27;g.y=100.0f+96*i;g.w=272;g.h=96;g.expanded=true;g.accent=i;
          auto& c=g.potion;c.shown=true;c.hover=state==1;c.pressed=state==2;c.disabled=state==3;
          c.track={35,g.y+28,182,11};c.thumb={35+174*(state/3.0f),g.y+26,8,15};
          c.spin={224,g.y+26,67,15};c.input={232,g.y+26,51,15};c.slot={237,g.y+47,42,42};
          for(int j=0;j<2;++j){auto& a=c.arrows[j];a.rect={224.0f+j*59,g.y+26,8,15};a.hover=c.hover;a.pressed=c.pressed;a.disabled=c.disabled;}
        }
        ImDrawList d(ImGui::GetDrawListSharedData());d._ResetForNewFrame();d.PushTexture(io.Fonts->TexRef);d.PushClipRect({0,0},io.DisplaySize);
        W::DrawPotionControls(&d,p,true);Check(d.VtxBuffer.Size>0,"potion controls render all native interaction states");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int j=0;j<d.IdxBuffer.Size;j+=3) {
          const ImVec2 a=d.VtxBuffer[d.IdxBuffer[j]].pos,b=d.VtxBuffer[d.IdxBuffer[j+1]].pos,c=d.VtxBuffer[d.IdxBuffer[j+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          for(const auto& g:p.macroGroups) {
            const auto& n=g.potion.input;const auto& s=g.potion.slot;
            const ImVec2 protectedPoints[]={{n.x+n.w/2,n.y+n.h/2},{s.x+s.w/2,s.y+s.h/2},{s.x+8,s.y+s.h-7}};
            for(const auto point:protectedPoints) {
              const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);
              Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"potion foreground leaves numeric text, icon and quantity uncovered");
            }
          }
        }
        for(const auto& cmd:d.CmdBuffer) if(cmd.ElemCount) {
          bool clipped=false;
          for(const auto& g:p.macroGroups)if(cmd.ClipRect.x>=g.x && cmd.ClipRect.y>=g.y+18 && cmd.ClipRect.z<=g.x+g.w && cmd.ClipRect.w<=g.y+g.h)clipped=true;
          Check(clipped,"potion overlays clip to their expanded group body");
        }
        ImGui::EndFrame();
        ImGui::NewFrame();ImDrawList hidden(ImGui::GetDrawListSharedData());hidden._ResetForNewFrame();hidden.PushTexture(io.Fonts->TexRef);hidden.PushClipRect({0,0},io.DisplaySize);
        for(auto& g:p.macroGroups)g.expanded=false;
        W::DrawPotionControls(&hidden,p,false);W::DrawPotionControls(&hidden,p,true);
        Check(hidden.VtxBuffer.Size==0,"collapsed potion groups have no controls overlay");ImGui::EndFrame();
      }
      std::cout<<"PASS Macro potion controls: range endpoints, interaction states, native content clearance and collapse\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      W::ChromeParams::PotionControls slider;slider.track={35,128,182,11};
      // Native caps and thumb width reduce travel; these positions deliberately
      // differ from a naive value * track width projection.
      for(float x:{39.0f,64.0f,144.0f,192.0f,205.0f}) {
        slider.thumb={x,126,7,15};
        Check(std::abs(W::PotionFillEnd(slider)-(x+3.5f))<0.001f,"fill end follows live thumb centre with native margins");
      }
      slider.thumb.x=-100;Check(W::PotionFillEnd(slider)==37,"fill stays inside left track edge");
      slider.thumb.x=900;Check(W::PotionFillEnd(slider)==215,"fill stays inside right track edge");
      for(int page=1;page<=2;++page) {
        ImGui::NewFrame();W::Prewarm();W::ChromeParams p;p.macroGroupCount=page==1?3:2;
        for(int i=0;i<p.macroGroupCount;++i) {
          auto& g=p.macroGroups[i];g.x=26;g.y=96.0f+i*(page==1?110:142);g.w=272;g.h=page==1?110.0f:142.0f;g.expanded=true;g.accent=page==1?3:4;
          g.hasAuto=true;g.autoOrdinal=i+1;g.autoButton.rect={g.x+8,g.y+28,32,32};
          if(page==1) {
            g.actionCount=10;
            for(int j=0;j<10;++j){auto& cell=g.actions[j];cell.rect={g.x+(j<5?50:85)+35*(j%5),g.y+(j<5?29:64),32,32};cell.occupied=i==0 && j<6;}
          } else {
            g.chatCount=5;
            for(int j=0;j<5;++j){auto& field=g.chat[j];field.rect={g.x+64,g.y+29+22*j,199,16};field.focused=i==0 && j==2;}
          }
        }
        ImDrawList fore(ImGui::GetDrawListSharedData());fore._ResetForNewFrame();fore.PushTexture(io.Fonts->TexRef);fore.PushClipRect({0,0},io.DisplaySize);
        W::DrawMacroPages(&fore,p,true);Check(fore.VtxBuffer.Size>0,"Action and Chat page foreground is drawn");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int j=0;j<fore.IdxBuffer.Size;j+=3) {
          const ImVec2 a=fore.VtxBuffer[fore.IdxBuffer[j]].pos,b=fore.VtxBuffer[fore.IdxBuffer[j+1]].pos,c=fore.VtxBuffer[fore.IdxBuffer[j+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          const auto clear=[&](ImVec2 point) {
            const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);
            Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"page foreground leaves occupied skill centres/quantities and chat text/caret open");
          };
          for(const auto& g:p.macroGroups) {
            for(int k=0;k<g.actionCount;++k)if(g.actions[k].occupied){const auto& r=g.actions[k].rect;clear({r.x+r.w/2,r.y+r.h/2});clear({r.x+8,r.y+r.h-6});}
            for(int k=0;k<g.chatCount;++k){const auto& r=g.chat[k].rect;clear({r.x+4,r.y+r.h/2});clear({r.x+r.w/2,r.y+r.h/2});}
          }
        }
        for(const auto& cmd:fore.CmdBuffer)if(cmd.ElemCount) {
          bool inside=false;for(const auto& g:p.macroGroups)if(g.expanded && cmd.ClipRect.x>=g.x && cmd.ClipRect.y>=g.y+18 && cmd.ClipRect.z<=g.x+g.w && cmd.ClipRect.w<=g.y+g.h)inside=true;
          Check(inside,"page overlays stay inside their group body");
        }
        ImGui::EndFrame();
        ImGui::NewFrame();ImDrawList hidden(ImGui::GetDrawListSharedData());hidden._ResetForNewFrame();hidden.PushTexture(io.Fonts->TexRef);hidden.PushClipRect({0,0},io.DisplaySize);
        for(auto& g:p.macroGroups)g.expanded=false;
        W::DrawMacroPages(&hidden,p,false);W::DrawMacroPages(&hidden,p,true);Check(hidden.VtxBuffer.Size==0,"collapsed Action/Chat groups have no page art");ImGui::EndFrame();
      }
      std::cout<<"PASS Macro pages: native-margin slider alignment, six occupied skills, Chat focus clearance and collapsed pages\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int force=0;force<2;++force)for(int selected=0;selected<5;++selected)for(float scroll:{0.0f,20.0f,90.0f}) {
        ImGui::NewFrame();W::Prewarm();W::ChromeParams p;p.x=40;p.y=20;p.w=228;p.h=395;
        auto& sf=p.skillForce;sf.shown=true;sf.force=force!=0;sf.viewport={45,98,207,296};sf.tabCount=5;sf.sectionCount=2;sf.rowCount=6;
        for(int i=0;i<5;++i){sf.tabs[i].rect={49.0f+44*i,56,34,34};sf.tabs[i].selected=i==selected;}
        sf.sections[0].rect={45,98-scroll,207,18};sf.sections[0].expanded=true;
        sf.sections[1].rect={45,380-scroll,207,18};sf.sections[1].expanded=false;
        const float progress[]={0,0.04f,0.12f,0.50f,1,0};const char* values[]={"0.00%","4.00%","12.00%","50.00%","99.99%",""};
        for(int i=0;i<6;++i){auto& row=sf.rows[i];row.rect={45,116.0f+44*i-scroll,207,44};row.icon={49,row.rect.y+2,40,40};row.track={90,row.rect.y+27,120,9};row.expText={211,row.rect.y+26,40,8};row.hasExp=i!=5;row.progress=progress[i];strcpy_s(row.percent,values[i]);}
        sf.hasFooter=true;sf.footer={45,395,218,14};sf.hasScroll=sf.hasThumb=true;sf.scroll={252,98,12,296};
        sf.scrollButtons[0].rect={252,98,12,12};sf.scrollButtons[1].rect={252,382,12,12};sf.thumb.rect={255,120+scroll,6,24};
        ImDrawList fore(ImGui::GetDrawListSharedData());fore._ResetForNewFrame();fore.PushTexture(io.Fonts->TexRef);fore.PushClipRect({0,0},io.DisplaySize);
        W::DrawSkillForce(&fore,p,true);Check(fore.VtxBuffer.Size>0,"Skill/Force foreground renders for five categories and scroll positions");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int j=0;j<fore.IdxBuffer.Size;j+=3){const ImVec2 a=fore.VtxBuffer[fore.IdxBuffer[j]].pos,b=fore.VtxBuffer[fore.IdxBuffer[j+1]].pos,c=fore.VtxBuffer[fore.IdxBuffer[j+2]].pos;if(std::abs(cross(a,b,c))<0.001f)continue;
          ImVec4 clip{};for(const auto& cmd:fore.CmdBuffer)if(static_cast<unsigned>(j)>=cmd.IdxOffset && static_cast<unsigned>(j)<cmd.IdxOffset+cmd.ElemCount){clip=cmd.ClipRect;break;}
          const auto clear=[&](ImVec2 point){if(point.x<clip.x || point.y<clip.y || point.x>=clip.z || point.y>=clip.w)return;const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"Skill/Force frame leaves native icon/name/level/GM centres open");};
          for(const auto& tab:sf.tabs)if(tab.rect.w>0)clear({tab.rect.x+17,tab.rect.y+17});
          for(int i=0;i<sf.rowCount;++i){const auto& r=sf.rows[i];for(const ImVec2 point:{ImVec2{r.icon.x+20,r.icon.y+20},ImVec2{r.rect.x+70,r.rect.y+12},ImVec2{r.rect.x+187,r.rect.y+12}})if(point.y>sf.viewport.y && point.y<sf.viewport.y+sf.viewport.h)clear(point);}
        }
        for(const auto& cmd:fore.CmdBuffer)if(cmd.ElemCount)Check(cmd.ClipRect.x>=p.x+2 && cmd.ClipRect.y>=p.y+28 && cmd.ClipRect.z<=p.x+p.w-2 && cmd.ClipRect.w<=p.y+p.h-2,"Skill/Force art stays inside current window");
        ImGui::EndFrame();
        ImGui::NewFrame();ImDrawList back(ImGui::GetDrawListSharedData());back._ResetForNewFrame();back.PushTexture(io.Fonts->TexRef);back.PushClipRect({0,0},io.DisplaySize);W::DrawSkillForce(&back,p,false);Check(back.VtxBuffer.Size>0,"Skill/Force EXP and row backgrounds render");ImGui::EndFrame();
      }
      ImGui::NewFrame();ImDrawList absent(ImGui::GetDrawListSharedData());absent._ResetForNewFrame();absent.PushTexture(io.Fonts->TexRef);absent.PushClipRect({0,0},io.DisplaySize);W::ChromeParams p;W::DrawSkillForce(&absent,p,false);W::DrawSkillForce(&absent,p,true);Check(absent.VtxBuffer.Size==0,"no Skill/Force art on unrelated/closed windows");ImGui::EndFrame();
      std::cout<<"PASS Skill/Force draw: both families, five categories, scroll clipping, EXP endpoints, native-content clearance and absent-window fallback\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int equipment=0;equipment<2;++equipment) {
        ImGui::NewFrame();W::ChromeParams p;p.x=100;p.y=100;p.w=228;p.h=equipment?287.0f:176.0f;p.contentOnly=equipment!=0;
        p.inventorySlotCount=equipment?16:20;
        for(int i=0;i<p.inventorySlotCount;++i){auto& r=p.inventorySlots[i];r={119.0f+39.0f*static_cast<float>(i%5),126.0f+36.0f*static_cast<float>(i/5),32,32};}
        ImDrawList bg(ImGui::GetDrawListSharedData());bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        W::DrawInventorySlots(&bg,p,false);Check(bg.VtxBuffer.Size>0,"Inventory and all 16 equipment slots receive backdrop wells");
        for(const auto& cmd:bg.CmdBuffer)if(cmd.ElemCount)Check(cmd.ClipRect.x>=p.x && cmd.ClipRect.y>=p.y && cmd.ClipRect.z<=p.x+p.w && cmd.ClipRect.w<=p.y+p.h,"Inventory wells clip to their own window");
        ImDrawList fg(ImGui::GetDrawListSharedData());fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawInventorySlots(&fg,p,true);Check(fg.VtxBuffer.Size==0,"no foreground covers native icons, lock, grades or tooltip overlays");
        ImGui::EndFrame();
      }
      ImGui::NewFrame();W::ChromeParams p;p.x=100;p.y=100;p.w=228;p.h=395;p.inventorySlotCount=5;
      for(int i=0;i<5;++i)p.inventorySlots[i]={116.0f+41.0f*static_cast<float>(i),454,32,32};
      p.inventoryActive[0]=true;p.inventoryActive[3]=true;
      ImDrawList active(ImGui::GetDrawListSharedData());active._ResetForNewFrame();active.PushTexture(io.Fonts->TexRef);active.PushClipRect({0,0},io.DisplaySize);
      W::DrawInventorySlots(&active,p,true);Check(active.VtxBuffer.Size>0,"multiple open bags show active feedback");
      for(const auto& v:active.VtxBuffer) {
        bool onOpen=false;for(int i:{0,3}){const auto& r=p.inventorySlots[i];if(v.pos.x>=r.x-5 && v.pos.x<=r.x+r.w+5 && v.pos.y>=r.y-5 && v.pos.y<=r.y+r.h+6)onOpen=true;}
        Check(onOpen,"active feedback stays near the open bag icons");
      }
      ImGui::EndFrame();
      std::cout<<"PASS Inventory/Equipment wells: 20 bag cells, 16 equipment slots, clipping and native foreground preservation\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int selected=0;selected<5;++selected)for(int rows:{0,1,12}) {
        ImGui::NewFrame();W::ChromeParams p;p.x=40;p.y=20;p.w=400;p.h=530;
        auto& j=p.journal;j.shown=true;j.tabCount=5;j.rowCount=rows;j.hasFooter=true;j.footer={60,512,360,26};
        for(int i=0;i<5;++i){j.tabs[i].rect={93.0f+66.0f*static_cast<float>(i),56,34,34};j.tabs[i].selected=i==selected;}
        for(int i=0;i<rows;++i){j.rows[i].rect={60,132.0f+29.0f*static_cast<float>(i),360,21};j.rows[i].hover=i==2;}
        j.hasActive=true;j.active={324,518,14,14};j.activeChecked=selected%2==0;
        ImDrawList fg(ImGui::GetDrawListSharedData());fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawJournal(&fg,p,true);Check(fg.VtxBuffer.Size>0,"Journal foreground drawn");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int k=0;k<fg.IdxBuffer.Size;k+=3){const ImVec2 a=fg.VtxBuffer[fg.IdxBuffer[k]].pos,b=fg.VtxBuffer[fg.IdxBuffer[k+1]].pos,c=fg.VtxBuffer[fg.IdxBuffer[k+2]].pos;if(std::abs(cross(a,b,c))<0.001f)continue;
          ImVec4 clip{};for(const auto& cmd:fg.CmdBuffer)if(static_cast<unsigned>(k)>=cmd.IdxOffset && static_cast<unsigned>(k)<cmd.IdxOffset+cmd.ElemCount){clip=cmd.ClipRect;break;}
          const auto clear=[&](ImVec2 q){if(q.x<clip.x||q.y<clip.y||q.x>=clip.z||q.y>=clip.w)return;const float ab=cross(a,b,q),bc=cross(b,c,q),ca=cross(c,a,q);Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"Journal frames keep native tab icons, quest text and footer labels visible");};
          for(const auto& t:j.tabs)clear({t.rect.x+17,t.rect.y+17});
          for(int i=0;i<rows;++i){const auto& r=j.rows[i].rect;clear({r.x+80,r.y+r.h/2});clear({r.x+12,r.y+r.h/2});}
          clear({350,525});
        }
        ImGui::EndFrame();
      }
      std::cout<<"PASS Journal: five tabs, empty/single/12 quest rows, footer Active and native-content clearance\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int selected=0;selected<5;++selected) {
        ImGui::NewFrame();W::ChromeParams p;p.x=40;p.y=20;p.w=400;p.h=530;p.journal.shown=true;
        p.journal.pageCount=5;
        for(int i=0;i<5;++i){auto& b=p.journal.pages[i];b.rect={140.0f+26.0f*static_cast<float>(i),493,24,14};b.selected=i==selected;b.hover=i==3;}
        ImDrawList d(ImGui::GetDrawListSharedData());d._ResetForNewFrame();d.PushTexture(io.Fonts->TexRef);d.PushClipRect({0,0},io.DisplaySize);
        W::DrawJournal(&d,p,true);Check(d.VtxBuffer.Size>0,"Journal page feedback geometry");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int k=0;k<d.IdxBuffer.Size;k+=3) {
          const auto a=d.VtxBuffer[d.IdxBuffer[k]].pos,b=d.VtxBuffer[d.IdxBuffer[k+1]].pos,c=d.VtxBuffer[d.IdxBuffer[k+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          for(const auto point:{ImVec2{p.journal.pages[selected].rect.x+12,500},ImVec2{160,227},ImVec2{160,307}}) {
            const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);
            Check(!((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0)),"Journal page and detail text centres remain uncovered");
          }
        }
        ImGui::EndFrame();
      }
      // Prog. and Aim can grow beyond one line: neither render pass should
      // paint a fixed-height strip over those native containers.
      ImGui::NewFrame();W::ChromeParams details;details.x=40;details.y=20;details.w=400;details.h=530;details.journal.shown=true;
      ImDrawList untouched(ImGui::GetDrawListSharedData());untouched._ResetForNewFrame();untouched.PushTexture(io.Fonts->TexRef);untouched.PushClipRect({0,0},io.DisplaySize);
      W::DrawJournal(&untouched,details,false);W::DrawJournal(&untouched,details,true);
      Check(untouched.VtxBuffer.Size==0,"variable-height Prog and Aim have no invented fixed-height background");
      ImGui::EndFrame();
      std::cout<<"PASS Journal pagination: five states, detail text clearance and native interaction area\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      ImGui::NewFrame();W::ChromeParams p;p.x=20;p.y=70;p.w=340;p.h=220;p.chat.shown=true;
      p.chat.hasInput=true;p.chat.input={30,250,315,24};p.chat.tabCount=4;
      for(int i=0;i<4;++i){p.chat.tabs[i].rect={40.0f+i*48,75,44,18};p.chat.tabs[i].selected=i==0;}
      ImDrawList back(ImGui::GetDrawListSharedData());back._ResetForNewFrame();back.PushTexture(io.Fonts->TexRef);back.PushClipRect({0,0},io.DisplaySize);
      ImDrawList front(ImGui::GetDrawListSharedData());front._ResetForNewFrame();front.PushTexture(io.Fonts->TexRef);front.PushClipRect({0,0},io.DisplaySize);
      W::DrawChat(&back,p,false);W::DrawChat(&front,p,true);
      Check(back.VtxBuffer.Size>0 && front.VtxBuffer.Size>0,"chat backdrop and frame draw");
      for(const auto& v:front.VtxBuffer)Check(v.pos.x>=p.x-2 && v.pos.x<=p.x+p.w+2 && v.pos.y>=p.y-2 && v.pos.y<=p.y+p.h+2,"chat frame stays within window");
      p.chat.hasFilter=true;p.chat.filter={35,100,280,135};p.chat.checkCount=2;
      p.chat.checks[0].rect={45,123,12,12};p.chat.checks[0].checked=true;
      p.chat.checks[1].rect={45,143,12,12};
      ImDrawList filter(ImGui::GetDrawListSharedData());filter._ResetForNewFrame();filter.PushTexture(io.Fonts->TexRef);filter.PushClipRect({0,0},io.DisplaySize);
      W::DrawChat(&filter,p,true);
      Check(filter.VtxBuffer.Size>front.VtxBuffer.Size,"filter frame and native checkbox overlays draw");
      for(const auto& v:filter.VtxBuffer)Check(v.pos.x>=p.x-2 && v.pos.x<=p.x+p.w+2 && v.pos.y>=p.y-2 && v.pos.y<=p.y+p.h+2,"chat filter drawing stays within chat");
      ImGui::EndFrame();std::cout<<"PASS Chat frame and native control geometry\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(int count:{6,7,8})for(int selected=0;selected<count;++selected)for(int detail=0;detail<2;++detail) {
        ImGui::NewFrame();W::ChromeParams p;auto& q=p.progress;q.shown=true;q.count=count;q.strip={100,100,static_cast<float>(count*18+20),18};
        q.hasClose=true;q.close={q.strip.x+q.strip.w-17,101,16,16};q.hasDetail=detail!=0;q.detail={100,119,220,110};
        for(int i=0;i<count;++i){q.icons[i].rect={101.0f+i*18,101,16,16};q.icons[i].selected=i==selected;q.icons[i].hover=i==0;}
        ImDrawList back(ImGui::GetDrawListSharedData());back._ResetForNewFrame();back.PushTexture(io.Fonts->TexRef);back.PushClipRect({0,0},io.DisplaySize);
        W::DrawQuestProgress(&back,p,false);Check(back.VtxBuffer.Size>0,"Quest Progress backdrop renders");
        ImDrawList fg(ImGui::GetDrawListSharedData());fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawQuestProgress(&fg,p,true);Check(fg.VtxBuffer.Size>0,"Quest Progress frames render");
        const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        for(int k=0;k<fg.IdxBuffer.Size;k+=3){const auto a=fg.VtxBuffer[fg.IdxBuffer[k]].pos,b=fg.VtxBuffer[fg.IdxBuffer[k+1]].pos,c=fg.VtxBuffer[fg.IdxBuffer[k+2]].pos;if(std::abs(cross(a,b,c))<0.001f)continue;
          for(int i=0;i<count;++i){const auto& r=q.icons[i].rect;const ImVec2 point{r.x+r.w/2,r.y+r.h/2};const float ab=cross(a,b,point),bc=cross(b,c,point),ca=cross(c,a,point);Check(!((ab>=0&&bc>=0&&ca>=0)||(ab<=0&&bc<=0&&ca<=0)),"Quest Progress preserves native icon centres");}
        }
        ImGui::EndFrame();
      }
      std::cout<<"PASS Quest Progress: six to eight existing icons, selection and optional detail\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      ImGui::NewFrame();W::ChromeParams p;auto& q=p.progress;q.shown=true;q.strip={100,100,140,18};q.count=1;
      q.icons[0].rect={102,101,16,16};q.icons[0].selected=true;q.hasOre=true;q.ore={120,101,16,16};q.oreVisible=true;
      q.hasClose=true;q.close={145,101,16,16};
      ImDrawList plate(ImGui::GetDrawListSharedData());plate._ResetForNewFrame();plate.PushTexture(io.Fonts->TexRef);plate.PushClipRect({0,0},io.DisplaySize);
      W::DrawQuestProgress(&plate,p,false);
      for(const auto& v:plate.VtxBuffer)Check(v.pos.x<=q.ore.x+q.ore.w+1.01f,"shortcut backdrop leaves gap before separate close control");
      ImDrawList a(ImGui::GetDrawListSharedData());a._ResetForNewFrame();a.PushTexture(io.Fonts->TexRef);a.PushClipRect({0,0},io.DisplaySize);
      W::DrawQuestProgress(&a,p,false);W::DrawQuestProgress(&a,p,true);
      q.hasDetail=true;q.detail={20,125,300,240};
      ImDrawList b(ImGui::GetDrawListSharedData());b._ResetForNewFrame();b.PushTexture(io.Fonts->TexRef);b.PushClipRect({0,0},io.DisplaySize);
      W::DrawQuestProgress(&b,p,false);W::DrawQuestProgress(&b,p,true);
      Check(a.VtxBuffer.Size==b.VtxBuffer.Size && a.IdxBuffer.Size==b.IdxBuffer.Size,"progress details remain transparent irrespective of size");
      for(int i=0;i<a.VtxBuffer.Size;++i)Check(a.VtxBuffer[i].pos.x==b.VtxBuffer[i].pos.x && a.VtxBuffer[i].pos.y==b.VtxBuffer[i].pos.y,"detail region receives no new backdrop or border");
      ImDrawList tip(ImGui::GetDrawListSharedData());tip._ResetForNewFrame();tip.PushTexture(io.Fonts->TexRef);tip.PushClipRect({0,0},io.DisplaySize);
      W::DrawShortcutTooltip(&tip,"Ore Remaining",315,195,320,200);Check(tip.VtxBuffer.Size>0,"ore shortcut tooltip draws");
      for(const auto& v:tip.VtxBuffer)Check(v.pos.x>=0 && v.pos.x<=320 && v.pos.y>=0 && v.pos.y<=200,"tooltip remains on screen at bottom right");
      ImGui::EndFrame();std::cout<<"PASS Quest Progress: transparent details, consistent ore state and edge-clamped tooltip\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(unsigned ore:{0u,1u,50u,100u})for(unsigned monster:{0u,5u,10u}) {
        ImGui::NewFrame();W::ChromeParams p;p.x=80;p.y=90;p.w=170;p.h=80;p.ore.shown=true;p.ore.percent=ore;p.ore.monsters=monster;
        ImDrawList bg(ImGui::GetDrawListSharedData());bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        W::DrawBackdrop(&bg,p);Check(bg.VtxBuffer.Size>0,"ore backdrop is drawn");
        ImDrawList fg(ImGui::GetDrawListSharedData());fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawFrame(&fg,p);Check(fg.VtxBuffer.Size>0,"ore values and gauges are drawn");
        for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x-1 && v.pos.x<=p.x+p.w+1 && v.pos.y>=p.y-1 && v.pos.y<=p.y+p.h+1,"ore art remains in window");
        ImGui::EndFrame();
      }
      std::cout<<"PASS Ore window: percentage and monster gauge endpoints and clipping\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      for(float screen:{1366.f,1920.f})for(float angle:{0.f,90.f,180.f,270.f}) {
        ImGui::NewFrame();W::ChromeParams p;p.x=screen-146;p.y=0;p.w=146;p.h=163;p.radar.shown=true;
        p.radar.board={p.x+4,22,137,117};p.radar.angle=angle;p.radar.heading=angle;p.radar.buttonCount=5;p.radar.mailUnread=angle==90;
        p.radar.controls[0].rect={p.x+127,2,17,17};p.radar.controls[1].rect={p.x+121,137,24,24};
        p.radar.controls[2].rect={p.x+86,143,16,16};p.radar.controls[3].rect={p.x+104,143,16,16};
        p.radar.controls[4].rect={p.x+66,143,16,16};p.radar.kinds[4]=4;p.radar.controls[4].hover=angle==180;
        p.radar.terrain=123;p.radar.terrainMax={.8f,.9f};
        p.radar.terrainUv[0]={-.2f,.1f};p.radar.terrainUv[1]={.7f,-.2f};p.radar.terrainUv[2]={1.2f,.7f};p.radar.terrainUv[3]={.3f,1.1f};
        p.radar.terrainDetail[0]=124;p.radar.terrainDetailMax[0]={.75f,.75f};
        p.radar.terrainDetailUv[0][0]={-.3f,-.3f};p.radar.terrainDetailUv[0][1]={1.05f,-.3f};p.radar.terrainDetailUv[0][2]={1.05f,1.05f};p.radar.terrainDetailUv[0][3]={-.3f,1.05f};
        p.radar.terrainDetail[1]=125;p.radar.terrainDetailMax[1]={.75f,.75f};
        for(int i=0;i<4;++i)p.radar.terrainDetailUv[1][i]=p.radar.terrainDetailUv[0][i];
        p.radar.terrainHigh=126;p.radar.terrainHighMax={.75f,.75f};
        for(int i=0;i<4;++i)p.radar.terrainHighUv[i]=p.radar.terrainDetailUv[0][i];
        for(int i=0;i<4;++i){p.radar.kinds[i]=i;p.radar.controls[i].hover=i==2;}
        ImDrawList bg(ImGui::GetDrawListSharedData());bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},{screen,1080});
        W::DrawRadar(&bg,p,false);Check(bg.VtxBuffer.Size>0,"radar expanded backdrop");
        ImDrawList fg(ImGui::GetDrawListSharedData());fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},{screen,1080});
        W::DrawRadar(&fg,p,true);Check(fg.VtxBuffer.Size>0,"radar compass and controls");
        bool terrainDrawn=false,detailDrawn=false,secondDetailDrawn=false,highDrawn=false;
        for(const auto& cmd:bg.CmdBuffer)if(cmd.ElemCount && !cmd.TexRef._TexData && (cmd.TexRef._TexID==123 || cmd.TexRef._TexID==124 || cmd.TexRef._TexID==125 || cmd.TexRef._TexID==126)){
          if(cmd.TexRef._TexID==123)terrainDrawn=true;else if(cmd.TexRef._TexID==124){Check(terrainDrawn,"local detail follows regional background");detailDrawn=true;}else if(cmd.TexRef._TexID==125){Check(detailDrawn,"second local detail follows first");secondDetailDrawn=true;}else {Check(secondDetailDrawn,"high detail follows native layers");highDrawn=true;}
          const float maxU=cmd.TexRef._TexID==123?.8f:.75f,maxV=cmd.TexRef._TexID==123?.9f:.75f;
          for(unsigned i=cmd.IdxOffset;i<cmd.IdxOffset+cmd.ElemCount;++i){const auto& v=bg.VtxBuffer[bg.IdxBuffer[i]];
            Check(v.uv.x>=-.0001f && v.uv.x<=maxU+.0001f && v.uv.y>=-.0001f && v.uv.y<=maxV+.0001f,"terrain layers clip to their texture boundaries");}}
        Check(terrainDrawn && detailDrawn && secondDetailDrawn && highDrawn,"regional, local and high detail polygons draw in order");
        ImGui::EndFrame();
      }
      ImGui::NewFrame();W::ChromeParams p;p.radar.shown=true;p.radar.collapsed=true;p.radar.button={300,0,30,30};
      ImDrawList d(ImGui::GetDrawListSharedData());d._ResetForNewFrame();d.PushTexture(io.Fonts->TexRef);d.PushClipRect({0,0},io.DisplaySize);
      W::DrawRadar(&d,p,false);W::DrawRadar(&d,p,true);Check(d.VtxBuffer.Size>0,"collapsed radar has a square reopen control");
      ImGui::EndFrame();std::cout<<"PASS Radar: two resolutions, player headings, clipped terrain UVs and collapsed state\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      ImGui::NewFrame();
      W::ChromeParams absent;
      ImDrawList emptyBg(ImGui::GetDrawListSharedData()),emptyFg(ImGui::GetDrawListSharedData());
      emptyBg._ResetForNewFrame();emptyBg.PushTexture(io.Fonts->TexRef);emptyBg.PushClipRect({0,0},io.DisplaySize);
      emptyFg._ResetForNewFrame();emptyFg.PushTexture(io.Fonts->TexRef);emptyFg.PushClipRect({0,0},io.DisplaySize);
      W::DrawBuddy(&emptyBg,absent,false);W::DrawBuddy(&emptyFg,absent,true);
      Check(emptyBg.VtxBuffer.Size==0 && emptyFg.VtxBuffer.Size==0,"absent Buddy window emits no geometry");
      ImGui::EndFrame();

      const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
      const auto pointInAnyTriangle=[&](const ImDrawList& list,ImVec2 q){
        for(int k=0;k<list.IdxBuffer.Size;k+=3) {
          const ImVec2 a=list.VtxBuffer[list.IdxBuffer[k]].pos,b=list.VtxBuffer[list.IdxBuffer[k+1]].pos,c=list.VtxBuffer[list.IdxBuffer[k+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          ImVec4 clip{};
          for(const auto& cmd:list.CmdBuffer)if(static_cast<unsigned>(k)>=cmd.IdxOffset && static_cast<unsigned>(k)<cmd.IdxOffset+cmd.ElemCount){clip=cmd.ClipRect;break;}
          if(q.x<clip.x||q.y<clip.y||q.x>=clip.z||q.y>=clip.w)continue;
          const float ab=cross(a,b,q),bc=cross(b,c,q),ca=cross(c,a,q);
          if((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0))return true;
        }
        return false;
      };

      for(int tab=0;tab<3;++tab) {
        ImGui::NewFrame();
        W::ChromeParams p;p.x=20;p.y=40;p.w=320;p.h=440;
        auto& b=p.buddy;b.shown=true;b.blockTab=(tab==2);b.tabCount=3;
        for(int i=0;i<3;++i){b.tabs[i].rect={p.x+21.0f+93.0f*i,p.y+40.0f,90.0f,22.0f};b.tabs[i].selected=(i==tab);b.tabs[i].hover=(i==(tab+1)%3);}
        if(!b.blockTab) {
          b.headerCount=2;b.sortColumn=(tab==0?1:0);
          b.headers[0].rect={p.x+24.0f,p.y+68.0f,118.0f,21.0f};
          b.headers[1].rect={p.x+144.0f,p.y+68.0f,150.0f,21.0f};b.headers[1].hover=true;
        } else {
          b.headerCount=3;b.sortColumn=0;
          b.headers[0].rect={p.x+24.0f,p.y+68.0f,118.0f,21.0f};
          b.headers[1].rect={p.x+144.0f,p.y+68.0f,75.0f,21.0f};
          b.headers[2].rect={p.x+221.0f,p.y+68.0f,75.0f,21.0f};
        }
        b.rowCount=10;
        for(int j=0;j<10;++j) {
          auto& r=b.rows[j];r.rect={p.x+24.0f,p.y+94.0f+26.0f*j,272.0f,24.0f};
          r.occupied=(j<4);r.selected=(j==1);r.hover=(j==2);
          if(!b.blockTab) {
            r.online=(j<2);r.onlineIcon={r.rect.x+6.0f,r.rect.y+5.0f,13.0f,13.0f};
          } else {
            r.whisperCheck={p.x+175.0f,r.rect.y+5.0f,14.0f,14.0f};
            r.chatCheck={p.x+252.0f,r.rect.y+5.0f,14.0f,14.0f};
            r.whisperBlocked=(j%2==0);r.chatBlocked=(j%3==0);r.whisperHover=(j==1);r.chatHover=(j==2);
          }
        }
        b.hasPageBg=true;b.pageBg={p.x+124.0f,p.y+361.0f,72.0f,20.0f};
        b.hasBack=true;b.back.button.rect={p.x+66.0f,p.y+361.0f,54.0f,20.0f};b.back.button.disabled=(tab==0);b.back.hasChevron=true;b.back.chevronLeft=true;b.back.chevronLeftLimit=p.x+80.0f;
        b.hasNext=true;b.next.button.rect={p.x+200.0f,p.y+361.0f,54.0f,20.0f};b.next.button.hover=(tab==1);b.next.hasChevron=true;b.next.chevronLeft=false;b.next.chevronRightLimit=p.x+240.0f;
        b.buttonCount=b.blockTab?2:3;
        for(int k=0;k<b.buttonCount;++k){auto& btn=b.buttons[k];btn.rect={p.x+27.0f+(b.blockTab?186.0f:93.0f)*k,p.y+402.0f,82.0f,24.0f};btn.disabled=(!b.blockTab && k!=1);btn.hover=(k==0 && b.blockTab);btn.pressed=(k==1 && b.blockTab);}

        ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
        bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawBuddy(&bg,p,false);W::DrawBuddy(&fg,p,true);
        Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"Buddy backdrop and foreground emit geometry for all tabs");
        for(const auto& v:bg.VtxBuffer)Check(v.pos.x>=p.x && v.pos.x<=p.x+p.w && v.pos.y>=p.y+26 && v.pos.y<=p.y+p.h,"Buddy backdrop stays within window interior");
        for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x && v.pos.x<=p.x+p.w && v.pos.y>=p.y+26 && v.pos.y<=p.y+p.h,"Buddy foreground stays within window interior");

        for(int i=0;i<3;++i)Check(!pointInAnyTriangle(fg,{b.tabs[i].rect.x+45,b.tabs[i].rect.y+11}),"Buddy foreground leaves tab text uncovered");
        for(int i=0;i<b.headerCount;++i)Check(!pointInAnyTriangle(fg,{b.headers[i].rect.x+b.headers[i].rect.w*0.5f,b.headers[i].rect.y+10}),"Buddy foreground leaves column headers and sort arrow uncovered");
        for(int j=0;j<10;++j)Check(!pointInAnyTriangle(fg,{b.rows[j].rect.x+40,b.rows[j].rect.y+12}),"Buddy foreground leaves row text uncovered");
        Check(!pointInAnyTriangle(fg,{b.pageBg.x+36,b.pageBg.y+10}),"Buddy foreground leaves page counter text uncovered");
        Check(!pointInAnyTriangle(fg,{b.back.button.rect.x+27,b.back.button.rect.y+10}),"Buddy foreground leaves Back text uncovered");
        Check(!pointInAnyTriangle(fg,{b.next.button.rect.x+27,b.next.button.rect.y+10}),"Buddy foreground leaves Next text uncovered");
        for(int k=0;k<b.buttonCount;++k)Check(!pointInAnyTriangle(fg,{b.buttons[k].rect.x+41,b.buttons[k].rect.y+12}),"Buddy foreground leaves action button labels uncovered");
        ImGui::EndFrame();
      }
      std::cout<<"PASS Buddy: three tabs, sort headers, 10 rows, Block checkboxes, pagination and native-text clearance\n";
    }
    {
      namespace W=UI::RecreateWindowChrome;
      ImGui::NewFrame();
      W::ChromeParams absent;
      ImDrawList emptyBg(ImGui::GetDrawListSharedData()),emptyFg(ImGui::GetDrawListSharedData());
      emptyBg._ResetForNewFrame();emptyBg.PushTexture(io.Fonts->TexRef);emptyBg.PushClipRect({0,0},io.DisplaySize);
      emptyFg._ResetForNewFrame();emptyFg.PushTexture(io.Fonts->TexRef);emptyFg.PushClipRect({0,0},io.DisplaySize);
      W::DrawDialog(&emptyBg,absent,false);W::DrawDialog(&emptyFg,absent,true);
      Check(emptyBg.VtxBuffer.Size==0 && emptyFg.VtxBuffer.Size==0,"absent Dialog emits no geometry");
      ImGui::EndFrame();

      const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
      const auto pointInAnyTriangle=[&](const ImDrawList& list,ImVec2 q){
        for(int k=0;k<list.IdxBuffer.Size;k+=3) {
          const ImVec2 a=list.VtxBuffer[list.IdxBuffer[k]].pos,b=list.VtxBuffer[list.IdxBuffer[k+1]].pos,c=list.VtxBuffer[list.IdxBuffer[k+2]].pos;
          if(std::abs(cross(a,b,c))<0.001f)continue;
          ImVec4 clip{};
          for(const auto& cmd:list.CmdBuffer)if(static_cast<unsigned>(k)>=cmd.IdxOffset && static_cast<unsigned>(k)<cmd.IdxOffset+cmd.ElemCount){clip=cmd.ClipRect;break;}
          if(q.x<clip.x||q.y<clip.y||q.x>=clip.z||q.y>=clip.w)continue;
          const float ab=cross(a,b,q),bc=cross(b,c,q),ca=cross(c,a,q);
          if((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0))return true;
        }
        return false;
      };

      // Input dialog ("Insert the character name for block.")
      {
        ImGui::NewFrame();
        W::ChromeParams p;p.x=100;p.y=120;p.w=240;p.h=95;
        auto& d=p.dialog;d.shown=true;d.inputCount=1;d.inputs[0].rect={160,158,120,16};d.inputs[0].focused=true;
        d.buttonCount=2;d.buttons[0].rect={127,186,49,19};d.buttons[0].hover=true;d.buttons[1].rect={181,186,49,19};
        ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
        bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawDialog(&bg,p,false);W::DrawDialog(&fg,p,true);
        Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"InputDlg emits Ether geometry");
        Check(!pointInAnyTriangle(fg,{220,140}),"InputDlg foreground leaves prompt text uncovered");
        Check(!pointInAnyTriangle(fg,{200,166}),"InputDlg foreground leaves edit field interior and caret uncovered");
        Check(!pointInAnyTriangle(fg,{151,195}),"InputDlg foreground leaves OK button label uncovered");
        Check(!pointInAnyTriangle(fg,{205,195}),"InputDlg foreground leaves Cancel button label uncovered");
        ImGui::EndFrame();
      }
      // Messagebox with scrollbar + NumInputDlg with spinners
      {
        ImGui::NewFrame();
        W::ChromeParams p;p.x=80;p.y=80;p.w=260;p.h=130;
        auto& d=p.dialog;d.shown=true;d.buttonCount=2;d.buttons[0].rect={224,182,49,19};d.buttons[1].rect={280,182,49,19};
        d.hasScroll=true;d.scroll={318,92,14,80};d.scrollButtons[0].rect={318,92,14,14};d.scrollButtons[1].rect={318,158,14,14};
        d.hasThumb=true;d.thumb.rect={318,110,14,24};
        ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
        bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawDialog(&bg,p,false);W::DrawDialog(&fg,p,true);
        Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"Messagebox with scrollbar emits geometry");
        Check(!pointInAnyTriangle(fg,{200,130}),"Messagebox text area remains uncovered");
        ImGui::EndFrame();
      }
      {
        ImGui::NewFrame();
        W::ChromeParams p;p.x=150;p.y=150;p.w=109;p.h=70;
        auto& d=p.dialog;d.shown=true;d.inputCount=1;d.inputs[0].rect={157,169,84,13};d.inputs[0].focused=true;
        d.spinCount=2;d.spinButtons[0].rect={241,161,14,14};d.spinButtons[1].rect={241,179,14,14};d.spinButtons[1].pressed=true;
        d.buttonCount=2;d.buttons[0].rect={154,197,49,19};d.buttons[1].rect={206,197,49,19};
        ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
        bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
        fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
        W::DrawDialog(&bg,p,false);W::DrawDialog(&fg,p,true);
        Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"NumInputDlg emits geometry");
        for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x-2 && v.pos.x<=p.x+p.w+2 && v.pos.y>=p.y-2 && v.pos.y<=p.y+p.h+2,"NumInputDlg foreground stays within dialog frame");
        ImGui::EndFrame();
      }
      std::cout<<"PASS Dialog: InputDlg, Messagebox with scrollbar, NumInputDlg and native-content clearance\n";
    }
    namespace W=UI::RecreateWindowChrome;
    const auto cross=[](ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
    const auto pointInAnyTriangle=[&](const ImDrawList& list,ImVec2 q){
      for(int k=0;k<list.IdxBuffer.Size;k+=3) {
        const ImVec2 a=list.VtxBuffer[list.IdxBuffer[k]].pos,b=list.VtxBuffer[list.IdxBuffer[k+1]].pos,c=list.VtxBuffer[list.IdxBuffer[k+2]].pos;
        if(std::abs(cross(a,b,c))<0.001f)continue;
        ImVec4 clip{};
        for(const auto& cmd:list.CmdBuffer)if(static_cast<unsigned>(k)>=cmd.IdxOffset && static_cast<unsigned>(k)<cmd.IdxOffset+cmd.ElemCount){clip=cmd.ClipRect;break;}
        if(q.x<clip.x||q.y<clip.y||q.x>=clip.z||q.y>=clip.w)continue;
        const float ab=cross(a,b,q),bc=cross(b,c,q),ca=cross(c,a,q);
        if((ab>=0 && bc>=0 && ca>=0)||(ab<=0 && bc<=0 && ca<=0))return true;
      }
      return false;
    };
    {
      ImGui::NewFrame();
      W::ChromeParams absent;
      ImDrawList emptyBg(ImGui::GetDrawListSharedData()),emptyFg(ImGui::GetDrawListSharedData());
      emptyBg._ResetForNewFrame();emptyBg.PushTexture(io.Fonts->TexRef);emptyBg.PushClipRect({0,0},io.DisplaySize);
      emptyFg._ResetForNewFrame();emptyFg.PushTexture(io.Fonts->TexRef);emptyFg.PushClipRect({0,0},io.DisplaySize);
      W::DrawOption(&emptyBg,absent,false);W::DrawOption(&emptyFg,absent,true);
      Check(emptyBg.VtxBuffer.Size==0 && emptyFg.VtxBuffer.Size==0,"absent Option emits no geometry");
      ImGui::EndFrame();

      ImGui::NewFrame();
      W::ChromeParams p;p.x=50;p.y=40;p.w=445;p.h=550;
      auto& o=p.option;o.shown=true;
      o.sectionCount=4;
      o.sections[0]={57,112,431,135};
      o.sections[1]={57,249,431,161};
      o.sections[2]={57,412,431,67};
      o.sections[3]={57,481,431,100};
      o.buttonCount=2;
      o.buttons[0].rect={287,78,86,20};o.buttons[0].hover=true;
      o.buttons[1].rect={396,78,86,20};
      o.sliderCount=2;
      o.sliders[0].rect={75,148,180,12};o.sliders[0].minus.rect={75,148,12,12};o.sliders[0].plus.rect={243,148,12,12};o.sliders[0].thumb={140,147,10,14};o.sliders[0].thumbHover=true;
      o.sliders[1].rect={290,284,180,12};o.sliders[1].minus.rect={290,284,12,12};o.sliders[1].plus.rect={458,284,12,12};o.sliders[1].thumb={420,283,10,14};
      o.radioCount=7;
      o.radios[0]={{419,141,12,12},true,false,{}};
      o.radios[1]={{419,129,12,12},false,true,{}};
      for(int i=0;i<5;++i){o.radios[2+i]={{390.f+17*i,553,12,12},i==1,false,{static_cast<char>('1'+i),0}};}
      o.checkCount=4;
      for(int i=0;i<4;++i){o.checks[i]={{58.f+90*i,460,12,12},i!=2,i==0};}
      o.hasDotsCheck=true;o.dotsChecked=true;o.dotsHover=false;
      o.dotsCheck={290,270,11,11};o.dotsHit={288,268,82,15};

      ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
      bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
      fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
      W::DrawOption(&bg,p,false);W::DrawOption(&fg,p,true);
      Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"Option interior emits Ether backdrop and foreground geometry");
      Check(!pointInAnyTriangle(fg,{330,88}),"Option foreground leaves Logout button label uncovered");
      Check(!pointInAnyTriangle(fg,{439,88}),"Option foreground leaves Quit button label uncovered");
      Check(!pointInAnyTriangle(fg,{120,121}),"Option foreground leaves Sound settings heading uncovered");
      Check(!pointInAnyTriangle(fg,{380,302}),"Option foreground leaves GFX slider scale ticks uncovered");
      Check(!pointInAnyTriangle(fg,{120,492}),"Option foreground leaves Misc. Setting heading uncovered");
      Check(pointInAnyTriangle(fg,{295.5f,275.5f}),"Option foreground renders View Range dots checkbox");
      for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x && v.pos.x<=p.x+p.w && v.pos.y>=p.y && v.pos.y<=p.y+p.h,"Option foreground stays clipped inside window");
      ImGui::EndFrame();
      std::cout<<"PASS Option: section cards, action buttons, horizontal sliders, radios, checkboxes, range dots toggle, and scale tick clearance\n";
    }
    {
      ImGui::NewFrame();
      W::ChromeParams absent;absent.x=100;absent.y=80;absent.w=320;absent.h=430;
      ImDrawList probe(ImGui::GetDrawListSharedData());
      probe._ResetForNewFrame();probe.PushTexture(io.Fonts->TexRef);probe.PushClipRect({0,0},io.DisplaySize);
      W::DrawMailbox(&probe,absent,false);
      W::DrawMailbox(&probe,absent,true);
      Check(probe.VtxBuffer.Size==0,"Absent mailbox draws nothing");

      // 1. Inbox list (CGUIPostListWindow layout)
      W::ChromeParams p;p.x=100;p.y=80;p.w=320;p.h=430;
      auto& m=p.mailbox;m.shown=true;m.isList=true;
      m.listBoard={p.x+14,p.y+88,292,256};
      m.headers[0]={{p.x+11,p.y+65,41,22},false,false,false};
      m.headers[1]={{p.x+53,p.y+65,100,22},true,false,false};
      m.headers[2]={{p.x+155,p.y+65,132,22},false,false,false};
      m.headers[3]={{p.x+289,p.y+65,20,22},false,false,false};
      m.headerCount=4;
      m.hasCheckAll=true;m.checkAllChecked=true;m.checkAllHover=false;
      m.checkAllRect={p.x+293,p.y+70,12,12};
      for(int i=0;i<10;++i){
        auto& row=m.rows[m.rowCount++];
        row.rect={p.x+16,p.y+90+i*25.0f,288,24};
        row.visible=i<4;row.selected=i==1;row.hover=i==2;
        if(row.visible){row.check={p.x+291,p.y+96+i*25.0f,12,12};row.checked=i==0;row.checkHover=i==0;}
      }
      m.pagePrev={{p.x+95,p.y+352,18,16},false,false,true};
      m.pageNext={{p.x+207,p.y+352,18,16},true,false,false};
      for(int i=0;i<3;++i){
        auto& pg=m.pageNums[m.pageNumCount++];
        pg.btn={{p.x+121+i*26.0f,p.y+352,22,16},i==1,false,false};
        pg.active=i==0;
      }
      m.buttons[0]={{p.x+16,p.y+380,77,20},false,false,false};
      m.buttons[1]={{p.x+121,p.y+380,77,20},true,false,false};
      m.buttons[2]={{p.x+226,p.y+380,77,20},false,true,false};
      m.buttonCount=3;

      ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
      bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
      fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
      W::DrawMailbox(&bg,p,false);W::DrawMailbox(&fg,p,true);
      Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"Mailbox PostList renders backdrop and foreground geometry");
      Check(pointInAnyTriangle(bg,{p.x+20,p.y+75}),"Mailbox header backdrop is emitted");
      Check(pointInAnyTriangle(fg,{p.x+17.5f,p.y+125}),"Mailbox selected row draws gold accent bar in foreground");
      Check(!pointInAnyTriangle(fg,{p.x+110,p.y+125}),"Mailbox row center leaves native mail sender/title text unobstructed");
      Check(!pointInAnyTriangle(fg,{p.x+100,p.y+75}),"Mailbox header text interior stays unobstructed in foreground");
      Check(!pointInAnyTriangle(fg,{p.x+54,p.y+390}),"Mailbox action button text interior stays unobstructed in foreground");
      Check(!pointInAnyTriangle(fg,{p.x+132,p.y+360}),"Mailbox active page number text stays unobstructed in foreground");
      for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x && v.pos.x<=p.x+p.w && v.pos.y>=p.y && v.pos.y<=p.y+p.h,"Mailbox list foreground stays clipped inside window");

      // 2. Compose / Read view (fields + multiline body + item slot + buttons)
      W::ChromeParams rw;rw.x=460;rw.y=90;rw.w=320;rw.h=356;
      auto& w=rw.mailbox;w.shown=true;w.isList=false;
      w.fields[0]={{rw.x+105,rw.y+67,196,20},true,false};
      w.fields[1]={{rw.x+105,rw.y+93,196,20},false,false};
      w.fields[2]={{rw.x+18,rw.y+120,284,150},false,true};
      w.fields[3]={{rw.x+75,rw.y+284,106,20},false,false};
      w.fieldCount=4;
      w.hasItemSlot=true;w.itemSlot={rw.x+19,rw.y+277,34,34};
      w.buttons[0]={{rw.x+155,rw.y+317,65,21},false,false,false};
      w.buttons[1]={{rw.x+238,rw.y+317,65,21},true,false,false};
      w.buttonCount=2;

      ImDrawList rbg(ImGui::GetDrawListSharedData()),rfg(ImGui::GetDrawListSharedData());
      rbg._ResetForNewFrame();rbg.PushTexture(io.Fonts->TexRef);rbg.PushClipRect({0,0},io.DisplaySize);
      rfg._ResetForNewFrame();rfg.PushTexture(io.Fonts->TexRef);rfg.PushClipRect({0,0},io.DisplaySize);
      W::DrawMailbox(&rbg,rw,false);W::DrawMailbox(&rfg,rw,true);
      Check(rbg.VtxBuffer.Size>0 && rfg.VtxBuffer.Size>0,"Mailbox Read/Write renders backdrop and foreground geometry");
      Check(pointInAnyTriangle(rbg,{rw.x+150,rw.y+180}),"Mailbox body well paints dark backdrop");
      Check(!pointInAnyTriangle(rfg,{rw.x+150,rw.y+180}),"Mailbox body interior leaves native text/caret unobstructed");
      Check(!pointInAnyTriangle(rfg,{rw.x+36,rw.y+294}),"Mailbox item slot interior leaves native attachment icon unobstructed");
      Check(!pointInAnyTriangle(rfg,{rw.x+150,rw.y+77}),"Mailbox focused To field leaves native input text unobstructed");
      for(const auto& v:rfg.VtxBuffer)Check(v.pos.x>=rw.x && v.pos.x<=rw.x+rw.w && v.pos.y>=rw.y && v.pos.y<=rw.y+rw.h,"Mailbox read/write foreground stays clipped inside window");
      ImGui::EndFrame();
      std::cout<<"PASS Mailbox: list board, headers, check-all, rows, paginator, fields, item slot, and native clearance\n";
    }
    {
      ImGui::NewFrame();
      W::ChromeParams absent;absent.x=40;absent.y=40;absent.w=228;absent.h=395;
      ImDrawList probe(ImGui::GetDrawListSharedData());
      probe._ResetForNewFrame();probe.PushTexture(io.Fonts->TexRef);probe.PushClipRect({0,0},io.DisplaySize);
      W::DrawSummoner(&probe,absent,false);
      W::DrawSummoner(&probe,absent,true);
      Check(probe.VtxBuffer.Size==0,"Absent Summoner emits zero geometry");

      W::ChromeParams p;p.x=40;p.y=40;p.w=228;p.h=395;
      auto& sm=p.summoner;
      sm.shown=true;sm.hasFooter=true;sm.hasScroll=true;sm.hasThumb=true;sm.hasDock=true;
      sm.viewport={p.x+10,p.y+27,208,354};
      sm.footer={p.x+11,p.y+382,206,12};
      sm.scroll={p.x+208,p.y+27,10,354};
      sm.scrollButtons[0]={{p.x+208,p.y+27,10,12},false,false,false};
      sm.scrollButtons[1]={{p.x+208,p.y+369,10,12},true,false,false};
      sm.thumb={{p.x+208,p.y+50,10,64},false,true,false};
      sm.dock={{p.x+190,p.y+4,16,16},true,false,false};
      sm.unitCount=4;
      sm.units[0]={{p.x+10,p.y+27,196,57},{p.x+14,p.y+34,38,38},{p.x+78,p.y+47,118,10},{p.x+78,p.y+59,118,10},{p.x+78,p.y+72,82,6},1.0f,1.0f,0.9741f,"60000 / 60000","50 / 50","97.41%",2,false,true};
      sm.units[1]={{p.x+10,p.y+85,196,57},{p.x+14,p.y+92,38,38},{p.x+78,p.y+105,118,10},{p.x+78,p.y+117,118,10},{p.x+78,p.y+130,82,6},0.995f,1.0f,0.9741f,"59710 / 60000","50 / 50","97.41%",2,true,true};
      sm.units[2]={{p.x+10,p.y+143,196,57},{p.x+14,p.y+150,38,38},{p.x+78,p.y+163,118,10},{p.x+78,p.y+175,118,10},{p.x+78,p.y+188,82,6},0.0f,0.0f,0.0f,"0 / 0","0 / 0","0.00%",3,false,true};
      sm.units[3]={{p.x+10,p.y+201,196,57},{p.x+14,p.y+208,38,38},{p.x+78,p.y+221,118,10},{p.x+78,p.y+233,118,10},{p.x+78,p.y+246,82,6},0.40f,0.20f,0.50f,"24000 / 60000","10 / 50","50.00%",1,false,true};

      ImDrawList bg(ImGui::GetDrawListSharedData()),fg(ImGui::GetDrawListSharedData());
      bg._ResetForNewFrame();bg.PushTexture(io.Fonts->TexRef);bg.PushClipRect({0,0},io.DisplaySize);
      fg._ResetForNewFrame();fg.PushTexture(io.Fonts->TexRef);fg.PushClipRect({0,0},io.DisplaySize);
      W::DrawSummoner(&bg,p,false);
      W::DrawSummoner(&fg,p,true);
      Check(bg.VtxBuffer.Size>0 && fg.VtxBuffer.Size>0,"Summoner emits backdrop and foreground geometry");
      Check(pointInAnyTriangle(bg,{p.x+100,p.y+52}),"Summoner backdrop paints Ether HP bar track and fill");
      Check(pointInAnyTriangle(bg,{p.x+100,p.y+64}),"Summoner backdrop paints Ether FP bar track and fill");
      Check(pointInAnyTriangle(bg,{p.x+100,p.y+75}),"Summoner backdrop paints Ether EXP bar track and fill");
      Check(pointInAnyTriangle(bg,{p.x+33,p.y+53}),"Summoner backdrop paints portrait socket well");
      Check(pointInAnyTriangle(fg,{p.x+100,p.y+169}),"Summoner foreground paints sealed card dimming veil");
      Check(pointInAnyTriangle(fg,{p.x+100,p.y+227}),"Summoner foreground paints unusable (state 1) tint veil");
      Check(!pointInAnyTriangle(fg,{p.x+80,p.y+38}),"Summoner foreground leaves usable Name/Lv area unobstructed");
      Check(!pointInAnyTriangle(fg,{p.x+33,p.y+53}),"Summoner foreground leaves usable portrait icon center unobstructed");
      for(const auto& v:fg.VtxBuffer)Check(v.pos.x>=p.x && v.pos.x<=p.x+p.w && v.pos.y>=p.y && v.pos.y<=p.y+p.h,"Summoner foreground stays clipped inside window");
      ImGui::EndFrame();
      std::cout<<"PASS Summoner: viewport, cards, sealed tint, portrait sockets, HP/FP/EXP bars, footer, dock, scrollbar, and native clearance\n";
    }
    {
      ImGui::NewFrame();
      W::ChromeParams absent;absent.x=20;absent.y=200;absent.w=207;absent.h=64;
      ImDrawList probe(ImGui::GetDrawListSharedData());
      probe._ResetForNewFrame();probe.PushTexture(io.Fonts->TexRef);probe.PushClipRect({0,0},io.DisplaySize);
      W::DrawMobControl(&probe,absent,false);
      W::DrawMobControl(&probe,absent,true);
      Check(probe.VtxBuffer.Size==0,"Absent MobControl emits zero geometry");

      W::ChromeParams closed;closed.x=20;closed.y=200;closed.w=207;closed.h=64;
      auto& cm=closed.mobControl;
      cm.shown=true;cm.hasTab=true;cm.tabHover=false;cm.trayOpen=false;cm.hasTray=false;cm.hasActionIcon=true;cm.hasLevel=true;
      cm.hpBar={closed.x+26,closed.y+17,130,10};
      cm.fpBar={closed.x+26,closed.y+31,130,10};
      cm.expBar={closed.x+26,closed.y+50,92,6};
      cm.levelBox={closed.x+4,closed.y+47,19,14};
      cm.actionIcon={closed.x+163,closed.y+16,28,28};
      cm.tab={closed.x+193,closed.y+16,12,28};
      cm.hpProgress=0.80f;cm.fpProgress=0.50f;cm.expProgress=0.9741f;
      std::snprintf(cm.hpText,sizeof(cm.hpText),"48000 / 60000");
      std::snprintf(cm.fpText,sizeof(cm.fpText),"25 / 50");
      std::snprintf(cm.expText,sizeof(cm.expText),"%s","97.41%");

      ImDrawList cbg(ImGui::GetDrawListSharedData()),cfg(ImGui::GetDrawListSharedData());
      cbg._ResetForNewFrame();cbg.PushTexture(io.Fonts->TexRef);cbg.PushClipRect({0,0},io.DisplaySize);
      cfg._ResetForNewFrame();cfg.PushTexture(io.Fonts->TexRef);cfg.PushClipRect({0,0},io.DisplaySize);
      W::DrawMobControl(&cbg,closed,false);
      W::DrawMobControl(&cfg,closed,true);
      Check(cbg.VtxBuffer.Size>0 && cfg.VtxBuffer.Size>0,"MobControl closed HUD emits backdrop and foreground geometry");
      Check(pointInAnyTriangle(cbg,{closed.x+60,closed.y+22}),"MobControl backdrop paints Ether HP bar");
      Check(pointInAnyTriangle(cbg,{closed.x+60,closed.y+36}),"MobControl backdrop paints Ether FP bar");
      Check(pointInAnyTriangle(cbg,{closed.x+60,closed.y+53}),"MobControl backdrop paints Ether EXP bar");
      Check(!pointInAnyTriangle(cfg,{closed.x+14,closed.y+54}),"MobControl foreground leaves native level readout unobstructed");
      Check(!pointInAnyTriangle(cfg,{closed.x+177,closed.y+30}),"MobControl foreground leaves native timer icon unobstructed");
      Check(!pointInAnyTriangle(cfg,{closed.x+175,closed.y+54}),"MobControl foreground leaves native Animus name area unobstructed");
      for(const auto& cmd:cfg.CmdBuffer)if(cmd.ElemCount>0)Check(cmd.ClipRect.z<=closed.x+closed.w,"MobControl closed HUD clip rect stops at panel right edge");
      for(const auto& v:cfg.VtxBuffer)Check(v.pos.x<=closed.x+closed.w+1.5f,"MobControl closed HUD emits no tray geometry past panel right edge");

      W::ChromeParams opened=closed;
      auto& om=opened.mobControl;
      om.trayOpen=true;om.hasTray=true;om.tabHover=true;
      om.tray={opened.x+opened.w,opened.y+12,84,36};
      om.cmdCount=3;
      om.cmds[0]={{opened.x+opened.w+2,opened.y+15,26,30},true,false,false};
      om.cmds[1]={{opened.x+opened.w+29,opened.y+15,26,30},false,true,false};
      om.cmds[2]={{opened.x+opened.w+56,opened.y+15,26,30},false,false,false};

      ImDrawList obg(ImGui::GetDrawListSharedData()),ofg(ImGui::GetDrawListSharedData());
      obg._ResetForNewFrame();obg.PushTexture(io.Fonts->TexRef);obg.PushClipRect({0,0},io.DisplaySize);
      ofg._ResetForNewFrame();ofg.PushTexture(io.Fonts->TexRef);ofg.PushClipRect({0,0},io.DisplaySize);
      W::DrawMobControl(&obg,opened,false);
      W::DrawMobControl(&ofg,opened,true);
      Check(pointInAnyTriangle(obg,{om.tray.x+40,om.tray.y+18}),"MobControl backdrop paints expanded command tray plate");
      for(int i=0;i<3;++i) {
          const auto& b=om.cmds[i].rect;
          Check(!pointInAnyTriangle(ofg,{b.x+b.w*0.5f,b.y+b.h*0.5f}),"MobControl foreground leaves command button icon unobstructed");
      }
      ImGui::EndFrame();
      std::cout<<"PASS MobControl: closed HUD, Ether HP/FP/EXP bars, level/icon/name clearance, and expanded command tray\n";
    }
    {
      namespace E = UI::ChatEmotes;
      int id = -1; size_t len = 0;
      Check(E::MatchToken(":heh: ez", 8, id, len) && id == 0 && len == 5, "MatchToken matches primary :heh:");
      Check(E::MatchToken(":gg:", 4, id, len) && id == 11 && len == 4, "MatchToken matches primary :gg:");
      Check(E::MatchToken(":clown: x", 9, id, len) && id == 8 && len == 7, "MatchToken matches :clown:");
      Check(E::MatchToken(":smile: hi", 10, id, len) && id == 0 && len == 7, "MatchToken keeps legacy :smile: alias");
      Check(E::MatchToken(":heart:", 7, id, len) && id == 4 && len == 7, "MatchToken maps legacy :heart: -> :uwu:");
      Check(!E::MatchToken(":unknown:", 9, id, len), "MatchToken rejects unknown token");
      Check(E::ContainsToken("hi :bonk: u", 11), "ContainsToken finds embedded emote");
      Check(!E::ContainsToken("plain : text", 12), "ContainsToken ignores colon prose");

      float u0=0,v0=0,u1=0,v1=0;
      E::AtlasUv(8, 768, 256, u0, v0, u1, v1);
      Check(u0 > 2.f/6.f && u1 < 3.f/6.f && v0 > 0.5f && v1 < 1.f, "AtlasUv maps cell 8 inside col 2 row 1 with texel inset");

      const bool hasEmote[4] = {false, false, true, false};
      int top[4]{}, rowH[4]{};
      bool vis[4]{};
      E::LayoutRows(100, 140, 12, 5, E::InlineSize, true, true, hasEmote, 4, top, rowH, vis);
      Check(vis[0] && vis[1] && vis[2] && vis[3], "LayoutRows keeps 4 rows visible bottom-anchored");
      Check(rowH[0] == 17 && rowH[1] == 17 && rowH[3] == 17, "Plain rows stay compact at fontH + spacing (17px)");
      Check(rowH[2] == 30, "Emote row expands to inlineSize + 4 (30px) without padding neighbors");
      Check(top[3] == 240 - 17 && top[2] == top[3] - 30 && top[1] == top[2] - 17 && top[0] == top[1] - 17,
            "LayoutRows stacks rows flush from board bottom");

      const bool overflowEmote[4] = {false, true, false, false};
      int oTop[4]{}, oH[4]{}; bool oVis[4]{};
      E::LayoutRows(10, 65, 12, 5, E::InlineSize, true, true, overflowEmote, 4, oTop, oH, oVis);
      Check(!oVis[0] && oVis[1] && oVis[2] && oVis[3], "LayoutRows clips oldest top row before clipping bottom newest rows");
      Check(oTop[3] == 75 - 17 && oTop[2] == oTop[3] - 17 && oTop[1] == oTop[2] - 30,
            "Bottom rows keep flush alignment when overflowed");

      int sTop[4]{}, sH[4]{}; bool sVis[4]{};
      E::LayoutRows(10, 100, 12, 5, E::InlineSize, true, false, hasEmote, 4, sTop, sH, sVis);
      Check(sVis[0] && sVis[3] && sTop[0] == 10 && sTop[1] == 27 && sTop[2] == 44 && sTop[3] == 74,
            "Scrolled-up rows stack cleanly top-down");
      std::cout<<"PASS ChatEmotes: primary + legacy tokens, atlas UVs, and per-row dynamic layout\n";
    }
    {
      namespace W = UI::RecreateWindowChrome;
      ImGui::NewFrame();
      W::ChromeParams empty{}; empty.x=40; empty.y=40; empty.w=228; empty.h=453;
      ImDrawList ebg(ImGui::GetDrawListSharedData()), efg(ImGui::GetDrawListSharedData());
      ebg._ResetForNewFrame(); ebg.PushTexture(io.Fonts->TexRef);
      efg._ResetForNewFrame(); efg.PushTexture(io.Fonts->TexRef);
      W::DrawShop(&ebg, empty, false);
      W::DrawShop(&efg, empty, true);
      W::DrawCombine(&ebg, empty, false);
      W::DrawCombine(&efg, empty, true);
      Check(ebg.VtxBuffer.Size==0 && efg.VtxBuffer.Size==0, "Absent Shop and Combine emit 0 vertices");

      W::ChromeParams sp = empty;
      auto& sh = sp.shop;
      sh.shown = true;
      sh.tabCount = 2;
      sh.tabs[0] = {{sp.x+17, sp.y+31, 90, 22}, true, false};
      sh.tabs[1] = {{sp.x+119, sp.y+31, 90, 22}, false, true};
      sh.slotCount = 20;
      for (int r = 0; r < 4; ++r) for (int c = 0; c < 5; ++c) {
          const int idx = r*5 + c;
          sh.slots[idx] = {sp.x + 21 + 38*c, sp.y + 64 + 38*r, 34, 34};
          sh.slotOccupied[idx] = idx < 12;
      }
      sh.hasPageBg = true; sh.pageBg = {sp.x+78, sp.y+224, 72, 18};
      sh.hasBack = true; sh.back = {{{sp.x+22, sp.y+224, 52, 18}, false, false, false}, true, true, sp.x+32, sp.x+68};
      sh.hasNext = true; sh.next = {{{sp.x+154, sp.y+224, 52, 18}, true, false, false}, true, false, sp.x+158, sp.x+194};
      sh.hasTotalHeader = true; sh.totalHeader = {sp.x+78, sp.y+264, 73, 18};
      sh.currencyCount = 4;
      const float cy[4] = {295, 324, 353, 382};
      for (int i = 0; i < 4; ++i) {
          sh.currencyValues[i] = {sp.x+30, sp.y+cy[i]+1, 106, 16};
          sh.currencyLabels[i] = {sp.x+148, sp.y+cy[i], 57, 17};
      }
      sh.hasOk = true; sh.ok = {{sp.x+80, sp.y+421, 68, 20}, true, false, false};

      ImDrawList sbg(ImGui::GetDrawListSharedData()), sfg(ImGui::GetDrawListSharedData());
      sbg._ResetForNewFrame(); sbg.PushTexture(io.Fonts->TexRef); sbg.PushClipRect({0,0}, io.DisplaySize);
      sfg._ResetForNewFrame(); sfg.PushTexture(io.Fonts->TexRef); sfg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawShop(&sbg, sp, false);
      W::DrawShop(&sfg, sp, true);
      Check(sbg.VtxBuffer.Size>0 && sfg.VtxBuffer.Size>0, "Shop emits backdrop and foreground geometry");
      for (int i = 0; i < 20; ++i) {
          const auto& r = sh.slots[i];
          Check(pointInAnyTriangle(sbg, {r.x+r.w*0.5f, r.y+r.h*0.5f}), "Shop backdrop paints slot well");
          Check(!pointInAnyTriangle(sfg, {r.x+r.w*0.5f, r.y+r.h*0.5f}), "Shop foreground leaves item slot center unobstructed");
      }
      Check(!pointInAnyTriangle(sfg, {sh.pageBg.x+36, sh.pageBg.y+9}), "Shop foreground leaves pager text unobstructed");
      Check(!pointInAnyTriangle(sfg, {sh.totalHeader.x+36, sh.totalHeader.y+9}), "Shop foreground leaves Total header unobstructed");
      for (int i = 0; i < 4; ++i) {
          Check(!pointInAnyTriangle(sfg, {sh.currencyValues[i].x+53, sh.currencyValues[i].y+8}), "Shop foreground leaves currency value unobstructed");
          Check(!pointInAnyTriangle(sfg, {sh.currencyLabels[i].x+28, sh.currencyLabels[i].y+8}), "Shop foreground leaves currency label unobstructed");
      }
      Check(!pointInAnyTriangle(sfg, {sh.ok.rect.x+34, sh.ok.rect.y+10}), "Shop foreground leaves OK text unobstructed");

      W::ChromeParams cp{}; cp.x=300; cp.y=60; cp.w=228; cp.h=307; cp.time=1.25f;
      auto& cb = cp.combine;
      cb.shown = true; cb.hasButton = true;
      cb.button = {{cp.x+88, cp.y+138, 51, 51}, true, false, false};
      cb.slotCount = 5;
      cb.slots[0] = {cp.x+98, cp.y+52, 33, 33};
      cb.slots[1] = {cp.x+12, cp.y+124, 33, 33};
      cb.slots[2] = {cp.x+184, cp.y+124, 33, 33};
      cb.slots[3] = {cp.x+37, cp.y+221, 33, 33};
      cb.slots[4] = {cp.x+159, cp.y+221, 33, 33};
      cb.slotOccupied[0] = true; cb.slotOccupied[1] = true;

      ImDrawList cbgIdle(ImGui::GetDrawListSharedData()), cfgIdle(ImGui::GetDrawListSharedData());
      cbgIdle._ResetForNewFrame(); cbgIdle.PushTexture(io.Fonts->TexRef); cbgIdle.PushClipRect({0,0}, io.DisplaySize);
      cfgIdle._ResetForNewFrame(); cfgIdle.PushTexture(io.Fonts->TexRef); cfgIdle.PushClipRect({0,0}, io.DisplaySize);
      W::DrawCombine(&cbgIdle, cp, false);
      W::DrawCombine(&cfgIdle, cp, true);
      Check(cbgIdle.VtxBuffer.Size>0 && cfgIdle.VtxBuffer.Size>0, "Combine idle emits backdrop and foreground geometry");

      cb.animating = true;
      ImDrawList cbgAnim(ImGui::GetDrawListSharedData()), cfgAnim(ImGui::GetDrawListSharedData());
      cbgAnim._ResetForNewFrame(); cbgAnim.PushTexture(io.Fonts->TexRef); cbgAnim.PushClipRect({0,0}, io.DisplaySize);
      cfgAnim._ResetForNewFrame(); cfgAnim.PushTexture(io.Fonts->TexRef); cfgAnim.PushClipRect({0,0}, io.DisplaySize);
      W::DrawCombine(&cbgAnim, cp, false);
      W::DrawCombine(&cfgAnim, cp, true);
      Check(cbgAnim.VtxBuffer.Size > cbgIdle.VtxBuffer.Size, "Combine animating state emits extra shockwave and conduit effects");
      for (int i = 0; i < 5; ++i) {
          const auto& r = cb.slots[i];
          Check(!pointInAnyTriangle(cfgAnim, {r.x+r.w*0.5f, r.y+r.h*0.5f}), "Combine foreground leaves 5 item sockets unobstructed");
      }

      W::ChromeParams crp{}; crp.x=200; crp.y=200; crp.w=462; crp.h=235;
      auto& cr = crp.combineResult;
      cr.shown = true; cr.slotCount = 6; cr.buttonCount = 2;
      for (int i = 0; i < 6; ++i) {
          cr.slots[i] = {crp.x + 23.0f + 70.0f * i, crp.y + 65.0f, 64.0f, 64.0f};
      }
      cr.slotOccupied[0] = true; cr.slotSelected[0] = true;
      cr.buttons[0] = {{crp.x + 365.0f, crp.y + 207.0f, 45.0f, 20.0f}, true, false, false};
      cr.buttons[1] = {{crp.x + 407.0f, crp.y + 207.0f, 45.0f, 20.0f}, true, false, false};
      ImDrawList crBg(ImGui::GetDrawListSharedData()), crFg(ImGui::GetDrawListSharedData());
      crBg._ResetForNewFrame(); crBg.PushTexture(io.Fonts->TexRef); crBg.PushClipRect({0,0}, io.DisplaySize);
      crFg._ResetForNewFrame(); crFg.PushTexture(io.Fonts->TexRef); crFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&crBg, crp);
      W::DrawFrame(&crFg, crp);
      Check(crBg.VtxBuffer.Size > 0 && crFg.VtxBuffer.Size > 0, "CombineResult emits backdrop and foreground geometry");
      for (int i = 0; i < 6; ++i) {
          const auto& r = cr.slots[i];
          Check(!pointInAnyTriangle(crFg, {r.x+r.w*0.5f, r.y+r.h*0.5f}), "CombineResult foreground leaves 6 item sockets unobstructed");
      }
      for (int i = 0; i < cr.buttonCount; ++i) {
          const auto& b = cr.buttons[i].rect;
          Check(!pointInAnyTriangle(crFg, {b.x+b.w*0.5f, b.y+b.h*0.5f}), "CombineResult foreground leaves Continue/OK button labels unobstructed");
      }

      W::ChromeParams up{}; up.x=450; up.y=120; up.w=228; up.h=395; up.time=1.25f;
      auto& ug = up.upgrade;
      ug.shown = true; ug.hasButton = true; ug.rateTier = 4;
      ug.hasSkipCheck = true; ug.skipAnim = true; ug.skipCheck = {up.x+68.0f, up.y+345.0f, 12.0f, 12.0f};
      ug.button = {{up.x+74.0f, up.y+363.0f, 80.0f, 22.0f}, true, false, false};
      ug.slotCount = 6;
      ug.slots[0] = {up.x+82.0f, up.y+134.0f, 64.0f, 64.0f};
      ug.slots[1] = {up.x+98.0f, up.y+53.0f, 32.0f, 32.0f};
      ug.slots[2] = {up.x+11.0f, up.y+125.0f, 32.0f, 32.0f};
      ug.slots[3] = {up.x+185.0f, up.y+125.0f, 32.0f, 32.0f};
      ug.slots[4] = {up.x+159.0f, up.y+222.0f, 32.0f, 32.0f};
      ug.slots[5] = {up.x+37.0f, up.y+222.0f, 32.0f, 32.0f};
      ug.slotOccupied[0] = true; ug.slotOccupied[1] = true; ug.slotOccupied[2] = true;

      ImDrawList ugBgIdle(ImGui::GetDrawListSharedData()), ugFgIdle(ImGui::GetDrawListSharedData());
      ugBgIdle._ResetForNewFrame(); ugBgIdle.PushTexture(io.Fonts->TexRef); ugBgIdle.PushClipRect({0,0}, io.DisplaySize);
      ugFgIdle._ResetForNewFrame(); ugFgIdle.PushTexture(io.Fonts->TexRef); ugFgIdle.PushClipRect({0,0}, io.DisplaySize);
      W::DrawUpgrade(&ugBgIdle, up, false);
      W::DrawUpgrade(&ugFgIdle, up, true);
      Check(ugBgIdle.VtxBuffer.Size > 0 && ugFgIdle.VtxBuffer.Size > 0, "Upgrade idle emits backdrop and foreground geometry");

      ug.surge = true;
      ug.charging = true; ug.charge = 0.65f;
      ImDrawList ugBgSurge(ImGui::GetDrawListSharedData()), ugFgSurge(ImGui::GetDrawListSharedData());
      ugBgSurge._ResetForNewFrame(); ugBgSurge.PushTexture(io.Fonts->TexRef); ugBgSurge.PushClipRect({0,0}, io.DisplaySize);
      ugFgSurge._ResetForNewFrame(); ugFgSurge.PushTexture(io.Fonts->TexRef); ugFgSurge.PushClipRect({0,0}, io.DisplaySize);
      W::DrawUpgrade(&ugBgSurge, up, false);
      W::DrawUpgrade(&ugFgSurge, up, true);
      Check(ugBgSurge.VtxBuffer.Size > ugBgIdle.VtxBuffer.Size, "Upgrade surge adds shockwave geometry");
      for (int i = 0; i < 6; ++i) {
          const auto& r = ug.slots[i];
          Check(!pointInAnyTriangle(ugFgSurge, {r.x+r.w*0.5f, r.y+r.h*0.5f}), "Upgrade foreground leaves all 6 item sockets unobstructed");
      }
      Check(!pointInAnyTriangle(ugFgSurge, {ug.button.rect.x+ug.button.rect.w*0.5f, ug.button.rect.y+ug.button.rect.h*0.5f}), "Upgrade foreground leaves button label unobstructed");
      Check(!pointInAnyTriangle(ugFgSurge, {up.x+114.0f, up.y+306.0f}), "Upgrade foreground leaves probability/cost text unobstructed");

      W::ChromeParams cip{}; cip.x=100; cip.y=100; cip.w=228; cip.h=395; cip.time=1.0f;
      auto& ci = cip.charInfo;
      ci.shown = true; ci.activeTab = 0; ci.viewport = {cip.x+5, cip.y+58, 204, 318};
      ci.hasResize = true; ci.resizeBar = {cip.x+90, cip.y+381, 48, 8};
      ci.tabCount = 3;
      ci.tabs[0] = {{cip.x+54, cip.y+34, 42, 18}, true, false};
      ci.tabs[1] = {{cip.x+140, cip.y+34, 42, 18}, false, true};
      ci.tabs[2] = {{cip.x+98, cip.y+34, 42, 18}, false, false};
      ci.sectionCount = 3;
      ci.sections[0] = {{cip.x+8, cip.y+60, 198, 18}, true, false};
      ci.sections[1] = {{cip.x+8, cip.y+150, 198, 18}, true, true};
      ci.sections[2] = {{cip.x+8, cip.y+260, 198, 18}, false, false};
      ci.statRowCount = 2;
      ci.statRows[0] = {cip.x+12, cip.y+82, 80, 14};
      ci.statRows[1] = {cip.x+12, cip.y+100, 80, 14};
      ci.subHeaderCount = 1; ci.subHeaders[0] = {cip.x+10, cip.y+170, 190, 16};
      ci.ptCount = 2;
      ci.ptRows[0] = {{cip.x+10, cip.y+190, 190, 16}, {}, {}, 0.42f, "42.00%", false, true};
      ci.ptRows[1] = {{cip.x+10, cip.y+210, 190, 16}, {}, {}, 1.00f, "MAX", true, true};
      ci.elemCount = 2;
      ci.elemRows[0] = {{cip.x+10, cip.y+230, 190, 18}, {cip.x+110, cip.y+234, 24, 10}, 0};
      ci.elemRows[1] = {{cip.x+10, cip.y+250, 190, 18}, {cip.x+94, cip.y+254, 16, 10}, 1};

      ImDrawList ciBg0(ImGui::GetDrawListSharedData()), ciFg0(ImGui::GetDrawListSharedData());
      ciBg0._ResetForNewFrame(); ciBg0.PushTexture(io.Fonts->TexRef); ciBg0.PushClipRect({0,0}, io.DisplaySize);
      ciFg0._ResetForNewFrame(); ciFg0.PushTexture(io.Fonts->TexRef); ciFg0.PushClipRect({0,0}, io.DisplaySize);
      W::DrawCharInfo(&ciBg0, cip, false);
      W::DrawCharInfo(&ciFg0, cip, true);
      Check(ciBg0.VtxBuffer.Size > 0 && ciFg0.VtxBuffer.Size > 0, "CharInfo Tab 0 emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(ciFg0, {ci.statRows[0].x+20, ci.statRows[0].y+7}), "CharInfo foreground leaves stat text unobstructed");
      Check(!pointInAnyTriangle(ciFg0, {ci.elemRows[0].row.x+20, ci.elemRows[0].row.y+9}), "CharInfo foreground leaves elemental label text unobstructed");

      ci.activeTab = 1; ci.actionCount = 2;
      ci.actionSlots[0] = {{cip.x+22, cip.y+82, 38, 38}, false, true};
      ci.actionSlots[1] = {{cip.x+67, cip.y+82, 38, 38}, false, false};
      ImDrawList ciBg1(ImGui::GetDrawListSharedData()), ciFg1(ImGui::GetDrawListSharedData());
      ciBg1._ResetForNewFrame(); ciBg1.PushTexture(io.Fonts->TexRef); ciBg1.PushClipRect({0,0}, io.DisplaySize);
      ciFg1._ResetForNewFrame(); ciFg1.PushTexture(io.Fonts->TexRef); ciFg1.PushClipRect({0,0}, io.DisplaySize);
      W::DrawCharInfo(&ciBg1, cip, false);
      W::DrawCharInfo(&ciFg1, cip, true);
      Check(!pointInAnyTriangle(ciFg1, {ci.actionSlots[0].rect.x+19, ci.actionSlots[0].rect.y+19}), "CharInfo Tab 1 leaves action icon center unobstructed");

      ci.activeTab = 2; ci.auxCount = 1;
      ci.auxRows[0] = {{cip.x+8, cip.y+80, 198, 60}, {cip.x+18, cip.y+91, 40, 40}, true};
      ImDrawList ciBg2(ImGui::GetDrawListSharedData()), ciFg2(ImGui::GetDrawListSharedData());
      ciBg2._ResetForNewFrame(); ciBg2.PushTexture(io.Fonts->TexRef); ciBg2.PushClipRect({0,0}, io.DisplaySize);
      ciFg2._ResetForNewFrame(); ciFg2.PushTexture(io.Fonts->TexRef); ciFg2.PushClipRect({0,0}, io.DisplaySize);
      W::DrawCharInfo(&ciBg2, cip, false);
      W::DrawCharInfo(&ciFg2, cip, true);
      Check(!pointInAnyTriangle(ciFg2, {ci.auxRows[0].icon.x+20, ci.auxRows[0].icon.y+20}), "CharInfo Tab 2 leaves equip icon center unobstructed");

      W::ChromeParams hp{}; hp.x=300; hp.y=200; hp.w=232; hp.h=210;
      hp.titleX=hp.x+5; hp.titleY=hp.y+6; hp.titleW=222; hp.titleH=22;
      hp.hasClose=true; hp.closeX=hp.x+199; hp.closeY=hp.y+10; hp.closeW=24; hp.closeH=14;
      hp.help.shown=true; hp.help.board={hp.x+10, hp.y+34, hp.w-20, hp.h-44};
      ImDrawList hpBg(ImGui::GetDrawListSharedData()), hpFg(ImGui::GetDrawListSharedData());
      hpBg._ResetForNewFrame(); hpBg.PushTexture(io.Fonts->TexRef); hpBg.PushClipRect({0,0}, io.DisplaySize);
      hpFg._ResetForNewFrame(); hpFg.PushTexture(io.Fonts->TexRef); hpFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&hpBg, hp);
      W::DrawFrame(&hpFg, hp);
      Check(hpBg.VtxBuffer.Size > 0 && hpFg.VtxBuffer.Size > 0, "Help popup emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(hpFg, {hp.x+21, hp.y+17}), "Help popup omits redundant left help chip");
      Check(!pointInAnyTriangle(hpFg, {hp.help.board.x+hp.help.board.w*0.5f, hp.help.board.y+hp.help.board.h*0.5f}), "Help popup foreground leaves rich text unobstructed");

      W::ChromeParams np{}; np.x=400; np.y=180; np.w=232; np.h=281;
      np.titleX=np.x+7; np.titleY=np.y+6; np.titleW=217; np.titleH=22;
      np.hasClose=true; np.closeX=np.x+196; np.closeY=np.y+10; np.closeW=24; np.closeH=14;
      np.npcSelect.shown=true;
      np.npcSelect.board={np.x+12, np.y+34, 208, 138};
      np.npcSelect.optionCount=3;
      for (int i = 0; i < 3; ++i) {
        np.npcSelect.options[i] = {{np.x+11, np.y+182.0f+i*30.0f, 210, 20}, i==1, false, false};
      }
      ImDrawList npBg(ImGui::GetDrawListSharedData()), npFg(ImGui::GetDrawListSharedData());
      npBg._ResetForNewFrame(); npBg.PushTexture(io.Fonts->TexRef); npBg.PushClipRect({0,0}, io.DisplaySize);
      npFg._ResetForNewFrame(); npFg.PushTexture(io.Fonts->TexRef); npFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&npBg, np);
      W::DrawFrame(&npFg, np);
      Check(npBg.VtxBuffer.Size > 0 && npFg.VtxBuffer.Size > 0, "NpcSelect emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(npFg, {np.npcSelect.board.x+np.npcSelect.board.w*0.5f, np.npcSelect.board.y+np.npcSelect.board.h*0.5f}), "NpcSelect foreground leaves speech text unobstructed");
      Check(!pointInAnyTriangle(npFg, {np.npcSelect.options[1].rect.x+np.npcSelect.options[1].rect.w*0.5f, np.npcSelect.options[1].rect.y+np.npcSelect.options[1].rect.h*0.5f}), "NpcSelect foreground leaves option label unobstructed");

      W::ChromeParams nqp{}; nqp.x=250; nqp.y=120; nqp.w=400; nqp.h=540;
      nqp.titleX=nqp.x+5; nqp.titleY=nqp.y+6; nqp.titleW=nqp.w-10; nqp.titleH=22;
      nqp.hasClose=true; nqp.closeX=nqp.x+nqp.w-34; nqp.closeY=nqp.y+10; nqp.closeW=24; nqp.closeH=14;
      nqp.journal.shown=true; nqp.journal.rowCount=1; nqp.journal.rows[0]={{nqp.x+20, nqp.y+155, 360, 20}, true};
      nqp.journal.pageCount=1; nqp.journal.pages[0]={{nqp.x+190, nqp.y+510, 20, 16}, true, false};
      nqp.npcQuest.shown=true; nqp.npcQuest.introBoard={nqp.x+15, nqp.y+34, 370, 96};
      ImDrawList nqBg(ImGui::GetDrawListSharedData()), nqFg(ImGui::GetDrawListSharedData());
      nqBg._ResetForNewFrame(); nqBg.PushTexture(io.Fonts->TexRef); nqBg.PushClipRect({0,0}, io.DisplaySize);
      nqFg._ResetForNewFrame(); nqFg.PushTexture(io.Fonts->TexRef); nqFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&nqBg, nqp);
      W::DrawFrame(&nqFg, nqp);
      Check(nqBg.VtxBuffer.Size > 0 && nqFg.VtxBuffer.Size > 0, "NpcQuest emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(nqFg, {nqp.journal.rows[0].rect.x+nqp.journal.rows[0].rect.w*0.5f, nqp.journal.rows[0].rect.y+nqp.journal.rows[0].rect.h*0.5f}), "NpcQuest foreground leaves quest row text unobstructed");

      nqp.journal.rowCount=0; nqp.npcQuest.detailBoard={nqp.x+18, nqp.y+150, 344, 83};
      nqp.npcQuest.hasAccept=true; nqp.npcQuest.accept={{nqp.x+320, nqp.y+500, 60, 22}, true, false, false};
      ImDrawList nqdBg(ImGui::GetDrawListSharedData()), nqdFg(ImGui::GetDrawListSharedData());
      nqdBg._ResetForNewFrame(); nqdBg.PushTexture(io.Fonts->TexRef); nqdBg.PushClipRect({0,0}, io.DisplaySize);
      nqdFg._ResetForNewFrame(); nqdFg.PushTexture(io.Fonts->TexRef); nqdFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&nqdBg, nqp);
      W::DrawFrame(&nqdFg, nqp);
      Check(!pointInAnyTriangle(nqdFg, {nqp.npcQuest.detailBoard.x+nqp.npcQuest.detailBoard.w*0.5f, nqp.npcQuest.detailBoard.y+nqp.npcQuest.detailBoard.h*0.5f}), "NpcQuest detail leaves description text unobstructed");
      Check(!pointInAnyTriangle(nqdFg, {nqp.npcQuest.accept.rect.x+nqp.npcQuest.accept.rect.w*0.5f, nqp.npcQuest.accept.rect.y+nqp.npcQuest.accept.rect.h*0.5f}), "NpcQuest detail leaves Accept button label unobstructed");

      W::ChromeParams brp{}; brp.x=200; brp.y=240; brp.w=602; brp.h=207;
      brp.hasClose=true; brp.closeX=brp.x+430; brp.closeY=brp.y+10; brp.closeW=20; brp.closeH=14;
      brp.briefing.shown=true; brp.briefing.mainBoard={brp.x, brp.y, 462, 207};
      brp.briefing.hasExt=true; brp.briefing.ext={brp.x+462, brp.y, 140, 207};
      brp.briefing.hasPortrait=true; brp.briefing.portrait={brp.x+15, brp.y+36, 134, 134};
      brp.briefing.hasNext=true; brp.briefing.next={{brp.x+410, brp.y+181, 45, 20}, true, false, false};
      ImDrawList brBg(ImGui::GetDrawListSharedData()), brFg(ImGui::GetDrawListSharedData());
      brBg._ResetForNewFrame(); brBg.PushTexture(io.Fonts->TexRef); brBg.PushClipRect({0,0}, io.DisplaySize);
      brFg._ResetForNewFrame(); brFg.PushTexture(io.Fonts->TexRef); brFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&brBg, brp);
      W::DrawFrame(&brFg, brp);
      Check(brBg.VtxBuffer.Size > 0 && brFg.VtxBuffer.Size > 0, "Briefing emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(brFg, {brp.briefing.portrait.x+67, brp.briefing.portrait.y+67}), "Briefing foreground leaves NPC portrait unobstructed");
      Check(!pointInAnyTriangle(brFg, {brp.x+300, brp.y+95}), "Briefing foreground leaves conversation text unobstructed");
      Check(!pointInAnyTriangle(brFg, {brp.briefing.next.rect.x+22, brp.briefing.next.rect.y+10}), "Briefing foreground leaves Next button label unobstructed");

      W::ChromeParams qrp{}; qrp.x=220; qrp.y=210; qrp.w=462; qrp.h=274;
      qrp.questReward.shown=true; qrp.questReward.slotCount=2;
      qrp.questReward.slots[0]={qrp.x+20, qrp.y+120, 64, 64}; qrp.questReward.slotOccupied[0]=true; qrp.questReward.slotSelected[0]=true;
      qrp.questReward.slots[1]={qrp.x+92, qrp.y+120, 64, 64}; qrp.questReward.slotOccupied[1]=true;
      qrp.questReward.hasOk=true; qrp.questReward.ok={{qrp.x+410, qrp.y+248, 45, 20}, false, false, false};
      ImDrawList qrBg(ImGui::GetDrawListSharedData()), qrFg(ImGui::GetDrawListSharedData());
      qrBg._ResetForNewFrame(); qrBg.PushTexture(io.Fonts->TexRef); qrBg.PushClipRect({0,0}, io.DisplaySize);
      qrFg._ResetForNewFrame(); qrFg.PushTexture(io.Fonts->TexRef); qrFg.PushClipRect({0,0}, io.DisplaySize);
      W::DrawBackdrop(&qrBg, qrp);
      W::DrawFrame(&qrFg, qrp);
      Check(qrBg.VtxBuffer.Size > 0 && qrFg.VtxBuffer.Size > 0, "QuestReward emits backdrop and foreground geometry");
      Check(!pointInAnyTriangle(qrFg, {qrp.questReward.slots[0].x+32, qrp.questReward.slots[0].y+32}), "QuestReward foreground leaves reward icon center unobstructed");

      // Phase 1-3 modular windows (all 25 modules)
      RunModularWindowTests(io);

      ImGui::EndFrame();
      std::cout<<"PASS ShopAndCombine: 20-slot Shop, pager, Total currency card, animated 5-socket Combine mandala, opaque 6-socket CombineResult, 6-socket Celestial Forge Upgrade, 3-tab CharInfo, Help popup, NpcSelect, NpcQuest, Briefing, and QuestReward\n";
    }
    {
      // --- Modernization Unit Tests: ComputeDisplayScale, WarFrameGovernor, Frustum ---
      const auto s1080 = NativeFix::ComputeDisplayScale(1920, 1080);
      Check(std::fabs(s1080.uiScale - 1.0f) < 0.001f && std::fabs(s1080.fontScale - 1.0f) < 0.001f, "ComputeDisplayScale 1080p == 1.0");
      const auto s1440 = NativeFix::ComputeDisplayScale(2560, 1440);
      Check(s1440.uiScale > 1.3f && s1440.uiScale < 1.35f, "ComputeDisplayScale 1440p == ~1.33");
      const auto s4k = NativeFix::ComputeDisplayScale(3840, 2160);
      Check(std::fabs(s4k.uiScale - 2.0f) < 0.001f, "ComputeDisplayScale 4K == 2.0");
      const auto s8k = NativeFix::ComputeDisplayScale(7680, 4320);
      Check(std::fabs(s8k.uiScale - 2.0f) < 0.001f, "ComputeDisplayScale 8K clamped to 2.0");

      // Frustum outward-facing 6 planes for box [-100, 100]^3
      const float boxPlanes[6][4] = {
          { 1, 0, 0, -100}, {-1, 0, 0, -100},
          { 0, 1, 0, -100}, { 0,-1, 0, -100},
          { 0, 0, 1, -100}, { 0, 0,-1, -100}
      };
      Check(NativeFix::IsSphereInFrustum(boxPlanes, 0, 0, 0, 10.0f), "Frustum center sphere inside");
      Check(NativeFix::IsSphereInFrustum(boxPlanes, 105.0f, 0, 0, 10.0f), "Frustum overlapping sphere inside");
      Check(!NativeFix::IsSphereInFrustum(boxPlanes, 150.0f, 0, 0, 10.0f), "Frustum far outside sphere culled");

      NativeFix::WarFrameGovernor gov;
      Check(gov.Tier() == NativeFix::WarVisualTier::Ultra, "Governor starts Ultra");
      for (int i = 0; i < 20; ++i) gov.OnFrameEnd(35.0f);
      Check(gov.Tier() == NativeFix::WarVisualTier::MassWar, "Governor transitions to MassWar under sustained 35ms");
      Check(gov.ShouldRenderActorAtDistance(false, true, true, 340.0f * 340.0f, 500, 300),
            "In-frustum <35m actor guaranteed visible even at high rendered count in MassWar");
      Check(!gov.ShouldRenderActorAtDistance(false, false, true, 100.0f * 100.0f, 1, 300),
            "Off-screen non-priority actor culled");
      Check(gov.ShouldRenderActorAtDistance(false, true, true, 800.0f * 800.0f, 1, 300),
            "Zero-Visual-Sacrifice keeps far in-frustum actor visible below 600 cap");
      Check(!gov.ShouldRenderActorAtDistance(false, true, true, 800.0f * 800.0f, 600, 300),
            "Non-priority actor shed once 600 in-frustum cap reached");
      Check(gov.ShouldRenderPlayerFullDetail(240.0f * 240.0f), "<25m player stays full detail in MassWar");
      Check(gov.ShouldSpawnSkillParticle(1000.0f * 1000.0f, true), "Self/target skill particle always allowed");
      for (int i = 0; i < 40; ++i) gov.OnFrameEnd(6.0f);
      Check(gov.Tier() == NativeFix::WarVisualTier::Ultra, "Governor recovers cleanly to Ultra on headroom");

      // --- FlatDwordMap Open-Addressed Table Tests ---
      Core::FlatDwordMap<uint32_t> flat(64);
      for (uint32_t i = 0; i < 1500; ++i) {
        flat.InsertOrAssign(0x10000000u + i * 32u, i + 100u);
      }
      flat.InsertOrAssign(0u, 9999u);
      Check(flat.Size() == 1501, "FlatDwordMap insert count");
      uint32_t val = 0;
      Check(flat.TryGet(0u, val) && val == 9999u, "FlatDwordMap handles key 0");
      for (uint32_t i = 1; i < 1500; i += 2) {
        Check(flat.Erase(0x10000000u + i * 32u), "FlatDwordMap backward-shift erase odd key");
      }
      for (uint32_t i = 0; i < 1500; ++i) {
        const uint32_t k = 0x10000000u + i * 32u;
        const bool found = flat.TryGet(k, val);
        if ((i & 1u) == 0u) {
          Check(found && val == i + 100u, "FlatDwordMap preserves even key after backward-shift erase");
        } else {
          Check(!found, "FlatDwordMap erased odd key absent");
        }
      }
      flat.EraseIf([](uint32_t k, uint32_t) { return k != 0u && ((k >> 5u) & 2u) != 0u; });
      Check(flat.TryGet(0u, val) && val == 9999u, "FlatDwordMap EraseIf preserves non-matching entries");

      // --- SRC1 / SRC2 Binary Display Config Codec Tests ---
      std::vector<uint8_t> src1Blob;
      src1Blob.insert(src1Blob.end(), {'S','R','C','1', 1});
      uint32_t w1 = 2560, h1 = 1440;
      src1Blob.insert(src1Blob.end(), reinterpret_cast<uint8_t*>(&w1), reinterpret_cast<uint8_t*>(&w1) + 4);
      src1Blob.insert(src1Blob.end(), reinterpret_cast<uint8_t*>(&h1), reinterpret_cast<uint8_t*>(&h1) + 4);
      const std::string tail1 = "{\"width\":2560,\"height\":1440}";
      src1Blob.insert(src1Blob.end(), tail1.begin(), tail1.end());
      Hooks::D3D::ProtectedDisplayConfig parsed1{};
      Check(Hooks::D3D::ParseProtectedDisplayBlob(src1Blob.data(), src1Blob.size(), parsed1), "Parse SRC1 succeeds");
      Check(parsed1.version == 1 && parsed1.width == 2560 && parsed1.height == 1440 &&
            std::fabs(parsed1.renderScale - 1.0f) < 0.001f && std::fabs(parsed1.uiScale - 1.0f) < 0.001f,
            "SRC1 defaults renderScale/uiScale to 1.0");

      Hooks::D3D::ProtectedDisplayConfig src2In{};
      src2In.version = 2;
      src2In.mode = Hooks::D3D::CodecDisplayMode::Borderless;
      src2In.width = 3840;
      src2In.height = 2160;
      src2In.renderScale = 1.5f;
      src2In.uiScale = 1.25f;
      src2In.jsonTail = Hooks::D3D::SyncOptionValuesIntoJson(
          "{\"width\":3840,\"height\":2160,\"displayMode\":\"borderless\",\"detail\":{\"texture\":0,\"light\":0,\"glow\":0,\"shadow\":0,\"detailTexture\":false},\"vsync\":true}",
          2, 1, 2, 2, true, 1.2f, true, false, 1.5f, 1.25f, 3840, 2160, Hooks::D3D::CodecDisplayMode::Borderless);
      std::vector<uint8_t> src2Blob;
      Hooks::D3D::EncodeSrc2Blob(src2In, src2Blob);
      Hooks::D3D::ProtectedDisplayConfig parsed2{};
      Check(Hooks::D3D::ParseProtectedDisplayBlob(src2Blob.data(), src2Blob.size(), parsed2), "Parse SRC2 succeeds");
      Check(parsed2.version == 2 && parsed2.mode == Hooks::D3D::CodecDisplayMode::Borderless &&
            parsed2.width == 3840 && parsed2.height == 2160 &&
            std::fabs(parsed2.renderScale - 1.5f) < 0.001f && std::fabs(parsed2.uiScale - 1.25f) < 0.001f,
            "SRC2 round-trip preserves 4K scales and mode");
      Check(parsed2.jsonTail.find("\"vsync\":true") != std::string::npos &&
            parsed2.jsonTail.find("\"glow\":2") != std::string::npos &&
            parsed2.jsonTail.find("\"gammaStep\":12") != std::string::npos &&
            parsed2.jsonTail.find("\"music\":false") != std::string::npos,
            "SyncOptionValuesIntoJson preserves existing keys, clamps glow 0..2, and updates live INI values");
      const std::string skelJson = Hooks::D3D::SyncOptionValuesIntoJson(
          "", 3, 2, 2, 1, false, 1.0f, true, true, 1.0f, 1.0f,
          2560, 1440, Hooks::D3D::CodecDisplayMode::Borderless, true, false);
      Check(skelJson.find("\"detail\":{\"texture\":3,\"light\":2,\"glow\":2,\"shadow\":1,\"detailTexture\":false}") != std::string::npos &&
            skelJson.find("\"width\":2560") != std::string::npos &&
            skelJson.find("\"displayMode\":\"borderless\"") != std::string::npos &&
            skelJson.find("\"adapter\":\"\"") != std::string::npos,
            "SyncOptionValuesIntoJson builds complete R3Settings skeleton when detail/tail is absent");

      // --- SynaptixThreadPool, FrameArena & RfsCache Tests ---
      NativeFix::FrameArena arena;
      void* p1 = arena.Alloc(64, 16);
      void* p2 = arena.Alloc(128, 32);
      Check(p1 != nullptr && p2 != nullptr && (reinterpret_cast<uintptr_t>(p2) & 31u) == 0u, "FrameArena aligned alloc");
      arena.Flip(1);
      Check(arena.CurrentUsed() == 0 && arena.ActiveBufferIndex() == 1, "FrameArena double-buffer flip resets offset");

      auto& pool = NativeFix::SynaptixThreadPool::Get();
      pool.Init(true, false);
      std::vector<std::atomic<uint32_t>> hits(512);
      for (auto& h : hits) h.store(0, std::memory_order_relaxed);
      pool.ParallelForLambda(512u, 32u, [&](uint32_t s, uint32_t e) {
        for (uint32_t idx = s; idx < e; ++idx) {
          hits[idx].fetch_add(1u, std::memory_order_relaxed);
        }
      });
      for (uint32_t i = 0; i < 512u; ++i) {
        Check(hits[i].load(std::memory_order_relaxed) == 1u, "ParallelFor touched every index exactly once");
      }
      std::atomic<uint32_t> asyncDone{0};
      Check(pool.EnqueueAssetTask([&]() { asyncDone.fetch_add(1u, std::memory_order_release); }), "EnqueueAssetTask accepted");
      pool.DrainBarrier();
      Check(asyncDone.load(std::memory_order_acquire) == 1u, "DrainBarrier waited for async task");
      pool.Shutdown();

      NativeFix::RfsCache::LruByteCache lru(1024);
      const uint8_t payload[64] = {1, 2, 3, 4};
      lru.Put("a", payload, 64);
      lru.Put("b", payload, 64);
      std::vector<uint8_t> outCopy;
      Check(lru.Get("a", outCopy) && outCopy.size() == 64, "LruByteCache hit returns payload");
      const uint8_t blob100[100] = {7};
      for (int k = 0; k < 12; ++k) {
        lru.Put("ev" + std::to_string(k), blob100, sizeof(blob100));
      }
      Check(!lru.Get("b", outCopy), "LruByteCache evicts oldest entry beyond byte budget");
      Check(lru.CurrentBytes() <= 1024u, "LruByteCache stays within byte budget");

      char lowerBuf[32]{};
      size_t lowerLen = 0;
      const uint32_t hA = NativeFix::RfsCache::Fnv1aLowerAscii("TeSt\\Mesh.R3M", lowerBuf, sizeof(lowerBuf), lowerLen);
      const uint32_t hB = NativeFix::RfsCache::Fnv1aLowerAscii("test\\mesh.r3m", nullptr, 32, lowerLen);
      Check(hA == hB && std::strcmp(lowerBuf, "test\\mesh.r3m") == 0, "Fnv1aLowerAscii case-folds deterministically");

      uint8_t xorBuf[128]{};
      uint32_t xorKey[32]{};
      for (int i = 0; i < 128; ++i) xorBuf[i] = static_cast<uint8_t>(i);
      for (int i = 0; i < 32; ++i) xorKey[i] = 0xA55A0123u + static_cast<uint32_t>(i);
      NativeFix::RfsCache::Sse2Xor128Bytes(xorBuf, xorKey);
      NativeFix::RfsCache::Sse2Xor128Bytes(xorBuf, xorKey);
      Check(xorBuf[0] == 0 && xorBuf[127] == 127, "Sse2Xor128Bytes round-trip matches involution");

      std::cout << "PASS ModernizationUnitTests: ComputeDisplayScale, WarFrameGovernor, Frustum, FlatDwordMap, SRC1/SRC2, SynaptixThreadPool, FrameArena, RfsCache\n";
    }
    // --- Wave 2 Seven-Mod Client Suites ---
    EtherAtlasTests::RunEtherAtlasAndIconTests(io, [](bool cond, const char* label) { Check(cond, label); });
    std::cout << "PASS EtherAtlas & NativeIconProvider: 11 regions/gutters, 9-slice math, 31-quad 1-draw-call batch, UV/sheets/bijection (0 UserCallbacks)\n";
    RunNpcButtonHookTests();
    RunBuffExtensionTests();
    RunNpcBufferTests(io, [](bool cond, const char* label) { Check(cond, label); });
    std::cout << "PASS NpcBuffer: protocol, clamp/parse, formatting, tooltip/HUD-safe anchor 720p-4K, Ether UI (0 UserCallbacks)\n";
    ItemCollectionTests::RunItemCollectionSharedTests(argv[2], [](bool cond, const char* label) { Check(cond, label); });
    ItemCollectionTests::RunItemCollectionClientTests(io, argv[2], [](bool cond, const char* label) { Check(cond, label); });
    std::cout << "PASS ItemCollection (Client): catalog determinism, CRC32, drag-drop, modal scrim/layering, key isolation, 2238-row clipper (0 UserCallbacks)\n";
    Check(AuctionHouseTests::RunAuctionHouseTests() == 0, "AuctionHouseTests");
    AuctionHouseTests::RunAuctionHouseClientUiTests(io, [](bool cond, const char* label) { Check(cond, label); });
    std::cout << "PASS AuctionHouse (Client UI): CGUIVendingWindows layout/atlas, portable clamp/link/hotkey, 64-bit currency formatting (0 UserCallbacks)\n";
    RunPartySizeExpansionTests();
    ImGui::DestroyContext();WSACleanup();return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
