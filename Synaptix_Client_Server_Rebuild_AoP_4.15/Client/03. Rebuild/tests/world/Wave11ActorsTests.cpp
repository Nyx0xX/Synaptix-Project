#include "TestHarness.h"
#include "world/WorldWave11Actors.h"

#include <array>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave11Actors, PlayerAndUnitProcVisualSlotsAnimAndVfx)
{
    // 1. CPlayerProc equip & reset (sub_00456FE0, sub_00457250, sub_00457380, sub_004546F0)
    PlayerProcState proc{};
    proc.raceCode = 4u; // Accretia -> 1.5f weapon scale
    proc.hasAnimMesh = true;
    PlayerEquipItemInput weaponIn{};
    weaponIn.valid = true;
    weaponIn.rawSlotKind = 6u;
    weaponIn.itemId = 0x1200u;
    weaponIn.serial = 0x99u;
    weaponIn.tableId = 7u;
    weaponIn.upgradeLevel = 4u;
    SYN_REQUIRE(EquipPlayerVisualSlotFromItem(proc, weaponIn));
    SYN_CHECK(proc.slots[6].occupied);
    SYN_CHECK_EQ(proc.slots[6].scale, 1.5f);
    SYN_CHECK_EQ(proc.slots[6].serial, 0x99u);

    PlayerEquipItemInput siegeIn{};
    siegeIn.valid = true;
    siegeIn.rawSlotKind = 27u;
    siegeIn.itemId = 0x33u;
    siegeIn.slotOccupiedInWrapper = true;
    SYN_CHECK(!EquipPlayerVisualSlotIfEmpty(proc, siegeIn));
    siegeIn.slotOccupiedInWrapper = false;
    SYN_REQUIRE(EquipPlayerVisualSlotIfEmpty(proc, siegeIn));
    SYN_CHECK(proc.slots[10].occupied);

    PlayerEquipItemInput cloakIn{};
    cloakIn.valid = true;
    cloakIn.rawSlotKind = 5u;
    cloakIn.itemId = 0x20u; // < 0x50 maps to slot 9
    SYN_REQUIRE(EquipPlayerVisualSlotFromItem(proc, cloakIn));
    SYN_CHECK(proc.slots[9].occupied);

    const std::size_t resetSlots = ResetPlayerProcEquipSlots(proc);
    SYN_CHECK_EQ(resetSlots, std::size_t{3});
    SYN_CHECK(proc.slot10SpecialChecked);
    SYN_CHECK_EQ(proc.weaponTrailDetachedCount, 1u);

    // 2. Player & Unit VFX descriptors (sub_004552D0, 455400, 455540, 455740, 455940, 455A00)
    proc.slots[6].occupied = true;
    proc.slots[10].occupied = true;
    const auto atkDesc = BuildPlayerAttackVfxDesc(proc, 0x60000000u, true, 0xABC1u, 3u);
    SYN_CHECK_EQ(atkDesc.kind, 1u);
    SYN_CHECK_EQ(atkDesc.vfxId, (4u << 16) | 16u);
    SYN_CHECK_EQ(atkDesc.targetSerial, 0xABC1u);

    const auto rngDesc = BuildPlayerRangeVfxDesc(proc, 0x70000004u, 0x11223300u, 2u, 0u, 0u);
    SYN_CHECK_EQ(rngDesc.kind, 8u);
    SYN_CHECK_EQ(rngDesc.vfxId, 0x11223332u);

    const auto act9 = BuildPlayerAction9VfxDesc(proc, 0x9000000Cu, 0x22334400u, 1u);
    SYN_CHECK_EQ(act9.kind, 8u);
    SYN_CHECK_EQ(act9.vfxId, 0x22334471u);

    const auto act10 = BuildPlayerAction10VfxDesc(proc, 0xA0000070u);
    SYN_CHECK_EQ(act10.vfxId, (4u << 16) | (16u * 20u));

    SkillWeaponItemContext skill{};
    skill.valid = true;
    skill.hasSkillData = true;
    skill.tableIndex = 5u;
    skill.baseLevel = 4u;
    skill.bonusLevel = 2u;
    skill.hasAttackElement = true;
    skill.skillGroup = 4u;
    skill.weaponSubClass = 2u;
    skill.masterClass = 1u;
    SYN_CHECK_EQ(BuildForceVfxId(0x40000002u, skill), (16 * 5) | 4);
    SYN_CHECK_EQ(BuildSkillVfxId(0x30000001u, skill), (5 << 8) | 5);

    // 3. Anim candidate resolution (sub_00455EC0 / 456030..4562B0 / 456490 / 456660 / 456710)
    PlayerTargetHeightContext hCtx{};
    hCtx.hasTarget = true;
    hCtx.selfY = 30.0f;
    hCtx.targetY = 10.0f;
    SYN_CHECK_EQ(static_cast<unsigned>(ClassifyPlayerTargetHeight(hCtx)), 2u);

    const auto skillCode = BuildPlayerSkillAnimCode(1u, 1u, skill);
    SYN_CHECK_EQ(skillCode, (1u << 8) | 16u | 6u);

    const auto forceCands = BuildPlayerForceAnimCandidates(1u, 1u, 0x40000002u, skill, 0x0500u);
    SYN_REQUIRE(forceCands.size() == std::size_t{4});
    SYN_CHECK_EQ(forceCands[0], static_cast<std::int32_t>((1u << 28) | (5u << 12) | (0x0500u >> 4) | 1u));

    const auto genCands = GeneratePlayerAnimCandidates(0u, 0u, 0x20000001u, 5u, 0x03u, 1u);
    SYN_REQUIRE(!genCands.empty());
    PlayerProcAnimLookupInput animIn{};
    animIn.actionId = 0x20000001u;
    animIn.hasWeapon = true;
    animIn.weaponItemCode = 0x0300u;
    const std::array<std::uint32_t, 1> avail{genCands[2]};
    const auto resolved = ResolvePlayerProcActionAnim(animIn, avail);
    SYN_CHECK(resolved.resolved);
    SYN_CHECK_EQ(resolved.resolvedAnimId, genCands[2]);

    // 4. CUnitProc (sub_00457E30, 4584F0, 458950)
    UnitProcState unit{};
    unit.frameId = 2u;
    unit.gender = 1u;
    unit.armSlotKind = 42u;
    unit.armSubType = 3u;
    unit.partSlots[0].occupied = true;
    unit.partSlots[0].hasMesh = true;
    SYN_CHECK_EQ(ResetUnitProcPartSlots(unit), std::size_t{1});
    SYN_CHECK(unit.subMeshReset);
    const auto uVfx = BuildUnitAction6VfxDesc(unit, 0x60000005u, true, 0x777u);
    SYN_CHECK_EQ(uVfx.kind, 9u);
    SYN_CHECK_EQ(uVfx.vfxId, (2u << 20) | 3u);
    const auto uAnims = BuildUnitAnimCandidates(unit, 5u);
    SYN_REQUIRE(uAnims.size() == std::size_t{2});
    SYN_CHECK_EQ(uAnims[0], (2u << 28) | (2u << 24) | (5u << 16) | (2u << 12) | (16u * 3u));
}

SYN_TEST(WorldWave11Actors, CharacterMoveSfDeathVfxCompatVisualAndCollision)
{
    // 1. CCharacter move step & ground snap (sub_00440550)
    CharacterMoveStepInput moveIn{};
    moveIn.isPlayerKind = true;
    moveIn.hasTargetMove = true;
    moveIn.targetPos = {10.0f, 0.0f, 20.0f};
    moveIn.moveStoppedByStep = true;
    moveIn.hasGroundSnap = true;
    moveIn.snappedGroundY = 4.5f;
    moveIn.pathWaypointReached = true;
    moveIn.hasSlideFallback = true;
    moveIn.slideTargetPos = {12.0f, 4.5f, 22.0f};
    const auto moveOut = StepCharacterMoveAndSnap(moveIn);
    SYN_CHECK_EQ(moveOut.turnSpeed, 3.0f);
    SYN_CHECK(moveOut.startedPathTurn);
    SYN_CHECK(moveOut.slidToNextWaypoint);
    SYN_CHECK_EQ(moveOut.position.y, 4.5f);
    SYN_CHECK_EQ(moveOut.targetPos.x, 12.0f);

    // 2. Active SF loop & modes 1..4 (sub_00440AD0, 440D40, 440F80)
    CharacterSfLoopInput sfIn{};
    sfIn.comboStepReady = true;
    sfIn.isCasterLocalOrPlayer = true;
    sfIn.casterRange = 40.0f;
    sfIn.flagA4 = true;
    sfIn.flagA5 = true;
    std::array<CharacterSfQueueEntry, 2> sfEntries{};
    sfEntries[0].targetDist = 15.0f;
    sfEntries[1].targetDist = 50.0f; // > casterRange -> mode 3 fails
    const auto sfRes = ProcessCharacterActiveSfQueue(sfIn, sfEntries);
    SYN_CHECK(sfRes.clearedQueue);
    SYN_CHECK_EQ(sfRes.dispatchedCount, std::size_t{2});
    SYN_CHECK_EQ(static_cast<unsigned>(sfRes.modeAppliedCount), 1u);
    SYN_CHECK_EQ(sfEntries[0].targetAppliedDistance, 25.0f);

    // Mode 4 direct test
    CharacterSfLoopInput mode4In{};
    mode4In.isCasterAction4 = true;
    mode4In.comboStepKnockback = 18.0f;
    CharacterSfQueueEntry mode4Entry{};
    SYN_CHECK(ApplyCharacterSfLifecycleMode(4u, mode4In, mode4Entry));
    SYN_CHECK_EQ(mode4Entry.targetAppliedDistance, 18.0f);
    SYN_CHECK_EQ(mode4Entry.targetCurrentAppliedTime, 75.0f);

    // 3. Death & revive (sub_004418C0)
    CharacterDeathReviveInput drIn{};
    drIn.actionId = 0x50000000u;
    drIn.flags = 2304u | 1u;
    const auto dead = HandleCharacterDeathOrRevive(drIn);
    SYN_CHECK_EQ(dead.flags, 1u);
    SYN_CHECK(dead.clearedMoveSpeedAndSf);
    SYN_CHECK(dead.clearedSelectionAndTarget);
    drIn.actionId = 0x50000001u;
    drIn.flags = dead.flags;
    drIn.currentTimeMs = 12345u;
    const auto rev = HandleCharacterDeathOrRevive(drIn);
    SYN_CHECK_EQ(rev.flags, 2305u);
    SYN_CHECK(rev.revived);
    SYN_CHECK_EQ(rev.reviveTimestampMs, 12345u);

    // 4. Attack & Hit VFX (sub_00441B80, sub_00441D60)
    SkillWeaponItemContext atkSkill{};
    atkSkill.valid = true;
    atkSkill.hasSkillData = true;
    atkSkill.tableIndex = 3u;
    atkSkill.baseLevel = 2u;
    atkSkill.elementTier = 1u;
    atkSkill.hitAttr = 9u;
    const auto charAtk = BuildCharacterAttackVfx(0x60000004u, true, 0u, 0x55u, 1u, atkSkill);
    SYN_CHECK_EQ(charAtk.kind, 7u);
    SYN_CHECK_EQ(charAtk.vfxId, static_cast<std::uint32_t>((3 << 8) | 15));
    const auto charHit = BuildCharacterHitVfx(0xB0000001u, 1u, true, 0u, 2u, 0x88u);
    SYN_CHECK_EQ(charHit.kind, 1u);
    SYN_CHECK_EQ(charHit.vfxId, (2u << 16) | 0x1000u | 16u);

    // 5. Visual equip compat & color/scale/alpha init (sub_00443D10, 444760, 444800)
    CharacterEquipCompatInput eq{};
    eq.actorRaceSex = 2u;
    eq.raceSexAllowed[2] = 1u;
    eq.itemEquipSlotType = 9u;
    eq.itemKind = 10u; // checks slots 7..8
    eq.itemTableId = 42u;
    eq.slotItemKinds[8] = 10u;
    eq.slotTableIds[8] = 42u;
    SYN_CHECK(CheckCharacterEquipVisualCompat(eq));

    CharacterVisualColorState vis{};
    InitCharacterVisualState(vis);
    SYN_CHECK_EQ(vis.scaleAll, 1.0f);
    SYN_CHECK_EQ(vis.alpha, 1.0f);
    SYN_CHECK_EQ(vis.colorR[6], 1.0f);
    SYN_CHECK_EQ(vis.tailBuffer[6], 1.0f);
    SYN_CHECK_EQ(vis.accessories[5].id, -1);

    // 6. Actor collision eligibility & push-apart (sub_00513DE0, 514030)
    ActorCollisionActorInfo local{};
    local.combatStance = 2u;
    local.bboxDiameter = 4.0f;
    local.moveSpeed = 5.0f;
    local.position = {0.0f, 0.0f, 0.0f};
    local.prevPosition = {8.0f, 0.0f, 0.0f};

    ActorCollisionActorInfo target{};
    target.isMonster = true;
    target.monsterScale = 2.0f;
    target.bboxDiameter = 4.0f;
    target.moveSpeed = 5.0f;
    target.position = {2.0f, 0.0f, 0.0f};
    target.prevPosition = {2.0f, 0.0f, 0.0f};

    const auto colRes = ResolveActorCollisionPushApart(local, target, true);
    SYN_CHECK(colRes.eligible);
    SYN_CHECK_EQ(colRes.localRadiusScale, 0.75f);
    SYN_CHECK(colRes.targetRadiusScale > 1.89f && colRes.targetRadiusScale < 1.91f);
    SYN_CHECK(colRes.overlapped);
    SYN_CHECK(colRes.resolvedByRollback);
    SYN_CHECK(colRes.triggeredCameraBump);
}

SYN_TEST(WorldWave11Actors, WeatherTimetableTrapCrystalEventNpcMinerAndWorldMisc)
{
    // 1. CWeatherTimetable (sub_00774940, 774AC0, 774C20, 774DA0)
    const std::array<WeatherTimetableEntry, 4> weather{{
        {1, 6u, 0u, 0u, 0u},
        {2, 12u, 0u, 1u, 1u},
        {-1, 14u, 0u, 255u, 0u},
        {4, 18u, 0u, 2u, 1u},
    }};
    const auto* latest = FindLatestWeatherEntry(weather, 13.0f * 3600.0f);
    SYN_REQUIRE(latest != nullptr);
    SYN_CHECK_EQ(latest->recordId, 2);
    const auto* earliest = FindEarliestWeatherEntry(weather, 13.0f * 3600.0f);
    SYN_REQUIRE(earliest != nullptr);
    SYN_CHECK_EQ(earliest->recordId, 4);
    SYN_CHECK(HasActiveWeatherTransitionBefore(weather, 13.0f * 3600.0f));
    float prevSec = 0.0f;
    float nextSec = 0.0f;
    SYN_REQUIRE(FindWeatherTransitionWindow(weather, 13.0f * 3600.0f, 2u, prevSec, nextSec));
    SYN_CHECK_EQ(prevSec, 12.0f * 3600.0f);
    SYN_CHECK_EQ(nextSec, 18.0f * 3600.0f);

    // 2. CTrap / CCrystal / CEventChar / Fixture / Miner / CBaseNpc
    TrapRenderInput trapIn{};
    trapIn.currentAction = 0x50000001u;
    trapIn.scale = 0.9f;
    trapIn.boneSyncSucceeded = false;
    const auto trapOut = StepTrapRenderAndScale(trapIn);
    SYN_CHECK(trapOut.restoredScaleToOne);
    SYN_CHECK_EQ(trapOut.updatedScale, 1.0f);

    const auto trapTrans = HandleTrapStateTransition(256u | 2u, 0x80000000u);
    SYN_CHECK_EQ(trapTrans.flags, 2u);
    SYN_CHECK(trapTrans.playedSound);

    const std::array<std::uint8_t, 5> elems{0u, 0u, 3u, 0u, 0u};
    SYN_CHECK_EQ(static_cast<unsigned>(GetTrapDominantElement(elems)), 2u);
    SYN_CHECK_EQ(static_cast<unsigned>(GetFixtureDominantElement(elems)), 2u);

    const auto crys = HandleCrystalStateTransition(0u, 0x20000001u);
    SYN_CHECK_EQ(crys.flags, 256u);
    SYN_CHECK(crys.setFlag);

    EventCharTickInput evIn{};
    evIn.actorType = 5u;
    evIn.currentAction = 0x50000001u;
    evIn.isType1 = true;
    evIn.dtSeconds = 1.5f;
    evIn.posY = 10.0f;
    evIn.actionStartMs = 1000u;
    evIn.currentTimeMs = 3500u;
    evIn.attachedVfxHandle = 7;
    evIn.flags = 0x20000u;
    const auto evOut = StepEventCharTick(evIn);
    SYN_CHECK_EQ(evOut.posY, 7.0f);
    SYN_CHECK_EQ(evOut.addedFlags, 0x80000000u);
    SYN_CHECK(evOut.clearedAttachedVfx);

    const auto evMode = SetEventCharActiveMode({false, true, 1u, 5});
    SYN_CHECK(evMode.applied);
    SYN_CHECK_EQ(evMode.triggeredAction, 0x80000001u);
    SYN_CHECK_EQ(evMode.attachedVfxHandle, -1);

    BaseNpcInitState npcInit{};
    InitBaseNpcDefaults(npcInit);
    SYN_CHECK_EQ(npcInit.actorKind, 2u);
    SYN_CHECK_EQ(npcInit.meshPtr, 0u);

    const std::array<float, 3> speeds{1.5f, 4.5f, 7.5f};
    SYN_CHECK_EQ(GetCharacterMoveSpeedByMode(speeds, 1u), 4.5f);
    SYN_CHECK_EQ(GetCharacterCurrentMoveSpeed(speeds, 2u), 7.5f);

    const auto fixt = HandleFixtureStateTransition(0u, 256u, 0x80000000u);
    SYN_CHECK_EQ(fixt.mode, 2u);
    SYN_CHECK_EQ(fixt.flags, 0u);
    SYN_CHECK_EQ(MapFixtureActionToAnimIndex(0x60000001u), 10);

    UnmannedMinerTickInput minerIn{};
    minerIn.currentAction = 0x90000005u;
    minerIn.miningDurationMs = 2000u;
    minerIn.miningTimerStartSec = 10.0f;
    minerIn.currentTimeSec = 13.0f;
    const auto minerOut = StepUnmannedMinerTick(minerIn);
    SYN_CHECK(minerOut.triggeredAction);
    SYN_CHECK_EQ(minerOut.nextAction, 0x80000000u);

    // 3. Name filter list, VFX queue filter, tutorial guides, quest slot 15
    NameFilterList filterList{};
    filterList.entries[0] = "Alpha";
    filterList.entries[1] = "Beta";
    filterList.count = 2u;
    SYN_CHECK(ContainsNameInFilterList(filterList, "Beta"));
    SYN_CHECK(RemoveNameFromFilterList(filterList, "Alpha"));
    SYN_CHECK_EQ(static_cast<unsigned>(filterList.count), 1u);
    SYN_CHECK(ContainsNameInFilterList(filterList, "Beta"));

    std::vector<QueuedVfxEntry> vfxQueue{
        {1u, 0u, 0u, 0u, 0u, 0u, 0u, true, true, false, false, false},        // kind 1 removed
        {2u, 0x50u, 0u, 1u, 0u, 0u, 4u, true, true, false, false, false},    // kept & area notify
    };
    SYN_CHECK_EQ(FilterActiveVfxQueue(vfxQueue), std::size_t{1});
    SYN_REQUIRE(vfxQueue.size() == std::size_t{1});
    SYN_CHECK(vfxQueue[0].triggeredAreaNotify);

    TutorialGuideState guide{};
    guide.raceGuides[0] = {
        {1u, 10u, 1u, 0u, 10u, 101, 201, "RaceMsg0", "CommonMsg0"},
        {10u, 20u, 10u, 0u, 10u, 102, 202, "RaceMsg1", "CommonMsg1"},
    };
    SYN_REQUIRE(SyncTutorialGuideIndexByLevel(guide, 10u, 0u));
    SYN_CHECK_EQ(guide.currentIndex, 1u);
    const auto gStep = StepTutorialGuidePrompt(guide, 12u, 0u, 5u, false, false, true);
    SYN_CHECK(gStep.triggered);
    SYN_CHECK_EQ(gStep.soundId, 202);
    SYN_CHECK_EQ(gStep.chatMessage, std::string("CommonMsg1"));
    SYN_CHECK_EQ(gStep.nextIndex, 0u);

    const std::array<std::uint8_t, 3> questSlots{3u, 15u, 1u};
    SYN_CHECK(HasQuestSlotType15(questSlots));
    SYN_CHECK_EQ(ResolveFixtureOrMinerAnimSlot(0x50000000u), 0);
    SYN_CHECK_EQ(ResolveFixtureOrMinerAnimSlot(0x90000006u), 9);
    SYN_CHECK_EQ(ResolveFixtureOrMinerAnimSlot(0x60000006u), 13);
    SYN_CHECK_EQ(ResolveFixtureOrMinerAnimSlot(0x12345678u), -1);
}
} // namespace synaptix::world::tests
