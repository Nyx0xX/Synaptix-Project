#include "TestHarness.h"

#include "core/FrameArena.h"

#include <cstdint>
#include <limits>

using synaptix::core::FrameArena;

SYN_TEST(FrameArena, AlignmentIsHonoured)
{
    FrameArena arena(4096);
    for (const std::size_t alignment : {1u, 2u, 8u, 16u, 64u})
    {
        void* odd = arena.Allocate(3, 1);
        SYN_CHECK(odd != nullptr);
        void* aligned = arena.Allocate(5, alignment);
        SYN_REQUIRE(aligned != nullptr);
        SYN_CHECK_EQ(reinterpret_cast<std::uintptr_t>(aligned) % alignment, std::uintptr_t(0));
    }
}

SYN_TEST(FrameArena, InvalidAlignmentReturnsNull)
{
    FrameArena arena(256);
    SYN_CHECK(arena.Allocate(8, 0) == nullptr);
    SYN_CHECK(arena.Allocate(8, 3) == nullptr);
    SYN_CHECK_EQ(arena.Used(), std::size_t(0));
}

SYN_TEST(FrameArena, ExhaustionLeavesUsedUnchanged)
{
    FrameArena arena(100);
    SYN_REQUIRE(arena.Allocate(60, 1) != nullptr);
    const std::size_t used = arena.Used();
    SYN_CHECK(arena.Allocate(41, 1) == nullptr);
    SYN_CHECK_EQ(arena.Used(), used);
    SYN_CHECK(arena.AllocateArray<std::uint32_t>(11).empty());
    SYN_CHECK_EQ(arena.Used(), used);
    SYN_CHECK(arena.Allocate(40, 1) != nullptr);
    SYN_CHECK_EQ(arena.Used(), std::size_t(100));
    SYN_CHECK(arena.Allocate(std::numeric_limits<std::size_t>::max(), 1) == nullptr);
    SYN_CHECK_EQ(arena.Capacity(), std::size_t(100));
}

SYN_TEST(FrameArena, ResetReusesMemoryAndTracksHighWater)
{
    FrameArena arena(1024);
    void* first = arena.Allocate(200, 1);
    SYN_REQUIRE(first != nullptr);
    SYN_CHECK_EQ(arena.HighWaterMark(), std::size_t(200));
    arena.Reset();
    SYN_CHECK_EQ(arena.Used(), std::size_t(0));
    SYN_CHECK_EQ(arena.HighWaterMark(), std::size_t(200));
    void* second = arena.Allocate(50, 1);
    SYN_CHECK(second == first);
    SYN_CHECK_EQ(arena.HighWaterMark(), std::size_t(200));
    arena.Reset();
    SYN_CHECK(arena.Allocate(300, 1) != nullptr);
    SYN_CHECK_EQ(arena.HighWaterMark(), std::size_t(300));
}

SYN_TEST(FrameArena, AllocateArrayValueInitialisesAndGuardsOverflow)
{
    FrameArena arena(1024);
    const auto numbers = arena.AllocateArray<std::uint64_t>(8);
    SYN_REQUIRE(numbers.size() == 8);
    bool allZero = true;
    for (const std::uint64_t value : numbers)
    {
        allZero = allZero && value == 0;
    }
    SYN_CHECK(allZero);
    SYN_CHECK_EQ(reinterpret_cast<std::uintptr_t>(numbers.data()) % alignof(std::uint64_t), std::uintptr_t(0));

    const std::size_t used = arena.Used();
    SYN_CHECK(arena.AllocateArray<std::uint64_t>(std::numeric_limits<std::size_t>::max() / 4).empty());
    SYN_CHECK(arena.AllocateArray<std::uint64_t>(0).empty());
    SYN_CHECK_EQ(arena.Used(), used);
}

SYN_TEST(FrameArena, ZeroCapacityNeverAllocates)
{
    FrameArena arena(0);
    SYN_CHECK(arena.Allocate(1, 1) == nullptr);
    SYN_CHECK_EQ(arena.Capacity(), std::size_t(0));
}
