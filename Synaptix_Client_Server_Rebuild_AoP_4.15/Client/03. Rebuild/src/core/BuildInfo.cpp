#include "core/BuildInfo.h"

static_assert(sizeof(void*) == 8, "Synaptix is 64-bit only");

namespace synaptix::core
{
BuildInfo GetBuildInfo() noexcept
{
#ifdef _DEBUG
    constexpr std::string_view configuration = "Debug";
#else
    constexpr std::string_view configuration = "Release";
#endif
    return BuildInfo{configuration, "x64", static_cast<unsigned>(_MSC_FULL_VER), 20};
}

std::string FormatBuildInfo()
{
    const BuildInfo info = GetBuildInfo();
    std::string text = "configuration=";
    text += info.configuration;
    text += " architecture=";
    text += info.architecture;
    text += " compiler=MSVC-" + std::to_string(info.compilerVersion);
    text += " standard=C++" + std::to_string(info.cppStandard);
    return text;
}
} // namespace synaptix::core
