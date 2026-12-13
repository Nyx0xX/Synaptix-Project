#include "TestHarness.h"

#include "core/Profiler.h"

#include <cmath>
#include <string_view>

using namespace synaptix::core;

SYN_TEST(Profiler, PhaseNames)
{
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Frame), std::string_view("frame"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Net), std::string_view("net"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Visibility), std::string_view("vis"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Animation), std::string_view("anim"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Effects), std::string_view("fx"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::RenderSubmit), std::string_view("render"));
    SYN_CHECK_EQ(ProfilePhaseName(ProfilePhase::Present), std::string_view("present"));
}

SYN_TEST(Profiler, EmptyWindowReportsZero)
{
    const Profiler profiler;
    SYN_CHECK_EQ(profiler.WindowFrameCount(), 0u);
    SYN_CHECK_EQ(profiler.Average(ProfilePhase::Frame), 0.0);
    SYN_CHECK_EQ(profiler.Maximum(ProfilePhase::Frame), 0.0);
    SYN_CHECK_EQ(profiler.AverageFps(), 0.0);
}

SYN_TEST(Profiler, SamplesAccumulateWithinFrameAndAverageAcrossFrames)
{
    Profiler profiler(4);
    profiler.AddSample(ProfilePhase::Frame, 10.0);
    profiler.AddSample(ProfilePhase::Net, 1.0);
    profiler.AddSample(ProfilePhase::Net, 2.0);
    const FrameProfile first = profiler.EndFrame();
    SYN_CHECK_EQ(first.milliseconds[static_cast<std::size_t>(ProfilePhase::Net)], 3.0);

    profiler.AddSample(ProfilePhase::Frame, 20.0);
    profiler.EndFrame();
    SYN_CHECK_EQ(profiler.WindowFrameCount(), 2u);
    SYN_CHECK_EQ(profiler.Average(ProfilePhase::Frame), 15.0);
    SYN_CHECK_EQ(profiler.Maximum(ProfilePhase::Frame), 20.0);
    SYN_CHECK_EQ(profiler.Average(ProfilePhase::Net), 1.5);
    SYN_CHECK(std::abs(profiler.AverageFps() - 1000.0 / 15.0) < 1e-9);
}

SYN_TEST(Profiler, RollingWindowDropsOldFrames)
{
    Profiler profiler(3);
    for (const double value : {100.0, 10.0, 20.0, 30.0})
    {
        profiler.AddSample(ProfilePhase::Frame, value);
        profiler.EndFrame();
    }
    SYN_CHECK_EQ(profiler.WindowFrameCount(), 3u);
    SYN_CHECK_EQ(profiler.Average(ProfilePhase::Frame), 20.0);
    SYN_CHECK_EQ(profiler.Maximum(ProfilePhase::Frame), 30.0);
}

SYN_TEST(Profiler, ScopedPhaseRecordsNonNegativeTime)
{
    Profiler profiler;
    {
        const ScopedPhase scope(profiler, ProfilePhase::World);
    }
    const FrameProfile frame = profiler.EndFrame();
    SYN_CHECK(frame.milliseconds[static_cast<std::size_t>(ProfilePhase::World)] >= 0.0);
    SYN_CHECK_EQ(frame.milliseconds[static_cast<std::size_t>(ProfilePhase::Net)], 0.0);
}
