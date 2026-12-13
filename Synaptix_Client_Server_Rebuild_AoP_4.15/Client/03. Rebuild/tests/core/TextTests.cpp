#include "TestHarness.h"

#include "core/Text.h"

#include <string>
#include <string_view>

using namespace synaptix::core;

SYN_TEST(Text, Cp1252Conversion)
{
    SYN_CHECK_EQ(Cp1252ToUtf8(std::string_view("\x80", 1)), std::string("\xE2\x82\xAC"));
    SYN_CHECK_EQ(Cp1252ToUtf8(std::string_view("\xE9", 1)), std::string("\xC3\xA9"));
    SYN_CHECK_EQ(Cp1252ToUtf8("plain ASCII 123"), std::string("plain ASCII 123"));
    SYN_CHECK(Cp1252ToUtf8("").empty());
}

SYN_TEST(Text, Cp949Conversion)
{
    SYN_CHECK_EQ(Cp949ToUtf8("abc"), std::string("abc"));
    SYN_CHECK_EQ(Cp949ToUtf8("\xB0\xA1"), std::string("\xEA\xB0\x80"));
}

SYN_TEST(Text, Utf8WideRoundTrip)
{
    const std::string original = "Aé€\xF0\x9F\x98\x80z";
    const std::wstring wide = Utf8ToWide(original);
    SYN_CHECK_EQ(wide.size(), std::size_t(6));
    SYN_CHECK_EQ(WideToUtf8(wide), original);
    SYN_CHECK(Utf8ToWide("").empty());
    SYN_CHECK(WideToUtf8(L"").empty());
}

SYN_TEST(Text, InvalidInputDoesNotCrash)
{
    const std::wstring wide = Utf8ToWide(std::string_view("ab\xFF\xFE" "cd", 6));
    SYN_CHECK(wide.size() >= 4);
    SYN_CHECK(wide.front() == L'a');
    const std::string back = WideToUtf8(std::wstring(1, wchar_t(0xD800)));
    SYN_CHECK(back.size() <= 4);
    const std::string converted = CodePageToUtf8("abc", 99999);
    SYN_CHECK(converted.empty() || converted == "abc");
}

SYN_TEST(Text, CaseHelpers)
{
    SYN_CHECK(EqualsIgnoreCaseAscii("ScreenXSize", "screenxsize"));
    SYN_CHECK(!EqualsIgnoreCaseAscii("abc", "abd"));
    SYN_CHECK(!EqualsIgnoreCaseAscii("abc", "abcd"));
    SYN_CHECK(EqualsIgnoreCaseAscii("", ""));
    SYN_CHECK_EQ(ToLowerAscii("MiXed 123 \xC9"), std::string("mixed 123 \xC9"));
}
