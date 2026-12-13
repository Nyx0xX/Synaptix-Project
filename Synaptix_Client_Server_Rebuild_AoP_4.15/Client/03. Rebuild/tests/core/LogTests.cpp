#include "TestHarness.h"

#include "core/File.h"
#include "core/Log.h"

#include <atomic>
#include <memory>
#include <regex>
#include <string>
#include <thread>
#include <vector>

using namespace synaptix::core;

namespace
{
const std::regex& LineShape()
{
    static const std::regex shape(
        R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3} \[(TRACE|DEBUG|INFO |WARN |ERROR)\] \[[^\]]*\] .*$)");
    return shape;
}

std::vector<std::string> ReadLines(const std::filesystem::path& path)
{
    std::vector<std::string> lines;
    const auto bytes = ReadFile(path);
    if (!bytes)
    {
        return lines;
    }
    std::string current;
    for (const std::uint8_t byte : bytes.Value())
    {
        if (byte == '\n')
        {
            lines.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(static_cast<char>(byte));
        }
    }
    if (!current.empty())
    {
        lines.push_back(current);
    }
    return lines;
}

class CollectingSink : public LogSink
{
public:
    void Write(LogLevel level, std::string_view line) override
    {
        levels.push_back(level);
        lines.emplace_back(line);
    }

    std::vector<LogLevel> levels;
    std::vector<std::string> lines;
};
} // namespace

SYN_TEST(Log, FileLineShape)
{
    const std::filesystem::path path = ctx.TempDir() / "nested" / "dir" / "test.log";
    {
        Log log;
        log.SetLevel(LogLevel::Trace);
        SYN_REQUIRE(log.OpenFile(path));
        log.Write(LogLevel::Trace, "net", "trace message");
        log.Write(LogLevel::Debug, "core", "debug message");
        log.Write(LogLevel::Info, "ui", "info message");
        log.Write(LogLevel::Warn, "world", "warn message");
        log.Format(LogLevel::Error, "render", "value={} name={}", 42, "abc");
    }
    const std::vector<std::string> lines = ReadLines(path);
    SYN_REQUIRE(lines.size() == 5);
    for (const std::string& line : lines)
    {
        SYN_CHECK(std::regex_match(line, LineShape()));
    }
    SYN_CHECK(lines[0].find("[TRACE] [net] trace message") != std::string::npos);
    SYN_CHECK(lines[2].find("[INFO ] [ui] info message") != std::string::npos);
    SYN_CHECK(lines[3].find("[WARN ] [world] warn message") != std::string::npos);
    SYN_CHECK(lines[4].find("[ERROR] [render] value=42 name=abc") != std::string::npos);
}

SYN_TEST(Log, LevelFilterDropsAndDoesNotCount)
{
    Log log;
    SYN_CHECK(log.Count(LogLevel::Info) == 0);
    log.Write(LogLevel::Debug, "c", "dropped");
    log.Write(LogLevel::Trace, "c", "dropped");
    log.Format(LogLevel::Debug, "c", "dropped {}", 1);
    SYN_CHECK(log.Count(LogLevel::Debug) == 0);
    SYN_CHECK(log.Count(LogLevel::Trace) == 0);

    log.Write(LogLevel::Info, "c", "kept");
    log.Write(LogLevel::Info, "c", "kept");
    log.Write(LogLevel::Warn, "c", "kept");
    log.Write(LogLevel::Error, "c", "kept");
    SYN_CHECK(log.Count(LogLevel::Info) == 2);
    SYN_CHECK(log.Count(LogLevel::Warn) == 1);
    SYN_CHECK(log.Count(LogLevel::Error) == 1);

    log.SetLevel(LogLevel::Error);
    log.Write(LogLevel::Warn, "c", "now dropped");
    SYN_CHECK(log.Count(LogLevel::Warn) == 1);
    log.SetLevel(LogLevel::Debug);
    log.Write(LogLevel::Debug, "c", "now kept");
    SYN_CHECK(log.Count(LogLevel::Debug) == 1);
}

SYN_TEST(Log, CustomSinkReceivesLines)
{
    Log log;
    const auto sink = std::make_shared<CollectingSink>();
    log.AddSink(sink);
    log.Write(LogLevel::Info, "chan", "hello");
    log.Write(LogLevel::Debug, "chan", "filtered");
    log.Write(LogLevel::Error, "chan", "bad");
    SYN_REQUIRE(sink->lines.size() == 2);
    SYN_CHECK(sink->levels[0] == LogLevel::Info);
    SYN_CHECK(sink->levels[1] == LogLevel::Error);
    SYN_CHECK(sink->lines[0].find("[INFO ] [chan] hello") != std::string::npos);
    SYN_CHECK(std::regex_match(sink->lines[1], LineShape()));
}

SYN_TEST(Log, EmbeddedNewlinesAreWrittenAsIs)
{
    const std::filesystem::path path = ctx.TempDir() / "newline.log";
    {
        Log log;
        SYN_REQUIRE(log.OpenFile(path, false));
        log.Write(LogLevel::Info, "c", "first\nsecond");
    }
    const std::vector<std::string> lines = ReadLines(path);
    SYN_REQUIRE(lines.size() == 2);
    SYN_CHECK(lines[1] == "second");
}

SYN_TEST(Log, AppendAndTruncate)
{
    const std::filesystem::path path = ctx.TempDir() / "append.log";
    {
        Log log;
        SYN_REQUIRE(log.OpenFile(path, false));
        log.Write(LogLevel::Info, "c", "one");
    }
    {
        Log log;
        SYN_REQUIRE(log.OpenFile(path, true));
        log.Write(LogLevel::Info, "c", "two");
    }
    SYN_CHECK(ReadLines(path).size() == 2);
    {
        Log log;
        SYN_REQUIRE(log.OpenFile(path, false));
        log.Write(LogLevel::Info, "c", "three");
    }
    SYN_CHECK(ReadLines(path).size() == 1);
}

SYN_TEST(Log, ConcurrentWritersProduceNoTornLines)
{
    const std::filesystem::path path = ctx.TempDir() / "threads.log";
    constexpr int kThreads = 8;
    constexpr int kLinesPerThread = 2000;
    {
        Log log;
        SYN_REQUIRE(log.OpenFile(path, false));
        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t)
        {
            threads.emplace_back(
                [&log, t]
                {
                    for (int i = 0; i < kLinesPerThread; ++i)
                    {
                        log.Format(i % 100 == 0 ? LogLevel::Warn : LogLevel::Info, "thread", "t={} i={} payload=0123456789abcdef",
                                   t, i);
                    }
                });
        }
        for (std::thread& thread : threads)
        {
            thread.join();
        }
        SYN_CHECK(log.Count(LogLevel::Info) + log.Count(LogLevel::Warn) ==
                  static_cast<std::uint64_t>(kThreads * kLinesPerThread));
    }
    const std::vector<std::string> lines = ReadLines(path);
    SYN_CHECK_EQ(lines.size(), std::size_t(kThreads * kLinesPerThread));
    std::size_t torn = 0;
    for (const std::string& line : lines)
    {
        if (!std::regex_match(line, LineShape()) || line.find("payload=0123456789abcdef") == std::string::npos)
        {
            ++torn;
        }
    }
    SYN_CHECK_EQ(torn, std::size_t(0));
}
