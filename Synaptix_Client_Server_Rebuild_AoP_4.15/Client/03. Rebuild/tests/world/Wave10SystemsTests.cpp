#include "TestHarness.h"
#include "world/WorldWave10Systems.h"

#include <array>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave10Systems, NpcClickGateSetTrackerAndMau156Fx)
{
    // 1. CNpc click gatekeeper (sub_460FA0)
    NpcClickContext npcCtx{};
    npcCtx.npcSerial = 0x301u;
    npcCtx.npcRaceCode = 0u;
    npcCtx.localRaceMask = 0x04u; // mismatch
    const auto raceDeny = EvaluateNpcClickInteraction(npcCtx);
    SYN_CHECK(!raceDeny.openedDialog);
    SYN_CHECK_EQ(raceDeny.errorStringId, 0x13Cu);

    npcCtx.localRaceMask = 0x01u;
    npcCtx.inGuild = true;
    npcCtx.guildRank = 5u;
    npcCtx.rawButtonCodes = {1u, 6u, 0x21u, 0x24u, 0x34u};
    const auto opened = EvaluateNpcClickInteraction(npcCtx);
    SYN_REQUIRE(opened.openedDialog);
    SYN_CHECK_EQ(static_cast<unsigned>(opened.buttonCount), 5u);
    SYN_CHECK(opened.buttonEnabled[0]);
    SYN_CHECK(!opened.buttonEnabled[1]); // case 6 disabled when inGuild
    SYN_CHECK(opened.triggeredGuildMasterSync);
    SYN_CHECK(opened.buttonEnabled[3]);  // case 0x24 enabled
    SYN_CHECK(!opened.buttonEnabled[4]); // case 0x34 disabled without siege flag

    // 2. Set-item effect tracker (sub_470E30)
    SetItemEffectTracker tracker;
    tracker.RegisterSetDef({10u, 3u, 0x01u, true});
    tracker.ApplyEquipChange(0u, 0x01u, true);
    tracker.ApplyEquipChange(1u, 0x01u, true);
    SYN_REQUIRE(tracker.ActiveSets().size() == std::size_t{1});
    SYN_CHECK(!tracker.ActiveSets()[0].bonusActive);
    tracker.ApplyEquipChange(2u, 0x01u, true);
    SYN_CHECK(tracker.ActiveSets()[0].bonusActive);
    tracker.ApplyEquipChange(0u, 0x01u, false);
    SYN_CHECK(!tracker.ActiveSets()[0].bonusActive);

    // 3. CUnitProc MAU model-156 thruster/dust/siege VFX (sub_764790)
    MauModel156FxState mau;
    MauModel156Input mauIn{};
    mauIn.moveSpeedRatio = 0.5f;
    mauIn.footHeightDelta = {0.4f, 1.8f};
    mauIn.actionState = MauModel156FxState::kSiegeActionId;
    mauIn.weaponSubMode = 3u;
    mauIn.animElapsedMs = 4100u;
    const auto mauRes = mau.Step(mauIn);
    SYN_CHECK(mauRes.thrusterPlaying);
    SYN_CHECK_EQ(mauRes.thrusterSoundId, 101508u);
    SYN_CHECK_EQ(mauRes.footDustCount, 1u);
    SYN_CHECK_EQ(mauRes.footDustVfxId, 0x2F2109CFu);
    SYN_CHECK(mauRes.siegeAttackFired);
    SYN_CHECK_EQ(mauRes.siegePrimaryVfxId, (3u << 24) | 0x201F09C2u);
    SYN_CHECK_EQ(mauRes.siegeSecondaryVfxId, (3u << 24) | 0x202F09C2u);
}

SYN_TEST(WorldWave10Systems, SfBuffBlinkPlanetAuxMainGameClickAndDamagedFeedback)
{
    // 4. CSF_Manager timed slots & low-time blink (sub_447260 / 448040 / 448B50)
    SfBuffSlotManager sf;
    sf.Initialize(1000u);
    SYN_CHECK_EQ(sf.UpsertSlot(0u, 2u, 501u, 3u, 10000u, 1000u), 1);
    SYN_CHECK_EQ(sf.UpsertSlot(0u, 2u, 501u, 1u, 5000u, 1100u), 0); // lower level ignored
    SYN_CHECK_EQ(sf.UpsertSlot(0u, 2u, 501u, 4u, 10000u, 1200u), 2); // higher level refreshes
    (void)sf.StepTimers(10400u); // 800ms remaining <= 10000/10
    SYN_REQUIRE(sf.Slots(0u).size() == std::size_t{1});
    SYN_CHECK(sf.Slots(0u)[0].lowTimeBlink);
    const auto expired = sf.StepTimers(11500u);
    SYN_CHECK_EQ(expired.size(), std::size_t{1});
    SYN_CHECK_EQ(expired[0], 501u);

    // 5. CPlanetWar aux asset path resolver (sub_8FA720)
    const auto aux = ResolvePlanetZoneAuxFiles("Map/NeutralB/NeutralB", /*checkDisk=*/false);
    SYN_CHECK_EQ(aux.lightmapPath.filename().string(), std::string("NeutralBLgt.R3T"));
    SYN_CHECK_EQ(aux.vertexPresetPath.filename().string(), std::string("NeutralB.rvp"));
    SYN_CHECK_EQ(aux.extScriptPath.filename().string(), std::string("NeutralBEXT.spt"));

    // 6. CGP_MainGame click & hotbar execution (sub_5478F0 / 547B90 / 548770)
    MainGameTargetClickInput click{};
    click.actorKind = 0u;
    click.clickedSerial = 0x801u;
    click.ctrlHeld = true;
    SYN_CHECK(EvaluateMainGameTargetClick(click).kind == MainGameClickOutcomeKind::CtrlFollowOrInspect);
    click.ctrlHeld = false;
    SYN_CHECK(EvaluateMainGameTargetClick(click).kind == MainGameClickOutcomeKind::SelectTarget);
    click.currentSelectedSerial = 0x801u;
    SYN_CHECK(EvaluateMainGameTargetClick(click).kind == MainGameClickOutcomeKind::AttackSelectedTarget);

    HotbarSkillSlotInput hotbar{};
    hotbar.targetSerial = 0x801u;
    SYN_CHECK(EvaluateHotbarSkillExecution(hotbar) == HotbarExecOutcomeKind::CastOnTarget);

    // 7. CCombat 'Damaged' feedback (sub_581F20)
    const std::array<CombatDamagedWireEntry, 2> dmgWire{{
        {0x901u, 65534u, 1u, 55u},
        {0x902u, 420u, 0u, 0u},
    }};
    const auto fb = ProcessCombatDamagedFeedback(dmgWire, 2u, true);
    SYN_REQUIRE(fb.size() == std::size_t{2});
    SYN_CHECK(fb[0].criticalMarker);
    SYN_CHECK_EQ(fb[0].appliedDamage, 0u);
    SYN_CHECK_EQ(fb[0].reflectDamage, 55u);
    SYN_CHECK_EQ(fb[0].feedbackTag, std::string("Damaged"));
    SYN_CHECK_EQ(fb[1].appliedDamage, 420u);
}
} // namespace synaptix::world::tests
