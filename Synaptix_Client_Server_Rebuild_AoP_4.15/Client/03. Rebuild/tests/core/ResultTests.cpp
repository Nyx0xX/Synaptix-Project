#include "TestHarness.h"

#include "core/Result.h"

#include <memory>
#include <string>

using synaptix::core::Error;
using synaptix::core::MakeError;
using synaptix::core::Result;

SYN_TEST(Result, ValuePath)
{
    Result<int> result(42);
    SYN_REQUIRE(result);
    SYN_CHECK(result.Ok());
    SYN_CHECK_EQ(result.Value(), 42);
    result.Value() = 7;
    const Result<int>& view = result;
    SYN_CHECK_EQ(view.Value(), 7);
}

SYN_TEST(Result, ErrorPath)
{
    Result<std::string> result(MakeError("boom"));
    SYN_CHECK(!result);
    SYN_CHECK(!result.Ok());
    SYN_CHECK_EQ(result.GetError().message, std::string("boom"));
}

SYN_TEST(Result, MoveOnlyPayload)
{
    Result<std::unique_ptr<int>> result(std::make_unique<int>(5));
    SYN_REQUIRE(result);
    SYN_CHECK_EQ(*result.Value(), 5);
    std::unique_ptr<int> taken = std::move(result).TakeValue();
    SYN_REQUIRE(taken != nullptr);
    SYN_CHECK_EQ(*taken, 5);

    Result<std::unique_ptr<int>> moved(std::make_unique<int>(9));
    Result<std::unique_ptr<int>> other(std::move(moved));
    SYN_REQUIRE(other);
    SYN_CHECK_EQ(*other.Value(), 9);
}

SYN_TEST(Result, VoidResult)
{
    const Result<void> ok;
    SYN_CHECK(ok);
    SYN_CHECK(ok.Ok());

    const Result<void> failed(MakeError("nope"));
    SYN_CHECK(!failed);
    SYN_CHECK_EQ(failed.GetError().message, std::string("nope"));
}
