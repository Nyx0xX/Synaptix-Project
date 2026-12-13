#include "world/NetWorldSync.h"

#include <algorithm>
#include <type_traits>
#include <variant>
#include <vector>

namespace synaptix::world
{
void NetWorldSync::ApplyWave4Event(const net::ZoneEvent& ev)
{
    std::visit(
        [this](const auto& payload)
        {
            using T = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<T, net::ItemArrangementEvent>)
            {
                using Action = net::ItemArrangementEvent::Action;
                switch (payload.action)
                {
                case Action::UiLockInform:
                    wave4_.SetSecondPasswordInform(payload.hasLock, payload.failCount, payload.hintIdx,
                                                   payload.hintFailCount);
                    break;
                case Action::UiLockCreateResult:
                    wave4_.ApplyUiLockCreateAck(payload.errCode, payload.hintIdx);
                    break;
                case Action::UiLockCertifyResult:
                    wave4_.ApplyUiLockCertifyAck(payload.errCode, payload.failCount);
                    break;
                case Action::UiLockForgetPwResult:
                    wave4_.SetSecondPasswordRecovered(payload.errCode, payload.hintFailCount,
                                                      payload.recoveredPassword);
                    break;
                case Action::UiLockResetHintResult:
                    if (payload.errCode == 0u)
                    {
                        wave4_.SetSecondPasswordInform(true, 0u, payload.hintIdx, payload.hintFailCount);
                    }
                    break;
                case Action::ChipHudShow:
                    if (endgame_ != nullptr)
                    {
                        endgame_->SetAllChipHp(payload.chipHpRatios[0] * 100.0f, payload.chipHpRatios[1] * 100.0f,
                                               payload.chipHpRatios[2] * 100.0f);
                    }
                    break;
                case Action::TargetInfoResult:
                case Action::TargetHpUpdate:
                    if (payload.serial32 != 0u)
                    {
                        ActorHpState& state = actorHpBySerial_[payload.serial32];
                        const float clampedRatio = std::clamp(payload.hpRatio, 0.0f, 1.0f);
                        state.hp = static_cast<std::uint32_t>(static_cast<float>(state.maxHp) * clampedRatio);
                        state.dead = (state.hp == 0u);
                    }
                    break;
                case Action::TargetBuffs:
                case Action::TargetBuffsEx:
                    if (combat_ != nullptr && payload.serial32 != 0u)
                    {
                        combat_->ClearActorBuffs(payload.serial32);
                        for (const net::InvTargetBuffEntry& b : payload.buffs)
                        {
                            net::BuffStateEvent buffEv{};
                            buffEv.active = true;
                            buffEv.effectCode = b.contType;
                            buffEv.effectIndex = b.effectIndex;
                            buffEv.leftTimeSec = 30u;
                            buffEv.actorSerial = payload.serial32;
                            combat_->OnBuffEvent(buffEv);
                        }
                    }
                    break;
                case Action::PvpStats:
                    wave4_.SetPvpHudStats(payload.kills, payload.deaths, payload.pvpPoints,
                                          wave4_.ClassState().contributionPoints, wave4_.ClassState().pvpGrade,
                                          wave4_.ClassState().pvpRank);
                    break;
                case Action::PvpPointDelta:
                    wave4_.SetPvpHudStats(wave4_.ClassState().pvpKills, wave4_.ClassState().pvpDeaths,
                                          wave4_.ClassState().pvpPoints + payload.deltaPoints,
                                          wave4_.ClassState().contributionPoints, wave4_.ClassState().pvpGrade,
                                          wave4_.ClassState().pvpRank);
                    break;
                case Action::PatriarchTax:
                    if (endgame_ != nullptr)
                    {
                        endgame_->SetPatriarchTaxRate(payload.flagOrState);
                    }
                    break;
                case Action::PatriarchResult:
                    if (endgame_ != nullptr && !payload.text.empty())
                    {
                        endgame_->SetPatriarch(payload.text, endgame_->Patriarch().taxRatePercent);
                    }
                    break;
                case Action::RaceCouncil:
                    wave5_.ApplyRaceCouncil(payload.councilNames);
                    if (endgame_ != nullptr && !payload.councilNames[0].empty())
                    {
                        endgame_->SetPatriarch(payload.councilNames[0], endgame_->Patriarch().taxRatePercent);
                    }
                    break;
                case Action::TaxPool:
                    wave5_.ApplyTaxPool(payload.taxPool);
                    break;
                case Action::FatigueState:
                    wave5_.SetFatigueState(payload.flagOrState, payload.version, payload.remainSec);
                    break;
                case Action::BonusTime:
                    wave5_.SetPcBangBonus(payload.flagOrState == 0u && payload.remainSec > 0u, payload.remainSec);
                    break;
                case Action::WarRatio:
                    wave5_.SetRaceCommanderActive(true, std::min<std::uint8_t>(payload.warLeftCur, 100u));
                    break;
                default:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::JournalWave4Event>)
            {
                using Action = net::JournalWave4Event::Action;
                switch (payload.action)
                {
                case Action::StartInform:
                    if (rpg_ != nullptr)
                    {
                        rpg_->AddOrUpdateQuest(RpgQuestEntry{payload.questSlot, payload.questType,
                                                             payload.questIndex, {}, 0u, false});
                    }
                    break;
                case Action::TimerSync:
                    wave4_.UpdateTimedQuest(payload.questIndex != 0u ? payload.questIndex
                                                                     : static_cast<std::uint16_t>(payload.questSlot),
                                            payload.remainSec, false);
                    break;
                case Action::CompleteInform:
                    if (rpg_ != nullptr)
                    {
                        (void)rpg_->CompleteQuest(payload.questIndex, 0u, nullptr);
                    }
                    break;
                case Action::ProgressInform:
                    if (rpg_ != nullptr)
                    {
                        const auto prog = static_cast<std::uint8_t>(std::min<std::uint16_t>(payload.progressCount, 255u));
                        rpg_->ReconcileQuestProgress(payload.questSlot, payload.questIndex, prog, false);
                    }
                    break;
                case Action::FailInform:
                    wave4_.UpdateTimedQuest(payload.questIndex != 0u ? payload.questIndex
                                                                     : static_cast<std::uint16_t>(payload.questSlot),
                                            0u, true);
                    break;
                case Action::NpcQuestList:
                {
                    std::vector<NpcOfferedQuest> offers;
                    offers.reserve(payload.npcQuestIndices.size());
                    for (std::uint32_t qIdx : payload.npcQuestIndices)
                    {
                        NpcOfferedQuest offer{};
                        offer.questCode = qIdx;
                        offer.questIndex = static_cast<std::uint16_t>(qIdx & 0xFFFFu);
                        offers.push_back(std::move(offer));
                    }
                    wave4_.SetNpcOfferedQuests(std::move(offers));
                    break;
                }
                case Action::GiveUpResult:
                    if (rpg_ != nullptr && payload.questSlot != 0xFFu)
                    {
                        std::uint16_t qIdx = payload.questIndex;
                        if (qIdx == 0u)
                        {
                            for (const RpgQuestEntry& q : rpg_->Quests())
                            {
                                if (q.slotIndex == payload.questSlot && q.questIndex != 0u)
                                {
                                    qIdx = q.questIndex;
                                    break;
                                }
                            }
                        }
                        if (qIdx != 0u)
                        {
                            (void)wave4_.GiveUpQuest(*rpg_, qIdx, 0u);
                        }
                    }
                    break;
                default:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::StoreWave4Event>)
            {
                using Action = net::StoreWave4Event::Action;
                switch (payload.action)
                {
                case Action::BuySuccess:
                    if (rpg_ != nullptr)
                    {
                        rpg_->SetBalances(payload.dalant, payload.gold);
                    }
                    break;
                case Action::SellResult:
                    if (rpg_ != nullptr && (payload.success || payload.errCode == 0u))
                    {
                        rpg_->SetBalances(payload.dalant, payload.gold);
                    }
                    break;
                case Action::ExchangeResult:
                    if (rpg_ != nullptr && payload.errCode == 0u)
                    {
                        rpg_->SetBalances(payload.dalant, payload.gold);
                    }
                    break;
                case Action::ExchangeRates:
                {
                    const float denom = (payload.goldRate > 0.001f) ? payload.goldRate : 1.0f;
                    const float ratio = std::max(1.0f, payload.dalantRate / denom);
                    const auto tax = static_cast<std::uint8_t>(std::min<std::uint16_t>(payload.taxRate, 50u));
                    wave4_.SetExchangeRate(static_cast<std::uint32_t>(ratio), tax);
                    break;
                }
                case Action::LimitedStock:
                    for (const net::StoreStockEntry& s : payload.stockEntries)
                    {
                        wave4_.UpsertNpcLimitedStock(static_cast<std::uint16_t>(payload.npcSerial & 0xFFFFu), 0u,
                                                     static_cast<std::uint16_t>(s.itemSlotKey & 0xFFFFu),
                                                     s.remainStock, s.remainStock, 0u);
                    }
                    break;
                default:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::PositionWave4Event>)
            {
                using Action = net::PositionWave4Event::Action;
                const core::Vec3 snapped = SnapToFloor(payload.position);
                switch (payload.action)
                {
                case Action::LocalPlayerState:
                    wave4_.SetLocalPosture(
                        payload.errOrState == 1u
                            ? ActorPosture::Sit
                            : (payload.errOrState == 2u ? ActorPosture::Dash : ActorPosture::Stand));
                    break;
                case Action::LimitMapWarp:
                    if (payload.errOrState == 0u)
                    {
                        mapIndex_ = payload.mapOrRace;
                        localPosition_ = snapped;
                        ++mapTransitionCount_;
                        if (localEntityId_.IsValid())
                        {
                            UpdateEntityPosition(localEntityId_, snapped, snapped.x, snapped.z, false);
                        }
                    }
                    break;
                case Action::AnimusFixPos:
                    wave4_.RecordWorldObjectFixPos(EntityKind::Animus, payload.serial, snapped,
                                                   payload.levelOrSide, &store_);
                    break;
                case Action::GuardTowerFixPos:
                case Action::TowerState:
                    wave4_.RecordWorldObjectFixPos(EntityKind::GuardTower, payload.serial, snapped,
                                                   payload.errOrState, &store_);
                    break;
                case Action::MineGateBoxFixPos:
                    wave4_.RecordWorldObjectFixPos(EntityKind::ItemBox, payload.serial, snapped, payload.errOrState,
                                                   &store_);
                    break;
                case Action::TrapFixPos:
                    wave4_.RecordWorldObjectFixPos(EntityKind::Trap, payload.serial, snapped, payload.errOrState,
                                                   &store_);
                    break;
                case Action::HolyStoneFixPos:
                case Action::StaticKeeperFixPos:
                case Action::KeeperMove:
                case Action::SpecialObjFixPos:
                    wave4_.RecordWorldObjectFixPos(EntityKind::Npc, payload.serial, snapped, payload.errOrState,
                                                   &store_);
                    break;
                case Action::BattleGateOpen:
                    if (endgame_ != nullptr)
                    {
                        endgame_->SpawnDungeonGate(payload.recIndex, payload.serial, true);
                    }
                    break;
                case Action::BattleGateBarrier:
                    if (endgame_ != nullptr)
                    {
                        endgame_->SetDungeonGateOpen(!payload.active);
                    }
                    break;
                default:
                    break;
                }
            }
            else if constexpr (std::is_same_v<T, net::GuildWave4Event>)
            {
                using Action = net::GuildWave4Event::Action;
                switch (payload.action)
                {
                case Action::BattleStart:
                case Action::BattleRejoin:
                    wave4_.StartGuildBattle(true, payload.mapIndex, payload.primaryName,
                                            static_cast<float>(payload.remainSec > 0u ? payload.remainSec : 900u));
                    wave4_.UpdateGuildBattleScore(payload.scoreA, payload.scoreB);
                    break;
                case Action::BattleScoreboard:
                case Action::BattleScoreTick:
                case Action::BattleGoalScore:
                    wave4_.UpdateGuildBattleScore(payload.scoreA, payload.scoreB);
                    break;
                case Action::BattleWin:
                    wave4_.EndGuildBattle(1, payload.errOrState);
                    break;
                case Action::BattleLose:
                    wave4_.EndGuildBattle(-1, payload.errOrState);
                    break;
                case Action::BattleDraw:
                case Action::BattleEndPost:
                    wave4_.EndGuildBattle(0, payload.errOrState);
                    break;
                case Action::RoomEnterResult:
                    wave4_.SetGuildRoomState(payload.errOrState == 10u || payload.errOrState == 0u, payload.sideOrTab,
                                             payload.mapIndex, payload.guildSerial);
                    break;
                case Action::RoomExitResult:
                    wave4_.SetGuildRoomState(false, payload.sideOrTab, payload.mapIndex, payload.guildSerial);
                    break;
                case Action::ElectionListA:
                case Action::ElectionListB:
                {
                    std::vector<GuildElectionCandidate> cands;
                    cands.reserve(payload.electionCandidates.size());
                    for (const net::GuildElectionCandidateEntry& e : payload.electionCandidates)
                    {
                        cands.push_back(GuildElectionCandidate{e.guildSerial, e.masterName.empty() ? e.guildName : e.masterName,
                                                               e.param});
                    }
                    wave4_.SetGuildElectionCandidates(std::move(cands), true);
                    break;
                }
                case Action::ElectionVoteResult:
                    if (payload.errOrState == 0u && payload.actorSerial != 0u)
                    {
                        (void)wave4_.CastGuildMasterVote(payload.actorSerial, 0u);
                    }
                    break;
                case Action::Dissolved:
                case Action::DisbandNotify:
                    if (endgame_ != nullptr)
                    {
                        endgame_->LeaveGuild();
                    }
                    break;
                case Action::AllianceVoteResult:
                    if (endgame_ != nullptr && payload.errOrState == 0u && !payload.primaryName.empty())
                    {
                        std::vector<GuildAllianceEntry> list = endgame_->Guild().alliances;
                        list.push_back(GuildAllianceEntry{static_cast<std::uint8_t>(list.size()), 1u,
                                                          payload.primaryName, payload.secondaryName});
                        wave4_.SyncGuildAlliances(*endgame_, std::move(list));
                    }
                    break;
                default:
                    break;
                }
            }
            else
            {
                (void)payload;
            }
        },
        ev.data);
}
} // namespace synaptix::world
