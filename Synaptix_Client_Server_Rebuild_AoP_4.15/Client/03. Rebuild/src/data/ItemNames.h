#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::data
{
inline constexpr std::size_t kItemNameBytes = 64;
inline constexpr std::size_t kNameSectionLimit = 44;
inline constexpr std::size_t kDescriptionSectionLimit = 46;
inline constexpr std::size_t kExtraTextKeyBytes = 64;

// NDItem.edf, read in the native order (RF_Online_415.bin.c:386688-386708, sub_5DBC70 :386740, sub_5DBE80 :386793):
//   1. 44 name sections (item tables 0..43; native skips 44 and 45): [u32 count][count x char[64]].
//      Native attaches min(count, item rows) names and skips the rest, so count may differ from the row count.
//   2. 46 description sections: [u32 count] then count x {u32 itemId, u32 value, u32 length, char[length]}.
//   3. one extra text section: [u32 count] then count x {u32 id, char key[64], u32 length, char[length]}.
// The payload must be consumed exactly. Views point into the payload given to Parse, which must outlive this object.
class ItemNames
{
public:
    struct ExtraText
    {
        std::uint32_t id = 0;
        std::string_view key;
        std::string_view text;
    };

    [[nodiscard]] static core::Result<ItemNames> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t NameSectionCount() const noexcept { return names_.size(); }
    [[nodiscard]] std::uint32_t NameCount(std::uint32_t table) const noexcept
    {
        return table < names_.size() ? names_[table].count : 0u;
    }
    [[nodiscard]] std::string_view Name(std::uint32_t table, std::uint32_t row) const noexcept;

    [[nodiscard]] std::size_t DescriptionSectionCount() const noexcept { return descriptions_.size(); }
    [[nodiscard]] std::size_t DescriptionCount(std::uint32_t table) const noexcept
    {
        return table < descriptions_.size() ? descriptions_[table].size() : 0;
    }
    [[nodiscard]] std::string_view Description(std::uint32_t table, std::uint32_t itemId) const noexcept;

    [[nodiscard]] std::size_t ExtraTextCount() const noexcept { return extra_.size(); }
    [[nodiscard]] ExtraText Extra(std::size_t index) const noexcept
    {
        return index < extra_.size() ? extra_[index] : ExtraText{};
    }
    [[nodiscard]] std::size_t ConsumedBytes() const noexcept { return consumedBytes_; }

private:
    struct NameBlock
    {
        std::uint32_t count = 0;
        std::span<const std::uint8_t> bytes;
    };
    struct DescriptionEntry
    {
        std::uint32_t id = 0;
        std::string_view text;
    };

    std::vector<NameBlock> names_;
    std::vector<std::vector<DescriptionEntry>> descriptions_;
    std::vector<ExtraText> extra_;
    std::size_t consumedBytes_ = 0;
};

struct LoadedItemNames
{
    EdfDecoded edf;
    ItemNames names;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemNames>> LoadItemNames(const std::filesystem::path& path);
} // namespace synaptix::data
