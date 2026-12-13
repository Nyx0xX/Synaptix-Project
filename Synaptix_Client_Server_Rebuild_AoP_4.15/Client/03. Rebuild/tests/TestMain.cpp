#include "TestHarness.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string_view>

namespace synaptix::test
{
std::vector<TestCase>& Registry()
{
    static std::vector<TestCase> registry;
    return registry;
}
} // namespace synaptix::test

namespace
{
using synaptix::test::TestCase;
using synaptix::test::TestContext;

std::string FullName(const TestCase& test)
{
    return std::string(test.suite) + "." + test.name;
}

std::filesystem::path ExecutableDirectory()
{
    wchar_t buffer[MAX_PATH * 4] = {};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer))
    {
        return std::filesystem::current_path();
    }
    return std::filesystem::path(buffer).parent_path();
}

std::optional<std::filesystem::path> AssetRootFromEnvironment()
{
    char* value = nullptr;
    size_t length = 0;
    if (_dupenv_s(&value, &length, "SYNAPTIX_ASSET_ROOT") != 0 || value == nullptr)
    {
        return std::nullopt;
    }
    std::string text(value);
    std::free(value);
    if (text.empty())
    {
        return std::nullopt;
    }
    return std::filesystem::path(text);
}
} // namespace

int main(int argc, char** argv)
{
    bool list = false;
    bool requireAssets = false;
    std::string filter;
    std::optional<std::filesystem::path> assetRoot;

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--list")
        {
            list = true;
        }
        else if (arg == "--require-assets")
        {
            requireAssets = true;
        }
        else if (arg == "--filter" && i + 1 < argc)
        {
            filter = argv[++i];
        }
        else if (arg == "--assets" && i + 1 < argc)
        {
            assetRoot = std::filesystem::path(argv[++i]);
        }
        else
        {
            std::cerr << "unknown argument: " << arg << "\n";
            return 1;
        }
    }
    if (!assetRoot.has_value())
    {
        assetRoot = AssetRootFromEnvironment();
    }

    const std::filesystem::path tempRoot = ExecutableDirectory() / "test_tmp";
    std::vector<TestCase> tests = synaptix::test::Registry();
    std::sort(tests.begin(), tests.end(),
              [](const TestCase& a, const TestCase& b)
              {
                  const int suiteOrder = std::strcmp(a.suite, b.suite);
                  return suiteOrder != 0 ? suiteOrder < 0 : std::strcmp(a.name, b.name) < 0;
              });

    if (list)
    {
        for (const TestCase& test : tests)
        {
            std::cout << FullName(test) << "\n";
        }
        return 0;
    }

    unsigned run = 0;
    unsigned passed = 0;
    unsigned failed = 0;
    unsigned skipped = 0;

    for (const TestCase& test : tests)
    {
        const std::string name = FullName(test);
        if (!filter.empty() && name.find(filter) == std::string::npos)
        {
            continue;
        }
        std::cout << "[ RUN  ] " << name << "\n";
        TestContext ctx;
        ctx.Configure(assetRoot, requireAssets, tempRoot, name);
        try
        {
            test.function(ctx);
        }
        catch (const std::exception& e)
        {
            ctx.Fail("<exception>", 0, std::string("unhandled std::exception: ") + e.what());
        }

        if (ctx.Failed())
        {
            for (const std::string& failure : ctx.Failures())
            {
                std::cout << failure << "\n";
            }
            std::cout << "[ FAIL ] " << name << "\n";
            ++run;
            ++failed;
        }
        else if (ctx.Skipped())
        {
            std::cout << "[ SKIP ] " << ctx.SkipReason() << "\n";
            ++skipped;
        }
        else
        {
            std::cout << "[  OK  ] " << name << "\n";
            ++run;
            ++passed;
        }
    }

    std::cout << "TESTS run=" << run << " passed=" << passed << " failed=" << failed << " skipped=" << skipped << "\n";
    return failed == 0 && (run + skipped) > 0 ? 0 : 1;
}
