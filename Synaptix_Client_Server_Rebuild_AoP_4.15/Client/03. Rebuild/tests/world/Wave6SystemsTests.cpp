#include "TestHarness.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"
#include "world/WorldWave6Systems.h"

#include <cmath>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave6Systems, SmoothRemoteEntityInterpolationAndSnapThreshold)
{
    EntityStore store;

    // 1. Remote monster moves smoothly toward target and rotates via shortest-angle yaw
    SpawnDesc remote{};
    remote.kind = EntityKind::Monster;
    remote.netIndex = 1u;
    remote.netSerial = 0x201u;
    remote.position = {0.0f, 0.0f, 0.0f};
    remote.yaw = -3.0f;
    remote.flags = EntityFlag::Alive;
    const EntityId remoteId = store.Spawn(remote);

    // 2. Local avatar stays untouched by remote interpolation
    SpawnDesc local{};
    local.kind = EntityKind::Player;
    local.netIndex = 2u;
    local.netSerial = 0x100u;
    local.position = {0.0f, 0.0f, 0.0f};
    local.flags = EntityFlag::Alive | EntityFlag::LocalAvatar;
    const EntityId localId = store.Spawn(local);

    // 3. Very distant remote entity snaps cleanly instead of rubber-banding
    SpawnDesc farActor{};
    farActor.kind = EntityKind::Player;
    farActor.netIndex = 3u;
    farActor.netSerial = 0x202u;
    farActor.position = {0.0f, 0.0f, 0.0f};
    farActor.flags = EntityFlag::Alive;
    const EntityId farId = store.Spawn(farActor);

    {
        EntityColumns cols = store.Columns();
        cols.targetX[store.DenseIndexOf(remoteId)] = 40.0f;
        cols.targetZ[store.DenseIndexOf(remoteId)] = 0.0f;
        cols.targetX[store.DenseIndexOf(localId)] = 50.0f;
        cols.targetZ[store.DenseIndexOf(localId)] = 50.0f;
        cols.targetX[store.DenseIndexOf(farId)] = 500.0f;
        cols.targetZ[store.DenseIndexOf(farId)] = 0.0f;
    }

    const std::uint32_t moved = WorldWave6Systems::StepRemoteEntityInterpolation(store, 0.05f);
    SYN_CHECK_EQ(moved, 2u);

    const ConstEntityColumns c1 = store.ConstColumns();
    const std::uint32_t rIdx = store.DenseIndexOf(remoteId);
    const std::uint32_t lIdx = store.DenseIndexOf(localId);
    const std::uint32_t fIdx = store.DenseIndexOf(farId);
    SYN_CHECK(c1.x[rIdx] > 5.0f && c1.x[rIdx] < 40.0f);
    SYN_CHECK((c1.flags[rIdx] & EntityFlag::Moving) != 0u);
    SYN_CHECK_EQ(c1.animState[rIdx], 1u);
    // Shortest-angle delta from -3.0 rad toward +pi/2 passes through positive/wrapping arc cleanly
    SYN_CHECK(std::abs(WorldWave6Systems::ShortestAngleDeltaRad(c1.yaw[rIdx], std::atan2(40.0f, 0.0f))) <
              std::abs(WorldWave6Systems::ShortestAngleDeltaRad(-3.0f, std::atan2(40.0f, 0.0f))));
    // Local avatar must not be interpolated by remote interpolator
    SYN_CHECK_EQ(c1.x[lIdx], 0.0f);
    // Far entity snapped immediately
    SYN_CHECK_EQ(c1.x[fIdx], 500.0f);
    SYN_CHECK((c1.flags[fIdx] & EntityFlag::Moving) == 0u);

    // Finish convergence
    for (int step = 0; step < 30; ++step)
    {
        (void)WorldWave6Systems::StepRemoteEntityInterpolation(store, 0.05f);
    }
    const ConstEntityColumns c2 = store.ConstColumns();
    SYN_CHECK(std::abs(c2.x[store.DenseIndexOf(remoteId)] - 40.0f) < 0.06f);
    (void)WorldWave6Systems::StepRemoteEntityInterpolation(store, 0.05f);
    SYN_CHECK((store.ConstColumns().flags[store.DenseIndexOf(remoteId)] & EntityFlag::Moving) == 0u);
}

SYN_TEST(WorldWave6Systems, AcquireAssistTargetPrioritizesLeaderTargetAndFallsBackToNearestMonster)
{
    EntityStore store;
    EndgameSystems endgame;
    WorldWave6Systems w6;

    SYN_REQUIRE(endgame.InviteOrAddPartyMember(PartyMemberState{0x10u, "Leader"}));
    SYN_REQUIRE(endgame.InviteOrAddPartyMember(PartyMemberState{0x20u, "Follower"}));

    SpawnDesc nearMob{};
    nearMob.kind = EntityKind::Monster;
    nearMob.netIndex = 1u;
    nearMob.netSerial = 0x301u;
    nearMob.position = {10.0f, 0.0f, 0.0f};
    nearMob.flags = EntityFlag::Alive;
    (void)store.Spawn(nearMob);

    SpawnDesc leaderMob{};
    leaderMob.kind = EntityKind::Monster;
    leaderMob.netIndex = 2u;
    leaderMob.netSerial = 0x302u;
    leaderMob.position = {90.0f, 0.0f, 0.0f};
    leaderMob.flags = EntityFlag::Alive;
    const EntityId leaderMobId = store.Spawn(leaderMob);

    SpawnDesc corpseMob{};
    corpseMob.kind = EntityKind::Monster;
    corpseMob.netIndex = 3u;
    corpseMob.netSerial = 0x303u;
    corpseMob.position = {2.0f, 0.0f, 0.0f};
    corpseMob.flags = EntityFlag::Corpse;
    (void)store.Spawn(corpseMob);

    w6.SetPartyMemberTarget(0x10u, 0x302u);
    const AssistTargetResult assisted = w6.AcquireAssistTarget(store, endgame, {0.0f, 0.0f, 0.0f}, 0x20u, 200.0f);
    SYN_CHECK(assisted.entityId == leaderMobId);
    SYN_CHECK_EQ(assisted.targetSerial, 0x302u);
    SYN_CHECK(assisted.fromPartyLeader);

    // If leader's target is out of assist radius or cleared, pick nearest alive monster (skipping corpse at x=2)
    const AssistTargetResult fallback = w6.AcquireAssistTarget(store, endgame, {0.0f, 0.0f, 0.0f}, 0x20u, 50.0f);
    SYN_CHECK(!fallback.fromPartyLeader);
    SYN_CHECK_EQ(fallback.targetSerial, 0x301u);

    w6.ClearPartyMemberTarget(0x10u);
    const AssistTargetResult noLeaderTarget = w6.AcquireAssistTarget(store, endgame, {0.0f, 0.0f, 0.0f}, 0x20u, 200.0f);
    SYN_CHECK(!noLeaderTarget.fromPartyLeader);
    SYN_CHECK_EQ(noLeaderTarget.targetSerial, 0x301u);
}

SYN_TEST(WorldWave6Systems, MacroRunnerAutoPotionCooldownsAndTimedSlotsViaNetWorldSync)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    NetWorldSync sync(store, grid);

    core::MacroConfig cfg{};
    cfg.autoPotion.enabled = true;
    cfg.autoPotion.hpThresholdPct = 60u;
    cfg.autoPotion.fpThresholdPct = 40u;
    cfg.autoPotion.spThresholdPct = 25u;
    cfg.slots[0] = core::MacroSlotConfig{core::MacroSlotKind::SkillOrBuff, 105u, 2u, ""};
    cfg.slots[1] = core::MacroSlotConfig{core::MacroSlotKind::Chat, 0u, 3u, "/assist Leader"};
    cfg.slots[2] = core::MacroSlotConfig{core::MacroSlotKind::Potion, 3u, 2u, ""}; // CurePotion

    sync.Wave6().Macro().SetConfig(cfg);
    sync.Wave6().Macro().SetRunning(true);

    const PlayerVitalsSnapshot lowVitals{400u, 1000u, 100u, 500u, 50u, 400u};

    // Frame 1 (dt=0.5s): triggers HP, FP, SP auto-potions immediately, but timed slots haven't reached 2s/3s yet
    const auto cmds1 = sync.Wave6().Macro().Step(0.5f, lowVitals, sync.Wave5(), true);
    SYN_CHECK_EQ(cmds1.size(), std::size_t{3});
    SYN_CHECK(cmds1[0].kind == MacroCommandKind::AutoPotionHp);
    SYN_CHECK(cmds1[1].kind == MacroCommandKind::AutoPotionFp);
    SYN_CHECK(cmds1[2].kind == MacroCommandKind::AutoPotionSp);

    // Immediate re-step 0.2s later: auto-potions blocked by Wave5 cooldowns (1.0s)
    const auto cmds2 = sync.Wave6().Macro().Step(0.2f, lowVitals, sync.Wave5(), true);
    SYN_CHECK(cmds2.empty());

    // Advance Wave5 cooldowns + Macro timers past 2.0s while actor is stunned -> SkillOrBuff gated, CurePotion still fires
    sync.Wave5().SetActorCrowdControl(1u, true, 5.0f, false, 0.0f, false, 0.0f);
    sync.Wave5().Step(1.5f);
    const auto cmds3 = sync.Wave6().Macro().Step(1.5f, lowVitals, sync.Wave5(), sync.Wave5().CanActorAttack(1u));
    bool sawHpRetry = false;
    bool sawCureSlot = false;
    bool sawSkill = false;
    for (const MacroExecutionCommand& c : cmds3)
    {
        if (c.kind == MacroCommandKind::AutoPotionHp) sawHpRetry = true;
        if (c.kind == MacroCommandKind::SlotPotion && c.slotIndex == 2u) sawCureSlot = true;
        if (c.kind == MacroCommandKind::SlotSkillOrBuff) sawSkill = true;
    }
    SYN_CHECK(sawHpRetry);
    SYN_CHECK(sawCureSlot);
    SYN_CHECK(!sawSkill);

    // Clear CC and reach t=3.2s -> Chat & SkillOrBuff fire when elapsed >= interval
    sync.Wave5().ClearActorFlags(1u);
    const auto cmds4 = sync.Wave6().Macro().Step(1.0f, PlayerVitalsSnapshot{1000u, 1000u, 500u, 500u, 400u, 400u},
                                                 sync.Wave5(), sync.Wave5().CanActorAttack(1u));
    bool sawChat = false;
    for (const MacroExecutionCommand& c : cmds4)
    {
        if (c.kind == MacroCommandKind::SlotChat && c.slotIndex == 1u && c.chatCommand == "/assist Leader")
        {
            sawChat = true;
        }
    }
    SYN_CHECK(sawChat);
}
} // namespace synaptix::world::tests
