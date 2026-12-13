#include "world/EndgameSystems.h"

#include <algorithm>

namespace synaptix::world
{
void EndgameSystems::SpawnDungeonGate(std::uint16_t recIndex, std::uint32_t serial, bool open) noexcept
{
    dungeon_.gateSpawned = (serial != 0);
    dungeon_.gateRecIndex = recIndex;
    dungeon_.gateSerial = serial;
    dungeon_.gateOpen = open;
}

void EndgameSystems::DestroyDungeonGate(std::uint32_t serial) noexcept
{
    if (serial == 0 || dungeon_.gateSerial == serial)
    {
        dungeon_.gateSpawned = false;
        dungeon_.gateOpen = false;
        dungeon_.gateSerial = 0;
    }
}

void EndgameSystems::EnterDungeon(std::uint8_t mapIndex, float durationSec, std::uint16_t missionTarget) noexcept
{
    dungeon_.inDungeon = true;
    dungeon_.mapIndex = mapIndex;
    dungeon_.remainingSec = std::max(0.0f, durationSec);
    dungeon_.missionProgress = 0;
    dungeon_.missionTarget = missionTarget;
    dungeon_.lastErrorCode = 0;
}

void EndgameSystems::ExitDungeon() noexcept
{
    dungeon_.inDungeon = false;
    dungeon_.remainingSec = 0.0f;
}

void EndgameSystems::UpdateDungeonTimer(std::uint16_t leftTimeSec, std::uint16_t missionProgress) noexcept
{
    dungeon_.remainingSec = static_cast<float>(leftTimeSec);
    dungeon_.missionProgress = missionProgress;
}

void EndgameSystems::ApplyBattleDungeonEvent(const net::BattleDungeonEvent& ev)
{
    using Action = net::BattleDungeonEvent::Action;
    switch (ev.action)
    {
    case Action::GateOpen:
        SpawnDungeonGate(ev.gateIndex, ev.serial, true);
        break;
    case Action::GateClosed:
    case Action::GateDestroy:
        DestroyDungeonGate(ev.serial);
        break;
    case Action::OpenGateResult:
        if (ev.errCode == 0u)
        {
            SpawnDungeonGate(ev.gateIndex, ev.serial, true);
        }
        else
        {
            SetDungeonError(ev.errCode);
        }
        break;
    case Action::EnterResult:
        if (ev.errCode == 0u)
        {
            EnterDungeon(static_cast<std::uint8_t>(ev.mapCode), static_cast<float>(ev.limitSec),
                         static_cast<std::uint16_t>(ev.goalOrParam));
            dungeon_.missionCleared = false;
            dungeon_.missionFailed = false;
            dungeon_.currentStage = 0;
            dungeon_.unlockedPortals.clear();
        }
        else
        {
            SetDungeonError(ev.errCode);
        }
        break;
    case Action::ExitResult:
        if (ev.errCode == 0u)
        {
            ExitDungeon();
            dungeon_.unlockedPortals.clear();
        }
        else
        {
            SetDungeonError(ev.errCode);
        }
        break;
    case Action::MissionStart:
    case Action::MissionInfo:
    case Action::MissionSync:
        dungeon_.inDungeon = true;
        if (ev.mapCode != 0u)
        {
            dungeon_.mapIndex = static_cast<std::uint8_t>(ev.mapCode);
        }
        if (ev.limitSec > 0u)
        {
            const std::uint32_t rem = ev.limitSec > ev.elapsedSec ? (ev.limitSec - ev.elapsedSec) : 0u;
            dungeon_.remainingSec = static_cast<float>(rem);
        }
        if (ev.goalOrParam > 0u)
        {
            dungeon_.missionTarget = static_cast<std::uint16_t>(ev.goalOrParam);
        }
        break;
    case Action::KillCount:
    case Action::ObjectiveDone:
        dungeon_.missionProgress = ev.itemOrKillCount > 0u
                                       ? ev.itemOrKillCount
                                       : static_cast<std::uint16_t>(dungeon_.missionProgress + 1u);
        break;
    case Action::PortalUnlock:
    case Action::PortalList:
        dungeon_.unlockedPortals = ev.unlockedPortals;
        break;
    case Action::StageAdvance:
        ++dungeon_.currentStage;
        break;
    case Action::MissionClear:
        dungeon_.missionCleared = true;
        break;
    case Action::MissionFail:
        dungeon_.missionFailed = true;
        break;
    case Action::MemberAdded:
    case Action::MemberRemoved:
    case Action::MemberReady:
    case Action::MissionTickStub:
    case Action::TimeoutWarn:
    case Action::SystemMessage:
    case Action::MissionParam:
    case Action::GateIdleStub:
    case Action::LootNotify:
        if (ev.errCode != 0u)
        {
            SetDungeonError(ev.errCode);
        }
        break;
    }
}

void EndgameSystems::ApplyCashShopEvent(const net::CashShopEvent& ev, RpgSystems* rpg)
{
    using Action = net::CashShopEvent::Action;
    switch (ev.action)
    {
    case Action::OpenAck:
        cashShop_.open = true;
        cashShop_.cashBalance = ev.cashBalance;
        cashShop_.lastErrorCode = ev.errOrChannel;
        break;
    case Action::CloseAck:
        cashShop_.open = false;
        break;
    case Action::PurchaseResult:
        cashShop_.lastErrorCode = ev.errOrChannel;
        cashShop_.cashBalance = ev.cashBalance;
        if (ev.errOrChannel == 0u)
        {
            cashShop_.lastPurchasedItemCode = ev.itemCode;
            if (rpg != nullptr)
            {
                for (const net::CashShopPurchasedItem& bought : ev.purchasedItems)
                {
                    RpgItem item;
                    item.serial = static_cast<std::uint16_t>(bought.itemSerial & 0xFFFFu);
                    item.tableCode = bought.tableCode;
                    item.itemIndex = bought.itemIndex;
                    item.quantity = std::max<std::uint32_t>(1u, bought.durOrQty);
                    item.durability = bought.durOrQty;
                    item.upgradeBits = bought.lvBit;
                    (void)rpg->AddItemToBag(item);
                }
            }
        }
        break;
    case Action::EventSchedule:
        cashShop_.scheduleItems = ev.scheduleItems;
        break;
    case Action::StockUpdate:
        for (net::CashShopScheduleEntry& s : cashShop_.scheduleItems)
        {
            if (s.itemCode == ev.itemCode)
            {
                s.stock = ev.remainStock;
            }
        }
        break;
    case Action::Error:
        cashShop_.lastErrorCode = ev.errOrChannel;
        break;
    case Action::LimitedOffer:
    case Action::BannerPopup:
        break;
    }
}
} // namespace synaptix::world
