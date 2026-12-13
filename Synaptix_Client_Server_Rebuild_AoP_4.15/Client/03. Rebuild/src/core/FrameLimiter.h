#pragma once

#include <cstdint>

namespace synaptix::core
{
// Call Wait() once per frame after present. Deadlines advance by a fixed period; when the frame is more than one
// period late the schedule resynchronises instead of bursting to catch up.
class FrameLimiter
{
public:
    explicit FrameLimiter(double targetFps = 0.0);
    ~FrameLimiter();
    FrameLimiter(const FrameLimiter&) = delete;
    FrameLimiter& operator=(const FrameLimiter&) = delete;

    void SetTargetFps(double targetFps) noexcept;
    [[nodiscard]] double TargetFps() const noexcept { return targetFps_; }
    void Wait() noexcept;

private:
    void* timer_ = nullptr;
    double targetFps_ = 0.0;
    std::uint64_t periodNanoseconds_ = 0;
    std::uint64_t deadlineNanoseconds_ = 0;
};
} // namespace synaptix::core
