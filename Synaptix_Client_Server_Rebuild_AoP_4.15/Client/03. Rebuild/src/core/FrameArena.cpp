#include "core/FrameArena.h"

namespace synaptix::core
{
FrameArena::FrameArena(std::size_t capacityBytes)
{
    if (capacityBytes == 0)
    {
        return;
    }
    buffer_.reset(new (std::nothrow) std::byte[capacityBytes]);
    capacity_ = buffer_ != nullptr ? capacityBytes : 0;
}

void* FrameArena::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    if (buffer_ == nullptr || alignment == 0 || (alignment & (alignment - 1)) != 0)
    {
        return nullptr;
    }
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(buffer_.get());
    std::size_t unaligned = 0;
    if (!CheckedAdd(static_cast<std::size_t>(base), used_, unaligned))
    {
        return nullptr;
    }
    std::size_t padded = 0;
    if (!CheckedAdd(unaligned, alignment - 1, padded))
    {
        return nullptr;
    }
    const std::size_t aligned = padded & ~(alignment - 1);
    const std::size_t offset = aligned - static_cast<std::size_t>(base);
    if (offset > capacity_ || size > capacity_ - offset)
    {
        return nullptr;
    }
    used_ = offset + size;
    if (used_ > highWater_)
    {
        highWater_ = used_;
    }
    return buffer_.get() + offset;
}
} // namespace synaptix::core
