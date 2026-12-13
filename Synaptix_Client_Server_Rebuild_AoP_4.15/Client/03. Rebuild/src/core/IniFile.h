#pragma once

#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace synaptix::core
{
class IniFile
{
public:
    [[nodiscard]] static IniFile Parse(std::string_view text);
    [[nodiscard]] static Result<IniFile> Load(const std::filesystem::path& path);

    [[nodiscard]] std::optional<std::string_view> Find(std::string_view section, std::string_view key) const;
    [[nodiscard]] std::string GetString(std::string_view section, std::string_view key,
                                        std::string_view fallback) const;
    [[nodiscard]] std::int64_t GetInt(std::string_view section, std::string_view key, std::int64_t fallback) const;
    [[nodiscard]] double GetFloat(std::string_view section, std::string_view key, double fallback) const;
    [[nodiscard]] bool GetBool(std::string_view section, std::string_view key, bool fallback) const;

private:
    std::unordered_map<std::string, std::string> values_;
};
} // namespace synaptix::core
