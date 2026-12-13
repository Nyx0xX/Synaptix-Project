#include "assets/RfsArchive.h"

#include "core/Text.h"

#include <cstring>
#include <format>
#include <utility>

namespace synaptix::assets
{
bool EqualsIgnoreAsciiCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

core::Result<RfsArchive> RfsArchive::FromBytes(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 4)
    {
        return core::MakeError("RFS: file shorter than the entry count");
    }
    std::uint32_t count = 0;
    std::memcpy(&count, bytes.data(), 4);
    if (count > (bytes.size() - 4) / kRfsEntryBytes)
    {
        return core::MakeError(std::format("RFS: directory of {} entries is larger than the file ({} bytes)", count, bytes.size()));
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
        std::memcpy(&offset, bytes.data() + 4 + i * kRfsEntryBytes + kRfsNameBytes, 4);
        std::memcpy(&size, bytes.data() + 4 + i * kRfsEntryBytes + kRfsNameBytes + 4, 4);
        if (static_cast<std::uint64_t>(offset) + size > bytes.size())
        {
            return core::MakeError(std::format("RFS: entry {} range {}+{} lies outside the file ({} bytes)", i, offset, size, bytes.size()));
        }
    }
    RfsArchive archive;
    archive.bytes_ = bytes;
    archive.count_ = count;
    archive.BuildIndex();
    return archive;
}

void RfsArchive::BuildIndex()
{
    index_.clear();
    index_.reserve(count_);
    for (std::size_t i = 0; i < count_; ++i)
    {
        const RfsEntry entry = Entry(i);
        index_.try_emplace(core::ToLowerAscii(entry.name), i);
    }
}

core::Result<RfsArchive> RfsArchive::Open(const std::filesystem::path& path)
{
    core::Result<core::MappedFile> file = core::MappedFile::Open(path);
    if (!file)
    {
        return file.GetError();
    }
    core::MappedFile mapped = std::move(file).TakeValue();
    core::Result<RfsArchive> archive = FromBytes(mapped.Bytes());
    if (!archive)
    {
        return core::MakeError(path.generic_string() + ": " + archive.GetError().message);
    }
    RfsArchive result = std::move(archive).TakeValue();
    result.file_ = std::move(mapped);
    result.bytes_ = result.file_.Bytes();
    return result;
}

RfsEntry RfsArchive::Entry(std::size_t index) const noexcept
{
    if (index >= count_)
    {
        return {};
    }
    const std::uint8_t* record = bytes_.data() + 4 + index * kRfsEntryBytes;
    RfsEntry entry;
    std::size_t length = 0;
    while (length < kRfsNameBytes && record[length] >= 0x20 && record[length] <= 0x7E)
    {
        ++length;
    }
    entry.name = std::string_view(reinterpret_cast<const char*>(record), length);
    entry.nameTruncated = length < kRfsNameBytes && record[length] != 0;
    std::memcpy(&entry.offset, record + kRfsNameBytes, 4);
    std::memcpy(&entry.size, record + kRfsNameBytes + 4, 4);
    return entry;
}

std::span<const std::uint8_t> RfsArchive::Data(std::size_t index) const noexcept
{
    if (index >= count_)
    {
        return {};
    }
    const RfsEntry entry = Entry(index);
    return bytes_.subspan(entry.offset, entry.size);
}

std::optional<std::size_t> RfsArchive::Find(std::string_view name) const noexcept
{
    const auto it = index_.find(name);
    if (it == index_.end())
    {
        return std::nullopt;
    }
    return it->second;
}
} // namespace synaptix::assets
