#include "world/NetWorldSync.h"

#include <algorithm>
#include <type_traits>
#include <variant>
#include <vector>

namespace synaptix::world
{
void NetWorldSync::ApplyWave3Event(const net::ZoneEvent& ev)
{
    std::visit(
        [this, &ev](const auto& payload)
        {
            using T = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<T, net::PartyExtendedEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyPartyExtendedEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::HskWarEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyHskWarEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::BattleDungeonEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyBattleDungeonEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::TrunkEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyTrunkEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::TradeP2pEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyTradeP2pEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::UtsEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyUtsEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::ItemCraftEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyItemCraftEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::CashShopEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyCashShopEvent(payload, rpg_);
                }
            }
            else if constexpr (std::is_same_v<T, net::ResourceEvent>)
            {
                using Action = net::ResourceEvent::Action;
                if (endgame_ != nullptr)
                {
                    switch (payload.action)
                    {
                    case Action::MineStartResult:
                        if (payload.errCode == 0u)
                        {
                            (void)endgame_->StartMining(payload.opCode, payload.oreIndex);
                        }
                        else
                        {
                            endgame_->SetManualMiningDenied(true);
                        }
                        break;
                    case Action::MineStopResult:
                        if (payload.errCode == 0u)
                        {
                            endgame_->StopMining();
                        }
                        break;
                    case Action::MineTick:
                        if (payload.errCode == 0u && endgame_->Mining().active && payload.itemOrToolIndex != 0u)
                        {
                            endgame_->RecordAutoMinedOre(payload.itemOrToolIndex);
                        }
                        break;
                    case Action::AutoMineState:
                    case Action::PersonalMineOpenResult:
                    case Action::PersonalMineInstall:
                        (void)endgame_->StartAutoMining(payload.machineOrPlayerSerial, payload.opCode, payload.oreIndex,
                                                        payload.batteryOrDur);
                        for (const net::AutoMineItemEntry& m : payload.machineItems)
                        {
                            if (m.itemIndex != 0u)
                            {
                                endgame_->RecordAutoMinedOre(m.itemIndex);
                            }
                        }
                        break;
                    case Action::PersonalMineUninstall:
                        endgame_->StopAutoMining();
                        break;
                    case Action::AutoMineBatteryResult:
                    case Action::AutoMineBatteryTick:
                    case Action::PersonalMineInsertBatteryResult:
                    case Action::PersonalMineBatteryGauge:
                    case Action::PersonalMineBatteryDrain:
                    case Action::PersonalMineBatterySync:
                        endgame_->UpdateAutoMinerBattery(payload.batteryOrDur, payload.flagOrState);
                        break;
                    case Action::AutoMineTakeOreResult:
                    case Action::PersonalMineTakeOreResult:
                    case Action::PersonalMineLootTick:
                        if (payload.errCode == 0u && payload.itemOrToolIndex != 0u)
                        {
                            endgame_->RecordAutoMinedOre(payload.itemOrToolIndex);
                        }
                        break;
                    case Action::MineStartBroadcast:
                    case Action::MineStopBroadcast:
                    case Action::OreProcResult:
                    case Action::OreProcPickResult:
                    case Action::OreProcSellAllResult:
                    case Action::AutoMineOpNotice:
                    case Action::PersonalMineSelectOreResult:
                    case Action::PersonalMineSlotEmpty:
                    case Action::PersonalMineStackResult:
                    case Action::PersonalMineStateChange:
                    case Action::PersonalMineAppear:
                    case Action::PersonalMineHp:
                    case Action::PersonalMineError:
                    case Action::PersonalMineDead:
                    case Action::PersonalMineWarning:
                    case Action::PersonalMineShutdown:
                        break;
                    }
                }
                if (rpg_ != nullptr &&
                    (payload.action == Action::OreProcPickResult || payload.action == Action::OreProcSellAllResult) &&
                    payload.errCode == 0u && payload.currency > 0u)
                {
                    rpg_->SetBalances(payload.currency, rpg_->Gold());
                }
            }
            else if constexpr (std::is_same_v<T, net::CombatExtendedEvent>)
            {
                using Action = net::CombatExtendedEvent::Action;
                switch (payload.action)
                {
                case Action::CounterAttack:
                    if (combat_ != nullptr)
                    {
                        combat_->NotifyCounterAttack(payload.attackerSerial, payload.targetSerial, store_);
                    }
                    for (const net::AttackDamageEntry& d : payload.targets)
                    {
                        ApplyDamageToActorHp(d.dstSerial, d.damage);
                    }
                    break;
                case Action::ForceUnitAttack:
                {
                    net::AttackForceResult forceEv;
                    forceEv.attackerSerial = payload.attackerSerial;
                    forceEv.attackPart = payload.attPart;
                    forceEv.damages = payload.targets;
                    if (combat_ != nullptr)
                    {
                        combat_->OnAttackForce(forceEv, store_);
                    }
                    for (const net::AttackDamageEntry& d : payload.targets)
                    {
                        ApplyDamageToActorHp(d.dstSerial, d.damage);
                    }
                    break;
                }
                case Action::UnitAttack:
                case Action::TowerAttack:
                case Action::TrapAttack:
                case Action::SiegeAreaAttack:
                {
                    net::AttackGenResult genEv;
                    genEv.attackerSerial = payload.attackerSerial;
                    genEv.attackPart = payload.attPart;
                    genEv.damages = payload.targets;
                    if (combat_ != nullptr)
                    {
                        combat_->OnAttackGen(genEv, store_);
                    }
                    for (const net::AttackDamageEntry& d : payload.targets)
                    {
                        ApplyDamageToActorHp(d.dstSerial, d.damage);
                    }
                    break;
                }
                case Action::DieBroadcast:
                    if (combat_ != nullptr)
                    {
                        combat_->OnActorDie(payload.targetSerial, store_);
                    }
                    if (const auto it = actorHpBySerial_.find(payload.targetSerial); it != actorHpBySerial_.end())
                    {
                        it->second.hp = 0u;
                        it->second.dead = true;
                    }
                    break;
                case Action::WeaponDurability:
                    wave5_.SetWeaponDurabilityFromNet(rpg_, payload.attPart, payload.value);
                    break;
                case Action::BulletCount:
                    wave5_.SetBulletCount(static_cast<std::uint8_t>(payload.itemOrSlot & 0xFFu), payload.value);
                    break;
                case Action::StiffLock:
                    wave5_.ApplyStiffLock(
                        payload.targetSerial != 0u ? payload.targetSerial : payload.attackerSerial,
                        payload.code != 0u);
                    break;
                case Action::Error:
                case Action::Cancel:
                case Action::ForceTriggerAck:
                case Action::UnitDurability:
                case Action::ConstraintError:
                case Action::CounterHp:
                case Action::ForceCastBroadcast:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::AssistExtendedEvent>)
            {
                using Action = net::AssistExtendedEvent::Action;
                const std::uint32_t targetActor = payload.dstSerial != 0u ? payload.dstSerial : localSerial_;
                switch (payload.action)
                {
                case Action::ClearAllEffects:
                case Action::ClearOwnerBuff:
                    if (combat_ != nullptr)
                    {
                        combat_->ClearActorBuffs(targetActor);
                    }
                    break;
                case Action::ClearOneEffect:
                    if (combat_ != nullptr)
                    {
                        net::BuffStateEvent b{};
                        b.active = false;
                        b.effectCode = payload.subType;
                        b.effectIndex = payload.effectOrItemIdx;
                        b.actorSerial = targetActor;
                        combat_->OnBuffEvent(b);
                    }
                    break;
                case Action::BuffListSync:
                    if (combat_ != nullptr)
                    {
                        combat_->ClearActorBuffs(targetActor);
                        for (const net::AssistExtendedEvent::BuffEntry& entry : payload.buffs)
                        {
                            net::BuffStateEvent b{};
                            b.active = true;
                            b.effectCode = 0u;
                            b.effectIndex = entry.effectBit;
                            b.leftTimeSec =
                                entry.leftTimeSec > 0 ? static_cast<std::uint16_t>(entry.leftTimeSec) : 0u;
                            b.actorSerial = targetActor;
                            combat_->OnBuffEvent(b);
                        }
                    }
                    break;
                case Action::BuffRefresh:
                case Action::OtherBuff:
                    if (combat_ != nullptr)
                    {
                        net::BuffStateEvent b{};
                        b.active = true;
                        b.effectCode = payload.subType;
                        b.effectIndex = payload.effectOrItemIdx;
                        b.leftTimeSec = static_cast<std::uint16_t>(payload.value & 0xFFFFu);
                        b.actorSerial = targetActor;
                        combat_->OnBuffEvent(b);
                    }
                    break;
                case Action::TowerBuildResult:
                case Action::TowerComplete:
                    if (endgame_ != nullptr && payload.errCode == 0u)
                    {
                        (void)endgame_->DeployGuardTower();
                    }
                    break;
                case Action::TowerDestroyResult:
                    if (endgame_ != nullptr && payload.errCode == 0u)
                    {
                        endgame_->RecallGuardTower();
                    }
                    break;
                case Action::StealthLink:
                    wave5_.SetActorStealth(targetActor, payload.levelOrMode != 0u);
                    break;
                case Action::CastResult:
                case Action::CastBroadcast:
                case Action::SkillMakeItem:
                case Action::TowerHp:
                case Action::TowerRebuild:
                case Action::TwoObjLink:
                case Action::TrapDeployResult:
                case Action::TrapCount:
                case Action::TrapComplete:
                case Action::TrapDisarmResult:
                case Action::RecallInvite:
                case Action::RecallResult:
                case Action::SkillError:
                case Action::UnlockCast:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::MapExtendedEvent>)
            {
                using Action = net::MapExtendedEvent::Action;
                if (payload.action == Action::BindPointResult || payload.action == Action::BindInfo)
                {
                    if (payload.errCode == 0u)
                    {
                        lastBindRecIndex_ = payload.recIndex;
                    }
                }
                else if (payload.action == Action::PortalCreate && endgame_ != nullptr)
                {
                    endgame_->SpawnDungeonGate(payload.recIndex, payload.serialOrMap, true);
                }
                else if (payload.action == Action::PortalDestroy && endgame_ != nullptr)
                {
                    endgame_->DestroyDungeonGate(payload.serialOrMap);
                }
            }
            else if constexpr (std::is_same_v<T, net::NotifyEvent>)
            {
                lastNotifyAction_ = static_cast<std::uint8_t>(payload.action);
                lastNotifyCode_ = payload.code;
                if (payload.action == net::NotifyEvent::Action::FatigueStage ||
                    payload.action == net::NotifyEvent::Action::FatigueNotice)
                {
                    wave5_.SetFatigueState(payload.code, wave5_.BonusState().restHours,
                                           wave5_.BonusState().playTimeSec);
                }
                else if (payload.action == net::NotifyEvent::Action::RestHours)
                {
                    wave5_.SetFatigueState(wave5_.BonusState().fatigueStage, payload.code,
                                           wave5_.BonusState().playTimeSec);
                }
                else if (payload.action == net::NotifyEvent::Action::PlayTime)
                {
                    const std::uint32_t totalSec =
                        static_cast<std::uint32_t>(payload.hours) * 3600u +
                        static_cast<std::uint32_t>(payload.minutes) * 60u;
                    wave5_.SetFatigueState(wave5_.BonusState().fatigueStage, wave5_.BonusState().restHours, totalSec);
                }
            }
            else if constexpr (std::is_same_v<T, net::BillingEvent>)
            {
                billingType_ = payload.billingType;
                billingRemainSec_ = payload.remainSecOrMin;
                if (payload.billingType > 0 && payload.remainSecOrMin > 0)
                {
                    wave5_.SetPcBangBonus(true, static_cast<std::uint32_t>(payload.remainSecOrMin));
                }
                else if (payload.billingType <= 0)
                {
                    wave5_.SetPcBangBonus(false, 0u);
                }
            }
            else if constexpr (std::is_same_v<T, net::ChatExtendedEvent>)
            {
                lastExtendedChatText_ = payload.text;
            }
            else
            {
                (void)payload;
                ApplyWave4Event(ev);
            }
        },
        ev.data);
}
} // namespace synaptix::world
