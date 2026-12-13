#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace synaptix::core
{
enum class ProfilePhase : std::uint8_t
{
    Frame,
    Net,
    World,
    Visibility,
    Animation,
    Effects,
    RenderSubmit,
    Ui,
    Present,
    Count
};

[[nodiscard]] std::string_view ProfilePhaseName(ProfilePhase phase) noexcept;

struct FrameProfile
{
    std::array<double, static_cast<std::size_t>(ProfilePhase::Count)> milliseconds{};
};

// Main-thread only by contract.
class Profiler
{
public:
    explicit Profiler(std::uint32_t windowFrames = 120);

    void AddSample(ProfilePhase phase, double milliseconds) noexcept;
    FrameProfile EndFrame() noexcept;
    [[nodiscard]] double Average(ProfilePhase phase) const noexcept;
    [[nodiscard]] double Maximum(ProfilePhase phase) const noexcept;
    [[nodiscard]] double AverageFps() const noexcept;
    [[nodiscard]] std::uint32_t WindowFrameCount() const noexcept { return filled_; }

private:
    std::vector<FrameProfile> window_;
    FrameProfile current_;
    std::size_t next_ = 0;
    std::uint32_t filled_ = 0;
};

class ScopedPhase
{
public:
    ScopedPhase(Profiler& profiler, ProfilePhase phase) noexcept;
    ScopedPhase(const ScopedPhase&) = delete;
    ScopedPhase& operator=(const ScopedPhase&) = delete;
    ~ScopedPhase();

private:
    Profiler& profiler_;
    ProfilePhase phase_;
    std::uint64_t startNanoseconds_;
};
} // namespace synaptix::core
