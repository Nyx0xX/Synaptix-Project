#include "data/GameTables.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <algorithm>
#include <charconv>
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

[[nodiscard]] bool ParseDecimalU64(std::string_view text, std::uint64_t& out) noexcept
{
    if (text.empty())
    {
        out = 0;
        return false;
    }
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    const std::from_chars_result res = std::from_chars(begin, end, out);
    return res.ec == std::errc{} && res.ptr == end;
}
} // namespace

// ============================================================================
// ExpTable (Exp.edf)
// ============================================================================
core::Result<ExpTable> ExpTable::Parse(std::span<const std::uint8_t> payload)
{
    core::ByteReader r(payload);
    const std::uint32_t rowCount = r.ReadOr<std::uint32_t>();
    const std::uint32_t colCount = r.ReadOr<std::uint32_t>();
    const std::uint32_t stride = r.ReadOr<std::uint32_t>();
    if (r.Failed() || colCount < 5 || stride < 260)
    {
        return core::MakeError(
            std::format("Exp.edf: invalid header rows={} cols={} stride={}", rowCount, colCount, stride));
    }
    const std::span<const std::uint8_t> rowsBytes = r.ReadArrayBytes(rowCount, stride);
    if (r.Failed() || r.Remaining() != 0)
    {
        return core::MakeError(
            std::format("Exp.edf: row block ({} x {}) does not match payload size {}", rowCount, stride, payload.size()));
    }

    ExpTable result;
    result.entries_.reserve(rowCount);
    for (std::uint32_t i = 0; i < rowCount; ++i)
    {
        core::ByteReader rr(rowsBytes.subspan(static_cast<std::size_t>(i) * stride, stride));
        ExpTableEntry entry;
        entry.level = rr.ReadOr<std::uint32_t>();
        (void)rr.ReadFixedString(64); // level text
        const std::string_view belStr = rr.ReadFixedString(64);
        const std::string_view corStr = rr.ReadFixedString(64);
        const std::string_view accStr = rr.ReadFixedString(64);
        if (!ParseDecimalU64(belStr, entry.bellatoExp) || !ParseDecimalU64(corStr, entry.coraExp) ||
            !ParseDecimalU64(accStr, entry.accretiaExp))
        {
            return core::MakeError(std::format("Exp.edf: row {} contains non-numeric EXP text", i));
        }
        result.entries_.push_back(entry);
    }
    return result;
}

const ExpTableEntry* ExpTable::FindByLevel(std::uint32_t level) const noexcept
{
    if (level < entries_.size() && entries_[level].level == level)
    {
        return &entries_[level];
    }
    for (const ExpTableEntry& entry : entries_)
    {
        if (entry.level == level)
        {
            return &entry;
        }
    }
    return nullptr;
}

core::Result<std::unique_ptr<LoadedExpTable>> LoadExpTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedExpTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ExpTable> table = ExpTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// PlayerCharacterTable (PlayerCharacter.edf, sub_5D7EB0)
// ============================================================================
core::Result<PlayerCharacterTable> PlayerCharacterTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 72)
    {
        return core::MakeError(std::format(
            "PlayerCharacter.edf: expected >= 1 exact record array (stride >= 72), got {} blocks", walk.blocks.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    PlayerCharacterTable result;
    result.entries_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        PlayerCharacterEntry entry;
        entry.raceSexIndex = r.ReadOr<std::uint32_t>();
        entry.modelCode = r.ReadOr<std::uint32_t>();
        entry.baseColorA = r.ReadOr<std::uint32_t>();
        entry.baseColorB = r.ReadOr<std::uint32_t>();
        (void)r.Seek(48);
        entry.width = r.ReadOr<float>();
        entry.height = r.ReadOr<float>();
        entry.attackRange = r.ReadOr<float>();
        entry.moveSpeed = r.ReadOr<float>();
        entry.scaleA = r.ReadOr<float>(0.5f);
        entry.scaleB = r.ReadOr<float>(0.5f);
        result.entries_.push_back(entry);
    }
    return result;
}

const PlayerCharacterEntry* PlayerCharacterTable::FindByRaceSex(std::uint32_t raceSexIndex) const noexcept
{
    if (raceSexIndex < entries_.size() && entries_[raceSexIndex].raceSexIndex == raceSexIndex)
    {
        return &entries_[raceSexIndex];
    }
    for (const PlayerCharacterEntry& entry : entries_)
    {
        if (entry.raceSexIndex == raceSexIndex)
        {
            return &entry;
        }
    }
    return nullptr;
}

core::Result<std::unique_ptr<LoadedPlayerCharacterTable>> LoadPlayerCharacterTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedPlayerCharacterTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<PlayerCharacterTable> table = PlayerCharacterTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// ItemSetEffectTable (ItemSetEffect.edf, sub_5E4850)
// ============================================================================
core::Result<ItemSetEffectTable> ItemSetEffectTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 216)
    {
        return core::MakeError(std::format(
            "ItemSetEffect.edf: expected >= 1 exact record array (stride >= 216), got {} blocks", walk.blocks.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    ItemSetEffectTable result;
    result.entries_.reserve(block.count);
    result.bySetCode_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        ItemSetEffectEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.setCode = r.ReadOr<std::uint32_t>();
        for (std::uint8_t& flag : entry.raceUsable)
        {
            flag = r.ReadOr<std::uint8_t>();
        }
        entry.raceMask = PackRaceMask5(entry.raceUsable);
        (void)r.Seek(16);
        entry.itemCount = r.ReadOr<std::uint32_t>();
        for (ItemSetMemberRef& member : entry.items)
        {
            member.tableCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            member.itemCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
        }
        (void)r.Seek(116);
        for (std::uint8_t& threshold : entry.thresholds)
        {
            threshold = r.ReadOr<std::uint8_t>();
        }
        (void)r.Seek(152);
        for (ItemSetBonusEffect& bonus : entry.effects)
        {
            bonus.effectCode = r.ReadOr<std::uint32_t>();
            bonus.value = r.ReadOr<float>();
        }
        result.bySetCode_.try_emplace(entry.setCode, result.entries_.size());
        result.entries_.push_back(entry);
    }
    return result;
}

std::optional<std::size_t> ItemSetEffectTable::FindByCode(std::uint32_t setCode) const noexcept
{
    const auto it = bySetCode_.find(setCode);
    return it != bySetCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::vector<ActiveSetBonus> ItemSetEffectTable::EvaluateActiveBonuses(
    std::span<const ItemSetMemberRef> equippedItems) const
{
    std::vector<ActiveSetBonus> active;
    if (equippedItems.empty())
    {
        return active;
    }
    for (const ItemSetEffectEntry& set : entries_)
    {
        std::uint32_t matched = 0;
        std::array<bool, kItemSetMaxItems> slotUsed{};
        for (const ItemSetMemberRef& eq : equippedItems)
        {
            if (!eq.Valid())
            {
                continue;
            }
            for (std::size_t s = 0; s < kItemSetMaxItems; ++s)
            {
                if (!slotUsed[s] && set.items[s].Valid() && set.items[s].tableCode == eq.tableCode &&
                    set.items[s].itemCode == eq.itemCode)
                {
                    slotUsed[s] = true;
                    ++matched;
                    break;
                }
            }
        }
        if (matched < 2)
        {
            continue;
        }
        for (std::size_t e = 0; e < kItemSetMaxEffects; ++e)
        {
            const std::uint8_t req = set.thresholds[e];
            if (req > 0 && matched >= req && set.effects[e].effectCode != 0)
            {
                active.push_back(ActiveSetBonus{set.setCode, matched, set.effects[e].effectCode, set.effects[e].value});
            }
        }
    }
    return active;
}

core::Result<std::unique_ptr<LoadedItemSetEffectTable>> LoadItemSetEffectTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemSetEffectTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemSetEffectTable> table = ItemSetEffectTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// ItemTimerTable (ItemTimer.edf, sub_5E4CA0)
// ============================================================================
core::Result<ItemTimerTable> ItemTimerTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 24)
    {
        return core::MakeError(std::format(
            "ItemTimer.edf: expected >= 1 exact record array (stride >= 24), got {} blocks", walk.blocks.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    ItemTimerTable result;
    result.entries_.reserve(block.count);
    result.byItemKey_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        ItemTimerEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.code = r.ReadOr<std::uint32_t>();
        entry.tableCode = r.ReadOr<std::uint32_t>();
        entry.itemCode = r.ReadOr<std::uint32_t>();
        entry.timerType = r.ReadOr<std::uint32_t>();
        entry.durationSec = r.ReadOr<std::uint32_t>();
        const std::uint64_t key = (static_cast<std::uint64_t>(entry.tableCode) << 32) | entry.itemCode;
        result.byItemKey_.try_emplace(key, result.entries_.size());
        result.entries_.push_back(entry);
    }
    return result;
}

std::optional<std::size_t> ItemTimerTable::FindByItem(std::uint32_t tableCode, std::uint32_t itemCode) const noexcept
{
    const std::uint64_t key = (static_cast<std::uint64_t>(tableCode) << 32) | itemCode;
    const auto it = byItemKey_.find(key);
    return it != byItemKey_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedItemTimerTable>> LoadItemTimerTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemTimerTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemTimerTable> table = ItemTimerTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// ItemCashTable (itemcash.edf + NDItemCash.edf, sub_5D5610)
// ============================================================================
core::Result<ItemCashTable> ItemCashTable::Parse(std::span<const std::uint8_t> cashPayload,
                                                 std::span<const std::uint8_t> ndCashPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(cashPayload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 28)
    {
        return core::MakeError(std::format(
            "itemcash.edf: expected >= 1 exact record array (stride >= 28), got {} blocks", walk.blocks.size()));
    }
    RecordArrayWalk ndWalk;
    const bool hasNd = !ndCashPayload.empty();
    if (hasNd)
    {
        ndWalk = WalkRecordArrays(ndCashPayload);
        if (!ndWalk.consumedExactly || ndWalk.blocks.empty() || ndWalk.blocks[0].stride < 4)
        {
            return core::MakeError(std::format(
                "NDItemCash.edf: expected >= 1 exact record array (stride >= 4), got {} blocks", ndWalk.blocks.size()));
        }
    }

    const RecordArrayView& block = walk.blocks[0];
    ItemCashTable result;
    result.entries_.reserve(block.count);
    result.byCashCode_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        ItemCashEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.cashCode = r.ReadOr<std::uint32_t>();
        entry.tableCode = r.ReadOr<std::uint32_t>();
        entry.itemCode = r.ReadOr<std::uint32_t>();
        entry.cashPrice = r.ReadOr<std::uint32_t>();
        entry.category = r.ReadOr<std::uint32_t>();
        entry.flags = r.ReadOr<std::uint32_t>();
        if (hasNd && i < ndWalk.blocks[0].count)
        {
            entry.cashPrice = LoadU32(ndWalk.blocks[0].Row(i), 0);
        }
        result.byCashCode_.try_emplace(entry.cashCode, result.entries_.size());
        result.entries_.push_back(entry);
    }
    return result;
}

std::optional<std::size_t> ItemCashTable::FindByCode(std::uint32_t cashCode) const noexcept
{
    const auto it = byCashCode_.find(cashCode);
    return it != byCashCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedItemCashTable>> LoadItemCashTable(const std::filesystem::path& cashPath,
                                                                     const std::filesystem::path& ndCashPath)
{
    core::Result<EdfDecoded> c = LoadEdf(cashPath);
    if (!c)
    {
        return c.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndCashPath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedItemCashTable>();
    loaded->cash = std::move(c).TakeValue();
    loaded->ndCash = std::move(nd).TakeValue();
    core::Result<ItemCashTable> table = ItemCashTable::Parse(loaded->cash.payload, loaded->ndCash.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// ItemCombineTable (ItemCombine.edf, sub_509D30 / sub_5DAB90)
// ============================================================================
core::Result<ItemCombineTable> ItemCombineTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < 2)
    {
        return core::MakeError(std::format(
            "ItemCombine.edf: expected >= 2 exact record arrays, got {} (consumed {} / {})",
            walk.blocks.size(), walk.consumedBytes, payload.size()));
    }
    if (walk.blocks[0].stride < 124 || walk.blocks[1].stride < 1208)
    {
        return core::MakeError(std::format(
            "ItemCombine.edf: unexpected strides B00={} B01={}", walk.blocks[0].stride, walk.blocks[1].stride));
    }
    ItemCombineTable result;
    result.recipes_ = walk.blocks[0];
    result.pools_ = walk.blocks[1];
    return result;
}

ItemCombineRecipeRow ItemCombineTable::Recipe(std::uint32_t index) const noexcept
{
    ItemCombineRecipeRow row;
    const std::span<const std::uint8_t> bytes = recipes_.Row(index);
    if (bytes.size() < 124)
    {
        return row;
    }
    core::ByteReader r(bytes);
    row.id = r.ReadOr<std::uint32_t>();
    row.active = r.ReadOr<std::uint32_t>();
    row.combineFee = r.ReadOr<std::uint32_t>();
    std::array<std::uint8_t, 5> raceFlags{};
    for (std::uint8_t& flag : raceFlags)
    {
        flag = r.ReadOr<std::uint8_t>();
    }
    row.raceMask = PackRaceMask5(raceFlags);
    (void)r.Seek(32);
    row.inputCount = r.ReadOr<std::uint32_t>();
    (void)r.Seek(40);
    row.primaryMatTable = r.ReadOr<std::uint32_t>();
    (void)r.Seek(48);
    row.primaryMatCode = r.ReadOr<std::uint32_t>();
    row.primaryMatCount = r.ReadOr<std::uint32_t>();
    (void)r.Seek(120);
    row.outputPoolIndex = r.ReadOr<std::uint32_t>();
    row.valid = !r.Failed();
    return row;
}

ItemCombineOutputPool ItemCombineTable::Pool(std::uint32_t index) const
{
    ItemCombineOutputPool pool;
    const std::span<const std::uint8_t> bytes = pools_.Row(index);
    if (bytes.size() < 1208)
    {
        return pool;
    }
    core::ByteReader r(bytes);
    pool.id = r.ReadOr<std::uint32_t>();
    const std::uint32_t rawCount = r.ReadOr<std::uint32_t>();
    pool.outputCount = std::min<std::uint32_t>(rawCount, static_cast<std::uint32_t>(kItemCombinePoolMaxOutputs));
    pool.outputs.reserve(pool.outputCount);
    for (std::uint32_t k = 0; k < pool.outputCount; ++k)
    {
        ItemCombineOutputRef ref;
        ref.tableCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
        ref.rowIndex = r.ReadOr<std::uint32_t>();
        ref.itemCode = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
        pool.outputs.push_back(ref);
    }
    pool.valid = !r.Failed();
    return pool;
}

core::Result<std::unique_ptr<LoadedItemCombineTable>> LoadItemCombineTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemCombineTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemCombineTable> table = ItemCombineTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// ItemPremiumTable (ItemPremium.edf, sub_5E0530)
// ============================================================================
core::Result<ItemPremiumTable> ItemPremiumTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 64)
    {
        return core::MakeError(std::format(
            "ItemPremium.edf: expected >= 1 exact record array (stride >= 64), got {} blocks", walk.blocks.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    ItemPremiumTable result;
    result.entries_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        ItemPremiumEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.active = r.ReadOr<std::uint32_t>();
        (void)r.Seek(60);
        entry.primaryItemCode = r.ReadOr<std::uint32_t>();
        result.entries_.push_back(entry);
    }
    return result;
}

core::Result<std::unique_ptr<LoadedItemPremiumTable>> LoadItemPremiumTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemPremiumTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemPremiumTable> table = ItemPremiumTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// MsgEventTable (MsgEvent.edf + NDMsgEvent.edf, sub_5D9740)
// ============================================================================
core::Result<MsgEventTable> MsgEventTable::Parse(std::span<const std::uint8_t> msgPayload,
                                                 std::span<const std::uint8_t> ndMsgPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(msgPayload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 68)
    {
        return core::MakeError(std::format(
            "MsgEvent.edf: expected >= 1 exact record array (stride >= 68), got {} blocks", walk.blocks.size()));
    }
    RecordArrayWalk ndWalk;
    const bool hasNd = !ndMsgPayload.empty();
    if (hasNd)
    {
        ndWalk = WalkRecordArrays(ndMsgPayload);
        if (!ndWalk.consumedExactly || ndWalk.blocks.empty() || ndWalk.blocks[0].stride < 64)
        {
            return core::MakeError(std::format(
                "NDMsgEvent.edf: expected >= 1 exact record array, got {} blocks", ndWalk.blocks.size()));
        }
    }
    const RecordArrayView& block = walk.blocks[0];
    MsgEventTable result;
    result.entries_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        MsgEventEntry entry;
        entry.eventCode = r.ReadFixedString(64);
        if (hasNd && i < ndWalk.blocks[0].count)
        {
            const std::span<const std::uint8_t> ndRow = ndWalk.blocks[0].Row(i);
            entry.message = FixedText(ndRow);
        }
        result.entries_.push_back(entry);
    }
    return result;
}

std::optional<std::size_t> MsgEventTable::FindByCode(std::string_view eventCode) const noexcept
{
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        if (EqualsIgnoreCaseAscii(entries_[i].eventCode, eventCode))
        {
            return i;
        }
    }
    return std::nullopt;
}

core::Result<std::unique_ptr<LoadedMsgEventTable>> LoadMsgEventTable(const std::filesystem::path& msgPath,
                                                                     const std::filesystem::path& ndMsgPath)
{
    core::Result<EdfDecoded> msg = LoadEdf(msgPath);
    if (!msg)
    {
        return msg.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndMsgPath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedMsgEventTable>();
    loaded->msg = std::move(msg).TakeValue();
    loaded->ndMsg = std::move(nd).TakeValue();
    core::Result<MsgEventTable> table = MsgEventTable::Parse(loaded->msg.payload, loaded->ndMsg.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// EventShipTable (EventShip.edf + NDEventShip.edf, sub_5D9FA0)
// ============================================================================
core::Result<EventShipTable> EventShipTable::Parse(std::span<const std::uint8_t> shipPayload,
                                                   std::span<const std::uint8_t> ndShipPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(shipPayload);
    if (!walk.consumedExactly || walk.blocks.size() < 7)
    {
        return core::MakeError(std::format(
            "EventShip.edf: expected >= 7 exact record arrays, got {} blocks", walk.blocks.size()));
    }
    for (std::size_t r = 0; r < 3; ++r)
    {
        if (walk.blocks[4 + r].stride < 16)
        {
            return core::MakeError(std::format("EventShip.edf: timetable block {} stride < 16", 4 + r));
        }
    }

    EventShipTexts ndTexts;
    const bool hasNd = !ndShipPayload.empty();
    if (hasNd)
    {
        core::Result<EventShipTexts> parsed = ParseEventShipTexts(ndShipPayload);
        if (!parsed)
        {
            return parsed.GetError();
        }
        ndTexts = std::move(parsed).TakeValue();
    }

    EventShipTable result;
    result.scheduleCount_ = walk.blocks[0].count;
    for (std::size_t race = 0; race < 3; ++race)
    {
        const RecordArrayView& routeBlock = walk.blocks[1 + race];
        result.routes_[race].reserve(routeBlock.count);
        for (std::uint32_t i = 0; i < routeBlock.count; ++i)
        {
            EventShipRoute route;
            route.index = i;
            if (hasNd && i < ndTexts.names[race].size())
            {
                route.name = ndTexts.names[race][i];
            }
            result.routes_[race].push_back(route);
        }

        const RecordArrayView& ttBlock = walk.blocks[4 + race];
        result.timetables_[race].reserve(ttBlock.count);
        for (std::uint32_t i = 0; i < ttBlock.count; ++i)
        {
            core::ByteReader r(ttBlock.Row(i));
            EventShipTimetableSlot slot;
            slot.index = r.ReadOr<std::uint32_t>();
            slot.value1 = r.ReadOr<std::uint32_t>();
            slot.value2 = r.ReadOr<std::uint32_t>();
            slot.value3 = r.ReadOr<std::uint32_t>();
            result.timetables_[race].push_back(slot);
        }
    }
    if (hasNd)
    {
        result.texts_ = std::move(ndTexts.texts);
    }
    return result;
}

core::Result<std::unique_ptr<LoadedEventShipTable>> LoadEventShipTable(const std::filesystem::path& shipPath,
                                                                       const std::filesystem::path& ndShipPath)
{
    core::Result<EdfDecoded> ship = LoadEdf(shipPath);
    if (!ship)
    {
        return ship.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndShipPath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedEventShipTable>();
    loaded->ship = std::move(ship).TakeValue();
    loaded->ndShip = std::move(nd).TakeValue();
    core::Result<EventShipTable> table = EventShipTable::Parse(loaded->ship.payload, loaded->ndShip.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// PcRoomTable (PcRoom.edf)
// ============================================================================
core::Result<PcRoomTable> PcRoomTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 96)
    {
        return core::MakeError(std::format(
            "PcRoom.edf: expected >= 1 exact record array (stride >= 96), got {} blocks", walk.blocks.size()));
    }
    const RecordArrayView& block = walk.blocks[0];
    PcRoomTable result;
    result.entries_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        core::ByteReader r(block.Row(i));
        PcRoomEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.active = r.ReadOr<std::uint32_t>();
        entry.label = r.ReadFixedString(32);
        (void)r.Seek(92);
        entry.primaryItemCode = r.ReadOr<std::uint32_t>();
        result.entries_.push_back(entry);
    }
    return result;
}

core::Result<std::unique_ptr<LoadedPcRoomTable>> LoadPcRoomTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedPcRoomTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<PcRoomTable> table = PcRoomTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace synaptix::data
