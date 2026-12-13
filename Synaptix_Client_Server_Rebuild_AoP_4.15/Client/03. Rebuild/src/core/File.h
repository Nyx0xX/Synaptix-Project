#pragma once

#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace synaptix::core
{
[[nodiscard]] Result<std::vector<std::uint8_t>> ReadFile(const std::filesystem::path& path,
                                                         std::uint64_t maxBytes = 1ull << 30);

class MappedFile
{
public:
    MappedFile() = default;
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;
    ~MappedFile();

    [[nodiscard]] static Result<MappedFile> Open(const std::filesystem::path& path);
    [[nodiscard]] std::span<const std::uint8_t> Bytes() const noexcept;
    [[nodiscard]] std::uint64_t Size() const noexcept { return size_; }

private:
    void Close() noexcept;

    const void* view_ = nullptr;
    std::uint64_t size_ = 0;
};
} // namespace synaptix::core
