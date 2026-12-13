#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <format>
#include <limits>

namespace synaptix::ui::detail
{
void BuildSocialWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                             std::span<const HotbarSlotState> hotbar, std::vector<render::UiQuadInstance>& outQuads,
                             std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));

    if (snap.rpg != nullptr && settings.showQuestLog)
    {
        const float qx = vpW - 236.0f;
        const float qy = 398.0f;
        const auto& quests = snap.rpg->Quests();
        const std::size_t shown = std::min<std::size_t>(quests.size(), 6u);
        const float qh = std::max(84.0f, 36.0f + static_cast<float>(shown) * 18.0f);
        char qbuf[48]{};
        const int qn = std::snprintf(qbuf, sizeof(qbuf), "QUESTS:%zu", quests.size());
        DrawWindowShell(snap, outQuads, hitRects, qx, qy, 220.0f, qh,
                        (qn > 0) ? std::string_view(qbuf, qn) : std::string_view("QUESTS"), 0xFFFFFFFFu);
        float rqy = qy + 28.0f;
        for (std::size_t qi = 0; qi < shown; ++qi)
        {
            const world::RpgQuestEntry& q = quests[qi];
            const std::string qline = std::format("Q#{} [{}/{}/{}] {}", q.questIndex, q.counts[0], q.counts[1],
                                                  q.counts[2], q.completed ? "DONE" : "ACT");
            UiSystem::AppendText(outQuads, qx + 8.0f, rqy, 5.5f, 8.5f, std::string_view(qline).substr(0, 34),
                                 q.completed ? 0.40f : 0.88f, q.completed ? 0.96f : 0.92f,
                                 q.completed ? 0.45f : 0.98f, 1.0f);
            rqy += 18.0f;
        }
    }

    if (!snap.pendingPartyInviter.empty())
    {
        const float pmX = vpW * 0.5f - 140.0f;
        const float pmY = 112.0f;
        DrawWindowShell(snap, outQuads, hitRects, pmX, pmY, 280.0f, 108.0f, "PARTY INVITATION", 0xFFFFFFFFu);
        const std::string invLine = std::format("{} INVITES YOU", snap.pendingPartyInviter);
        UiSystem::AppendText(outQuads, pmX + 12.0f, pmY + 34.0f, 6.0f, 9.0f, std::string_view(invLine).substr(0, 38),
                             0.96f, 0.96f, 0.98f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, pmX + 16.0f, pmY + 66.0f, 116.0f, 28.0f, "ACCEPT",
                  UiHitKind::PartyInviteAccept, snap.pendingPartyInviterIndex, false, 0.16f, 0.38f, 0.24f);
        DrawUiBtn(snap, outQuads, hitRects, pmX + 148.0f, pmY + 66.0f, 116.0f, 28.0f, "DECLINE",
                  UiHitKind::PartyInviteDecline, snap.pendingPartyInviterIndex, false, 0.36f, 0.16f, 0.18f);
    }

    if (snap.endgame != nullptr && settings.showPartyGuild)
    {
        const float px = 16.0f;
        float py = 132.0f;
        const auto& party = snap.endgame->PartyMembers();
        if (!party.empty())
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, px, py, 196.0f,
                                          18.0f + static_cast<float>(party.size()) * 20.0f, 8.0f, 1.0f, 1.0f, 1.0f,
                                          0.90f, 0.04f, 0.06f, 0.10f, 0.82f);
            UiSystem::AppendText(outQuads, px + 8.0f, py + 4.0f, 6.0f, 8.0f, "PARTY", 0.70f, 0.95f, 0.80f, 1.0f);
            py += 18.0f;
            for (const world::PartyMemberState& m : party)
            {
                UiSystem::AppendText(outQuads, px + 8.0f, py, 6.0f, 8.0f, m.name.empty() ? "MEM" : m.name, 0.92f,
                                     0.94f, 0.98f, 1.0f);
                UiSystem::AppendRect(outQuads, px + 92.0f, py + 2.0f, 92.0f * std::clamp(m.hpRatio, 0.0f, 1.0f), 7.0f,
                                     0.25f, 0.85f, 0.40f, 0.95f);
                py += 20.0f;
            }
        }
    }

    if (settings.showSkillForce)
    {
        float skX = 0.0f;
        float skY = 0.0f;
        WindowPos(settings, 9u, 24.0f, 376.0f, 244.0f, 212.0f, vpW, vpH, skX, skY);
        DrawWindowShell(snap, outQuads, hitRects, skX, skY, 244.0f, 212.0f, "SKILL / FORCE BOOK", 9u);
        static constexpr const char* kSkillTabs[3]{"SKILL", "FORCE", "CLASS"};
        for (std::uint8_t t = 0u; t < 3u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, skX + 10.0f + static_cast<float>(t) * 76.0f, skY + 26.0f, 70.0f, 18.0f,
                      kSkillTabs[t], UiHitKind::SkillTab, t, t == settings.activeSkillTab, 0.14f, 0.18f, 0.26f);
        }
        float ry = skY + 52.0f;
        std::size_t shown = 0u;
        if (!snap.skillsUi.empty())
        {
            for (const SkillEntryUi& sk : snap.skillsUi)
            {
                if (sk.tab != settings.activeSkillTab || shown >= 4u)
                {
                    continue;
                }
                UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, skX + 10.0f, ry,
                                         30.0f, 30.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
                if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
                {
                    UiSystem::AppendIcon(outQuads, skX + 12.0f, ry + 2.0f, 26.0f, 26.0f,
                                         sk.abilityId % snap.iconAtlasCount, snap.iconGridCols, snap.iconGridRows);
                }
                const std::string line =
                    std::format("{} LV.{}", sk.name.empty() ? "SKILL" : sk.name, static_cast<unsigned>(sk.level));
                UiSystem::AppendText(outQuads, skX + 46.0f, ry + 4.0f, 5.5f, 8.5f,
                                     std::string_view(line).substr(0, 22), 0.95f, 0.95f, 0.98f, 1.0f);
                UiSystem::AppendText(outQuads, skX + 46.0f, ry + 17.0f, 5.0f, 8.0f,
                                     std::format("FP:{} CD:{:.0f}S", sk.fpCost, sk.cooldownSec), 0.65f, 0.86f, 0.98f,
                                     1.0f);
                DrawUiBtn(snap, outQuads, hitRects, skX + 190.0f, ry + 4.0f, 44.0f, 22.0f, "USE", UiHitKind::SkillEntry,
                          sk.abilityId, false, 0.16f, 0.34f, 0.48f);
                ry += 38.0f;
                ++shown;
            }
        }
        else
        {
            for (std::size_t i = 0u; i < 4u && i < hotbar.size(); ++i)
            {
                UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, skX + 10.0f, ry,
                                         30.0f, 30.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.14f, 0.18f, 0.26f, 0.92f);
                UiSystem::AppendText(outQuads, skX + 46.0f, ry + 10.0f, 5.5f, 8.5f,
                                     std::format("{} (#{})", hotbar[i].label, hotbar[i].abilityId), 0.92f, 0.94f,
                                     0.98f, 1.0f);
                DrawUiBtn(snap, outQuads, hitRects, skX + 190.0f, ry + 4.0f, 44.0f, 22.0f, "USE", UiHitKind::SkillEntry,
                          hotbar[i].abilityId, false, 0.16f, 0.34f, 0.48f);
                ry += 38.0f;
            }
        }
    }

    if (settings.showGuildWindow)
    {
        float gx = 0.0f;
        float gy = 0.0f;
        WindowPos(settings, 10u, 280.0f, 486.0f, 248.0f, 184.0f, vpW, vpH, gx, gy);
        DrawWindowShell(snap, outQuads, hitRects, gx, gy, 248.0f, 184.0f, "GUILD WINDOW", 10u);
        static constexpr const char* kGuildTabs[6]{"INFO", "MEM", "ALLY", "RANK", "ELEC", "NPC"};
        for (std::uint8_t t = 0u; t < 6u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, gx + 8.0f + static_cast<float>(t) * 39.0f, gy + 26.0f, 36.0f, 18.0f,
                      kGuildTabs[t], UiHitKind::GuildTab, t, t == settings.activeGuildTab, 0.14f, 0.18f, 0.26f);
        }
        if (settings.activeGuildTab == 3u)
        {
            UiSystem::AppendText(outQuads, gx + 12.0f, gy + 56.0f, 5.5f, 8.5f, "GUILD RANKINGS (TOP)", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, gx + 12.0f, gy + 78.0f, 5.5f, 8.5f,
                                 std::format("#1 {} (GR.{})",
                                             (snap.guildUi != nullptr && !snap.guildUi->guildName.empty())
                                                 ? snap.guildUi->guildName
                                                 : "SYNAPTIX",
                                             (snap.guildUi != nullptr) ? static_cast<unsigned>(snap.guildUi->grade)
                                                                       : 1u),
                                 0.88f, 0.94f, 0.98f, 1.0f);
        }
        else if (settings.activeGuildTab == 4u)
        {
            UiSystem::AppendText(outQuads, gx + 12.0f, gy + 56.0f, 5.5f, 8.5f, "GUILD MASTER ELECTION", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, gx + 12.0f, gy + 136.0f, 224.0f, 26.0f, "VOTE GUILD MASTER",
                      UiHitKind::GuildExtVote, 0u, false, 0.16f, 0.38f, 0.24f);
        }
        else if (settings.activeGuildTab == 5u)
        {
            UiSystem::AppendText(outQuads, gx + 12.0f, gy + 56.0f, 5.5f, 8.5f, "GUILD SCRAMBLE / NPC", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, gx + 12.0f, gy + 136.0f, 224.0f, 26.0f, "APPLY GUILD SCRAMBLE",
                      UiHitKind::GuildExtScramble, 0u, false, 0.24f, 0.22f, 0.44f);
        }
        else if (snap.guildUi != nullptr)
        {
            if (settings.activeGuildTab == 0u)
            {
                UiSystem::AppendText(
                    outQuads, gx + 12.0f, gy + 56.0f, 6.0f, 9.0f,
                    std::format("GUILD: {}", snap.guildUi->guildName.empty() ? "NONE" : snap.guildUi->guildName),
                    0.96f, 0.90f, 0.45f, 1.0f);
                UiSystem::AppendText(outQuads, gx + 12.0f, gy + 76.0f, 5.5f, 8.5f,
                                     std::format("MASTER: {}  GR:{}", snap.guildUi->masterName,
                                                 static_cast<unsigned>(snap.guildUi->grade)),
                                     0.88f, 0.94f, 0.98f, 1.0f);
                UiSystem::AppendText(
                    outQuads, gx + 12.0f, gy + 96.0f, 5.5f, 8.5f,
                    std::format("FUND: {}D  MEM:{}", snap.guildUi->guildDalant, snap.guildUi->members.size()), 0.76f,
                    0.92f, 0.80f, 1.0f);
            }
            else if (settings.activeGuildTab == 1u)
            {
                float myRow = gy + 54.0f;
                for (std::size_t i = 0u; i < snap.guildUi->members.size() && i < 6u; ++i)
                {
                    const GuildMemberUi& gm = snap.guildUi->members[i];
                    UiSystem::AppendRect(outQuads, gx + 12.0f, myRow + 2.0f, 6.0f, 6.0f, gm.online ? 0.25f : 0.45f,
                                         gm.online ? 0.95f : 0.45f, gm.online ? 0.35f : 0.48f, 1.0f);
                    UiSystem::AppendText(outQuads, gx + 24.0f, myRow, 5.5f, 8.5f,
                                         std::format("{} LV.{} [{}]", gm.name, static_cast<unsigned>(gm.level), gm.rank),
                                         0.92f, 0.94f, 0.98f, 1.0f);
                    myRow += 18.0f;
                }
            }
            else
            {
                UiSystem::AppendText(outQuads, gx + 12.0f, gy + 62.0f, 5.5f, 8.5f, "NO ACTIVE GUILD ALLIANCE", 0.78f,
                                     0.84f, 0.92f, 1.0f);
            }
        }
        else
        {
            UiSystem::AppendText(outQuads, gx + 12.0f, gy + 64.0f, 5.5f, 8.5f, "NOT IN A GUILD", 0.78f, 0.84f, 0.92f,
                                 1.0f);
        }
    }

    if (settings.showBuddyList)
    {
        float bdX = 0.0f;
        float bdY = 0.0f;
        WindowPos(settings, 11u, vpW - 472.0f, 192.0f, 224.0f, 206.0f, vpW, vpH, bdX, bdY);
        DrawWindowShell(snap, outQuads, hitRects, bdX, bdY, 224.0f, 206.0f, "BUDDY LIST", 11u);
        float byRow = bdY + 30.0f;
        for (std::size_t i = 0u; i < snap.buddiesUi.size() && i < 6u; ++i)
        {
            const BuddyEntryUi& b = snap.buddiesUi[i];
            const bool sel = (i == settings.selectedBuddyIdx);
            if (sel)
            {
                UiSystem::AppendRect(outQuads, bdX + 8.0f, byRow - 2.0f, 208.0f, 20.0f, 0.20f, 0.30f, 0.48f, 0.88f);
            }
            UiSystem::AppendRect(outQuads, bdX + 12.0f, byRow + 4.0f, 6.0f, 6.0f, b.online ? 0.25f : 0.45f,
                                 b.online ? 0.95f : 0.45f, b.online ? 0.35f : 0.48f, 1.0f);
            UiSystem::AppendText(outQuads, bdX + 24.0f, byRow + 2.0f, 5.5f, 8.5f,
                                 std::format("{} LV.{} {}", b.name, static_cast<unsigned>(b.level), b.location),
                                 b.online ? 0.95f : 0.65f, b.online ? 0.96f : 0.68f, b.online ? 0.98f : 0.72f, 1.0f);
            hitRects.push_back(
                UiHitRect{bdX + 8.0f, byRow - 2.0f, 208.0f, 20.0f, UiHitKind::BuddyRow, static_cast<std::uint32_t>(i)});
            byRow += 22.0f;
        }
        DrawUiBtn(snap, outQuads, hitRects, bdX + 12.0f, bdY + 170.0f, 94.0f, 24.0f, "WHISPER", UiHitKind::BuddyWhisper,
                  0u, false, 0.16f, 0.34f, 0.48f);
        DrawUiBtn(snap, outQuads, hitRects, bdX + 118.0f, bdY + 170.0f, 94.0f, 24.0f, "REMOVE", UiHitKind::BuddyRemove,
                  0u, false, 0.36f, 0.16f, 0.18f);
    }

    if (settings.showMailBox)
    {
        float mlX = 0.0f;
        float mlY = 0.0f;
        WindowPos(settings, 12u, vpW - 472.0f, 410.0f, 224.0f, 202.0f, vpW, vpH, mlX, mlY);
        DrawWindowShell(snap, outQuads, hitRects, mlX, mlY, 224.0f, 202.0f, "MAIL / POST", 12u);
        DrawUiBtn(snap, outQuads, hitRects, mlX + 10.0f, mlY + 26.0f, 98.0f, 18.0f, "INBOX", UiHitKind::MailTab, 0u,
                  settings.activeMailTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, mlX + 116.0f, mlY + 26.0f, 98.0f, 18.0f, "COMPOSE", UiHitKind::MailTab, 1u,
                  settings.activeMailTab == 1u, 0.14f, 0.18f, 0.26f);
        if (settings.activeMailTab == 0u)
        {
            float mrY = mlY + 52.0f;
            for (std::size_t i = 0u; i < snap.mailsUi.size() && i < 5u; ++i)
            {
                const MailEntryUi& m = snap.mailsUi[i];
                const bool sel = (i == settings.selectedMailIdx);
                if (sel)
                {
                    UiSystem::AppendRect(outQuads, mlX + 8.0f, mrY - 2.0f, 208.0f, 20.0f, 0.20f, 0.30f, 0.48f, 0.88f);
                }
                UiSystem::AppendText(outQuads, mlX + 12.0f, mrY + 2.0f, 5.5f, 8.5f,
                                     std::format("{}{}: {}", m.unread ? "[N] " : "", m.sender, m.subject), 0.94f,
                                     0.95f, 0.98f, 1.0f);
                hitRects.push_back(UiHitRect{mlX + 8.0f, mrY - 2.0f, 208.0f, 20.0f, UiHitKind::MailRow,
                                              static_cast<std::uint32_t>(i)});
                mrY += 22.0f;
            }
            DrawUiBtn(snap, outQuads, hitRects, mlX + 12.0f, mlY + 168.0f, 94.0f, 24.0f, "CLAIM", UiHitKind::MailClaim,
                      0u, false, 0.16f, 0.38f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, mlX + 118.0f, mlY + 168.0f, 94.0f, 24.0f, "DELETE",
                      UiHitKind::MailDelete, 0u, false, 0.36f, 0.16f, 0.18f);
        }
        else
        {
            UiSystem::AppendText(outQuads, mlX + 12.0f, mlY + 56.0f, 5.5f, 8.5f, "TO: <TARGET PLAYER>", 0.85f, 0.92f,
                                 0.98f, 1.0f);
            UiSystem::AppendText(outQuads, mlX + 12.0f, mlY + 78.0f, 5.5f, 8.5f, "SUBJ: TRADE / GREETING", 0.85f,
                                 0.92f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, mlX + 12.0f, mlY + 168.0f, 200.0f, 24.0f, "SEND MAIL",
                      UiHitKind::MailSend, 0u, false, 0.16f, 0.38f, 0.24f);
        }
    }

    if (settings.open)
    {
        float opX = 0.0f;
        float opY = 0.0f;
        WindowPos(settings, 13u, vpW * 0.5f - 124.0f, vpH * 0.5f - 96.0f, 248.0f, 192.0f, vpW, vpH, opX, opY);
        DrawWindowShell(snap, outQuads, hitRects, opX, opY, 248.0f, 192.0f, "OPTIONS & MACRO", 13u);
        DrawUiBtn(snap, outQuads, hitRects, opX + 10.0f, opY + 26.0f, 110.0f, 18.0f, "OPTIONS", UiHitKind::OptionsTab,
                  0u, settings.activeOptionsTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, opX + 128.0f, opY + 26.0f, 110.0f, 18.0f, "MACRO", UiHitKind::OptionsTab,
                  1u, settings.activeOptionsTab == 1u, 0.14f, 0.18f, 0.26f);
        if (settings.activeOptionsTab == 0u)
        {
            DrawUiBtn(snap, outQuads, hitRects, opX + 12.0f, opY + 54.0f, 224.0f, 22.0f,
                      settings.showNameplates ? "NAMEPLATES: ON" : "NAMEPLATES: OFF", UiHitKind::OptionsToggle, 0u,
                      settings.showNameplates, 0.16f, 0.26f, 0.36f);
            DrawUiBtn(snap, outQuads, hitRects, opX + 12.0f, opY + 82.0f, 224.0f, 22.0f,
                      settings.showMinimap ? "MINIMAP: ON" : "MINIMAP: OFF", UiHitKind::OptionsToggle, 1u,
                      settings.showMinimap, 0.16f, 0.26f, 0.36f);
            UiSystem::AppendText(
                outQuads, opX + 12.0f, opY + 116.0f, 5.5f, 8.5f,
                std::format("MASTER VOL: {}%", static_cast<int>(settings.masterVolume * 100.0f + 0.5f)), 0.92f, 0.94f,
                0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, opX + 168.0f, opY + 110.0f, 30.0f, 20.0f, "-",
                      UiHitKind::OptionsSliderDelta, 0u, false, 0.26f, 0.20f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, opX + 204.0f, opY + 110.0f, 30.0f, 20.0f, "+",
                      UiHitKind::OptionsSliderDelta, 1u, false, 0.16f, 0.34f, 0.24f);
            UiSystem::AppendText(outQuads, opX + 12.0f, opY + 144.0f, 5.5f, 8.5f,
                                 std::format("SFX VOL: {}%", static_cast<int>(settings.sfxVolume * 100.0f + 0.5f)),
                                 0.92f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, opX + 168.0f, opY + 138.0f, 30.0f, 20.0f, "-",
                      UiHitKind::OptionsSliderDelta, 2u, false, 0.26f, 0.20f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, opX + 204.0f, opY + 138.0f, 30.0f, 20.0f, "+",
                      UiHitKind::OptionsSliderDelta, 3u, false, 0.16f, 0.34f, 0.24f);
        }
        else
        {
            // CGUIMacroBehavior (sub_714140) / CGUIMacroPotion (sub_715D20) / CGUIMacroChatting (sub_714FA0).
            static constexpr const char* kMacroGroups[3]{"BHV", "POT", "CHT"};
            for (std::uint32_t g = 0u; g < 3u; ++g)
            {
                const float mySlot = opY + 52.0f + static_cast<float>(g) * 44.0f;
                UiSystem::AppendText(outQuads, opX + 12.0f, mySlot, 5.0f, 8.0f,
                                     std::format("{} MACRO #{} (SEL:{})", kMacroGroups[g], g + 1u,
                                                 static_cast<unsigned>(settings.selectedMacroSlot)),
                                     0.92f, 0.94f, 0.98f, 1.0f);
                for (std::uint32_t s = 0u; s < 3u; ++s)
                {
                    const std::uint32_t bindIdx = g * 3u + s;
                    const bool isSel = (settings.selectedMacroSlot == bindIdx);
                    DrawUiBtn(snap, outQuads, hitRects, opX + 12.0f + static_cast<float>(s) * 54.0f, mySlot + 12.0f,
                              50.0f, 22.0f, std::format("{}{}", kMacroGroups[g][0], s + 1u), UiHitKind::MacroSlotBind,
                              bindIdx, isSel, 0.16f, 0.22f, 0.34f);
                }
                DrawUiBtn(snap, outQuads, hitRects, opX + 180.0f, mySlot + 12.0f, 56.0f, 22.0f, "RUN",
                          UiHitKind::MacroRun, g, false, 0.16f, 0.34f, 0.48f);
            }
        }
    }
}
} // namespace synaptix::ui::detail

namespace synaptix::ui
{
// CMacroSystem chat/macro/hotkey command parser (RF_Online_415.bin.c sub_5A4A30: B0, F1, F2, S1..S3, "[%s] %s").
MacroCommandParseResult UiSystem::ParseMacroSystemCommand(std::string_view rawCommand, std::string_view speakerName)
{
    MacroCommandParseResult out{};
    const auto trimSpaces = [](std::string_view sv) noexcept -> std::string_view
    {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        {
            sv.remove_prefix(1u);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        {
            sv.remove_suffix(1u);
        }
        return sv;
    };

    std::string_view trimmed = trimSpaces(rawCommand);
    if (!trimmed.empty() && trimmed.front() == '/')
    {
        trimmed.remove_prefix(1u);
    }
    if (trimmed.size() < 2u)
    {
        return out;
    }

    const char c0 = static_cast<char>(std::toupper(static_cast<unsigned char>(trimmed[0])));
    const char c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(trimmed[1])));
    if (trimmed.size() > 2u && trimmed[2] != ' ' && trimmed[2] != '\t' && trimmed[2] != ':')
    {
        return out;
    }

    std::uint8_t channel = 0u;
    if (c0 == 'B' && c1 == '0')
    {
        channel = 1u; // Normal / Basic macro
    }
    else if (c0 == 'F' && c1 == '1')
    {
        channel = 2u; // Party macro
    }
    else if (c0 == 'F' && c1 == '2')
    {
        channel = 3u; // Guild macro
    }
    else if (c0 == 'S' && c1 == '1')
    {
        channel = 4u; // Whisper / Shout 1
    }
    else if (c0 == 'S' && c1 == '2')
    {
        channel = 5u; // System / Shout 2
    }
    else if (c0 == 'S' && c1 == '3')
    {
        channel = 6u; // Race / Nation shout
    }
    else
    {
        return out;
    }

    std::string_view body = trimmed.substr(2u);
    while (!body.empty() && (body.front() == ' ' || body.front() == '\t' || body.front() == ':'))
    {
        body.remove_prefix(1u);
    }
    body = trimSpaces(body);

    out.valid = true;
    out.prefixTag.push_back(c0);
    out.prefixTag.push_back(c1);
    out.channel = channel;
    out.formattedLine = std::format("[{}] {}", speakerName, body);
    return out;
}

// CPostBoard mail send validation with 100-dalant postage fee (RF_Online_415.bin.c sub_4838B0).
bool UiSystem::ValidatePostBoardSend(std::string_view recipient, std::string_view subject,
                                     std::uint64_t attachedDalant, std::uint64_t playerDalant) noexcept
{
    const auto hasNonSpace = [](std::string_view sv) noexcept -> bool
    {
        return std::any_of(sv.begin(), sv.end(),
                           [](unsigned char ch) noexcept { return ch > static_cast<unsigned char>(' '); });
    };
    if (!hasNonSpace(recipient) || !hasNonSpace(subject))
    {
        return false;
    }

    constexpr std::uint64_t kPostageFee = 100u;
    if (attachedDalant > std::numeric_limits<std::uint64_t>::max() - kPostageFee)
    {
        return false;
    }
    return playerDalant >= (attachedDalant + kPostageFee);
}

// CTradeBoard lock & dual-confirm state evaluation (RF_Online_415.bin.c sub_4B2F80).
TradeBoardLockStatus UiSystem::EvaluateTradeBoardLock(bool selfLocked, bool partnerLocked,
                                                      std::uint32_t stagedItemCount) noexcept
{
    TradeBoardLockStatus out{};
    out.canLock = (stagedItemCount > 0u) || !selfLocked;
    out.canConfirm = selfLocked && partnerLocked;
    if (out.canConfirm)
    {
        out.reason = "READY TO CONFIRM";
    }
    else if (selfLocked && !partnerLocked)
    {
        out.reason = "WAITING FOR PARTNER LOCK";
    }
    else if (stagedItemCount == 0u)
    {
        out.reason = "NO STAGED ITEMS";
    }
    else
    {
        out.reason = "LOCK TRADE TO PROCEED";
    }
    return out;
}

// CChatBlockList BlockData.dat loader (RF_Online_415.bin.c sub_4C52B0 .c:240538 / sub_4C5730 .c:240688).
// Supports both native binary BlockData.dat (uint32 count <= 50 + N * 40-byte records) and newline-delimited text.
std::vector<std::string> UiSystem::ParseChatBlockDataDat(std::string_view datText)
{
    constexpr std::size_t kMaxBlockedNames = 50u;
    std::vector<std::string> names;
    if (datText.empty())
    {
        return names;
    }

    const auto pushUnique = [&](std::string_view raw)
    {
        while (!raw.empty() &&
               (raw.front() == ' ' || raw.front() == '\t' || raw.front() == '\r' || raw.front() == '\n'))
        {
            raw.remove_prefix(1u);
        }
        while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r' || raw.back() == '\n'))
        {
            raw.remove_suffix(1u);
        }
        if (raw.empty() || raw.front() == '#' || raw.front() == ';' || names.size() >= kMaxBlockedNames)
        {
            return;
        }
        for (const std::string& existing : names)
        {
            if (existing == raw)
            {
                return;
            }
        }
        names.emplace_back(raw);
    };

    if (datText.size() >= 4u)
    {
        const std::uint32_t b0 = static_cast<std::uint8_t>(datText[0]);
        const std::uint32_t b1 = static_cast<std::uint8_t>(datText[1]);
        const std::uint32_t b2 = static_cast<std::uint8_t>(datText[2]);
        const std::uint32_t b3 = static_cast<std::uint8_t>(datText[3]);
        const std::uint32_t count = b0 | (b1 << 8u) | (b2 << 16u) | (b3 << 24u);
        if (count <= kMaxBlockedNames && datText.size() == 4u + static_cast<std::size_t>(count) * 40u)
        {
            for (std::uint32_t i = 0u; i < count; ++i)
            {
                const std::string_view rec = datText.substr(4u + static_cast<std::size_t>(i) * 40u, 32u);
                const std::size_t nul = rec.find('\0');
                pushUnique(nul == std::string_view::npos ? rec : rec.substr(0u, nul));
            }
            return names;
        }
    }

    std::size_t pos = 0u;
    while (pos < datText.size() && names.size() < kMaxBlockedNames)
    {
        const std::size_t nl = datText.find('\n', pos);
        const std::string_view line =
            (nl == std::string_view::npos) ? datText.substr(pos) : datText.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? datText.size() : (nl + 1u);
        pushUnique(line);
    }
    return names;
}

// Chat 10-slot deduplicated MRU history (RF_Online_415.bin.c sub_437DD0 .c:161824;
// chat dispatch sub_438790 .c:162081, timestamp formatter sub_437930 .c:161665).
void UiSystem::PushChatMruHistory(std::vector<std::string>& mru, std::string_view line)
{
    constexpr std::size_t kMaxMruSlots = 10u;
    constexpr std::size_t kMaxLineBytes = 255u;
    if (line.empty())
    {
        return;
    }
    const std::string_view clipped = line.substr(0u, kMaxLineBytes);
    for (const std::string& entry : mru)
    {
        if (entry == clipped)
        {
            return;
        }
    }
    while (mru.size() >= kMaxMruSlots)
    {
        mru.erase(mru.begin());
    }
    mru.emplace_back(clipped);
}

// CNoticeBoard 59-byte chunk splitter (RF_Online_415.bin.c sub_45E960 .c:182653: 0x3B-byte segments).
std::vector<std::string> UiSystem::SplitNoticeBoardChunks(std::string_view text)
{
    constexpr std::size_t kNoticeChunkBytes = 59u;
    std::vector<std::string> chunks;
    std::size_t pos = 0u;
    while (pos < text.size())
    {
        const std::size_t take = std::min(kNoticeChunkBytes, text.size() - pos);
        chunks.emplace_back(text.substr(pos, take));
        pos += take;
    }
    return chunks;
}
} // namespace synaptix::ui
