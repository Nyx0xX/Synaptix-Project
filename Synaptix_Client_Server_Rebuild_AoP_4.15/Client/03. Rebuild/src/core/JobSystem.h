#pragma once

#include "core/MpmcQueue.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <semaphore>
#include <thread>
#include <vector>

namespace synaptix::core
{
using JobFunction = std::function<void()>;

class WaitGroup
{
public:
    WaitGroup() = default;
    WaitGroup(const WaitGroup&) = delete;
    WaitGroup& operator=(const WaitGroup&) = delete;

    [[nodiscard]] bool IsDone() const noexcept { return outstanding_.load(std::memory_order_acquire) == 0; }

private:
    friend class JobSystem;

    void Add(std::uint32_t count = 1) noexcept { outstanding_.fetch_add(count, std::memory_order_relaxed); }
    bool Done() noexcept { return outstanding_.fetch_sub(1, std::memory_order_acq_rel) == 1; }

    std::atomic<std::uint32_t> outstanding_{0};
};

// Fixed pool of worker threads fed by a bounded MPMC queue. Threads that wait on a WaitGroup run queued jobs and
// otherwise sleep on an event count (wakeEpoch_/sleepers_): a changer publishes its change and then reads
// sleepers_; a sleeper increments sleepers_, reads the epoch and then re-checks its conditions. With seq_cst on
// all four accesses at least one side observes the other, so a wake-up cannot be lost.
// Every dequeue is paired with one semaphore permit that was released after the matching enqueue completed,
// so an idle worker sleeps on the semaphore and a permit holder is guaranteed an item (possibly after a very
// short wait for a producer that is still publishing its cell).
// Concurrent callers that are not workers all report worker index 0, so per-index scratch state must not be
// shared between two such callers at the same time.
class JobSystem
{
public:
    explicit JobSystem(std::uint32_t workerThreads = 0);
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    [[nodiscard]] std::uint32_t WorkerCount() const noexcept { return static_cast<std::uint32_t>(workers_.size()); }
    [[nodiscard]] std::uint32_t ParticipantCount() const noexcept { return WorkerCount() + 1; }
    [[nodiscard]] static std::uint32_t CurrentWorkerIndex() noexcept;

    void Schedule(JobFunction job, WaitGroup* group = nullptr);
    void Wait(WaitGroup& group);
    void ParallelFor(std::uint32_t count, std::uint32_t grainSize,
                     const std::function<void(std::uint32_t begin, std::uint32_t end, std::uint32_t workerIndex)>& body);

private:
    struct Job
    {
        JobFunction function;
        WaitGroup* group = nullptr;
    };

    void WorkerMain(std::uint32_t index);
    void Execute(Job& job) noexcept;
    void PopAndExecute();
    bool RunOne();
    template <class Predicate>
    void HelpUntil(Predicate done);
    void WakeSleepers() noexcept
    {
        if (sleepers_.load() != 0)
        {
            wakeEpoch_.fetch_add(1);
            wakeEpoch_.notify_all();
        }
    }
    [[nodiscard]] std::uint32_t IndexForThisThread() const noexcept;

    MpmcQueue<Job> queue_;
    std::counting_semaphore<> permits_{0};
    std::atomic<std::uint32_t> wakeEpoch_{0};
    std::atomic<std::uint32_t> sleepers_{0};
    std::atomic<std::uint64_t> unfinished_{0};
    std::atomic<bool> stopping_{false};
    std::vector<std::thread> workers_;
};
} // namespace synaptix::core
