#include "TestHarness.h"

SYN_TEST(Harness, PassingCheck)
{
    volatile int one = 1;
    SYN_CHECK(one + one == 2);
}

SYN_TEST(Harness, CheckEqOnEqualValues)
{
    SYN_CHECK_EQ(42, 42);
    SYN_CHECK_EQ(std::string("a"), std::string("a"));
}

SYN_TEST(Harness, RequiresAssets)
{
    SYN_REQUIRE_ASSETS(ctx);
    SYN_CHECK(ctx.AssetRoot().has_value());
}
