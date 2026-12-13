#include "TestHarness.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"

namespace synaptix::world::tests
{
SYN_TEST(EndgameSystems, PartyGuildPatriarchMauAnimusSiegeMiningAndChipWar)
{
    EndgameSystems eg;

    // 1. Party: max 8 members, leader promotion on leave
    for (std::uint32_t i = 1; i <= 8; ++i)
    {
        SYN_REQUIRE(eg.InviteOrAddPartyMember(PartyMemberState{i, "P" + std::to_string(i)}));
    }
    SYN_CHECK(!eg.InviteOrAddPartyMember(PartyMemberState{9, "Overflow"}));
    SYN_CHECK(eg.PartyMembers()[0].leader);
    SYN_REQUIRE(eg.RemovePartyMember(1));
    SYN_CHECK(eg.PartyMembers()[0].leader);
    eg.ApplyPartyMemberEvent(net::PartyMemberEvent{2, 0.5f, 0.8f, 0.9f, 50, 1, 10.0f, 20.0f});
    SYN_CHECK(eg.PartyMembers()[0].hpRatio < 0.6f);

    // 2. Guild, Patriarch, Friends, Mail
    SYN_REQUIRE(eg.CreateOrJoinGuild("SynaptixGuild", 3, 0x12345678u));
    eg.StartGuildWar("RivalGuild");
    SYN_CHECK_EQ(eg.Guild().gvgOpponent, std::string("RivalGuild"));
    eg.SetPatriarch("ArchonOne", 10);
    SYN_REQUIRE(eg.CastPatriarchVote(555));
    SYN_CHECK(!eg.CastPatriarchVote(666));
    SYN_REQUIRE(eg.AddFriend("AllyOne"));
    SYN_CHECK(!eg.AddFriend("AllyOne"));
    eg.ReceiveMail(MailMessage{1, "Sys", "Reward", "Enjoy", 5000, false});
    SYN_CHECK_EQ(eg.Inbox().size(), 1u);

    // 3. Bellato MAU
    eg.RegisterMauSlot(0, MauUnitSlot{true, 1, {10, 11, 12, 13, 14, 15}, 800, 1000, 50, 100});
    SYN_REQUIRE(eg.MountMau(0));
    SYN_REQUIRE(eg.FireMauWeapon(10));
    SYN_CHECK_EQ(eg.Mau().hangar[0].ammoMain, 40u);
    SYN_REQUIRE(eg.RepairMau(0));
    SYN_CHECK_EQ(eg.Mau().hangar[0].durability, 1000u);
    SYN_REQUIRE(eg.DismountMau());

    // 4. Cora Animus
    SYN_REQUIRE(eg.SummonAnimus(AnimusClass::Isis, 0xAA01u, 55));
    eg.CommandAnimus(AnimusStance::Attack, 0xBB02u);
    SYN_CHECK(eg.Animus().summoned);
    SYN_CHECK_EQ(eg.Animus().targetSerial, 0xBB02u);
    eg.RecallAnimus();
    SYN_CHECK(!eg.Animus().summoned);

    // 5. Accretia Siege, Guard Towers & Mining
    SYN_REQUIRE(eg.DeploySiegeKit(7001, 50));
    eg.Step(2.0f);
    SYN_CHECK_EQ(eg.Siege().transitionRemainingSec, 0.0f);
    eg.PackSiegeKit();
    SYN_CHECK(!eg.Siege().deployed);

    for (int i = 0; i < 6; ++i)
    {
        SYN_CHECK(eg.DeployGuardTower());
    }
    SYN_CHECK(!eg.DeployGuardTower());
    eg.RecallGuardTower();
    SYN_CHECK_EQ(eg.ActiveTowers(), 5u);

    SYN_REQUIRE(eg.StartMining(1, 2));
    eg.Step(6.5f);
    SYN_CHECK_EQ(eg.Mining().oresExtracted, 2u);
    SYN_CHECK(eg.Mining().batteryPercent < 100.0f);

    // 6. Chip War full cycle
    eg.StartChipWar(3600);
    SYN_CHECK_EQ(eg.ChipWar().phase, ChipWarPhase::WarActive);
    eg.DamageControlChip(2, 100.0f);
    SYN_CHECK_EQ(eg.ChipWar().phase, ChipWarPhase::MiningPeriod);
    SYN_CHECK(eg.ChipWar().hskActive);
    SYN_CHECK_EQ(eg.ChipWar().winningRace, 2);
    eg.TriggerNuclearMissile(1, true);
    SYN_CHECK(eg.ChipWar().nuclearAlert[1]);
}

SYN_TEST(EndgameSystems, Wave1BuddyMailGuildRankAllianceAndDungeonState)
{
    EndgameSystems eg;
    RpgSystems rpg;
    rpg.SetBalances(1000u, 10u);

    // 1. Buddy list (CNetMsgProcessor_Buddy [31,x])
    SYN_REQUIRE(eg.AddOrUpdateBuddy(BuddyEntry{0x101u, "Rina", true, 3u, 0u}));
    SYN_REQUIRE(eg.AddOrUpdateBuddy(BuddyEntry{0x102u, "Kael", false, 0xFFu, 0xFFu}));
    SYN_CHECK_EQ(eg.OnlineBuddyCount(), std::size_t{1});
    SYN_REQUIRE(eg.SetBuddyOnline(0x102u, true, 5u, 1u));
    SYN_CHECK_EQ(eg.OnlineBuddyCount(), std::size_t{2});
    SYN_REQUIRE(eg.SetBuddyMap(0x102u, 7u, 2u));
    const BuddyEntry* kael = eg.FindBuddy(0x102u);
    SYN_REQUIRE(kael != nullptr);
    SYN_CHECK_EQ(kael->mapIndex, 7u);
    SYN_CHECK(eg.FindBuddyByName("Rina") != nullptr);
    eg.RecordPendingBuddyRequest(44u, 0x103u, "Vex");
    SYN_CHECK(eg.PendingBuddy().pending);
    SYN_CHECK_EQ(eg.PendingBuddy().requesterName, std::string("Vex"));
    eg.ClearPendingBuddyRequest();
    SYN_CHECK(!eg.PendingBuddy().pending);
    SYN_REQUIRE(eg.RemoveBuddyBySerial(0x101u));
    SYN_CHECK_EQ(eg.Buddies().size(), std::size_t{1});

    // 2. Mail inbox & outbox (CNetMsgProcessor_Post [58,x])
    const std::uint32_t outId = eg.QueueOutboxMail("Rina", "Supply", "Potions attached", 2500u, 13u, 0u, 5u);
    SYN_REQUIRE(outId > 0u);
    SYN_CHECK_EQ(eg.Outbox().size(), std::size_t{1});
    SYN_CHECK(eg.ConfirmSentMail(outId, true));

    MailMessage incoming{};
    incoming.mailId = 900u;
    incoming.sender = "Archon";
    incoming.subject = "Chip War Bonus";
    incoming.body = "Well fought.";
    incoming.attachedDalant = 5000u;
    incoming.attachTableCode = 13u;
    incoming.attachItemIndex = 1u;
    incoming.attachQuantityOrDur = 10u;
    eg.ReceiveMail(incoming);
    SYN_CHECK_EQ(eg.UnreadMailCount(), std::size_t{1});
    SYN_REQUIRE(eg.MarkMailRead(900u));
    SYN_CHECK_EQ(eg.UnreadMailCount(), std::size_t{0});
    SYN_REQUIRE(eg.ClaimMailAttachment(900u, &rpg));
    SYN_CHECK_EQ(rpg.Dalant(), 6000ull);
    SYN_CHECK_EQ(rpg.BagSlot(0).tableCode, 13u);
    SYN_CHECK_EQ(rpg.BagSlot(0).quantity, 10u);
    SYN_CHECK(!eg.ClaimMailAttachment(900u, &rpg));
    SYN_REQUIRE(eg.DeleteMail(900u));
    SYN_CHECK(eg.Inbox().empty());

    // 3. Guild extended rank, money, members & alliances (CNetMsgProcessor_Guild [27,x])
    std::vector<GuildMemberEntry> members{
        GuildMemberEntry{1001u, "Leader", 65u, 12000u, 1u, 5u, true},
        GuildMemberEntry{1002u, "Scout", 55u, 4500u, 2u, 1u, false},
    };
    eg.ApplyGuildDownload(0x7001u, "Vanguard", 4u, 0xABCDEF01u, 500000u, 1200u, 9800u, members);
    SYN_CHECK(eg.Guild().inGuild);
    SYN_CHECK_EQ(eg.Guild().guildSerial, 0x7001u);
    SYN_CHECK_EQ(eg.Guild().members.size(), std::size_t{2});
    SYN_REQUIRE(eg.SetGuildMemberRank(1002u, 3u));
    SYN_CHECK_EQ(eg.Guild().members[1].rank, 3u);
    SYN_REQUIRE(eg.SetGuildMemberOnline(1002u, true, 56u, 4600u));
    SYN_CHECK(eg.Guild().members[1].online);
    SYN_CHECK_EQ(eg.Guild().members[1].level, 56u);
    eg.SetGuildMoney(600000u, 1500u);
    SYN_CHECK_EQ(eg.Guild().guildDalant, 600000ull);
    eg.SetGuildAlliances({GuildAllianceEntry{0u, 1u, "Aegis", "Commander"}});
    SYN_CHECK_EQ(eg.Guild().alliances.size(), std::size_t{1});

    // 4. Dungeon gate & timer (CNetMsgProcessor_Dungeon [19,x])
    eg.SpawnDungeonGate(12u, 0xD001u, true);
    SYN_CHECK(eg.Dungeon().gateSpawned && eg.Dungeon().gateOpen);
    eg.EnterDungeon(24u, 900.0f, 30u);
    SYN_CHECK(eg.Dungeon().inDungeon);
    eg.UpdateDungeonTimer(600u, 14u);
    SYN_CHECK_EQ(eg.Dungeon().missionProgress, 14u);
    eg.Step(10.0f);
    SYN_CHECK(eg.Dungeon().remainingSec > 589.0f && eg.Dungeon().remainingSec < 591.0f);
    eg.ExitDungeon();
    SYN_CHECK(!eg.Dungeon().inDungeon);
    eg.DestroyDungeonGate(0xD001u);
    SYN_CHECK(!eg.Dungeon().gateSpawned);
}

SYN_TEST(EndgameSystems, Wave2SiegeAnimusMauTransportShipPatriarchAndNuclear)
{
    EndgameSystems eg;

    // 1. Siege Kit deploy/undeploy (CNetMsgProcessor_Siege [28,x])
    eg.ApplySiegeState(true, 410u, 0x2001u, 1u, 0u);
    SYN_CHECK(eg.Siege().deployed);
    SYN_CHECK_EQ(eg.Siege().kitItemIndex, 410u);
    SYN_CHECK_EQ(eg.Siege().ownerSerial, 0x2001u);
    eg.Step(2.0f);
    SYN_CHECK(eg.Siege().transitionRemainingSec <= 0.0f);
    eg.ApplySiegeState(false, 0u, 0x2001u, 0u, 7u);
    SYN_CHECK(eg.Siege().deployed);
    SYN_CHECK_EQ(eg.Siege().lastErrorCode, 7u);
    eg.ApplySiegeState(false, 410u, 0x2001u, 0u, 0u);
    SYN_CHECK(!eg.Siege().deployed);

    // 2. Animus summon/recall/HP/FP/EXP/level (CNetMsgProcessor_Summon [22,x])
    eg.ReconcileAnimusSummon(0u, AnimusClass::Isis, 0xA501u, 850u, 1000u, 300u, 500u, 123456ull, 42u);
    SYN_CHECK(eg.Animus().summoned);
    SYN_CHECK_EQ(eg.Animus().hp, 850u);
    SYN_CHECK_EQ(eg.Animus().fp, 300u);
    SYN_CHECK_EQ(eg.Animus().level, 42u);
    eg.SetAnimusHp(990u);
    eg.SetAnimusFp(450u);
    eg.UpdateAnimusExp(200000ull, 43u);
    SYN_CHECK_EQ(eg.Animus().hp, 990u);
    SYN_CHECK_EQ(eg.Animus().fp, 450u);
    SYN_CHECK_EQ(eg.Animus().exp, 200000ull);
    SYN_CHECK_EQ(eg.Animus().level, 43u);
    eg.ReconcileAnimusRecall(0u, 3u);
    SYN_CHECK(eg.Animus().summoned);
    eg.ReconcileAnimusRecall(0u, 0u);
    SYN_CHECK(!eg.Animus().summoned);

    // 3. MAU ride/repair/ammo/part durability (CNetMsgProcessor_Unit [23,x])
    eg.RegisterMauSlot(0u, MauUnitSlot{true, 2u, {10, 11, 12, 13, 14, 15}, 800u, 1000u, 50u, 100u});
    SYN_REQUIRE(eg.RefillMauAmmo(0u, 250u, 120u));
    SYN_CHECK_EQ(eg.Mau().hangar[0].ammoMain, 250u);
    SYN_CHECK_EQ(eg.Mau().hangar[0].ammoSub, 120u);
    SYN_REQUIRE(eg.SetMauPart(0u, 2u, 77u, 900u));
    SYN_REQUIRE(eg.UpdateMauPartDurability(0u, 450u, 2));
    SYN_CHECK_EQ(eg.Mau().hangar[0].partDurabilities[2], 450u);
    SYN_REQUIRE(eg.ConsumeMauBooster(0u, 40u));
    SYN_CHECK_EQ(eg.Mau().hangar[0].boosterFuel, 60u);
    SYN_REQUIRE(eg.UpdateMauGauge(0u, 600u));
    SYN_CHECK_EQ(eg.Mau().hangar[0].durability, 600u);
    SYN_REQUIRE(eg.MountMau(0u));
    SYN_REQUIRE(eg.RepairMau(0u));
    SYN_CHECK_EQ(eg.Mau().hangar[0].durability, 1000u);
    SYN_CHECK_EQ(eg.Mau().hangar[0].partDurabilities[2], 1000u);
    SYN_REQUIRE(eg.DestroyMauSlot(0u));
    SYN_CHECK(!eg.Mau().mounted);
    SYN_CHECK(!eg.MountMau(0u));
    SYN_REQUIRE(eg.ReturnMauSlot(0u));
    SYN_CHECK(!eg.Mau().hangar[0].owned);

    // 4. Transport Ship schedule/boarding (CNetMsgProcessor_TransportShip [33,x])
    eg.UpdateTransportShipSchedule(1u, false, 1u, 120u);
    SYN_CHECK(eg.TransportShip().phase == TransportShipPhase::Scheduled);
    eg.Step(5.0f);
    SYN_CHECK_EQ(eg.TransportShip().remainingSec, 115u);
    eg.UpdateTransportShipSchedule(0u, true, 1u, 0u);
    SYN_CHECK(eg.TransportShip().phase == TransportShipPhase::Arrived);
    eg.NotifyTransportShipDock(1u);
    SYN_CHECK(eg.TransportShip().phase == TransportShipPhase::Docked);
    eg.BoardTransportShip(true);
    SYN_CHECK(eg.TransportShip().boarded);
    SYN_CHECK_EQ(eg.TransportShip().ticketsConsumed, 1u);
    eg.NotifyTransportShipDepart();
    SYN_CHECK(eg.TransportShip().phase == TransportShipPhase::Departed);
    eg.DisembarkTransportShip();
    SYN_CHECK(!eg.TransportShip().boarded);

    // 5. Patriarch election & tax rate + Vote (CNetMsgProcessor_Patriarch [56,x] / Vote [26,x])
    net::PatriarchEvent candEv{};
    candEv.action = net::PatriarchEvent::Action::CandidateList;
    candEv.candidates.push_back(net::PatriarchCandidateEntry{1u, 99.5, 0x301u, "Aurelia", "Aegis"});
    eg.ApplyPatriarchEvent(candEv);
    SYN_CHECK_EQ(eg.Patriarch().candidates.size(), std::size_t{1});
    SYN_REQUIRE(eg.CastPatriarchVoteByName("Aurelia"));
    SYN_CHECK_EQ(eg.Patriarch().votedCandidateSerial, 0x301u);

    net::PatriarchEvent taxEv{};
    taxEv.action = net::PatriarchEvent::Action::TaxRate;
    taxEv.taxRate = 35u; // Native cap is 30%
    eg.ApplyPatriarchEvent(taxEv);
    SYN_CHECK_EQ(eg.Patriarch().taxRatePercent, 30u);

    net::PatriarchEvent winEv{};
    winEv.action = net::PatriarchEvent::Action::Winners;
    winEv.winners = {"Aurelia", "Darius", "Lyra", "Soren", "Kael"};
    eg.ApplyPatriarchEvent(winEv);
    SYN_CHECK_EQ(eg.Patriarch().archonName, std::string("Aurelia"));
    SYN_CHECK_EQ(eg.Patriarch().winners.size(), std::size_t{5});

    net::VoteEvent voteEv{};
    voteEv.action = net::VoteEvent::Action::Broadcast;
    voteEv.senderSerial = 0x55u;
    voteEv.message = "Push Crag?";
    voteEv.yesVotes = 12u;
    voteEv.noVotes = 3u;
    eg.ApplyVoteEvent(voteEv);
    SYN_CHECK(eg.Patriarch().pollActive);
    SYN_CHECK_EQ(eg.Patriarch().activeVoteYes, 12u);
    voteEv.action = net::VoteEvent::Action::VoteEnd;
    voteEv.yesVotes = 20u;
    eg.ApplyVoteEvent(voteEv);
    SYN_CHECK(!eg.Patriarch().pollActive);
    SYN_CHECK_EQ(eg.Patriarch().activeVoteYes, 20u);

    // 6. Nuclear warning/launch/impact countdown (CNetMsgProcessor_Nuclear [60,x])
    net::NuclearEvent nucEv{};
    nucEv.action = net::NuclearEvent::Action::DropStart;
    eg.ApplyNuclearEvent(nucEv);
    SYN_CHECK(eg.ChipWar().nuclearDropArmed);

    nucEv.action = net::NuclearEvent::Action::Warn;
    nucEv.raceCode = 2u;
    nucEv.missileIndex = 0u;
    nucEv.position = {100.0f, 10.0f, 200.0f};
    eg.ApplyNuclearEvent(nucEv);
    SYN_CHECK(eg.ChipWar().nuclearAlert[2]);
    SYN_REQUIRE(eg.ChipWar().nuclearMissiles.size() == std::size_t{1});
    eg.Step(3.0f);
    SYN_CHECK(eg.ChipWar().nuclearMissiles[0].countdownSec > 5.9f &&
              eg.ChipWar().nuclearMissiles[0].countdownSec < 6.1f);

    nucEv.action = net::NuclearEvent::Action::Launch;
    eg.ApplyNuclearEvent(nucEv);
    SYN_CHECK(eg.ChipWar().nuclearMissiles[0].phase == NuclearPhase::Launched);
    nucEv.action = net::NuclearEvent::Action::Impact;
    eg.ApplyNuclearEvent(nucEv);
    SYN_CHECK(eg.ChipWar().nuclearMissiles[0].phase == NuclearPhase::Detonated);
    SYN_CHECK(!eg.ChipWar().nuclearMissiles[0].warningActive);
    nucEv.action = net::NuclearEvent::Action::Cancel;
    eg.ApplyNuclearEvent(nucEv);
    SYN_CHECK(eg.ChipWar().nuclearMissiles.empty());
    SYN_CHECK(!eg.ChipWar().nuclearAlert[2]);
}

SYN_TEST(EndgameSystems, Wave3ExtendedPartyHskChipWarAndAutoMining)
{
    EndgameSystems eg;

    // 1. Extended Party: download, kick, leader, lock, buffs, applicants, disband [16,x]
    std::vector<PartyMemberState> members{
        PartyMemberState{0x11u, "Alpha", 1.0f, 1.0f, 1.0f, 60u, 1u, 0.0f, 0.0f, true},
        PartyMemberState{0x12u, "Bravo", 0.8f, 0.5f, 0.9f, 58u, 1u, 10.0f, 20.0f, false},
    };
    eg.ApplyPartyDownload(PartyLootRule::LeaderOnly, true, 0x11u, members);
    SYN_CHECK(eg.IsPartyLocked());
    SYN_CHECK(eg.LootRule() == PartyLootRule::LeaderOnly);
    SYN_REQUIRE(eg.UpdatePartyMemberBuff(0x12u, 405u, true));
    SYN_REQUIRE(eg.UpdatePartyMemberVitals(0x12u, 0.4f, 0.6f, 0.7f));
    SYN_CHECK(eg.PartyMembers()[1].activeBuffs.size() == std::size_t{1});
    SYN_CHECK(eg.PartyMembers()[1].hpRatio < 0.45f);
    SYN_REQUIRE(eg.UpdatePartyMemberBuff(0x12u, 405u, false));
    SYN_CHECK(eg.PartyMembers()[1].activeBuffs.empty());

    eg.RecordPartyApplicant(7u, 0x13u, "Charlie");
    SYN_CHECK_EQ(eg.PartyApplicants().size(), std::size_t{1});
    SYN_REQUIRE(eg.AcceptOrRejectPartyApplicant(0x13u, true));
    SYN_CHECK_EQ(eg.PartyMembers().size(), std::size_t{3});
    SYN_CHECK(eg.PartyApplicants().empty());

    SYN_REQUIRE(eg.KickPartyMember(0x12u));
    SYN_CHECK_EQ(eg.PartyMembers().size(), std::size_t{2});
    eg.DisbandParty();
    SYN_CHECK(eg.PartyMembers().empty());
    SYN_CHECK(!eg.IsPartyLocked());

    // 2. Full HSKQuest Chip War state [25,x]
    eg.StartChipWar(1800u);
    eg.SetAllChipHp(92.5f, 75.0f, 40.0f);
    eg.SetChipWarChipHolder(2u, 0x999u, "ChipRunner");
    SYN_CHECK_EQ(eg.ChipWar().chipHolderRace, 2u);
    SYN_CHECK_EQ(eg.ChipWar().chipHolderName, std::string("ChipRunner"));
    eg.SetHolystoneKeeperState(1u, 65.0f, true);
    SYN_CHECK(eg.ChipWar().hskActive && eg.ChipWar().holyStoneKeeperAwake);
    eg.SetMineControlRace(0u);
    SYN_CHECK_EQ(eg.ChipWar().mineControlRace, 0u);
    eg.SetChipWarPhase(ChipWarPhase::MiningPeriod, 1200u, 0, false);
    SYN_CHECK_EQ(eg.ChipWar().winningRace, 0);

    // 3. Auto-Mining & battery ticks [14,x]
    SYN_REQUIRE(eg.StartAutoMining(0xAA10u, 2u, 1u, 3u));
    SYN_CHECK(eg.Mining().autoMiningActive);
    eg.Step(6.0f);
    SYN_CHECK_EQ(eg.Mining().autoMinerBattery, 1u);
    SYN_CHECK_EQ(eg.Mining().oresExtracted, 2u);
    eg.RecordAutoMinedOre(501u);
    SYN_CHECK_EQ(eg.Mining().autoExtractedOres.size(), std::size_t{1});
    eg.UpdateAutoMinerBattery(0u, 1u);
    SYN_CHECK(!eg.Mining().autoMiningActive);
}

SYN_TEST(EndgameSystems, Wave3NetWorldSyncWarPartyMiningCashAndNotify)
{
    EntityStore store;
    SpatialGrid grid;
    NetWorldSync sync(store, grid);
    EndgameSystems eg;
    RpgSystems rpg;
    sync.SetEndgameSystems(&eg);
    sync.SetRpgSystems(&rpg);

    net::PartyExtendedEvent partyJoin{};
    partyJoin.action = net::PartyExtendedEvent::Action::JoinerList;
    partyJoin.lootMode = 2u;
    partyJoin.flag = true;
    partyJoin.serial = 1001u;
    partyJoin.members.push_back(net::PartyMemberListEntry{1u, 1001u, "Leader"});
    partyJoin.members.push_back(net::PartyMemberListEntry{2u, 1002u, "Medic"});
    sync.ApplyEvent(net::ZoneEvent{partyJoin});
    SYN_CHECK(eg.IsPartyLocked());
    SYN_CHECK(eg.LootRule() == PartyLootRule::LeaderOnly);
    SYN_CHECK_EQ(eg.PartyMembers().size(), std::size_t{2});

    net::HskWarEvent hsk{};
    hsk.action = net::HskWarEvent::Action::ChipHolder;
    hsk.raceCode = 1u;
    hsk.serial = 2002u;
    hsk.name = "CoraRunner";
    sync.ApplyEvent(net::ZoneEvent{hsk});
    SYN_CHECK_EQ(eg.ChipWar().chipHolderRace, 1u);
    SYN_CHECK_EQ(eg.ChipWar().chipHolderSerial, 2002u);

    net::BattleDungeonEvent bd{};
    bd.action = net::BattleDungeonEvent::Action::EnterResult;
    bd.errCode = 0u;
    bd.mapCode = 12u;
    bd.limitSec = 900u;
    bd.goalOrParam = 40u;
    sync.ApplyEvent(net::ZoneEvent{bd});
    SYN_CHECK(eg.Dungeon().inDungeon);
    SYN_CHECK_EQ(eg.Dungeon().mapIndex, 12u);

    net::ResourceEvent mineEv{};
    mineEv.action = net::ResourceEvent::Action::AutoMineState;
    mineEv.machineOrPlayerSerial = 0x5555u;
    mineEv.opCode = 3u;
    mineEv.oreIndex = 2u;
    mineEv.batteryOrDur = 10u;
    mineEv.machineItems.push_back(net::AutoMineItemEntry{0u, 801u, 1u, 1u, 2u, 1u});
    sync.ApplyEvent(net::ZoneEvent{mineEv});
    SYN_CHECK(eg.Mining().autoMiningActive);
    SYN_CHECK_EQ(eg.Mining().autoExtractedOres.size(), std::size_t{1});

    net::CashShopEvent csOpen{};
    csOpen.action = net::CashShopEvent::Action::OpenAck;
    csOpen.cashBalance = 7500u;
    sync.ApplyEvent(net::ZoneEvent{csOpen});
    SYN_CHECK(eg.CashShop().open);
    SYN_CHECK_EQ(eg.CashShop().cashBalance, 7500u);

    net::CashShopEvent csBuy{};
    csBuy.action = net::CashShopEvent::Action::PurchaseResult;
    csBuy.cashBalance = 6000u;
    csBuy.itemCode = 9001u;
    csBuy.purchasedItems.push_back(net::CashShopPurchasedItem{1u, 777u, 5u, 0xFFFFFFFFu, 512u, 0u, 0u});
    sync.ApplyEvent(net::ZoneEvent{csBuy});
    SYN_CHECK_EQ(eg.CashShop().cashBalance, 6000u);
    SYN_CHECK_EQ(rpg.BagSlot(0).itemIndex, 777u);

    net::NotifyEvent notifyEv{};
    notifyEv.action = net::NotifyEvent::Action::Banner;
    notifyEv.code = 42u;
    sync.ApplyEvent(net::ZoneEvent{notifyEv});
    SYN_CHECK_EQ(sync.LastNotifyCode(), 42u);

    net::BillingEvent billEv{};
    billEv.billingType = 2;
    billEv.remainSecOrMin = 3600;
    sync.ApplyEvent(net::ZoneEvent{billEv});
    SYN_CHECK_EQ(sync.BillingType(), 2);
    SYN_CHECK_EQ(sync.BillingRemainSeconds(), 3600);

    net::MapExtendedEvent mapEv{};
    mapEv.action = net::MapExtendedEvent::Action::BindPointResult;
    mapEv.recIndex = 19u;
    sync.ApplyEvent(net::ZoneEvent{mapEv});
    SYN_CHECK_EQ(sync.LastBindRecIndex(), 19u);

    net::ChatExtendedEvent chatEv{};
    chatEv.action = net::ChatExtendedEvent::Action::SystemPopup;
    chatEv.text = "Chip War begins!";
    sync.ApplyEvent(net::ZoneEvent{chatEv});
    SYN_CHECK_EQ(sync.LastExtendedChatText(), std::string("Chip War begins!"));
}
} // namespace synaptix::world::tests
