#include "core/File.h"

#include "core/Text.h"

#include <windows.h>

#include <algorithm>
#include <format>
#include <utility>

namespace synaptix::core
{
namespace
{
class Handle
{
public:
    explicit Handle(HANDLE handle) noexcept : handle_(handle) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle()
    {
        if (IsValid())
        {
            CloseHandle(handle_);
        }
    }

    [[nodiscard]] bool IsValid() const noexcept { return handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr; }
    [[nodiscard]] HANDLE Get() const noexcept { return handle_; }

private:
    HANDLE handle_;
};

Error Win32Error(const char* action, const std::filesystem::path& path, DWORD code)
{
    return MakeError(std::format("{} '{}' failed (Win32 error {})", action, WideToUtf8(path.native()), code));
}

HANDLE OpenForRead(const std::filesystem::path& path) noexcept
{
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}
} // namespace

Result<std::vector<std::uint8_t>> ReadFile(const std::filesystem::path& path, std::uint64_t maxBytes)
{
    const Handle file(OpenForRead(path));
    if (!file.IsValid())
    {
        return Win32Error("open", path, GetLastError());
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.Get(), &size))
    {
        return Win32Error("size query of", path, GetLastError());
    }
    const std::uint64_t fileSize = static_cast<std::uint64_t>(size.QuadPart);
    if (fileSize > maxBytes)
    {
        return MakeError(std::format("file '{}' is {} bytes, above the limit of {} bytes", WideToUtf8(path.native()),
                                     fileSize, maxBytes));
    }
    if (fileSize > static_cast<std::uint64_t>(std::vector<std::uint8_t>().max_size()))
    {
        return MakeError(std::format("file '{}' is too large for this process", WideToUtf8(path.native())));
    }

    std::vector<std::uint8_t> bytes;
    bytes.resize(static_cast<std::size_t>(fileSize));
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 1u << 30));
        DWORD read = 0;
        if (!::ReadFile(file.Get(), bytes.data() + offset, chunk, &read, nullptr))
        {
            return Win32Error("read of", path, GetLastError());
        }
        if (read == 0)
        {
            return MakeError(std::format("file '{}' ended after {} of {} bytes (it shrank while reading)",
                                         WideToUtf8(path.native()), offset, bytes.size()));
        }
        offset += read;
    }
    return bytes;
}

MappedFile::MappedFile(MappedFile&& other) noexcept
    : view_(std::exchange(other.view_, nullptr)), size_(std::exchange(other.size_, 0))
{
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept
{
    if (this != &other)
    {
        Close();
        view_ = std::exchange(other.view_, nullptr);
        size_ = std::exchange(other.size_, 0);
    }
    return *this;
}

MappedFile::~MappedFile()
{
    Close();
}

void MappedFile::Close() noexcept
{
    if (view_ != nullptr)
    {
        UnmapViewOfFile(view_);
    }
    view_ = nullptr;
    size_ = 0;
}

std::span<const std::uint8_t> MappedFile::Bytes() const noexcept
{
    if (view_ == nullptr)
    {
        return {};
    }
    return std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(view_), static_cast<std::size_t>(size_));
}

Result<MappedFile> MappedFile::Open(const std::filesystem::path& path)
{
    const Handle file(OpenForRead(path));
    if (!file.IsValid())
    {
        return Win32Error("open", path, GetLastError());
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.Get(), &size))
    {
        return Win32Error("size query of", path, GetLastError());
    }

    MappedFile mapped;
    if (size.QuadPart == 0)
    {
        return mapped;
    }
    if (static_cast<std::uint64_t>(size.QuadPart) > static_cast<std::uint64_t>(SIZE_MAX))
    {
        return MakeError(std::format("file '{}' is too large to map in this process", WideToUtf8(path.native())));
    }

    const Handle mapping(CreateFileMappingW(file.Get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping.IsValid())
    {
        return Win32Error("mapping of", path, GetLastError());
    }
    const void* view = MapViewOfFile(mapping.Get(), FILE_MAP_READ, 0, 0, 0);
    if (view == nullptr)
    {
        return Win32Error("map view of", path, GetLastError());
    }
    mapped.view_ = view;
    mapped.size_ = static_cast<std::uint64_t>(size.QuadPart);
    return mapped;
}
} // namespace synaptix::core
