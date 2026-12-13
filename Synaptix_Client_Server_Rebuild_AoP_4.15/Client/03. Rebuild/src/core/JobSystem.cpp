#include "core/JobSystem.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <string>

namespace synaptix::core
{
namespace
{
constexpr std::size_t kQueueCapacity = 4096;
constexpr unsigned kSpinsBeforeSleeping = 200;

thread_local const JobSystem* tlsOwner = nullptr;
thread_local std::uint32_t tlsWorkerIndex = 0;
} // namespace

JobSystem::JobSystem(std::uint32_t workerThreads) : queue_(kQueueCapacity)
{
    if (workerThreads == 0)
    {
        const std::uint32_t hardware = std::thread::hardware_concurrency();
        workerThreads = hardware > 2 ? hardware - 1 : 1;
    }
    workers_.reserve(workerThreads);
    for (std::uint32_t i = 1; i <= workerThreads; ++i)
    {
        workers_.emplace_back([this, i] { WorkerMain(i); });
    }
}

JobSystem::~JobSystem()
{
    HelpUntil([this] { return unfinished_.load() == 0; });
    stopping_.store(true, std::memory_order_release);
    permits_.release(static_cast<std::ptrdiff_t>(workers_.size()));
    for (std::thread& worker : workers_)
    {
        worker.join();
    }
}

std::uint32_t JobSystem::CurrentWorkerIndex() noexcept
{
    return tlsWorkerIndex;
}

std::uint32_t JobSystem::IndexForThisThread() const noexcept
{
    return tlsOwner == this ? tlsWorkerIndex : 0;
}

void JobSystem::WorkerMain(std::uint32_t index)
{
    tlsOwner = this;
    tlsWorkerIndex = index;
    const std::wstring name = L"Synaptix Worker " + std::to_wstring(index);
    SetThreadDescription(GetCurrentThread(), name.c_str());

    for (;;)
    {
        permits_.acquire();
        if (stopping_.load(std::memory_order_acquire))
        {
            return;
        }
        PopAndExecute();
    }
}

void JobSystem::Execute(Job& job) noexcept
{
    JobFunction function = std::move(job.function);
    WaitGroup* const group = job.group;
    function();
    function = nullptr;
    if (group != nullptr && group->Done())
    {
        WakeSleepers();
    }
    if (unfinished_.fetch_sub(1) == 1)
    {
        WakeSleepers();
    }
}

void JobSystem::PopAndExecute()
{
    Job job;
    while (!queue_.TryPop(job))
    {
        std::this_thread::yield();
    }
    Execute(job);
}

bool JobSystem::RunOne()
{
    if (!permits_.try_acquire())
    {
        return false;
    }
    PopAndExecute();
    return true;
}

template <class Predicate>
void JobSystem::HelpUntil(Predicate done)
{
    for (;;)
    {
        if (done())
        {
            return;
        }
        if (RunOne())
        {
            continue;
        }
        bool ran = false;
        for (unsigned spin = 0; spin < kSpinsBeforeSleeping; ++spin)
        {
            if (done())
            {
                return;
            }
            if (RunOne())
            {
                ran = true;
                break;
            }
            _mm_pause();
        }
        if (ran)
        {
            continue;
        }
        sleepers_.fetch_add(1);
        const std::uint32_t epoch = wakeEpoch_.load();
        if (!done() && !RunOne())
        {
            wakeEpoch_.wait(epoch);
        }
        sleepers_.fetch_sub(1);
    }
}

void JobSystem::Schedule(JobFunction job, WaitGroup* group)
{
    if (group != nullptr)
    {
        group->Add(1);
    }
    unfinished_.fetch_add(1, std::memory_order_acq_rel);

    Job entry{std::move(job), group};
    if (queue_.TryPush(std::move(entry)))
    {
        permits_.release();
        WakeSleepers();
        return;
    }
    Execute(entry);
}

void JobSystem::Wait(WaitGroup& group)
{
    HelpUntil([&group] { return group.IsDone(); });
}

void JobSystem::ParallelFor(
    std::uint32_t count, std::uint32_t grainSize,
    const std::function<void(std::uint32_t begin, std::uint32_t end, std::uint32_t workerIndex)>& body)
{
    if (count == 0)
    {
        return;
    }
    const std::uint32_t grain = grainSize != 0 ? grainSize : std::max<std::uint32_t>(1, count / (ParticipantCount() * 4));
    const std::uint64_t chunkCount = (static_cast<std::uint64_t>(count) + grain - 1) / grain;

    std::atomic<std::uint64_t> nextChunk{0};
    const auto claimChunks = [&]
    {
        const std::uint32_t workerIndex = IndexForThisThread();
        for (;;)
        {
            const std::uint64_t chunk = nextChunk.fetch_add(1, std::memory_order_relaxed);
            if (chunk >= chunkCount)
            {
                return;
            }
            const std::uint64_t begin = chunk * grain;
            const std::uint64_t end = std::min<std::uint64_t>(begin + grain, count);
            body(static_cast<std::uint32_t>(begin), static_cast<std::uint32_t>(end), workerIndex);
        }
    };

    if (chunkCount == 1)
    {
        claimChunks();
        return;
    }

    WaitGroup helpers;
    const std::uint64_t helperCount = std::min<std::uint64_t>(WorkerCount(), chunkCount - 1);
    for (std::uint64_t i = 0; i < helperCount; ++i)
    {
        Schedule(claimChunks, &helpers);
    }
    claimChunks();
    Wait(helpers);
}
} // namespace synaptix::core
