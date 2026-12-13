#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <format>

namespace synaptix::ui
{
void UiSystem::RebuildHitRects(const HudSnapshot& snap) const
{
    std::vector<render::UiQuadInstance> scratch;
    scratch.reserve(512);
    (void)BuildFrameQuads(snap, scratch);
}

UiAction UiSystem::HandleMouseMove(float x, float y)
{
    pointer_.mouseX = x;
    pointer_.mouseY = y;
    UiAction act{};
    if (windowDrag_.active)
    {
        if (windowDrag_.windowId < settings_.windowOffsets.size())
        {
            UiWindowOffset& off = settings_.windowOffsets[windowDrag_.windowId];
            off.dx = std::clamp(off.dx + (x - windowDrag_.lastX), -1600.0f, 1600.0f);
            off.dy = std::clamp(off.dy + (y - windowDrag_.lastY), -1000.0f, 1000.0f);
        }
        windowDrag_.lastX = x;
        windowDrag_.lastY = y;
        act.consumed = true;
        act.kind = UiActionKind::ConsumedOnly;
    }
    else if (drag_.active)
    {
        act.consumed = true;
        act.kind = UiActionKind::ConsumedOnly;
    }
    return act;
}

bool UiSystem::CloseTopmostWindow() noexcept
{
    if (settings_.showEmoteExpPanel) { settings_.showEmoteExpPanel = false; return true; }
    if (settings_.showUtilityHub) { settings_.showUtilityHub = false; return true; }
    if (settings_.showDebugOverlay) { settings_.showDebugOverlay = false; return true; }
    if (settings_.showSecurityHub) { settings_.showSecurityHub = false; return true; }
    if (settings_.showPoliticsExt) { settings_.showPoliticsExt = false; return true; }
    if (settings_.showExchangeAndTax) { settings_.showExchangeAndTax = false; return true; }
    if (settings_.showUpgradeExtHub) { settings_.showUpgradeExtHub = false; return true; }
    if (settings_.showProgressionHub) { settings_.showProgressionHub = false; return true; }
    if (settings_.showBattleHud) { settings_.showBattleHud = false; return true; }
    if (settings_.showPvpRanking) { settings_.showPvpRanking = false; return true; }
    if (settings_.showTargetContext) { settings_.showTargetContext = false; return true; }
    if (settings_.showWorldMap) { settings_.showWorldMap = false; return true; }
    if (settings_.showOreProc) { settings_.showOreProc = false; return true; }
    if (settings_.showItemCraft) { settings_.showItemCraft = false; return true; }
    if (settings_.showUtsMarket) { settings_.showUtsMarket = false; return true; }
    if (settings_.showUnitControl) { settings_.showUnitControl = false; return true; }
    if (settings_.showAutoMining) { settings_.showAutoMining = false; return true; }
    if (settings_.showBuffShop) { settings_.showBuffShop = false; return true; }
    if (settings_.showDungeonGate) { settings_.showDungeonGate = false; return true; }
    if (settings_.showClassChange) { settings_.showClassChange = false; return true; }
    if (settings_.showPatriarchVote) { settings_.showPatriarchVote = false; return true; }
    if (settings_.showMailBox) { settings_.showMailBox = false; return true; }
    if (settings_.showBuddyList) { settings_.showBuddyList = false; return true; }
    if (settings_.showGuildWindow) { settings_.showGuildWindow = false; return true; }
    if (settings_.showSkillForce) { settings_.showSkillForce = false; return true; }
    if (settings_.showRaceSpecials) { settings_.showRaceSpecials = false; return true; }
    if (settings_.showNpcDialog) { settings_.showNpcDialog = false; return true; }
    if (settings_.showTrade) { settings_.showTrade = false; return true; }
    if (settings_.showUpgrade) { settings_.showUpgrade = false; return true; }
    if (settings_.showBank) { settings_.showBank = false; return true; }
    if (settings_.showShop) { settings_.showShop = false; return true; }
    if (settings_.showCharSheet) { settings_.showCharSheet = false; return true; }
    if (settings_.showInventory) { settings_.showInventory = false; return true; }
    if (settings_.showQuestLog) { settings_.showQuestLog = false; return true; }
    if (settings_.showPartyGuild) { settings_.showPartyGuild = false; return true; }
    if (settings_.showChipWarHud) { settings_.showChipWarHud = false; return true; }
    if (settings_.open) { settings_.open = false; return true; }
    return false;
}

UiAction UiSystem::HandleMouseDown(float x, float y, std::uint8_t button, const HudSnapshot& snap)
{
    pointer_.mouseX = x;
    pointer_.mouseY = y;
    if (button == 0u) pointer_.lmbDown = true;
    if (button == 1u) pointer_.rmbDown = true;

    RebuildHitRects(snap);

    const UiHitRect* hit = nullptr;
    for (auto it = hitRects_.rbegin(); it != hitRects_.rend(); ++it)
    {
        if (detail::PointInRect(x, y, it->x, it->y, it->w, it->h))
        {
            hit = &(*it);
            break;
        }
    }
    if (hit == nullptr)
    {
        return {};
    }

    UiAction act{};
    act.consumed = true;
    act.kind = UiActionKind::ConsumedOnly;

    switch (hit->kind)
    {
    case UiHitKind::LoginFieldUser:
        act.kind = UiActionKind::LobbyFocusField;
        act.arg0 = 0;
        break;
    case UiHitKind::LoginFieldPass:
        act.kind = UiActionKind::LobbyFocusField;
        act.arg0 = 1;
        break;
    case UiHitKind::LoginSubmit:
        act.kind = UiActionKind::LobbyLoginSubmit;
        break;
    case UiHitKind::LoginQuit:
        act.kind = UiActionKind::LobbyQuit;
        break;
    case UiHitKind::ServerRow:
        act.kind = UiActionKind::LobbySelectWorld;
        act.arg0 = hit->param;
        break;
    case UiHitKind::ServerConnect:
        act.kind = UiActionKind::LobbyConnectWorld;
        break;
    case UiHitKind::ServerBack:
    case UiHitKind::CharBack:
    case UiHitKind::CreateBack:
        act.kind = UiActionKind::LobbyBack;
        break;
    case UiHitKind::CharSlot:
        act.kind = UiActionKind::LobbySelectChar;
        act.arg0 = hit->param;
        break;
    case UiHitKind::CharEnter:
        act.kind = UiActionKind::LobbyEnterWorld;
        break;
    case UiHitKind::CharCreateOpen:
        act.kind = UiActionKind::LobbyOpenCharCreate;
        break;
    case UiHitKind::CreateFieldName:
        act.kind = UiActionKind::LobbyFocusField;
        act.arg0 = 0;
        break;
    case UiHitKind::CreateRacePrev:
        act.kind = UiActionKind::LobbyCreateRaceDelta;
        act.arg0 = 4u;
        break;
    case UiHitKind::CreateRaceNext:
        act.kind = UiActionKind::LobbyCreateRaceDelta;
        act.arg0 = 1u;
        break;
    case UiHitKind::CreateClassPrev:
        act.kind = UiActionKind::LobbyCreateClassDelta;
        act.arg0 = 3u;
        break;
    case UiHitKind::CreateClassNext:
        act.kind = UiActionKind::LobbyCreateClassDelta;
        act.arg0 = 1u;
        break;
    case UiHitKind::CreateSubmit:
        act.kind = UiActionKind::LobbyCreateSubmit;
        break;
    case UiHitKind::ToolbarToggle:
        OnHotkey(static_cast<UiHotkey>(hit->param));
        break;
    case UiHitKind::WindowClose:
        switch (hit->param)
        {
        case 0: settings_.showInventory = false; break;
        case 1: settings_.showCharSheet = false; break;
        case 2: settings_.showShop = false; break;
        case 3: settings_.showBank = false; break;
        case 4: settings_.showUpgrade = false; break;
        case 5: settings_.showTrade = false; break;
        case 6: settings_.showQuestLog = false; break;
        case 7: settings_.showNpcDialog = false; break;
        case 8: settings_.showRaceSpecials = false; break;
        case 9: settings_.showSkillForce = false; break;
        case 10: settings_.showGuildWindow = false; break;
        case 11: settings_.showBuddyList = false; break;
        case 12: settings_.showMailBox = false; break;
        case 13: settings_.open = false; break;
        case 14: settings_.showPatriarchVote = false; break;
        case 15: settings_.showClassChange = false; break;
        case 16: settings_.showDungeonGate = false; break;
        case 17: settings_.showBuffShop = false; break;
        case 18: settings_.showAutoMining = false; break;
        case 19: settings_.showUnitControl = false; break;
        case 20: settings_.showUtsMarket = false; break;
        case 21: settings_.showItemCraft = false; break;
        case 22: settings_.showOreProc = false; break;
        case 23: settings_.showWorldMap = false; break;
        case 24: settings_.showTargetContext = false; break;
        case 25: settings_.showPvpRanking = false; break;
        case 26: settings_.showBattleHud = false; break;
        case 27: settings_.showProgressionHub = false; break;
        case 28: settings_.showUpgradeExtHub = false; break;
        case 29: settings_.showExchangeAndTax = false; break;
        case 30: settings_.showPoliticsExt = false; break;
        case 31: settings_.showSecurityHub = false; break;
        case 32: settings_.showDebugOverlay = false; break;
        case 33: settings_.showUtilityHub = false; break;
        case 34: settings_.showEmoteExpPanel = false; break;
        default: break;
        }
        break;
    case UiHitKind::WindowTitleBar:
        if (button == 0u && hit->param < settings_.windowOffsets.size())
        {
            windowDrag_.active = true;
            windowDrag_.windowId = static_cast<std::uint8_t>(hit->param);
            windowDrag_.lastX = x;
            windowDrag_.lastY = y;
        }
        break;
    case UiHitKind::ChatTab:
        settings_.activeChatTab = static_cast<std::uint8_t>(hit->param % 7u);
        break;
    case UiHitKind::ChatInputBox:
        act.kind = UiActionKind::ChatFocusToggle;
        break;
    case UiHitKind::HotbarSlot:
        if (button == 0u)
        {
            OnHotkey(static_cast<UiHotkey>(static_cast<std::uint8_t>(UiHotkey::Hotbar0) + hit->param));
            act.kind = UiActionKind::HotbarActivate;
            act.arg0 = hit->param;
        }
        break;
    case UiHitKind::BagTab:
        settings_.activeBagTab = static_cast<std::uint8_t>(hit->param % world::kBagCount);
        break;
    case UiHitKind::BagSlot:
        if (snap.rpg != nullptr && hit->param < world::kInventorySlots)
        {
            const world::RpgItem& item = snap.rpg->BagSlot(static_cast<std::uint8_t>(hit->param));
            if (!item.IsEmpty())
            {
                if (button == 1u)
                {
                    act.kind = UiActionKind::BagUseOrEquip;
                    act.arg0 = hit->param;
                }
                else if (button == 0u)
                {
                    drag_.active = true;
                    drag_.source = UiDragSource::BagSlot;
                    drag_.slot = static_cast<std::uint8_t>(hit->param);
                    drag_.startX = x;
                    drag_.startY = y;
                    if (snap.itemNames != nullptr)
                    {
                        const std::string_view n = snap.itemNames->Name(item.tableCode, item.itemIndex);
                        if (!n.empty()) drag_.label.assign(n);
                    }
                    if (drag_.label.empty())
                    {
                        drag_.label = std::format("ITEM {}", item.itemIndex);
                    }
                }
            }
        }
        break;
    case UiHitKind::EquipSlot:
        if (snap.rpg != nullptr && hit->param < world::kEquipSlots)
        {
            const world::RpgItem& item = snap.rpg->EquipSlot(static_cast<std::uint8_t>(hit->param));
            if (!item.IsEmpty())
            {
                if (button == 1u)
                {
                    act.kind = UiActionKind::EquipUnequip;
                    act.arg0 = hit->param;
                    act.arg1 = 0xFFu;
                }
                else if (button == 0u)
                {
                    drag_.active = true;
                    drag_.source = UiDragSource::EquipSlot;
                    drag_.slot = static_cast<std::uint8_t>(hit->param);
                    drag_.startX = x;
                    drag_.startY = y;
                    drag_.label = detail::EquipSlotShortLabel(hit->param);
                }
            }
        }
        break;
    case UiHitKind::ShopBuyRow:
        act.kind = UiActionKind::ShopBuy;
        act.arg0 = hit->param;
        break;
    case UiHitKind::ShopRepairAll:
        act.kind = UiActionKind::ShopRepairAll;
        break;
    case UiHitKind::BankTab:
        settings_.activeBankTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::BankSlot:
        if (snap.rpg != nullptr && hit->param < world::kTrunkSlots)
        {
            const world::RpgItem& item = snap.rpg->TrunkSlot(static_cast<std::uint8_t>(hit->param));
            if (!item.IsEmpty())
            {
                if (button == 1u)
                {
                    act.kind = UiActionKind::BankWithdrawItem;
                    act.arg0 = hit->param;
                    act.arg1 = 0xFFu;
                }
                else if (button == 0u)
                {
                    drag_.active = true;
                    drag_.source = UiDragSource::BankSlot;
                    drag_.slot = static_cast<std::uint8_t>(hit->param);
                    drag_.startX = x;
                    drag_.startY = y;
                    drag_.label = std::format("TRUNK {}", item.itemIndex);
                }
            }
        }
        break;
    case UiHitKind::BankDepositDalant:
        act.kind = UiActionKind::BankDepositDalant;
        act.arg0 = 10000u;
        break;
    case UiHitKind::BankWithdrawDalant:
        act.kind = UiActionKind::BankWithdrawDalant;
        act.arg0 = 10000u;
        break;
    case UiHitKind::UpgradeExecute:
        act.kind = UiActionKind::UpgradeExecute;
        break;
    case UiHitKind::TradeLock:
        act.kind = UiActionKind::TradeLock;
        break;
    case UiHitKind::TradeConfirm:
        act.kind = UiActionKind::TradeConfirm;
        break;
    case UiHitKind::TradeCancel:
        act.kind = UiActionKind::TradeCancel;
        break;
    case UiHitKind::NpcOpenShop:
        act.kind = UiActionKind::NpcOpenShop;
        break;
    case UiHitKind::NpcOpenBank:
        act.kind = UiActionKind::NpcOpenBank;
        break;
    case UiHitKind::NpcAcceptQuest:
        act.kind = UiActionKind::NpcAcceptQuest;
        break;
    case UiHitKind::NpcCompleteQuest:
        act.kind = UiActionKind::NpcCompleteQuest;
        break;
    case UiHitKind::NpcPortalWarp:
        act.kind = UiActionKind::NpcPortalWarp;
        break;
    case UiHitKind::SpecialMauToggle:
        act.kind = UiActionKind::SpecialMauToggle;
        break;
    case UiHitKind::SpecialAnimusToggle:
        act.kind = UiActionKind::SpecialAnimusToggle;
        break;
    case UiHitKind::SpecialSiegeToggle:
        act.kind = UiActionKind::SpecialSiegeToggle;
        break;
    case UiHitKind::SpecialTowerDeploy:
        act.kind = UiActionKind::SpecialTowerDeploy;
        break;
    case UiHitKind::SpecialMineToggle:
        act.kind = UiActionKind::SpecialMineToggle;
        break;
    case UiHitKind::PartyInviteAccept:
        act.kind = UiActionKind::PartyAccept;
        act.arg0 = hit->param;
        break;
    case UiHitKind::PartyInviteDecline:
        act.kind = UiActionKind::PartyDecline;
        act.arg0 = hit->param;
        break;
    case UiHitKind::SkillTab:
        settings_.activeSkillTab = static_cast<std::uint8_t>(hit->param % 3u);
        break;
    case UiHitKind::SkillEntry:
        act.kind = UiActionKind::SkillActivate;
        act.arg0 = hit->param;
        break;
    case UiHitKind::GuildTab:
        settings_.activeGuildTab = static_cast<std::uint8_t>(hit->param % 6u);
        break;
    case UiHitKind::BuddyRow:
        settings_.selectedBuddyIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::BuddyWhisper:
        act.kind = UiActionKind::BuddyWhisper;
        act.arg0 = settings_.selectedBuddyIdx;
        break;
    case UiHitKind::BuddyRemove:
        act.kind = UiActionKind::BuddyRemove;
        act.arg0 = settings_.selectedBuddyIdx;
        break;
    case UiHitKind::MailTab:
        settings_.activeMailTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::MailRow:
        settings_.selectedMailIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::MailClaim:
        act.kind = UiActionKind::MailClaim;
        act.arg0 = settings_.selectedMailIdx;
        break;
    case UiHitKind::MailDelete:
        act.kind = UiActionKind::MailDelete;
        act.arg0 = settings_.selectedMailIdx;
        break;
    case UiHitKind::MailSend:
        act.kind = UiActionKind::MailSend;
        break;
    case UiHitKind::OptionsTab:
        settings_.activeOptionsTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::OptionsToggle:
        if (hit->param == 0u) settings_.showNameplates = !settings_.showNameplates;
        else if (hit->param == 1u) settings_.showMinimap = !settings_.showMinimap;
        break;
    case UiHitKind::OptionsSliderDelta:
        if (hit->param == 0u) settings_.masterVolume = std::max(0.0f, settings_.masterVolume - 0.1f);
        else if (hit->param == 1u) settings_.masterVolume = std::min(1.0f, settings_.masterVolume + 0.1f);
        else if (hit->param == 2u) settings_.sfxVolume = std::max(0.0f, settings_.sfxVolume - 0.1f);
        else if (hit->param == 3u) settings_.sfxVolume = std::min(1.0f, settings_.sfxVolume + 0.1f);
        break;
    case UiHitKind::MacroRun:
        act.kind = UiActionKind::MacroRun;
        act.arg0 = hit->param;
        break;
    case UiHitKind::PatriarchTab:
        settings_.activePatriarchTab = static_cast<std::uint8_t>(hit->param % 3u);
        break;
    case UiHitKind::PatriarchCandidateRow:
        settings_.selectedPatriarchIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::PatriarchVoteCast:
        act.kind = UiActionKind::PatriarchVoteCast;
        act.arg0 = settings_.selectedPatriarchIdx;
        break;
    case UiHitKind::PatriarchTaxDelta:
        act.kind = UiActionKind::PatriarchSetTax;
        act.arg0 = hit->param;
        break;
    case UiHitKind::ClassChangeRow:
        settings_.selectedClassIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::ClassChangeConfirm:
        act.kind = UiActionKind::ClassChangeConfirm;
        act.arg0 = settings_.selectedClassIdx;
        break;
    case UiHitKind::DungeonGateRow:
        settings_.selectedDungeonIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::DungeonGateEnter:
        act.kind = UiActionKind::DungeonEnter;
        act.arg0 = hit->param;
        break;
    case UiHitKind::BuffShopBuy:
        act.kind = UiActionKind::BuffShopBuy;
        act.arg0 = hit->param;
        break;
    case UiHitKind::AutoMiningTab:
        settings_.activeAutoMiningTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::AutoMiningToggle:
        act.kind = UiActionKind::AutoMiningToggle;
        break;
    case UiHitKind::OreRefineExecute:
        act.kind = UiActionKind::OreRefineExecute;
        break;
    case UiHitKind::UnitControlTab:
        settings_.activeUnitControlTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::UnitControlMauMount:
        act.kind = UiActionKind::SpecialMauToggle;
        break;
    case UiHitKind::UnitControlMauRepair:
        act.kind = UiActionKind::UnitMauRepair;
        break;
    case UiHitKind::UnitControlAnimusSummon:
        act.kind = UiActionKind::SpecialAnimusToggle;
        break;
    case UiHitKind::UnitControlAnimusAttack:
        act.kind = UiActionKind::UnitAnimusAttack;
        break;
    case UiHitKind::UtsTab:
        settings_.activeUtsTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::UtsListingRow:
        settings_.selectedUtsIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::UtsBuy:
        act.kind = UiActionKind::UtsBuy;
        act.arg0 = hit->param;
        break;
    case UiHitKind::UtsRegister:
        act.kind = UiActionKind::UtsRegister;
        break;
    case UiHitKind::UtsCancel:
        act.kind = UiActionKind::UtsCancel;
        act.arg0 = hit->param;
        break;
    case UiHitKind::CraftTab:
        settings_.activeCraftTab = static_cast<std::uint8_t>(hit->param % 3u);
        break;
    case UiHitKind::CraftRecipeRow:
        settings_.selectedCraftIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::CraftExecute:
        act.kind = (settings_.activeCraftTab == 0u)
                       ? UiActionKind::CraftMake
                       : ((settings_.activeCraftTab == 1u) ? UiActionKind::CraftCombine : UiActionKind::CraftTalicMix);
        act.arg0 = hit->param;
        break;
    case UiHitKind::OreProcExecute:
        act.kind = UiActionKind::OreProcess;
        break;
    case UiHitKind::WorldMapTab:
        settings_.activeWorldMapTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::WorldMapPortalRow:
        settings_.selectedPortalIdx = static_cast<std::uint16_t>(hit->param);
        break;
    case UiHitKind::WorldMapWarp:
        act.kind = UiActionKind::WorldPortalWarp;
        act.arg0 = hit->param;
        break;
    case UiHitKind::TargetCtxAction:
        switch (hit->param)
        {
        case 0: act.kind = UiActionKind::TargetCtxWhisper; break;
        case 1: act.kind = UiActionKind::TargetCtxParty; break;
        case 2: act.kind = UiActionKind::TargetCtxTrade; break;
        case 3: act.kind = UiActionKind::TargetCtxBuddy; break;
        case 4: act.kind = UiActionKind::TargetCtxGuild; break;
        default: act.kind = UiActionKind::TargetCtxInspect; break;
        }
        act.arg0 = snap.targetUi.serial;
        break;
    case UiHitKind::PvpTab:
        settings_.activePvpTab = static_cast<std::uint8_t>(hit->param % 2u);
        break;
    case UiHitKind::GuildExtVote:
        act.kind = UiActionKind::GuildMasterVote;
        break;
    case UiHitKind::GuildExtScramble:
        act.kind = UiActionKind::GuildNpcScramble;
        break;
    case UiHitKind::BankModeTab:
        settings_.activeBankMode = static_cast<std::uint8_t>(hit->param % 3u);
        break;
    case UiHitKind::BankAuthSubmit:
        act.kind = UiActionKind::BankUnlock;
        break;
    case UiHitKind::BankCreatePassSubmit:
        act.kind = UiActionKind::BankSetPassword;
        break;
    case UiHitKind::BattleBriefingReady:
        act.kind = UiActionKind::BattleBriefingReady;
        break;
    case UiHitKind::ProgressionTab:
        settings_.activeProgressionTab = static_cast<std::uint8_t>(hit->param % 4u);
        break;
    case UiHitKind::ProgressionExecute:
        switch (hit->param % 4u)
        {
        case 0: act.kind = UiActionKind::ClassInitReset; break;
        case 1: act.kind = UiActionKind::PvpPointReset; break;
        case 2: act.kind = UiActionKind::CasteRewardClaim; break;
        default: act.kind = UiActionKind::AttackPartSelect; break;
        }
        break;
    case UiHitKind::UpgradeExtTab:
        settings_.activeUpgradeExtTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::UpgradeExtExecute:
        act.kind = UiActionKind::UpgradeExtExecute;
        act.arg0 = hit->param;
        break;
    case UiHitKind::ExchangeTab:
        settings_.activeExchangeTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::ExchangeExecute:
        switch (hit->param % 5u)
        {
        case 0: act.kind = UiActionKind::CurrencyExchange; break;
        case 1: act.kind = UiActionKind::UtsTaxSet; break;
        case 2: act.kind = UiActionKind::ShopSell; break;
        case 3: act.kind = UiActionKind::AutoLootToggle; break;
        default: act.kind = UiActionKind::ConsumedOnly; break;
        }
        break;
    case UiHitKind::PoliticsExtTab:
        settings_.activePoliticsTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::PoliticsExtExecute:
        switch (hit->param % 5u)
        {
        case 0: act.kind = UiActionKind::PatriarchRegister; break;
        case 1: act.kind = UiActionKind::PatriarchVoteCast; break;
        case 2: act.kind = UiActionKind::PatriarchShout; break;
        case 3: act.kind = UiActionKind::CommitteeVote; break;
        default: act.kind = UiActionKind::BattleBriefingReady; break;
        }
        break;
    case UiHitKind::SecurityTab:
        settings_.activeSecurityTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::SecurityExecute:
        switch (hit->param % 5u)
        {
        case 0:
        case 1: act.kind = UiActionKind::LockAuthSubmit; act.arg0 = hit->param; break;
        case 2: act.kind = UiActionKind::LockChangeSubmit; break;
        case 3: act.kind = UiActionKind::PassResetSubmit; break;
        default: act.kind = UiActionKind::ConsumedOnly; break;
        }
        break;
    case UiHitKind::UtilityTab:
        settings_.activeUtilityTab = static_cast<std::uint8_t>(hit->param % 5u);
        break;
    case UiHitKind::UtilityExecute:
        switch (hit->param % 5u)
        {
        case 0: act.kind = UiActionKind::PcBangClaim; break;
        case 1: act.kind = UiActionKind::ToolIndexUse; break;
        case 2: act.kind = UiActionKind::LcbCommandExecute; break;
        case 4: act.kind = UiActionKind::WebBoardOpen; break;
        default: act.kind = UiActionKind::ConsumedOnly; break;
        }
        break;
    case UiHitKind::LobbyRotateLeft:
        act.kind = UiActionKind::LobbyRotateLeft;
        break;
    case UiHitKind::LobbyRotateRight:
        act.kind = UiActionKind::LobbyRotateRight;
        break;
    case UiHitKind::LobbyCreditsToggle:
        settings_.showCreditsOverlay = !settings_.showCreditsOverlay;
        break;
    case UiHitKind::OptionBlockFlag:
        act.kind = UiActionKind::OptionBlockToggle;
        act.arg0 = hit->param;
        break;
    case UiHitKind::OptionSettingDelta:
        act.kind = UiActionKind::OptionSettingDelta;
        act.arg0 = hit->param;
        break;
    case UiHitKind::EmoteExpTab:
        settings_.activeEmoteExpTab = static_cast<std::uint8_t>(hit->param % 3u);
        break;
    case UiHitKind::EmoteTrigger:
        act.kind = UiActionKind::EmotePlay;
        act.arg0 = hit->param;
        break;
    case UiHitKind::ExpRecoveryConfirm:
        act.kind = UiActionKind::ExpRecoveryConfirm;
        break;
    case UiHitKind::PvpResetConfirm:
        act.kind = UiActionKind::PvpResetConfirm;
        break;
    case UiHitKind::HotbarBeltSelect:
        activeBelt_ = static_cast<std::uint8_t>(hit->param % 4u);
        hotbar_ = hotbarBelts_[activeBelt_];
        act.kind = UiActionKind::HotbarBeltSelect;
        act.arg0 = activeBelt_;
        break;
    case UiHitKind::SkillQueueCancel:
        act.kind = UiActionKind::SkillQueueCancel;
        act.arg0 = hit->param;
        break;
    case UiHitKind::AuxEquipSlot:
        act.kind = UiActionKind::AuxEquipSlot;
        act.arg0 = hit->param;
        break;
    case UiHitKind::CombineCandidateSelect:
        settings_.selectedCombineCandidate = static_cast<std::uint8_t>(hit->param);
        act.kind = UiActionKind::CombineCandidateSelect;
        act.arg0 = hit->param;
        break;
    case UiHitKind::CombineResultConfirm:
        act.kind = UiActionKind::CombineResultConfirm;
        act.arg0 = settings_.selectedCombineCandidate;
        break;
    case UiHitKind::AutoTakeFilterToggle:
        if (hit->param < 6u)
        {
            settings_.autoTakeFilterMask ^= static_cast<std::uint8_t>(1u << hit->param);
        }
        act.kind = UiActionKind::AutoTakeFilterToggle;
        act.arg0 = hit->param;
        act.arg1 = settings_.autoTakeFilterMask;
        break;
    case UiHitKind::CashSetPlusClaim:
        settings_.selectedCashSetTier = static_cast<std::uint8_t>(hit->param);
        act.kind = UiActionKind::CashSetPlusClaim;
        act.arg0 = hit->param;
        break;
    case UiHitKind::UnitStoreSelect:
        settings_.selectedUnitFrameIdx = static_cast<std::uint8_t>(hit->param);
        act.kind = UiActionKind::UnitStoreSelect;
        act.arg0 = hit->param;
        break;
    case UiHitKind::UnitStorePurchase:
        act.kind = UiActionKind::UnitStorePurchase;
        act.arg0 = settings_.selectedUnitFrameIdx;
        break;
    case UiHitKind::VendingBracketSelect:
        settings_.activeVendingLevelBracket = static_cast<std::uint8_t>(hit->param % 7u);
        act.kind = UiActionKind::VendingBracketSelect;
        act.arg0 = settings_.activeVendingLevelBracket;
        break;
    case UiHitKind::VendingSlotRegister:
        act.kind = UiActionKind::VendingSlotRegister;
        act.arg0 = hit->param;
        break;
    case UiHitKind::PatriarchAction:
        act.kind = UiActionKind::PatriarchAction;
        act.arg0 = hit->param;
        break;
    case UiHitKind::DailyToolClaim:
        act.kind = UiActionKind::DailyToolClaim;
        act.arg0 = hit->param;
        break;
    case UiHitKind::MacroSlotBind:
        settings_.selectedMacroSlot = static_cast<std::uint8_t>(hit->param);
        act.kind = UiActionKind::MacroSlotBind;
        act.arg0 = hit->param;
        break;
    case UiHitKind::RaceChoiceBellato:
        act.kind = UiActionKind::RaceSelectChoice;
        act.arg0 = 0u;
        break;
    case UiHitKind::RaceChoiceCora:
        act.kind = UiActionKind::RaceSelectChoice;
        act.arg0 = 1u;
        break;
    case UiHitKind::RaceChoiceAccretia:
        act.kind = UiActionKind::RaceSelectChoice;
        act.arg0 = 2u;
        break;
    case UiHitKind::RaceSelectConfirm:
        act.kind = UiActionKind::RaceSelectConfirm;
        break;
    case UiHitKind::RaceSelectBack:
        act.kind = UiActionKind::RaceSelectBack;
        break;
    default:
        break;
    }
    return act;
}

UiAction UiSystem::HandleMouseUp(float x, float y, std::uint8_t button, const HudSnapshot& snap)
{
    pointer_.mouseX = x;
    pointer_.mouseY = y;
    if (button == 0u) pointer_.lmbDown = false;
    if (button == 1u) pointer_.rmbDown = false;

    UiAction act{};
    if (button == 0u && windowDrag_.active)
    {
        windowDrag_.active = false;
        act.consumed = true;
        act.kind = UiActionKind::ConsumedOnly;
        return act;
    }
    if (button != 0u || !drag_.active)
    {
        return act;
    }

    const UiDragState activeDrag = drag_;
    drag_ = {};
    act.consumed = true;
    act.kind = UiActionKind::ConsumedOnly;

    RebuildHitRects(snap);
    const UiHitRect* hit = nullptr;
    for (auto it = hitRects_.rbegin(); it != hitRects_.rend(); ++it)
    {
        if (detail::PointInRect(x, y, it->x, it->y, it->w, it->h))
        {
            hit = &(*it);
            break;
        }
    }
    if (hit == nullptr)
    {
        return act;
    }

    if (activeDrag.source == UiDragSource::BagSlot)
    {
        if (hit->kind == UiHitKind::BagSlot && hit->param != activeDrag.slot)
        {
            act.kind = UiActionKind::BagMove;
            act.arg0 = activeDrag.slot;
            act.arg1 = hit->param;
        }
        else if (hit->kind == UiHitKind::EquipSlot)
        {
            act.kind = UiActionKind::BagEquip;
            act.arg0 = activeDrag.slot;
            act.arg1 = hit->param;
        }
        else if (hit->kind == UiHitKind::HotbarSlot)
        {
            act.kind = UiActionKind::HotbarAssignFromBag;
            act.arg0 = hit->param;
            act.arg1 = activeDrag.slot;
        }
        else if (hit->kind == UiHitKind::BankSlot)
        {
            act.kind = UiActionKind::BankDepositItem;
            act.arg0 = activeDrag.slot;
            act.arg1 = hit->param;
        }
        else if (hit->kind == UiHitKind::ShopSellDropZone)
        {
            act.kind = UiActionKind::ShopSell;
            act.arg0 = activeDrag.slot;
        }
        else if (hit->kind == UiHitKind::UpgradeItemSlot)
        {
            act.kind = UiActionKind::UpgradeSelectItem;
            act.arg0 = activeDrag.slot;
        }
        else if (hit->kind == UiHitKind::UpgradeTalicSlot)
        {
            act.kind = UiActionKind::UpgradeSelectTalic;
            act.arg0 = activeDrag.slot;
        }
    }
    else if (activeDrag.source == UiDragSource::EquipSlot)
    {
        if (hit->kind == UiHitKind::BagSlot)
        {
            act.kind = UiActionKind::EquipUnequip;
            act.arg0 = activeDrag.slot;
            act.arg1 = hit->param;
        }
    }
    else if (activeDrag.source == UiDragSource::BankSlot)
    {
        if (hit->kind == UiHitKind::BagSlot)
        {
            act.kind = UiActionKind::BankWithdrawItem;
            act.arg0 = activeDrag.slot;
            act.arg1 = hit->param;
        }
    }
    return act;
}

} // namespace synaptix::ui
