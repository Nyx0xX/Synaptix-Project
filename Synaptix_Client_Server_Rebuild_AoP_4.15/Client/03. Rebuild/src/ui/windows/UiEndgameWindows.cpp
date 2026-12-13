#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>

namespace synaptix::ui::detail
{
void BuildEndgameWindowsQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                              std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));

    if (snap.endgame != nullptr && settings.showRaceSpecials)
    {
        const float spX = vpW * 0.5f - 150.0f;
        const float spY = 336.0f;
        const auto& mau = snap.endgame->Mau();
        const auto& ani = snap.endgame->Animus();
        const auto& sge = snap.endgame->Siege();
        const auto& min = snap.endgame->Mining();
        DrawWindowShell(snap, outQuads, hitRects, spX, spY, 300.0f, 176.0f, "RACE SPECIALS (MAU / ANIMUS / SIEGE)", 8u);
        UiSystem::AppendText(outQuads, spX + 12.0f, spY + 28.0f, 5.5f, 8.5f,
                             std::format("MAU:{}  ANI:{}  SGE:{}  TWR:{}  ORE:{}", mau.mounted ? "ON" : "OFF",
                                         ani.summoned ? "ON" : "OFF", sge.deployed ? "ON" : "OFF",
                                         snap.endgame->ActiveTowers(), min.oresExtracted),
                             0.85f, 0.94f, 0.90f, 1.0f);
        DrawUiBtn(snap, outQuads, hitRects, spX + 12.0f, spY + 50.0f, 132.0f, 28.0f,
                  mau.mounted ? "DISMOUNT MAU" : "MOUNT MAU", UiHitKind::SpecialMauToggle, 0u, mau.mounted, 0.18f,
                  0.28f, 0.44f);
        DrawUiBtn(snap, outQuads, hitRects, spX + 156.0f, spY + 50.0f, 132.0f, 28.0f,
                  ani.summoned ? "RECALL ANIMUS" : "SUMMON ANIMUS", UiHitKind::SpecialAnimusToggle, 0u, ani.summoned,
                  0.32f, 0.18f, 0.44f);
        DrawUiBtn(snap, outQuads, hitRects, spX + 12.0f, spY + 88.0f, 132.0f, 28.0f,
                  sge.deployed ? "PACK SIEGE" : "DEPLOY SIEGE", UiHitKind::SpecialSiegeToggle, 0u, sge.deployed, 0.38f,
                  0.24f, 0.14f);
        DrawUiBtn(snap, outQuads, hitRects, spX + 156.0f, spY + 88.0f, 132.0f, 28.0f, "DEPLOY TOWER",
                  UiHitKind::SpecialTowerDeploy, 0u, false, 0.18f, 0.36f, 0.28f);
        DrawUiBtn(snap, outQuads, hitRects, spX + 12.0f, spY + 126.0f, 276.0f, 30.0f,
                  min.active ? "STOP MINING" : "START MINING", UiHitKind::SpecialMineToggle, 0u, min.active, 0.28f,
                  0.32f, 0.16f);
    }

    if (snap.endgame != nullptr && settings.showChipWarHud)
    {
        const world::ChipWarState& cw = snap.endgame->ChipWar();
        const float cx = vpW * 0.5f - 165.0f;
        const float cyChip = 50.0f;
        UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, cx, cyChip, 330.0f,
                                      52.0f, 8.0f, 1.0f, 1.0f, 1.0f, 0.92f, 0.04f, 0.06f, 0.10f, 0.86f);
        const std::array<std::array<float, 3>, 3> chipColors{{{0.25f, 0.55f, 1.0f},
                                                              {0.78f, 0.30f, 0.95f},
                                                              {0.92f, 0.22f, 0.22f}}};
        const char* chipTags[3]{"BEL", "COR", "ACC"};
        for (std::size_t r = 0; r < 3; ++r)
        {
            const float bx = cx + 10.0f + static_cast<float>(r) * 106.0f;
            UiSystem::AppendText(outQuads, bx, cyChip + 6.0f, 6.0f, 8.0f, chipTags[r], 0.92f, 0.95f, 1.0f, 1.0f);
            UiSystem::AppendRect(outQuads, bx, cyChip + 18.0f, 96.0f, 10.0f, 0.12f, 0.13f, 0.16f, 0.95f);
            const float pct = std::clamp(cw.chipHpPercent[r] / 100.0f, 0.0f, 1.0f);
            UiSystem::AppendRect(outQuads, bx, cyChip + 18.0f, 96.0f * pct, 10.0f, chipColors[r][0], chipColors[r][1],
                                 chipColors[r][2], 0.95f);
        }
        char cwBuf[48]{};
        const int cn = std::snprintf(cwBuf, sizeof(cwBuf), "CW:%us HSK:%s", static_cast<unsigned>(cw.remainingSec),
                                     cw.hskActive ? "ON" : "OFF");
        if (cn > 0)
        {
            UiSystem::AppendText(outQuads, cx + 10.0f, cyChip + 34.0f, 6.0f, 8.0f, std::string_view(cwBuf, cn), 0.98f,
                                 0.86f, 0.35f, 1.0f);
        }
    }

    if (settings.showPatriarchVote)
    {
        const float patX = 280.0f;
        const float patY = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, patX, patY, 260.0f, 204.0f, "PATRIARCH & ELECTION", 14u);
        static constexpr const char* kPatTabs[3]{"CAND", "VOTE", "TAX"};
        for (std::uint8_t t = 0u; t < 3u; ++t)
        {
            DrawUiBtn(snap, outQuads, hitRects, patX + 10.0f + static_cast<float>(t) * 82.0f, patY + 26.0f, 76.0f,
                      18.0f, kPatTabs[t], UiHitKind::PatriarchTab, t, t == settings.activePatriarchTab, 0.14f, 0.18f,
                      0.26f);
        }
        if (settings.activePatriarchTab < 2u)
        {
            float cyRow = patY + 52.0f;
            for (std::size_t i = 0u; i < snap.patriarchCandidatesUi.size() && i < 4u; ++i)
            {
                const PatriarchCandidateUi& c = snap.patriarchCandidatesUi[i];
                const bool sel = (i == settings.selectedPatriarchIdx);
                if (sel)
                {
                    UiSystem::AppendRect(outQuads, patX + 8.0f, cyRow - 2.0f, 244.0f, 22.0f, 0.20f, 0.30f, 0.48f,
                                         0.88f);
                }
                UiSystem::AppendText(outQuads, patX + 12.0f, cyRow + 2.0f, 5.5f, 8.5f,
                                     std::format("#{} {} ({}V)", static_cast<unsigned>(c.rank), c.name, c.votes),
                                     0.94f, 0.95f, 0.98f, 1.0f);
                hitRects.push_back(UiHitRect{patX + 8.0f, cyRow - 2.0f, 244.0f, 22.0f,
                                             UiHitKind::PatriarchCandidateRow, static_cast<std::uint32_t>(i)});
                cyRow += 24.0f;
            }
            if (settings.activePatriarchTab == 1u)
            {
                DrawUiBtn(snap, outQuads, hitRects, patX + 12.0f, patY + 168.0f, 236.0f, 24.0f, "CAST VOTE",
                          UiHitKind::PatriarchVoteCast, 0u, false, 0.16f, 0.38f, 0.24f);
            }
        }
        else
        {
            UiSystem::AppendText(
                outQuads, patX + 12.0f, patY + 58.0f, 5.5f, 8.5f,
                std::format("ARCHON: {}", snap.currentPatriarchName.empty() ? "VACANT" : snap.currentPatriarchName),
                0.96f, 0.90f, 0.45f, 1.0f);
            UiSystem::AppendText(outQuads, patX + 12.0f, patY + 82.0f, 5.5f, 8.5f,
                                 std::format("RACE TAX: {}%", static_cast<unsigned>(snap.currentTaxRate)), 0.88f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, patX + 12.0f, patY + 110.0f, 108.0f, 24.0f, "TAX -1%",
                      UiHitKind::PatriarchTaxDelta, 0u, false, 0.26f, 0.20f, 0.24f);
            DrawUiBtn(snap, outQuads, hitRects, patX + 136.0f, patY + 110.0f, 108.0f, 24.0f, "TAX +1%",
                      UiHitKind::PatriarchTaxDelta, 1u, false, 0.16f, 0.34f, 0.24f);
        }
    }

    if (settings.showClassChange)
    {
        const float ccX = 548.0f;
        const float ccY = 136.0f;
        DrawWindowShell(snap, outQuads, hitRects, ccX, ccY, 236.0f, 186.0f, "CLASS CHANGE", 15u);
        float ccRowY = ccY + 30.0f;
        for (std::size_t i = 0u; i < snap.classChoicesUi.size() && i < 4u; ++i)
        {
            const ClassChoiceUi& cc = snap.classChoicesUi[i];
            const bool sel = (i == settings.selectedClassIdx);
            if (sel)
            {
                UiSystem::AppendRect(outQuads, ccX + 8.0f, ccRowY - 2.0f, 220.0f, 22.0f, 0.20f, 0.30f, 0.48f, 0.88f);
            }
            UiSystem::AppendText(outQuads, ccX + 12.0f, ccRowY + 2.0f, 5.5f, 8.5f,
                                 std::format("T{} {} [{}]", static_cast<unsigned>(cc.tier), cc.className, cc.classCode),
                                 0.94f, 0.95f, 0.98f, 1.0f);
            hitRects.push_back(UiHitRect{ccX + 8.0f, ccRowY - 2.0f, 220.0f, 22.0f, UiHitKind::ClassChangeRow,
                                         static_cast<std::uint32_t>(i)});
            ccRowY += 26.0f;
        }
        DrawUiBtn(snap, outQuads, hitRects, ccX + 12.0f, ccY + 150.0f, 212.0f, 24.0f, "CONFIRM CLASS",
                  UiHitKind::ClassChangeConfirm, 0u, false, 0.16f, 0.38f, 0.24f);
    }

    if (settings.showDungeonGate)
    {
        const float dngX = 548.0f;
        const float dngY = 340.0f;
        DrawWindowShell(snap, outQuads, hitRects, dngX, dngY, 228.0f, 176.0f, "DUNGEON GATE & TIMER", 16u);
        float gyRow = dngY + 30.0f;
        for (std::size_t i = 0u; i < snap.dungeonGatesUi.size() && i < 4u; ++i)
        {
            const DungeonGateUi& dg = snap.dungeonGatesUi[i];
            const bool sel = (i == settings.selectedDungeonIdx);
            if (sel)
            {
                UiSystem::AppendRect(outQuads, dngX + 8.0f, gyRow - 2.0f, 212.0f, 22.0f, 0.20f, 0.30f, 0.48f, 0.88f);
            }
            UiSystem::AppendText(outQuads, dngX + 12.0f, gyRow + 2.0f, 5.5f, 8.5f,
                                 std::format("{} LV{}+ {}S", dg.name, static_cast<unsigned>(dg.minLevel),
                                             dg.remainingSec),
                                 dg.open ? 0.88f : 0.65f, dg.open ? 0.98f : 0.65f, 0.88f, 1.0f);
            hitRects.push_back(UiHitRect{dngX + 8.0f, gyRow - 2.0f, 212.0f, 22.0f, UiHitKind::DungeonGateRow,
                                         static_cast<std::uint32_t>(i)});
            gyRow += 24.0f;
        }
        const std::uint32_t enterArg = (settings.selectedDungeonIdx < snap.dungeonGatesUi.size())
                                           ? snap.dungeonGatesUi[settings.selectedDungeonIdx].gateSerial
                                           : 0u;
        DrawUiBtn(snap, outQuads, hitRects, dngX + 12.0f, dngY + 140.0f, 204.0f, 24.0f, "ENTER DUNGEON",
                  UiHitKind::DungeonGateEnter, enterArg, false, 0.22f, 0.26f, 0.48f);
    }

    if (settings.showAutoMining)
    {
        const float mxWin = vpW - 496.0f;
        const float myWin = 192.0f;
        DrawWindowShell(snap, outQuads, hitRects, mxWin, myWin, 244.0f, 172.0f, "AUTO-MINING & REFINE", 18u);
        DrawUiBtn(snap, outQuads, hitRects, mxWin + 10.0f, myWin + 26.0f, 108.0f, 18.0f, "MINER",
                  UiHitKind::AutoMiningTab, 0u, settings.activeAutoMiningTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, mxWin + 126.0f, myWin + 26.0f, 108.0f, 18.0f, "REFINE",
                  UiHitKind::AutoMiningTab, 1u, settings.activeAutoMiningTab == 1u, 0.14f, 0.18f, 0.26f);
        if (settings.activeAutoMiningTab == 0u)
        {
            // CGUIAutoMiningMachineWindow battery gauge (86400s max) & recharge fee (sub_71DC70 / sub_71C500).
            const double batRatio = std::clamp(static_cast<double>(snap.autoMiningBatteryPct) / 100.0, 0.0, 1.0);
            const std::uint32_t remainSec = static_cast<std::uint32_t>(batRatio * 86400.0);
            const std::uint32_t rechargeFee = static_cast<std::uint32_t>((1.0 - batRatio) * 5000.0);
            UiSystem::AppendText(outQuads, mxWin + 12.0f, myWin + 50.0f, 5.5f, 8.5f,
                                 std::format("STATUS: {}  BAT: {}%", snap.autoMiningActive ? "ACTIVE" : "IDLE",
                                             static_cast<unsigned>(snap.autoMiningBatteryPct)),
                                 0.90f, 0.95f, 0.98f, 1.0f);
            UiSystem::AppendRect(outQuads, mxWin + 12.0f, myWin + 66.0f, 220.0f, 10.0f, 0.10f, 0.12f, 0.16f, 0.95f);
            UiSystem::AppendRect(outQuads, mxWin + 12.0f, myWin + 66.0f,
                                 220.0f * static_cast<float>(batRatio), 10.0f,
                                 batRatio < 0.25 ? 0.92f : 0.25f, batRatio < 0.25 ? 0.28f : 0.86f, 0.38f, 0.95f);
            UiSystem::AppendText(outQuads, mxWin + 12.0f, myWin + 82.0f, 5.0f, 8.0f,
                                 std::format("TIME: {}/86400S  FEE: {}D", remainSec, rechargeFee), 0.85f, 0.92f, 0.98f,
                                 1.0f);
            UiSystem::AppendText(outQuads, mxWin + 12.0f, myWin + 98.0f, 5.5f, 8.5f,
                                 std::format("ORES EXTRACTED: {}", snap.autoMiningOres), 0.96f, 0.86f, 0.36f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, mxWin + 12.0f, myWin + 134.0f, 220.0f, 26.0f,
                      snap.autoMiningActive ? "STOP AUTO-MINER" : "START AUTO-MINER", UiHitKind::AutoMiningToggle, 0u,
                      snap.autoMiningActive, 0.28f, 0.32f, 0.16f);
        }
        else
        {
            UiSystem::AppendText(outQuads, mxWin + 12.0f, myWin + 58.0f, 5.5f, 8.5f, "ORE HERO REFINING", 0.96f, 0.88f,
                                 0.42f, 1.0f);
            UiSystem::AppendText(outQuads, mxWin + 12.0f, myWin + 80.0f, 5.5f, 8.5f,
                                 std::format("QUEUED ORES: {}", snap.autoMiningOres), 0.88f, 0.94f, 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, mxWin + 12.0f, myWin + 134.0f, 220.0f, 26.0f, "REFINE ORES",
                      UiHitKind::OreRefineExecute, 0u, false, 0.16f, 0.34f, 0.48f);
        }
    }

    if (settings.showUnitControl)
    {
        const float ucX = vpW - 496.0f;
        const float ucY = 376.0f;
        DrawWindowShell(snap, outQuads, hitRects, ucX, ucY, 244.0f, 172.0f, "MAU / ANIMUS CONTROL", 19u);
        DrawUiBtn(snap, outQuads, hitRects, ucX + 10.0f, ucY + 26.0f, 108.0f, 18.0f, "MAU UNIT",
                  UiHitKind::UnitControlTab, 0u, settings.activeUnitControlTab == 0u, 0.14f, 0.18f, 0.26f);
        DrawUiBtn(snap, outQuads, hitRects, ucX + 126.0f, ucY + 26.0f, 108.0f, 18.0f, "ANIMUS",
                  UiHitKind::UnitControlTab, 1u, settings.activeUnitControlTab == 1u, 0.14f, 0.18f, 0.26f);
        const bool mauMounted = (snap.endgame != nullptr) ? snap.endgame->Mau().mounted : false;
        const bool aniSummoned = (snap.endgame != nullptr) ? snap.endgame->Animus().summoned : false;
        if (settings.activeUnitControlTab == 0u)
        {
            UiSystem::AppendText(outQuads, ucX + 12.0f, ucY + 56.0f, 5.5f, 8.5f,
                                 std::format("MAU STATE: {}", mauMounted ? "MOUNTED" : "PARKED"), 0.88f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ucX + 12.0f, ucY + 96.0f, 220.0f, 26.0f,
                      mauMounted ? "DISMOUNT MAU" : "MOUNT MAU", UiHitKind::UnitControlMauMount, 0u, mauMounted, 0.18f,
                      0.28f, 0.44f);
            DrawUiBtn(snap, outQuads, hitRects, ucX + 12.0f, ucY + 132.0f, 220.0f, 26.0f, "REPAIR MAU",
                      UiHitKind::UnitControlMauRepair, 0u, false, 0.16f, 0.38f, 0.24f);
        }
        else
        {
            UiSystem::AppendText(outQuads, ucX + 12.0f, ucY + 56.0f, 5.5f, 8.5f,
                                 std::format("ANIMUS STATE: {}", aniSummoned ? "SUMMONED" : "RECALLED"), 0.88f, 0.94f,
                                 0.98f, 1.0f);
            DrawUiBtn(snap, outQuads, hitRects, ucX + 12.0f, ucY + 96.0f, 220.0f, 26.0f,
                      aniSummoned ? "RECALL ANIMUS" : "SUMMON ANIMUS", UiHitKind::UnitControlAnimusSummon, 0u,
                      aniSummoned, 0.32f, 0.18f, 0.44f);
            DrawUiBtn(snap, outQuads, hitRects, ucX + 12.0f, ucY + 132.0f, 220.0f, 26.0f, "ANIMUS ATTACK",
                      UiHitKind::UnitControlAnimusAttack, 0u, false, 0.38f, 0.22f, 0.16f);
        }
    }

    // CGUIUnitStoreWindow / CGUIUnitTuningWindow (RF_Online_415.bin.c sub_6F0DC0 / sub_6F1660 / sub_6F3F40 / sub_6F38E0).
    if (!snap.wave8.unitStoreFrames.empty())
    {
        const float usX = vpW - 760.0f;
        const float usY = 340.0f;
        DrawWindowShell(snap, outQuads, hitRects, usX, usY, 256.0f, 206.0f, "MAU UNIT STORE & TUNING", 0xFFFFFFFFu);
        float rowY = usY + 30.0f;
        for (std::size_t i = 0u; i < snap.wave8.unitStoreFrames.size() && i < 5u; ++i)
        {
            const UnitStoreFrameUi& fr = snap.wave8.unitStoreFrames[i];
            const bool sel = (i == settings.selectedUnitFrameIdx);
            if (sel)
            {
                UiSystem::AppendRect(outQuads, usX + 8.0f, rowY - 2.0f, 240.0f, 22.0f, 0.20f, 0.32f, 0.50f, 0.88f);
            }
            const std::string line =
                std::format("{} [{}] {}D", fr.name.empty() ? "MAU" : fr.name.substr(0, 10),
                            fr.partName.empty() ? "STD" : fr.partName.substr(0, 8), fr.priceDalant);
            UiSystem::AppendText(outQuads, usX + 12.0f, rowY + 2.0f, 5.5f, 8.5f,
                                 std::string_view(line).substr(0, 38), 0.94f, 0.95f, 0.98f, 1.0f);
            hitRects.push_back(UiHitRect{usX + 8.0f, rowY - 2.0f, 240.0f, 22.0f, UiHitKind::UnitStoreSelect,
                                         static_cast<std::uint32_t>(i)});
            rowY += 24.0f;
        }
        DrawUiBtn(snap, outQuads, hitRects, usX + 12.0f, usY + 170.0f, 232.0f, 26.0f, "PURCHASE / TUNE UNIT",
                  UiHitKind::UnitStorePurchase, settings.selectedUnitFrameIdx, false, 0.16f, 0.38f, 0.24f);
    }

    // CUnitItem (sub_468C80 .c:188275, sub_469100 .c:188435, sub_4687B0 .c:188113) &
    // CUnitTuningBoard Accretia siege/weapon slots (sub_48A670 .c:207427).
    if (!snap.wave11.mauTuningSlots.empty())
    {
        const float mtX = vpW - 760.0f;
        const float mtY = 128.0f;
        DrawWindowShell(snap, outQuads, hitRects, mtX, mtY, 256.0f, 202.0f, "MAU / SIEGE TUNING SLOTS", 0xFFFFFFFFu);
        float rowY = mtY + 30.0f;
        for (std::size_t i = 0u; i < snap.wave11.mauTuningSlots.size() && i < 6u; ++i)
        {
            const MauTuningSlotUi& slot = snap.wave11.mauTuningSlots[i];
            const bool isSiegeOrWeapon = (slot.slotIndex >= 40u);
            UiSystem::AppendRect(outQuads, mtX + 8.0f, rowY - 2.0f, 240.0f, 24.0f,
                                 isSiegeOrWeapon ? 0.22f : 0.12f, isSiegeOrWeapon ? 0.14f : 0.16f,
                                 isSiegeOrWeapon ? 0.16f : 0.24f, 0.88f);
            float textX = mtX + 12.0f;
            if (snap.hasIconAtlas)
            {
                UiSystem::AppendIcon(outQuads, mtX + 10.0f, rowY + 1.0f, 18.0f, 18.0f, slot.iconIndex,
                                     snap.iconGridCols, snap.iconGridRows);
                textX = mtX + 32.0f;
            }
            const std::string_view tag = isSiegeOrWeapon ? std::string_view("SGE") : std::string_view("MAU");
            const std::string_view name = slot.name.empty() ? std::string_view("PART") : std::string_view(slot.name);
            const std::string line =
                isSiegeOrWeapon
                    ? std::format("{}#{} {} A:{} {}D", tag, static_cast<unsigned>(slot.slotIndex), name.substr(0, 8),
                                  slot.ammoCount, slot.priceDalant)
                    : std::format("{}#{} {} D:{} {}D", tag, static_cast<unsigned>(slot.slotIndex), name.substr(0, 8),
                                  slot.durability, slot.priceDalant);
            UiSystem::AppendText(outQuads, textX, rowY + 4.0f, 5.2f, 8.2f, std::string_view(line).substr(0, 36), 0.94f,
                                 isSiegeOrWeapon ? 0.88f : 0.95f, isSiegeOrWeapon ? 0.72f : 0.98f, 1.0f);
            rowY += 27.0f;
        }
    }
}
} // namespace synaptix::ui::detail

namespace synaptix::ui
{
// GUI::PatriarchTaxDistributionContainer descending bubble-sort by shareDalant (RF_Online_415.bin.c sub_730690 .c:538110).
void UiSystem::SortPatriarchTaxShares(std::vector<PatriarchTaxShareUi>& shares) noexcept
{
    if (shares.size() < 2u)
    {
        return;
    }
    for (std::size_t j = 0u; j + 1u < shares.size(); ++j)
    {
        bool swapped = false;
        for (std::size_t i = 1u; i < shares.size() - j; ++i)
        {
            if (shares[i].shareDalant > shares[i - 1u].shareDalant)
            {
                std::swap(shares[i - 1u], shares[i]);
                swapped = true;
            }
        }
        if (!swapped)
        {
            break;
        }
    }
}

// UnmannedMiner::OreInventory 0x8311..0x831F & 1282/1283 ore-stack split (RF_Online_415.bin.c sub_5044F0).
OreStackSplitResult UiSystem::EvaluateOreInventorySplit(std::uint16_t oreCode, std::uint16_t stackQty,
                                                        std::uint16_t requestedSplit) noexcept
{
    OreStackSplitResult out{};
    out.oreCode = oreCode;
    const bool validOre = (oreCode >= 0x8311u && oreCode <= 0x831Fu) || oreCode == 1282u || oreCode == 1283u;
    if (!validOre || stackQty <= 1u || requestedSplit < 1u || requestedSplit >= stackQty)
    {
        return out;
    }

    out.valid = true;
    out.splitQty = requestedSplit;
    out.remainQty = static_cast<std::uint16_t>(stackQty - requestedSplit);
    return out;
}

// GUI::PatriarchTaxDistributionContainer 5-slot guild tax distribution adder (RF_Online_415.bin.c sub_730470 .c:538060).
PatriarchTaxAddResult AddPatriarchTaxDistributionGuild(PatriarchTaxDistState& state, std::string_view guildName)
{
    const auto ieq = [](std::string_view a, std::string_view b) noexcept
    {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0u; i < a.size(); ++i)
        {
            const unsigned char ca = static_cast<unsigned char>(a[i]);
            const unsigned char cb = static_cast<unsigned char>(b[i]);
            const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + 32u) : ca;
            const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + 32u) : cb;
            if (la != lb) return false;
        }
        return true;
    };

    for (std::size_t i = 0u; i < state.guildNames.size(); ++i)
    {
        if (!state.guildNames[i].empty() && ieq(state.guildNames[i], guildName))
        {
            return {false, 0xD33u};
        }
    }

    const std::size_t slot = static_cast<std::size_t>(state.activeSlot % 5u);
    if (state.remainingPoolPct == 0u && state.rates[slot] == 0u)
    {
        return {false, 0xD32u};
    }

    state.guildNames[slot].assign(guildName);
    if (state.rates[slot] == 0u)
    {
        state.rates[slot] = 5u;
        state.remainingPoolPct = (state.remainingPoolPct >= 5u) ? static_cast<std::uint8_t>(state.remainingPoolPct - 5u)
                                                                : 0u;
    }
    return {true, 0u};
}
} // namespace synaptix::ui
