#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>

namespace synaptix::core
{
static_assert(std::endian::native == std::endian::little, "ByteReader assumes a little-endian host");

[[nodiscard]] inline bool CheckedMul(std::size_t a, std::size_t b, std::size_t& out) noexcept
{
    if (a != 0 && b > std::numeric_limits<std::size_t>::max() / a)
    {
        return false;
    }
    out = a * b;
    return true;
}

[[nodiscard]] inline bool CheckedAdd(std::size_t a, std::size_t b, std::size_t& out) noexcept
{
    if (b > std::numeric_limits<std::size_t>::max() - a)
    {
        return false;
    }
    out = a + b;
    return true;
}

class ByteReader
{
public:
    ByteReader() = default;
    explicit ByteReader(std::span<const std::uint8_t> data) noexcept : data_(data) {}

    [[nodiscard]] std::size_t Size() const noexcept { return data_.size(); }
    [[nodiscard]] std::size_t Position() const noexcept { return position_; }
    [[nodiscard]] std::size_t Remaining() const noexcept { return data_.size() - position_; }
    [[nodiscard]] bool Failed() const noexcept { return failed_; }

    bool Seek(std::size_t absolute) noexcept
    {
        if (failed_ || absolute > data_.size())
        {
            failed_ = true;
            return false;
        }
        position_ = absolute;
        return true;
    }

    bool Skip(std::size_t count) noexcept
    {
        if (failed_ || count > Remaining())
        {
            failed_ = true;
            return false;
        }
        position_ += count;
        return true;
    }

    template <class T>
    bool Read(T& out) noexcept
    {
        static_assert(std::is_trivially_copyable_v<T>, "ByteReader::Read requires a trivially copyable type");
        if (failed_ || sizeof(T) > Remaining())
        {
            failed_ = true;
            std::memset(static_cast<void*>(&out), 0, sizeof(T));
            return false;
        }
        std::memcpy(static_cast<void*>(&out), data_.data() + position_, sizeof(T));
        position_ += sizeof(T);
        return true;
    }

    template <class T>
    [[nodiscard]] T ReadOr(T fallback = {}) noexcept
    {
        T value{};
        if (!Read(value))
        {
            return fallback;
        }
        return value;
    }

    [[nodiscard]] std::span<const std::uint8_t> ReadBytes(std::size_t count) noexcept
    {
        if (failed_ || count > Remaining())
        {
            failed_ = true;
            return {};
        }
        const std::span<const std::uint8_t> result = data_.subspan(position_, count);
        position_ += count;
        return result;
    }

    [[nodiscard]] std::string_view ReadFixedString(std::size_t fieldSize) noexcept
    {
        const std::span<const std::uint8_t> field = ReadBytes(fieldSize);
        if (field.empty())
        {
            return {};
        }
        const void* terminator = std::memchr(field.data(), 0, field.size());
        const std::size_t length =
            terminator != nullptr ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(terminator) - field.data())
                                  : field.size();
        return std::string_view(reinterpret_cast<const char*>(field.data()), length);
    }

    [[nodiscard]] std::span<const std::uint8_t> ReadArrayBytes(std::size_t count, std::size_t stride) noexcept
    {
        std::size_t total = 0;
        if (!CheckedMul(count, stride, total))
        {
            failed_ = true;
            return {};
        }
        return ReadBytes(total);
    }

private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
    bool failed_ = false;
};
} // namespace synaptix::core
