#include "TestHarness.h"
#include "TestSupport.h"

#include "core/Clock.h"
#include "core/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdint>
#include <latch>
#include <thread>
#include <vector>

using synaptix::core::JobSystem;
using synaptix::core::WaitGroup;
using synaptix::test::RunWatched;

namespace
{
struct VisitReport
{
    std::uint64_t notExactlyOnce = 0;
    std::uint64_t badWorkerIndex = 0;
    std::uint64_t badRange = 0;
};

VisitReport RunVisitScenario(std::uint32_t count, std::uint32_t grain)
{
    JobSystem jobs;
    std::vector<std::atomic<std::uint8_t>> visits(count);
    std::atomic<std::uint64_t> badWorkerIndex{0};
    std::atomic<std::uint64_t> badRange{0};
    const std::uint32_t participants = jobs.ParticipantCount();
    jobs.ParallelFor(count, grain,
                     [&](std::uint32_t begin, std::uint32_t end, std::uint32_t workerIndex)
                     {
                         if (workerIndex >= participants)
                         {
                             badWorkerIndex.fetch_add(1);
                         }
                         if (begin >= end || end > count)
                         {
                             badRange.fetch_add(1);
                             return;
                         }
                         for (std::uint32_t i = begin; i < end; ++i)
                         {
                             visits[i].fetch_add(1, std::memory_order_relaxed);
                         }
                     });
    VisitReport report;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (visits[i].load() != 1)
        {
            ++report.notExactlyOnce;
        }
    }
    report.badWorkerIndex = badWorkerIndex.load();
    report.badRange = badRange.load();
    return report;
}
} // namespace

SYN_TEST(JobSystem, ParallelForVisitsEveryIndexExactlyOnce)
{
    constexpr std::uint32_t kCount = 1000003;
    for (const std::uint32_t grain : {0u, 1u, 7u, 4096u, kCount + 10u})
    {
        const VisitReport report = RunWatched([grain] { return RunVisitScenario(kCount, grain); });
        SYN_CHECK_EQ(report.notExactlyOnce, std::uint64_t(0));
        SYN_CHECK_EQ(report.badWorkerIndex, std::uint64_t(0));
        SYN_CHECK_EQ(report.badRange, std::uint64_t(0));
    }
}

SYN_TEST(JobSystem, ParallelForCompletionLatency)
{
    constexpr std::uint64_t kBusyNanoseconds = 500000;
    constexpr int kIterations = 300;
    std::vector<double> latencies = RunWatched(
        []
        {
            JobSystem jobs;
            std::vector<double> result;
            result.reserve(kIterations);
            for (int i = 0; i < kIterations; ++i)
            {
                const std::uint64_t start = synaptix::core::Clock::NowNanoseconds();
                jobs.ParallelFor(jobs.ParticipantCount(), 1,
                                 [](std::uint32_t, std::uint32_t, std::uint32_t)
                                 {
                                     const std::uint64_t begin = synaptix::core::Clock::NowNanoseconds();
                                     while (synaptix::core::Clock::NowNanoseconds() - begin < kBusyNanoseconds)
                                     {
                                     }
                                 });
                const std::uint64_t elapsed = synaptix::core::Clock::NowNanoseconds() - start;
                result.push_back((static_cast<double>(elapsed) - static_cast<double>(kBusyNanoseconds)) * 1e-3);
            }
            return result;
        });
    std::sort(latencies.begin(), latencies.end());
    const double median = latencies[latencies.size() / 2];
    char line[160];
    std::snprintf(line, sizeof(line), "latency_us min=%.1f median=%.1f p99=%.1f max=%.1f", latencies.front(), median,
                  latencies[latencies.size() * 99 / 100], latencies.back());
    ctx.Note(line);
    SYN_CHECK(median < 1500.0);
}

SYN_TEST(JobSystem, ParallelForZeroAndOneElement)
{
    struct Outcome
    {
        int zeroCalls = 0;
        int oneCalls = 0;
        std::uint32_t begin = 99;
        std::uint32_t end = 99;
    };
    const Outcome outcome = RunWatched(
        []
        {
            JobSystem jobs(2);
            Outcome result;
            jobs.ParallelFor(0, 0, [&](std::uint32_t, std::uint32_t, std::uint32_t) { ++result.zeroCalls; });
            jobs.ParallelFor(1, 0,
                             [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                             {
                                 ++result.oneCalls;
                                 result.begin = begin;
                                 result.end = end;
                             });
            return result;
        });
    SYN_CHECK_EQ(outcome.zeroCalls, 0);
    SYN_CHECK_EQ(outcome.oneCalls, 1);
    SYN_CHECK_EQ(outcome.begin, 0u);
    SYN_CHECK_EQ(outcome.end, 1u);
}

SYN_TEST(JobSystem, NestedParallelForCompletes)
{
    const std::uint64_t total = RunWatched(
        []
        {
            JobSystem jobs;
            std::atomic<std::uint64_t> visits{0};
            jobs.ParallelFor(64, 1,
                             [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                             {
                                 for (std::uint32_t outer = begin; outer < end; ++outer)
                                 {
                                     jobs.ParallelFor(1000, 0,
                                                      [&](std::uint32_t innerBegin, std::uint32_t innerEnd, std::uint32_t)
                                                      { visits.fetch_add(innerEnd - innerBegin); });
                                 }
                             });
            return visits.load();
        });
    SYN_CHECK_EQ(total, std::uint64_t(64000));
}

SYN_TEST(JobSystem, NestedParallelForOnSingleWorker)
{
    const std::uint64_t total = RunWatched(
        []
        {
            JobSystem jobs(1);
            std::atomic<std::uint64_t> visits{0};
            jobs.ParallelFor(16, 1,
                             [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                             {
                                 for (std::uint32_t outer = begin; outer < end; ++outer)
                                 {
                                     jobs.ParallelFor(100, 3,
                                                      [&](std::uint32_t innerBegin, std::uint32_t innerEnd, std::uint32_t)
                                                      { visits.fetch_add(innerEnd - innerBegin); });
                                 }
                             });
            return visits.load();
        });
    SYN_CHECK_EQ(total, std::uint64_t(1600));
}

SYN_TEST(JobSystem, FourProducersScheduleIntoOneWaitGroup)
{
    const std::uint64_t counter = RunWatched(
        []
        {
            JobSystem jobs;
            WaitGroup group;
            std::atomic<std::uint64_t> counted{0};
            std::vector<std::thread> producers;
            for (int p = 0; p < 4; ++p)
            {
                producers.emplace_back(
                    [&]
                    {
                        for (int i = 0; i < 25000; ++i)
                        {
                            jobs.Schedule([&counted] { counted.fetch_add(1, std::memory_order_relaxed); }, &group);
                        }
                    });
            }
            for (std::thread& producer : producers)
            {
                producer.join();
            }
            jobs.Wait(group);
            return counted.load();
        });
    SYN_CHECK_EQ(counter, std::uint64_t(100000));
}

SYN_TEST(JobSystem, JobsScheduleJobsIntoSameWaitGroup)
{
    const std::uint64_t counter = RunWatched(
        []
        {
            JobSystem jobs;
            WaitGroup group;
            std::atomic<std::uint64_t> counted{0};
            struct Spawner
            {
                JobSystem& jobs;
                WaitGroup& group;
                std::atomic<std::uint64_t>& counted;

                void Run(int depth) const
                {
                    counted.fetch_add(1, std::memory_order_relaxed);
                    if (depth == 0)
                    {
                        return;
                    }
                    for (int child = 0; child < 2; ++child)
                    {
                        jobs.Schedule([this, depth] { Run(depth - 1); }, &group);
                    }
                }
            };
            const Spawner spawner{jobs, group, counted};
            jobs.Schedule([&spawner] { spawner.Run(12); }, &group);
            jobs.Wait(group);
            return counted.load();
        });
    SYN_CHECK_EQ(counter, std::uint64_t(8191));
}

SYN_TEST(JobSystem, QueueOverflowLosesNothing)
{
    const std::uint64_t counter = RunWatched(
        []
        {
            JobSystem jobs(4);
            const std::uint32_t workers = jobs.WorkerCount();
            std::latch release(1);
            std::atomic<std::uint32_t> started{0};
            std::atomic<std::uint64_t> counted{0};
            WaitGroup blockers;
            for (std::uint32_t i = 0; i < workers; ++i)
            {
                jobs.Schedule(
                    [&]
                    {
                        started.fetch_add(1);
                        release.wait();
                    },
                    &blockers);
            }
            while (started.load() < workers)
            {
                std::this_thread::yield();
            }

            WaitGroup group;
            for (int i = 0; i < 20000; ++i)
            {
                jobs.Schedule([&counted] { counted.fetch_add(1, std::memory_order_relaxed); }, &group);
            }
            release.count_down();
            jobs.Wait(blockers);
            jobs.Wait(group);
            return counted.load();
        });
    SYN_CHECK_EQ(counter, std::uint64_t(20000));
}

SYN_TEST(JobSystem, ConstructAndDestroyManyInstances)
{
    const std::uint64_t total = RunWatched(
        []
        {
            std::uint64_t visits = 0;
            for (int i = 0; i < 200; ++i)
            {
                JobSystem jobs(2);
                std::atomic<std::uint64_t> counted{0};
                jobs.ParallelFor(100, 0,
                                 [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                                 { counted.fetch_add(end - begin); });
                visits += counted.load();
            }
            for (const std::uint32_t workers : {1u, 32u})
            {
                JobSystem jobs(workers);
                std::atomic<std::uint64_t> counted{0};
                jobs.ParallelFor(5000, 0,
                                 [&](std::uint32_t begin, std::uint32_t end, std::uint32_t)
                                 { counted.fetch_add(end - begin); });
                visits += counted.load();
            }
            return visits;
        });
    SYN_CHECK_EQ(total, std::uint64_t(200 * 100 + 5000 + 5000));
}

SYN_TEST(JobSystem, DestructorDrainsScheduledJobs)
{
    const std::uint64_t counter = RunWatched(
        []
        {
            std::atomic<std::uint64_t> counted{0};
            {
                JobSystem jobs(3);
                for (int i = 0; i < 5000; ++i)
                {
                    jobs.Schedule(
                        [&counted, &jobs]
                        {
                            counted.fetch_add(1, std::memory_order_relaxed);
                            if (counted.load(std::memory_order_relaxed) % 500 == 0)
                            {
                                jobs.Schedule([&counted] { counted.fetch_add(1, std::memory_order_relaxed); });
                            }
                        });
                }
            }
            return counted.load();
        });
    SYN_CHECK(counter >= 5000);
}

SYN_TEST(JobSystem, WorkerIndexIsZeroOnCallerAndInRangeInsideJobs)
{
    struct Outcome
    {
        std::uint32_t callerIndex = 99;
        std::uint64_t outOfRange = 0;
        std::uint64_t ranOnWorker = 0;
        std::uint32_t workerCount = 0;
    };
    const Outcome outcome = RunWatched(
        []
        {
            JobSystem jobs(3);
            Outcome result;
            result.callerIndex = JobSystem::CurrentWorkerIndex();
            result.workerCount = jobs.WorkerCount();
            std::atomic<std::uint64_t> outOfRange{0};
            std::atomic<std::uint64_t> onWorker{0};
            WaitGroup group;
            for (int i = 0; i < 2000; ++i)
            {
                jobs.Schedule(
                    [&]
                    {
                        const std::uint32_t index = JobSystem::CurrentWorkerIndex();
                        if (index > jobs.WorkerCount())
                        {
                            outOfRange.fetch_add(1);
                        }
                        if (index >= 1)
                        {
                            onWorker.fetch_add(1);
                        }
                    },
                    &group);
            }
            jobs.Wait(group);
            result.outOfRange = outOfRange.load();
            result.ranOnWorker = onWorker.load();
            return result;
        });
    SYN_CHECK_EQ(outcome.callerIndex, 0u);
    SYN_CHECK_EQ(outcome.workerCount, 3u);
    SYN_CHECK_EQ(outcome.outOfRange, std::uint64_t(0));
    SYN_CHECK(outcome.ranOnWorker > 0);
}
