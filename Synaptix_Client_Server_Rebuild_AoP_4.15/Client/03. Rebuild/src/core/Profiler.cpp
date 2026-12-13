#include "core/Profiler.h"

#include "core/Clock.h"

#include <algorithm>

namespace synaptix::core
{
namespace
{
constexpr std::array<std::string_view, static_cast<std::size_t>(ProfilePhase::Count)> kPhaseNames = {
    "frame", "net", "world", "vis", "anim", "fx", "render", "ui", "present"};

bool IsValid(ProfilePhase phase) noexcept
{
    return static_cast<std::size_t>(phase) < static_cast<std::size_t>(ProfilePhase::Count);
}
} // namespace

std::string_view ProfilePhaseName(ProfilePhase phase) noexcept
{
    return IsValid(phase) ? kPhaseNames[static_cast<std::size_t>(phase)] : std::string_view("?");
}

Profiler::Profiler(std::uint32_t windowFrames) : window_(std::max<std::uint32_t>(windowFrames, 1)) {}

void Profiler::AddSample(ProfilePhase phase, double milliseconds) noexcept
{
    if (IsValid(phase))
    {
        current_.milliseconds[static_cast<std::size_t>(phase)] += milliseconds;
    }
}

FrameProfile Profiler::EndFrame() noexcept
{
    const FrameProfile finished = current_;
    window_[next_] = finished;
    next_ = (next_ + 1) % window_.size();
    if (filled_ < window_.size())
    {
        ++filled_;
    }
    current_ = FrameProfile{};
    return finished;
}

double Profiler::Average(ProfilePhase phase) const noexcept
{
    if (!IsValid(phase) || filled_ == 0)
    {
        return 0.0;
    }
    double sum = 0.0;
    for (std::uint32_t i = 0; i < filled_; ++i)
    {
        sum += window_[i].milliseconds[static_cast<std::size_t>(phase)];
    }
    return sum / filled_;
}

double Profiler::Maximum(ProfilePhase phase) const noexcept
{
    if (!IsValid(phase) || filled_ == 0)
    {
        return 0.0;
    }
    double maximum = window_[0].milliseconds[static_cast<std::size_t>(phase)];
    for (std::uint32_t i = 1; i < filled_; ++i)
    {
        maximum = std::max(maximum, window_[i].milliseconds[static_cast<std::size_t>(phase)]);
    }
    return maximum;
}

double Profiler::AverageFps() const noexcept
{
    const double frame = Average(ProfilePhase::Frame);
    return frame > 0.0 ? 1000.0 / frame : 0.0;
}

ScopedPhase::ScopedPhase(Profiler& profiler, ProfilePhase phase) noexcept
    : profiler_(profiler), phase_(phase), startNanoseconds_(Clock::NowNanoseconds())
{
}

ScopedPhase::~ScopedPhase()
{
    const std::uint64_t elapsed = Clock::NowNanoseconds() - startNanoseconds_;
    profiler_.AddSample(phase_, static_cast<double>(elapsed) * 1e-6);
}
} // namespace synaptix::core
