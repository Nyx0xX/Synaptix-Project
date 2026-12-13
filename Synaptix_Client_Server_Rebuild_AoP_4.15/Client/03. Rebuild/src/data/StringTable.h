#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>

namespace synaptix::data
{
// NDLanguage.edf: [u32 n] then n x {i32 id, i32 byteLength, char[byteLength]}. Views point into the payload passed
// to Parse, which must outlive this object.
class StringTable
{
public:
    [[nodiscard]] static core::Result<StringTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::uint32_t Count() const noexcept { return count_; }
    [[nodiscard]] std::optional<std::string_view> Find(std::int32_t id) const;
    [[nodiscard]] bool ConsumedExactly() const noexcept { return consumedExactly_; }

private:
    std::unordered_map<std::int32_t, std::string_view> entries_;
    std::uint32_t count_ = 0;
    bool consumedExactly_ = false;
};

struct LoadedStringTable
{
    EdfDecoded edf;
    StringTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedStringTable>> LoadStringTable(const std::filesystem::path& path);

// Typed locale string lookup over NDLanguage.edf StringTable (returns fallback if ID is absent).
[[nodiscard]] inline std::string_view LookupLocaleString(const StringTable& table, std::int32_t id,
                                                         std::string_view fallback = {})
{
    if (const std::optional<std::string_view> found = table.Find(id); found.has_value())
    {
        return *found;
    }
    return fallback;
}
} // namespace synaptix::data
