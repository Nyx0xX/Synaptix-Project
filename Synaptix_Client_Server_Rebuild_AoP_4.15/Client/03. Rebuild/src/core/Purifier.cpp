#include "core/Purifier.h"

#include "core/File.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace synaptix::core
{
namespace
{
std::string_view TrimAscii(std::string_view s) noexcept
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    {
        s.remove_suffix(1);
    }
    return s;
}

std::string FoldLowerAscii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (const char ch : s)
    {
        const unsigned char uc = static_cast<unsigned char>(ch);
        out.push_back((uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc - 'A' + 'a') : ch);
    }
    return out;
}

std::vector<std::string_view> SplitLines(std::string_view text)
{
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos <= text.size())
    {
        const std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos)
        {
            lines.push_back(TrimAscii(text.substr(pos)));
            break;
        }
        lines.push_back(TrimAscii(text.substr(pos, nl - pos)));
        pos = nl + 1;
    }
    return lines;
}

std::string_view NextDirectiveValue(const std::vector<std::string_view>& lines, std::size_t& idx) noexcept
{
    while (idx + 1 < lines.size())
    {
        ++idx;
        const std::string_view candidate = lines[idx];
        if (!candidate.empty() && candidate.front() != ';')
        {
            return candidate;
        }
    }
    return {};
}
} // namespace

// Exact directive parser matching RF_Online_415 sub_789FC0 (.c:577654-577726).
PurifierConfig Purifier::ParseConfigText(std::string_view text)
{
    PurifierConfig cfg;
    const std::vector<std::string_view> lines = SplitLines(text);
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        const std::string_view line = lines[i];
        if (line.empty())
        {
            continue;
        }
        if (line == "#Dictionary")
        {
            cfg.dictionaryPath = std::string(NextDirectiveValue(lines, i));
        }
        else if (line == "#IgnoringLetter")
        {
            const std::string_view raw = NextDirectiveValue(lines, i);
            // sub_789FC0 (.c:577708): sprintf(Buffer, " %s", raw)
            cfg.ignoringLetters = " ";
            cfg.ignoringLetters.append(raw);
        }
        else if (line == "#PurifiedLetter")
        {
            const std::string_view raw = NextDirectiveValue(lines, i);
            cfg.purifiedLetter = raw.empty() ? "*" : std::string(raw);
        }
        else if (line == "#PurifyLevel")
        {
            const std::string val(NextDirectiveValue(lines, i));
            char* endPtr = nullptr;
            const long parsed = std::strtol(val.c_str(), &endPtr, 10);
            if (endPtr != val.c_str())
            {
                cfg.purifyLevel = static_cast<std::int32_t>(parsed);
            }
        }
        else if (line == "#InvalidName")
        {
            cfg.invalidNamePath = std::string(NextDirectiveValue(lines, i));
        }
    }
    return cfg;
}

Result<PurifierConfig> Purifier::LoadConfigFile(const std::filesystem::path& path)
{
    Result<std::vector<std::uint8_t>> bytes = ReadFile(path);
    if (!bytes)
    {
        return bytes.GetError();
    }
    const std::vector<std::uint8_t>& raw = bytes.Value();
    return ParseConfigText(std::string_view(reinterpret_cast<const char*>(raw.data()), raw.size()));
}

void Purifier::ApplyConfig(PurifierConfig config)
{
    config_ = std::move(config);
    if (config_.ignoringLetters.find(' ') == std::string::npos)
    {
        config_.ignoringLetters.insert(config_.ignoringLetters.begin(), ' ');
    }
    if (config_.purifiedLetter.empty())
    {
        config_.purifiedLetter = "*";
    }
}

bool Purifier::IsIgnoredChar(unsigned char c) const noexcept
{
    return config_.ignoringLetters.find(static_cast<char>(c)) != std::string::npos;
}

void Purifier::AddBannedWord(std::string_view word)
{
    const std::string_view trimmed = TrimAscii(word);
    if (trimmed.empty())
    {
        return;
    }
    std::string folded;
    folded.reserve(trimmed.size());
    for (const char ch : trimmed)
    {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (IsIgnoredChar(uc))
        {
            continue;
        }
        folded.push_back((uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc - 'A' + 'a') : ch);
    }
    if (!folded.empty())
    {
        dictionary_.push_back(NormalizedWord{std::move(folded)});
    }
}

void Purifier::LoadDictionaryText(std::string_view text)
{
    for (const std::string_view line : SplitLines(text))
    {
        if (!line.empty() && line.front() != '#' && line.front() != ';')
        {
            AddBannedWord(line);
        }
    }
}

Result<void> Purifier::LoadDictionaryFile(const std::filesystem::path& path)
{
    Result<std::vector<std::uint8_t>> bytes = ReadFile(path);
    if (!bytes)
    {
        return bytes.GetError();
    }
    const std::vector<std::uint8_t>& raw = bytes.Value();
    LoadDictionaryText(std::string_view(reinterpret_cast<const char*>(raw.data()), raw.size()));
    return {};
}

void Purifier::AddInvalidName(std::string_view name)
{
    const std::string_view trimmed = TrimAscii(name);
    if (!trimmed.empty())
    {
        invalidNames_.emplace_back(trimmed);
    }
}

void Purifier::LoadInvalidNamesText(std::string_view text)
{
    for (const std::string_view line : SplitLines(text))
    {
        if (!line.empty() && line.front() != '#' && line.front() != ';')
        {
            AddInvalidName(line);
        }
    }
}

Result<void> Purifier::LoadInvalidNamesFile(const std::filesystem::path& path)
{
    Result<std::vector<std::uint8_t>> bytes = ReadFile(path);
    if (!bytes)
    {
        return bytes.GetError();
    }
    const std::vector<std::uint8_t>& raw = bytes.Value();
    LoadInvalidNamesText(std::string_view(reinterpret_cast<const char*>(raw.data()), raw.size()));
    return {};
}

PurifyResult Purifier::PurifyText(std::string_view input, bool maskMatches) const
{
    PurifyResult result;
    result.purifiedText.assign(input);
    if (input.empty() || dictionary_.empty() || config_.purifyLevel <= 0)
    {
        return result;
    }

    // Build folded stream skipping ignoringLetters, recording each byte's original index.
    std::string folded;
    std::vector<std::size_t> origIndices;
    folded.reserve(input.size());
    origIndices.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const unsigned char uc = static_cast<unsigned char>(input[i]);
        if (IsIgnoredChar(uc))
        {
            continue;
        }
        folded.push_back((uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc - 'A' + 'a') : input[i]);
        origIndices.push_back(i);
    }

    std::vector<bool> mask(input.size(), false);
    for (const NormalizedWord& entry : dictionary_)
    {
        std::size_t searchPos = 0;
        while (searchPos < folded.size())
        {
            const std::size_t hit = folded.find(entry.folded, searchPos);
            if (hit == std::string::npos)
            {
                break;
            }
            result.containsProfanity = true;
            ++result.matchCount;
            if (maskMatches)
            {
                const std::size_t startOrig = origIndices[hit];
                const std::size_t endOrig = origIndices[hit + entry.folded.size() - 1u];
                for (std::size_t k = startOrig; k <= endOrig; ++k)
                {
                    mask[k] = true;
                }
            }
            searchPos = hit + entry.folded.size();
        }
    }

    if (maskMatches && result.containsProfanity)
    {
        const char repl = config_.purifiedLetter.empty() ? '*' : config_.purifiedLetter[0];
        for (std::size_t i = 0; i < mask.size(); ++i)
        {
            if (mask[i])
            {
                result.purifiedText[i] = repl;
            }
        }
    }
    return result;
}

bool Purifier::ContainsProfanity(std::string_view input) const
{
    return PurifyText(input, false).containsProfanity;
}

bool Purifier::MatchesInvalidName(std::string_view name, bool caseInsensitive) const
{
    // RF_Online_415 sub_78A3E0 (.c:577804-577850): case-insensitive substring or exact match against #InvalidName list.
    const std::string foldedName = caseInsensitive ? FoldLowerAscii(name) : std::string(name);
    for (const std::string& banned : invalidNames_)
    {
        if (banned.empty())
        {
            continue;
        }
        if (caseInsensitive)
        {
            if (foldedName.find(FoldLowerAscii(banned)) != std::string::npos)
            {
                return true;
            }
        }
        else if (name == banned)
        {
            return true;
        }
    }
    return false;
}

PurifierNameStatus Purifier::ValidateName(std::string_view name, bool caseInsensitive) const
{
    // RF_Online_415 sub_78A350 (.c:577786-577800)
    if (name.empty())
    {
        return PurifierNameStatus::Empty;
    }
    if (name.size() > kMaxNameLength)
    {
        return PurifierNameStatus::TooLong;
    }
    if (MatchesInvalidName(name, caseInsensitive))
    {
        return PurifierNameStatus::InvalidNameListed;
    }
    if (ContainsProfanity(name))
    {
        return PurifierNameStatus::ContainsProfanity;
    }
    return PurifierNameStatus::Valid;
}
} // namespace synaptix::core
