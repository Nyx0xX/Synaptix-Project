#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace synaptix::ui::detail
{
void BuildPoliticsAndEventWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                                        std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));

    // 5. Politics / Events / Help (Patriarch* sub_717DC0/sub_719BE0/sub_728330/sub_72F360/sub_727740/sub_7270A0/sub_7291A0/sub_725AB0/sub_7311B0 + CGUIEventWindow sub_6C1080)
    if (settings.showPoliticsExt)
    {
        const float px = std::min(602.0f, vpW - 296.0f);
        const float py = 136.0f;
        const PatriarchConsoleUi& pc = snap.wave8.patriarchConsole;
        DrawWindowShell(snap, outQuads, hitRects, px, py, 286.0f, 234.0f, "POLITICS / PATRIARCH / EVENT", 30u);
        static constexpr const char* kTabs[5]{"REG", "TAX", "SHOUT", "VICE", "EVENT"};
        for (std::uint8_t t = 0u; t < 5u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, px + 8.0f + static_cast<float>(t) * 54.0f, py + 26.0f, 50.0f, 18.0f,
                      kTabs[t], UiHitKind::PoliticsExtTab, t, t == settings.activePoliticsTab, 0.14f, 0.18f, 0.26f);
        }
        const std::uint8_t tab = settings.activePoliticsTab % 5u;
        if (tab == 0u)
        {
            // Patriarch registration, guild search & pledge (sub_717DC0 / sub_719BE0 / sub_725AB0).
            UiSystem::AppendText(outQuads, px + 12.0f, py + 54.0f, 5.5f, 8.5f,
                                 std::format("REG FEE: {}D  ARCHON: {}", pc.regFeeDalant,
                                             snap.currentPatriarchName.empty() ? "NONE" : snap.currentPatriarchName),
                                 0.96f, 0.88f, 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, px + 12.0f, py + 74.0f, 5.5f, 8.5f,
                                 std::format("GUILD: {}", pc.guildSearchQuery.empty() ? "<ANY>" : pc.guildSearchQuery)
                                     .substr(0, 40),
                                 0.88f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 262.0f, 24.0f, "SUBMIT PLEDGE",
                      UiHitKind::PatriarchAction, 0u, false, 0.16f, 0.34f, 0.48f);
        }
        else if (tab == 1u)
        {
            // Patriarch 5-tier tax breakdown (sub_728330 / sub_72F360).
            UiSystem::AppendText(outQuads, px + 12.0f, py + 54.0f, 5.5f, 8.5f,
                                 std::format("RACE TAX: {}% (5-TIER SPLIT)", static_cast<unsigned>(snap.currentTaxRate)),
                                 0.96f, 0.88f, 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, px + 12.0f, py + 76.0f, 5.0f, 8.0f,
                                 std::format("T1:{}% T2:{}% T3:{}% T4:{}% T5:{}%",
                                             static_cast<unsigned>(pc.taxTiers[0]),
                                             static_cast<unsigned>(pc.taxTiers[1]),
                                             static_cast<unsigned>(pc.taxTiers[2]),
                                             static_cast<unsigned>(pc.taxTiers[3]),
                                             static_cast<unsigned>(pc.taxTiers[4])),
                                 0.88f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 262.0f, 24.0f, "APPLY TAX TIERS",
                      UiHitKind::PatriarchAction, 1u, false, 0.16f, 0.36f, 0.24f);
        }
        else if (tab == 2u)
        {
            // Patriarch broadcast shout & sanction (sub_727740 / sub_7270A0).
            UiSystem::AppendText(outQuads, px + 12.0f, py + 54.0f, 5.5f, 8.5f,
                                 std::format("SHOUT: {}", pc.shoutDraft.empty() ? "<DRAFT>" : pc.shoutDraft)
                                     .substr(0, 42),
                                 0.94f, 0.95f, 0.98f, 1.0f);
            UiSystem::AppendText(outQuads, px + 12.0f, py + 76.0f, 5.5f, 8.5f,
                                 std::format("SANCTION: {}", pc.sanctionTarget.empty() ? "<NONE>" : pc.sanctionTarget)
                                     .substr(0, 42),
                                 0.96f, 0.62f, 0.52f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 128.0f, 24.0f, "SHOUT",
                      UiHitKind::PatriarchAction, 2u, false, 0.16f, 0.34f, 0.48f);
            DrawUiBtn(snap, outQuads, hitRects, px + 146.0f, py + 158.0f, 128.0f, 24.0f, "SANCTION",
                      UiHitKind::PatriarchAction, 3u, false, 0.42f, 0.18f, 0.18f);
        }
        else if (tab == 3u)
        {
            // Vice-Patriarch nomination & committee (sub_7291A0 / sub_7311B0).
            UiSystem::AppendText(outQuads, px + 12.0f, py + 54.0f, 5.5f, 8.5f, "VICE-PATRIARCH NOMINATION", 0.96f,
                                 0.88f, 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, px + 12.0f, py + 76.0f, 5.5f, 8.5f,
                                 std::format("NOMINEE: {}", pc.nomineeName.empty() ? "<SELECT>" : pc.nomineeName)
                                     .substr(0, 42),
                                 0.88f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 262.0f, 24.0f, "NOMINATE VICE",
                      UiHitKind::PatriarchAction, 4u, false, 0.24f, 0.28f, 0.48f);
        }
        else
        {
            // CGUIEventWindow (RF_Online_415.bin.c sub_6C1080).
            UiSystem::AppendText(outQuads, px + 12.0f, py + 54.0f, 5.5f, 8.5f, "ACTIVE EVENT NOTICE", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            const std::string_view evMsg =
                snap.eventNoticeText.empty() ? std::string_view("NO ACTIVE SERVER EVENT") : snap.eventNoticeText;
            UiSystem::AppendText(outQuads, px + 12.0f, py + 76.0f, 5.5f, 8.5f, evMsg.substr(0, 42), 0.90f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 158.0f, 262.0f, 24.0f, "OPEN EVENT DETAILS",
                      UiHitKind::PatriarchAction, 5u, false, 0.16f, 0.34f, 0.48f);
        }
        static constexpr const char* kBtn[5]{"REGISTER CANDIDACY", "CAST RACE VOTE", "SEND ARCHON SHOUT",
                                             "COMMITTEE VOTE", "BATTLE / EVENT INFO"};
        DrawUiBtn(snap, outQuads, hitRects, px + 12.0f, py + 194.0f, 262.0f, 26.0f, kBtn[tab],
                  UiHitKind::PoliticsExtExecute, tab, false, 0.24f, 0.22f, 0.44f);
    }

    // 6. CEventBoard event notification queue (RF_Online_415.bin.c sub_497D60 .c:215156, sub_497FD0 .c:215230,
    //    sub_494840 .c:213142, sub_494E80 .c:213409, sub_493BC0 .c:212659, sub_493B50 .c:212641).
    if (!snap.wave11.eventQueue.empty())
    {
        const float evX = std::min(602.0f, vpW - 296.0f);
        const float evY = 382.0f;
        DrawWindowShell(snap, outQuads, hitRects, evX, evY, 286.0f, 152.0f, "EVENT QUEUE", 0xFFFFFFFFu);
        UiSystem::AppendText(outQuads, evX + 12.0f, evY + 28.0f, 5.2f, 8.2f,
                             std::format("PENDING EVENTS: {}", snap.wave11.eventQueue.size()), 0.96f, 0.88f, 0.42f,
                             1.0f);
        float rowY = evY + 46.0f;
        for (std::size_t i = 0u; i < snap.wave11.eventQueue.size() && i < 4u; ++i)
        {
            const EventQueueItemUi& item = snap.wave11.eventQueue[i];
            UiSystem::AppendRect(outQuads, evX + 10.0f, rowY - 2.0f, 266.0f, 22.0f, 0.12f, 0.16f, 0.24f, 0.88f);
            const std::string_view lbl = item.label.empty() ? std::string_view("EVENT") : std::string_view(item.label);
            const std::string line =
                std::format("[F{}] #{} {}", static_cast<unsigned>(item.flag), item.eventId, lbl.substr(0, 22));
            UiSystem::AppendText(outQuads, evX + 14.0f, rowY + 3.0f, 5.2f, 8.2f, std::string_view(line).substr(0, 42),
                                 0.92f, 0.95f, 0.99f, 1.0f);
            rowY += 25.0f;
        }
    }
}
} // namespace synaptix::ui::detail

namespace synaptix::ui
{
// CResurrectionEvent resurrection countdown prompt (RF_Online_415.bin.c sub_494070 .c:212839).
std::string UiSystem::FormatResurrectionPrompt(std::uint32_t remainingSec)
{
    if (remainingSec == 0u)
    {
        return "RESURRECT AT BASE NOW?";
    }
    if (remainingSec >= 60u)
    {
        const std::uint32_t mins = remainingSec / 60u;
        const std::uint32_t secs = remainingSec % 60u;
        return std::format("RESURRECT IN {}M {}S?", mins, secs);
    }
    return std::format("RESURRECT IN {}S?", remainingSec);
}

// GUI::GuildFindDialogBox case-insensitive guild/master search filter (RF_Online_415.bin.c sub_72DFB0).
std::vector<GuildFindEntryUi> UiSystem::FilterGuildFindEntries(std::span<const GuildFindEntryUi> entries,
                                                               std::string_view query)
{
    std::vector<GuildFindEntryUi> out;
    out.reserve(entries.size());
    if (query.empty())
    {
        out.assign(entries.begin(), entries.end());
        return out;
    }

    const auto containsCaseInsensitive = [](std::string_view haystack, std::string_view needle) noexcept -> bool
    {
        const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                                    [](char lhs, char rhs) noexcept
                                    {
                                        return std::tolower(static_cast<unsigned char>(lhs)) ==
                                               std::tolower(static_cast<unsigned char>(rhs));
                                    });
        return it != haystack.end();
    };

    for (const GuildFindEntryUi& entry : entries)
    {
        if (containsCaseInsensitive(entry.guildName, query) || containsCaseInsensitive(entry.masterName, query))
        {
            out.push_back(entry);
        }
    }
    return out;
}

// CJournalBoard quest/journal progress entry formatter (RF_Online_415.bin.c sub_49B3E0).
std::string UiSystem::FormatJournalBoardEntry(std::string_view title, std::uint32_t kills, std::uint32_t targetKills,
                                              bool completed)
{
    const std::string_view displayTitle = title.empty() ? std::string_view("QUEST") : title;
    return std::format("{} [{}/{}] {}", displayTitle, kills, targetKills, completed ? "DONE" : "ACTIVE");
}
} // namespace synaptix::ui
