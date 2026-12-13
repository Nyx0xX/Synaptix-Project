#pragma once

#include "core/ByteReader.h"
#include "core/Result.h"
#include "data/GameTables.h"
#include "data/tables/GameplayFormulas.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// 1. CQBI_Manager Binary QBI Tutorial Script Parser (RF_Online_415 sub_427D90, .c:152374-152697)
// Parses all 47 native QBI opcodes (0..46) across all 10 QBI_*_DATA processor node types.
// ============================================================================
inline constexpr std::uint8_t kQbiMaxOpcode = 46;

enum class QbiNodeKind : std::uint8_t
{
    Message = 0,       // opcodes 0..4   -> CQBI_Processor<QBI_MESSAGE_DATA>  (sub_429B20)
    Wait = 1,          // opcode  5      -> CQBI_Processor<QBI_WAIT_DATA>     (sub_429BD0, 12B)
    Move = 2,          // opcodes 6..8   -> CQBI_Processor<QBI_MOVE_DATA>     (sub_429DC0, 20B)
    Creation = 3,      // opcodes 9..11  -> CQBI_Processor<QBI_CREATION_DATA> (sub_429D30, 24B)
    Position = 4,      // opcodes 12..18 -> CQBI_Processor<QBI_POSITION_DATA> (sub_429C80, 20B)
    Ui = 5,            // opcodes 19..22 -> CQBI_Processor<QBI_UI_DATA>       (sub_429E50, 8B)
    UiEquip = 6,       // opcodes 23..26 -> CQBI_Processor<QBI_UI_EQUIP_DATA> (sub_429F00, 12B)
    Cursor = 7,        // opcodes 27..34 -> CQBI_Processor<QBI_CURSOR_DATA>   (sub_429FB0, 20B)
    Combat = 8,        // opcodes 35..39 -> CQBI_Processor<QBI_COMBAT_DATA>   (sub_42A060, 20B)
    Item = 9,          // opcodes 40..46 -> CQBI_Processor<QBI_ITEM_DATA>     (sub_42A0F0, 12B)
};

struct QbiMessageLine
{
    std::array<std::uint32_t, 3> params{}; // 12B stage/line metadata
    std::string_view text;                 // u16 len + char[len]
};

struct QbiMessagePayload
{
    std::uint8_t subType = 0;
    std::uint16_t messageId = 0;
    std::uint32_t headerId = 0;
    std::uint8_t flagA = 0;
    std::uint8_t flagB = 0;
    std::uint8_t flagC = 0;
    std::uint32_t param0 = 0;
    std::uint32_t param1 = 0;
    std::uint32_t param2 = 0;
    std::vector<QbiMessageLine> lines;
};

struct QbiNode
{
    std::uint8_t opcode = 0;
    QbiNodeKind kind = QbiNodeKind::Message;
    bool hasVariableMessage = false;        // true for opcodes 0..3
    QbiMessagePayload message{};            // Populated for opcodes 0..3
    std::array<std::uint8_t, 24> rawData{}; // Fixed payload bytes for opcodes 4..46
    std::uint8_t rawDataSize = 0;           // 8, 12, 16, 20, or 24
};

[[nodiscard]] QbiNodeKind ClassifyQbiOpcode(std::uint8_t opcode) noexcept;
[[nodiscard]] std::uint8_t FixedPayloadSizeForQbiOpcode(std::uint8_t opcode) noexcept;
[[nodiscard]] core::Result<QbiNode> ParseQbiNode(core::ByteReader& reader);

class QbiScript
{
public:
    [[nodiscard]] static core::Result<QbiScript> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t NodeCount() const noexcept { return nodes_.size(); }
    [[nodiscard]] const QbiNode& Node(std::size_t index) const noexcept { return nodes_[index]; }
    [[nodiscard]] std::span<const QbiNode> Nodes() const noexcept { return nodes_; }

private:
    std::vector<QbiNode> nodes_;
};

// ============================================================================
// 2. CNpc 3x5 Multi-Group Prerequisite Rule Evaluator (RF_Online_415 sub_462320, .c:184662-184888)
// Evaluates 3 groups x 5 condition slots on Quest.edf B01 (336B stride) or synthetic rule sets.
// ============================================================================
inline constexpr std::size_t kNpcPrereqGroupCount = 3;
inline constexpr std::size_t kNpcPrereqCondsPerGroup = 5;
inline constexpr std::size_t kNpcEventRowMinBytes = 336;

enum class NpcPrereqCondType : std::uint8_t
{
    Level = 0,         // sub_41A900
    PvpGradePlus1 = 1, // sub_41C530 + 1
    PvpStatA = 2,      // sub_4349F0 (avatar[5656])
    PvpStatB = 3,      // sub_462930 (avatar[5655])
    SexOrState = 4,    // sub_462900(avatar, 0)
    GuildMember = 5,   // sub_403060 != -1
    Reserved6 = 6,
    EquippedItem = 7,  // sub_450B00(avatar, slot) -> code == value
    InventoryItem = 8, // sub_47C1F0(table, itemCode, count)
    Reserved9 = 9,
    Reserved10 = 10,
    Race = 11,         // sub_419730 == op
    Reserved12 = 12,
    Unused = 0xFF,
};

enum class NpcPrereqCompareOp : std::uint8_t
{
    Equal = 0,
    Less = 1,
    Greater = 2,
};

struct NpcPrereqCondition
{
    std::uint8_t condType = 0xFF; // NpcPrereqCondType (0..12, 0xFF=unused)
    std::uint8_t opOrSlot = 0xFF; // CompareOp (0..2) / equip slot / item table / race
    std::uint32_t value = 0;      // Threshold / itemCode
    std::uint32_t extra = 0;      // Required item count for condType == 8
};

struct NpcPrereqGroup
{
    bool active = false;
    std::array<NpcPrereqCondition, kNpcPrereqCondsPerGroup> conditions{};
    std::uint32_t primaryQuestCode = 0;
    std::uint32_t linkedQuestCode = 0;
};

struct NpcPrerequisiteRuleSet
{
    bool valid = false;
    std::uint32_t id = 0;
    std::uint32_t npcStoreCode = 0; // @4 eventCode (matches Store.edf::storeCode)
    std::array<NpcPrereqGroup, kNpcPrereqGroupCount> groups{};
};

struct NpcEquippedSlotRef
{
    std::uint8_t slot = 0;
    std::uint32_t itemCode = 0;
};

struct NpcPrereqPlayerContext
{
    std::uint32_t level = 1;
    std::uint8_t pvpGrade = 0;     // 0..7 (sub_41C530; rule compares pvpGrade + 1)
    std::uint32_t pvpStatA = 0;    // sub_4349F0
    std::uint32_t pvpStatB = 0;    // sub_462930
    bool isDefaultState0 = true;   // sub_462900(avatar, 0)
    bool inGuild = false;          // sub_403060 != -1
    std::uint8_t race = 0;         // 0=Bellato, 1=Cora, 2=Accretia (sub_419730)
    std::span<const NpcEquippedSlotRef> equippedItems;
    std::span<const InventoryItemStack> inventoryItems;
};

struct NpcPrereqEvalResult
{
    bool passed = false;
    std::int32_t matchedGroupIndex = -1; // 0..2 when passed
    std::uint32_t matchedQuestCode = 0;
    std::uint8_t failedCondType = 0xFF;
};

[[nodiscard]] NpcPrerequisiteRuleSet ParseNpcPrerequisiteRuleSet(std::span<const std::uint8_t> eventRow) noexcept;
[[nodiscard]] bool EvaluateNpcPrereqCondition(const NpcPrereqCondition& cond,
                                              const NpcPrereqPlayerContext& player) noexcept;
[[nodiscard]] NpcPrereqEvalResult EvaluateNpcPrerequisiteRuleSet(const NpcPrerequisiteRuleSet& rules,
                                                                 const NpcPrereqPlayerContext& player) noexcept;
[[nodiscard]] NpcPrereqEvalResult EvaluateNpcQuestEvents(std::span<const NpcPrerequisiteRuleSet> eventRows,
                                                         std::uint32_t npcStoreCode,
                                                         const NpcPrereqPlayerContext& player) noexcept;
} // namespace synaptix::data
