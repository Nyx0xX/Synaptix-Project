#pragma once

#include "core/File.h"
#include "core/Result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace synaptix::assets
{
inline constexpr std::size_t kRfsEntryBytes = 64;
inline constexpr std::size_t kRfsNameBytes = 56;

[[nodiscard]] bool EqualsIgnoreAsciiCase(std::string_view a, std::string_view b) noexcept;

struct AsciiCaseInsensitiveHash
{
    using is_transparent = void;

    [[nodiscard]] std::size_t operator()(std::string_view value) const noexcept
    {
        std::size_t hash = 0;
        std::size_t prime = 0;
        if constexpr (sizeof(std::size_t) >= 8)
        {
            hash = static_cast<std::size_t>(14695981039346656037ull);
            prime = static_cast<std::size_t>(1099511628211ull);
        }
        else
        {
            hash = static_cast<std::size_t>(2166136261u);
            prime = static_cast<std::size_t>(16777619u);
        }
        for (char ch : value)
        {
            const unsigned char lower =
                (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : static_cast<unsigned char>(ch);
            hash ^= static_cast<std::size_t>(lower);
            hash *= prime;
        }
        return hash;
    }
};

struct AsciiCaseInsensitiveEqual
{
    using is_transparent = void;

    [[nodiscard]] bool operator()(std::string_view a, std::string_view b) const noexcept
    {
        return EqualsIgnoreAsciiCase(a, b);
    }
};

struct RfsEntry
{
    // Bytes of the 56-byte name field up to the first NUL or the first byte outside 0x20..0x7E.
    std::string_view name;
    // True when the name stopped at a non-printable byte, not a NUL. 44 shipped entries carry 36 printable characters
    // followed by uninitialised bytes; their bodies are identified by content (R-XREF-01 #6). Native looks names up
    // as C strings (those extra bytes included), so no name is repaired here.
    bool nameTruncated = false;
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
};

// RFS archive (native lookup 9207A0/91EBC0, RF_Online_415.bin.c:807165-807185): [u32 count] then count x
// {char name[56], u32 absoluteOffset, u32 size}; payloads are plain byte slices (no compression or encryption).
class RfsArchive
{
public:
    [[nodiscard]] static core::Result<RfsArchive> Open(const std::filesystem::path& path);
    // Non-owning: bytes must outlive the archive.
    [[nodiscard]] static core::Result<RfsArchive> FromBytes(std::span<const std::uint8_t> bytes);

    [[nodiscard]] std::size_t EntryCount() const noexcept { return count_; }
    [[nodiscard]] RfsEntry Entry(std::size_t index) const noexcept;
    [[nodiscard]] std::span<const std::uint8_t> Data(std::size_t index) const noexcept;
    // O(1) ASCII case-insensitive exact match on Entry::name; first match wins (native keeps the first insertion, 91FC40).
    [[nodiscard]] std::optional<std::size_t> Find(std::string_view name) const noexcept;

private:
    void BuildIndex();

    core::MappedFile file_;
    std::span<const std::uint8_t> bytes_;
    std::size_t count_ = 0;
    std::unordered_map<std::string, std::size_t, AsciiCaseInsensitiveHash, AsciiCaseInsensitiveEqual> index_;
};
} // namespace synaptix::assets
