#include "TestHarness.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EntityStore.h"
#include "world/PlanetWar.h"

#include <cmath>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(BspCollision, Wave8MultiWaypointEbpPathfinderAndStringPullingSmoother)
{
    BspCollision col;
    // Flat floor + perpendicular blocking EBP wall at X=50 spanning Z in [-30, +30]
    std::vector<core::Vec3> verts{
        {-200.0f, 0.0f, -200.0f},
        {200.0f, 0.0f, -200.0f},
        {200.0f, 0.0f, 200.0f},
        {-200.0f, 0.0f, 200.0f},
    };
    std::vector<std::uint32_t> vertIds{0u, 1u, 2u, 3u};
    CollisionFace floorFace{};
    floorFace.normal = {0.0f, 1.0f, 0.0f};
    floorFace.d = 0.0f;
    floorFace.vertexStart = 0u;
    floorFace.vertexCount = 4u;

    CollisionWall wall{};
    wall.start = {50.0f, 0.0f, -30.0f};
    wall.end = {50.0f, 0.0f, 30.0f};
    wall.height = 40.0f;
    wall.normal = {1.0f, 0.0f, 0.0f};
    wall.d = 50.0f;

    col.BuildSynthetic(std::move(verts), std::move(vertIds), {floorFace}, {}, {}, {}, {wall}, {}, {});

    // Clear path produces direct [from, target]
    std::vector<core::Vec3> clearPath;
    SYN_REQUIRE(col.FindPath({10.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}, clearPath));
    SYN_CHECK_EQ(clearPath.size(), std::size_t{2});

    // Blocked across wall at X=50 -> detours around a corner cleanly without intersecting wall
    std::vector<core::Vec3> detour;
    SYN_REQUIRE(col.FindPath({10.0f, 0.0f, -5.0f}, {90.0f, 0.0f, -5.0f}, detour));
    SYN_REQUIRE(detour.size() >= std::size_t{3});
    core::Vec3 push{};
    for (std::size_t i = 0; i + 1u < detour.size(); ++i)
    {
        SYN_CHECK(col.CanGoThere(detour[i], detour[i + 1u], push));
    }

    // String-pulling drops redundant collinear middle points
    std::vector<core::Vec3> redundant{
        {0.0f, 0.0f, 0.0f},
        {5.0f, 0.0f, 0.0f},
        {10.0f, 0.0f, 0.0f},
        {20.0f, 0.0f, 0.0f},
    };
    col.SmoothPathWaypoints(redundant);
    SYN_CHECK_EQ(redundant.size(), std::size_t{2});
}

SYN_TEST(PlanetWarManager, Wave8SeamlessMultiZoneWldStreamingAndNeighbors)
{
    PlanetWarManager pm;
    // 3x1x1 grid with zones 1, 2, 3
    SYN_REQUIRE(pm.LoadSyntheticWldAndPla("Cartella", {3, 1, 1}, {1u, 2u, 3u}, {0, 0, 0}, 500.0f).Ok());
    SYN_CHECK_EQ(pm.Zones().size(), std::size_t{3});
    SYN_CHECK_EQ(pm.PlanetName(), std::string("Cartella"));

    // Inside zone 1 -> loads zone 1 + adjacent neighbor zone 2, leaves zone 3 unloaded
    const auto step1 = pm.StepStreaming({100.0f, 10.0f, 100.0f}, 50.0f);
    SYN_CHECK_EQ(step1.activeZoneId, 1u);
    SYN_CHECK_EQ(pm.LoadedZoneCount(), std::size_t{2});

    // Cross into zone 3 -> loads zone 3, unloads zone 1
    const auto step2 = pm.StepStreaming({1250.0f, 10.0f, 100.0f}, 50.0f);
    SYN_CHECK_EQ(step2.activeZoneId, 3u);
    SYN_CHECK_EQ(pm.LoadedZoneCount(), std::size_t{2});
    SYN_CHECK_EQ(step2.newlyUnloadedZones.size(), std::size_t{1});
    SYN_CHECK_EQ(step2.newlyUnloadedZones[0], 1u);
}

SYN_TEST(CombatSystem, Wave8MagicTrackRuntimeAndTutorialCombat)
{
    EntityStore store;
    CombatSystem combat;

    SpawnDesc dummyMob{};
    dummyMob.kind = EntityKind::Monster;
    dummyMob.netIndex = 1u;
    dummyMob.netSerial = 0x701u;
    dummyMob.position = {25.0f, 0.0f, 0.0f};
    dummyMob.flags = EntityFlag::Alive;
    const EntityId mobId = store.Spawn(dummyMob);

    // 1. CMagicTrackRuntime: up to 3 attached slots, timed expiry vs persistent
    SYN_REQUIRE(combat.AttachMagicTrack(0x10u, 0u, 9001u, 0.5f));
    SYN_REQUIRE(combat.AttachMagicTrack(0x10u, 1u, 9002u, 0.0f));
    SYN_CHECK(!combat.AttachMagicTrack(0x10u, 3u, 9003u, 1.0f));
    SYN_CHECK_EQ(combat.ActiveMagicTracks().size(), std::size_t{2});
    combat.StepMagicTracks(0.6f);
    SYN_CHECK_EQ(combat.ActiveMagicTracks().size(), std::size_t{1});
    SYN_CHECK_EQ(combat.ActiveMagicTracks()[0].effectId, 9002u);
    combat.ClearActorMagicTracks(0x10u);
    SYN_CHECK(combat.ActiveMagicTracks().empty());

    // 2. TutorialCombat: Normal (200..209), Skill (300..349), kill sets corpse
    combat.SetTutorialTarget(0x701u, 520u);
    const auto hit1 = combat.ExecuteTutorialCombat(TutorialAttackKind::Normal, 0x10u, 4u, store);
    SYN_REQUIRE(hit1.triggered);
    SYN_CHECK_EQ(hit1.damage, 204u);
    SYN_CHECK(!hit1.targetKilled);

    const auto hit2 = combat.ExecuteTutorialCombat(TutorialAttackKind::Skill, 0x10u, 25u, store);
    SYN_REQUIRE(hit2.triggered);
    SYN_CHECK_EQ(hit2.damage, 325u);
    SYN_CHECK(hit2.targetKilled);
    SYN_CHECK_EQ(combat.TutorialStepCount(), 2u);
    SYN_CHECK((store.ConstColumns().flags[store.DenseIndexOf(mobId)] & EntityFlag::Corpse) != 0u);
}
} // namespace synaptix::world::tests
