#include "core/IniFile.h"

#include "core/File.h"
#include "core/Text.h"

#include <charconv>
#include <system_error>

namespace synaptix::core
{
namespace
{
std::string_view Trim(std::string_view text) noexcept
{
    constexpr std::string_view kWhitespace = " \t\r\n\v\f";
    const std::size_t first = text.find_first_not_of(kWhitespace);
    if (first == std::string_view::npos)
    {
        return {};
    }
    const std::size_t last = text.find_last_not_of(kWhitespace);
    return text.substr(first, last - first + 1);
}

std::string MakeKey(std::string_view section, std::string_view key)
{
    std::string combined = ToLowerAscii(section);
    combined += '\n';
    combined += ToLowerAscii(key);
    return combined;
}

std::string_view StripPlus(std::string_view text) noexcept
{
    if (text.size() > 1 && text.front() == '+')
    {
        text.remove_prefix(1);
    }
    return text;
}
} // namespace

IniFile IniFile::Parse(std::string_view text)
{
    IniFile ini;
    if (text.starts_with("\xEF\xBB\xBF"))
    {
        text.remove_prefix(3);
    }

    std::string section;
    while (!text.empty())
    {
        const std::size_t newline = text.find('\n');
        const std::string_view line = Trim(text.substr(0, newline));
        text = newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);

        if (line.empty() || line.front() == ';' || line.front() == '#')
        {
            continue;
        }
        if (line.front() == '[')
        {
            const std::size_t close = line.find(']');
            if (close != std::string_view::npos)
            {
                section = std::string(Trim(line.substr(1, close - 1)));
            }
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos)
        {
            continue;
        }
        const std::string_view key = Trim(line.substr(0, equals));
        if (key.empty())
        {
            continue;
        }
        ini.values_.try_emplace(MakeKey(section, key), std::string(Trim(line.substr(equals + 1))));
    }
    return ini;
}

Result<IniFile> IniFile::Load(const std::filesystem::path& path)
{
    Result<std::vector<std::uint8_t>> bytes = ReadFile(path, 16ull << 20);
    if (!bytes)
    {
        return bytes.GetError();
    }
    const std::vector<std::uint8_t>& data = bytes.Value();
    return Parse(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
}

std::optional<std::string_view> IniFile::Find(std::string_view section, std::string_view key) const
{
    const auto found = values_.find(MakeKey(section, key));
    if (found == values_.end())
    {
        return std::nullopt;
    }
    return std::string_view(found->second);
}

std::string IniFile::GetString(std::string_view section, std::string_view key, std::string_view fallback) const
{
    const std::optional<std::string_view> value = Find(section, key);
    return std::string(value.has_value() ? *value : fallback);
}

std::int64_t IniFile::GetInt(std::string_view section, std::string_view key, std::int64_t fallback) const
{
    const std::optional<std::string_view> value = Find(section, key);
    if (!value.has_value())
    {
        return fallback;
    }
    const std::string_view text = StripPlus(*value);
    std::int64_t parsed = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc() || end != text.data() + text.size())
    {
        return fallback;
    }
    return parsed;
}

double IniFile::GetFloat(std::string_view section, std::string_view key, double fallback) const
{
    const std::optional<std::string_view> value = Find(section, key);
    if (!value.has_value())
    {
        return fallback;
    }
    const std::string_view text = StripPlus(*value);
    double parsed = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc() || end != text.data() + text.size())
    {
        return fallback;
    }
    return parsed;
}

bool IniFile::GetBool(std::string_view section, std::string_view key, bool fallback) const
{
    const std::optional<std::string_view> value = Find(section, key);
    if (!value.has_value())
    {
        return fallback;
    }
    for (const std::string_view truthy : {"true", "1", "yes", "on"})
    {
        if (EqualsIgnoreCaseAscii(*value, truthy))
        {
            return true;
        }
    }
    for (const std::string_view falsy : {"false", "0", "no", "off"})
    {
        if (EqualsIgnoreCaseAscii(*value, falsy))
        {
            return false;
        }
    }
    return fallback;
}
} // namespace synaptix::core
