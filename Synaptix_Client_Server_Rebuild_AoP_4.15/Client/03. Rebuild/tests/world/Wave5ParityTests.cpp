#include "TestHarness.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"
#include "world/SpatialGrid.h"
#include "world/WorldWave5Parity.h"

namespace synaptix::world::tests
{
SYN_TEST(WorldWave5Parity, CrowdControlStealthHitFlashPotionsDurabilityAndAmmo)
{
    WorldWave5Parity w5;
    RpgSystems rpg;

    // 1. Crowd control & stealth flags gate movement/attack and decay cleanly over Step(dt)
    const std::uint32_t actorA = 0x101u;
    SYN_CHECK(w5.CanActorMove(actorA));
    SYN_CHECK(w5.CanActorAttack(actorA));

    w5.SetActorCrowdControl(actorA, true, 1.5f, true, 3.0f, false, 0.0f);
    w5.SetActorStealth(actorA, true, 4.0f);
    w5.TriggerHitFlash(actorA, 0.25f);
    SYN_CHECK(!w5.CanActorMove(actorA));
    SYN_CHECK(!w5.CanActorAttack(actorA));
    SYN_CHECK(w5.GetActorFlags(actorA).stealth);
    SYN_CHECK(w5.GetActorFlags(actorA).hitFlashTimerSec > 0.2f);

    w5.Step(0.30f);
    SYN_CHECK_EQ(w5.GetActorFlags(actorA).hitFlashTimerSec, 0.0f);
    SYN_CHECK(w5.GetActorFlags(actorA).stunned);
    w5.Step(1.30f);
    SYN_CHECK(!w5.GetActorFlags(actorA).stunned);
    SYN_CHECK(w5.GetActorFlags(actorA).frozen);
    SYN_CHECK(!w5.CanActorMove(actorA));
    w5.Step(1.50f);
    SYN_CHECK(!w5.GetActorFlags(actorA).frozen);
    SYN_CHECK(w5.CanActorMove(actorA));
    SYN_CHECK(w5.CanActorAttack(actorA));
    SYN_CHECK(w5.GetActorFlags(actorA).stealth);
    w5.Step(1.00f);
    SYN_CHECK(!w5.GetActorFlags(actorA).stealth);

    // 2. Independent potion cooldown groups
    SYN_REQUIRE(w5.TryUsePotion(PotionCooldownGroup::HpPotion));
    SYN_CHECK(!w5.CanUsePotion(PotionCooldownGroup::HpPotion));
    SYN_CHECK(!w5.TryUsePotion(PotionCooldownGroup::HpPotion));
    // Independent groups remain usable immediately
    SYN_CHECK(w5.CanUsePotion(PotionCooldownGroup::FpPotion));
    SYN_REQUIRE(w5.TryUsePotion(PotionCooldownGroup::CurePotion));
    SYN_REQUIRE(w5.TryUsePotion(PotionCooldownGroup::BoosterPotion));
    SYN_CHECK(w5.PotionCooldownRemaining(PotionCooldownGroup::BoosterPotion) > 4.5f);
    w5.Step(1.1f);
    SYN_CHECK(w5.CanUsePotion(PotionCooldownGroup::HpPotion));
    SYN_CHECK(!w5.CanUsePotion(PotionCooldownGroup::CurePotion));

    // 3. Item durability decay, break state & repair cost preview
    RpgItem weapon{};
    weapon.serial = 400u;
    weapon.tableCode = 6u;
    weapon.itemIndex = 123u;
    weapon.durability = 50u;
    weapon.maxDurability = 100u;
    weapon.equipSlotHint = 0u;
    SYN_REQUIRE(rpg.AddItemToBag(weapon));
    SYN_REQUIRE(rpg.EquipItem(0u, 0u));

    std::uint32_t rem = 0u;
    SYN_REQUIRE(w5.DecayEquipmentDurability(rpg, 0u, 20u, &rem));
    SYN_CHECK_EQ(rem, 30u);
    SYN_CHECK(!w5.IsEquipmentBroken(rpg, 0u));
    auto preview = WorldWave5Parity::ComputeRepairCostPreview(rpg, 12u);
    SYN_CHECK_EQ(preview.brokenSlotCount, 0u);
    SYN_CHECK_EQ(preview.missingDurabilityTotal, 70u);
    SYN_CHECK_EQ(preview.totalDalantCost, 840u);

    SYN_REQUIRE(w5.DecayEquipmentDurability(rpg, 0u, 50u, &rem));
    SYN_CHECK_EQ(rem, 0u);
    SYN_CHECK(w5.IsEquipmentBroken(rpg, 0u));
    preview = WorldWave5Parity::ComputeRepairCostPreview(rpg, 10u);
    SYN_CHECK_EQ(preview.brokenSlotCount, 1u);
    SYN_CHECK_EQ(preview.totalDalantCost, 1000u);

    // 4. Ammo / bullet consumption
    w5.SetBulletCount(0u, 5u);
    SYN_CHECK(w5.CanConsumeAmmo(0u, 3u));
    SYN_REQUIRE(w5.ConsumeAmmo(0u, 3u));
    SYN_CHECK_EQ(w5.BulletCount(0u), 2u);
    SYN_CHECK(!w5.ConsumeAmmo(0u, 3u));
}

SYN_TEST(WorldWave5Parity, NetWorldSyncIntegrationLcbPcBangFatigueStiffStealthAndHitFlash)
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

    RpgItem weapon{};
    weapon.serial = 500u;
    weapon.tableCode = 6u;
    weapon.itemIndex = 222u;
    weapon.durability = 100u;
    weapon.maxDurability = 100u;
    weapon.equipSlotHint = 0u;
    SYN_REQUIRE(rpg.AddItemToBag(weapon));
    SYN_REQUIRE(rpg.EquipItem(0u, 0u));

    // Combat damage triggers hit-flash on target
    net::AttackGenResult hitEv{};
    hitEv.attackerSerial = 10u;
    hitEv.damages.push_back(net::AttackDamageEntry{0u, 200u, 150u, false, 0u});
    sync.ApplyEvent(net::ZoneEvent{hitEv});
    SYN_CHECK(sync.Wave5().GetActorFlags(200u).hitFlashTimerSec > 0.1f);

    // StiffLock [5,24], WeaponDurability [5,20], BulletCount [5,21]
    net::CombatExtendedEvent stiffEv{};
    stiffEv.action = net::CombatExtendedEvent::Action::StiffLock;
    stiffEv.code = 1u;
    stiffEv.targetSerial = 200u;
    sync.ApplyEvent(net::ZoneEvent{stiffEv});
    SYN_CHECK(!sync.Wave5().CanActorMove(200u));

    net::CombatExtendedEvent durEv{};
    durEv.action = net::CombatExtendedEvent::Action::WeaponDurability;
    durEv.attPart = 0u;
    durEv.value = 0u;
    sync.ApplyEvent(net::ZoneEvent{durEv});
    SYN_CHECK(sync.Wave5().IsEquipmentBroken(rpg, 0u));

    net::CombatExtendedEvent bulletEv{};
    bulletEv.action = net::CombatExtendedEvent::Action::BulletCount;
    bulletEv.itemOrSlot = 1u;
    bulletEv.value = 75u;
    sync.ApplyEvent(net::ZoneEvent{bulletEv});
    SYN_CHECK_EQ(sync.Wave5().BulletCount(1u), 75u);

    // Assist StealthLink [17,18]
    net::AssistExtendedEvent stealthEv{};
    stealthEv.action = net::AssistExtendedEvent::Action::StealthLink;
    stealthEv.dstSerial = 300u;
    stealthEv.levelOrMode = 1u;
    sync.ApplyEvent(net::ZoneEvent{stealthEv});
    SYN_CHECK(sync.Wave5().GetActorFlags(300u).stealth);

    // RaceCouncil [13,101], TaxPool [13,102], BonusTime [13,146], FatigueState [13,143]
    net::ItemArrangementEvent councilEv{};
    councilEv.action = net::ItemArrangementEvent::Action::RaceCouncil;
    councilEv.councilNames[0] = "ArchonPrime";
    councilEv.councilNames[1] = "LeftArchon";
    sync.ApplyEvent(net::ZoneEvent{councilEv});
    SYN_CHECK(sync.Wave5().BonusState().commanderActive);
    SYN_CHECK_EQ(sync.Wave5().BonusState().patriarchName, std::string("ArchonPrime"));

    net::ItemArrangementEvent taxEv{};
    taxEv.action = net::ItemArrangementEvent::Action::TaxPool;
    taxEv.taxPool = 987654321ull;
    sync.ApplyEvent(net::ZoneEvent{taxEv});
    SYN_CHECK_EQ(sync.Wave5().BonusState().raceTaxPool, 987654321ull);

    net::ItemArrangementEvent bonusEv{};
    bonusEv.action = net::ItemArrangementEvent::Action::BonusTime;
    bonusEv.flagOrState = 0u;
    bonusEv.remainSec = 1800u;
    sync.ApplyEvent(net::ZoneEvent{bonusEv});
    SYN_CHECK(sync.Wave5().BonusState().pcBangActive);
    SYN_CHECK(sync.Wave5().BonusState().expMultiplier > 1.2f);

    net::ItemArrangementEvent fatEv{};
    fatEv.action = net::ItemArrangementEvent::Action::FatigueState;
    fatEv.flagOrState = 1u;
    fatEv.version = 3u;
    fatEv.remainSec = 600u;
    sync.ApplyEvent(net::ZoneEvent{fatEv});
    SYN_CHECK_EQ(sync.Wave5().BonusState().fatigueStage, 1u);
    SYN_CHECK(sync.Wave5().BonusState().expMultiplier < 1.0f);

    // StepSimulation decays hitFlash + stiff timers
    sync.StepSimulation(0.8f);
    SYN_CHECK_EQ(sync.Wave5().GetActorFlags(200u).hitFlashTimerSec, 0.0f);
    SYN_CHECK(sync.Wave5().CanActorMove(200u));
}
} // namespace synaptix::world::tests
