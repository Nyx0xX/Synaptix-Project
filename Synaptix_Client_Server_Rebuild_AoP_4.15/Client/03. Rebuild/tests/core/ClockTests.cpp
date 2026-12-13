#include "TestHarness.h"

#include "core/Clock.h"

using synaptix::core::Clock;
using synaptix::core::FrameTimer;

SYN_TEST(Clock, NowIsMonotonic)
{
    std::uint64_t previous = Clock::NowNanoseconds();
    bool monotonic = true;
    for (int i = 0; i < 10000; ++i)
    {
        const std::uint64_t now = Clock::NowNanoseconds();
        monotonic = monotonic && now >= previous;
        previous = now;
    }
    SYN_CHECK(monotonic);
}

SYN_TEST(FrameTimer, TickWithDeltaSequence)
{
    FrameTimer timer;
    SYN_CHECK_EQ(timer.FrameIndex(), std::uint64_t(0));
    SYN_CHECK_EQ(timer.DeltaSeconds(), 0.0);
    timer.TickWithDelta(0.25);
    SYN_CHECK_EQ(timer.DeltaSeconds(), 0.25);
    SYN_CHECK_EQ(timer.FrameIndex(), std::uint64_t(1));
    timer.TickWithDelta(0.5);
    SYN_CHECK_EQ(timer.DeltaSeconds(), 0.5);
    SYN_CHECK_EQ(timer.TotalSeconds(), 0.75);
    SYN_CHECK_EQ(timer.FrameIndex(), std::uint64_t(2));
}

SYN_TEST(FrameTimer, ClampedDelta)
{
    FrameTimer timer;
    timer.TickWithDelta(2.0);
    SYN_CHECK_EQ(timer.DeltaSeconds(), 2.0);
    SYN_CHECK_EQ(timer.ClampedDeltaSeconds(), 0.1);
    SYN_CHECK_EQ(timer.ClampedDeltaSeconds(5.0), 2.0);
    timer.TickWithDelta(0.01);
    SYN_CHECK_EQ(timer.ClampedDeltaSeconds(), 0.01);
    timer.TickWithDelta(-1.0);
    SYN_CHECK_EQ(timer.DeltaSeconds(), 0.0);
}

SYN_TEST(FrameTimer, RealTickFirstFrameIsZeroThenNonNegative)
{
    FrameTimer timer;
    timer.Tick();
    SYN_CHECK_EQ(timer.DeltaSeconds(), 0.0);
    SYN_CHECK_EQ(timer.FrameIndex(), std::uint64_t(1));
    timer.Tick();
    SYN_CHECK(timer.DeltaSeconds() >= 0.0);
    SYN_CHECK_EQ(timer.FrameIndex(), std::uint64_t(2));
    SYN_CHECK(timer.TotalSeconds() >= timer.DeltaSeconds());
}
