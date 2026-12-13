#include "TestHarness.h"

#include "core/Clock.h"
#include "core/FrameLimiter.h"

#include <chrono>
#include <thread>

using synaptix::core::Clock;
using synaptix::core::FrameLimiter;

namespace
{
double ElapsedMilliseconds(std::uint64_t start)
{
    return static_cast<double>(Clock::NowNanoseconds() - start) * 1e-6;
}
} // namespace

SYN_TEST(FrameLimiter, SixtyWaitsAt200FpsTakeThreeHundredMilliseconds)
{
    FrameLimiter limiter(200.0);
    const std::uint64_t start = Clock::NowNanoseconds();
    for (int i = 0; i < 60; ++i)
    {
        limiter.Wait();
    }
    const double elapsed = ElapsedMilliseconds(start);
    SYN_CHECK(elapsed >= 255.0);
    SYN_CHECK(elapsed <= 345.0);
    ctx.Note("60 waits at 200 FPS: " + std::to_string(elapsed) + " ms");
}

SYN_TEST(FrameLimiter, UnlimitedReturnsImmediately)
{
    FrameLimiter limiter(0.0);
    const std::uint64_t start = Clock::NowNanoseconds();
    for (int i = 0; i < 1000; ++i)
    {
        limiter.Wait();
    }
    SYN_CHECK(ElapsedMilliseconds(start) < 5.0);
}

SYN_TEST(FrameLimiter, DoesNotBurstAfterAStall)
{
    FrameLimiter limiter(100.0);
    for (int i = 0; i < 3; ++i)
    {
        limiter.Wait();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    limiter.Wait();
    const std::uint64_t start = Clock::NowNanoseconds();
    for (int i = 0; i < 5; ++i)
    {
        limiter.Wait();
    }
    SYN_CHECK(ElapsedMilliseconds(start) >= 40.0);
}

SYN_TEST(FrameLimiter, TargetCanBeChanged)
{
    FrameLimiter limiter(0.0);
    limiter.SetTargetFps(100.0);
    SYN_CHECK_EQ(limiter.TargetFps(), 100.0);
    limiter.Wait();
    const std::uint64_t start = Clock::NowNanoseconds();
    for (int i = 0; i < 10; ++i)
    {
        limiter.Wait();
    }
    const double elapsed = ElapsedMilliseconds(start);
    SYN_CHECK(elapsed >= 85.0 && elapsed <= 130.0);
    limiter.SetTargetFps(-5.0);
    SYN_CHECK_EQ(limiter.TargetFps(), 0.0);
}
