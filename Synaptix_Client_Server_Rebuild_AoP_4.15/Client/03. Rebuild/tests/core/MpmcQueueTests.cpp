#include "TestHarness.h"
#include "TestSupport.h"

#include "core/MpmcQueue.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

using synaptix::core::MpmcQueue;
using synaptix::test::RunWatched;

SYN_TEST(MpmcQueue, SingleThreadFifoAndFullEmpty)
{
    MpmcQueue<int> queue(8);
    int out = -1;
    SYN_CHECK(!queue.TryPop(out));
    for (int i = 0; i < 8; ++i)
    {
        SYN_REQUIRE(queue.TryPush(int(i)));
    }
    SYN_CHECK(!queue.TryPush(99));
    for (int i = 0; i < 8; ++i)
    {
        SYN_REQUIRE(queue.TryPop(out));
        SYN_CHECK_EQ(out, i);
    }
    SYN_CHECK(!queue.TryPop(out));

    for (int lap = 0; lap < 5; ++lap)
    {
        for (int i = 0; i < 8; ++i)
        {
            SYN_REQUIRE(queue.TryPush(lap * 100 + i));
        }
        for (int i = 0; i < 8; ++i)
        {
            SYN_REQUIRE(queue.TryPop(out));
            SYN_CHECK_EQ(out, lap * 100 + i);
        }
    }
}

SYN_TEST(MpmcQueue, CapacityRoundsUpToPowerOfTwo)
{
    SYN_CHECK_EQ(MpmcQueue<int>(1).Capacity(), std::size_t(2));
    SYN_CHECK_EQ(MpmcQueue<int>(2).Capacity(), std::size_t(2));
    SYN_CHECK_EQ(MpmcQueue<int>(3).Capacity(), std::size_t(4));
    SYN_CHECK_EQ(MpmcQueue<int>(5).Capacity(), std::size_t(8));
    SYN_CHECK_EQ(MpmcQueue<int>(4096).Capacity(), std::size_t(4096));
    SYN_CHECK_EQ(MpmcQueue<int>(4097).Capacity(), std::size_t(8192));
}

SYN_TEST(MpmcQueue, MoveOnlyElementsAndDestructorReleasesRemaining)
{
    std::weak_ptr<int> watcher;
    {
        MpmcQueue<std::shared_ptr<int>> queue(4);
        auto shared = std::make_shared<int>(5);
        watcher = shared;
        SYN_REQUIRE(queue.TryPush(std::move(shared)));
        SYN_CHECK(!watcher.expired());
    }
    SYN_CHECK(watcher.expired());

    MpmcQueue<std::unique_ptr<int>> queue(4);
    SYN_REQUIRE(queue.TryPush(std::make_unique<int>(11)));
    std::unique_ptr<int> out;
    SYN_REQUIRE(queue.TryPop(out));
    SYN_REQUIRE(out != nullptr);
    SYN_CHECK_EQ(*out, 11);
}

SYN_TEST(MpmcQueue, FourProducersFourConsumersDeliverEveryValueExactlyOnce)
{
    constexpr std::uint32_t kProducers = 4;
    constexpr std::uint32_t kConsumers = 4;
    constexpr std::uint32_t kPerProducer = 100000;
    constexpr std::uint32_t kTotal = kProducers * kPerProducer;

    struct Outcome
    {
        std::uint64_t sum = 0;
        std::uint32_t received = 0;
        std::uint32_t duplicates = 0;
        std::uint32_t outOfRange = 0;
    };

    const Outcome outcome = RunWatched(
        []
        {
            MpmcQueue<std::uint32_t> queue(1024);
            std::vector<std::atomic<std::uint8_t>> seen(kTotal);
            std::atomic<std::uint64_t> sum{0};
            std::atomic<std::uint32_t> received{0};
            std::atomic<std::uint32_t> duplicates{0};
            std::atomic<std::uint32_t> outOfRange{0};

            std::vector<std::thread> threads;
            for (std::uint32_t p = 0; p < kProducers; ++p)
            {
                threads.emplace_back(
                    [&queue, p]
                    {
                        for (std::uint32_t i = 0; i < kPerProducer; ++i)
                        {
                            std::uint32_t value = p * kPerProducer + i;
                            while (!queue.TryPush(std::move(value)))
                            {
                                std::this_thread::yield();
                            }
                        }
                    });
            }
            for (std::uint32_t c = 0; c < kConsumers; ++c)
            {
                threads.emplace_back(
                    [&]
                    {
                        std::uint32_t value = 0;
                        while (received.load(std::memory_order_relaxed) < kTotal)
                        {
                            if (!queue.TryPop(value))
                            {
                                std::this_thread::yield();
                                continue;
                            }
                            if (value >= kTotal)
                            {
                                outOfRange.fetch_add(1);
                            }
                            else if (seen[value].exchange(1) != 0)
                            {
                                duplicates.fetch_add(1);
                            }
                            sum.fetch_add(value);
                            received.fetch_add(1, std::memory_order_relaxed);
                        }
                    });
            }
            for (std::thread& thread : threads)
            {
                thread.join();
            }
            return Outcome{sum.load(), received.load(), duplicates.load(), outOfRange.load()};
        });

    const std::uint64_t expectedSum = std::uint64_t(kTotal) * (kTotal - 1) / 2;
    SYN_CHECK_EQ(outcome.received, kTotal);
    SYN_CHECK_EQ(outcome.sum, expectedSum);
    SYN_CHECK_EQ(outcome.duplicates, 0u);
    SYN_CHECK_EQ(outcome.outOfRange, 0u);
}
