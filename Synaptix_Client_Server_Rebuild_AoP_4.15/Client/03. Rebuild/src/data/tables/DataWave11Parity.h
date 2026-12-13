#pragma once

#include "core/Result.h"
#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/QbiAndNpcRules.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// 1. Binary QBI Tutorial Script Bundle Loader & Race/Class Path Resolver
// Verified 1:1 against RF_Online_415.bin:
//   - sub_428900 (.c:152719-152765): .scp container (u32 count, N x {u32 id, char[64] name, u16 nodeCount, nodes...})
//   - sub_4A3A70 (.c:222136-222180): CTutorialBoard race/class .scp resolver ("%s\\%s%s.scp", b/c/a + w/r/f/s)
// ============================================================================
inline constexpr std::size_t kQbiSectionNameBytes = 64; // 0x40 bytes in sub_428900 (.c:152752)

struct QbiTutorialSection
{
    std::uint32_t id = 0;
    std::string name;
    std::vector<QbiNode> nodes;
};

class QbiTutorialBundle
{
public:
    // Parses an entire binary .scp tutorial container (sub_428900 -> sub_427D90).
    // String views inside QbiMessageLine::text point into `bytes`, which must outlive this bundle
    // (use LoadQbiTutorialBundle for owned storage).
    [[nodiscard]] static core::Result<QbiTutorialBundle> Parse(std::span<const std::uint8_t> bytes);

    [[nodiscard]] std::size_t SectionCount() const noexcept { return sections_.size(); }
    [[nodiscard]] const QbiTutorialSection& Section(std::size_t index) const noexcept { return sections_[index]; }
    [[nodiscard]] std::span<const QbiTutorialSection> Sections() const noexcept { return sections_; }
    [[nodiscard]] const QbiTutorialSection* FindSectionById(std::uint32_t id) const noexcept;
    [[nodiscard]] const QbiTutorialSection* FindSectionByName(std::string_view name) const noexcept;
    [[nodiscard]] std::size_t TotalNodeCount() const noexcept { return totalNodeCount_; }
    [[nodiscard]] bool ConsumedExactly() const noexcept { return consumedExactly_; }

private:
    std::vector<QbiTutorialSection> sections_;
    std::size_t totalNodeCount_ = 0;
    bool consumedExactly_ = false;
};

struct LoadedQbiTutorialBundle
{
    std::vector<std::uint8_t> rawBytes;
    QbiTutorialBundle bundle;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedQbiTutorialBundle>> LoadQbiTutorialBundle(
    const std::filesystem::path& path);

// Formats the native tutorial script filename "<racePrefix><classPrefix>.scp" (sub_4A3A70 .c:222157-222170).
// - avatarRaceSex: 0..1=Bellato ("b"), 2..3=Cora ("c"), 4=Accretia ("a") (native sub_413100 / 2)
// - baseClassIndex: 0=Warrior ("w"), 1=Ranger ("r"), 2=Spiritualist/Force ("f"), 3=Specialist ("s")
[[nodiscard]] std::optional<std::string> FormatTutorialScriptFilename(std::uint8_t avatarRaceSex,
                                                                      std::uint8_t baseClassIndex);

[[nodiscard]] std::optional<std::filesystem::path> ResolveTutorialScriptPath(
    const std::filesystem::path& localeDataDir, std::uint8_t avatarRaceSex, std::uint8_t baseClassIndex);

[[nodiscard]] core::Result<std::unique_ptr<LoadedQbiTutorialBundle>> LoadTutorialScriptForAvatar(
    const std::filesystem::path& localeDataDir, std::uint8_t avatarRaceSex, std::uint8_t baseClassIndex);

// ============================================================================
// 2. CItemData Table Field +148 & Byte-Tag List +164/+165 Helpers
// Verified 1:1 against RF_Online_415.bin:
//   - sub_462F20 (.c:185053-185085) & sub_4632C0 (.c:185185): eligible table codes -> u32 field @148
//   - sub_463D90 (.c:185523-185534): linear scan of byte array @165 (length byte @164)
// ============================================================================
inline constexpr std::size_t kItemTableCodeOffset = 88;    // byTableCode (sub_41C3C0)
inline constexpr std::size_t kItemField148Offset = 148;    // u32 parameter/durability/grade (sub_462F20)
inline constexpr std::size_t kItemByteTagCountOffset = 164; // u8 count (sub_463D90)
inline constexpr std::size_t kItemByteTagArrayOffset = 165; // u8[] tags (sub_463D90)

[[nodiscard]] bool IsItemTableField148Eligible(std::uint8_t tableCode) noexcept;
[[nodiscard]] std::uint32_t ReadItemTableField148(std::span<const std::uint8_t> itemRow) noexcept;
[[nodiscard]] std::uint32_t ReadItemTableField148(const ItemTables& tables, std::uint32_t table,
                                                  std::uint32_t row) noexcept;

[[nodiscard]] bool ItemRowContainsByteTagAt164(std::span<const std::uint8_t> itemRow,
                                               std::uint8_t targetTag) noexcept;
[[nodiscard]] bool ItemRowMatchesAnyByteTagAt164(std::span<const std::uint8_t> itemRow,
                                                 std::span<const std::uint8_t> candidateTags) noexcept;

// ============================================================================
// 3. CSFItem 7-Slot Effect Code, Continuance Category & Per-Level Flag Queries
// Verified 1:1 against RF_Online_415.bin:
//   - sub_466440 (.c:186837-186850): checks if any of 7 slots (@144 + 40*i) has effectCode == a2
//   - sub_4664B0 (.c:186852-186865): returns first slot effectCode in {2, 3} (buff/debuff), else -1
//   - sub_4667D0 (.c:186944-186962): checks if any slot with effectCode == a2 has byte[slot + effLevel] == a3
//   - sub_466260 (.c:186775): computes effective SF mastery level (ClassSkill -> 1, else clamped 1..7)
// ============================================================================
[[nodiscard]] bool SkillForceHasEffectCode(const SkillForceEntry& entry, std::uint8_t effectCode) noexcept;
[[nodiscard]] std::int8_t SkillForceContinuanceEffectCode(const SkillForceEntry& entry) noexcept;
[[nodiscard]] std::uint8_t ComputeEffectiveSkillForceLevel(SkillForceGroup group, std::uint8_t baseLevel,
                                                           std::uint8_t bonusLevel = 0,
                                                           bool ignoreBonus = false) noexcept;
[[nodiscard]] bool SkillForceHasEffectLevelFlag(const SkillForceEntry& entry, std::uint8_t effectCode,
                                                std::uint8_t effectiveLevel, std::uint8_t expectedFlag) noexcept;
} // namespace synaptix::data
