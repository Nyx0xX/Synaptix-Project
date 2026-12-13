#include "app/play/PlaySessionInternal.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace synaptix::app
{
void BuildWave1UiData(const world::RpgSystems& rpg, const world::EndgameSystems& endgame,
                      std::vector<ui::SkillEntryUi>& outSkills, ui::GuildInfoUi& outGuild,
                      std::vector<ui::BuddyEntryUi>& outBuddies, std::vector<ui::MailEntryUi>& outMails)
{
    outSkills.clear();
    for (std::uint8_t s = 0; s < world::kSkillSlotCount; ++s)
    {
        const world::SkillForceMasteryEntry sk = rpg.SkillProgress(s);
        if (sk.unlocked || sk.pt > 0u)
        {
            outSkills.push_back(ui::SkillEntryUi{static_cast<std::uint16_t>(s + 1u), 0u,
                                                 std::format("SKILL #{}", s + 1u),
                                                 world::RpgSystems::ComputeSkillOrForceLevel(sk.pt), 20u, 0.0f});
        }
    }
    for (std::uint8_t f = 0; f < world::kForceMasteryCount; ++f)
    {
        const world::SkillForceMasteryEntry fm = rpg.ForceMasteryProgress(f);
        if (fm.unlocked || fm.pt > 0u)
        {
            outSkills.push_back(ui::SkillEntryUi{static_cast<std::uint16_t>(100u + f), 1u,
                                                 std::format("FORCE #{}", f + 1u),
                                                 world::RpgSystems::ComputeSkillOrForceLevel(fm.pt), 30u, 0.0f});
        }
    }
    if (outSkills.empty())
    {
        outSkills.push_back(ui::SkillEntryUi{1u, 0u, "POWER SLASH", 1u, 15u, 0.0f});
        outSkills.push_back(ui::SkillEntryUi{101u, 1u, "FIRE BOLT", 1u, 25u, 0.0f});
        outSkills.push_back(ui::SkillEntryUi{201u, 2u, "WAR CRY", 1u, 20u, 0.0f});
    }

    const world::GuildState& gs = endgame.Guild();
    outGuild = ui::GuildInfoUi{};
    outGuild.guildName = gs.inGuild ? gs.name : "<NO GUILD>";
    outGuild.grade = gs.grade;
    outGuild.guildDalant = gs.guildDalant;
    outGuild.members.reserve(gs.members.size());
    for (const world::GuildMemberEntry& m : gs.members)
    {
        if (m.rank == 0u && outGuild.masterName.empty())
        {
            outGuild.masterName = m.name;
        }
        outGuild.members.push_back(ui::GuildMemberUi{m.name, std::format("R{}", m.rank), m.level, m.online});
    }

    outBuddies.clear();
    outBuddies.reserve(endgame.Buddies().size());
    for (const world::BuddyEntry& b : endgame.Buddies())
    {
        outBuddies.push_back(ui::BuddyEntryUi{b.serial, b.name, 1u, b.online,
                                              b.mapIndex == 0xFFu ? "OFFLINE" : std::format("MAP {}", b.mapIndex)});
    }

    outMails.clear();
    outMails.reserve(endgame.Inbox().size());
    for (const world::MailMessage& m : endgame.Inbox())
    {
        outMails.push_back(ui::MailEntryUi{m.mailId, m.sender, m.subject, m.attachedDalant, !m.read});
    }
}

namespace play_detail
{
ui::HudSnapshot BuildBaseHudSnapshot(PlaySessionState& state)
{
    ui::HudSnapshot s{};
    s.viewportWidth = state.device->BackBufferWidth();
    s.viewportHeight = state.device->BackBufferHeight();
    s.localPos = state.sync.LocalPosition();
    s.mapIndex = state.sync.MapIndex();
    s.characterName = state.activeCharName;
    s.hp = state.sync.Hp();
    s.maxHp = std::max<std::uint32_t>(1, state.sync.MaxHp());
    s.fp = state.sync.Fp();
    s.maxFp = std::max<std::uint32_t>(1, state.sync.MaxFp());
    s.sp = state.sync.Sp();
    s.maxSp = std::max<std::uint32_t>(1, state.sync.MaxSp());
    s.dp = state.sync.Dp();
    s.maxDp = std::max<std::uint32_t>(1, state.sync.MaxDp());
    s.store = &state.store;
    s.combat = &state.combat;
    s.rpg = &state.rpg;
    s.endgame = &state.endgame;
    s.mods = &state.synMods;
    s.loginUi = &state.loginUi;
    s.worldsUi = state.worldsUi;
    s.selectedWorldIdx = state.selectedWorldIdx;
    s.charsUi = state.charsUi;
    s.selectedCharIdx = state.selectedCharIdx;
    s.chatDraft = state.inputCtrl.ChatDraft();
    s.itemNames = state.loadedItemNames ? &state.loadedItemNames->names : nullptr;
    s.itemTables = state.loadedItemTables ? &state.loadedItemTables->tables : nullptr;
    s.pointer = state.uiPointer;
    s.upgradeItemBagSlot = state.upgradeItemBagSlot;
    s.upgradeTalicBagSlot = state.upgradeTalicBagSlot;
    s.npcDialog = state.npcDialog;
    BuildWave1UiData(state.rpg, state.endgame, state.skillsUi, state.guildUi, state.buddiesUi, state.mailsUi);
    s.skillsUi = state.skillsUi;
    s.guildUi = &state.guildUi;
    s.buddiesUi = state.buddiesUi;
    s.mailsUi = state.mailsUi;

    state.utsListingsUi.clear();
    for (const world::MarketListing& ml : state.rpg.UtsListings())
    {
        state.utsListingsUi.push_back(
            ui::UtsListingUi{ml.listingId, std::format("ITEM #{}", ml.item.itemIndex), ml.sellerName, ml.priceDalant});
    }
    s.utsListingsUi = state.utsListingsUi;

    if (state.craftRecipesUi.empty())
    {
        state.craftRecipesUi.push_back(ui::CraftRecipeUi{1u, "WEAPON CRAFT", 0u, 1000u});
        state.craftRecipesUi.push_back(ui::CraftRecipeUi{2u, "HERO COMBINE", 1u, 5000u});
        state.craftRecipesUi.push_back(ui::CraftRecipeUi{3u, "TALIC MIXING", 2u, 2500u});
    }
    s.craftRecipesUi = state.craftRecipesUi;

    state.worldPortalsUi.clear();
    if (state.mapTable && s.mapIndex < state.mapTable->table.MapCount())
    {
        const auto& portals = state.mapTable->table.Map(s.mapIndex).portals;
        for (std::size_t i = 0; i < portals.size(); ++i)
        {
            state.worldPortalsUi.push_back(
                ui::WorldPortalUi{static_cast<std::uint16_t>(i), std::string(portals[i].name), 1u, 0u});
        }
    }
    s.worldPortalsUi = state.worldPortalsUi;

    state.patriarchCandidatesUi.clear();
    for (const world::PatriarchCandidateState& pc : state.endgame.Patriarch().candidates)
    {
        state.patriarchCandidatesUi.push_back(
            ui::PatriarchCandidateUi{pc.serial, pc.name, pc.classRank, static_cast<std::uint32_t>(pc.score)});
    }
    s.patriarchCandidatesUi = state.patriarchCandidatesUi;
    s.currentPatriarchName = state.endgame.Patriarch().archonName;
    s.currentTaxRate = state.endgame.Patriarch().taxRatePercent;

    state.trunkLogsUi.clear();
    for (const world::TrunkLogEntry& tl : state.rpg.TrunkLogs())
    {
        state.trunkLogsUi.push_back(ui::TrunkLogRowUi{std::format("OP {}", tl.actionCode), tl.summary});
    }
    s.trunkLogsUi = state.trunkLogsUi;
    s.trunkHasPassword = state.rpg.HasTrunkPassword();
    s.trunkUnlocked = state.rpg.IsTrunkUnlocked();
    s.cashBalance = state.endgame.CashShop().cashBalance;
    s.battleRemainingSec = state.endgame.ChipWar().remainingSec;
    s.spriteAtlas = (state.uiRenderer != nullptr && state.uiRenderer->SpriteAtlas().Loaded())
                        ? &state.uiRenderer->SpriteAtlas()
                        : nullptr;
    PopulateWave4HudSnapshot(state, s);
    PopulateWave5HudSnapshot(state, s);
    PopulateWave7HudSnapshot(state, s);
    PopulateWave8HudSnapshot(state, s);
    PopulateWave9HudSnapshot(state, s);
    PopulateWave11HudSnapshot(state, s);
    return s;
}

ui::HudSnapshot BuildRenderHudSnapshot(PlaySessionState& state, const core::Mat4& vp, const core::Vec3& eye,
                                       float dt, std::span<const std::uint32_t> visibleDense)
{
    ui::HudSnapshot hudSnap = BuildBaseHudSnapshot(state);
    hudSnap.viewProj = vp;
    hudSnap.cameraPos = eye;
    hudSnap.fps = (dt > 0.0f) ? (1.0 / static_cast<double>(dt)) : 0.0;
    hudSnap.visibleDense = visibleDense;
    if (state.combat.SelectedTargetSerial() != 0u)
    {
        hudSnap.targetUi.hasTarget = true;
        hudSnap.targetUi.serial = state.combat.SelectedTargetSerial();
        hudSnap.targetUi.label = FormatWave5TargetConLabel(state, state.combat.SelectedTargetSerial(), 10u);
        hudSnap.targetUi.hpRatio = state.sync.GetActorHpRatio(state.combat.SelectedTargetSerial());
    }
    if (const auto& inv = state.endgame.PendingInvite(); inv.pending)
    {
        hudSnap.pendingPartyInviter = inv.inviterName;
        hudSnap.pendingPartyInviterIndex = inv.inviterIndex;
    }
    hudSnap.controlsHint = "[WASD/Click] Move  [RMB] Orbit  [Tab/F1-F10] Combat  [I/K/O/B/U/T] RPG";
    hudSnap.hasIconAtlas = state.uiRenderer->HasIconAtlas();
    hudSnap.hasMinimapRadar = state.uiRenderer->HasMinimapRadar();
    hudSnap.hasLoadingBackdrop = (state.uiRenderer != nullptr && state.uiRenderer->HasLoadingBackdrop());
    hudSnap.hasBootLoading = (state.uiRenderer != nullptr && state.uiRenderer->HasBootLoading());
    hudSnap.hasTitleLogo = (state.uiRenderer != nullptr && state.uiRenderer->HasTitleLogo());
    hudSnap.hasIntroLogo = (state.uiRenderer != nullptr && state.uiRenderer->HasIntroLogo());
    hudSnap.hasMapLoadingFrame = (state.uiRenderer != nullptr && state.uiRenderer->HasMapLoadingFrame());
    hudSnap.bootLoadingProgress = state.bootLoadingProgress;
    hudSnap.bootLoadingStage = state.bootLoadingStage;
    hudSnap.selectedRaceIndex = state.selectedRaceIndex;
    hudSnap.iconAtlasCount = state.uiRenderer->LoadedIconCount();
    hudSnap.iconGridCols = state.uiRenderer->IconGridCols();
    hudSnap.iconGridRows = state.uiRenderer->IconGridRows();
    hudSnap.skinAtlas = state.uiRenderer->SkinAtlas();
    hudSnap.spriteAtlas = (state.uiRenderer != nullptr && state.uiRenderer->SpriteAtlas().Loaded())
                              ? &state.uiRenderer->SpriteAtlas()
                              : nullptr;
    hudSnap.localFacingRad = state.camera.yaw;
    return hudSnap;
}

void DispatchLobbyUiMouse(PlaySessionState& state, const InputEvent& ev, std::uint64_t nowMs)
{
    if (ev.kind == InputEventKind::MouseMove)
    {
        state.uiPointer.mouseX = static_cast<float>(ev.x);
        state.uiPointer.mouseY = static_cast<float>(ev.y);
        (void)state.ui.HandleMouseMove(state.uiPointer.mouseX, state.uiPointer.mouseY);
        return;
    }
    if (ev.kind != InputEventKind::MouseButtonDown && ev.kind != InputEventKind::MouseButtonUp)
    {
        return;
    }
    state.uiPointer.mouseX = static_cast<float>(ev.x);
    state.uiPointer.mouseY = static_cast<float>(ev.y);
    if (ev.code == 0u)
    {
        state.uiPointer.lmbDown = (ev.kind == InputEventKind::MouseButtonDown);
    }
    if (ev.code == 1u)
    {
        state.uiPointer.rmbDown = (ev.kind == InputEventKind::MouseButtonDown);
    }
    const ui::HudSnapshot s = BuildBaseHudSnapshot(state);
    const ui::UiAction act =
        (ev.kind == InputEventKind::MouseButtonDown)
            ? state.ui.HandleMouseDown(state.uiPointer.mouseX, state.uiPointer.mouseY,
                                         static_cast<std::uint8_t>(ev.code), s)
            : state.ui.HandleMouseUp(state.uiPointer.mouseX, state.uiPointer.mouseY,
                                       static_cast<std::uint8_t>(ev.code), s);
    switch (act.kind)
    {
    case ui::UiActionKind::LobbyFocusField:
        state.loginUi.activeField = static_cast<std::uint8_t>(act.arg0);
        break;
    case ui::UiActionKind::LobbyLoginSubmit:
        if (state.phase == PlayPhase::LobbyMenu)
        {
            OnLobbyMenuStartRequested(state, nowMs);
        }
        else if (!state.loginStarted)
        {
            BeginLogin(state);
        }
        break;
    case ui::UiActionKind::LobbyQuit:
        state.quitRequested = true;
        break;
    case ui::UiActionKind::LobbySelectWorld:
        if (act.arg0 < state.worldsUi.size())
        {
            state.selectedWorldIdx = act.arg0;
        }
        break;
    case ui::UiActionKind::LobbyConnectWorld:
        if (!state.worldsUi.empty() && state.loginClient.State() == net::LoginState::WorldListReceived)
        {
            (void)state.loginClient.SelectWorld(state.worldsUi[state.selectedWorldIdx].index);
        }
        break;
    case ui::UiActionKind::LobbyBack:
        if (state.phase == PlayPhase::CharCreate)
        {
            state.phase = PlayPhase::CharSelect;
            state.ui.SetScreen(ui::UiScreen::CharSelect);
        }
        else if (state.phase == PlayPhase::CharSelect)
        {
            state.phase = PlayPhase::LobbyMenu;
            state.ui.SetScreen(ui::UiScreen::LobbyMenu);
        }
        else if (state.phase == PlayPhase::ServerSelect)
        {
            state.phase = PlayPhase::Login;
            state.ui.SetScreen(ui::UiScreen::Login);
            state.loginStarted = false;
            state.loginUi.connecting = false;
        }
        else
        {
            state.phase = PlayPhase::LobbyMenu;
            state.ui.SetScreen(ui::UiScreen::LobbyMenu);
            state.loginStarted = false;
            state.loginUi.connecting = false;
        }
        break;
    case ui::UiActionKind::LobbySelectChar:
        if (act.arg0 < 3u)
        {
            state.selectedCharIdx = act.arg0;
        }
        break;
    case ui::UiActionKind::LobbyEnterWorld:
        (void)state.zoneSession.SelectCharacter(static_cast<std::uint8_t>(state.selectedCharIdx));
        break;
    case ui::UiActionKind::LobbyOpenCharCreate:
        state.ui.CharCreate().slotIndex = static_cast<std::uint8_t>(state.selectedCharIdx);
        state.ui.CharCreate().name.clear();
        state.phase = PlayPhase::CharCreate;
        state.ui.SetScreen(ui::UiScreen::CharCreate);
        break;
    case ui::UiActionKind::LobbyCreateRaceDelta:
        state.ui.CharCreate().raceSexCode =
            static_cast<std::uint8_t>((state.ui.CharCreate().raceSexCode + act.arg0) % 5u);
        break;
    case ui::UiActionKind::LobbyCreateClassDelta:
    {
        static constexpr const char* kClasses[4]{"BWB0", "BRB0", "CWB0", "AWB0"};
        std::size_t idx = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (state.ui.CharCreate().classCode == kClasses[i])
            {
                idx = i;
                break;
            }
        }
        state.ui.CharCreate().classCode = kClasses[(idx + act.arg0) % 4u];
        break;
    }
    case ui::UiActionKind::LobbyCreateSubmit:
        if (state.ui.CharCreate().IsValid())
        {
            net::CharCreateRequest req{};
            req.slotIndex = state.ui.CharCreate().slotIndex;
            req.name = state.ui.CharCreate().name;
            req.raceSexCode = state.ui.CharCreate().raceSexCode;
            req.classCode = state.ui.CharCreate().classCode;
            req.baseShape = state.ui.CharCreate().PackBaseShape();
            (void)state.zoneSession.SendCreateCharacter(req);
            state.phase = PlayPhase::CharSelect;
            state.ui.SetScreen(ui::UiScreen::CharSelect);
        }
        break;
    default:
        break;
    }
}

bool HandleInWorldUiActions(PlaySessionState& state, std::span<const InputEvent> winEvents,
                            const core::Vec3& focus, std::uint64_t nowMs)
{
    bool uiConsumedMouse = false;
    const ui::HudSnapshot curUiSnap = BuildBaseHudSnapshot(state);
    for (const InputEvent& ev : winEvents)
    {
        if (ev.kind == InputEventKind::MouseMove)
        {
            (void)state.ui.HandleMouseMove(static_cast<float>(ev.x), static_cast<float>(ev.y));
        }
        else if (ev.kind == InputEventKind::MouseButtonDown || ev.kind == InputEventKind::MouseButtonUp)
        {
            const ui::UiAction act =
                (ev.kind == InputEventKind::MouseButtonDown)
                    ? state.ui.HandleMouseDown(static_cast<float>(ev.x), static_cast<float>(ev.y),
                                                 static_cast<std::uint8_t>(ev.code), curUiSnap)
                    : state.ui.HandleMouseUp(static_cast<float>(ev.x), static_cast<float>(ev.y),
                                               static_cast<std::uint8_t>(ev.code), curUiSnap);
            if (act.consumed)
            {
                uiConsumedMouse = true;
            }
            switch (act.kind)
            {
            case ui::UiActionKind::ChatFocusToggle:
                state.ui.SetChatInputFocused(!state.ui.IsChatInputFocused());
                break;
            case ui::UiActionKind::HotbarAssignFromBag:
                if (act.arg0 < 10u && act.arg1 < world::kInventorySlots)
                {
                    const auto& item = state.rpg.BagSlot(static_cast<std::uint8_t>(act.arg1));
                    if (!item.IsEmpty())
                    {
                        const auto tip = ui::UiSystem::FormatItemTooltip(
                            item, state.loadedItemNames ? &state.loadedItemNames->names : nullptr,
                            state.loadedItemTables ? &state.loadedItemTables->tables : nullptr);
                        state.ui.ConfigureHotbarSlot(act.arg0, item.itemIndex,
                                                     std::string_view(tip.title).substr(0, 5));
                    }
                }
                break;
            case ui::UiActionKind::BagMove:
                (void)state.rpg.MoveItem(static_cast<std::uint8_t>(act.arg0), static_cast<std::uint8_t>(act.arg1));
                break;
            case ui::UiActionKind::BagEquip:
            {
                const std::uint8_t srcSlot = static_cast<std::uint8_t>(act.arg0);
                const std::uint16_t itemSerial =
                    (srcSlot < world::kInventorySlots)
                        ? static_cast<std::uint16_t>(state.rpg.BagSlot(srcSlot).serial)
                        : 0u;
                if (state.rpg.EquipItem(srcSlot, static_cast<std::uint8_t>(act.arg1)) &&
                    state.zoneSession.IsFieldReady() && itemSerial != 0u)
                {
                    (void)state.zoneSession.SendEquipPart(0u, itemSerial);
                }
                break;
            }
            case ui::UiActionKind::BagUseOrEquip:
            {
                const std::uint8_t slot = static_cast<std::uint8_t>(act.arg0);
                if (slot < world::kInventorySlots)
                {
                    const auto& item = state.rpg.BagSlot(slot);
                    const std::uint16_t itemSerial = static_cast<std::uint16_t>(item.serial);
                    if (item.equipSlotHint < world::kEquipSlots)
                    {
                        if (state.rpg.EquipItem(slot, item.equipSlotHint) && state.zoneSession.IsFieldReady() &&
                            itemSerial != 0u)
                        {
                            (void)state.zoneSession.SendEquipPart(0u, itemSerial);
                        }
                    }
                    else if (item.isConsumable)
                    {
                        (void)state.rpg.UseConsumable(slot);
                    }
                }
                break;
            }
            case ui::UiActionKind::EquipUnequip:
            {
                const std::uint8_t eqSlot = static_cast<std::uint8_t>(act.arg0);
                const std::uint16_t eqSerial =
                    (eqSlot < world::kEquipSlots)
                        ? static_cast<std::uint16_t>(state.rpg.EquipSlot(eqSlot).serial)
                        : 0u;
                const auto dst = (act.arg1 != 0u && act.arg1 < world::kInventorySlots)
                                     ? std::optional<std::uint8_t>(static_cast<std::uint8_t>(act.arg1))
                                     : state.rpg.FindFirstFreeBagSlot();
                if (dst.has_value() && state.rpg.UnequipItem(eqSlot, *dst) && state.zoneSession.IsFieldReady() &&
                    eqSerial != 0u)
                {
                    (void)state.zoneSession.SendOffPart(eqSlot < 8u ? 1u : 2u, eqSerial);
                }
                break;
            }
            case ui::UiActionKind::ShopBuy:
            {
                static constexpr std::array<std::uint8_t, 4> kTbl{0u, 4u, 17u, 18u};
                static constexpr std::array<std::uint64_t, 4> kPrice{1200u, 800u, 250u, 500u};
                if (act.arg0 < 4u)
                {
                    (void)state.rpg.ShopBuy(kTbl[act.arg0], 1u, 1u, kPrice[act.arg0]);
                    if (state.zoneSession.IsFieldReady())
                    {
                        const std::array<net::ShopOrderEntry, 1> order{
                            net::ShopOrderEntry{kTbl[act.arg0], 1u, 1u}};
                        (void)state.zoneSession.SendShopBuy(0u, order);
                    }
                }
                break;
            }
            case ui::UiActionKind::ShopSell:
            {
                const std::uint8_t bagSlot = static_cast<std::uint8_t>(act.arg0);
                const std::uint16_t itemSerial =
                    (bagSlot < world::kInventorySlots)
                        ? static_cast<std::uint16_t>(state.rpg.BagSlot(bagSlot).serial)
                        : 0u;
                if (state.rpg.ShopSell(bagSlot, 1u, 100u) && state.zoneSession.IsFieldReady() && itemSerial != 0u)
                {
                    const std::array<net::ShopOrderEntry, 1> order{net::ShopOrderEntry{0u, itemSerial, 1u}};
                    (void)state.zoneSession.SendShopSell(0u, order);
                }
                break;
            }
            case ui::UiActionKind::ShopRepairAll:
                for (std::uint8_t eq = 0; eq < world::kEquipSlots; ++eq)
                {
                    (void)state.rpg.ShopRepair(eq, 50u);
                }
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendShopRepairAll(0u);
                }
                break;
            case ui::UiActionKind::BankDepositItem:
                (void)state.rpg.TrunkDepositItem(static_cast<std::uint8_t>(act.arg0),
                                                 static_cast<std::uint8_t>(act.arg1));
                break;
            case ui::UiActionKind::BankWithdrawItem:
                (void)state.rpg.TrunkWithdrawItem(static_cast<std::uint8_t>(act.arg0),
                                                  static_cast<std::uint8_t>(act.arg1));
                break;
            case ui::UiActionKind::BankDepositDalant:
                (void)state.rpg.TrunkDepositDalant(act.arg0);
                break;
            case ui::UiActionKind::BankWithdrawDalant:
                (void)state.rpg.TrunkWithdrawDalant(act.arg0);
                break;
            case ui::UiActionKind::UpgradeSelectItem:
                state.upgradeItemBagSlot = static_cast<std::uint8_t>(act.arg0);
                break;
            case ui::UiActionKind::UpgradeSelectTalic:
                state.upgradeTalicBagSlot = static_cast<std::uint8_t>(act.arg0);
                break;
            case ui::UiActionKind::UpgradeExecute:
                if (state.upgradeItemBagSlot < world::kInventorySlots &&
                    state.upgradeTalicBagSlot < world::kInventorySlots)
                {
                    if (state.rpg.UpgradeItem(state.upgradeItemBagSlot, state.upgradeTalicBagSlot, 1u, true))
                    {
                        state.upgradeTalicBagSlot = 0xFFu;
                    }
                }
                break;
            case ui::UiActionKind::TradeLock:
                state.rpg.LockSelfTrade();
                break;
            case ui::UiActionKind::TradeConfirm:
                (void)state.rpg.ConfirmTrade();
                break;
            case ui::UiActionKind::TradeCancel:
                state.rpg.CancelTrade();
                break;
            case ui::UiActionKind::NpcOpenShop:
                state.ui.Settings().showShop = true;
                break;
            case ui::UiActionKind::NpcOpenBank:
                state.ui.Settings().showBank = true;
                break;
            case ui::UiActionKind::NpcAcceptQuest:
                (void)state.rpg.AddOrUpdateQuest(
                    world::RpgQuestEntry{0u, 1u, state.npcDialog.questIndex, {0u, 0u, 0u}, 0u, false});
                state.ui.PushChatMessage(1, "Quest", std::format("Accepted Quest #{}", state.npcDialog.questIndex));
                break;
            case ui::UiActionKind::NpcCompleteQuest:
                if (state.rpg.CompleteQuest(state.npcDialog.questIndex, 5000u))
                {
                    state.ui.PushChatMessage(
                        1, "Quest", std::format("Completed Quest #{} (+5000D)", state.npcDialog.questIndex));
                }
                break;
            case ui::UiActionKind::NpcPortalWarp:
                (void)state.zoneSession.SendMovePortalRequest(static_cast<std::uint8_t>(state.npcDialog.portalIndex));
                state.ui.PushChatMessage(1, "Portal",
                                         std::format("Warping via Portal #{}", state.npcDialog.portalIndex));
                break;
            case ui::UiActionKind::SpecialMauToggle:
                if (state.endgame.Mau().mounted)
                {
                    (void)state.endgame.DismountMau();
                    (void)state.zoneSession.SendUnitDismount(0u, 1u);
                }
                else
                {
                    world::MauUnitSlot slot{};
                    slot.owned = true;
                    slot.frameCode = 1u;
                    state.endgame.RegisterMauSlot(0u, slot);
                    (void)state.endgame.MountMau(0u);
                    (void)state.zoneSession.SendUnitMount(0u, 1u);
                }
                break;
            case ui::UiActionKind::SpecialAnimusToggle:
                if (state.endgame.Animus().summoned)
                {
                    state.endgame.RecallAnimus();
                    (void)state.zoneSession.SendAnimusRecall();
                }
                else
                {
                    (void)state.endgame.SummonAnimus(world::AnimusClass::Paimon, 0xA001u, 45);
                    (void)state.zoneSession.SendAnimusSummon(0xA001u, static_cast<std::uint16_t>(focus.x),
                                                             static_cast<std::uint16_t>(focus.z));
                }
                break;
            case ui::UiActionKind::SpecialSiegeToggle:
                if (state.endgame.Siege().deployed)
                {
                    state.endgame.PackSiegeKit();
                }
                else
                {
                    (void)state.endgame.DeploySiegeKit(1u, 100u);
                }
                break;
            case ui::UiActionKind::SpecialTowerDeploy:
                (void)state.endgame.DeployGuardTower();
                break;
            case ui::UiActionKind::SpecialMineToggle:
                if (state.endgame.Mining().active)
                {
                    state.endgame.StopMining();
                }
                else
                {
                    (void)state.endgame.StartMining(0u, 0u);
                    (void)state.zoneSession.SendMineStart(0u, 0u, 0);
                }
                break;
            case ui::UiActionKind::PartyAccept:
                if (const auto& inv = state.endgame.PendingInvite(); inv.pending)
                {
                    (void)state.zoneSession.SendPartyJoinAnswer(true, inv.inviterIndex, inv.inviterSerial);
                    state.endgame.ClearPendingPartyInvite();
                }
                break;
            case ui::UiActionKind::PartyDecline:
                if (const auto& inv = state.endgame.PendingInvite(); inv.pending)
                {
                    (void)state.zoneSession.SendPartyJoinAnswer(false, inv.inviterIndex, inv.inviterSerial);
                    state.endgame.ClearPendingPartyInvite();
                }
                break;
            case ui::UiActionKind::SkillActivate:
                (void)state.combat.BeginCast(static_cast<std::uint16_t>(act.arg0 + 1u), false, 0.2f, 1.5f,
                                             state.combat.SelectedTarget());
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayWindowSound(true, static_cast<float>(nowMs) * 0.001f);
                }
                break;
            case ui::UiActionKind::BuddyWhisper:
                if (act.arg0 < state.buddiesUi.size())
                {
                    state.ui.PushChatMessage(0u, "WHISPER",
                                             std::format("-> {}: ready for party?", state.buddiesUi[act.arg0].name));
                }
                break;
            case ui::UiActionKind::BuddyRemove:
                if (act.arg0 < state.buddiesUi.size())
                {
                    const std::uint32_t serial = state.buddiesUi[act.arg0].serial;
                    (void)state.endgame.RemoveBuddyBySerial(serial);
                    if (state.zoneSession.IsFieldReady())
                    {
                        (void)state.zoneSession.SendBuddyDelete(serial);
                    }
                }
                break;
            case ui::UiActionKind::MailClaim:
                if (act.arg0 < state.mailsUi.size())
                {
                    const std::uint32_t mailId = state.mailsUi[act.arg0].mailId;
                    (void)state.sync.ReconcileMailClaim(mailId);
                    if (state.zoneSession.IsFieldReady())
                    {
                        (void)state.zoneSession.SendPostRecvItem(mailId);
                    }
                    if (state.audio != nullptr)
                    {
                        (void)state.audio->PlayLootSound(false, static_cast<float>(nowMs) * 0.001f);
                    }
                }
                break;
            case ui::UiActionKind::MailDelete:
                if (act.arg0 < state.mailsUi.size())
                {
                    const std::uint32_t mailId = state.mailsUi[act.arg0].mailId;
                    (void)state.endgame.DeleteMail(mailId);
                    if (state.zoneSession.IsFieldReady())
                    {
                        (void)state.zoneSession.SendPostDelete(mailId);
                    }
                }
                break;
            case ui::UiActionKind::MailSend:
                if (state.zoneSession.IsFieldReady())
                {
                    const std::string target =
                        !state.buddiesUi.empty() ? state.buddiesUi[0].name : std::string("Player");
                    (void)state.zoneSession.SendPostSend(target, "TRADE / GREETING", "Sent from Synaptix x64");
                }
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayTradeSound(true, static_cast<float>(nowMs) * 0.001f);
                }
                break;
            case ui::UiActionKind::MacroRun:
                state.ui.OnHotkey(static_cast<ui::UiHotkey>(static_cast<std::uint8_t>(ui::UiHotkey::Hotbar0) +
                                                            (act.arg0 % 10u)));
                state.ui.PushChatMessage(0u, "MACRO", std::format("Executed Macro #{}", act.arg0 + 1u));
                break;
            case ui::UiActionKind::PatriarchVoteCast:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendPatriarchVote(act.arg0);
                }
                break;
            case ui::UiActionKind::PatriarchSetTax:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendPatriarchSetTaxRate(static_cast<std::uint8_t>(act.arg0));
                }
                break;
            case ui::UiActionKind::DungeonEnter:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendBattleDungeonEnter(static_cast<std::uint16_t>(act.arg0), act.arg1);
                }
                break;
            case ui::UiActionKind::AutoMiningToggle:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendResourcePersonalMinePower(act.arg0 != 0u);
                }
                break;
            case ui::UiActionKind::OreProcess:
            case ui::UiActionKind::OreRefineExecute:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendResourceOreProc(0u, static_cast<std::uint16_t>(act.arg0), 1u);
                }
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayCraftSound(true, static_cast<float>(nowMs) * 0.001f);
                }
                break;
            case ui::UiActionKind::UtsBuy:
                if (state.zoneSession.IsFieldReady() && act.arg0 < state.utsListingsUi.size())
                {
                    const net::wire::UtsBuyEntryClzo entry{
                        state.utsListingsUi[act.arg0].listingId,
                        static_cast<std::uint32_t>(state.utsListingsUi[act.arg0].priceDalant)};
                    const std::array<net::wire::UtsBuyEntryClzo, 1> items{entry};
                    (void)state.zoneSession.SendUtsBuy(0u, 0u, 0u, items, 0u);
                }
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayUtsChimeSound(true, static_cast<float>(nowMs) * 0.001f);
                }
                break;
            case ui::UiActionKind::UtsCancel:
                if (state.zoneSession.IsFieldReady() && act.arg0 < state.utsListingsUi.size())
                {
                    (void)state.zoneSession.SendUtsCancel(0u, 0u, state.utsListingsUi[act.arg0].listingId);
                }
                break;
            case ui::UiActionKind::CraftMake:
            case ui::UiActionKind::CraftCombine:
            case ui::UiActionKind::CraftTalicMix:
                if (state.audio != nullptr)
                {
                    if (act.kind == ui::UiActionKind::CraftMake)
                    {
                        (void)state.audio->PlayCraftSound(true, static_cast<float>(nowMs) * 0.001f);
                    }
                    else
                    {
                        (void)state.audio->PlayCombineSound(true, static_cast<float>(nowMs) * 0.001f);
                    }
                }
                break;
            case ui::UiActionKind::WorldPortalWarp:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendMovePortalRequest(static_cast<std::uint8_t>(act.arg0));
                }
                break;
            case ui::UiActionKind::TargetCtxParty:
                if (state.zoneSession.IsFieldReady() && state.combat.SelectedTargetSerial() != 0u)
                {
                    (void)state.zoneSession.SendPartyInvite(
                        static_cast<std::uint16_t>(state.combat.SelectedTargetSerial()));
                }
                break;
            case ui::UiActionKind::TargetCtxTrade:
                if (state.zoneSession.IsFieldReady() && state.combat.SelectedTargetSerial() != 0u)
                {
                    (void)state.zoneSession.SendTradeAsk(
                        static_cast<std::uint16_t>(state.combat.SelectedTargetSerial()));
                }
                break;
            case ui::UiActionKind::TargetCtxInspect:
                if (state.zoneSession.IsFieldReady() && state.combat.SelectedTargetSerial() != 0u)
                {
                    (void)state.zoneSession.SendOtherShapeRequest(
                        static_cast<std::uint16_t>(state.combat.SelectedTargetSerial()), 0u);
                }
                break;
            case ui::UiActionKind::BankUnlock:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendTrunkLogin("0000");
                }
                break;
            case ui::UiActionKind::BankSetPassword:
                if (state.zoneSession.IsFieldReady())
                {
                    (void)state.zoneSession.SendTrunkCreatePassword("0000", 0u, "synaptix");
                }
                break;
            case ui::UiActionKind::BattleBriefingReady:
                state.ui.PushChatMessage(0u, "BATTLE", "Briefing acknowledged.");
                break;
            default:
                if (!HandleWave4UiAction(state, act, nowMs) && !HandleWave5UiAction(state, act, nowMs) &&
                    !HandleWave7UiAction(state, act, nowMs) && !HandleWave8UiAction(state, act, nowMs))
                {
                    (void)HandleWave10UiAction(state, act, nowMs);
                }
                break;
            }
            if (state.audio != nullptr)
            {
                state.audio->SetMasterVolume(state.ui.Settings().masterVolume);
                state.audio->SetMusicVolume(state.ui.Settings().musicVolume);
                state.audio->SetSfxVolume(state.ui.Settings().sfxVolume);
            }
        }
    }
    return uiConsumedMouse;
}
} // namespace play_detail
} // namespace synaptix::app
