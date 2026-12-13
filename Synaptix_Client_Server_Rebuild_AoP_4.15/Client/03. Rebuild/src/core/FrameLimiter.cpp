#include "core/FrameLimiter.h"

#include "core/Clock.h"

#include <windows.h>

#include <intrin.h>

namespace synaptix::core
{
namespace
{
constexpr std::uint64_t kSpinNanoseconds = 1000000;

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
} // namespace

FrameLimiter::FrameLimiter(double targetFps)
{
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer_ == nullptr)
    {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }
    SetTargetFps(targetFps);
}

FrameLimiter::~FrameLimiter()
{
    if (timer_ != nullptr)
    {
        CloseHandle(timer_);
    }
}

void FrameLimiter::SetTargetFps(double targetFps) noexcept
{
    targetFps_ = targetFps > 0.0 ? targetFps : 0.0;
    periodNanoseconds_ = targetFps_ > 0.0 ? static_cast<std::uint64_t>(1e9 / targetFps_) : 0;
    deadlineNanoseconds_ = 0;
}

void FrameLimiter::Wait() noexcept
{
    if (periodNanoseconds_ == 0)
    {
        return;
    }
    const std::uint64_t now = Clock::NowNanoseconds();
    if (deadlineNanoseconds_ == 0)
    {
        deadlineNanoseconds_ = now + periodNanoseconds_;
    }
    else
    {
        deadlineNanoseconds_ += periodNanoseconds_;
        if (now > deadlineNanoseconds_ && now - deadlineNanoseconds_ > periodNanoseconds_)
        {
            deadlineNanoseconds_ = now;
        }
    }

    const std::uint64_t current = Clock::NowNanoseconds();
    if (deadlineNanoseconds_ > current + kSpinNanoseconds && timer_ != nullptr)
    {
        const std::uint64_t sleepNanoseconds = deadlineNanoseconds_ - current - kSpinNanoseconds;
        LARGE_INTEGER due;
        due.QuadPart = -static_cast<LONGLONG>(sleepNanoseconds / 100);
        if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE))
        {
            WaitForSingleObject(timer_, INFINITE);
        }
    }
    while (Clock::NowNanoseconds() < deadlineNanoseconds_)
    {
        _mm_pause();
    }
}
} // namespace synaptix::core
