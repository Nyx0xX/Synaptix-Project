#include "TestHarness.h"
#include "world/CombatSystem.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"
#include "world/WorldWave7Systems.h"

#include <cmath>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave7Systems, ChatSlashCommandRouterAndAutoChatMacroCooldown)
{
    ChatCommandRouter router;
    router.SetLastWhisperSender("Healer");

    ChatRouterContext chatCtx{};
    chatCtx.selfName = "WarriorOne";
    chatCtx.playerLevel = 35u;
    chatCtx.inParty = true;
    chatCtx.inGuild = true;
    chatCtx.guildSenateRank = 3u;
    chatCtx.councilRank = 2u;
    chatCtx.isGm = true;
    chatCtx.serverUptimeSec = 3665u; // 01:01

    const auto p = router.ParseAndValidate("/p Need buffs!", chatCtx);
    SYN_CHECK(p.valid && p.kind == ChatSlashKind::Party && p.body == "Need buffs!");

    const auto w = router.ParseAndValidate("/w Ranger Meet at HQ", chatCtx);
    SYN_CHECK(w.valid && w.kind == ChatSlashKind::Whisper && w.targetName == "Ranger" && w.body == "Meet at HQ");

    const auto re = router.ParseAndValidate("/re On my way", chatCtx);
    SYN_CHECK(re.valid && re.kind == ChatSlashKind::LastWhisper && re.targetName == "Healer");

    const auto ordBad = router.ParseAndValidate(
        "/order This race order string is strictly longer than forty-eight characters!", chatCtx);
    SYN_CHECK(!ordBad.valid && ordBad.kind == ChatSlashKind::RaceOrder);

    const auto ordOk = router.ParseAndValidate("/order Push Crag Mine center!", chatCtx);
    SYN_CHECK(ordOk.valid && ordOk.kind == ChatSlashKind::RaceOrder);

    const auto selfInv = router.ParseAndValidate("/invite WarriorOne", chatCtx);
    SYN_CHECK(!selfInv.valid && selfInv.errorStringId == 0xA86u);

    const auto invOk = router.ParseAndValidate("/invite AllyTwo", chatCtx);
    SYN_CHECK(invOk.valid && invOk.targetName == "AllyTwo");

    const auto repOk = router.ParseAndValidate("/reprimand 2 ToxicGuy", chatCtx);
    SYN_CHECK(repOk.valid && repOk.kind == ChatSlashKind::Reprimand && repOk.sanctionType == 2u &&
              repOk.targetName == "ToxicGuy");

    const auto timeRes = router.ParseAndValidate("/time", chatCtx);
    SYN_CHECK(timeRes.valid && timeRes.kind == ChatSlashKind::CheckTime && timeRes.systemOutput == "01:01");

    ChatRouterContext lowCtx{};
    lowCtx.selfName = "Newbie";
    lowCtx.playerLevel = 15u;
    const auto tradeLow = router.ParseAndValidate("/t WTB Sword", lowCtx);
    SYN_CHECK(!tradeLow.valid && tradeLow.errorStringId == 0xA83u);

    // CMacroChattingProcessor: 5 lines @ 10s + 30s stop cooldown
    AutoChatMacroRunner macro;
    macro.SetLines({"L1", "L2", "", "L4", "L5"});
    SYN_REQUIRE(macro.Start());
    SYN_CHECK_EQ(macro.Step(0.1f), std::string("L1"));
    SYN_CHECK(macro.Step(5.0f).empty());
    SYN_CHECK_EQ(macro.Step(5.1f), std::string("L2"));
    SYN_CHECK_EQ(macro.Step(10.0f), std::string("L4"));
    SYN_CHECK_EQ(macro.Step(10.0f), std::string("L5"));
    SYN_CHECK_EQ(macro.Step(10.0f), std::string("L1"));

    macro.Stop();
    SYN_CHECK(!macro.Start()); // blocked by 30s cooldown
    (void)macro.Step(31.0f);
    SYN_CHECK(macro.Start());
}

SYN_TEST(WorldWave7Systems, MovementSpeedActionStateMachineAuraNpcFadeGestureExpPvpAndBuffSync)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    NetWorldSync sync(store, grid);
    CombatSystem combat;

    // 1. Native movement speed & clamping (150.0f * dt unless teleport)
    const float combatStep = WorldWave7Systems::ComputeFrameMoveStep(100.0f, 2.0f, 1.0f, true, false, 0.0f, false);
    SYN_CHECK(std::abs(combatStep - 85.0f) < 0.01f); // 100 * 0.55 + 2 * 15 = 85
    const float clampedStep = WorldWave7Systems::ComputeFrameMoveStep(200.0f, 5.0f, 1.0f, false, false, 0.0f, false);
    SYN_CHECK(std::abs(clampedStep - 150.0f) < 0.01f);
    const float tpStep = WorldWave7Systems::ComputeFrameMoveStep(300.0f, 0.0f, 1.0f, false, false, 0.0f, true);
    SYN_CHECK(std::abs(tpStep - 300.0f) < 0.01f);

    // 2. Action-ID state machine (0x50000000 -> 0x50000001 corpse -> Idle) & 0.7s aura fade
    sync.Wave7().SetActorAction(0x111u, WorldWave7Systems::kActionDieStart, 0.4f);
    SYN_CHECK(WorldWave7Systems::ActionCategoryOf(WorldWave7Systems::kActionDieStart) == ActionCategory::Die);
    sync.Wave7().TriggerActorAuraFade(0x111u, true);
    sync.StepSimulation(0.35f);
    SYN_CHECK(sync.Wave7().GetActorAction(0x111u).auraAlpha > 0.45f);
    sync.StepSimulation(0.40f);
    SYN_CHECK_EQ(sync.Wave7().GetActorAction(0x111u).actionId, WorldWave7Systems::kActionCorpse);
    SYN_CHECK(sync.Wave7().GetActorAction(0x111u).auraAlpha > 0.99f);

    // 3. NPC corpse fade (-0.01/frame), quest beacon, leash > 50.0
    sync.Wave7().UpsertNpcBehavior(0x222u, {100.0f, 0.0f, 0.0f}, true);
    sync.Wave7().MarkNpcCorpse(0x222u, true);
    sync.Wave7().StepNpcFrame(0x222u, {0.0f, 0.0f, 0.0f});
    const auto npc = sync.Wave7().GetNpcBehavior(0x222u);
    SYN_CHECK(npc.questBeaconActive && npc.leashedReturning);
    SYN_CHECK(std::abs(npc.corpseAlpha - 0.99f) < 0.002f);

    // 4. Emote MAU lockout, EXP Recovery, PvP Reset, Safe-Zone/Chaos PvP guard & Buff Expiry Sync
    SYN_CHECK(!sync.Wave7().TryPerformGesture(0x111u, 3u, true));
    SYN_CHECK(sync.Wave7().TryPerformGesture(0x111u, 3u, false));
    SYN_CHECK_EQ(sync.Wave7().LastGestureId(), 3u);

    sync.Wave7().OpenExpRecovery(901u, 500000ull);
    SYN_REQUIRE(sync.Wave7().ConfirmExpRecovery(true));
    sync.Wave7().ApplyExpRecoveryResult(true);
    SYN_CHECK(sync.Wave7().ExpRecovery().state == ExpRecoveryBoardState::Applied);

    sync.Wave7().PreparePvpReset(902u, 3u);
    SYN_REQUIRE(sync.Wave7().RequestPvpReset(2u, true));
    sync.Wave7().ApplyPvpResetResult(0u);
    SYN_CHECK_EQ(sync.Wave7().PvpReset().availableCharges, 1u);
    SYN_CHECK_EQ(sync.Wave7().PvpReset().resetCount, 1u);

    std::uint32_t pvpErr = 0u;
    SYN_CHECK(!WorldWave7Systems::CanTargetActorPvp(true, true, false, 0u, 0u, &pvpErr));
    SYN_CHECK_EQ(pvpErr, 0x13Bu);
    SYN_CHECK(WorldWave7Systems::CanTargetActorPvp(true, false, true, 0u, 0u));

    combat.OnBuffEvent(net::BuffStateEvent{true, 2u, 45u, 30u, 0x111u});
    SYN_REQUIRE(combat.ActiveBuffs().size() == std::size_t{1});
    SYN_CHECK(WorldWave7Systems::SyncExpiredBuff(combat, 0x111u, 2u, 45u));
    SYN_CHECK(combat.ActiveBuffs().empty());
}
} // namespace synaptix::world::tests
