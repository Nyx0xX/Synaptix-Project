#include "data/GameTables.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <algorithm>
#include <format>

namespace synaptix::data
{
namespace
{
bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::uint8_t PackRaceMask5(const std::array<std::uint8_t, 5>& flags) noexcept
{
    std::uint8_t mask = 0;
    for (std::size_t i = 0; i < flags.size(); ++i)
    {
        if (flags[i] != 0)
        {
            mask = static_cast<std::uint8_t>(mask | (1u << i));
        }
    }
    return mask;
}
} // namespace

// ============================================================================
// StoreTables
// ============================================================================
core::Result<StoreTables> StoreTables::Parse(std::span<const std::uint8_t> storePayload,
                                             std::span<const std::uint8_t> ndStorePayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(storePayload);
    if (!walk.consumedExactly || walk.blocks.empty())
    {
        return core::MakeError(std::format(
            "Store.edf: expected >= 1 exact record array, got {} (consumed {} / {})",
            walk.blocks.size(), walk.consumedBytes, storePayload.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    if (block.stride < 1824)
    {
        return core::MakeError(std::format("Store.edf: row stride {} is shorter than 1824", block.stride));
    }

    std::vector<StoreText> ndTexts;
    if (!ndStorePayload.empty())
    {
        core::Result<std::vector<StoreText>> parsed = ParseStoreTexts(ndStorePayload);
        if (!parsed)
        {
            return parsed.GetError();
        }
        ndTexts = std::move(parsed).TakeValue();
    }

    StoreTables result;
    result.stores_.reserve(block.count);
    result.byStoreCode_.reserve(block.count);

    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        StoreEntry entry;
        entry.index = r.ReadOr<std::uint32_t>();
        entry.storeCode = r.ReadOr<std::uint32_t>();
        entry.race = r.ReadOr<std::uint8_t>();
        const std::string_view fallbackLabel = r.ReadFixedString(64);
        const std::string_view fallbackName = r.ReadFixedString(64);
        entry.npcCode = r.ReadFixedString(32);

        (void)r.Seek(208);
        entry.currencyFlags = r.ReadOr<std::uint32_t>();
        entry.scale = r.ReadOr<float>(1.0f);
        const std::uint32_t itemCount = r.ReadOr<std::uint32_t>();
        if (itemCount > kStoreMaxItems)
        {
            return core::MakeError(std::format("Store.edf: row {} declares {} items (limit {})", i, itemCount,
                                               kStoreMaxItems));
        }
        entry.items.reserve(itemCount);
        for (std::uint32_t k = 0; k < itemCount; ++k)
        {
            StoreItemRef ref;
            ref.tableCode = r.ReadOr<std::uint32_t>();
            ref.itemCode = r.ReadOr<std::uint32_t>();
            entry.items.push_back(ref);
        }

        (void)r.Seek(1820);
        entry.npcModelCode = r.ReadOr<std::uint32_t>();

        if (i < ndTexts.size())
        {
            entry.npcLabel = ndTexts[i].label;
            entry.storeName = ndTexts[i].name;
            entry.description = ndTexts[i].text;
        }
        if (entry.npcLabel.empty())
        {
            entry.npcLabel = fallbackLabel;
        }
        if (entry.storeName.empty())
        {
            entry.storeName = fallbackName;
        }

        result.byStoreCode_.try_emplace(entry.storeCode, result.stores_.size());
        result.stores_.push_back(std::move(entry));
    }

    return result;
}

std::optional<std::size_t> StoreTables::FindByCode(std::uint32_t storeCode) const noexcept
{
    const auto it = byStoreCode_.find(storeCode);
    return it != byStoreCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::size_t> StoreTables::FindByNpcCode(std::string_view npcCode) const noexcept
{
    for (std::size_t i = 0; i < stores_.size(); ++i)
    {
        if (EqualsIgnoreCaseAscii(stores_[i].npcCode, npcCode))
        {
            return i;
        }
    }
    return std::nullopt;
}

core::Result<std::unique_ptr<LoadedStoreTables>> LoadStoreTables(
    const std::filesystem::path& storePath, const std::filesystem::path& ndStorePath)
{
    core::Result<EdfDecoded> st = LoadEdf(storePath);
    if (!st)
    {
        return st.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndStorePath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedStoreTables>();
    loaded->store = std::move(st).TakeValue();
    loaded->ndStore = std::move(nd).TakeValue();
    core::Result<StoreTables> table = StoreTables::Parse(loaded->store.payload, loaded->ndStore.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// QuestTables
// ============================================================================
core::Result<QuestTables> QuestTables::Parse(std::span<const std::uint8_t> questPayload,
                                             std::span<const std::uint8_t> ndQuestPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(questPayload);
    if (!walk.consumedExactly || walk.blocks.size() < 12)
    {
        return core::MakeError(std::format(
            "Quest.edf: expected >= 12 exact record arrays, got {} (consumed {} / {})",
            walk.blocks.size(), walk.consumedBytes, questPayload.size()));
    }
    for (std::size_t b = 0; b < kQuestEventBlockCount; ++b)
    {
        if (walk.blocks[b].stride < 8)
        {
            return core::MakeError(std::format("Quest.edf: event block {} stride {} < 8", b, walk.blocks[b].stride));
        }
    }
    if (walk.blocks[7].stride < 216 || walk.blocks[8].stride < 44)
    {
        return core::MakeError(std::format(
            "Quest.edf: unexpected strides B07={} B08={}", walk.blocks[7].stride, walk.blocks[8].stride));
    }
    for (std::size_t r = 0; r < kQuestRaceOrderBlocks; ++r)
    {
        if (walk.blocks[9 + r].stride != sizeof(std::uint32_t))
        {
            return core::MakeError(std::format("Quest.edf: race order block {} stride {} != 4", 9 + r,
                                               walk.blocks[9 + r].stride));
        }
    }

    QuestTexts ndTexts;
    const bool hasNd = !ndQuestPayload.empty();
    if (hasNd)
    {
        core::Result<QuestTexts> parsed = ParseQuestTexts(ndQuestPayload);
        if (!parsed)
        {
            return parsed.GetError();
        }
        ndTexts = std::move(parsed).TakeValue();
    }

    QuestTables result;
    if (hasNd)
    {
        result.textById_.reserve(ndTexts.entries.count);
        for (std::uint32_t i = 0; i < ndTexts.entries.count && i < ndTexts.entryTexts.size(); ++i)
        {
            const std::uint32_t textId = LoadU32(ndTexts.entries.Row(i), 0);
            result.textById_.try_emplace(textId, ndTexts.entryTexts[i]);
        }
    }

    // B00..B06: Quest events
    for (std::size_t b = 0; b < kQuestEventBlockCount; ++b)
    {
        const RecordArrayView& block = walk.blocks[b];
        result.eventBlocks_[b].reserve(block.count);
        for (std::uint32_t i = 0; i < block.count; ++i)
        {
            const std::span<const std::uint8_t> rowBytes = block.Row(i);
            core::ByteReader r(rowBytes);
            QuestEventEntry entry;
            entry.id = r.ReadOr<std::uint32_t>();
            entry.eventCode = r.ReadOr<std::uint32_t>();
            if (rowBytes.size() >= 88)
            {
                entry.raceFlag = r.ReadOr<std::uint8_t>(0xFF);
                (void)r.Seek(80);
                entry.primaryQuestCode = r.ReadOr<std::uint32_t>();
                entry.linkedQuestCode = r.ReadOr<std::uint32_t>();
            }
            if (rowBytes.size() >= 336)
            {
                for (std::size_t node = 0; node < 3; ++node)
                {
                    const std::size_t base = 12u + node * 108u;
                    if (!r.Seek(base))
                    {
                        break;
                    }
                    const std::uint32_t active = r.ReadOr<std::uint32_t>();
                    if (active == 0)
                    {
                        continue;
                    }
                    for (std::size_t c = 0; c < 5; ++c)
                    {
                        if (!r.Seek(base + 8u + c * 12u))
                        {
                            break;
                        }
                        const std::uint8_t condType = r.ReadOr<std::uint8_t>(0xFF);
                        const std::uint8_t condOp = r.ReadOr<std::uint8_t>(0xFF);
                        (void)r.ReadOr<std::uint16_t>();
                        const std::uint32_t condVal = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
                        if (condType == 0 && condVal <= 255u)
                        {
                            if (condOp == 2)
                            {
                                entry.raceMinLevels[node] = static_cast<std::uint8_t>(condVal);
                            }
                            else if (condOp == 1)
                            {
                                entry.raceMaxLevels[node] = static_cast<std::uint8_t>(condVal);
                            }
                        }
                    }
                    if (r.Seek(base + 68u))
                    {
                        entry.raceQuestCodes[node] = r.ReadOr<std::uint32_t>();
                    }
                }
            }
            result.eventBlocks_[b].push_back(entry);
        }
    }

    // B07: Main quests
    const RecordArrayView& questBlock = walk.blocks[7];
    result.quests_.reserve(questBlock.count);
    result.byQuestCode_.reserve(questBlock.count);
    for (std::uint32_t i = 0; i < questBlock.count; ++i)
    {
        core::ByteReader r(questBlock.Row(i));
        QuestEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.questCode = r.ReadOr<std::uint32_t>();
        entry.limitLevel = r.ReadOr<std::uint8_t>();
        entry.questType = r.ReadOr<std::uint8_t>();
        entry.carry = r.ReadOr<std::uint8_t>();
        entry.race = r.ReadOr<std::uint8_t>(0xFF);
        entry.linkFlag = r.ReadOr<std::uint32_t>();

        for (std::size_t obj = 0; obj < kQuestObjectiveSlots; ++obj)
        {
            (void)r.Seek(16 + obj * 32);
            QuestObjective& objective = entry.objectives[obj];
            objective.actType = r.ReadOr<std::int32_t>(-1);
            objective.subCode = r.ReadOr<std::uint32_t>();
            objective.reqCode = r.ReadOr<std::uint32_t>();
            objective.setVal = r.ReadOr<std::int32_t>();
            objective.reqNum = r.ReadOr<std::int32_t>();
            objective.descTextIdA = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            objective.descTextIdB = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            if (objective.descTextIdA != 0xFFFFu && objective.descTextIdA != 0xFFFFFFFFu)
            {
                objective.descTextA = result.Text(objective.descTextIdA);
            }
            if (objective.descTextIdB != 0xFFFFu && objective.descTextIdB != 0xFFFFFFFFu)
            {
                objective.descTextB = result.Text(objective.descTextIdB);
            }
        }

        (void)r.Seek(112);
        entry.rewardExp = r.ReadOr<double>(0.0);
        entry.rewardDalant = r.ReadOr<std::uint32_t>();
        entry.rewardGold = r.ReadOr<std::uint32_t>();
        entry.rewardContribution = r.ReadOr<std::uint32_t>();
        entry.rewardPvp = r.ReadOr<std::uint32_t>();

        for (QuestRewardItem& reward : entry.rewardItems)
        {
            reward.tableCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            reward.itemCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            reward.count = r.ReadOr<std::uint32_t>(0);
        }

        entry.summaryTextId = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
        entry.titleTextId = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
        if (entry.titleTextId != 0xFFFFu && entry.titleTextId != 0xFFFFFFFFu)
        {
            entry.title = result.Text(entry.titleTextId);
        }
        if (entry.summaryTextId != 0xFFFFu && entry.summaryTextId != 0xFFFFFFFFu)
        {
            entry.summary = result.Text(entry.summaryTextId);
        }

        result.byQuestCode_.try_emplace(entry.questCode, result.quests_.size());
        result.quests_.push_back(entry);
    }

    // B08: Quest items
    const RecordArrayView& itemBlock = walk.blocks[8];
    result.questItems_.reserve(itemBlock.count);
    result.questItemByCode_.reserve(itemBlock.count);
    for (std::uint32_t i = 0; i < itemBlock.count; ++i)
    {
        core::ByteReader r(itemBlock.Row(i));
        QuestItemEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.code = r.ReadOr<std::uint32_t>();
        entry.modelCode = r.ReadOr<std::uint32_t>();
        const std::string_view fallbackName = r.ReadFixedString(32);
        if (hasNd && i < ndTexts.itemNames.size())
        {
            entry.name = ndTexts.itemNames[i];
        }
        if (entry.name.empty())
        {
            entry.name = fallbackName;
        }
        result.questItemByCode_.try_emplace(entry.code, result.questItems_.size());
        result.questItems_.push_back(entry);
    }

    // B09..B11: Race quest order lists
    for (std::size_t raceIdx = 0; raceIdx < kQuestRaceOrderBlocks; ++raceIdx)
    {
        const RecordArrayView& orderBlock = walk.blocks[9 + raceIdx];
        result.raceQuestOrders_[raceIdx].reserve(orderBlock.count);
        for (std::uint32_t i = 0; i < orderBlock.count; ++i)
        {
            result.raceQuestOrders_[raceIdx].push_back(LoadU32(orderBlock.Row(i), 0));
        }
    }

    return result;
}

std::optional<std::size_t> QuestTables::FindByCode(std::uint32_t questCode) const noexcept
{
    const auto it = byQuestCode_.find(questCode);
    return it != byQuestCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::size_t> QuestTables::FindQuestItemByCode(std::uint32_t code) const noexcept
{
    const auto it = questItemByCode_.find(code);
    return it != questItemByCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::string_view QuestTables::Text(std::uint32_t textId) const noexcept
{
    const auto it = textById_.find(textId);
    return it != textById_.end() ? it->second : std::string_view{};
}

std::vector<QuestEventEntry> QuestTables::FindEventsForQuest(std::uint32_t questCode) const
{
    std::vector<QuestEventEntry> matches;
    for (const auto& block : eventBlocks_)
    {
        for (const QuestEventEntry& ev : block)
        {
            if (ev.primaryQuestCode == questCode || ev.linkedQuestCode == questCode)
            {
                matches.push_back(ev);
            }
        }
    }
    return matches;
}

core::Result<std::unique_ptr<LoadedQuestTables>> LoadQuestTables(
    const std::filesystem::path& questPath, const std::filesystem::path& ndQuestPath)
{
    core::Result<EdfDecoded> q = LoadEdf(questPath);
    if (!q)
    {
        return q.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndQuestPath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedQuestTables>();
    loaded->quest = std::move(q).TakeValue();
    loaded->ndQuest = std::move(nd).TakeValue();
    core::Result<QuestTables> table = QuestTables::Parse(loaded->quest.payload, loaded->ndQuest.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// Item Recipes (Item.edf tables 44 ItemMakeData & 45 ItemCombineData)
// ============================================================================
std::vector<ItemRecipeEntry> ParseItemRecipes(const ItemTables& tables)
{
    std::vector<ItemRecipeEntry> recipes;

    const RecordArrayView makeBlock = tables.Table(kItemMakeTableIndex);
    const RecordArrayView combineBlock = tables.Table(kItemCombineTableIndex);
    const std::size_t makeCount = (makeBlock.stride >= 104) ? makeBlock.count : 0u;
    const std::size_t combineCount = (combineBlock.stride >= 108) ? combineBlock.count : 0u;
    recipes.reserve(makeCount + combineCount);

    // Table 44: ItemMakeData (104B stride)
    if (makeBlock.stride >= 104)
    {
        for (std::uint32_t i = 0; i < makeBlock.count; ++i)
        {
            core::ByteReader r(makeBlock.Row(i));
            ItemRecipeEntry entry;
            entry.kind = ItemRecipeKind::Make;
            entry.id = r.ReadOr<std::uint32_t>();
            entry.outputTable = r.ReadOr<std::uint32_t>();
            entry.outputRowIndex = r.ReadOr<std::uint32_t>();
            entry.outputItemCode = r.ReadOr<std::uint32_t>();
            entry.outputModelCode = r.ReadOr<std::uint32_t>();
            entry.outputIconIndex = r.ReadOr<std::uint32_t>();
            for (std::uint8_t& flag : entry.raceUsable)
            {
                flag = r.ReadOr<std::uint8_t>();
            }
            entry.raceMask = PackRaceMask5(entry.raceUsable);
            entry.makeToolType = r.ReadOr<std::uint8_t>();

            (void)r.Seek(33);
            const std::uint8_t rawMatCount = r.ReadOr<std::uint8_t>();
            entry.materialCount =
                static_cast<std::uint8_t>(std::min<std::size_t>(rawMatCount, kItemRecipeMaxMaterials));

            std::array<std::uint8_t, kItemRecipeMaxMaterials> matTables{};
            for (std::uint8_t& t : matTables)
            {
                t = r.ReadOr<std::uint8_t>(0xFF);
            }
            (void)r.Seek(40);
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matRows{};
            for (std::uint32_t& rowIdx : matRows)
            {
                rowIdx = r.ReadOr<std::uint32_t>();
            }
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matCodes{};
            for (std::uint32_t& code : matCodes)
            {
                code = r.ReadOr<std::uint32_t>();
            }
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matCounts{};
            for (std::uint32_t& qty : matCounts)
            {
                qty = r.ReadOr<std::uint32_t>();
            }
            for (std::size_t k = 0; k < entry.materialCount; ++k)
            {
                entry.materials[k].tableIndex = matTables[k];
                entry.materials[k].rowIndex = matRows[k];
                entry.materials[k].itemCode = matCodes[k];
                entry.materials[k].count = matCounts[k];
            }
            if (!r.Failed())
            {
                recipes.push_back(entry);
            }
        }
    }

    // Table 45: ItemCombineData (108B stride)
    if (combineBlock.stride >= 108)
    {
        for (std::uint32_t i = 0; i < combineBlock.count; ++i)
        {
            core::ByteReader r(combineBlock.Row(i));
            ItemRecipeEntry entry;
            entry.kind = ItemRecipeKind::Combine;
            entry.id = r.ReadOr<std::uint32_t>();
            (void)r.ReadOr<std::uint32_t>(); // @4 duplicate combine index
            entry.outputTable = r.ReadOr<std::uint32_t>();
            entry.outputRowIndex = r.ReadOr<std::uint32_t>();
            entry.outputItemCode = r.ReadOr<std::uint32_t>();
            entry.fee = r.ReadOr<std::uint32_t>();
            entry.outputModelCode = tables.ModelCode(entry.outputTable, entry.outputRowIndex);
            entry.outputIconIndex = tables.IconIndex(entry.outputTable, entry.outputRowIndex);
            for (std::uint8_t& flag : entry.raceUsable)
            {
                flag = r.ReadOr<std::uint8_t>();
            }
            entry.raceMask = PackRaceMask5(entry.raceUsable);

            (void)r.Seek(40);
            const std::uint8_t rawMatCount = r.ReadOr<std::uint8_t>();
            entry.materialCount =
                static_cast<std::uint8_t>(std::min<std::size_t>(rawMatCount, kItemRecipeMaxMaterials));

            std::array<std::uint8_t, kItemRecipeMaxMaterials> matTables{};
            for (std::uint8_t& t : matTables)
            {
                t = r.ReadOr<std::uint8_t>(0xFF);
            }
            (void)r.Seek(48);
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matRows{};
            for (std::uint32_t& rowIdx : matRows)
            {
                rowIdx = r.ReadOr<std::uint32_t>();
            }
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matCodes{};
            for (std::uint32_t& code : matCodes)
            {
                code = r.ReadOr<std::uint32_t>();
            }
            std::array<std::uint32_t, kItemRecipeMaxMaterials> matCounts{};
            for (std::uint32_t& qty : matCounts)
            {
                qty = r.ReadOr<std::uint32_t>();
            }
            for (std::size_t k = 0; k < entry.materialCount; ++k)
            {
                entry.materials[k].tableIndex = matTables[k];
                entry.materials[k].rowIndex = matRows[k];
                entry.materials[k].itemCode = matCodes[k];
                entry.materials[k].count = matCounts[k];
            }
            if (!r.Failed())
            {
                recipes.push_back(entry);
            }
        }
    }

    return recipes;
}
} // namespace synaptix::data
