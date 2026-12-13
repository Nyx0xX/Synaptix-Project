#include "app/UnarrangedAvatarManager.h"

#include <algorithm>

namespace synaptix::app
{
// sub_534AC0 (RF_Online_415.bin.c:305006): frees all staged unarranged avatar records.
void UnarrangedAvatarManager::Clear() noexcept
{
    entries_.clear();
}

// sub_534C00 (RF_Online_415.bin.c:305040): appends an unarranged avatar record, clamping level >= 1.
void UnarrangedAvatarManager::AddUnarrangedAvatar(UnarrangedAvatarEntry entry)
{
    if (entry.level == 0u)
    {
        entry.level = 1u;
    }
    for (UnarrangedAvatarEntry& existing : entries_)
    {
        if (existing.serial == entry.serial)
        {
            existing = std::move(entry);
            return;
        }
    }
    entries_.push_back(std::move(entry));
}

bool UnarrangedAvatarManager::ArrangeAvatar(std::uint32_t serial, std::uint8_t targetSlot) noexcept
{
    for (UnarrangedAvatarEntry& entry : entries_)
    {
        if (entry.serial == serial && !entry.arranged)
        {
            entry.arranged = true;
            entry.assignedSlot = targetSlot;
            return true;
        }
    }
    return false;
}

bool UnarrangedAvatarManager::RemoveBySerial(std::uint32_t serial) noexcept
{
    const auto it = std::find_if(entries_.begin(), entries_.end(),
                                 [serial](const UnarrangedAvatarEntry& e) { return e.serial == serial; });
    if (it == entries_.end())
    {
        return false;
    }
    entries_.erase(it);
    return true;
}

const UnarrangedAvatarEntry* UnarrangedAvatarManager::FindBySerial(std::uint32_t serial) const noexcept
{
    for (const UnarrangedAvatarEntry& entry : entries_)
    {
        if (entry.serial == serial)
        {
            return &entry;
        }
    }
    return nullptr;
}

std::size_t UnarrangedAvatarManager::PendingCount() const noexcept
{
    std::size_t count = 0;
    for (const UnarrangedAvatarEntry& entry : entries_)
    {
        if (!entry.arranged)
        {
            ++count;
        }
    }
    return count;
}

const char* UnarrangedAvatarManager::RaceGroupName(std::uint8_t raceSexCode) noexcept
{
    switch (raceSexCode)
    {
    case 0u:
    case 1u:
        return "Bellato";
    case 2u:
    case 3u:
        return "Cora";
    case 4u:
        return "Accretia";
    default:
        return "Unknown";
    }
}

const char* UnarrangedAvatarManager::BaseClassTagName(std::string_view classCode) noexcept
{
    if (classCode.size() < 2u)
    {
        return "Unknown";
    }
    switch (classCode[1])
    {
    case 'W':
        return "Warrior";
    case 'R':
        return "Ranger";
    case 'F':
        return "Spiritualist";
    case 'S':
        return "Specialist";
    default:
        return "Unknown";
    }
}
} // namespace synaptix::app
