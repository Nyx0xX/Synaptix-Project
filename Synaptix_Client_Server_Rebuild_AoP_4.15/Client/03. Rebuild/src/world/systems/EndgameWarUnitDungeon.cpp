#include "world/EndgameSystems.h"

#include <algorithm>

namespace synaptix::world
{
void EndgameSystems::RegisterMauSlot(std::uint8_t slot, const MauUnitSlot& unit)
{
    if (slot < kMaxMauSlots)
    {
        mau_.hangar[slot] = unit;
        mau_.hangar[slot].owned = true;
        mau_.hangar[slot].destroyed = false;
    }
}

bool EndgameSystems::MountMau(std::uint8_t slot)
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned || mau_.hangar[slot].destroyed ||
        mau_.hangar[slot].durability == 0 || mau_.hangar[slot].boosterFuel == 0)
    {
        return false;
    }
    mau_.mounted = true;
    mau_.activeSlot = slot;
    mau_.lastErrorCode = 0;
    return true;
}

bool EndgameSystems::DismountMau() noexcept
{
    if (!mau_.mounted)
    {
        return false;
    }
    mau_.mounted = false;
    return true;
}

bool EndgameSystems::FireMauWeapon(std::uint32_t ammoCost)
{
    if (!mau_.mounted)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[mau_.activeSlot];
    if (unit.ammoMain < ammoCost)
    {
        return false;
    }
    unit.ammoMain -= ammoCost;
    return true;
}

bool EndgameSystems::RepairMau(std::uint8_t slot)
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[slot];
    unit.durability = unit.maxDurability;
    unit.boosterFuel = unit.maxBoosterFuel;
    unit.partDurabilities.fill(unit.maxDurability);
    unit.destroyed = false;
    mau_.lastErrorCode = 0;
    return true;
}

bool EndgameSystems::RefillMauAmmo(std::uint8_t slot, std::uint32_t mainAmmo, std::uint32_t subAmmo) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[slot];
    unit.maxAmmoMain = std::max(unit.maxAmmoMain, mainAmmo);
    unit.maxAmmoSub = std::max(unit.maxAmmoSub, subAmmo);
    unit.ammoMain = mainAmmo;
    unit.ammoSub = subAmmo;
    mau_.lastErrorCode = 0;
    return true;
}

bool EndgameSystems::SetMauPart(std::uint8_t slot, std::uint8_t partIdx, std::uint16_t partCode,
                                std::uint32_t partDurability) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned || partIdx >= 6u)
    {
        return false;
    }
    mau_.hangar[slot].parts[partIdx] = partCode;
    mau_.hangar[slot].partDurabilities[partIdx] = partDurability;
    return true;
}

bool EndgameSystems::UpdateMauPartDurability(std::uint8_t slot, std::uint32_t partDurability,
                                             std::int8_t partIdx) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[slot];
    if (partIdx >= 0 && partIdx < 6)
    {
        unit.partDurabilities[static_cast<std::size_t>(partIdx)] = partDurability;
    }
    else
    {
        unit.durability = std::min(unit.maxDurability, partDurability);
        unit.partDurabilities.fill(partDurability);
    }
    return true;
}

bool EndgameSystems::UpdateMauGauge(std::uint8_t slot, std::uint32_t hpGauge) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[slot];
    unit.maxDurability = std::max(unit.maxDurability, hpGauge);
    unit.durability = hpGauge;
    unit.destroyed = (hpGauge == 0);
    if (unit.destroyed && mau_.mounted && mau_.activeSlot == slot)
    {
        mau_.mounted = false;
    }
    return true;
}

bool EndgameSystems::ConsumeMauBooster(std::uint8_t slot, std::uint32_t fuelCost) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    MauUnitSlot& unit = mau_.hangar[slot];
    if (unit.boosterFuel < fuelCost)
    {
        return false;
    }
    unit.boosterFuel -= fuelCost;
    return true;
}

bool EndgameSystems::DestroyMauSlot(std::uint8_t slot) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    mau_.hangar[slot].durability = 0;
    mau_.hangar[slot].destroyed = true;
    if (mau_.mounted && mau_.activeSlot == slot)
    {
        mau_.mounted = false;
    }
    return true;
}

bool EndgameSystems::ReturnMauSlot(std::uint8_t slot) noexcept
{
    if (slot >= kMaxMauSlots || !mau_.hangar[slot].owned)
    {
        return false;
    }
    if (mau_.mounted && mau_.activeSlot == slot)
    {
        mau_.mounted = false;
    }
    mau_.hangar[slot] = MauUnitSlot{};
    return true;
}

bool EndgameSystems::SummonAnimus(AnimusClass kind, std::uint32_t serial, std::uint8_t level)
{
    if (serial == 0)
    {
        return false;
    }
    animus_.summoned = true;
    animus_.kind = kind;
    animus_.serial = serial;
    animus_.level = std::max<std::uint8_t>(1, level);
    animus_.hp = animus_.maxHp;
    animus_.fp = animus_.maxFp;
    animus_.stance = AnimusStance::Follow;
    animus_.lastErrorCode = 0;
    return true;
}

void EndgameSystems::ReconcileAnimusSummon(std::uint8_t errCode, AnimusClass kind, std::uint32_t serial,
                                           std::uint32_t hp, std::uint32_t maxHp, std::uint32_t fp,
                                           std::uint32_t maxFp, std::uint64_t exp, std::uint8_t level)
{
    if (errCode != 0 || serial == 0)
    {
        animus_.lastErrorCode = errCode;
        return;
    }
    animus_.summoned = true;
    animus_.kind = kind;
    animus_.serial = serial;
    animus_.level = std::max<std::uint8_t>(1u, level);
    animus_.maxHp = std::max<std::uint32_t>(1u, std::max(maxHp, hp));
    animus_.hp = hp;
    animus_.maxFp = std::max<std::uint32_t>(1u, std::max(maxFp, fp));
    animus_.fp = fp;
    animus_.exp = exp;
    animus_.stance = AnimusStance::Follow;
    animus_.lastErrorCode = 0;
}

void EndgameSystems::ReconcileAnimusRecall(std::uint8_t errCode, std::uint8_t recallStatus) noexcept
{
    if (recallStatus == 3u)
    {
        animus_.lastErrorCode = errCode;
        return;
    }
    if (errCode == 0)
    {
        animus_.summoned = false;
        animus_.targetSerial = 0;
        animus_.lastErrorCode = 0;
    }
    else
    {
        animus_.lastErrorCode = errCode;
    }
}

void EndgameSystems::SetAnimusHp(std::uint32_t hp) noexcept
{
    animus_.maxHp = std::max(animus_.maxHp, hp);
    animus_.hp = hp;
}

void EndgameSystems::SetAnimusFp(std::uint32_t fp) noexcept
{
    animus_.maxFp = std::max(animus_.maxFp, fp);
    animus_.fp = fp;
}

void EndgameSystems::UpdateAnimusExp(std::uint64_t exp, std::uint8_t newLevel) noexcept
{
    animus_.exp = exp;
    if (newLevel > 0)
    {
        animus_.level = newLevel;
    }
}

void EndgameSystems::CommandAnimus(AnimusStance stance, std::uint32_t targetSerial) noexcept
{
    if (!animus_.summoned)
    {
        return;
    }
    animus_.stance = stance;
    animus_.targetSerial = targetSerial;
}

bool EndgameSystems::DeploySiegeKit(std::uint16_t kitItemIndex, std::uint32_t ammo)
{
    if (kitItemIndex == 0 || ammo == 0)
    {
        return false;
    }
    siege_.deployed = true;
    siege_.kitItemIndex = kitItemIndex;
    siege_.ammo = ammo;
    siege_.transitionRemainingSec = 1.5f;
    siege_.siegeMode = 1;
    siege_.lastErrorCode = 0;
    return true;
}

void EndgameSystems::PackSiegeKit() noexcept
{
    siege_.deployed = false;
    siege_.transitionRemainingSec = 0.0f;
    siege_.siegeMode = 0;
}

void EndgameSystems::ApplySiegeState(bool deployed, std::uint16_t kitItemIndex, std::uint32_t ownerSerial,
                                     std::uint8_t mode, std::uint8_t errCode) noexcept
{
    if (errCode != 0)
    {
        siege_.lastErrorCode = errCode;
        return;
    }
    siege_.deployed = deployed;
    siege_.kitItemIndex = kitItemIndex;
    siege_.ownerSerial = ownerSerial;
    siege_.siegeMode = deployed ? mode : static_cast<std::uint8_t>(0u);
    siege_.transitionRemainingSec = deployed ? 1.5f : 0.0f;
    siege_.lastErrorCode = 0;
}

void EndgameSystems::UpdateTransportShipSchedule(std::uint8_t stateCode, bool arrived, std::uint8_t portIndex,
                                                 std::uint32_t remainingSec) noexcept
{
    transportShip_.shipStateCode = stateCode;
    transportShip_.arrived = arrived;
    transportShip_.portIndex = portIndex;
    transportShip_.remainingSec = remainingSec;
    transportShip_.countdownAccumSec = 0.0f;
    transportShip_.phase = arrived ? TransportShipPhase::Arrived : TransportShipPhase::Scheduled;
}

void EndgameSystems::NotifyTransportShipDepart() noexcept
{
    transportShip_.arrived = false;
    transportShip_.phase = TransportShipPhase::Departed;
}

void EndgameSystems::NotifyTransportShipDock(std::uint8_t dockState) noexcept
{
    transportShip_.shipStateCode = dockState;
    transportShip_.arrived = true;
    transportShip_.phase = TransportShipPhase::Docked;
}

void EndgameSystems::BoardTransportShip(bool consumeTicket) noexcept
{
    transportShip_.boarded = true;
    if (consumeTicket)
    {
        ++transportShip_.ticketsConsumed;
    }
}

void EndgameSystems::DisembarkTransportShip() noexcept
{
    transportShip_.boarded = false;
}

bool EndgameSystems::DeployGuardTower() noexcept
{
    if (activeTowers_ >= 6)
    {
        return false;
    }
    ++activeTowers_;
    return true;
}

void EndgameSystems::RecallGuardTower() noexcept
{
    if (activeTowers_ > 0)
    {
        --activeTowers_;
    }
}

bool EndgameSystems::StartMining(std::uint8_t mineArea, std::uint8_t oreType)
{
    if (mining_.batteryPercent <= 0.0f)
    {
        return false;
    }
    mining_.active = true;
    mining_.manualStartDenied = false;
    mining_.mineArea = mineArea;
    mining_.oreType = oreType;
    mining_.tickAccumSec = 0.0f;
    return true;
}

bool EndgameSystems::StartAutoMining(std::uint32_t machineSerial, std::uint8_t mineArea, std::uint8_t oreType,
                                     std::uint32_t batteryUnits) noexcept
{
    if (machineSerial == 0 || batteryUnits == 0)
    {
        return false;
    }
    mining_.autoMiningActive = true;
    mining_.autoMinerSerial = machineSerial;
    mining_.mineArea = mineArea;
    mining_.oreType = oreType;
    mining_.autoMinerBattery = batteryUnits;
    mining_.tickAccumSec = 0.0f;
    return true;
}

void EndgameSystems::StopAutoMining() noexcept
{
    mining_.autoMiningActive = false;
}

void EndgameSystems::UpdateAutoMinerBattery(std::uint32_t batteryUnits, std::uint8_t selectedSlot) noexcept
{
    mining_.autoMinerBattery = batteryUnits;
    if (selectedSlot != 0xFFu)
    {
        mining_.selectedAutoOreSlot = selectedSlot;
    }
    if (batteryUnits == 0)
    {
        mining_.autoMiningActive = false;
    }
}

void EndgameSystems::RecordAutoMinedOre(std::uint16_t itemIndex)
{
    mining_.autoExtractedOres.push_back(itemIndex);
    ++mining_.oresExtracted;
}

void EndgameSystems::StartChipWar(std::uint32_t durationSec)
{
    chipWar_.phase = ChipWarPhase::WarActive;
    chipWar_.remainingSec = durationSec;
    chipWar_.remainingWarMinutes = static_cast<std::uint16_t>(durationSec / 60u);
    chipWar_.chipHpPercent = {100.0f, 100.0f, 100.0f};
    chipWar_.winningRace = -1;
    chipWar_.hskActive = false;
    chipWar_.holyStoneKeeperAwake = false;
    chipWar_.chipCarrierSerial = 0;
    chipWar_.chipHolderSerial = 0;
    chipWar_.chipHolderName.clear();
    chipWar_.chipHolderRace = 0xFFu;
    chipWar_.lossCondition = false;
}

void EndgameSystems::SetChipWarPhase(ChipWarPhase phase, std::uint32_t remainingSec, std::int8_t winRace,
                                     bool lossCondition) noexcept
{
    chipWar_.phase = phase;
    chipWar_.remainingSec = remainingSec;
    chipWar_.remainingWarMinutes = static_cast<std::uint16_t>(remainingSec / 60u);
    chipWar_.winningRace = winRace;
    chipWar_.lossCondition = lossCondition;
    if (phase == ChipWarPhase::MiningPeriod)
    {
        chipWar_.hskActive = true;
    }
    else if (phase == ChipWarPhase::Peace)
    {
        chipWar_.hskActive = false;
        chipWar_.holyStoneKeeperAwake = false;
    }
}

void EndgameSystems::SetAllChipHp(float bellatoPercent, float coraPercent, float accretiaPercent) noexcept
{
    chipWar_.chipHpPercent[0] = std::clamp(bellatoPercent, 0.0f, 100.0f);
    chipWar_.chipHpPercent[1] = std::clamp(coraPercent, 0.0f, 100.0f);
    chipWar_.chipHpPercent[2] = std::clamp(accretiaPercent, 0.0f, 100.0f);
}

void EndgameSystems::SetChipWarChipHolder(std::uint8_t raceCode, std::uint32_t playerSerial, std::string_view playerName)
{
    chipWar_.chipHolderRace = raceCode;
    chipWar_.chipCarrierSerial = playerSerial;
    chipWar_.chipHolderSerial = playerSerial;
    chipWar_.chipHolderName.assign(playerName);
}

void EndgameSystems::SetHolystoneKeeperState(std::uint8_t raceCode, float hpPercent, bool awake) noexcept
{
    chipWar_.activeKeeperRace = raceCode;
    chipWar_.keeperHpPercent = std::clamp(hpPercent, 0.0f, 100.0f);
    chipWar_.holyStoneKeeperAwake = awake;
    if (awake)
    {
        chipWar_.hskActive = true;
    }
}

void EndgameSystems::DamageControlChip(std::uint8_t raceCode, float damagePercent)
{
    if (raceCode >= 3 || chipWar_.phase != ChipWarPhase::WarActive || damagePercent <= 0.0f)
    {
        return;
    }
    chipWar_.chipHpPercent[raceCode] = std::max(0.0f, chipWar_.chipHpPercent[raceCode] - damagePercent);
    if (chipWar_.chipHpPercent[raceCode] <= 0.0f)
    {
        chipWar_.phase = ChipWarPhase::MiningPeriod;
        chipWar_.winningRace = static_cast<std::int8_t>(raceCode);
        chipWar_.hskActive = true;
    }
}

void EndgameSystems::TriggerNuclearMissile(std::uint8_t targetRace, bool active) noexcept
{
    if (targetRace < 3)
    {
        chipWar_.nuclearAlert[targetRace] = active;
    }
}

void EndgameSystems::BeginNuclearWarning(std::uint8_t raceCode, std::uint8_t missileIndex,
                                         const core::Vec3& targetPos, float countdownSec)
{
    if (raceCode < 3u)
    {
        chipWar_.nuclearAlert[raceCode] = true;
    }
    for (NuclearMissileState& m : chipWar_.nuclearMissiles)
    {
        if (m.raceCode == raceCode && m.missileIndex == missileIndex)
        {
            m.phase = NuclearPhase::Warning;
            m.targetPos = targetPos;
            m.countdownSec = std::max(0.0f, countdownSec);
            m.warningActive = true;
            return;
        }
    }
    chipWar_.nuclearMissiles.push_back(
        NuclearMissileState{NuclearPhase::Warning, raceCode, missileIndex, targetPos, std::max(0.0f, countdownSec), true});
}

void EndgameSystems::LaunchNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex,
                                          const core::Vec3& targetPos, float countdownSec)
{
    if (raceCode < 3u)
    {
        chipWar_.nuclearAlert[raceCode] = true;
    }
    for (NuclearMissileState& m : chipWar_.nuclearMissiles)
    {
        if (m.raceCode == raceCode && m.missileIndex == missileIndex)
        {
            m.phase = NuclearPhase::Launched;
            m.targetPos = targetPos;
            m.countdownSec = std::max(0.0f, countdownSec);
            m.warningActive = true;
            return;
        }
    }
    chipWar_.nuclearMissiles.push_back(
        NuclearMissileState{NuclearPhase::Launched, raceCode, missileIndex, targetPos, std::max(0.0f, countdownSec), true});
}

void EndgameSystems::ImpactNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex) noexcept
{
    for (NuclearMissileState& m : chipWar_.nuclearMissiles)
    {
        if (m.raceCode == raceCode && m.missileIndex == missileIndex)
        {
            m.phase = NuclearPhase::Detonated;
            m.countdownSec = 0.0f;
            m.warningActive = false;
            return;
        }
    }
    chipWar_.nuclearMissiles.push_back(
        NuclearMissileState{NuclearPhase::Detonated, raceCode, missileIndex, {}, 0.0f, false});
}

void EndgameSystems::CancelNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex) noexcept
{
    chipWar_.nuclearMissiles.erase(
        std::remove_if(chipWar_.nuclearMissiles.begin(), chipWar_.nuclearMissiles.end(),
                       [raceCode, missileIndex](const NuclearMissileState& m)
                       { return m.raceCode == raceCode && m.missileIndex == missileIndex; }),
        chipWar_.nuclearMissiles.end());
    if (raceCode < 3u)
    {
        const bool anyForRace = std::any_of(chipWar_.nuclearMissiles.begin(), chipWar_.nuclearMissiles.end(),
                                            [raceCode](const NuclearMissileState& m)
                                            { return m.raceCode == raceCode && m.warningActive; });
        chipWar_.nuclearAlert[raceCode] = anyForRace;
    }
}

void EndgameSystems::ClearNuclearState() noexcept
{
    chipWar_.nuclearMissiles.clear();
    chipWar_.nuclearAlert = {false, false, false};
    chipWar_.nuclearDropArmed = false;
}

void EndgameSystems::ApplyNuclearEvent(const net::NuclearEvent& ev)
{
    using Action = net::NuclearEvent::Action;
    switch (ev.action)
    {
    case Action::Warn:
        BeginNuclearWarning(ev.raceCode, ev.missileIndex, ev.position, 9.0f);
        break;
    case Action::Launch:
        LaunchNuclearMissile(ev.raceCode, ev.missileIndex, ev.position, 9.0f);
        break;
    case Action::DropStart:
        ArmNuclearDrop(true);
        break;
    case Action::DropPos:
        for (NuclearMissileState& m : chipWar_.nuclearMissiles)
        {
            if (m.raceCode == ev.raceCode && m.missileIndex == ev.missileIndex)
            {
                m.targetPos = ev.position;
                return;
            }
        }
        chipWar_.nuclearMissiles.push_back(
            NuclearMissileState{NuclearPhase::Armed, ev.raceCode, ev.missileIndex, ev.position, 0.0f, false});
        break;
    case Action::Impact:
        ImpactNuclearMissile(ev.raceCode, ev.missileIndex);
        break;
    case Action::WarnState:
        if (ev.raceCode < 3u)
        {
            chipWar_.nuclearAlert[ev.raceCode] = (ev.state != 0);
        }
        for (NuclearMissileState& m : chipWar_.nuclearMissiles)
        {
            if (m.raceCode == ev.raceCode && m.missileIndex == ev.missileIndex)
            {
                m.warningActive = (ev.state != 0);
            }
        }
        break;
    case Action::End:
        chipWar_.nuclearDropArmed = false;
        CancelNuclearMissile(ev.raceCode, ev.missileIndex);
        break;
    case Action::Cancel:
        CancelNuclearMissile(ev.raceCode, ev.missileIndex);
        break;
    case Action::List:
        ClearNuclearState();
        for (const net::NuclearMissileEntry& entry : ev.missiles)
        {
            BeginNuclearWarning(entry.raceCode, entry.missileIndex, entry.position, 9.0f);
        }
        break;
    }
}

void EndgameSystems::ApplyChipWarEvent(const net::ChipWarStateEvent& ev)
{
    if (ev.raceCode < 3)
    {
        chipWar_.chipHpPercent[ev.raceCode] = std::clamp(ev.chipHpPercent, 0.0f, 100.0f);
        chipWar_.remainingSec = ev.remainingSec;
        if (chipWar_.phase == ChipWarPhase::Peace && ev.remainingSec > 0)
        {
            chipWar_.phase = ChipWarPhase::WarActive;
        }
    }
}

void EndgameSystems::ApplyHskWarEvent(const net::HskWarEvent& ev)
{
    using Action = net::HskWarEvent::Action;
    switch (ev.action)
    {
    case Action::ChipHp:
        if (ev.raceCode < 3u)
        {
            chipWar_.chipHpPercent[ev.raceCode] = std::clamp(ev.hpRatio, 0.0f, 100.0f);
        }
        if (ev.remainSec > 0u)
        {
            chipWar_.remainingSec = ev.remainSec;
        }
        break;
    case Action::RaceWin:
        if (ev.raceCode < 3u)
        {
            chipWar_.winningRace = static_cast<std::int8_t>(ev.raceCode);
        }
        chipWar_.lossCondition = ev.flag;
        break;
    case Action::WarEnd:
        SetChipWarPhase(ChipWarPhase::MiningPeriod, ev.remainSec,
                        ev.raceCode < 3u ? static_cast<std::int8_t>(ev.raceCode) : -1, ev.flag);
        break;
    case Action::KeeperDie:
        SetHolystoneKeeperState(ev.raceCode, 0.0f, false);
        break;
    case Action::WarStart:
        SetChipWarPhase(ChipWarPhase::WarActive, ev.remainSec > 0u ? ev.remainSec : 3600u, -1, false);
        break;
    case Action::ChipBreak:
        if (ev.raceCode < 3u)
        {
            chipWar_.chipHpPercent[ev.raceCode] = 0.0f;
        }
        break;
    case Action::ChipState:
        if (ev.raceCode < 3u)
        {
            chipWar_.chipHpPercent[ev.raceCode] = std::clamp(ev.hpRatio, 0.0f, 100.0f);
        }
        if (ev.stateOrMode <= 2u)
        {
            chipWar_.phase = static_cast<ChipWarPhase>(ev.stateOrMode);
        }
        break;
    case Action::KeeperHp:
        SetHolystoneKeeperState(ev.raceCode, ev.hpRatio, true);
        break;
    case Action::MineControl:
        SetMineControlRace(ev.raceCode);
        break;
    case Action::Timer:
        chipWar_.remainingSec = ev.remainSec;
        chipWar_.remainingWarMinutes = static_cast<std::uint16_t>(ev.remainSec / 60u);
        break;
    case Action::ChipHolder:
        SetChipWarChipHolder(ev.raceCode, ev.serial, ev.name);
        break;
    case Action::HudReset:
        chipWar_.chipHolderRace = 0xFFu;
        chipWar_.chipHolderSerial = 0;
        chipWar_.chipCarrierSerial = 0;
        chipWar_.chipHolderName.clear();
        chipWar_.holyStoneKeeperAwake = false;
        chipWar_.hskActive = false;
        break;
    case Action::WarHudState:
        if (ev.stateOrMode <= 2u)
        {
            chipWar_.phase = static_cast<ChipWarPhase>(ev.stateOrMode);
        }
        chipWar_.remainingSec = ev.remainSec;
        chipWar_.remainingWarMinutes = static_cast<std::uint16_t>(ev.remainSec / 60u);
        if (ev.raceCode < 3u)
        {
            chipWar_.winningRace = static_cast<std::int8_t>(ev.raceCode);
        }
        if (ev.secondaryRace < 3u)
        {
            chipWar_.mineControlRace = ev.secondaryRace;
        }
        break;
    case Action::KeeperQuestGrant:
        chipWar_.activeKeeperRace = ev.raceCode;
        chipWar_.holyStoneKeeperAwake = true;
        chipWar_.hskActive = true;
        break;
    case Action::DeliverResult:
    case Action::MineWarpResult:
    case Action::PromptNotice:
    case Action::RewardNotice:
    case Action::BannerNotice:
        break;
    }
}

void EndgameSystems::Step(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    if (siege_.deployed && siege_.transitionRemainingSec > 0.0f)
    {
        siege_.transitionRemainingSec = std::max(0.0f, siege_.transitionRemainingSec - dtSeconds);
    }
    if (mining_.active || mining_.autoMiningActive)
    {
        mining_.tickAccumSec += dtSeconds;
        while (mining_.tickAccumSec >= 3.0f)
        {
            if (mining_.active && mining_.batteryPercent > 0.0f)
            {
                mining_.tickAccumSec -= 3.0f;
                mining_.batteryPercent = std::max(0.0f, mining_.batteryPercent - 2.0f);
                ++mining_.oresExtracted;
            }
            else if (mining_.autoMiningActive && mining_.autoMinerBattery > 0u)
            {
                mining_.tickAccumSec -= 3.0f;
                --mining_.autoMinerBattery;
                ++mining_.oresExtracted;
            }
            else
            {
                break;
            }
        }
        if (mining_.active && mining_.batteryPercent <= 0.0f)
        {
            mining_.active = false;
        }
        if (mining_.autoMiningActive && mining_.autoMinerBattery == 0u)
        {
            mining_.autoMiningActive = false;
        }
    }
    if (dungeon_.inDungeon && dungeon_.remainingSec > 0.0f)
    {
        dungeon_.remainingSec = std::max(0.0f, dungeon_.remainingSec - dtSeconds);
    }
    if (transportShip_.remainingSec > 0u)
    {
        transportShip_.countdownAccumSec += dtSeconds;
        while (transportShip_.countdownAccumSec >= 1.0f && transportShip_.remainingSec > 0u)
        {
            transportShip_.countdownAccumSec -= 1.0f;
            --transportShip_.remainingSec;
        }
    }
    for (NuclearMissileState& m : chipWar_.nuclearMissiles)
    {
        if ((m.phase == NuclearPhase::Warning || m.phase == NuclearPhase::Launched) && m.countdownSec > 0.0f)
        {
            m.countdownSec = std::max(0.0f, m.countdownSec - dtSeconds);
        }
    }
}
} // namespace synaptix::world
