#include "app/RuntimeHardening.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <format>
#include <mutex>

namespace synaptix::app
{
namespace
{
using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE hProcess, DWORD ProcessId, HANDLE hFile, DWORD DumpType,
                                          void* ExceptionParam, void* UserStreamParam, void* CallbackParam);

constexpr DWORD kMiniDumpNormal = 0x00000000u;

struct MinidumpExceptionInfo
{
    DWORD threadId = 0;
    EXCEPTION_POINTERS* exceptionPointers = nullptr;
    BOOL clientPointers = FALSE;
};

struct CrashState
{
    std::mutex mutex;
    std::filesystem::path dumpDir;
    std::string buildTag;
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
    bool installed = false;
};

CrashState& GetCrashState()
{
    static CrashState state;
    return state;
}

core::Result<std::size_t> WriteMiniDumpImpl(const std::filesystem::path& dumpFilePath, EXCEPTION_POINTERS* exceptionPtrs)
{
    std::error_code ec;
    if (dumpFilePath.has_parent_path())
    {
        std::filesystem::create_directories(dumpFilePath.parent_path(), ec);
    }

    const HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
    if (dbghelp == nullptr)
    {
        return core::MakeError(std::format("LoadLibraryW(dbghelp.dll) failed (Win32 error {})", GetLastError()));
    }

    const auto writeDump = reinterpret_cast<MiniDumpWriteDumpFn>(
        reinterpret_cast<void*>(GetProcAddress(dbghelp, "MiniDumpWriteDump")));
    if (writeDump == nullptr)
    {
        FreeLibrary(dbghelp);
        return core::MakeError("GetProcAddress(MiniDumpWriteDump) failed");
    }

    const HANDLE file = CreateFileW(dumpFilePath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD err = GetLastError();
        FreeLibrary(dbghelp);
        return core::MakeError(std::format("CreateFileW failed for minidump (Win32 error {})", err));
    }

    MinidumpExceptionInfo exInfo{};
    void* exParam = nullptr;
    if (exceptionPtrs != nullptr)
    {
        exInfo.threadId = GetCurrentThreadId();
        exInfo.exceptionPointers = exceptionPtrs;
        exInfo.clientPointers = FALSE;
        exParam = &exInfo;
    }

    const BOOL ok = writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, kMiniDumpNormal, exParam, nullptr, nullptr);
    const DWORD writeErr = ok ? 0u : GetLastError();
    LARGE_INTEGER fileSize{};
    if (ok)
    {
        GetFileSizeEx(file, &fileSize);
    }
    CloseHandle(file);
    FreeLibrary(dbghelp);

    if (!ok || fileSize.QuadPart <= 0)
    {
        return core::MakeError(std::format("MiniDumpWriteDump failed (Win32 error {})", writeErr));
    }
    return static_cast<std::size_t>(fileSize.QuadPart);
}

LONG WINAPI UnhandledCrashFilter(EXCEPTION_POINTERS* exceptionPtrs)
{
    CrashState& state = GetCrashState();
    std::scoped_lock lock(state.mutex);
    if (state.installed && !state.dumpDir.empty())
    {
        const std::wstring fileName =
            std::format(L"synaptix_crash_{}_{}.dmp", GetCurrentProcessId(), GetTickCount64());
        (void)WriteMiniDumpImpl(state.dumpDir / fileName, exceptionPtrs);
    }
    return state.previousFilter != nullptr ? state.previousFilter(exceptionPtrs) : EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

ProcessMemoryStats CaptureProcessMemoryStats() noexcept
{
    ProcessMemoryStats stats{};
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)) != 0)
    {
        stats.workingSetBytes = static_cast<std::uint64_t>(pmc.WorkingSetSize);
        stats.privateUsageBytes = static_cast<std::uint64_t>(pmc.PrivateUsage);
        stats.peakWorkingSetBytes = static_cast<std::uint64_t>(pmc.PeakWorkingSetSize);
    }
    DWORD handles = 0;
    if (GetProcessHandleCount(GetCurrentProcess(), &handles) != 0)
    {
        stats.handleCount = static_cast<std::uint32_t>(handles);
    }
    return stats;
}

std::string NormalizeAdapterName(std::string_view raw)
{
    std::string out(raw);
    std::replace(out.begin(), out.end(), '%', ' ');
    return out;
}

SingleInstanceGuard::~SingleInstanceGuard()
{
    Release();
}

SingleInstanceGuard::SingleInstanceGuard(SingleInstanceGuard&& other) noexcept : handle_(other.handle_)
{
    other.handle_ = nullptr;
}

SingleInstanceGuard& SingleInstanceGuard::operator=(SingleInstanceGuard&& other) noexcept
{
    if (this != &other)
    {
        Release();
        handle_ = other.handle_;
        other.handle_ = nullptr;
    }
    return *this;
}

bool SingleInstanceGuard::TryAcquire(const wchar_t* mutexName) noexcept
{
    Release();
    if (mutexName == nullptr || *mutexName == L'\0')
    {
        return false;
    }
    const HANDLE handle = CreateMutexW(nullptr, FALSE, mutexName);
    if (handle == nullptr)
    {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(handle);
        return false;
    }
    handle_ = handle;
    return true;
}

void SingleInstanceGuard::Release() noexcept
{
    if (handle_ != nullptr)
    {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
}

void CrashHandler::Install(const std::filesystem::path& dumpDirectory, std::string buildTag)
{
    CrashState& state = GetCrashState();
    std::scoped_lock lock(state.mutex);
    std::error_code ec;
    std::filesystem::create_directories(dumpDirectory, ec);
    state.dumpDir = dumpDirectory;
    state.buildTag = std::move(buildTag);
    if (!state.installed)
    {
        state.previousFilter = SetUnhandledExceptionFilter(&UnhandledCrashFilter);
        state.installed = true;
    }
}

void CrashHandler::Uninstall() noexcept
{
    CrashState& state = GetCrashState();
    std::scoped_lock lock(state.mutex);
    if (state.installed)
    {
        SetUnhandledExceptionFilter(state.previousFilter);
        state.previousFilter = nullptr;
        state.installed = false;
    }
}

core::Result<std::size_t> CrashHandler::WriteSelfMiniDump(const std::filesystem::path& dumpFilePath)
{
    return WriteMiniDumpImpl(dumpFilePath, nullptr);
}
} // namespace synaptix::app
