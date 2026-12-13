#pragma once

#include "data/GameTables.h"
#include "data/StringTable.h"
#include "data/tables/CombatDamageFormulas.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// 1. PvP Rank / Grade Table (RF_Online_415 sub_419760, sub_451A10, sub_5D6A00, sub_5D6A40)
// Verified 1:1 against Character.edf B01 (8 grades x 112B) + NDCharacter.edf B01.
// ============================================================================
inline constexpr std::uint8_t kPvpGradeCount = 8;

struct PvpRankGradeInfo
{
    std::uint8_t gradeIndex = 0;   // 0..7
    std::uint8_t race = 0;         // 0=Bellato, 1=Cora, 2=Accretia
    std::uint32_t badgeIconId = 0; // Character.edf B01 @100 + 4*race (1..24, sub_5D6A40)
    std::string_view title;        // NDCharacter.edf B01 (e.g. "Singles".."Maximus")
    bool fromTable = false;
};

[[nodiscard]] std::uint8_t ComputeEffectivePvpGrade(std::uint8_t rawGrade, std::uint8_t playerLevel,
                                                    std::uint8_t rankMode = 0) noexcept;
[[nodiscard]] PvpRankGradeInfo ResolvePvpRankGrade(std::uint8_t gradeIndex, std::uint8_t race,
                                                   const CharacterTables* chars = nullptr) noexcept;

// ============================================================================
// 2. Monster Elemental Weakness & Active Debuff Tooltip Info (RF_Online_415 sub_64E580)
// Verified 1:1 NDLanguage.edf string IDs (0x6FF..0x701, 0xA51..0xA53, 0xBF2, 0xD3B..0xD45, 65..68).
// ============================================================================
struct ActiveMonsterDebuffRef
{
    SkillForceGroup group = SkillForceGroup::Force;
    std::uint32_t skillCode = 0;
    std::uint8_t masteryLevel = 1;
    float remainingSec = 0.0f;
};

struct ResolvedMonsterDebuff
{
    std::uint32_t skillCode = 0;
    std::uint32_t iconIndex = 0;
    std::uint8_t masteryLevel = 1;
    float remainingSec = 0.0f;
    std::string_view name;
    bool resolved = false;
};

struct MonsterTooltipInfo
{
    std::uint32_t monsterId = 0;
    std::uint32_t level = 1;
    std::uint8_t monsterGrade = 0; // 0=Normal, 1=Ace, 2=Pit boss, 3=Champion, 4=4th, 5=3rd, 6=Solo
    std::uint8_t speciesIndex = 0; // 0..10 (Beast..Herodian)
    CombatElement element = CombatElement::None;
    CombatElement weakToElement = CombatElement::None;
    CombatElement strongAgainstElement = CombatElement::None;
    std::int32_t gradeStringId = 0x06FF;
    std::int32_t speciesStringId = 0x0D3B;
    std::int32_t elementStringId = -1;
    std::string_view gradeLabel;
    std::string_view speciesLabel;
    std::string_view elementLabel;
    std::string_view weaknessLabel;
    std::vector<ResolvedMonsterDebuff> activeDebuffs;
};

[[nodiscard]] CombatElement FindWeaknessElement(CombatElement defenderElement) noexcept;
[[nodiscard]] CombatElement FindAdvantageTargetElement(CombatElement attackerElement) noexcept;
[[nodiscard]] std::int32_t MonsterGradeLocaleId(std::uint8_t grade) noexcept;
[[nodiscard]] std::int32_t MonsterSpeciesLocaleId(std::uint8_t species) noexcept;
[[nodiscard]] std::int32_t CombatElementLocaleId(CombatElement element) noexcept;
[[nodiscard]] MonsterTooltipInfo BuildMonsterTooltipInfo(const MonsterCharacterEntry& monster,
                                                         std::span<const ActiveMonsterDebuffRef> activeDebuffs = {},
                                                         const SkillForceTables* skillForce = nullptr,
                                                         const StringTable* localeStrings = nullptr);

// ============================================================================
// 3. Chat Channel Eligibility & Cooldown Rules
// Verified 1:1 against RF_Online_415 sub_434560, sub_4345D0, sub_434490, sub_434700, sub_434D10.
// ============================================================================
inline constexpr std::size_t kRaceOrderMaxBytes = 48; // sub_434490: strlen(msg) <= 0x30

enum class ChatChannelKind : std::uint8_t
{
    Normal = 0,
    Party = 1,
    Guild = 2,
    Race = 3,
    Map = 4,
    All = 5,
    Trade = 6,
    Whisper = 7,
    RaceOrder = 8,   // /order (sub_434490)
    GuildNotice = 9, // /notice (sub_434700)
    Reprimand = 10,  // /reprimand <1..3> <target> <reason> (sub_434D10)
};

struct ChatEligibilityContext
{
    bool inParty = false;
    bool inGuild = false;
    std::uint8_t guildGrade = 0;            // sub_41C580: 3=Board, 4=Guild Master
    std::uint8_t patriarchRole = 0;         // sub_41C550: 3=Race Leader/Archon
    bool participatingInMapChat = false;    // sub_4345D0
    bool hasSanctionAuthority = false;      // sub_434060
    bool muted = false;
    std::uint32_t elapsedSinceLastMsgMs = 60000;
    std::uint8_t sanctionType = 0;          // 1..3 for Reprimand
    std::string_view targetName;            // Required for Whisper & Reprimand
    std::string_view message;
};

struct ChatEligibilityResult
{
    bool allowed = false;
    bool onCooldown = false;
    std::uint32_t cooldownRemainingMs = 0;
    std::int32_t errorStringId = -1; // NDLanguage.edf ID (0x794, 0x795, 0x807, 0x80E, 0x80F, 0xC08)
    std::string_view fallbackReason;
};

[[nodiscard]] std::uint32_t ChatChannelCooldownMs(ChatChannelKind channel) noexcept;
[[nodiscard]] ChatEligibilityResult CheckChatChannelEligibility(ChatChannelKind channel,
                                                                const ChatEligibilityContext& ctx) noexcept;

// ============================================================================
// 4. Safe-Zone & Chaos PvP Targetability Rules (RF_Online_415 sub_451490, sub_451540)
// ============================================================================
enum class PvpTargetDenyReason : std::uint8_t
{
    Allowed = 0,
    NullOrDeadTarget = 1,
    SafeZoneProtected = 2,
    ChaosCannotAttackNormal = 3, // sub_451490 -> NDLanguage 0x13B ("Can't attack normal class player")
    SameRaceFriendly = 4,
};

struct PvpTargetabilityInput
{
    bool targetExists = true;
    bool targetIsPlayer = true;
    bool targetAlive = true;
    std::uint8_t attackerRace = 0;
    std::uint8_t targetRace = 1;
    std::uint8_t attackerChaosMode = 0; // this[4083]: 0=Normal, 1..2=Chaos, 3=GuildWar, 4=ChipWar
    std::uint8_t targetChaosMode = 0;   // target[4083] (sub_451540)
    bool attackerInSafeZone = false;
    bool targetInSafeZone = false;
    bool inGuildWarOrDuel = false;
};

struct PvpTargetabilityResult
{
    bool canAttack = false;
    PvpTargetDenyReason reason = PvpTargetDenyReason::Allowed;
    std::int32_t errorStringId = -1; // 0x13B when ChaosCannotAttackNormal
};

[[nodiscard]] PvpTargetabilityResult EvaluatePvpTargetability(const PvpTargetabilityInput& input) noexcept;
} // namespace synaptix::data
