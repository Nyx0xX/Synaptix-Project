#pragma once

#include "core/Assert.h"

#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace synaptix::core
{
struct Error
{
    std::string message;
};

[[nodiscard]] inline Error MakeError(std::string message)
{
    return Error{std::move(message)};
}

template <class T>
class Result
{
public:
    Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}

    explicit operator bool() const noexcept { return Ok(); }
    [[nodiscard]] bool Ok() const noexcept { return storage_.index() == 0; }

    [[nodiscard]] T& Value() & noexcept
    {
        SYN_ASSERT(Ok());
        return *std::get_if<0>(&storage_);
    }

    [[nodiscard]] const T& Value() const& noexcept
    {
        SYN_ASSERT(Ok());
        return *std::get_if<0>(&storage_);
    }

    [[nodiscard]] T TakeValue() && noexcept(std::is_nothrow_move_constructible_v<T>)
    {
        SYN_ASSERT(Ok());
        return std::move(*std::get_if<0>(&storage_));
    }

    [[nodiscard]] const Error& GetError() const noexcept
    {
        SYN_ASSERT(!Ok());
        return *std::get_if<1>(&storage_);
    }

private:
    std::variant<T, Error> storage_;
};

template <>
class Result<void>
{
public:
    Result() = default;
    Result(Error error) : error_(std::move(error)), ok_(false) {}

    explicit operator bool() const noexcept { return ok_; }
    [[nodiscard]] bool Ok() const noexcept { return ok_; }

    [[nodiscard]] const Error& GetError() const noexcept
    {
        SYN_ASSERT(!ok_);
        return error_;
    }

private:
    Error error_;
    bool ok_ = true;
};
} // namespace synaptix::core
