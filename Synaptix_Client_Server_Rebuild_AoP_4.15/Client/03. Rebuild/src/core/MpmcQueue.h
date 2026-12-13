#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace synaptix::core
{
// Bounded MPMC queue after Dmitry Vyukov's sequence-number ring buffer.
// Every cell carries a sequence number. For ring index i and cursor value pos (pos & mask == i):
//   sequence == pos       -> the cell is free for the producer that claims pos
//   sequence == pos + 1   -> the cell holds a value for the consumer that claims pos
//   sequence == pos + cap -> the consumer finished; the cell is free for the producer of the next lap
// A cursor is claimed with a CAS; the claimant then owns the cell exclusively and publishes it with a release
// store of the new sequence, which the other side reads with acquire. Capacity is a power of two (>= 2).
// A push or pop that finds the cell not ready reports full/empty without waiting, so TryPop can return false
// while a concurrent push that has claimed a slot has not finished publishing it yet.
#pragma warning(push)
#pragma warning(disable : 4324)
template <class T>
class MpmcQueue
{
    static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>,
                  "MpmcQueue requires nothrow-movable elements");

public:
    explicit MpmcQueue(std::size_t minimumCapacity)
    {
        std::size_t capacity = 2;
        while (capacity < minimumCapacity)
        {
            capacity <<= 1;
        }
        mask_ = capacity - 1;
        cells_ = std::make_unique<Cell[]>(capacity);
        for (std::size_t i = 0; i < capacity; ++i)
        {
            cells_[i].sequence.store(i, std::memory_order_relaxed);
        }
        enqueuePos_.store(0, std::memory_order_relaxed);
        dequeuePos_.store(0, std::memory_order_relaxed);
    }

    MpmcQueue(const MpmcQueue&) = delete;
    MpmcQueue& operator=(const MpmcQueue&) = delete;

    ~MpmcQueue()
    {
        const std::size_t end = enqueuePos_.load(std::memory_order_relaxed);
        for (std::size_t pos = dequeuePos_.load(std::memory_order_relaxed); pos != end; ++pos)
        {
            cells_[pos & mask_].Value()->~T();
        }
    }

    [[nodiscard]] std::size_t Capacity() const noexcept { return mask_ + 1; }

    bool TryPush(T&& value) noexcept
    {
        Cell* cell = nullptr;
        std::size_t pos = enqueuePos_.load(std::memory_order_relaxed);
        for (;;)
        {
            cell = &cells_[pos & mask_];
            const std::size_t sequence = cell->sequence.load(std::memory_order_acquire);
            const std::intptr_t difference = static_cast<std::intptr_t>(sequence) - static_cast<std::intptr_t>(pos);
            if (difference == 0)
            {
                if (enqueuePos_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed))
                {
                    break;
                }
            }
            else if (difference < 0)
            {
                return false;
            }
            else
            {
                pos = enqueuePos_.load(std::memory_order_relaxed);
            }
        }
        ::new (static_cast<void*>(cell->storage)) T(std::move(value));
        cell->sequence.store(pos + 1, std::memory_order_release);
        return true;
    }

    bool TryPop(T& out) noexcept
    {
        Cell* cell = nullptr;
        std::size_t pos = dequeuePos_.load(std::memory_order_relaxed);
        for (;;)
        {
            cell = &cells_[pos & mask_];
            const std::size_t sequence = cell->sequence.load(std::memory_order_acquire);
            const std::intptr_t difference =
                static_cast<std::intptr_t>(sequence) - static_cast<std::intptr_t>(pos + 1);
            if (difference == 0)
            {
                if (dequeuePos_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed))
                {
                    break;
                }
            }
            else if (difference < 0)
            {
                return false;
            }
            else
            {
                pos = dequeuePos_.load(std::memory_order_relaxed);
            }
        }
        T* value = cell->Value();
        out = std::move(*value);
        value->~T();
        cell->sequence.store(pos + mask_ + 1, std::memory_order_release);
        return true;
    }

private:
    struct alignas(64) Cell
    {
        std::atomic<std::size_t> sequence{0};
        alignas(T) unsigned char storage[sizeof(T)];

        T* Value() noexcept { return std::launder(reinterpret_cast<T*>(storage)); }
    };

    std::unique_ptr<Cell[]> cells_;
    std::size_t mask_ = 0;
    alignas(64) std::atomic<std::size_t> enqueuePos_{0};
    alignas(64) std::atomic<std::size_t> dequeuePos_{0};
};
#pragma warning(pop)
} // namespace synaptix::core
