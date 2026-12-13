#include "data/tables/QbiAndNpcRules.h"

#include "data/TextField.h"

#include <cstring>
#include <format>

namespace synaptix::data
{
namespace
{
bool CompareU32Op(std::uint32_t lhs, std::uint8_t op, std::uint32_t rhs) noexcept
{
    switch (op)
    {
    case 0:
        return lhs == rhs;
    case 1:
        return lhs < rhs;
    case 2:
        return lhs > rhs;
    default:
        return true; // Native sub_462320 jumps to LABEL_12 (pass) for unrecognized op values.
    }
}

bool HasEquippedItem(std::span<const NpcEquippedSlotRef> equipped, std::uint8_t slot, std::uint32_t itemCode) noexcept
{
    for (const NpcEquippedSlotRef& eq : equipped)
    {
        if (eq.slot == slot && eq.itemCode == itemCode)
        {
            return true;
        }
    }
    return false;
}

bool HasInventoryItem(std::span<const InventoryItemStack> inventory, std::uint8_t tableCode, std::uint32_t itemCode,
                      std::uint32_t requiredCount) noexcept
{
    const std::uint32_t needed = requiredCount > 0 ? requiredCount : 1u;
    std::uint64_t total = 0;
    for (const InventoryItemStack& stack : inventory)
    {
        if (stack.tableCode == static_cast<std::uint32_t>(tableCode) && stack.itemCode == itemCode)
        {
            total += stack.count;
            if (total >= needed)
            {
                return true;
            }
        }
    }
    return false;
}
} // namespace

// ============================================================================
// 1. CQBI_Manager Binary QBI Tutorial Script Parser (sub_427D90, .c:152374-152697)
// ============================================================================
QbiNodeKind ClassifyQbiOpcode(std::uint8_t opcode) noexcept
{
    if (opcode <= 4)
    {
        return QbiNodeKind::Message;
    }
    if (opcode == 5)
    {
        return QbiNodeKind::Wait;
    }
    if (opcode <= 8)
    {
        return QbiNodeKind::Move;
    }
    if (opcode <= 11)
    {
        return QbiNodeKind::Creation;
    }
    if (opcode <= 18)
    {
        return QbiNodeKind::Position;
    }
    if (opcode <= 22)
    {
        return QbiNodeKind::Ui;
    }
    if (opcode <= 26)
    {
        return QbiNodeKind::UiEquip;
    }
    if (opcode <= 34)
    {
        return QbiNodeKind::Cursor;
    }
    if (opcode <= 39)
    {
        return QbiNodeKind::Combat;
    }
    return QbiNodeKind::Item;
}

std::uint8_t FixedPayloadSizeForQbiOpcode(std::uint8_t opcode) noexcept
{
    if (opcode <= 3 || opcode > kQbiMaxOpcode)
    {
        return 0;
    }
    if (opcode == 4)
    {
        return 16; // 0x10
    }
    if (opcode == 5)
    {
        return 12; // 0x0C
    }
    if (opcode <= 8)
    {
        return 20; // 0x14 (QBI_MOVE_DATA)
    }
    if (opcode <= 11)
    {
        return 24; // 0x18 (QBI_CREATION_DATA)
    }
    if (opcode <= 18)
    {
        return 20; // 0x14 (QBI_POSITION_DATA)
    }
    if (opcode <= 22)
    {
        return 8; // 0x08 (QBI_UI_DATA)
    }
    if (opcode <= 26)
    {
        return 12; // 0x0C (QBI_UI_EQUIP_DATA)
    }
    if (opcode <= 39)
    {
        return 20; // 0x14 (QBI_CURSOR_DATA / QBI_COMBAT_DATA)
    }
    return 12; // 0x0C (QBI_ITEM_DATA, opcodes 40..46)
}

core::Result<QbiNode> ParseQbiNode(core::ByteReader& reader)
{
    const std::uint8_t opcode = reader.ReadOr<std::uint8_t>();
    if (reader.Failed())
    {
        return core::MakeError("QBI: unexpected end of stream reading opcode");
    }
    if (opcode > kQbiMaxOpcode)
    {
        return core::MakeError(std::format("QBI: unsupported opcode {} (max {})", opcode, kQbiMaxOpcode));
    }

    QbiNode node;
    node.opcode = opcode;
    node.kind = ClassifyQbiOpcode(opcode);

    // Opcodes 0..3: QBI_MESSAGE_DATA with variable-length stage/line block (sub_427D90 L152426..152507).
    if (opcode <= 3)
    {
        node.hasVariableMessage = true;
        QbiMessagePayload& msg = node.message;
        msg.subType = reader.ReadOr<std::uint8_t>();
        msg.messageId = reader.ReadOr<std::uint16_t>();
        msg.headerId = reader.ReadOr<std::uint32_t>();
        msg.flagA = reader.ReadOr<std::uint8_t>();
        msg.flagB = reader.ReadOr<std::uint8_t>();
        msg.flagC = reader.ReadOr<std::uint8_t>();
        msg.param0 = reader.ReadOr<std::uint32_t>();
        msg.param1 = reader.ReadOr<std::uint32_t>();
        msg.param2 = reader.ReadOr<std::uint32_t>();
        const std::uint8_t lineCount = reader.ReadOr<std::uint8_t>();
        if (reader.Failed())
        {
            return core::MakeError(std::format("QBI: truncated message header for opcode {}", opcode));
        }
        if (static_cast<std::size_t>(lineCount) > reader.Remaining() / 14u)
        {
            return core::MakeError(
                std::format("QBI: lineCount {} exceeds remaining {} bytes", lineCount, reader.Remaining()));
        }

        msg.lines.reserve(lineCount);
        for (std::uint8_t i = 0; i < lineCount; ++i)
        {
            QbiMessageLine line;
            for (std::uint32_t& p : line.params)
            {
                p = reader.ReadOr<std::uint32_t>();
            }
            const std::uint16_t textLen = reader.ReadOr<std::uint16_t>();
            const std::span<const std::uint8_t> textBytes = reader.ReadBytes(textLen);
            if (reader.Failed())
            {
                return core::MakeError(std::format("QBI: truncated message line {} in opcode {}", i, opcode));
            }
            line.text = FixedText(textBytes);
            msg.lines.push_back(line);
        }
        return node;
    }

    // Opcodes 4..46: fixed-size payload per sub_427D90.
    const std::uint8_t payloadSize = FixedPayloadSizeForQbiOpcode(opcode);
    const std::span<const std::uint8_t> raw = reader.ReadBytes(payloadSize);
    if (reader.Failed() || raw.size() != payloadSize)
    {
        return core::MakeError(
            std::format("QBI: truncated fixed payload ({} bytes) for opcode {}", payloadSize, opcode));
    }
    std::memcpy(node.rawData.data(), raw.data(), payloadSize);
    node.rawDataSize = payloadSize;
    return node;
}

core::Result<QbiScript> QbiScript::Parse(std::span<const std::uint8_t> payload)
{
    QbiScript script;
    core::ByteReader reader(payload);
    while (reader.Remaining() > 0)
    {
        core::Result<QbiNode> node = ParseQbiNode(reader);
        if (!node)
        {
            return node.GetError();
        }
        script.nodes_.push_back(std::move(node).TakeValue());
    }
    return script;
}

// ============================================================================
// 2. CNpc 3x5 Multi-Group Prerequisite Rule Evaluator (sub_462320, .c:184662-184888)
// ============================================================================
NpcPrerequisiteRuleSet ParseNpcPrerequisiteRuleSet(std::span<const std::uint8_t> eventRow) noexcept
{
    NpcPrerequisiteRuleSet out;
    if (eventRow.size() < kNpcEventRowMinBytes)
    {
        return out;
    }

    core::ByteReader r(eventRow);
    out.id = r.ReadOr<std::uint32_t>();
    out.npcStoreCode = r.ReadOr<std::uint32_t>();

    for (std::size_t g = 0; g < kNpcPrereqGroupCount; ++g)
    {
        const std::size_t groupBase = 12u + g * 108u;
        if (!r.Seek(groupBase))
        {
            return out;
        }
        NpcPrereqGroup& group = out.groups[g];
        group.active = (r.ReadOr<std::uint32_t>() != 0);

        for (std::size_t c = 0; c < kNpcPrereqCondsPerGroup; ++c)
        {
            const std::size_t condBase = groupBase + c * 12u;
            if (!r.Seek(condBase + 8u))
            {
                return out;
            }
            NpcPrereqCondition& cond = group.conditions[c];
            cond.condType = r.ReadOr<std::uint8_t>(0xFF);
            cond.opOrSlot = r.ReadOr<std::uint8_t>(0xFF);
            (void)r.ReadOr<std::uint16_t>();
            cond.value = r.ReadOr<std::uint32_t>();
            // Case 8 (InventoryItem) also reads 4 bytes at condBase + 16 (sub_462320 L184860).
            if (cond.condType == 8 && r.Seek(condBase + 16u))
            {
                cond.extra = r.ReadOr<std::uint32_t>();
            }
        }

        if (r.Seek(groupBase + 68u))
        {
            group.primaryQuestCode = r.ReadOr<std::uint32_t>();
            group.linkedQuestCode = r.ReadOr<std::uint32_t>();
        }
    }

    if (!r.Failed())
    {
        out.valid = true;
    }
    return out;
}

bool EvaluateNpcPrereqCondition(const NpcPrereqCondition& cond, const NpcPrereqPlayerContext& player) noexcept
{
    // Exact 1:1 switch matching RF_Online_415 sub_462320 (.c:184712-184880).
    switch (cond.condType)
    {
    case 0: // Player Level (sub_41A900)
        return CompareU32Op(player.level, cond.opOrSlot, cond.value);
    case 1: // Player PvP Grade + 1 (sub_41C530 + 1)
        return CompareU32Op(static_cast<std::uint32_t>(player.pvpGrade) + 1u, cond.opOrSlot, cond.value);
    case 2: // Player PvP / Contribution Stat A (sub_4349F0)
        return CompareU32Op(player.pvpStatA, cond.opOrSlot, cond.value);
    case 3: // Player PvP / Contribution Stat B (sub_462930)
        return CompareU32Op(player.pvpStatB, cond.opOrSlot, cond.value);
    case 4: // Sex / Default state flag (sub_462900(avatar, 0))
        return cond.opOrSlot != 0 ? player.isDefaultState0 : !player.isDefaultState0;
    case 5: // Guild membership (sub_403060 != -1)
        return cond.opOrSlot != 0 ? !player.inGuild : player.inGuild;
    case 6: // Reserved / deny
    case 9:
    case 10:
    case 12:
        return false;
    case 7: // Equipped item in slot (sub_450B00 -> sub_4628E0 == value)
        return HasEquippedItem(player.equippedItems, cond.opOrSlot, cond.value);
    case 8: // Inventory item ownership (sub_47C1F0)
        return HasInventoryItem(player.inventoryItems, cond.opOrSlot, cond.value, cond.extra);
    case 11: // Player Race (sub_419730 == opOrSlot)
        return player.race == cond.opOrSlot;
    default: // 0xFF unused or unknown passes
        return true;
    }
}

NpcPrereqEvalResult EvaluateNpcPrerequisiteRuleSet(const NpcPrerequisiteRuleSet& rules,
                                                   const NpcPrereqPlayerContext& player) noexcept
{
    NpcPrereqEvalResult result;
    if (!rules.valid)
    {
        return result;
    }

    for (std::size_t g = 0; g < kNpcPrereqGroupCount; ++g)
    {
        const NpcPrereqGroup& group = rules.groups[g];
        if (!group.active)
        {
            continue;
        }
        bool groupOk = true;
        for (std::size_t c = 0; c < kNpcPrereqCondsPerGroup; ++c)
        {
            if (!EvaluateNpcPrereqCondition(group.conditions[c], player))
            {
                groupOk = false;
                result.failedCondType = group.conditions[c].condType;
                break;
            }
        }
        if (groupOk)
        {
            result.passed = true;
            result.matchedGroupIndex = static_cast<std::int32_t>(g);
            result.matchedQuestCode = group.primaryQuestCode;
            result.failedCondType = 0xFF;
            return result;
        }
    }
    return result;
}

NpcPrereqEvalResult EvaluateNpcQuestEvents(std::span<const NpcPrerequisiteRuleSet> eventRows,
                                           std::uint32_t npcStoreCode,
                                           const NpcPrereqPlayerContext& player) noexcept
{
    NpcPrereqEvalResult lastFail;
    for (const NpcPrerequisiteRuleSet& row : eventRows)
    {
        if (!row.valid || row.npcStoreCode != npcStoreCode)
        {
            continue;
        }
        const NpcPrereqEvalResult eval = EvaluateNpcPrerequisiteRuleSet(row, player);
        if (eval.passed)
        {
            return eval;
        }
        lastFail = eval;
    }
    return lastFail;
}
} // namespace synaptix::data
