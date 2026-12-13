#include "TestHarness.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"
#include "world/SpatialGrid.h"
#include "world/WorldWave4Systems.h"

namespace synaptix::world::tests
{
SYN_TEST(WorldWave4Systems, ClassProgressionBagArrangementLimitedStockExchangeQuestAndGuild)
{
    WorldWave4Systems w4;
    RpgSystems rpg;
    EndgameSystems eg;
    rpg.SetBalances(100000u, 50u);

    // 1. Class progression, promotion, mastery sync & class reset
    w4.SetClassProgression(10u, 10u, 2u);
    w4.OfferClassPromotions({101u, 102u});
    SYN_CHECK(!w4.ApplyClassChange(999u, 0u));
    SYN_REQUIRE(w4.ApplyClassChange(101u, 0u));
    SYN_CHECK_EQ(w4.ClassState().currentClassCode, 101u);
    w4.SyncMasteryProgress(rpg, MasterySlot::Melee, 12000u);
    w4.SyncSkillOrForceMastery(rpg, false, 3u, 5000u, true);
    w4.SyncSkillOrForceMastery(rpg, true, 1u, 9000u, true);
    SYN_CHECK_EQ(rpg.SkillProgress(3u).pt, 5000u);
    SYN_CHECK_EQ(rpg.ForceMasteryProgress(1u).pt, 9000u);
    SYN_REQUIRE(w4.ResetClassProgression(0u, &rpg));
    SYN_CHECK_EQ(w4.ClassState().currentClassCode, 10u);
    SYN_CHECK_EQ(w4.ClassState().skillResetCount, 1u);
    SYN_CHECK(!rpg.SkillProgress(3u).unlocked);

    // 2. Extended 5-bag arrangement, auto-loot filter, limited stock & currency exchange
    SYN_CHECK(!w4.CanAccessBagSlot(25u));
    SYN_REQUIRE(w4.UnlockBags(3u));
    SYN_CHECK_EQ(w4.BagAndStore().UnlockedSlotCount(), 60u);
    SYN_CHECK(w4.CanAccessBagSlot(25u));

    RpgItem stackA{};
    stackA.serial = 200u;
    stackA.tableCode = 4u;
    stackA.itemIndex = 700u;
    stackA.quantity = 10u;
    stackA.maxStack = 99u;
    SYN_REQUIRE(rpg.AddItemToBag(stackA));
    SYN_REQUIRE(w4.ArrangeBagSplit(rpg, 0u, 25u, 4u));
    SYN_CHECK_EQ(rpg.BagSlot(0u).quantity, 6u);
    SYN_CHECK_EQ(rpg.BagSlot(25u).quantity, 4u);
    SYN_REQUIRE(w4.ArrangeBagMoveOrMerge(rpg, 25u, 0u));
    SYN_CHECK_EQ(rpg.BagSlot(0u).quantity, 10u);

    w4.ConfigureAutoLoot(true, (1u << 4u) | (1u << 5u), {701u});
    SYN_CHECK(w4.ShouldAutoLoot(4u, 700u));
    SYN_CHECK(!w4.ShouldAutoLoot(4u, 701u));
    SYN_CHECK(!w4.ShouldAutoLoot(2u, 700u));

    w4.UpsertNpcLimitedStock(1u, 5u, 810u, 3u, 5u, 500u);
    SYN_REQUIRE(w4.PurchaseNpcLimitedStock(rpg, 1u, 810u, 2u));
    SYN_CHECK_EQ(w4.BagAndStore().limitedStocks[0].remainingStock, 1u);
    SYN_CHECK(!w4.PurchaseNpcLimitedStock(rpg, 1u, 810u, 2u));

    w4.SetExchangeRate(1000u, 5u);
    SYN_REQUIRE(w4.ExchangeCurrency(rpg, true, 10000u));
    SYN_CHECK_EQ(rpg.Gold(), 60u);
    SYN_CHECK_EQ(w4.BagAndStore().exchangeCount, 1u);

    // 3. Extended Quest Journal: offered quests, timed countdown, give-up & reward selection
    w4.SetNpcOfferedQuests({
        NpcOfferedQuest{1001u, 501u, 1u, 30u, {10u, 11u}},
        NpcOfferedQuest{1002u, 502u, 1u, 10u, {20u}},
    });
    SYN_REQUIRE(w4.AcceptOfferedQuest(rpg, 0u, 501u));
    SYN_REQUIRE(w4.AcceptOfferedQuest(rpg, 1u, 502u));
    w4.StepTimedQuests(12.0f);
    SYN_CHECK(!w4.QuestJournal().timedQuests[0].expired);
    SYN_CHECK(w4.QuestJournal().timedQuests[1].expired);
    SYN_REQUIRE(w4.GiveUpQuest(rpg, 502u));
    SYN_CHECK_EQ(w4.QuestJournal().givenUpQuestCount, 1u);
    SYN_REQUIRE(w4.SelectQuestRewardAndComplete(rpg, 501u, 1u, 2500u));
    SYN_CHECK_EQ(w4.QuestJournal().selectedRewardChoice, 1u);
    SYN_CHECK_EQ(w4.QuestJournal().lastCompletedQuestIndex, 501u);

    // 4. Guild Battle / Scramble / Election / Room / Bulletin / Alliances
    w4.StartGuildBattle(true, 14u, "EnemyLegion", 300.0f);
    w4.UpdateGuildBattleScore(15u, 8u);
    w4.Step(5.0f);
    SYN_CHECK(w4.GuildState().battle.active && w4.GuildState().battle.remainingSec < 296.0f);
    w4.EndGuildBattle(1);
    SYN_CHECK(!w4.GuildState().battle.active);
    SYN_CHECK_EQ(w4.GuildState().battle.result, 1);

    w4.SetGuildElectionCandidates({GuildElectionCandidate{0x10u, "CandA", 2u}, GuildElectionCandidate{0x20u, "CandB", 1u}},
                                  true);
    SYN_REQUIRE(w4.CastGuildMasterVote(0x10u));
    SYN_CHECK(!w4.CastGuildMasterVote(0x20u));
    SYN_CHECK_EQ(w4.GuildState().electionCandidates[0].votes, 3u);

    w4.SetGuildRoomState(true, 2u, 22u, 0x999u);
    w4.AppendGuildBulletinPost(1u, "Master", "Chip War at 20:00");
    w4.SetGuildHonor(4500u, 3u);
    w4.SyncGuildAlliances(eg, {GuildAllianceEntry{0u, 1u, "AlliedGuild", "AlliedMaster"}});
    SYN_CHECK(w4.GuildState().room.entered);
    SYN_CHECK_EQ(w4.GuildState().bulletin.size(), std::size_t{1});
    SYN_CHECK_EQ(eg.Guild().alliances.size(), std::size_t{1});
}

SYN_TEST(WorldWave4Systems, EntityPostureFixPosAndSecondPasswordLockViaNetWorldSync)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    NetWorldSync sync(store, grid);

    sync.Wave4().SetLocalPosture(ActorPosture::Sit, 0u);
    SYN_CHECK(sync.Wave4().EntityState().localPosture == ActorPosture::Sit);
    sync.Wave4().SetLocalPosture(ActorPosture::Follow, 0x777u);
    SYN_CHECK_EQ(sync.Wave4().EntityState().followTargetSerial, 0x777u);

    sync.Wave4().RecordWorldObjectFixPos(EntityKind::GuardTower, 0x301u, {100.0f, 5.0f, 200.0f}, 1u, &store);
    const auto towerPos = sync.Wave4().FindWorldObjectFixPos(EntityKind::GuardTower, 0x301u);
    SYN_REQUIRE(towerPos.has_value());
    SYN_CHECK(towerPos->position.x > 99.0f && towerPos->position.z > 199.0f);
    SYN_CHECK(store.FindBySerial(EntityKind::GuardTower, 0x301u).IsValid());

    SYN_REQUIRE(sync.Wave4().CreateSecondPassword("RF415Lock"));
    SYN_CHECK(sync.Wave4().EntityState().secondPassword.unlocked);
    sync.Wave4().SetSecondPasswordLocked(true);
    SYN_CHECK(!sync.Wave4().EntityState().secondPassword.unlocked);
    SYN_CHECK(!sync.Wave4().VerifySecondPassword("Wrong"));
    SYN_CHECK_EQ(sync.Wave4().EntityState().secondPassword.attemptsRemaining, 4u);
    SYN_REQUIRE(sync.Wave4().VerifySecondPassword("RF415Lock"));
    SYN_REQUIRE(sync.Wave4().ChangeSecondPassword("RF415Lock", "NewPass99"));
    SYN_REQUIRE(sync.Wave4().VerifySecondPassword("NewPass99"));

    sync.Wave4().SetNpcOfferedQuests({NpcOfferedQuest{55u, 55u, 1u, 10u, {}}});
    RpgSystems rpg;
    SYN_REQUIRE(sync.Wave4().AcceptOfferedQuest(rpg, 0u, 55u));
    sync.StepSimulation(11.0f);
    SYN_CHECK(sync.Wave4().QuestJournal().timedQuests[0].expired);
}

SYN_TEST(WorldWave4Systems, NetWorldSyncWave4DispatchAndReconciliation)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    NetWorldSync sync(store, grid);
    RpgSystems rpg;
    EndgameSystems eg;
    CombatSystem combat;
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&eg);
    sync.SetCombatSystem(&combat);

    // 1. ItemArrangement [13,x]: UILock + ChipHud + PvP Stats + TargetBuffs
    net::ItemArrangementEvent lockInform{};
    lockInform.action = net::ItemArrangementEvent::Action::UiLockInform;
    lockInform.hasLock = true;
    lockInform.hintIdx = 2u;
    lockInform.failCount = 1u;
    sync.ApplyEvent(net::ZoneEvent{lockInform});
    SYN_CHECK(sync.Wave4().EntityState().secondPassword.hasPassword);
    SYN_CHECK_EQ(sync.Wave4().EntityState().secondPassword.attemptsRemaining, 4u);

    net::ItemArrangementEvent lockOk{};
    lockOk.action = net::ItemArrangementEvent::Action::UiLockCertifyResult;
    lockOk.errCode = 0u;
    sync.ApplyEvent(net::ZoneEvent{lockOk});
    SYN_CHECK(sync.Wave4().EntityState().secondPassword.unlocked);

    net::ItemArrangementEvent chipHud{};
    chipHud.action = net::ItemArrangementEvent::Action::ChipHudShow;
    chipHud.chipHpRatios = {0.8f, 0.6f, 0.4f};
    sync.ApplyEvent(net::ZoneEvent{chipHud});
    SYN_CHECK(eg.ChipWar().chipHpPercent[0] > 79.0f && eg.ChipWar().chipHpPercent[2] < 41.0f);

    net::ItemArrangementEvent pvp{};
    pvp.action = net::ItemArrangementEvent::Action::PvpStats;
    pvp.kills = 12u;
    pvp.deaths = 3u;
    pvp.pvpPoints = 450.5;
    sync.ApplyEvent(net::ZoneEvent{pvp});
    SYN_CHECK_EQ(sync.Wave4().ClassState().pvpKills, 12u);

    // 2. Journal [24,x]: NPC quest list + timer + give-up
    net::JournalWave4Event npcQuests{};
    npcQuests.action = net::JournalWave4Event::Action::NpcQuestList;
    npcQuests.npcQuestIndices = {301u, 302u};
    sync.ApplyEvent(net::ZoneEvent{npcQuests});
    SYN_CHECK_EQ(sync.Wave4().QuestJournal().offeredQuests.size(), std::size_t{2});

    net::JournalWave4Event qStart{};
    qStart.action = net::JournalWave4Event::Action::StartInform;
    qStart.questSlot = 0u;
    qStart.questIndex = 301u;
    sync.ApplyEvent(net::ZoneEvent{qStart});
    SYN_REQUIRE(!rpg.Quests().empty());

    net::JournalWave4Event qAbort{};
    qAbort.action = net::JournalWave4Event::Action::GiveUpResult;
    qAbort.questSlot = 0u;
    qAbort.questIndex = 301u;
    sync.ApplyEvent(net::ZoneEvent{qAbort});
    SYN_CHECK_EQ(sync.Wave4().QuestJournal().givenUpQuestCount, 1u);

    // 3. Store [12,x]: Buy balance sync + ExchangeRates + LimitedStock
    net::StoreWave4Event storeBuy{};
    storeBuy.action = net::StoreWave4Event::Action::BuySuccess;
    storeBuy.dalant = 88000u;
    storeBuy.gold = 120u;
    sync.ApplyEvent(net::ZoneEvent{storeBuy});
    SYN_CHECK_EQ(rpg.Dalant(), 88000u);
    SYN_CHECK_EQ(rpg.Gold(), 120u);

    net::StoreWave4Event stockEv{};
    stockEv.action = net::StoreWave4Event::Action::LimitedStock;
    stockEv.npcSerial = 5u;
    stockEv.stockEntries.push_back(net::StoreStockEntry{900u, 7u});
    sync.ApplyEvent(net::ZoneEvent{stockEv});
    SYN_CHECK_EQ(sync.Wave4().BagAndStore().limitedStocks.size(), std::size_t{1});

    // 4. Position [4,x]: LocalPlayerState + TrapFixPos + LimitMapWarp
    net::PositionWave4Event postureEv{};
    postureEv.action = net::PositionWave4Event::Action::LocalPlayerState;
    postureEv.errOrState = 1u;
    sync.ApplyEvent(net::ZoneEvent{postureEv});
    SYN_CHECK(sync.Wave4().EntityState().localPosture == ActorPosture::Sit);

    net::PositionWave4Event trapPos{};
    trapPos.action = net::PositionWave4Event::Action::TrapFixPos;
    trapPos.serial = 0x881u;
    trapPos.position = {40.0f, 0.0f, 80.0f};
    sync.ApplyEvent(net::ZoneEvent{trapPos});
    SYN_CHECK(store.FindBySerial(EntityKind::Trap, 0x881u).IsValid());

    // 5. Guild [27,x]: BattleStart/Score/Win + RoomEnter + Election
    net::GuildWave4Event gStart{};
    gStart.action = net::GuildWave4Event::Action::BattleStart;
    gStart.mapIndex = 10u;
    gStart.primaryName = "Opponents";
    gStart.remainSec = 600u;
    gStart.scoreA = 5u;
    gStart.scoreB = 2u;
    sync.ApplyEvent(net::ZoneEvent{gStart});
    SYN_CHECK(sync.Wave4().GuildState().battle.active);
    SYN_CHECK_EQ(sync.Wave4().GuildState().battle.selfScore, 5u);

    net::GuildWave4Event gWin{};
    gWin.action = net::GuildWave4Event::Action::BattleWin;
    sync.ApplyEvent(net::ZoneEvent{gWin});
    SYN_CHECK(!sync.Wave4().GuildState().battle.active);
    SYN_CHECK_EQ(sync.Wave4().GuildState().battle.result, 1);

    net::GuildWave4Event gRoom{};
    gRoom.action = net::GuildWave4Event::Action::RoomEnterResult;
    gRoom.errOrState = 10u;
    gRoom.mapIndex = 33u;
    gRoom.guildSerial = 0x444u;
    sync.ApplyEvent(net::ZoneEvent{gRoom});
    SYN_CHECK(sync.Wave4().GuildState().room.entered);
}
} // namespace synaptix::world::tests
