#pragma once

#include "core/ByteReader.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <type_traits>

namespace synaptix::core
{
// Linear scratch allocator with a fixed capacity. Single-threaded by contract: one thread allocates and resets.
// Memory returned by Allocate is uninitialised and stays valid until Reset().
class FrameArena
{
public:
    explicit FrameArena(std::size_t capacityBytes);
    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t)) noexcept;

    template <class T>
    [[nodiscard]] std::span<T> AllocateArray(std::size_t count) noexcept
    {
        static_assert(std::is_trivially_destructible_v<T>, "FrameArena never runs destructors");
        std::size_t bytes = 0;
        if (count == 0 || !CheckedMul(count, sizeof(T), bytes))
        {
            return {};
        }
        void* memory = Allocate(bytes, alignof(T));
        if (memory == nullptr)
        {
            return {};
        }
        T* first = static_cast<T*>(memory);
        std::uninitialized_value_construct_n(first, count);
        return std::span<T>(first, count);
    }

    void Reset() noexcept { used_ = 0; }
    [[nodiscard]] std::size_t Used() const noexcept { return used_; }
    [[nodiscard]] std::size_t Capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t HighWaterMark() const noexcept { return highWater_; }

private:
    std::unique_ptr<std::byte[]> buffer_;
    std::size_t capacity_ = 0;
    std::size_t used_ = 0;
    std::size_t highWater_ = 0;
};
} // namespace synaptix::core
