#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::app
{
// Unarranged character record from server-merge staging
// (native CNotArrangedAvatorManager: sub_534A50, sub_534AC0, sub_534C00 at RF_Online_415.bin.c:304987-305132).
struct UnarrangedAvatarEntry
{
    std::uint32_t serial = 0xFFFFFFFFu;
    std::uint8_t level = 1;
    std::uint8_t raceSexCode = 0; // 0/1=Bellato, 2/3=Cora, 4=Accretia
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::string name;
    std::string sourceServerName;
    std::string classCode;
    bool arranged = false;
    std::uint8_t assignedSlot = 0xFFu;
};

// Manages unarranged characters awaiting slot assignment after a server merge
// (sub_534A50 ctor, sub_534AC0 clear/dtor, sub_534C00 add & format).
class UnarrangedAvatarManager
{
public:
    void Clear() noexcept;
    void AddUnarrangedAvatar(UnarrangedAvatarEntry entry);
    [[nodiscard]] bool ArrangeAvatar(std::uint32_t serial, std::uint8_t targetSlot) noexcept;
    [[nodiscard]] bool RemoveBySerial(std::uint32_t serial) noexcept;

    [[nodiscard]] const UnarrangedAvatarEntry* FindBySerial(std::uint32_t serial) const noexcept;
    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] std::size_t PendingCount() const noexcept;
    [[nodiscard]] const std::vector<UnarrangedAvatarEntry>& Entries() const noexcept { return entries_; }

    [[nodiscard]] static const char* RaceGroupName(std::uint8_t raceSexCode) noexcept;
    [[nodiscard]] static const char* BaseClassTagName(std::string_view classCode) noexcept;

private:
    std::vector<UnarrangedAvatarEntry> entries_;
};
} // namespace synaptix::app
