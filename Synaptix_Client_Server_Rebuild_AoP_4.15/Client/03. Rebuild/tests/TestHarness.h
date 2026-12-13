#pragma once

#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace synaptix::test
{
class TestContext
{
public:
    [[nodiscard]] std::optional<std::filesystem::path> AssetRoot() const { return assetRoot_; }
    [[nodiscard]] bool RequireAssets() const { return requireAssets_; }
    [[nodiscard]] bool Failed() const { return !failures_.empty(); }
    [[nodiscard]] bool Skipped() const { return skipped_; }
    [[nodiscard]] const std::vector<std::string>& Failures() const { return failures_; }
    [[nodiscard]] const std::string& SkipReason() const { return skipReason_; }

    void Configure(std::optional<std::filesystem::path> assetRoot, bool requireAssets,
                   std::filesystem::path tempRoot = {}, std::string testName = {})
    {
        assetRoot_ = std::move(assetRoot);
        requireAssets_ = requireAssets;
        tempRoot_ = std::move(tempRoot);
        testName_ = std::move(testName);
        tempDir_.clear();
        failures_.clear();
        skipped_ = false;
        skipReason_.clear();
    }

    [[nodiscard]] std::filesystem::path TempDir()
    {
        if (tempDir_.empty())
        {
            tempDir_ = tempRoot_ / testName_;
            std::error_code error;
            std::filesystem::remove_all(tempDir_, error);
            std::filesystem::create_directories(tempDir_, error);
        }
        return tempDir_;
    }

    void Fail(const char* file, int line, const std::string& message)
    {
        failures_.push_back(std::string(file) + "(" + std::to_string(line) + "): " + message);
    }

    void Note(const std::string& text) { std::cout << "[ NOTE ] " << text << std::endl; }

    void Skip(std::string reason)
    {
        skipped_ = true;
        skipReason_ = std::move(reason);
    }

private:
    std::optional<std::filesystem::path> assetRoot_;
    bool requireAssets_ = false;
    std::filesystem::path tempRoot_;
    std::string testName_;
    std::filesystem::path tempDir_;
    std::vector<std::string> failures_;
    bool skipped_ = false;
    std::string skipReason_;
};

using TestFunction = void (*)(TestContext&);

struct TestCase
{
    const char* suite;
    const char* name;
    TestFunction function;
};

std::vector<TestCase>& Registry();

struct Registrar
{
    Registrar(const char* suite, const char* name, TestFunction function)
    {
        Registry().push_back(TestCase{suite, name, function});
    }
};

template <typename T>
std::string Stringify(const T& value)
{
    if constexpr (requires(std::ostream& stream, const T& v) { stream << v; })
    {
        std::ostringstream stream;
        stream << value;
        return stream.str();
    }
    else
    {
        return "<unprintable>";
    }
}
} // namespace synaptix::test

#define SYN_TEST(Suite, Name)                                                                                          \
    static void SynTest_##Suite##_##Name(::synaptix::test::TestContext& ctx);                                          \
    static const ::synaptix::test::Registrar SynRegistrar_##Suite##_##Name(#Suite, #Name, &SynTest_##Suite##_##Name);  \
    static void SynTest_##Suite##_##Name([[maybe_unused]] ::synaptix::test::TestContext& ctx)

#define SYN_CHECK(expr)                                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            ctx.Fail(__FILE__, __LINE__, "CHECK failed: " #expr);                                                      \
        }                                                                                                              \
    } while (false)

#define SYN_REQUIRE(expr)                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            ctx.Fail(__FILE__, __LINE__, "REQUIRE failed: " #expr);                                                    \
            return;                                                                                                    \
        }                                                                                                              \
    } while (false)

#define SYN_CHECK_EQ(a, b)                                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        const auto& synLhs = (a);                                                                                      \
        const auto& synRhs = (b);                                                                                      \
        if (!(synLhs == synRhs))                                                                                       \
        {                                                                                                              \
            ctx.Fail(__FILE__, __LINE__,                                                                               \
                     "CHECK failed: " #a " == " #b " (" + ::synaptix::test::Stringify(synLhs) + " vs " +               \
                         ::synaptix::test::Stringify(synRhs) + ")");                                                   \
        }                                                                                                              \
    } while (false)

#define SYN_SKIP(reason)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ctx.Skip(reason);                                                                                              \
        return;                                                                                                        \
    } while (false)

#define SYN_REQUIRE_ASSETS(ctx_)                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(ctx_).AssetRoot().has_value())                                                                           \
        {                                                                                                              \
            if ((ctx_).RequireAssets())                                                                                \
            {                                                                                                          \
                (ctx_).Fail(__FILE__, __LINE__, "REQUIRE_ASSETS failed: no asset root given");                         \
                return;                                                                                                \
            }                                                                                                          \
            (ctx_).Skip("no asset root (--assets or SYNAPTIX_ASSET_ROOT)");                                            \
            return;                                                                                                    \
        }                                                                                                              \
    } while (false)
