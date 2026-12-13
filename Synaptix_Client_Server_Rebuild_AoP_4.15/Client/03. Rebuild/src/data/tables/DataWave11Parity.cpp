#include "data/tables/DataWave11Parity.h"

#include "core/ByteReader.h"
#include "core/File.h"

#include <algorithm>
#include <array>
#include <format>

namespace synaptix::data
{
namespace
{
// Native sub_4A3A70 (.c:222157-222163):
//   v13 = { "b" (word_A9E6C4=98), "c", "a" }
//   v12 = { "w", "r", "f", "s" }
constexpr std::array<char, 3> kTutorialRacePrefixes = {'b', 'c', 'a'};
constexpr std::array<char, 4> kTutorialClassPrefixes = {'w', 'r', 'f', 's'};

std::uint32_t ReadU32Le(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}
} // namespace

// ============================================================================
// 1. QbiTutorialBundle (.scp binary loader — sub_428900 .c:152719-152765)
//    & Race/Class Script Resolver (sub_4A3A70 .c:222136-222180)
// ============================================================================
core::Result<QbiTutorialBundle> QbiTutorialBundle::Parse(std::span<const std::uint8_t> bytes)
{
    core::ByteReader reader(bytes);
    const std::uint32_t sectionCount = reader.ReadOr<std::uint32_t>();
    if (reader.Failed())
    {
        return core::MakeError("QBI .scp: truncated header reading section count");
    }

    // Each section header is at least 4 (id) + 64 (name) + 2 (nodeCount) = 70 bytes.
    constexpr std::size_t kSectionHeaderBytes = 4 + kQbiSectionNameBytes + 2;
    if (static_cast<std::size_t>(sectionCount) > reader.Remaining() / kSectionHeaderBytes)
    {
        return core::MakeError(std::format("QBI .scp: section count {} exceeds remaining {} bytes", sectionCount,
                                           reader.Remaining()));
    }

    QbiTutorialBundle bundle;
    bundle.sections_.reserve(sectionCount);

    for (std::uint32_t s = 0; s < sectionCount; ++s)
    {
        QbiTutorialSection section;
        section.id = reader.ReadOr<std::uint32_t>();
        const std::string_view rawName = reader.ReadFixedString(kQbiSectionNameBytes);
        const std::uint16_t nodeCount = reader.ReadOr<std::uint16_t>();
        if (reader.Failed())
        {
            return core::MakeError(std::format("QBI .scp: truncated header in section {}", s));
        }

        section.name.assign(rawName);
        section.nodes.reserve(nodeCount);

        for (std::uint16_t n = 0; n < nodeCount; ++n)
        {
            core::Result<QbiNode> node = ParseQbiNode(reader);
            if (!node)
            {
                return core::MakeError(std::format("QBI .scp: section {} ('{}') node {}: {}", s, section.name, n,
                                                   node.GetError().message));
            }
            section.nodes.push_back(std::move(node).TakeValue());
        }

        bundle.totalNodeCount_ += section.nodes.size();
        bundle.sections_.push_back(std::move(section));
    }

    bundle.consumedExactly_ = (reader.Remaining() == 0);
    return bundle;
}

const QbiTutorialSection* QbiTutorialBundle::FindSectionById(std::uint32_t id) const noexcept
{
    for (const QbiTutorialSection& section : sections_)
    {
        if (section.id == id)
        {
            return &section;
        }
    }
    return nullptr;
}

const QbiTutorialSection* QbiTutorialBundle::FindSectionByName(std::string_view name) const noexcept
{
    for (const QbiTutorialSection& section : sections_)
    {
        if (section.name == name)
        {
            return &section;
        }
    }
    return nullptr;
}

core::Result<std::unique_ptr<LoadedQbiTutorialBundle>> LoadQbiTutorialBundle(const std::filesystem::path& path)
{
    core::Result<std::vector<std::uint8_t>> raw = core::ReadFile(path);
    if (!raw)
    {
        return raw.GetError();
    }

    auto loaded = std::make_unique<LoadedQbiTutorialBundle>();
    loaded->rawBytes = std::move(raw).TakeValue();
    core::Result<QbiTutorialBundle> parsed = QbiTutorialBundle::Parse(loaded->rawBytes);
    if (!parsed)
    {
        return parsed.GetError();
    }
    loaded->bundle = std::move(parsed).TakeValue();
    return loaded;
}

std::optional<std::string> FormatTutorialScriptFilename(std::uint8_t avatarRaceSex, std::uint8_t baseClassIndex)
{
    // Native sub_4A3A70 (.c:222164-222170):
    //   v11 = sub_413100(avatar) / 2;   // 0=Bellato, 1=Cora, 2=Accretia
    //   v10 = sub_4110B0(classObj);     // 0=Warrior, 1=Ranger, 2=Spiritualist, 3=Specialist
    //   sprintf(Buffer, "%s\\%s%s.scp", dataDir, racePrefix[v11], classPrefix[v10]);
    const std::uint8_t race = static_cast<std::uint8_t>(avatarRaceSex / 2u);
    if (race >= kTutorialRacePrefixes.size() || baseClassIndex >= kTutorialClassPrefixes.size())
    {
        return std::nullopt;
    }
    std::string filename;
    filename.reserve(6);
    filename.push_back(kTutorialRacePrefixes[race]);
    filename.push_back(kTutorialClassPrefixes[baseClassIndex]);
    filename.append(".scp");
    return filename;
}

std::optional<std::filesystem::path> ResolveTutorialScriptPath(const std::filesystem::path& localeDataDir,
                                                               std::uint8_t avatarRaceSex, std::uint8_t baseClassIndex)
{
    const std::optional<std::string> filename = FormatTutorialScriptFilename(avatarRaceSex, baseClassIndex);
    if (!filename.has_value())
    {
        return std::nullopt;
    }
    return localeDataDir / *filename;
}

core::Result<std::unique_ptr<LoadedQbiTutorialBundle>> LoadTutorialScriptForAvatar(
    const std::filesystem::path& localeDataDir, std::uint8_t avatarRaceSex, std::uint8_t baseClassIndex)
{
    const std::optional<std::filesystem::path> path =
        ResolveTutorialScriptPath(localeDataDir, avatarRaceSex, baseClassIndex);
    if (!path.has_value())
    {
        return core::MakeError(std::format("CTutorialBoard: invalid avatar raceSex {} or baseClass {}",
                                           avatarRaceSex, baseClassIndex));
    }
    return LoadQbiTutorialBundle(*path);
}

// ============================================================================
// 2. CItemData Table Field +148 (sub_462F20 .c:185053-185085, sub_4632C0 .c:185185)
//    & Byte-Tag List @164/+165 (sub_463D90 .c:185523-185534)
// ============================================================================
bool IsItemTableField148Eligible(std::uint8_t tableCode) noexcept
{
    // Native sub_4632C0: (tableCode >= 1 && tableCode <= 0x0A) — Upper..Amulet
    if (tableCode >= 1u && tableCode <= 0x0Au)
    {
        return true;
    }
    // Native sub_462F20 explicit table code checks:
    //   0x0D Potion, 0x19 GuardTower, 0x1A Trap, 0x1B SiegeKit, 0x1C Ticket,
    //   0x1E Recovery, 0x1F Box, 0x21 UnmannedMiner, 0x22 Radar, 0x23 NPCLink, 0x24 Coupon
    switch (tableCode)
    {
    case 0x0Du:
    case 0x19u:
    case 0x1Au:
    case 0x1Bu:
    case 0x1Cu:
    case 0x1Eu:
    case 0x1Fu:
    case 0x21u:
    case 0x22u:
    case 0x23u:
    case 0x24u:
        return true;
    default:
        return false;
    }
}

std::uint32_t ReadItemTableField148(std::span<const std::uint8_t> itemRow) noexcept
{
    if (itemRow.size() < kItemField148Offset + sizeof(std::uint32_t))
    {
        return 0;
    }
    const std::uint8_t tableCode = itemRow[kItemTableCodeOffset];
    if (!IsItemTableField148Eligible(tableCode))
    {
        return 0;
    }
    return ReadU32Le(itemRow, kItemField148Offset);
}

std::uint32_t ReadItemTableField148(const ItemTables& tables, std::uint32_t table, std::uint32_t row) noexcept
{
    return ReadItemTableField148(tables.Row(table, row));
}

bool ItemRowContainsByteTagAt164(std::span<const std::uint8_t> itemRow, std::uint8_t targetTag) noexcept
{
    // Native sub_463D90 (.c:185523-185534):
    //   for (i = 0; i < this[164]; ++i) if (this[165 + i] == a2) return 1;
    if (itemRow.size() <= kItemByteTagArrayOffset)
    {
        return false;
    }
    const std::size_t rawCount = itemRow[kItemByteTagCountOffset];
    const std::size_t maxSafeCount = itemRow.size() - kItemByteTagArrayOffset;
    const std::size_t count = std::min(rawCount, maxSafeCount);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (itemRow[kItemByteTagArrayOffset + i] == targetTag)
        {
            return true;
        }
    }
    return false;
}

bool ItemRowMatchesAnyByteTagAt164(std::span<const std::uint8_t> itemRow,
                                   std::span<const std::uint8_t> candidateTags) noexcept
{
    for (const std::uint8_t tag : candidateTags)
    {
        if (ItemRowContainsByteTagAt164(itemRow, tag))
        {
            return true;
        }
    }
    return false;
}

// ============================================================================
// 3. CSFItem 7-Slot Effect Queries
//    sub_466440 (.c:186837-186850), sub_4664B0 (.c:186852-186865),
//    sub_4667D0 (.c:186944-186962), sub_466260 (.c:186775)
// ============================================================================
bool SkillForceHasEffectCode(const SkillForceEntry& entry, std::uint8_t effectCode) noexcept
{
    for (const SkillForceEffectSlot& slot : entry.effects)
    {
        if (slot.effectCode == effectCode)
        {
            return true;
        }
    }
    return false;
}

std::int8_t SkillForceContinuanceEffectCode(const SkillForceEntry& entry) noexcept
{
    // Native sub_4664B0 (.c:186852-186865): returns 2 (buff) or 3 (debuff) from first matching slot, else -1.
    for (const SkillForceEffectSlot& slot : entry.effects)
    {
        if (slot.effectCode == 2u || slot.effectCode == 3u)
        {
            return static_cast<std::int8_t>(slot.effectCode);
        }
    }
    return -1;
}

std::uint8_t ComputeEffectiveSkillForceLevel(SkillForceGroup group, std::uint8_t baseLevel, std::uint8_t bonusLevel,
                                             bool ignoreBonus) noexcept
{
    // Native sub_466260 (.c:186775): ClassSkill (group 2) always evaluates at level 1;
    // otherwise baseLevel (if ignoreBonus) or min(baseLevel + bonusLevel, 7).
    if (group == SkillForceGroup::ClassSkill)
    {
        return 1u;
    }
    if (ignoreBonus)
    {
        return baseLevel;
    }
    const std::uint32_t sum = static_cast<std::uint32_t>(baseLevel) + static_cast<std::uint32_t>(bonusLevel);
    return sum > 7u ? 7u : static_cast<std::uint8_t>(sum);
}

bool SkillForceHasEffectLevelFlag(const SkillForceEntry& entry, std::uint8_t effectCode, std::uint8_t effectiveLevel,
                                  std::uint8_t expectedFlag) noexcept
{
    // Native sub_4667D0 (.c:186944-186962):
    //   v4 = sfRecord + 40 * i + 144;
    //   if (v4[0] == a2 && v4[effectiveLevel] == a3) return 1;
    for (const SkillForceEffectSlot& slot : entry.effects)
    {
        if (slot.effectCode != effectCode)
        {
            continue;
        }
        if (effectiveLevel == 0u)
        {
            if (slot.effectCode == expectedFlag)
            {
                return true;
            }
        }
        else if (effectiveLevel <= slot.levelFlags.size())
        {
            if (slot.levelFlags[effectiveLevel - 1u] == expectedFlag)
            {
                return true;
            }
        }
    }
    return false;
}
} // namespace synaptix::data
