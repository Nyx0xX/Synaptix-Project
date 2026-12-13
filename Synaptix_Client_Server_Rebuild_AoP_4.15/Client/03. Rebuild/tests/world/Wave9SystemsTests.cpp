#include "TestHarness.h"
#include "world/EntityStore.h"
#include "world/WorldWave9Systems.h"

#include <array>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave9Actors, AvatarGatesCommandsDebugDumpAndAppliedSf)
{
    // 1. CAvatar 30.0u interaction gate (sub_407A90)
    std::vector<AvatarGateWindowState> windows{
        {AvatarGateWindowId::NpcShop, 101u, true, false, false, true, false, {35.0f, 0.0f, 0.0f}},
        {AvatarGateWindowId::Trade, 102u, true, false, true, true, false, {50.0f, 0.0f, 0.0f}},
        {AvatarGateWindowId::UnitGarage, 103u, true, false, false, true, false, {10.0f, 0.0f, 0.0f}},
    };
    const auto closed = EvaluateAvatarInteractionGates({0.0f, 0.0f, 0.0f}, /*isShopBusy=*/true, windows);
    SYN_CHECK_EQ(closed.size(), std::size_t{1});
    SYN_CHECK(closed[0] == AvatarGateWindowId::NpcShop);
    SYN_CHECK(!windows[0].open);
    SYN_CHECK(windows[1].open);
    SYN_CHECK(windows[2].open);

    // 2. CAvatar command dispatcher 4864..4913 (sub_40A300)
    const auto atk = DispatchAvatarCommand(4864u, 0u, 0u, false, 777u);
    SYN_CHECK(atk.kind == AvatarCommandResultKind::AttackStart);
    SYN_CHECK_EQ(atk.param0, 777u);
    const auto toggle = DispatchAvatarCommand(4866u, 0u, 0u, false, 0u);
    SYN_CHECK(toggle.kind == AvatarCommandResultKind::ToggleCombatMode);
    SYN_CHECK(toggle.combatModeAfter);
    SYN_CHECK(DispatchAvatarCommand(4882u, 0u, 0u, true, 99u).kind == AvatarCommandResultKind::InteractTarget);
    SYN_CHECK(DispatchAvatarCommand(4912u, 0u, 0u, true, 0u).kind == AvatarCommandResultKind::RequestRevival);

    // 3. CAvatarDebugDump (sub_52D230)
    AvatarDebugSnapshot snap{};
    snap.name = "AegisTester";
    snap.boneId = 0x102u;
    snap.raceGenderCode = 2u;
    snap.helmet = {true, 0x1101u, 5};
    snap.weapon = {true, 0x2202u, 9};
    const auto lines = FormatAvatarDebugDump(snap);
    SYN_REQUIRE(lines.size() >= std::size_t{6});
    SYN_CHECK_EQ(lines[0], std::string("Name : AegisTester"));
    SYN_CHECK_EQ(lines[1], std::string("Bone ID : 102"));
    SYN_CHECK_EQ(lines[2], std::string("Helmet ID : 1101, DT Index : 5"));

    // 4. CAppliedSF accumulate & revert (sub_446280)
    ActorStatBlock stats{};
    stats.maxHp = 1000.0f;
    stats.defense = 100;
    ApplySfStatModifier(stats, 2u, 250.0f, true);
    ApplySfStatModifier(stats, 6u, 15.0f, true);
    ApplySfStatModifier(stats, 33u, 40.0f, true);
    ApplySfStatModifier(stats, 13u, 1.0f, true);
    SYN_CHECK_EQ(stats.maxHp, 1250.0f);
    SYN_CHECK_EQ(stats.elementalResist[6], 15.0f);
    SYN_CHECK_EQ(stats.defense, 140);
    SYN_CHECK_EQ(static_cast<int>(stats.detectRank), 1);

    ApplySfStatModifier(stats, 2u, 250.0f, false);
    ApplySfStatModifier(stats, 6u, 15.0f, false);
    ApplySfStatModifier(stats, 33u, 40.0f, false);
    ApplySfStatModifier(stats, 13u, 1.0f, false);
    SYN_CHECK_EQ(stats.maxHp, 1000.0f);
    SYN_CHECK_EQ(stats.elementalResist[0], 0.0f);
    SYN_CHECK_EQ(stats.defense, 100);
    SYN_CHECK_EQ(static_cast<int>(stats.detectRank), 0);
}

SYN_TEST(WorldWave9Actors, GmChatPrefixesCharacterMgrNpcFilterAndPortal)
{
    // 5. CChatSystem %/!/# prefixes (sub_438CE0)
    const auto shout = ParseGmChatPrefixCommand("#Server Restart", "GMOne");
    SYN_REQUIRE(shout.handled);
    SYN_CHECK(shout.action == GmChatAction::GmSelfShout);
    SYN_CHECK_EQ(shout.formattedMessage, std::string("GM - GMOne : Server Restart"));

    const auto town = ParseGmChatPrefixCommand("%town", "GMOne");
    SYN_CHECK(town.action == GmChatAction::TownRecall);
    SYN_CHECK_EQ(town.numericArg, -1);

    const auto moveCmd = ParseGmChatPrefixCommand("%move PlayerTwo", "GMOne");
    SYN_CHECK(moveCmd.action == GmChatAction::TeleportTarget);
    SYN_CHECK_EQ(moveCmd.argument, std::string("PlayerTwo"));

    const auto moncall = ParseGmChatPrefixCommand("%moncall 012300", "GMOne");
    SYN_CHECK(moncall.action == GmChatAction::MonsterCall);
    SYN_CHECK_EQ(moncall.monsterAnimId, ((0x012300u >> 8u) << 12u) | 0xB0u);

    SYN_CHECK(ParseGmChatPrefixCommand("%removesfdelay Alice", "GMOne").action == GmChatAction::RemoveSfDelay);
    SYN_CHECK(ParseGmChatPrefixCommand("%networkmonitor", "GMOne").action == GmChatAction::ToggleNetworkMonitor);

    // 6. CCharacterMgr 0..11 & CNpc catalog filter (sub_511C80 / sub_4602E0)
    EntityStore store;
    CharacterMgrRegistry mgr;
    mgr.SetKeeperRaceTag(2u);
    SYN_REQUIRE(mgr.SpawnOrGetActor(NativeActorType::HolyStoneKeeper, 0x501u, store));
    SYN_REQUIRE(mgr.SpawnOrGetActor(NativeActorType::Trap, 0x502u, store));
    const auto* keeper = mgr.FindActor(NativeActorType::HolyStoneKeeper, 0x501u);
    SYN_REQUIRE(keeper != nullptr);
    SYN_CHECK_EQ(static_cast<unsigned>(keeper->raceTag), 2u);
    SYN_CHECK(!mgr.SpawnOrGetActor(NativeActorType::Count, 0x503u, store));

    NpcInitDescriptor npcDesc{};
    npcDesc.npcIndex = 12u;
    npcDesc.baseItems = {{100u, 1u, 0xFFu, false}};
    npcDesc.eventItems = {{200u, 0xDu, 8u, true}, {201u, 0xDu, 2u, true}};
    const auto npcRes = InitializeNpcCatalog(npcDesc, /*localRaceCode=*/0u, true, false);
    SYN_CHECK_EQ(npcRes.displayName, std::string("Unknown NPC"));
    SYN_CHECK_EQ(npcRes.filteredItems.size(), std::size_t{2});

    // 7. CGP_MainGame portal request & ArrivedMap reset (sub_42AB20 / sub_42B1E0)
    PortalTransitionState portal{};
    portal.currentMapId = 1u;
    SYN_REQUIRE(portal.RequestMoveToPortal(4u, 2u, PortalRequestPreconditions{}));
    SYN_CHECK(portal.phase == PortalPhase::Requested);
    portal.CompleteMapLoad();
    SYN_CHECK(portal.phase == PortalPhase::Loading);
    portal.HandleArrivedMap(store);
    SYN_CHECK_EQ(portal.currentMapId, 2u);
    SYN_CHECK_EQ(portal.clearedEntityCount, 2u);
    SYN_CHECK_EQ(store.Count(), std::size_t{0});
}

SYN_TEST(WorldWave9Procs, TrapCrystalUnitAndPlayerProcParity)
{
    TrapRuntimeState trap{};
    trap.serial = 0x901u;
    trap.ownerOwnedOrParty = false;
    trap.localHasDetector = true;
    trap.activeDetonateTimer = true;
    trap.Step(10000u);
    SYN_CHECK(trap.visualState == TrapStealthState::Detected);
    SYN_CHECK_EQ(trap.attachedVfxId, 0xF0A31001u);
    SYN_CHECK(trap.activeDetonateTimer);
    trap.Step(25000u);
    SYN_CHECK(!trap.activeDetonateTimer);
    SYN_CHECK_EQ(TrapRuntimeState::MapActionToAnimSlot(0x60000000u), 2);

    CrystalRuntimeState crystal{};
    crystal.UpdateFromFlags(true, true);
    SYN_CHECK(crystal.visualState == CrystalVisualState::On);
    SYN_CHECK_EQ(crystal.ActiveEffectPath(), std::string_view(".\\CHEF\\EFF\\CRYSTAL\\CRYSTALON.EFF"));
    crystal.UpdateFromFlags(false, true);
    SYN_CHECK(crystal.visualState == CrystalVisualState::Chip);
    crystal.SetServerState(0u);
    SYN_CHECK(crystal.visualState == CrystalVisualState::Off);

    UnitProcRuntime unitProc;
    unitProc.SetPartActive(0u, true, 101u);
    unitProc.SetPartActive(6u, true, 107u);
    unitProc.StepEffects(1u, 7u, 2u, 4u);
    SYN_CHECK_EQ(unitProc.ActivePartCount(), std::size_t{2});
    SYN_CHECK_EQ(unitProc.CombatAuraVfxId(), 301400432u);
    SYN_CHECK_EQ(unitProc.ThrusterVfxId(), 1496420353u);
    SYN_CHECK_EQ(unitProc.ShoulderVfxId(), 1496420359u);

    PlayerProcRuntime playerProc;
    playerProc.SetPartActive(6u, true, 500u, true);
    playerProc.SetPartActive(9u, true, 501u, false);
    SYN_CHECK(playerProc.WeaponDrawFlag(6u));
    SYN_CHECK_EQ(playerProc.ActiveRenderedCount(true, false), std::size_t{1});
    SYN_CHECK_EQ(playerProc.ActiveRenderedCount(true, true), std::size_t{2});
    SYN_CHECK_EQ(playerProc.ResolveCockpitLinkVfxId(1u, 0u), -400502784);
    SYN_CHECK(playerProc.ComputeRecoilPitchDeg(0.2f) <= -29.9f);
}
} // namespace synaptix::world::tests
