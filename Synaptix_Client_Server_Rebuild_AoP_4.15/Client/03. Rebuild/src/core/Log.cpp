#include "core/Log.h"

#include "core/Text.h"

#include <windows.h>

#include <string>

namespace synaptix::core
{
namespace
{
std::string_view LevelName(LogLevel level) noexcept
{
    switch (level)
    {
    case LogLevel::Trace:
        return "TRACE";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO ";
    case LogLevel::Warn:
        return "WARN ";
    case LogLevel::Error:
        return "ERROR";
    }
    return "?????";
}
} // namespace

Log::~Log()
{
    Flush();
}

Result<void> Log::OpenFile(const std::filesystem::path& path, bool append)
{
    std::error_code error;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
        {
            return MakeError(std::format("cannot create log directory for '{}': {}", WideToUtf8(path.native()),
                                         error.message()));
        }
    }

    std::ofstream stream(path, std::ios::binary | std::ios::out | (append ? std::ios::app : std::ios::trunc));
    if (!stream.is_open())
    {
        return MakeError(std::format("cannot open log file '{}'", WideToUtf8(path.native())));
    }

    const std::lock_guard<std::mutex> lock(mutex_);
    file_ = std::move(stream);
    return {};
}

void Log::AddSink(std::shared_ptr<LogSink> sink)
{
    if (sink == nullptr)
    {
        return;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    sinks_.push_back(std::move(sink));
}

void Log::Write(LogLevel level, std::string_view channel, std::string_view message)
{
    if (level < minimum_.load(std::memory_order_relaxed))
    {
        return;
    }
    counts_[static_cast<std::size_t>(level)].fetch_add(1, std::memory_order_relaxed);

    SYSTEMTIME time{};
    GetLocalTime(&time);
    const std::string line = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} [{}] [{}] {}", time.wYear,
                                         time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                                         time.wMilliseconds, LevelName(level), channel, message);

    const std::lock_guard<std::mutex> lock(mutex_);
    if (file_.is_open())
    {
        file_.write(line.data(), static_cast<std::streamsize>(line.size()));
        file_.put('\n');
        if (level >= LogLevel::Warn)
        {
            file_.flush();
        }
    }
    for (const std::shared_ptr<LogSink>& sink : sinks_)
    {
        sink->Write(level, line);
    }
}

void Log::Flush()
{
    const std::lock_guard<std::mutex> lock(mutex_);
    if (file_.is_open())
    {
        file_.flush();
    }
}

std::uint64_t Log::Count(LogLevel level) const noexcept
{
    return counts_[static_cast<std::size_t>(level)].load(std::memory_order_relaxed);
}
} // namespace synaptix::core
