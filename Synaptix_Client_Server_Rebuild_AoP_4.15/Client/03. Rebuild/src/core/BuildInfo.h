#pragma once

#include <string>
#include <string_view>

namespace synaptix::core
{
struct BuildInfo
{
    std::string_view configuration;
    std::string_view architecture;
    unsigned compilerVersion;
    unsigned cppStandard;
};

[[nodiscard]] BuildInfo GetBuildInfo() noexcept;
[[nodiscard]] std::string FormatBuildInfo();
} // namespace synaptix::core
