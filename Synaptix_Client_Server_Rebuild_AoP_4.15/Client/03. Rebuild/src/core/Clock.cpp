#include "core/Clock.h"

#include <chrono>

namespace synaptix::core
{
std::uint64_t Clock::NowNanoseconds() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

void FrameTimer::Tick() noexcept
{
    const std::uint64_t now = Clock::NowNanoseconds();
    delta_ = frameIndex_ == 0 ? 0.0 : static_cast<double>(now - lastNanoseconds_) * 1e-9;
    lastNanoseconds_ = now;
    total_ += delta_;
    ++frameIndex_;
}

void FrameTimer::TickWithDelta(double seconds) noexcept
{
    delta_ = seconds > 0.0 ? seconds : 0.0;
    total_ += delta_;
    ++frameIndex_;
}
} // namespace synaptix::core
