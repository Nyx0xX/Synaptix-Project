#include "TestHarness.h"

#include "core/BuildInfo.h"

#include <string_view>

SYN_TEST(BuildInfo, ReportsX64AndCpp20)
{
    const synaptix::core::BuildInfo info = synaptix::core::GetBuildInfo();
    SYN_CHECK_EQ(info.architecture, std::string_view("x64"));
    SYN_CHECK_EQ(info.cppStandard, 20u);
}

SYN_TEST(BuildInfo, ConfigurationMatchesMacro)
{
    const synaptix::core::BuildInfo info = synaptix::core::GetBuildInfo();
    SYN_CHECK(info.configuration == "Debug" || info.configuration == "Release");
#ifdef _DEBUG
    SYN_CHECK_EQ(info.configuration, std::string_view("Debug"));
#else
    SYN_CHECK_EQ(info.configuration, std::string_view("Release"));
#endif
}

SYN_TEST(BuildInfo, FormatHasExpectedShape)
{
    const std::string text = synaptix::core::FormatBuildInfo();
    SYN_CHECK(text.starts_with("configuration="));
    SYN_CHECK(text.find(" architecture=x64 ") != std::string::npos);
}
