#pragma once

#include <string>
#include <string_view>

namespace synaptix::core
{
[[nodiscard]] std::string CodePageToUtf8(std::string_view bytes, unsigned codePage);
[[nodiscard]] std::string Cp1252ToUtf8(std::string_view bytes);
[[nodiscard]] std::string Cp949ToUtf8(std::string_view bytes);
[[nodiscard]] std::wstring Utf8ToWide(std::string_view text);
[[nodiscard]] std::string WideToUtf8(std::wstring_view text);
[[nodiscard]] bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept;
[[nodiscard]] std::string ToLowerAscii(std::string_view text);
} // namespace synaptix::core
