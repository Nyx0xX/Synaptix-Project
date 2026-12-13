#pragma once

#include "core/Result.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace synaptix::core
{
enum class LogLevel : std::uint8_t
{
    Trace,
    Debug,
    Info,
    Warn,
    Error
};

class LogSink
{
public:
    virtual ~LogSink() = default;
    virtual void Write(LogLevel level, std::string_view line) = 0;
};

// Thread-safe. Sinks are invoked while the log mutex is held, so a sink must not call back into the same Log.
class Log
{
public:
    Log() = default;
    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;
    ~Log();

    void SetLevel(LogLevel minimum) noexcept { minimum_.store(minimum, std::memory_order_relaxed); }
    [[nodiscard]] Result<void> OpenFile(const std::filesystem::path& path, bool append = true);
    void AddSink(std::shared_ptr<LogSink> sink);
    void Write(LogLevel level, std::string_view channel, std::string_view message);

    template <class... Args>
    void Format(LogLevel level, std::string_view channel, std::format_string<Args...> fmt, Args&&... args)
    {
        if (level < minimum_.load(std::memory_order_relaxed))
        {
            return;
        }
        Write(level, channel, std::format(fmt, std::forward<Args>(args)...));
    }

    void Flush();
    [[nodiscard]] std::uint64_t Count(LogLevel level) const noexcept;

private:
    static constexpr std::size_t kLevelCount = 5;

    std::atomic<LogLevel> minimum_{LogLevel::Info};
    std::array<std::atomic<std::uint64_t>, kLevelCount> counts_{};
    std::mutex mutex_;
    std::ofstream file_;
    std::vector<std::shared_ptr<LogSink>> sinks_;
};
} // namespace synaptix::core
