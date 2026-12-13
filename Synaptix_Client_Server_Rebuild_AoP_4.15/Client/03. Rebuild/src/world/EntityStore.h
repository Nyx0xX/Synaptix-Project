#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::world
{
enum class EntityKind : std::uint8_t
{
    Player,
    Monster,
    Npc,
    Animus,
    GuardTower,
    ItemBox,
    ParkingUnit,
    Trap,
    Count
};

struct EntityId
{
    std::uint32_t slot = 0xFFFFFFFFu;
    std::uint32_t generation = 0;

    [[nodiscard]] bool IsValid() const noexcept { return slot != 0xFFFFFFFFu; }
    friend bool operator==(const EntityId&, const EntityId&) = default;
};

namespace EntityFlag
{
inline constexpr std::uint32_t Alive = 1;
inline constexpr std::uint32_t Corpse = 2;
inline constexpr std::uint32_t Moving = 4;
inline constexpr std::uint32_t LocalAvatar = 8;
} // namespace EntityFlag

struct SpawnDesc
{
    EntityKind kind = EntityKind::Player;
    std::uint16_t netIndex = 0;
    std::uint32_t netSerial = 0;
    core::Vec3 position;
    float yaw = 0.0f;
    float radius = 1.0f;
    float moveSpeed = 0.0f;
    std::uint32_t flags = EntityFlag::Alive;
    std::uint8_t raceCode = 0;
    std::uint8_t animState = 0;
    std::uint8_t upgradeLevel = 0;
    float animTime = 0.0f;
    std::array<std::uint16_t, 11> equipParts{0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
                                             0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu};
    std::uint32_t baseShape = 0u;
    std::uint8_t combatMode = 0u;
    std::uint16_t modelRecIndex = 0u;
};

// Dense, parallel arrays of length Count(); valid until the next Spawn/Destroy/Clear.
struct EntityColumns
{
    std::span<float> x, y, z, targetX, targetZ, yaw, radius, moveSpeed, animTime;
    std::span<std::uint32_t> flags, netSerial, baseShape;
    std::span<std::uint16_t> netIndex, modelRecIndex;
    std::span<EntityKind> kind;
    std::span<std::uint8_t> raceCode, animState, upgradeLevel, combatMode;
    std::span<std::array<std::uint16_t, 11>> equipParts;
};

struct ConstEntityColumns
{
    std::span<const float> x, y, z, targetX, targetZ, yaw, radius, moveSpeed, animTime;
    std::span<const std::uint32_t> flags, netSerial, baseShape;
    std::span<const std::uint16_t> netIndex, modelRecIndex;
    std::span<const EntityKind> kind;
    std::span<const std::uint8_t> raceCode, animState, upgradeLevel, combatMode;
    std::span<const std::array<std::uint16_t, 11>> equipParts;
};

// Single writer (main thread). Columns may be read and written by jobs between structural changes.
// All storage is allocated in the constructor; Spawn and Destroy never allocate.
class EntityStore
{
public:
    explicit EntityStore(std::uint32_t capacity = 8192);
    EntityStore(const EntityStore&) = delete;
    EntityStore& operator=(const EntityStore&) = delete;

    [[nodiscard]] std::uint32_t Capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::uint32_t Count() const noexcept { return count_; }

    EntityId Spawn(const SpawnDesc& desc);
    bool Destroy(EntityId id);
    [[nodiscard]] EntityId FindBySerial(EntityKind kind, std::uint32_t serial) const noexcept;
    [[nodiscard]] EntityId FindByIndex(EntityKind kind, std::uint16_t netIndex) const noexcept;
    [[nodiscard]] bool IsValid(EntityId id) const noexcept;
    [[nodiscard]] std::uint32_t DenseIndexOf(EntityId id) const noexcept;
    [[nodiscard]] EntityId IdAtDense(std::uint32_t denseIndex) const noexcept;
    [[nodiscard]] EntityColumns Columns() noexcept;
    [[nodiscard]] ConstEntityColumns ConstColumns() const noexcept;
    void Clear() noexcept;

private:
    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
    static constexpr std::size_t kKindCount = static_cast<std::size_t>(EntityKind::Count);
    static constexpr std::size_t kIndexTableSize = 65536;

    struct HashEntry
    {
        std::uint64_t key = 0;
        std::uint32_t slot = kNone;
    };

    [[nodiscard]] static std::uint64_t MakeKey(EntityKind kind, std::uint32_t serial) noexcept;
    [[nodiscard]] std::size_t HomeBucket(std::uint64_t key) const noexcept;
    void HashInsert(std::uint64_t key, std::uint32_t slot) noexcept;
    void HashErase(std::uint64_t key) noexcept;
    [[nodiscard]] std::uint32_t HashFind(std::uint64_t key) const noexcept;
    void ResetTables() noexcept;
    void MoveDense(std::uint32_t from, std::uint32_t to) noexcept;

    std::uint32_t capacity_;
    std::uint32_t count_ = 0;

    std::vector<float> x_, y_, z_, targetX_, targetZ_, yaw_, radius_, moveSpeed_, animTime_;
    std::vector<std::uint32_t> flags_, netSerial_, baseShape_;
    std::vector<std::uint16_t> netIndex_, modelRecIndex_;
    std::vector<EntityKind> kind_;
    std::vector<std::uint8_t> raceCode_, animState_, upgradeLevel_, combatMode_;
    std::vector<std::array<std::uint16_t, 11>> equipParts_;

    std::vector<std::uint32_t> denseToSlot_;
    std::vector<std::uint32_t> slotToDense_;
    std::vector<std::uint32_t> slotGeneration_;
    std::vector<std::uint32_t> freeSlots_;
    std::uint32_t freeCount_ = 0;

    std::vector<std::uint32_t> indexTables_;
    std::vector<HashEntry> hash_;
    std::size_t hashMask_ = 0;
};
} // namespace synaptix::world
