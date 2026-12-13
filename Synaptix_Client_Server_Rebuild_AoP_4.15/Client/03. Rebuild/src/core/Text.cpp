#include "core/Text.h"

#include <windows.h>

#include <limits>

namespace synaptix::core
{
namespace
{
constexpr std::size_t kMaxConvertible = static_cast<std::size_t>(std::numeric_limits<int>::max());

char ToLowerChar(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}
} // namespace

std::wstring Utf8ToWide(std::string_view text)
{
    if (text.empty() || text.size() > kMaxConvertible)
    {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0)
    {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string WideToUtf8(std::wstring_view text)
{
    if (text.empty() || text.size() > kMaxConvertible)
    {
        return {};
    }
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0)
    {
        return {};
    }
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr,
                        nullptr);
    return result;
}

std::string CodePageToUtf8(std::string_view bytes, unsigned codePage)
{
    if (bytes.empty() || bytes.size() > kMaxConvertible)
    {
        return {};
    }
    const int length = MultiByteToWideChar(codePage, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (length <= 0)
    {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(codePage, 0, bytes.data(), static_cast<int>(bytes.size()), wide.data(), length);
    return WideToUtf8(wide);
}

std::string Cp1252ToUtf8(std::string_view bytes)
{
    return CodePageToUtf8(bytes, 1252);
}

std::string Cp949ToUtf8(std::string_view bytes)
{
    return CodePageToUtf8(bytes, 949);
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (ToLowerChar(a[i]) != ToLowerChar(b[i]))
        {
            return false;
        }
    }
    return true;
}

std::string ToLowerAscii(std::string_view text)
{
    std::string result(text);
    for (char& c : result)
    {
        c = ToLowerChar(c);
    }
    return result;
}
} // namespace synaptix::core
