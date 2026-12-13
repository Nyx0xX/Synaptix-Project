#pragma once

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>
#include <type_traits>
#include <utility>

namespace synaptix::test
{
// Runs the callable on its own thread. If it has not finished within the limit the process is terminated,
// because a hung thread cannot be reclaimed and would block the whole suite.
template <class F>
auto RunWatched(F&& function, std::chrono::seconds limit = std::chrono::seconds(30))
{
    using Result = std::invoke_result_t<F&>;
    std::promise<Result> promise;
    std::future<Result> future = promise.get_future();
    std::thread runner(
        [&]
        {
            if constexpr (std::is_void_v<Result>)
            {
                function();
                promise.set_value();
            }
            else
            {
                promise.set_value(function());
            }
        });
    if (future.wait_for(limit) != std::future_status::ready)
    {
        std::printf("[ FAIL ] watchdog: scenario still running after %lld s, terminating the test process\n",
                    static_cast<long long>(limit.count()));
        std::fflush(stdout);
        std::_Exit(1);
    }
    runner.join();
    return future.get();
}
} // namespace synaptix::test
