#include "data/tables/RaceClassAndChatCommands.h"

#include "core/File.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <unordered_map>

namespace synaptix::data
{
namespace
{
// Fallback en-ph strings verified 1:1 against live DataTable/en-ph/NDLanguage.edf.
constexpr std::array<std::string_view, 9> kMasteryCategoryFallbacks = {
    "Close range skill",        // 0x346
    "Long range skill",         // 0x347
    "Race special skill",       // 0x348
    "Force skill",              // 0x349
    "Shield skill",             // 0x34A
    "Defense skill",            // 0x34B
    "Weapon/Shield Production", // 0x34C
    "Armor Production",         // 0x34D
    "Ammo Production",          // 0x34E
};

constexpr std::array<std::string_view, 3> kSkillGroupFallbacks = {
    "Close Range", // 0x7DF
    "Ranged",      // 0x363
    "Class",       // 0x7BD
};

constexpr std::array<std::string_view, 5> kForceGroupFallbacks = {
    "Dark/Holy.", // 0x7E0
    "Fire",       // 0x041
    "Aqua",       // 0x042
    "Earth.",     // 0x7E1
    "Air.",       // 0x7E2
};

constexpr std::array<std::string_view, 4> kClassTierFallbacks = {
    "Low level",  // 0x78C
    "Mid Level",  // 0x78D
    "High level", // 0x78E
    "Master",     // 0x3D9
};

constexpr std::string_view kClassTierFormatFallback = "%s %s skill"; // 0x7E3

std::string_view ResolveLocale(const StringTable* localeStrings, std::int32_t id, std::string_view fallback) noexcept
{
    if (localeStrings != nullptr && id >= 0)
    {
        return LookupLocaleString(*localeStrings, id, fallback);
    }
    return fallback;
}

// Safely substitutes up to two "%s" placeholders in an NDLanguage format string (e.g. "%s %s skill")
// without invoking varargs sprintf on untrusted external data.
std::string FormatTwoStringTokens(std::string_view fmt, std::string_view first, std::string_view second)
{
    std::string out;
    out.reserve(fmt.size() + first.size() + second.size());
    std::size_t replaced = 0;
    for (std::size_t i = 0; i < fmt.size(); ++i)
    {
        if (fmt[i] == '%' && i + 1 < fmt.size())
        {
            if (fmt[i + 1] == 's' && replaced < 2)
            {
                out.append(replaced == 0 ? first : second);
                ++replaced;
                ++i;
                continue;
            }
            if (fmt[i + 1] == '%')
            {
                out.push_back('%');
                ++i;
                continue;
            }
        }
        out.push_back(fmt[i]);
    }
    return out;
}

std::string ToAsciiUpper(std::string_view text)
{
    std::string result(text);
    for (char& ch : result)
    {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return result;
}

std::string_view TrimAsciiWhitespace(std::string_view text) noexcept
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' ||
                             text.front() == '\n'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
    {
        text.remove_suffix(1);
    }
    return text;
}

// Strips trailing ';' comments outside double quotes and unwraps matching outer double quotes,
// replicating Win32 GetPrivateProfileStringA / GetPrivateProfileIntA parsing on ChatCommand.ini.
std::string_view ParseIniValue(std::string_view rawValue) noexcept
{
    rawValue = TrimAsciiWhitespace(rawValue);
    bool inQuotes = false;
    std::size_t cutPos = rawValue.size();
    for (std::size_t i = 0; i < rawValue.size(); ++i)
    {
        const char ch = rawValue[i];
        if (ch == '"')
        {
            inQuotes = !inQuotes;
        }
        else if (ch == ';' && !inQuotes)
        {
            cutPos = i;
            break;
        }
    }
    std::string_view value = TrimAsciiWhitespace(rawValue.substr(0, cutPos));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
    {
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

using IniSectionMap = std::unordered_map<std::string, std::unordered_map<std::string, std::string>>;

IniSectionMap ParseIniSections(std::string_view text)
{
    IniSectionMap sections;
    std::string currentSection;

    std::size_t pos = 0;
    while (pos < text.size())
    {
        const std::size_t lineEnd = text.find('\n', pos);
        const std::size_t len = (lineEnd == std::string_view::npos) ? (text.size() - pos) : (lineEnd - pos);
        std::string_view line = TrimAsciiWhitespace(text.substr(pos, len));
        pos = (lineEnd == std::string_view::npos) ? text.size() : (lineEnd + 1);

        // Skip UTF-8 BOM on line 1 if present.
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
        {
            line = TrimAsciiWhitespace(line.substr(3));
        }

        if (line.empty() || line.front() == ';')
        {
            continue;
        }

        if (line.front() == '[')
        {
            const std::size_t closeBracket = line.find(']');
            if (closeBracket != std::string_view::npos && closeBracket > 1)
            {
                currentSection = ToAsciiUpper(TrimAsciiWhitespace(line.substr(1, closeBracket - 1)));
            }
            continue;
        }

        if (currentSection.empty())
        {
            continue;
        }

        const std::size_t eqPos = line.find('=');
        if (eqPos == std::string_view::npos)
        {
            continue;
        }

        const std::string key = ToAsciiUpper(TrimAsciiWhitespace(line.substr(0, eqPos)));
        if (key.empty())
        {
            continue;
        }

        const std::string_view val = ParseIniValue(line.substr(eqPos + 1));
        sections[currentSection][key] = std::string(val);
    }

    return sections;
}

std::optional<std::string_view> FindIniString(const IniSectionMap& sections, std::string_view section,
                                              std::string_view key)
{
    const auto secIt = sections.find(ToAsciiUpper(section));
    if (secIt == sections.end())
    {
        return std::nullopt;
    }
    const auto keyIt = secIt->second.find(ToAsciiUpper(key));
    if (keyIt == secIt->second.end())
    {
        return std::nullopt;
    }
    return std::string_view(keyIt->second);
}

std::int32_t FindIniInt(const IniSectionMap& sections, std::string_view section, std::string_view key,
                        std::int32_t defaultValue)
{
    const std::optional<std::string_view> found = FindIniString(sections, section, key);
    if (!found.has_value() || found->empty())
    {
        return defaultValue;
    }
    std::int32_t parsed = defaultValue;
    const char* begin = found->data();
    const char* end = begin + found->size();
    const auto [ptr, ec] = std::from_chars(begin, end, parsed);
    if (ec != std::errc{})
    {
        return defaultValue;
    }
    return parsed;
}
} // namespace

// ============================================================================
// 1. Localized Race / Mastery / Skill / Force Class-Tier Name Resolver (sub_5C37E0)
// ============================================================================
std::int32_t MasteryCategoryLocaleId(std::uint8_t masteryIndex) noexcept
{
    if (masteryIndex <= 8u)
    {
        return 0x0346 + static_cast<std::int32_t>(masteryIndex);
    }
    return -1;
}

std::int32_t SkillClassGroupLocaleId(std::uint8_t skillGroup) noexcept
{
    switch (skillGroup)
    {
    case 0:
        return 0x07DF; // Close Range
    case 1:
        return 0x0363; // Ranged
    case 2:
        return 0x07BD; // Class
    default:
        return -1;
    }
}

std::int32_t ForceClassGroupLocaleId(std::uint8_t mappedForceGroup) noexcept
{
    switch (mappedForceGroup)
    {
    case 0:
        return 0x07E0; // Dark/Holy.
    case 1:
        return 0x0041; // Fire
    case 2:
        return 0x0042; // Aqua
    case 3:
        return 0x07E1; // Earth.
    case 4:
        return 0x07E2; // Air.
    default:
        return -1;
    }
}

std::int32_t ClassTierLocaleId(std::uint8_t tierIndex) noexcept
{
    switch (tierIndex)
    {
    case 0:
        return 0x078C; // Low level
    case 1:
        return 0x078D; // Mid Level
    case 2:
        return 0x078E; // High level
    case 3:
        return 0x03D9; // Master
    default:
        return -1;
    }
}

std::optional<std::string> GetRaceClassName(std::uint8_t category, std::uint8_t index, std::uint8_t avatarRace,
                                            const StringTable* localeStrings)
{
    // Native sub_5C37E0 (.c:374320-374355): category == 0 -> mastery category switch (0..8)
    if (category == 0u)
    {
        if (index >= kMasteryCategoryFallbacks.size())
        {
            return std::nullopt;
        }
        const std::int32_t localeId = MasteryCategoryLocaleId(index);
        return std::string(ResolveLocale(localeStrings, localeId, kMasteryCategoryFallbacks[index]));
    }

    std::uint8_t group = static_cast<std::uint8_t>(index / 4u);
    const std::uint8_t tier = static_cast<std::uint8_t>(index & 3u);
    const std::string_view tierName =
        ResolveLocale(localeStrings, ClassTierLocaleId(tier), kClassTierFallbacks[tier]);
    const std::string_view fmt = ResolveLocale(localeStrings, kLocaleIdClassTierFormat, kClassTierFormatFallback);

    // Native sub_5C37E0 (.c:374304-374310): category == 1 -> Skill group (0..2) x tier (0..3)
    if (category == 1u)
    {
        if (group >= kSkillGroupFallbacks.size())
        {
            return std::nullopt;
        }
        const std::string_view groupName =
            ResolveLocale(localeStrings, SkillClassGroupLocaleId(group), kSkillGroupFallbacks[group]);
        return FormatTwoStringTokens(fmt, groupName, tierName);
    }

    // Native sub_5C37E0 (.c:374285-374317): category == 2 -> Force group filtered by avatar race (sub_415160)
    if (category == 2u)
    {
        if (avatarRace == 0u) // Bellato: Dark (group 0) invalid; Holy..Air (1..5) shift down by 1 -> 0..4
        {
            if (group == 0u)
            {
                return std::nullopt;
            }
            --group;
        }
        else if (avatarRace == 1u) // Cora: Holy (group 1) invalid; Dark (0) stays 0, Fire..Air (2..5) -> 1..4
        {
            if (group == 1u)
            {
                return std::nullopt;
            }
            if (group != 0u)
            {
                --group;
            }
        }
        else // Accretia (race 2) or invalid race cannot use Force classes
        {
            return std::nullopt;
        }

        if (group >= kForceGroupFallbacks.size())
        {
            return std::nullopt;
        }

        const std::string_view groupName =
            ResolveLocale(localeStrings, ForceClassGroupLocaleId(group), kForceGroupFallbacks[group]);
        return FormatTwoStringTokens(fmt, groupName, tierName);
    }

    return std::nullopt;
}

std::optional<std::string> GetAvatarClassName(std::uint8_t category, std::uint8_t index, std::uint8_t avatarRaceSex,
                                              const StringTable* localeStrings)
{
    // Native sub_415160 (.c:142937): return this[16448] / 2 == race;
    return GetRaceClassName(category, index, static_cast<std::uint8_t>(avatarRaceSex / 2u), localeStrings);
}

// ============================================================================
// 2. ChatCommand.ini Localized Slash Command Loader (sub_4388D0)
// ============================================================================
bool ChatCommandTable::RegisterAlias(ChatActionType actionType, std::uint32_t commandId, std::string_view alias)
{
    auto& map = (actionType == ChatActionType::Chat) ? chatAliasMap_ : gestureAliasMap_;
    std::string key(alias);
    if (map.find(key) != map.end())
    {
        return false;
    }
    map.emplace(key, commandId);
    entries_.push_back(ChatCommandEntry{actionType, commandId, std::move(key)});
    return true;
}

std::size_t ChatCommandTable::RegisterGestureCommands(std::span<const std::string_view> gestureNames)
{
    // Native sub_4388D0 (.c:162202-162214): sprintf_s(buf, 0x100, "/%s", name); sub_437820(1, k, buf);
    std::size_t added = 0;
    for (std::size_t i = 0; i < gestureNames.size(); ++i)
    {
        if (gestureNames[i].empty())
        {
            continue;
        }
        std::string slashAlias;
        slashAlias.reserve(gestureNames[i].size() + 1);
        slashAlias.push_back('/');
        slashAlias.append(gestureNames[i]);
        if (RegisterAlias(ChatActionType::Gesture, static_cast<std::uint32_t>(i), slashAlias))
        {
            ++added;
        }
    }
    return added;
}

core::Result<ChatCommandTable> ChatCommandTable::ParseIni(std::string_view iniText)
{
    const IniSectionMap sections = ParseIniSections(iniText);

    ChatCommandTable table;
    const std::int32_t maxAction = FindIniInt(sections, "INFO", "MAX_ACTION_TYPE", 2);
    table.maxActionType_ = (maxAction > 0) ? static_cast<std::uint32_t>(maxAction) : 1u;

    // Native sub_4388D0 (.c:162169-162192): loads [ACTION_TYPE1] (k = 0; v18 = 1) chat commands;
    // gesture commands (k = 1) are loaded separately from DataTable via RegisterGestureCommands.
    const std::string actionSection = "ACTION_TYPE1";
    const std::int32_t maxCommand = FindIniInt(sections, actionSection, "MAX_COMMAND", -1);
    if (maxCommand < 0)
    {
        return core::MakeError("Wrong Chat Command: missing [ACTION_TYPE1] MAX_COMMAND");
    }
    table.maxChatCommand_ = static_cast<std::uint32_t>(maxCommand);

    for (std::int32_t i = 0; i < maxCommand; ++i)
    {
        const std::uint32_t commandId = static_cast<std::uint32_t>(i + 1);
        const std::string cmdSection = std::format("{}_COMMAND{}", actionSection, commandId);
        const std::int32_t maxPart = FindIniInt(sections, cmdSection, "MAX_COMMAND_PART", 0);
        for (std::int32_t j = 0; j < maxPart; ++j)
        {
            const std::string partKey = std::format("COMMAND_PART{}", j + 1);
            const std::optional<std::string_view> partVal = FindIniString(sections, cmdSection, partKey);
            if (!partVal.has_value() || partVal->empty() || *partVal == "NULL")
            {
                continue;
            }
            (void)table.RegisterAlias(ChatActionType::Chat, commandId, *partVal);
        }
    }

    // Native sub_4388D0 (.c:162194-162201): register default empty-prefix Normal chat (actionType=0, cmdId=0)
    (void)table.RegisterAlias(ChatActionType::Chat, static_cast<std::uint32_t>(ChatCommandId::Normal), "");

    return table;
}

core::Result<ChatCommandTable> ChatCommandTable::LoadFromFile(const std::filesystem::path& path)
{
    core::Result<std::vector<std::uint8_t>> bytes = core::ReadFile(path);
    if (!bytes)
    {
        return bytes.GetError();
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.Value().data()), bytes.Value().size());
    return ParseIni(text);
}

std::optional<std::uint32_t> ChatCommandTable::FindCommandId(ChatActionType actionType, std::string_view alias) const
{
    const auto& map = (actionType == ChatActionType::Chat) ? chatAliasMap_ : gestureAliasMap_;
    const auto it = map.find(std::string(alias));
    if (it == map.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<ChatCommandMatch> ChatCommandTable::MatchInputLine(std::string_view inputLine) const
{
    if (inputLine.empty())
    {
        return std::nullopt;
    }

    const ChatCommandEntry* bestEntry = nullptr;
    for (const ChatCommandEntry& entry : entries_)
    {
        if (entry.alias.empty())
        {
            continue;
        }
        if (inputLine.size() < entry.alias.size() || !inputLine.starts_with(entry.alias))
        {
            continue;
        }
        // Multi-character commands (e.g. "/party", "$notice", "/bow") require whitespace or end-of-line
        // boundary; single-character symbol prefixes ("/", "'") match immediately before target/message.
        if (entry.alias.size() > 1 && inputLine.size() > entry.alias.size())
        {
            const char next = inputLine[entry.alias.size()];
            if (next != ' ' && next != '\t')
            {
                continue;
            }
        }
        if (bestEntry == nullptr || entry.alias.size() > bestEntry->alias.size())
        {
            bestEntry = &entry;
        }
    }

    if (bestEntry != nullptr)
    {
        std::string_view remainder = inputLine.substr(bestEntry->alias.size());
        if (bestEntry->alias.size() > 1)
        {
            while (!remainder.empty() && (remainder.front() == ' ' || remainder.front() == '\t'))
            {
                remainder.remove_prefix(1);
            }
        }
        return ChatCommandMatch{bestEntry->actionType, bestEntry->commandId, bestEntry->alias, remainder};
    }

    if (chatAliasMap_.find("") != chatAliasMap_.end())
    {
        return ChatCommandMatch{ChatActionType::Chat, static_cast<std::uint32_t>(ChatCommandId::Normal), "", inputLine};
    }
    return std::nullopt;
}

std::vector<std::string_view> ChatCommandTable::AliasesFor(ChatActionType actionType, std::uint32_t commandId) const
{
    std::vector<std::string_view> result;
    for (const ChatCommandEntry& entry : entries_)
    {
        if (entry.actionType == actionType && entry.commandId == commandId)
        {
            result.emplace_back(entry.alias);
        }
    }
    return result;
}
} // namespace synaptix::data
