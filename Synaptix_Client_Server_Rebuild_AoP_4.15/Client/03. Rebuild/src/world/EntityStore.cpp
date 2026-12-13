#include "world/EntityStore.h"

#include "core/Assert.h"

#include <algorithm>

namespace synaptix::world
{
EntityStore::EntityStore(std::uint32_t capacity)
    : capacity_(std::max<std::uint32_t>(capacity, 1)), x_(capacity_), y_(capacity_), z_(capacity_),
      targetX_(capacity_), targetZ_(capacity_), yaw_(capacity_), radius_(capacity_), moveSpeed_(capacity_),
      animTime_(capacity_), flags_(capacity_), netSerial_(capacity_), baseShape_(capacity_), netIndex_(capacity_),
      modelRecIndex_(capacity_), kind_(capacity_), raceCode_(capacity_), animState_(capacity_),
      upgradeLevel_(capacity_), combatMode_(capacity_),
      equipParts_(capacity_, std::array<std::uint16_t, 11>{0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
                                                           0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu}),
      denseToSlot_(capacity_), slotToDense_(capacity_), slotGeneration_(capacity_), freeSlots_(capacity_),
      indexTables_(kKindCount * kIndexTableSize)
{
    std::size_t hashSize = 2;
    while (hashSize < static_cast<std::size_t>(capacity_) * 2)
    {
        hashSize <<= 1;
    }
    hash_.assign(hashSize, HashEntry{});
    hashMask_ = hashSize - 1;
    ResetTables();
    std::fill(slotGeneration_.begin(), slotGeneration_.end(), 1u);
}

void EntityStore::ResetTables() noexcept
{
    std::fill(indexTables_.begin(), indexTables_.end(), kNone);
    std::fill(hash_.begin(), hash_.end(), HashEntry{});
    std::fill(slotToDense_.begin(), slotToDense_.end(), kNone);
    for (std::uint32_t i = 0; i < capacity_; ++i)
    {
        freeSlots_[i] = capacity_ - 1 - i;
    }
    freeCount_ = capacity_;
    count_ = 0;
}

std::uint64_t EntityStore::MakeKey(EntityKind kind, std::uint32_t serial) noexcept
{
    return (static_cast<std::uint64_t>(kind) << 32) | serial;
}

std::size_t EntityStore::HomeBucket(std::uint64_t key) const noexcept
{
    std::uint64_t h = key + 0x9E3779B97F4A7C15ull;
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
    h ^= h >> 31;
    return static_cast<std::size_t>(h) & hashMask_;
}

void EntityStore::HashInsert(std::uint64_t key, std::uint32_t slot) noexcept
{
    std::size_t bucket = HomeBucket(key);
    while (hash_[bucket].slot != kNone)
    {
        bucket = (bucket + 1) & hashMask_;
    }
    hash_[bucket] = HashEntry{key, slot};
}

std::uint32_t EntityStore::HashFind(std::uint64_t key) const noexcept
{
    std::size_t bucket = HomeBucket(key);
    while (hash_[bucket].slot != kNone)
    {
        if (hash_[bucket].key == key)
        {
            return hash_[bucket].slot;
        }
        bucket = (bucket + 1) & hashMask_;
    }
    return kNone;
}

void EntityStore::HashErase(std::uint64_t key) noexcept
{
    std::size_t bucket = HomeBucket(key);
    while (hash_[bucket].slot != kNone && hash_[bucket].key != key)
    {
        bucket = (bucket + 1) & hashMask_;
    }
    if (hash_[bucket].slot == kNone)
    {
        return;
    }
    // Backward-shift deletion: pull later entries of the probe run into the hole when their home bucket allows it.
    std::size_t hole = bucket;
    std::size_t next = (hole + 1) & hashMask_;
    while (hash_[next].slot != kNone)
    {
        const std::size_t home = HomeBucket(hash_[next].key);
        const std::size_t distanceNext = (next - home) & hashMask_;
        const std::size_t distanceHole = (hole - home) & hashMask_;
        if (distanceHole <= distanceNext)
        {
            hash_[hole] = hash_[next];
            hole = next;
        }
        next = (next + 1) & hashMask_;
    }
    hash_[hole] = HashEntry{};
}

EntityId EntityStore::Spawn(const SpawnDesc& desc)
{
    if (static_cast<std::size_t>(desc.kind) >= kKindCount)
    {
        return {};
    }
    const EntityId sameIndex = FindByIndex(desc.kind, desc.netIndex);
    if (sameIndex.IsValid())
    {
        Destroy(sameIndex);
    }
    const EntityId sameSerial = FindBySerial(desc.kind, desc.netSerial);
    if (sameSerial.IsValid())
    {
        Destroy(sameSerial);
    }
    if (freeCount_ == 0)
    {
        return {};
    }

    const std::uint32_t slot = freeSlots_[--freeCount_];
    const std::uint32_t dense = count_++;
    slotToDense_[slot] = dense;
    denseToSlot_[dense] = slot;
    x_[dense] = desc.position.x;
    y_[dense] = desc.position.y;
    z_[dense] = desc.position.z;
    targetX_[dense] = desc.position.x;
    targetZ_[dense] = desc.position.z;
    yaw_[dense] = desc.yaw;
    radius_[dense] = desc.radius;
    moveSpeed_[dense] = desc.moveSpeed;
    animTime_[dense] = desc.animTime;
    flags_[dense] = desc.flags;
    netSerial_[dense] = desc.netSerial;
    baseShape_[dense] = desc.baseShape;
    netIndex_[dense] = desc.netIndex;
    modelRecIndex_[dense] = desc.modelRecIndex;
    kind_[dense] = desc.kind;
    raceCode_[dense] = desc.raceCode;
    animState_[dense] = desc.animState;
    upgradeLevel_[dense] = desc.upgradeLevel;
    combatMode_[dense] = desc.combatMode;
    equipParts_[dense] = desc.equipParts;

    indexTables_[static_cast<std::size_t>(desc.kind) * kIndexTableSize + desc.netIndex] = slot;
    HashInsert(MakeKey(desc.kind, desc.netSerial), slot);
    return EntityId{slot, slotGeneration_[slot]};
}

void EntityStore::MoveDense(std::uint32_t from, std::uint32_t to) noexcept
{
    x_[to] = x_[from];
    y_[to] = y_[from];
    z_[to] = z_[from];
    targetX_[to] = targetX_[from];
    targetZ_[to] = targetZ_[from];
    yaw_[to] = yaw_[from];
    radius_[to] = radius_[from];
    moveSpeed_[to] = moveSpeed_[from];
    animTime_[to] = animTime_[from];
    flags_[to] = flags_[from];
    netSerial_[to] = netSerial_[from];
    baseShape_[to] = baseShape_[from];
    netIndex_[to] = netIndex_[from];
    modelRecIndex_[to] = modelRecIndex_[from];
    kind_[to] = kind_[from];
    raceCode_[to] = raceCode_[from];
    animState_[to] = animState_[from];
    upgradeLevel_[to] = upgradeLevel_[from];
    combatMode_[to] = combatMode_[from];
    equipParts_[to] = equipParts_[from];
}

bool EntityStore::Destroy(EntityId id)
{
    if (!IsValid(id))
    {
        return false;
    }
    const std::uint32_t slot = id.slot;
    const std::uint32_t dense = slotToDense_[slot];
    const EntityKind kind = kind_[dense];

    HashErase(MakeKey(kind, netSerial_[dense]));
    std::uint32_t& indexEntry = indexTables_[static_cast<std::size_t>(kind) * kIndexTableSize + netIndex_[dense]];
    if (indexEntry == slot)
    {
        indexEntry = kNone;
    }

    const std::uint32_t last = count_ - 1;
    if (dense != last)
    {
        MoveDense(last, dense);
        const std::uint32_t movedSlot = denseToSlot_[last];
        denseToSlot_[dense] = movedSlot;
        slotToDense_[movedSlot] = dense;
    }
    --count_;
    slotToDense_[slot] = kNone;
    ++slotGeneration_[slot];
    freeSlots_[freeCount_++] = slot;
    return true;
}

EntityId EntityStore::FindBySerial(EntityKind kind, std::uint32_t serial) const noexcept
{
    if (static_cast<std::size_t>(kind) >= kKindCount)
    {
        return {};
    }
    const std::uint32_t slot = HashFind(MakeKey(kind, serial));
    return slot == kNone ? EntityId{} : EntityId{slot, slotGeneration_[slot]};
}

EntityId EntityStore::FindByIndex(EntityKind kind, std::uint16_t netIndex) const noexcept
{
    if (static_cast<std::size_t>(kind) >= kKindCount)
    {
        return {};
    }
    const std::uint32_t slot = indexTables_[static_cast<std::size_t>(kind) * kIndexTableSize + netIndex];
    return slot == kNone ? EntityId{} : EntityId{slot, slotGeneration_[slot]};
}

bool EntityStore::IsValid(EntityId id) const noexcept
{
    return id.slot < capacity_ && slotToDense_[id.slot] != kNone && slotGeneration_[id.slot] == id.generation;
}

std::uint32_t EntityStore::DenseIndexOf(EntityId id) const noexcept
{
    SYN_ASSERT(IsValid(id));
    return slotToDense_[id.slot];
}

EntityId EntityStore::IdAtDense(std::uint32_t denseIndex) const noexcept
{
    SYN_ASSERT(denseIndex < count_);
    const std::uint32_t slot = denseToSlot_[denseIndex];
    return EntityId{slot, slotGeneration_[slot]};
}

EntityColumns EntityStore::Columns() noexcept
{
    return EntityColumns{{x_.data(), count_},             {y_.data(), count_},           {z_.data(), count_},
                         {targetX_.data(), count_},       {targetZ_.data(), count_},     {yaw_.data(), count_},
                         {radius_.data(), count_},        {moveSpeed_.data(), count_},   {animTime_.data(), count_},
                         {flags_.data(), count_},         {netSerial_.data(), count_},   {baseShape_.data(), count_},
                         {netIndex_.data(), count_},      {modelRecIndex_.data(), count_}, {kind_.data(), count_},
                         {raceCode_.data(), count_},      {animState_.data(), count_},   {upgradeLevel_.data(), count_},
                         {combatMode_.data(), count_},    {equipParts_.data(), count_}};
}

ConstEntityColumns EntityStore::ConstColumns() const noexcept
{
    return ConstEntityColumns{{x_.data(), count_},          {y_.data(), count_},             {z_.data(), count_},
                              {targetX_.data(), count_},    {targetZ_.data(), count_},       {yaw_.data(), count_},
                              {radius_.data(), count_},     {moveSpeed_.data(), count_},     {animTime_.data(), count_},
                              {flags_.data(), count_},      {netSerial_.data(), count_},     {baseShape_.data(), count_},
                              {netIndex_.data(), count_},   {modelRecIndex_.data(), count_}, {kind_.data(), count_},
                              {raceCode_.data(), count_},   {animState_.data(), count_},     {upgradeLevel_.data(), count_},
                              {combatMode_.data(), count_}, {equipParts_.data(), count_}};
}

void EntityStore::Clear() noexcept
{
    for (std::uint32_t& generation : slotGeneration_)
    {
        ++generation;
    }
    ResetTables();
}
} // namespace synaptix::world
