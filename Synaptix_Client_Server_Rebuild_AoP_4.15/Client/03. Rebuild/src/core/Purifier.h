#pragma once

#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::core
{
// Exact native CPurifier::ValidateName return codes (RF_Online_415 sub_78A350, .c:577786-577800).
enum class PurifierNameStatus : std::uint8_t
{
    Valid = 0,
    ContainsProfanity = 1,
    InvalidNameListed = 32,
    Empty = 64,
    TooLong = 128,
};

struct PurifierConfig
{
    std::string dictionaryPath;
    std::string ignoringLetters = " "; // sub_789FC0 (.c:577708) always prepends ' '
    std::string purifiedLetter = "*";
    std::int32_t purifyLevel = 1;
    std::string invalidNamePath;
};

struct PurifyResult
{
    bool containsProfanity = false;
    std::uint32_t matchCount = 0;
    std::string purifiedText;
};

// Native CPurifier profanity & invalid-name filter (RF_Online_415 sub_789FC0, sub_78A1E0, sub_78A350, sub_78A3E0).
class Purifier
{
public:
    static constexpr std::size_t kMaxNameLength = 32; // sub_78A350: v4 > 0x20 -> 128

    // Parses native config lines with directives:
    //   #Dictionary, #IgnoringLetter, #PurifiedLetter, #PurifyLevel, #InvalidName
    [[nodiscard]] static PurifierConfig ParseConfigText(std::string_view text);
    [[nodiscard]] static Result<PurifierConfig> LoadConfigFile(const std::filesystem::path& path);

    void ApplyConfig(PurifierConfig config);
    [[nodiscard]] const PurifierConfig& Config() const noexcept { return config_; }

    void ClearDictionary() noexcept { dictionary_.clear(); }
    void AddBannedWord(std::string_view word);
    void LoadDictionaryText(std::string_view text);
    [[nodiscard]] Result<void> LoadDictionaryFile(const std::filesystem::path& path);
    [[nodiscard]] std::size_t DictionarySize() const noexcept { return dictionary_.size(); }

    void ClearInvalidNames() noexcept { invalidNames_.clear(); }
    void AddInvalidName(std::string_view name);
    void LoadInvalidNamesText(std::string_view text);
    [[nodiscard]] Result<void> LoadInvalidNamesFile(const std::filesystem::path& path);
    [[nodiscard]] std::size_t InvalidNameCount() const noexcept { return invalidNames_.size(); }

    // Purifies chat/pledge text (sub_78A310 / sub_5C4520). Ignores characters listed in ignoringLetters
    // during case-insensitive substring matching and masks matched spans with purifiedLetter.
    [[nodiscard]] PurifyResult PurifyText(std::string_view input, bool maskMatches = true) const;
    [[nodiscard]] bool ContainsProfanity(std::string_view input) const;

    // Validates character / guild names (sub_78A350 + sub_78A3E0):
    // checks empty (64), >32 bytes (128), #InvalidName match (32), and dictionary profanity (1).
    [[nodiscard]] PurifierNameStatus ValidateName(std::string_view name, bool caseInsensitive = true) const;

private:
    struct NormalizedWord
    {
        std::string folded;
    };

    [[nodiscard]] bool IsIgnoredChar(unsigned char c) const noexcept;
    [[nodiscard]] bool MatchesInvalidName(std::string_view name, bool caseInsensitive) const;

    PurifierConfig config_;
    std::vector<NormalizedWord> dictionary_;
    std::vector<std::string> invalidNames_;
};
} // namespace synaptix::core
