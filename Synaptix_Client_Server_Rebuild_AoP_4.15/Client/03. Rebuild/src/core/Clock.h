#pragma once

#include <cstdint>

namespace synaptix::core
{
class Clock
{
public:
    [[nodiscard]] static std::uint64_t NowNanoseconds() noexcept;
};

class FrameTimer
{
public:
    void Tick() noexcept;
    [[nodiscard]] double DeltaSeconds() const noexcept { return delta_; }
    [[nodiscard]] double ClampedDeltaSeconds(double maximum = 0.1) const noexcept
    {
        return delta_ < maximum ? delta_ : maximum;
    }
    [[nodiscard]] std::uint64_t FrameIndex() const noexcept { return frameIndex_; }
    [[nodiscard]] double TotalSeconds() const noexcept { return total_; }
    void TickWithDelta(double seconds) noexcept;

private:
    std::uint64_t lastNanoseconds_ = 0;
    std::uint64_t frameIndex_ = 0;
    double delta_ = 0.0;
    double total_ = 0.0;
};
} // namespace synaptix::core
