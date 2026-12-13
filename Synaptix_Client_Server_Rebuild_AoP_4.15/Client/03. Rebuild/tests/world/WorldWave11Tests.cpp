#include "TestHarness.h"
#include "world/WorldWave11Actors.h"
#include "world/WorldWave11Avatar.h"
#include "world/WorldWave11Items.h"

#include <array>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave11, IntegratedItemsAvatarAndActorsParity)
{
    // 1. Items shard: CBoardObject factory + CGroundItem talic glow encoding
    const auto macroObj = CreateBoardObjectByTag(7u, 7u, 4u);
    SYN_REQUIRE(macroObj.has_value());
    SYN_CHECK(macroObj->objectType == BoardObjectType::Macro);
    SYN_CHECK_EQ(macroObj->macro.nameStringId, 0x8F0u);

    CGroundItem ground{};
    ground.Reset(0.35f);
    SYN_REQUIRE(ground.SetItemMeshAndGlow(6u, (5u << 28) | 0x123u, 0x00001234u));
    SYN_CHECK_EQ(ground.meshId, 0x00501234u);

    // 2. Avatar shard: CAvatar defense multiplier & armor evasion/absorb stats
    AvatarDefenseStatsInput baseInput{};
    baseInput.isPlayerOrMonster = true;
    baseInput.baseDefense = 100u;
    baseInput.armorEvasionValues = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    baseInput.armorAbsorbValues = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f};

    AvatarDefenseStatsInput buffedInput = baseInput;
    buffedInput.hasDefenseMultiplierBuff = true;

    const auto baseDef = ComputeAvatarTotalDefense(baseInput);
    const auto buffedDef = ComputeAvatarTotalDefense(buffedInput);
    SYN_CHECK(baseDef >= 100u);
    SYN_CHECK(buffedDef > baseDef);
    SYN_CHECK(ComputeArmorEvasion(baseInput.armorEvasionValues) > 0.0f);
    SYN_CHECK(ComputeArmorAbsorb(baseInput.armorAbsorbValues) > 0.0f);

    // 3. Actors shard: CPlayerProc visual equip + CWeatherTimetable window lookup
    PlayerProcState proc{};
    proc.raceCode = 4u;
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

    const std::array<WeatherTimetableEntry, 2> schedule{{
        WeatherTimetableEntry{1, 6u, 0u, 1u, 1u},
        WeatherTimetableEntry{2, 18u, 30u, 2u, 0u},
    }};
    const auto* latest = FindLatestWeatherEntry(schedule, 10.0f * 3600.0f);
    SYN_REQUIRE(latest != nullptr);
    SYN_CHECK_EQ(latest->recordId, 1);

    const auto* earliest = FindEarliestWeatherEntry(schedule, 10.0f * 3600.0f);
    SYN_REQUIRE(earliest != nullptr);
    SYN_CHECK_EQ(earliest->recordId, 2);
}
} // namespace synaptix::world::tests
