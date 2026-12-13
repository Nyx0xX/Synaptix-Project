#include "TestHarness.h"

#include "world/EntityStore.h"

#include <cstdint>
#include <random>
#include <unordered_map>
#include <vector>

using namespace synaptix::world;

namespace
{
SpawnDesc MakeDesc(EntityKind kind, std::uint16_t index, std::uint32_t serial, float x = 0.0f)
{
    SpawnDesc desc;
    desc.kind = kind;
    desc.netIndex = index;
    desc.netSerial = serial;
    desc.position = {x, 1.0f, 2.0f};
    desc.yaw = 0.5f;
    desc.radius = 3.0f;
    desc.moveSpeed = 4.0f;
    return desc;
}

std::uint64_t Key(EntityKind kind, std::uint32_t value)
{
    return (static_cast<std::uint64_t>(kind) << 32) | value;
}
} // namespace

SYN_TEST(EntityStore, SpawnAndFind)
{
    EntityStore store(64);
    SYN_CHECK_EQ(store.Capacity(), 64u);
    const EntityId a = store.Spawn(MakeDesc(EntityKind::Monster, 7, 0x1000, 10.0f));
    const EntityId b = store.Spawn(MakeDesc(EntityKind::Player, 7, 0x1001, 20.0f));
    SYN_REQUIRE(a.IsValid() && b.IsValid());
    SYN_CHECK(!(a == b));
    SYN_CHECK_EQ(store.Count(), 2u);
    SYN_CHECK(store.FindBySerial(EntityKind::Monster, 0x1000) == a);
    SYN_CHECK(store.FindByIndex(EntityKind::Monster, 7) == a);
    SYN_CHECK(store.FindByIndex(EntityKind::Player, 7) == b);
    SYN_CHECK(!store.FindBySerial(EntityKind::Player, 0x1000).IsValid());
    SYN_CHECK(!store.FindByIndex(EntityKind::Npc, 7).IsValid());
    SYN_CHECK(!store.FindByIndex(EntityKind::Count, 7).IsValid());

    const EntityColumns columns = store.Columns();
    const std::uint32_t dense = store.DenseIndexOf(a);
    SYN_CHECK_EQ(columns.x[dense], 10.0f);
    SYN_CHECK_EQ(columns.y[dense], 1.0f);
    SYN_CHECK_EQ(columns.targetX[dense], 10.0f);
    SYN_CHECK_EQ(columns.targetZ[dense], 2.0f);
    SYN_CHECK_EQ(columns.radius[dense], 3.0f);
    SYN_CHECK_EQ(columns.netSerial[dense], 0x1000u);
    SYN_CHECK_EQ(int(columns.netIndex[dense]), 7);
    SYN_CHECK(columns.kind[dense] == EntityKind::Monster);
    SYN_CHECK(columns.flags[dense] == EntityFlag::Alive);
    SYN_CHECK(store.IdAtDense(dense) == a);
}

SYN_TEST(EntityStore, DestroyRejectsStaleIdsAndClearsLookups)
{
    EntityStore store(16);
    const EntityId id = store.Spawn(MakeDesc(EntityKind::Npc, 3, 99));
    SYN_REQUIRE(id.IsValid());
    SYN_CHECK(store.Destroy(id));
    SYN_CHECK(!store.Destroy(id));
    SYN_CHECK(!store.IsValid(id));
    SYN_CHECK(!store.FindBySerial(EntityKind::Npc, 99).IsValid());
    SYN_CHECK(!store.FindByIndex(EntityKind::Npc, 3).IsValid());
    SYN_CHECK_EQ(store.Count(), 0u);
    SYN_CHECK(!store.Destroy(EntityId{}));
    SYN_CHECK(!store.Destroy(EntityId{9999, 1}));
}

SYN_TEST(EntityStore, GenerationIncrementsOnSlotReuse)
{
    EntityStore store(4);
    const EntityId first = store.Spawn(MakeDesc(EntityKind::Player, 1, 1));
    SYN_REQUIRE(store.Destroy(first));
    const EntityId second = store.Spawn(MakeDesc(EntityKind::Player, 2, 2));
    SYN_REQUIRE(second.IsValid());
    SYN_CHECK_EQ(second.slot, first.slot);
    SYN_CHECK_EQ(second.generation, first.generation + 1);
    SYN_CHECK(!store.IsValid(first));
    SYN_CHECK(store.IsValid(second));
}

SYN_TEST(EntityStore, SwapRemoveKeepsOthersFindable)
{
    EntityStore store(16);
    const EntityId a = store.Spawn(MakeDesc(EntityKind::Player, 1, 11, 1.0f));
    const EntityId b = store.Spawn(MakeDesc(EntityKind::Player, 2, 12, 2.0f));
    const EntityId c = store.Spawn(MakeDesc(EntityKind::Player, 3, 13, 3.0f));
    SYN_REQUIRE(store.Destroy(a));
    SYN_CHECK_EQ(store.Count(), 2u);
    const EntityColumns columns = store.Columns();
    SYN_CHECK_EQ(store.DenseIndexOf(c), 0u);
    SYN_CHECK_EQ(columns.x[0], 3.0f);
    SYN_CHECK_EQ(columns.x[1], 2.0f);
    SYN_CHECK(store.IdAtDense(0) == c);
    SYN_CHECK(store.IdAtDense(1) == b);
    SYN_CHECK(store.FindBySerial(EntityKind::Player, 13) == c);
    SYN_CHECK(store.FindByIndex(EntityKind::Player, 3) == c);
}

SYN_TEST(EntityStore, SameIndexOrSerialReplacesExisting)
{
    EntityStore store(16);
    const EntityId old = store.Spawn(MakeDesc(EntityKind::Monster, 5, 100, 1.0f));
    const EntityId replacement = store.Spawn(MakeDesc(EntityKind::Monster, 5, 200, 2.0f));
    SYN_REQUIRE(replacement.IsValid());
    SYN_CHECK(!store.IsValid(old));
    SYN_CHECK_EQ(store.Count(), 1u);
    SYN_CHECK(!store.FindBySerial(EntityKind::Monster, 100).IsValid());
    SYN_CHECK(store.FindBySerial(EntityKind::Monster, 200) == replacement);

    const EntityId sameSerial = store.Spawn(MakeDesc(EntityKind::Monster, 6, 200, 3.0f));
    SYN_REQUIRE(sameSerial.IsValid());
    SYN_CHECK(!store.IsValid(replacement));
    SYN_CHECK(!store.FindByIndex(EntityKind::Monster, 5).IsValid());
    SYN_CHECK_EQ(store.Count(), 1u);

    const EntityId otherKind = store.Spawn(MakeDesc(EntityKind::Npc, 6, 200, 4.0f));
    SYN_CHECK(otherKind.IsValid());
    SYN_CHECK(store.IsValid(sameSerial));
    SYN_CHECK_EQ(store.Count(), 2u);
}

SYN_TEST(EntityStore, FullStoreReturnsInvalidId)
{
    EntityStore store(8);
    for (std::uint32_t i = 0; i < 8; ++i)
    {
        SYN_REQUIRE(store.Spawn(MakeDesc(EntityKind::Player, static_cast<std::uint16_t>(i), 500 + i)).IsValid());
    }
    SYN_CHECK(!store.Spawn(MakeDesc(EntityKind::Player, 100, 900)).IsValid());
    SYN_CHECK_EQ(store.Count(), 8u);
    SYN_CHECK(store.Spawn(MakeDesc(EntityKind::Player, 3, 777)).IsValid());
    SYN_CHECK_EQ(store.Count(), 8u);
    SYN_CHECK(!store.Spawn(MakeDesc(EntityKind::Count, 1, 1)).IsValid());
}

SYN_TEST(EntityStore, ClearInvalidatesEverything)
{
    EntityStore store(8);
    const EntityId id = store.Spawn(MakeDesc(EntityKind::Trap, 1, 1));
    store.Clear();
    SYN_CHECK_EQ(store.Count(), 0u);
    SYN_CHECK(!store.IsValid(id));
    SYN_CHECK(!store.FindBySerial(EntityKind::Trap, 1).IsValid());
    SYN_CHECK(!store.FindByIndex(EntityKind::Trap, 1).IsValid());
    const EntityId again = store.Spawn(MakeDesc(EntityKind::Trap, 1, 1));
    SYN_CHECK(again.IsValid());
    SYN_CHECK(!(again == id));
    SYN_CHECK_EQ(store.Count(), 1u);
}

SYN_TEST(EntityStore, RandomOperationsMatchModel)
{
    constexpr std::uint32_t kCapacity = 128;
    struct Record
    {
        EntityKind kind;
        std::uint16_t index;
        std::uint32_t serial;
        float value;
        EntityId id;
    };
    EntityStore store(kCapacity);
    std::unordered_map<std::uint64_t, Record> records;
    std::unordered_map<std::uint64_t, std::uint64_t> byIndex;
    std::unordered_map<std::uint64_t, std::uint64_t> bySerial;
    std::vector<EntityId> staleIds;
    std::mt19937 random(0xC0FFEEu);
    std::uint64_t nextRecord = 1;
    float nextValue = 1.0f;
    int fullRejections = 0;
    int replacements = 0;

    const auto eraseRecord = [&](std::uint64_t recordId)
    {
        const Record& record = records.at(recordId);
        byIndex.erase(Key(record.kind, record.index));
        bySerial.erase(Key(record.kind, record.serial));
        staleIds.push_back(record.id);
        records.erase(recordId);
    };

    const auto verify = [&]() -> bool
    {
        if (store.Count() != records.size())
        {
            return false;
        }
        const EntityColumns columns = store.Columns();
        for (const auto& [recordId, record] : records)
        {
            if (store.FindBySerial(record.kind, record.serial) != record.id ||
                store.FindByIndex(record.kind, record.index) != record.id || !store.IsValid(record.id))
            {
                return false;
            }
            const std::uint32_t dense = store.DenseIndexOf(record.id);
            if (!(store.IdAtDense(dense) == record.id) || columns.x[dense] != record.value ||
                columns.netSerial[dense] != record.serial || columns.netIndex[dense] != record.index ||
                columns.kind[dense] != record.kind)
            {
                return false;
            }
        }
        return true;
    };

    for (int operation = 0; operation < 20000; ++operation)
    {
        const std::uint32_t roll = random() % 100;
        if (roll < 62)
        {
            const auto kind = static_cast<EntityKind>(random() % 3);
            const auto index = static_cast<std::uint16_t>(random() % 300);
            const std::uint32_t serial = 0x5000u + random() % 300;
            const float value = nextValue++;
            if (const auto found = byIndex.find(Key(kind, index)); found != byIndex.end())
            {
                eraseRecord(found->second);
                ++replacements;
            }
            if (const auto found = bySerial.find(Key(kind, serial)); found != bySerial.end())
            {
                eraseRecord(found->second);
                ++replacements;
            }
            const EntityId id = store.Spawn(MakeDesc(kind, index, serial, value));
            if (records.size() >= kCapacity)
            {
                SYN_REQUIRE(!id.IsValid());
                ++fullRejections;
            }
            else
            {
                SYN_REQUIRE(id.IsValid());
                const std::uint64_t recordId = nextRecord++;
                records[recordId] = Record{kind, index, serial, value, id};
                byIndex[Key(kind, index)] = recordId;
                bySerial[Key(kind, serial)] = recordId;
            }
        }
        else if (roll < 95)
        {
            if (!records.empty())
            {
                auto iterator = records.begin();
                std::advance(iterator, static_cast<std::ptrdiff_t>(random() % records.size()));
                const std::uint64_t recordId = iterator->first;
                SYN_REQUIRE(store.Destroy(records.at(recordId).id));
                eraseRecord(recordId);
            }
        }
        else if (!staleIds.empty())
        {
            const EntityId stale = staleIds[random() % staleIds.size()];
            SYN_REQUIRE(!store.Destroy(stale));
            SYN_REQUIRE(!store.IsValid(stale));
        }
        if (operation % 500 == 0)
        {
            SYN_REQUIRE(verify());
        }
    }
    SYN_CHECK(verify());
    SYN_CHECK(replacements > 100);
    ctx.Note("model test: final count " + std::to_string(records.size()) + ", replacements " +
             std::to_string(replacements) + ", full rejections " + std::to_string(fullRejections));
}
