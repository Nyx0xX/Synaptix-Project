#pragma once

#include "core/Result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace synaptix::app
{
struct ProcessMemoryStats
{
    std::uint64_t workingSetBytes = 0;
    std::uint64_t privateUsageBytes = 0;
    std::uint64_t peakWorkingSetBytes = 0;
    std::uint32_t handleCount = 0;
};

[[nodiscard]] ProcessMemoryStats CaptureProcessMemoryStats() noexcept;
[[nodiscard]] std::string NormalizeAdapterName(std::string_view raw);

// Named Win32 mutex guard ensuring only one live game client instance runs when launched via launcher/start.
class SingleInstanceGuard
{
public:
    SingleInstanceGuard() = default;
    ~SingleInstanceGuard();

    SingleInstanceGuard(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard(SingleInstanceGuard&& other) noexcept;
    SingleInstanceGuard& operator=(SingleInstanceGuard&& other) noexcept;

    [[nodiscard]] bool TryAcquire(const wchar_t* mutexName = L"Local\\SynaptixClient_SingleInstance") noexcept;
    void Release() noexcept;
    [[nodiscard]] bool IsAcquired() const noexcept { return handle_ != nullptr; }

private:
    void* handle_ = nullptr;
};

// Unhandled exception filter + MiniDumpWriteDump capture (dynamically loads dbghelp.dll).
class CrashHandler
{
public:
    static void Install(const std::filesystem::path& dumpDirectory, std::string buildTag);
    static void Uninstall() noexcept;
    [[nodiscard]] static core::Result<std::size_t> WriteSelfMiniDump(const std::filesystem::path& dumpFilePath);
};
} // namespace synaptix::app
