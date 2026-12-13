#include "data/tables/Wave8EdfTables.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <format>

namespace synaptix::data
{
namespace
{
GenericEdfRecordRow ReadGenericRow(std::span<const std::uint8_t> rowBytes) noexcept
{
    GenericEdfRecordRow row;
    row.rawRow = rowBytes;
    core::ByteReader r(rowBytes);
    if (rowBytes.size() >= 4)
    {
        row.id = r.ReadOr<std::uint32_t>();
    }
    if (rowBytes.size() >= 8)
    {
        row.code = r.ReadOr<std::uint32_t>();
    }
    return row;
}

void PopulateGenericVector(const RecordArrayView& block, std::vector<GenericEdfRecordRow>& out)
{
    out.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        out.push_back(ReadGenericRow(block.Row(i)));
    }
}

template <typename LoadedT, typename TableT>
core::Result<std::unique_ptr<LoadedT>> LoadSingleEdf(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedT>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<TableT> table = TableT::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

template <typename LoadedT, typename TableT>
core::Result<std::unique_ptr<LoadedT>> LoadPairedEdf(const std::filesystem::path& path,
                                                     const std::filesystem::path& ndPath)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedT>();
    loaded->edf = std::move(edf).TakeValue();
    std::span<const std::uint8_t> ndSpan;
    if (!ndPath.empty())
    {
        core::Result<EdfDecoded> nd = LoadEdf(ndPath);
        if (!nd)
        {
            return nd.GetError();
        }
        loaded->ndEdf = std::move(nd).TakeValue();
        ndSpan = loaded->ndEdf.payload;
    }
    core::Result<TableT> table = TableT::Parse(loaded->edf.payload, ndSpan);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace

// ============================================================================
// 1. BattleDungeonTable (sub_5CC380, .c:379047-379158)
// ============================================================================
core::Result<BattleDungeonTable> BattleDungeonTable::Parse(std::span<const std::uint8_t> payload)
{
    core::ByteReader r(payload);
    const std::uint32_t count = r.ReadOr<std::uint32_t>();
    if (r.Failed())
    {
        return core::MakeError("BattleDungeon.edf: payload too short for record count");
    }
    if (count > r.Remaining() / 20u)
    {
        return core::MakeError(
            std::format("BattleDungeon.edf: count {} exceeds remaining {} bytes", count, r.Remaining()));
    }

    BattleDungeonTable result;
    result.entries_.reserve(count);
    result.byId_.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        BattleDungeonRecord rec;
        rec.dungeonId = r.ReadOr<std::uint32_t>();
        rec.flagA = r.ReadOr<std::uint8_t>();
        rec.flagB = r.ReadOr<std::uint8_t>();
        rec.flagC = r.ReadOr<std::uint8_t>();
        rec.param0 = r.ReadOr<std::uint32_t>();
        rec.param1 = r.ReadOr<std::uint32_t>();
        rec.param2 = r.ReadOr<std::uint32_t>();
        const std::uint8_t stageCount = r.ReadOr<std::uint8_t>();
        if (r.Failed())
        {
            return core::MakeError(std::format("BattleDungeon.edf: truncated header at entry {}", i));
        }
        if (static_cast<std::size_t>(stageCount) > r.Remaining() / 14u)
        {
            return core::MakeError(
                std::format("BattleDungeon.edf: stageCount {} exceeds remaining bytes at entry {}", stageCount, i));
        }
        rec.stages.reserve(stageCount);
        for (std::uint8_t s = 0; s < stageCount; ++s)
        {
            BattleDungeonStage stage;
            for (std::uint32_t& p : stage.params)
            {
                p = r.ReadOr<std::uint32_t>();
            }
            const std::uint16_t textLen = r.ReadOr<std::uint16_t>();
            const std::span<const std::uint8_t> textBytes = r.ReadBytes(textLen);
            if (r.Failed())
            {
                return core::MakeError(
                    std::format("BattleDungeon.edf: truncated stage {} in entry {}", s, i));
            }
            stage.description = FixedText(textBytes);
            rec.stages.push_back(stage);
        }
        result.byId_.try_emplace(rec.dungeonId, result.entries_.size());
        result.entries_.push_back(std::move(rec));
    }

    if (r.Remaining() != 0)
    {
        return core::MakeError(std::format("BattleDungeon.edf: {} unread trailing bytes", r.Remaining()));
    }
    return result;
}

std::optional<std::size_t> BattleDungeonTable::FindById(std::uint32_t dungeonId) const noexcept
{
    const auto it = byId_.find(dungeonId);
    return it != byId_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedBattleDungeonTable>> LoadBattleDungeonTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedBattleDungeonTable, BattleDungeonTable>(path);
}

// ============================================================================
// 2. CasteGradeTable (sub_5D5920, .c:384322-384414)
// ============================================================================
core::Result<CasteGradeTable> CasteGradeTable::Parse(std::span<const std::uint8_t> payload,
                                                     std::span<const std::uint8_t> ndPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < kGroupCount)
    {
        return core::MakeError(std::format("CasteGrade.edf: expected >= 3 exact record arrays, got {}",
                                           walk.blocks.size()));
    }

    CasteGradeTable result;
    const bool hasNd = !ndPayload.empty();
    core::ByteReader ndReader(ndPayload);

    for (std::size_t g = 0; g < kGroupCount; ++g)
    {
        const RecordArrayView& block = walk.blocks[g];
        if (hasNd)
        {
            const std::uint32_t ndCount = ndReader.ReadOr<std::uint32_t>();
            (void)ndReader.ReadOr<std::uint32_t>(); // stride
            if (ndReader.Failed() || ndCount != block.count)
            {
                return core::MakeError(
                    std::format("NDCasteGrade.edf: group {} count {} != {}", g, ndCount, block.count));
            }
        }
        result.groups_[g].reserve(block.count);
        for (std::uint32_t i = 0; i < block.count; ++i)
        {
            CasteGradeRow row;
            row.index = i;
            row.rawRow = block.Row(i);
            if (hasNd)
            {
                row.title = ndReader.ReadFixedString(32);
                if (ndReader.Failed())
                {
                    return core::MakeError(
                        std::format("NDCasteGrade.edf: truncated title at group {} row {}", g, i));
                }
            }
            else if (row.rawRow.size() >= 32)
            {
                row.title = FixedText(row.rawRow.subspan(0, 32));
            }
            result.groups_[g].push_back(row);
        }
    }
    return result;
}

core::Result<std::unique_ptr<LoadedCasteGradeTable>> LoadCasteGradeTable(const std::filesystem::path& path,
                                                                         const std::filesystem::path& ndPath)
{
    return LoadPairedEdf<LoadedCasteGradeTable, CasteGradeTable>(path, ndPath);
}

// ============================================================================
// 3. EventDropTable (sub_5D93B0, .c:385676-385705)
// ============================================================================
core::Result<EventDropTable> EventDropTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < 2)
    {
        return core::MakeError(
            std::format("EventDrop.edf: expected >= 2 exact record arrays, got {}", walk.blocks.size()));
    }
    EventDropTable result;
    const auto fill = [](const RecordArrayView& blk, std::vector<EventDropRow>& out)
    {
        out.reserve(blk.count);
        for (std::uint32_t i = 0; i < blk.count; ++i)
        {
            const GenericEdfRecordRow g = ReadGenericRow(blk.Row(i));
            out.push_back(EventDropRow{g.id, g.code, g.rawRow});
        }
    };
    fill(walk.blocks[0], result.schedules_);
    fill(walk.blocks[1], result.dropItems_);
    return result;
}

core::Result<std::unique_ptr<LoadedEventDropTable>> LoadEventDropTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedEventDropTable, EventDropTable>(path);
}

// ============================================================================
// 4. EventSoundTable (sub_5DA900, .c:386239-386268)
// ============================================================================
core::Result<EventSoundTable> EventSoundTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty() || walk.blocks[0].stride < 12)
    {
        return core::MakeError(std::format("EventSound.edf: expected exact record array with stride >= 12 (blocks={})",
                                           walk.blocks.size()));
    }
    EventSoundTable result;
    const RecordArrayView& block = walk.blocks[0];
    result.entries_.reserve(block.count);
    result.byEventCode_.reserve(block.count);
    for (std::uint32_t i = 0; i < block.count; ++i)
    {
        const std::span<const std::uint8_t> rowBytes = block.Row(i);
        core::ByteReader r(rowBytes);
        EventSoundEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.eventCode = r.ReadOr<std::uint32_t>();
        entry.soundId = r.ReadOr<std::uint32_t>();
        entry.rawRow = rowBytes;
        result.byEventCode_.try_emplace(entry.eventCode, result.entries_.size());
        result.entries_.push_back(entry);
    }
    return result;
}

std::optional<std::size_t> EventSoundTable::FindByEventCode(std::uint32_t eventCode) const noexcept
{
    const auto it = byEventCode_.find(eventCode);
    return it != byEventCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::uint32_t> EventSoundTable::FindSoundId(std::uint32_t eventCode) const noexcept
{
    const std::optional<std::size_t> idx = FindByEventCode(eventCode);
    return idx.has_value() ? std::optional<std::uint32_t>(entries_[*idx].soundId) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedEventSoundTable>> LoadEventSoundTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedEventSoundTable, EventSoundTable>(path);
}

// ============================================================================
// 5..8. ItemGradeUp (sub_5DD930), ItemRankUp (sub_5DDCD0),
//       ItemMagicEnchant (sub_5DF4A0), MinerGradeUp (sub_5DF760)
// ============================================================================
core::Result<ItemGradeUpTable> ItemGradeUpTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < kBlockCount)
    {
        return core::MakeError(
            std::format("ItemGradeUp.edf: expected >= 4 exact record arrays, got {}", walk.blocks.size()));
    }
    ItemGradeUpTable result;
    for (std::size_t b = 0; b < kBlockCount; ++b)
    {
        PopulateGenericVector(walk.blocks[b], result.blocks_[b]);
    }
    return result;
}

core::Result<ItemRankUpTable> ItemRankUpTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < kBlockCount)
    {
        return core::MakeError(
            std::format("ItemRankUp.edf: expected >= 2 exact record arrays, got {}", walk.blocks.size()));
    }
    ItemRankUpTable result;
    for (std::size_t b = 0; b < kBlockCount; ++b)
    {
        PopulateGenericVector(walk.blocks[b], result.blocks_[b]);
    }
    return result;
}

core::Result<ItemMagicEnchantTable> ItemMagicEnchantTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty())
    {
        return core::MakeError(
            std::format("ItemMagicEnchant.edf: expected >= 1 exact record array, got {}", walk.blocks.size()));
    }
    ItemMagicEnchantTable result;
    PopulateGenericVector(walk.blocks[0], result.entries_);
    return result;
}

core::Result<MinerGradeUpTable> MinerGradeUpTable::Parse(std::span<const std::uint8_t> payload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty())
    {
        return core::MakeError(
            std::format("MinerGradeUp.edf: expected >= 1 exact record array, got {}", walk.blocks.size()));
    }
    MinerGradeUpTable result;
    PopulateGenericVector(walk.blocks[0], result.entries_);
    return result;
}

core::Result<std::unique_ptr<LoadedItemGradeUpTable>> LoadItemGradeUpTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedItemGradeUpTable, ItemGradeUpTable>(path);
}

core::Result<std::unique_ptr<LoadedItemRankUpTable>> LoadItemRankUpTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedItemRankUpTable, ItemRankUpTable>(path);
}

core::Result<std::unique_ptr<LoadedItemMagicEnchantTable>> LoadItemMagicEnchantTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedItemMagicEnchantTable, ItemMagicEnchantTable>(path);
}

core::Result<std::unique_ptr<LoadedMinerGradeUpTable>> LoadMinerGradeUpTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedMinerGradeUpTable, MinerGradeUpTable>(path);
}

// ============================================================================
// 9. PatriarchEnchantTable (sub_5DFE30, sub_5E0110, .c:388532-388650)
// ============================================================================
core::Result<PatriarchEnchantTable> PatriarchEnchantTable::Parse(std::span<const std::uint8_t> payload,
                                                                 std::span<const std::uint8_t> ndPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < 2 || walk.blocks[0].stride < 52)
    {
        return core::MakeError(std::format(
            "PatriarchEnchant.edf: expected >= 2 exact record arrays (B00 stride >= 52), got {}", walk.blocks.size()));
    }

    const RecordArrayView& block0 = walk.blocks[0];
    const bool hasNd = !ndPayload.empty();
    core::ByteReader ndReader(ndPayload);
    if (hasNd)
    {
        const std::uint32_t ndCount = ndReader.ReadOr<std::uint32_t>();
        (void)ndReader.ReadOr<std::uint32_t>(); // stride
        if (ndReader.Failed() || ndCount != block0.count)
        {
            return core::MakeError(
                std::format("NDPatriarchEnchant.edf: count {} != {}", ndCount, block0.count));
        }
    }

    PatriarchEnchantTable result;
    result.enchants_.reserve(block0.count);
    for (std::uint32_t i = 0; i < block0.count; ++i)
    {
        const std::span<const std::uint8_t> rowBytes = block0.Row(i);
        core::ByteReader r(rowBytes);
        PatriarchEnchantEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.group = r.ReadOr<std::uint32_t>();
        entry.category = r.ReadOr<std::uint32_t>();
        entry.tier = r.ReadOr<std::uint32_t>();
        const std::string_view fallbackName = r.ReadFixedString(32);
        entry.effectValue = r.ReadOr<std::uint32_t>();
        entry.rawRow = rowBytes;
        if (hasNd)
        {
            entry.name = ndReader.ReadFixedString(32);
            if (ndReader.Failed())
            {
                return core::MakeError(std::format("NDPatriarchEnchant.edf: truncated name at row {}", i));
            }
        }
        if (entry.name.empty())
        {
            entry.name = fallbackName;
        }
        result.enchants_.push_back(entry);
    }
    PopulateGenericVector(walk.blocks[1], result.options_);
    return result;
}

core::Result<std::unique_ptr<LoadedPatriarchEnchantTable>> LoadPatriarchEnchantTable(
    const std::filesystem::path& path, const std::filesystem::path& ndPath)
{
    return LoadPairedEdf<LoadedPatriarchEnchantTable, PatriarchEnchantTable>(path, ndPath);
}

// ============================================================================
// 10. PeriodMissionTable (sub_5E0790, .c:388725-388812)
// ============================================================================
core::Result<PeriodMissionTable> PeriodMissionTable::Parse(std::span<const std::uint8_t> payload,
                                                           std::span<const std::uint8_t> ndPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.size() < 3)
    {
        return core::MakeError(
            std::format("PERIOD_MISSION.edf: expected >= 3 exact record arrays, got {}", walk.blocks.size()));
    }

    const RecordArrayView& missionBlock = walk.blocks[0];
    const bool hasNd = !ndPayload.empty();
    core::ByteReader ndReader(ndPayload);
    if (hasNd)
    {
        const std::uint32_t ndCount = ndReader.ReadOr<std::uint32_t>();
        if (ndReader.Failed() || ndCount != missionBlock.count)
        {
            return core::MakeError(
                std::format("NDPERIOD_MISSION.edf: count {} != {}", ndCount, missionBlock.count));
        }
    }

    PeriodMissionTable result;
    result.missions_.reserve(missionBlock.count);
    for (std::uint32_t i = 0; i < missionBlock.count; ++i)
    {
        const GenericEdfRecordRow g = ReadGenericRow(missionBlock.Row(i));
        PeriodMissionEntry entry;
        entry.id = g.id;
        entry.code = g.code;
        entry.rawRow = g.rawRow;
        if (hasNd)
        {
            (void)ndReader.ReadOr<std::uint32_t>(); // localized id
            entry.title = ndReader.ReadFixedString(64);
            const std::uint32_t descLen = ndReader.ReadOr<std::uint32_t>();
            const std::span<const std::uint8_t> descBytes = ndReader.ReadBytes(descLen);
            if (ndReader.Failed())
            {
                return core::MakeError(std::format("NDPERIOD_MISSION.edf: truncated entry {}", i));
            }
            entry.description = FixedText(descBytes);
        }
        result.missions_.push_back(entry);
    }

    PopulateGenericVector(walk.blocks[1], result.objectives_);
    PopulateGenericVector(walk.blocks[2], result.rewards_);
    return result;
}

core::Result<std::unique_ptr<LoadedPeriodMissionTable>> LoadPeriodMissionTable(const std::filesystem::path& path,
                                                                               const std::filesystem::path& ndPath)
{
    return LoadPairedEdf<LoadedPeriodMissionTable, PeriodMissionTable>(path, ndPath);
}

// ============================================================================
// 11. SpecialStoreTable (sub_5E4A40, .c:390710-390725)
// ============================================================================
core::Result<SpecialStoreTable> SpecialStoreTable::Parse(std::span<const std::uint8_t> payload)
{
    SpecialStoreTable result;
    if (payload.empty())
    {
        return result;
    }
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    if (!walk.consumedExactly || walk.blocks.empty())
    {
        return core::MakeError("SpecialStore.edf: invalid non-empty record array payload");
    }
    PopulateGenericVector(walk.blocks[0], result.entries_);
    return result;
}

core::Result<std::unique_ptr<LoadedSpecialStoreTable>> LoadSpecialStoreTable(const std::filesystem::path& path)
{
    return LoadSingleEdf<LoadedSpecialStoreTable, SpecialStoreTable>(path);
}
} // namespace synaptix::data
