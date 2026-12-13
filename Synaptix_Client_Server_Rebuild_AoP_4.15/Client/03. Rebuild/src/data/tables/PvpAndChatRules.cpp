#include "data/tables/PvpAndChatRules.h"

#include <algorithm>

namespace synaptix::data
{
namespace
{
// Fallback PvP rank titles matching live Character.edf B01 + NDCharacter.edf B01.
constexpr std::array<std::array<std::string_view, 3>, kPvpGradeCount> kFallbackGradeTitles = {{
    {"Singles", "1Knot", "Hastati"},
    {"Doubles", "2Knot", "Principe"},
    {"Minor", "3Knot", "Triarii"},
    {"Major", "4Knot", "Centurio"},
    {"Caters", "5Knot", "Manipel"},
    {"Royal", "6Knot", "Phalanx"},
    {"Cinques", "7Knot", "Cohort"},
    {"Maximus", "8Knot", "Legion"},
}};

constexpr std::array<std::int32_t, 7> kMonsterGradeLocaleIds = {
    0x06FF, // Normal
    0x0700, // Ace
    0x0701, // Pit boss
    0x0A51, // Champion
    0x0A52, // 4th
    0x0A53, // 3rd
    0x0BF2, // Solo
};

constexpr std::array<std::string_view, 7> kFallbackGradeLabels = {
    "Normal", "Ace", "Pit boss", "Champion", "4th", "3rd", "Solo",
};

constexpr std::array<std::string_view, 11> kFallbackSpeciesLabels = {
    "Beast Type",       "Plant Type", "Reptile",  "Crustacea", "Insect", "Mechanic",
    "Citizen of Novus", "Mutant",     "Humanoid", "Elf",       "Herodian",
};

std::string_view FallbackElementLabel(CombatElement element) noexcept
{
    switch (element)
    {
    case CombatElement::Fire:
        return "Fire";
    case CombatElement::Water:
        return "Aqua";
    case CombatElement::Terra:
        return "Terra";
    case CombatElement::Wind:
        return "Wind";
    default:
        return "None";
    }
}

std::string_view ResolveLocalizedOrFallback(const StringTable* localeStrings, std::int32_t id,
                                            std::string_view fallback) noexcept
{
    if (localeStrings == nullptr || id < 0)
    {
        return fallback;
    }
    return LookupLocaleString(*localeStrings, id, fallback);
}
} // namespace

// ============================================================================
// 1. PvP Rank / Grade Table (sub_419760 / sub_451A10 / sub_5D6A00 / sub_5D6A40)
// ============================================================================
std::uint8_t ComputeEffectivePvpGrade(std::uint8_t rawGrade, std::uint8_t playerLevel, std::uint8_t rankMode) noexcept
{
    // RF_Online_415 sub_451A10 (L175669): if mode >= 3, compute grade from level / 16.
    const std::uint8_t grade = (rankMode >= 3) ? static_cast<std::uint8_t>(playerLevel / 16u) : rawGrade;
    return (std::min)(grade, static_cast<std::uint8_t>(kPvpGradeCount - 1u));
}

PvpRankGradeInfo ResolvePvpRankGrade(std::uint8_t gradeIndex, std::uint8_t race, const CharacterTables* chars) noexcept
{
    const std::uint8_t clampedGrade = (std::min)(gradeIndex, static_cast<std::uint8_t>(kPvpGradeCount - 1u));
    const std::uint8_t clampedRace = (race < 3) ? race : 0;

    PvpRankGradeInfo info;
    info.gradeIndex = clampedGrade;
    info.race = clampedRace;
    info.badgeIconId = static_cast<std::uint32_t>(clampedRace) * kPvpGradeCount + static_cast<std::uint32_t>(clampedGrade) + 1u;
    info.title = kFallbackGradeTitles[clampedGrade][clampedRace];

    if (chars != nullptr && clampedGrade < chars->GradeCount())
    {
        const CharacterGradeEntry& row = chars->Grade(clampedGrade);
        if (row.raceIconIds[clampedRace] != 0)
        {
            info.badgeIconId = row.raceIconIds[clampedRace]; // sub_5D6A40
        }
        if (!row.raceTitles[clampedRace].empty())
        {
            info.title = row.raceTitles[clampedRace]; // sub_5D6A00
            info.fromTable = true;
        }
    }
    return info;
}

// ============================================================================
// 2. Monster Elemental Weakness & Active Debuff Tooltip Info (sub_64E580)
// ============================================================================
CombatElement FindWeaknessElement(CombatElement defenderElement) noexcept
{
    // RF Online 4.15 elemental cycle: Fire > Wind > Terra > Water > Fire
    switch (defenderElement)
    {
    case CombatElement::Fire:
        return CombatElement::Water;
    case CombatElement::Water:
        return CombatElement::Terra;
    case CombatElement::Terra:
        return CombatElement::Wind;
    case CombatElement::Wind:
        return CombatElement::Fire;
    default:
        return CombatElement::None;
    }
}

CombatElement FindAdvantageTargetElement(CombatElement attackerElement) noexcept
{
    switch (attackerElement)
    {
    case CombatElement::Fire:
        return CombatElement::Wind;
    case CombatElement::Wind:
        return CombatElement::Terra;
    case CombatElement::Terra:
        return CombatElement::Water;
    case CombatElement::Water:
        return CombatElement::Fire;
    default:
        return CombatElement::None;
    }
}

std::int32_t MonsterGradeLocaleId(std::uint8_t grade) noexcept
{
    const std::size_t idx = (std::min)(static_cast<std::size_t>(grade), kMonsterGradeLocaleIds.size() - 1u);
    return kMonsterGradeLocaleIds[idx];
}

std::int32_t MonsterSpeciesLocaleId(std::uint8_t species) noexcept
{
    const std::uint8_t clamped = (std::min)(species, static_cast<std::uint8_t>(10));
    return 0x0D3B + static_cast<std::int32_t>(clamped);
}

std::int32_t CombatElementLocaleId(CombatElement element) noexcept
{
    switch (element)
    {
    case CombatElement::Fire:
        return 65; // sub_64E580: base 65 ('Fire')
    case CombatElement::Water:
        return 66; // 'Aqua'
    case CombatElement::Terra:
        return 67; // 'Terra'
    case CombatElement::Wind:
        return 68; // 'Wind'
    default:
        return -1;
    }
}

MonsterTooltipInfo BuildMonsterTooltipInfo(const MonsterCharacterEntry& monster,
                                           std::span<const ActiveMonsterDebuffRef> activeDebuffs,
                                           const SkillForceTables* skillForce, const StringTable* localeStrings)
{
    MonsterTooltipInfo info;
    info.monsterId = monster.id;
    info.level = monster.level > 0 ? monster.level : static_cast<std::uint32_t>(monster.levelByte);
    info.monsterGrade = static_cast<std::uint8_t>((std::min)(monster.mobGrade, 6u));
    info.speciesIndex = (monster.raceOrGrade <= 10) ? monster.raceOrGrade : 0;
    info.element = (monster.attribute <= 3) ? ToCombatElement(static_cast<std::int8_t>(monster.attribute))
                                            : CombatElement::None;
    info.weakToElement = FindWeaknessElement(info.element);
    info.strongAgainstElement = FindAdvantageTargetElement(info.element);

    info.gradeStringId = MonsterGradeLocaleId(info.monsterGrade);
    info.speciesStringId = MonsterSpeciesLocaleId(info.speciesIndex);
    info.elementStringId = CombatElementLocaleId(info.element);

    info.gradeLabel = ResolveLocalizedOrFallback(localeStrings, info.gradeStringId, kFallbackGradeLabels[info.monsterGrade]);
    info.speciesLabel = ResolveLocalizedOrFallback(localeStrings, info.speciesStringId, kFallbackSpeciesLabels[info.speciesIndex]);
    info.elementLabel = ResolveLocalizedOrFallback(localeStrings, info.elementStringId, FallbackElementLabel(info.element));
    info.weaknessLabel = ResolveLocalizedOrFallback(localeStrings, CombatElementLocaleId(info.weakToElement),
                                                    FallbackElementLabel(info.weakToElement));

    info.activeDebuffs.reserve(activeDebuffs.size());
    for (const ActiveMonsterDebuffRef& ref : activeDebuffs)
    {
        ResolvedMonsterDebuff debuff;
        debuff.skillCode = ref.skillCode;
        debuff.masteryLevel = ClampSkillForceMastery(ref.masteryLevel, 0);
        debuff.remainingSec = (std::max)(0.0f, ref.remainingSec);
        if (skillForce != nullptr)
        {
            const std::optional<std::size_t> idx = skillForce->FindByCode(ref.group, ref.skillCode);
            if (idx.has_value())
            {
                const SkillForceEntry& entry = skillForce->Entry(*idx);
                debuff.iconIndex = entry.iconIndex;
                debuff.name = entry.name;
                debuff.resolved = true;
            }
        }
        info.activeDebuffs.push_back(debuff);
    }
    return info;
}

// ============================================================================
// 3. Chat Channel Eligibility & Cooldown Rules
// ============================================================================
std::uint32_t ChatChannelCooldownMs(ChatChannelKind channel) noexcept
{
    switch (channel)
    {
    case ChatChannelKind::Normal:
    case ChatChannelKind::Party:
    case ChatChannelKind::Guild:
    case ChatChannelKind::Whisper:
        return 500u;
    case ChatChannelKind::Map:
    case ChatChannelKind::Trade:
        return 3000u;
    case ChatChannelKind::Race:
    case ChatChannelKind::All:
        return 5000u;
    case ChatChannelKind::RaceOrder:
    case ChatChannelKind::GuildNotice:
    case ChatChannelKind::Reprimand:
        return 10000u;
    default:
        return 1000u;
    }
}

ChatEligibilityResult CheckChatChannelEligibility(ChatChannelKind channel, const ChatEligibilityContext& ctx) noexcept
{
    ChatEligibilityResult res;
    if (ctx.muted)
    {
        res.fallbackReason = "Chat is currently muted";
        return res;
    }
    if (ctx.message.empty())
    {
        res.fallbackReason = "Empty chat message";
        return res;
    }

    const std::uint32_t cooldown = ChatChannelCooldownMs(channel);
    if (ctx.elapsedSinceLastMsgMs < cooldown)
    {
        res.onCooldown = true;
        res.cooldownRemainingMs = cooldown - ctx.elapsedSinceLastMsgMs;
        res.fallbackReason = "Chat channel cooldown active";
        return res;
    }

    switch (channel)
    {
    case ChatChannelKind::Party:
        if (!ctx.inParty)
        {
            res.fallbackReason = "Not in a party";
            return res;
        }
        break;
    case ChatChannelKind::Guild:
        if (!ctx.inGuild)
        {
            res.errorStringId = 0x080E;
            res.fallbackReason = "Not in a guild";
            return res;
        }
        break;
    case ChatChannelKind::Whisper:
        if (ctx.targetName.empty())
        {
            res.fallbackReason = "Missing whisper target";
            return res;
        }
        break;
    case ChatChannelKind::Map:
        // RF_Online_415 sub_434560 / sub_4345D0 (L159664): requires map chat participation.
        if (!ctx.participatingInMapChat)
        {
            res.errorStringId = 0x0807;
            res.fallbackReason = "You are not currently participating map chat";
            return res;
        }
        break;
    case ChatChannelKind::RaceOrder:
        // RF_Online_415 sub_434490 / sub_41C550 (L159616): patriarchRole == 3 and strlen <= 0x30 (48).
        if (ctx.patriarchRole != 3)
        {
            res.errorStringId = 0x0795;
            res.fallbackReason = "Only race leader can use race order";
            return res;
        }
        if (ctx.message.size() > kRaceOrderMaxBytes)
        {
            res.errorStringId = 0x0794;
            res.fallbackReason = "Race order message exceeds 48 bytes";
            return res;
        }
        break;
    case ChatChannelKind::GuildNotice:
        // RF_Online_415 sub_434700 / sub_41C580 (L159744): inGuild && (guildGrade == 3 || guildGrade == 4).
        if (!ctx.inGuild)
        {
            res.errorStringId = 0x080E;
            res.fallbackReason = "Not in a guild";
            return res;
        }
        if (ctx.guildGrade != 3 && ctx.guildGrade != 4)
        {
            res.errorStringId = 0x080F;
            res.fallbackReason = "Only board members or guild master can post notice";
            return res;
        }
        break;
    case ChatChannelKind::Reprimand:
        // RF_Online_415 sub_434D10 / sub_434060 (L160015): sanction authority + type in [1..3] + target + reason.
        if (!ctx.hasSanctionAuthority || ctx.sanctionType < 1 || ctx.sanctionType > 3 || ctx.targetName.empty())
        {
            res.errorStringId = 0x0C08;
            res.fallbackReason = "Restraint command is incorrect";
            return res;
        }
        break;
    default:
        break;
    }

    res.allowed = true;
    return res;
}

// ============================================================================
// 4. Safe-Zone & Chaos PvP Targetability Rules (sub_451490 / sub_451540)
// ============================================================================
PvpTargetabilityResult EvaluatePvpTargetability(const PvpTargetabilityInput& input) noexcept
{
    PvpTargetabilityResult res;
    if (!input.targetExists || !input.targetAlive)
    {
        res.reason = PvpTargetDenyReason::NullOrDeadTarget;
        return res;
    }

    // RF_Online_415 sub_451490 (L175484): non-player targets (monsters/towers/chips) are always targetable.
    if (!input.targetIsPlayer)
    {
        res.canAttack = true;
        return res;
    }

    // Safe-zone protection blocks PvP unless explicitly in a duel/guild war exemption.
    if ((input.attackerInSafeZone || input.targetInSafeZone) && !input.inGuildWarOrDuel)
    {
        res.reason = PvpTargetDenyReason::SafeZoneProtected;
        return res;
    }

    // RF_Online_415 sub_451490 / sub_451540 (L175486-175492):
    // When attacker is in Chaos mode (1 or 2; NOT 0=Normal, 3=GuildWar, 4=ChipWar) and target is normal (0),
    // disallow attack and emit NDLanguage 0x013B ("Can't attack normal class player").
    const bool attackerInChaos = (input.attackerChaosMode > 0 && input.attackerChaosMode != 3 && input.attackerChaosMode != 4);
    if (attackerInChaos && input.targetChaosMode == 0)
    {
        res.reason = PvpTargetDenyReason::ChaosCannotAttackNormal;
        res.errorStringId = 0x013B;
        return res;
    }

    // Same-race players cannot attack each other unless in Chaos mode (both non-normal) or Guild War / Duel.
    if (input.attackerRace == input.targetRace && !attackerInChaos && !input.inGuildWarOrDuel)
    {
        res.reason = PvpTargetDenyReason::SameRaceFriendly;
        return res;
    }

    res.canAttack = true;
    return res;
}
} // namespace synaptix::data
