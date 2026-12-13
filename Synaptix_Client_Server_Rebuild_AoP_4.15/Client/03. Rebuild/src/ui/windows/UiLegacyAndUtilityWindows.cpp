#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <format>

namespace synaptix::ui
{
// CBoardManager layout & 0x400..0x520 / 0x1200 router (RF_Online_415.bin.c sub_4F7160 / sub_4F87A0 / sub_5391F0 / sub_5382B0).
BoardManagerMsgResult UiSystem::RouteBoardManagerMessage(std::uint16_t msgId) noexcept
{
    BoardManagerMsgResult res{};
    res.msgId = msgId;
    if (msgId >= 0x400u && msgId <= 0x520u)
    {
        res.handled = true;
        res.targetBoardId = static_cast<std::uint8_t>((msgId - 0x400u) & 0x1Fu);
        res.openRequested = ((msgId & 1u) == 0u);
    }
    else if (msgId == 0x1200u)
    {
        res.handled = true;
        res.targetBoardId = 32u;
        res.openRequested = true;
    }
    return res;
}

// CQBI_Manager UI target resolver (RF_Online_415.bin.c sub_424D20).
QbiTargetPointUi UiSystem::ResolveQbiUiTarget(std::uint16_t targetId, std::uint32_t viewportWidth,
                                                std::uint32_t viewportHeight) noexcept
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1u, viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1u, viewportHeight));
    QbiTargetPointUi pt{};
    pt.targetId = targetId;
    pt.found = true;
    switch (targetId)
    {
    case 0u: pt.centerX = vpW - 140.0f; pt.centerY = vpH * 0.5f; break;         // Inventory
    case 1u: pt.centerX = 160.0f; pt.centerY = vpH * 0.45f; break;              // Quest
    case 2u: pt.centerX = vpW - 96.0f; pt.centerY = 88.0f; break;               // Minimap
    case 3u: pt.centerX = vpW * 0.5f - 180.0f; pt.centerY = vpH * 0.45f; break; // CharSheet / Equip
    case 4u: pt.centerX = vpW * 0.5f; pt.centerY = vpH - 40.0f; break;          // Hotbar
    case 63u: pt.centerX = vpW * 0.5f + 160.0f; pt.centerY = vpH * 0.45f; break;// SkillForce
    default: pt.found = false; break;
    }
    return pt;
}

// CKeyMapMgr default 7-category keymap & KeyMap INI loader (RF_Online_415.bin.c sub_54B510).
std::vector<KeyMapBindingUi> UiSystem::LoadKeyMapIniOrDefault(std::string_view iniText)
{
    std::vector<KeyMapBindingUi> bindings{
        {0u, "MOVE_FORWARD", 'W', false, false, false},
        {1u, "ATTACK_TARGET", ' ', false, false, false},
        {2u, "HOTBAR_1", 0x70u, false, false, false}, // VK_F1
        {3u, "TOGGLE_INVENTORY", 'I', false, false, false},
        {4u, "TOGGLE_CHAT", 0x0Du, false, false, false}, // VK_RETURN
        {5u, "CAM_RESET", 0x24u, false, false, false}, // VK_HOME
        {6u, "TOGGLE_OPTIONS", 'O', false, false, false},
    };
    std::uint8_t curCat = 0u;
    std::size_t pos = 0u;
    while (pos < iniText.size())
    {
        const std::size_t nl = iniText.find('\n', pos);
        std::string_view line =
            (nl == std::string_view::npos) ? iniText.substr(pos) : iniText.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? iniText.size() : (nl + 1u);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1u);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']')
        {
            if (line.find("COMBAT") != std::string_view::npos) curCat = 1u;
            else if (line.find("HOTBAR") != std::string_view::npos) curCat = 2u;
            else if (line.find("WINDOW") != std::string_view::npos) curCat = 3u;
            else if (line.find("CHAT") != std::string_view::npos) curCat = 4u;
            else if (line.find("CAMERA") != std::string_view::npos) curCat = 5u;
            else if (line.find("SYSTEM") != std::string_view::npos) curCat = 6u;
            else curCat = 0u;
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos || eq == 0u) continue;
        const std::string_view act = line.substr(0u, eq);
        const std::string_view val = line.substr(eq + 1u);
        if (val.empty()) continue;
        const std::uint16_t vk = static_cast<std::uint16_t>(static_cast<unsigned char>(val.front()));
        const bool ctrl = (val.find("CTRL") != std::string_view::npos);
        const bool alt = (val.find("ALT") != std::string_view::npos);
        const bool shift = (val.find("SHIFT") != std::string_view::npos);
        bool updated = false;
        for (KeyMapBindingUi& b : bindings)
        {
            if (b.actionName == act)
            {
                b.category = curCat;
                b.virtualKey = vk;
                b.ctrl = ctrl;
                b.alt = alt;
                b.shift = shift;
                updated = true;
                break;
            }
        }
        if (!updated)
        {
            bindings.push_back(KeyMapBindingUi{curCat, std::string(act), vk, ctrl, alt, shift});
        }
    }
    return bindings;
}

// CQBI_Processor<QBI_CURSOR_DATA> (RF_Online_415.bin.c sub_426990).
QbiProcessorEvalResult UiSystem::EvaluateQbiCursorStep(std::uint16_t cursorTargetId,
                                                       bool cursorMovedInZone) noexcept
{
    QbiProcessorEvalResult res{};
    res.targetId = cursorTargetId;
    res.completed = cursorMovedInZone;
    res.promptText = cursorMovedInZone ? "CURSOR_OK" : "MOVE_CURSOR_TO_TARGET";
    return res;
}

// CQBI_Processor<QBI_UI_DATA> (RF_Online_415.bin.c sub_4260C0).
QbiProcessorEvalResult UiSystem::EvaluateQbiUiStep(std::uint16_t uiTargetId, bool targetWindowOpen) noexcept
{
    QbiProcessorEvalResult res{};
    res.targetId = uiTargetId;
    res.completed = targetWindowOpen;
    res.promptText = targetWindowOpen ? "UI_OPENED" : "OPEN_HIGHLIGHTED_UI";
    return res;
}

// CGUIPCRoomItemWindow (RF_Online_415.bin.c sub_6DD1C0).
std::string UiSystem::FormatPcRoomItemBanner(std::string_view tierName, std::uint32_t remainMin)
{
    return std::format("PC-BANG [{}] {}M", tierName.empty() ? "STANDARD" : tierName, remainMin);
}

// CGUIHelp wrapper (RF_Online_415.bin.c sub_5CCD20).
std::string UiSystem::ResolveGuiHelpTopicText(std::uint16_t topicId)
{
    switch (topicId)
    {
    case 0u: return "CONTROLS: WASD MOVE, LMB SELECT, F1-F10 HOTBAR";
    case 1u: return "COMBAT: TAB TARGET, SPACE ATTACK, SKILL/FORCE WINDOW (S)";
    case 2u: return "MINING: EQUIP EXCAVATOR AT CRAG MINE";
    default: return std::format("HELP TOPIC #{}", topicId);
    }
}

// Localized duration formatter (RF_Online_415.bin.c sub_5C4270 .c:374412: hours/minutes/seconds).
std::string UiSystem::FormatLocalizedDuration(std::uint32_t totalSeconds)
{
    if (totalSeconds == 0u)
    {
        return {};
    }
    if (totalSeconds < 60u)
    {
        return std::format("{}s", totalSeconds);
    }
    if (totalSeconds < 3600u)
    {
        const std::uint32_t mins = totalSeconds / 60u;
        const std::uint32_t secs = totalSeconds % 60u;
        return (secs > 0u) ? std::format("{}m {}s", mins, secs) : std::format("{}m", mins);
    }
    const std::uint32_t hours = totalSeconds / 3600u;
    const std::uint32_t mins = (totalSeconds % 3600u) / 60u;
    const std::uint32_t secs = totalSeconds % 60u;
    if (mins > 0u && secs > 0u)
    {
        return std::format("{}h {}m {}s", hours, mins, secs);
    }
    if (mins > 0u)
    {
        return std::format("{}h {}m", hours, mins);
    }
    if (secs > 0u)
    {
        return std::format("{}h {}s", hours, secs);
    }
    return std::format("{}h", hours);
}
} // namespace synaptix::ui

namespace synaptix::ui::detail
{
void BuildLegacyAndUtilityWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                       std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));

    // 1. CGUIDebuggingWin live debug overlay (FPS, avgMs, p95Ms, drawCalls, entities, mapIndex, pos, pingMs, RAM, audio)
    if (settings.showDebugOverlay)
    {
        const float dx = 16.0f;
        const float dy = 132.0f;
        DrawWindowShell(snap, outQuads, hitRects, dx, dy, 286.0f, 118.0f, "DEBUG OVERLAY (F11)", 32u);
        const unsigned pingMs = (snap.mods != nullptr) ? snap.mods->PingMs() : 0u;
        const std::uint32_t entCount =
            (snap.debugStats.entities > 0u) ? snap.debugStats.entities
                                            : static_cast<std::uint32_t>(snap.visibleDense.size());
        UiSystem::AppendText(outQuads, dx + 10.0f, dy + 28.0f, 5.5f, 8.5f,
                             std::format("FPS:{:.1f} AVG:{:.2f}MS P95:{:.2f}MS", snap.fps,
                                         snap.debugStats.avgFrameMs, snap.debugStats.p95FrameMs),
                             0.70f, 0.96f, 0.78f, 1.0f);
        UiSystem::AppendText(outQuads, dx + 10.0f, dy + 46.0f, 5.5f, 8.5f,
                             std::format("DRAW:{} ENT:{} PING:{}MS", snap.debugStats.drawCalls, entCount, pingMs),
                             0.88f, 0.94f, 0.98f, 1.0f);
        UiSystem::AppendText(outQuads, dx + 10.0f, dy + 64.0f, 5.5f, 8.5f,
                             std::format("MAP:#{} ({:.1f},{:.1f},{:.1f})", snap.mapIndex, snap.localPos.x,
                                         snap.localPos.y, snap.localPos.z),
                             0.96f, 0.88f, 0.45f, 1.0f);
        UiSystem::AppendText(outQuads, dx + 10.0f, dy + 82.0f, 5.5f, 8.5f,
                             std::format("RAM:{:.1f}MB VOICES:{}", snap.debugStats.workingSetMb,
                                         snap.debugStats.audioVoices),
                             0.76f, 0.90f, 1.0f, 1.0f);
    }

    // 2. Utility & Legacy Hub (PCBang, Tools/ItemList, LCB, GameGrade/Rate, WebBoard/Pop/IDCreate)
    if (settings.showUtilityHub)
    {
        const float ux = std::min(602.0f, vpW - 296.0f);
        const float uy = 342.0f;
        DrawWindowShell(snap, outQuads, hitRects, ux, uy, 286.0f, 186.0f, "UTILITY / PCBANG / LCB", 33u);
        static constexpr const char* kTabs[5]{"PCBG", "TOOL", "LCB", "RATE", "WEB"};
        for (std::uint8_t t = 0u; t < 5u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, ux + 8.0f + static_cast<float>(t) * 54.0f, uy + 26.0f, 50.0f, 18.0f,
                      kTabs[t], UiHitKind::UtilityTab, t, t == settings.activeUtilityTab, 0.14f, 0.18f, 0.26f);
        }
        const std::uint8_t tab = settings.activeUtilityTab % 5u;
        if (tab == 0u)
        {
            UiSystem::AppendText(
                outQuads, ux + 12.0f, uy + 58.0f, 5.5f, 8.5f,
                std::format("PC-BANG: {} ({}M)",
                            snap.pcBangTierName.empty() ? "STANDARD" : snap.pcBangTierName, snap.pcBangRemainMin),
                0.96f, 0.88f, 0.42f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 148.0f, 262.0f, 26.0f, "CLAIM PC-BANG ITEM",
                      UiHitKind::UtilityExecute, 0u, false, 0.16f, 0.36f, 0.24f);
        }
        else if (tab == 1u)
        {
            // CGUIDailyToolIndexWindow (RF_Online_415.bin.c sub_750E10 / sub_750B60).
            UiSystem::AppendText(outQuads, ux + 12.0f, uy + 52.0f, 5.5f, 8.5f, "DAILY TOOL INDEX", 0.96f, 0.88f, 0.42f,
                                 1.0f);
            if (!snap.wave8.dailyToolBoxes.empty())
            {
                const std::size_t count = std::min<std::size_t>(snap.wave8.dailyToolBoxes.size(), 6u);
                for (std::size_t i = 0u; i < count; ++i)
                {
                    const DailyToolBoxUi& box = snap.wave8.dailyToolBoxes[i];
                    const float bx = ux + 12.0f + static_cast<float>(i % 3u) * 88.0f;
                    const float by = uy + 68.0f + static_cast<float>(i / 3u) * 38.0f;
                    const std::string lbl =
                        std::format("D{} {}", static_cast<unsigned>(box.dayIndex + 1u), box.claimed ? "OK" : "GET");
                    DrawUiBtn(snap, outQuads, hitRects, bx, by, 82.0f, 32.0f, lbl, UiHitKind::DailyToolClaim,
                              box.dayIndex, !box.claimed, box.claimed ? 0.14f : 0.16f, box.claimed ? 0.18f : 0.36f,
                              box.claimed ? 0.22f : 0.26f);
                }
            }
            else
            {
                DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 74.0f, 128.0f, 26.0f, "CLAIM DAY 1",
                          UiHitKind::DailyToolClaim, 0u, false, 0.16f, 0.36f, 0.24f);
            }
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 148.0f, 262.0f, 26.0f, "USE SELECTED TOOL",
                      UiHitKind::UtilityExecute, 1u, false, 0.16f, 0.34f, 0.48f);
        }
        else if (tab == 2u)
        {
            UiSystem::AppendText(
                outQuads, ux + 12.0f, uy + 58.0f, 5.5f, 8.5f,
                std::format("LCB CMDR: {}",
                            snap.lcbCommanderName.empty() ? "NONE" : snap.lcbCommanderName),
                0.96f, 0.88f, 0.42f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 148.0f, 262.0f, 26.0f, "ISSUE LCB ORDER",
                      UiHitKind::UtilityExecute, 2u, false, 0.24f, 0.22f, 0.44f);
        }
        else if (tab == 3u)
        {
            UiSystem::AppendText(outQuads, ux + 12.0f, uy + 58.0f, 5.5f, 8.5f,
                                 std::format("GRADE: 15+ | PLAYTIME: {}M", snap.playTimeMinutes), 0.88f, 0.96f,
                                 0.88f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 148.0f, 262.0f, 26.0f, "ACK FATIGUE NOTICE",
                      UiHitKind::UtilityExecute, 3u, false, 0.16f, 0.30f, 0.44f);
        }
        else
        {
            const std::string_view msg = !snap.webBoardNotice.empty()
                                             ? std::string_view(snap.webBoardNotice)
                                             : (!snap.popDialogText.empty() ? std::string_view(snap.popDialogText)
                                                                            : std::string_view("WEB BOARD & POPUP READY"));
            UiSystem::AppendText(outQuads, ux + 12.0f, uy + 58.0f, 5.5f, 8.5f, msg.substr(0, 42), 0.90f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ux + 12.0f, uy + 148.0f, 262.0f, 26.0f, "OPEN WEB BOARD",
                      UiHitKind::UtilityExecute, 4u, false, 0.16f, 0.34f, 0.48f);
        }
    }

    // 3. Network Delay Debug HUD (CGP_MainGame sub_544980)
    if (snap.wave9.netDelay.visible)
    {
        const float nx = vpW - 236.0f;
        const float ny = 172.0f;
        UiSystem::AppendRect(outQuads, nx, ny, 220.0f, 36.0f, 0.04f, 0.06f, 0.12f, 0.85f);
        UiSystem::AppendText(
            outQuads, nx + 8.0f, ny + 6.0f, 5.0f, 8.0f,
            std::format("NET DELAY: {}MS", snap.wave9.netDelay.pingMs), 0.96f, 0.88f, 0.36f, 1.0f);
        UiSystem::AppendText(
            outQuads, nx + 8.0f, ny + 20.0f, 5.0f, 8.0f,
            std::format("TX:{} B/S  RX:{} B/S", snap.wave9.netDelay.sendBytesPerSec,
                        snap.wave9.netDelay.recvBytesPerSec),
            0.70f, 0.92f, 1.0f, 1.0f);
    }

    // 4. QBI Tutorial Pointer Target Highlight (CQBI_Manager sub_424D20) & CTutorialBoard (sub_4A38F0 .c:222069 / sub_4A3C30 .c:222183)
    if (snap.wave9.activeQbiTargetId != 0xFFFFu)
    {
        const QbiTargetPointUi qpt =
            UiSystem::ResolveQbiUiTarget(snap.wave9.activeQbiTargetId, snap.viewportWidth, snap.viewportHeight);
        if (qpt.found)
        {
            const float bx = std::clamp(qpt.centerX - 18.0f, 4.0f, std::max(4.0f, vpW - 40.0f));
            const float by = std::clamp(qpt.centerY - 18.0f, 4.0f, std::max(4.0f, vpH - 40.0f));
            UiSystem::AppendRect(outQuads, bx, by, 36.0f, 36.0f, 1.0f, 0.85f, 0.15f, 0.45f);
        }
        const float tw = std::min(380.0f, vpW - 32.0f);
        const float tx = (vpW - tw) * 0.5f;
        const float ty = std::max(84.0f, vpH - 228.0f);
        DrawWindowShell(snap, outQuads, hitRects, tx, ty, tw, 64.0f, "TUTORIAL GUIDE", 0xFFFFFFFFu);
        const std::string topic = UiSystem::ResolveGuiHelpTopicText(static_cast<std::uint16_t>(snap.wave9.activeQbiTargetId % 3u));
        UiSystem::AppendText(outQuads, tx + 10.0f, ty + 28.0f, 5.5f, 8.5f, std::string_view(topic).substr(0, 56), 0.96f,
                             0.94f, 0.72f, 1.0f);
        UiSystem::AppendText(outQuads, tx + 10.0f, ty + 44.0f, 5.0f, 8.0f,
                             std::format("STEP TARGET #{} - FOLLOW HIGHLIGHT", snap.wave9.activeQbiTargetId), 0.74f,
                             0.90f, 1.0f, 1.0f);
    }

    // 5. Scrolling Notice Ticker (RF_Online_415.bin.c sub_5CCA50 .c:379201 / sub_5CC060 .c:378963)
    if (!snap.eventNoticeText.empty())
    {
        const std::vector<std::string> chunks = UiSystem::SplitNoticeBoardChunks(snap.eventNoticeText);
        if (!chunks.empty())
        {
            const float nw = std::min(vpW - 48.0f, 440.0f);
            const float nx = (vpW - nw) * 0.5f;
            const float ny = 48.0f;
            UiSystem::AppendRect(outQuads, nx - 1.0f, ny - 1.0f, nw + 2.0f, 22.0f, 0.62f, 0.48f, 0.18f, 0.82f);
            UiSystem::AppendRect(outQuads, nx, ny, nw, 20.0f, 0.06f, 0.08f, 0.14f, 0.88f);
            const std::string ticker = (chunks.size() > 1u)
                                           ? std::format("[NOTICE 1/{}] {}", chunks.size(), chunks[0])
                                           : std::format("[NOTICE] {}", chunks[0]);
            UiSystem::AppendText(outQuads, nx + 8.0f, ny + 6.0f, 5.5f, 8.5f, std::string_view(ticker).substr(0, 68),
                                 1.0f, 0.92f, 0.52f, 1.0f);
        }
    }
}
} // namespace synaptix::ui::detail
