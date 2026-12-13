#pragma once

#include "core/Result.h"
#include "data/StringTable.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// 1. Localized Race / Mastery / Skill / Force Class-Tier Name Resolver
// Verified 1:1 against RF_Online_415.bin sub_5C37E0 (.c:374242-374357)
// and sub_415160 (.c:142937: avatar[16448] / 2 == race, 0=Bellato, 1=Cora, 2=Accretia).
// ============================================================================
enum class MasteryNameCategory : std::uint8_t
{
    BattleMastery = 0, // a1 == 0: 9 mastery categories (NDLanguage 0x346..0x34E)
    SkillTier = 1,     // a1 == 1: Skill group (0..2) x tier (0..3) formatted via 0x7E3 ("%s %s skill")
    ForceTier = 2,     // a1 == 2: Race-filtered Force element (0..5 -> 0..4) x tier (0..3) via 0x7E3
};

inline constexpr std::int32_t kLocaleIdClassTierFormat = 0x07E3; // "%s %s skill"

[[nodiscard]] std::int32_t MasteryCategoryLocaleId(std::uint8_t masteryIndex) noexcept;
[[nodiscard]] std::int32_t SkillClassGroupLocaleId(std::uint8_t skillGroup) noexcept;
[[nodiscard]] std::int32_t ForceClassGroupLocaleId(std::uint8_t mappedForceGroup) noexcept;
[[nodiscard]] std::int32_t ClassTierLocaleId(std::uint8_t tierIndex) noexcept;

// Resolves localized race/mastery/skill/force class-tier string (sub_5C37E0).
// - category: 0=BattleMastery, 1=SkillTier, 2=ForceTier.
// - index: raw index (0..8 for BattleMastery; group*4 + tier for SkillTier/ForceTier).
// - avatarRace: 0=Bellato, 1=Cora, 2=Accretia.
// - localeStrings: optional NDLanguage.edf StringTable; falls back to en-ph strings if null/missing.
// Returns std::nullopt when native sub_5C37E0 returns nullptr (invalid index, Bellato Dark force,
// Cora Holy force, or Accretia Force).
[[nodiscard]] std::optional<std::string> GetRaceClassName(std::uint8_t category, std::uint8_t index,
                                                          std::uint8_t avatarRace,
                                                          const StringTable* localeStrings = nullptr);

// Convenience wrapper matching native sub_415160 (avatarRaceSex / 2 == race).
[[nodiscard]] std::optional<std::string> GetAvatarClassName(std::uint8_t category, std::uint8_t index,
                                                            std::uint8_t avatarRaceSex,
                                                            const StringTable* localeStrings = nullptr);

// ============================================================================
// 2. ChatCommand.ini Localized Slash Command Loader
// Verified 1:1 against RF_Online_415.bin sub_4388D0 (.c:162130-162217),
// sub_437820 (.c:161580), sub_437450 (.c:161370), and live DataTable/en-ph/ChatCommand.ini.
// ============================================================================
enum class ChatActionType : std::uint8_t
{
    Chat = 0,    // [ACTION_TYPE1] in ChatCommand.ini (native k = 0)
    Gesture = 1, // Registered dynamically from DataTable as "/%s" (native off_A9B138, k = 1)
};

// Native 1-based command IDs from DataTable/en-ph/ChatCommand.ini [ACTION_TYPE1_COMMAND1..20]
// plus commandId 0 for default normal chat (sub_4388D0 byte_A99A14 = "").
enum class ChatCommandId : std::uint32_t
{
    Normal = 0,
    Party = 1,
    Guild = 2,
    Nation = 3,
    Race = 4,
    Vote = 5,
    RaceOrder = 6,
    Map = 7,
    Leader = 8,
    Member = 9,
    Representative = 10,
    All = 11,
    Trade = 12,
    GmGreeting = 13,
    GmNotice = 14,
    LeaderGreeting = 15,
    GuildGreeting = 16,
    RemotePartyInvite = 17,
    LeaderRestraint = 18,
    Whisper = 19,
    ReplyLastWhisper = 20,
};

struct ChatCommandEntry
{
    ChatActionType actionType = ChatActionType::Chat;
    std::uint32_t commandId = 0;
    std::string alias;
};

struct ChatCommandMatch
{
    ChatActionType actionType = ChatActionType::Chat;
    std::uint32_t commandId = 0;
    std::string_view matchedAlias;
    std::string_view remainder;
};

class ChatCommandTable
{
public:
    // Parses raw ChatCommand.ini text ([INFO] MAX_ACTION_TYPE, [ACTION_TYPE1] MAX_COMMAND,
    // [ACTION_TYPE1_COMMANDn] MAX_COMMAND_PART / COMMAND_PARTm), plus registers default empty normal
    // chat alias (actionType=0, commandId=0).
    [[nodiscard]] static core::Result<ChatCommandTable> ParseIni(std::string_view iniText);

    // Loads and parses ChatCommand.ini from disk.
    [[nodiscard]] static core::Result<ChatCommandTable> LoadFromFile(const std::filesystem::path& path);

    // Registers a single (actionType, commandId, alias) mapping (sub_437820 / sub_437450).
    // Returns false if the alias is already registered for that actionType.
    bool RegisterAlias(ChatActionType actionType, std::uint32_t commandId, std::string_view alias);

    // Registers gesture slash commands as "/<name>" under ChatActionType::Gesture
    // (sub_4388D0 .c:162202-162214 using off_A9B138 = "/%s"). Returns number of gestures added.
    std::size_t RegisterGestureCommands(std::span<const std::string_view> gestureNames);

    // Exact lookup of an alias within an actionType (sub_437450 map lookup).
    [[nodiscard]] std::optional<std::uint32_t> FindCommandId(ChatActionType actionType,
                                                             std::string_view alias) const;

    // Matches a raw chat input line against all registered chat & gesture command aliases using
    // longest-prefix semantics (multi-char aliases require whitespace or end-of-line boundary;
    // single-char prefixes such as "/" or "'" match immediately; unmatched lines map to Normal=0).
    [[nodiscard]] std::optional<ChatCommandMatch> MatchInputLine(std::string_view inputLine) const;

    // Returns all registered aliases for (actionType, commandId).
    [[nodiscard]] std::vector<std::string_view> AliasesFor(ChatActionType actionType,
                                                           std::uint32_t commandId) const;

    [[nodiscard]] std::uint32_t MaxActionType() const noexcept { return maxActionType_; }
    [[nodiscard]] std::uint32_t MaxChatCommand() const noexcept { return maxChatCommand_; }
    [[nodiscard]] std::size_t EntryCount() const noexcept { return entries_.size(); }
    [[nodiscard]] const std::vector<ChatCommandEntry>& Entries() const noexcept { return entries_; }

private:
    std::uint32_t maxActionType_ = 1;
    std::uint32_t maxChatCommand_ = 0;
    std::vector<ChatCommandEntry> entries_;
    std::unordered_map<std::string, std::uint32_t> chatAliasMap_;
    std::unordered_map<std::string, std::uint32_t> gestureAliasMap_;
};
} // namespace synaptix::data
