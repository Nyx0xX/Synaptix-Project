#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"
#include "data/RecordArray.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::data
{
// ============================================================================
// 1. BattleDungeon.edf (RF_Online_415 sub_5CC380, .c:379047-379158)
// ============================================================================
struct BattleDungeonStage
{
    std::array<std::uint32_t, 3> params{}; // 12B stage metadata
    std::string_view description;          // u16 len + char[len]
};

struct BattleDungeonRecord
{
    std::uint32_t dungeonId = 0; // @+0
    std::uint8_t flagA = 0;      // @+12
    std::uint8_t flagB = 0;      // @+13
    std::uint8_t flagC = 0;      // @+14
    std::uint32_t param0 = 0;    // @+16
    std::uint32_t param1 = 0;    // @+20
    std::uint32_t param2 = 0;    // @+24
    std::vector<BattleDungeonStage> stages;
};

class BattleDungeonTable
{
public:
    [[nodiscard]] static core::Result<BattleDungeonTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const BattleDungeonRecord& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindById(std::uint32_t dungeonId) const noexcept;

private:
    std::vector<BattleDungeonRecord> entries_;
    std::unordered_map<std::uint32_t, std::size_t> byId_;
};

struct LoadedBattleDungeonTable
{
    EdfDecoded edf;
    BattleDungeonTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedBattleDungeonTable>> LoadBattleDungeonTable(
    const std::filesystem::path& path);

// ============================================================================
// 2. CasteGrade.edf + NDCasteGrade[W].edf (RF_Online_415 sub_5D5920, .c:384322-384414)
// 3 sequential RecordArray blocks + 3 localized char[32] name blocks.
// ============================================================================
struct CasteGradeRow
{
    std::uint32_t index = 0;
    std::string_view title;                // NDCasteGrade[W] char[32] (fallback row @0 char[32])
    std::span<const std::uint8_t> rawRow;
};

class CasteGradeTable
{
public:
    static constexpr std::size_t kGroupCount = 3;

    [[nodiscard]] static core::Result<CasteGradeTable> Parse(std::span<const std::uint8_t> payload,
                                                             std::span<const std::uint8_t> ndPayload = {});

    [[nodiscard]] std::size_t GroupCount() const noexcept { return kGroupCount; }
    [[nodiscard]] std::size_t Count(std::size_t group) const noexcept
    {
        return group < kGroupCount ? groups_[group].size() : 0;
    }
    [[nodiscard]] const CasteGradeRow& Entry(std::size_t group, std::size_t index) const noexcept
    {
        return groups_[group][index];
    }

private:
    std::array<std::vector<CasteGradeRow>, kGroupCount> groups_;
};

struct LoadedCasteGradeTable
{
    EdfDecoded edf;
    EdfDecoded ndEdf;
    CasteGradeTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedCasteGradeTable>> LoadCasteGradeTable(
    const std::filesystem::path& path, const std::filesystem::path& ndPath = {});

// ============================================================================
// 3. EventDrop.edf (RF_Online_415 sub_5D93B0, .c:385676-385705): 2 RecordArray blocks
// ============================================================================
struct EventDropRow
{
    std::uint32_t id = 0;
    std::uint32_t code = 0;
    std::span<const std::uint8_t> rawRow;
};

class EventDropTable
{
public:
    [[nodiscard]] static core::Result<EventDropTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t ScheduleCount() const noexcept { return schedules_.size(); }
    [[nodiscard]] const EventDropRow& Schedule(std::size_t index) const noexcept { return schedules_[index]; }
    [[nodiscard]] std::size_t DropItemCount() const noexcept { return dropItems_.size(); }
    [[nodiscard]] const EventDropRow& DropItem(std::size_t index) const noexcept { return dropItems_[index]; }

private:
    std::vector<EventDropRow> schedules_;
    std::vector<EventDropRow> dropItems_;
};

struct LoadedEventDropTable
{
    EdfDecoded edf;
    EventDropTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedEventDropTable>> LoadEventDropTable(const std::filesystem::path& path);

// ============================================================================
// 4. EventSound.edf (RF_Online_415 sub_5DA900, .c:386239-386268): 1 RecordArray block
// ============================================================================
struct EventSoundEntry
{
    std::uint32_t id = 0;         // @0
    std::uint32_t eventCode = 0;  // @4
    std::uint32_t soundId = 0;    // @8
    std::span<const std::uint8_t> rawRow;
};

class EventSoundTable
{
public:
    [[nodiscard]] static core::Result<EventSoundTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const EventSoundEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByEventCode(std::uint32_t eventCode) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> FindSoundId(std::uint32_t eventCode) const noexcept;

private:
    std::vector<EventSoundEntry> entries_;
    std::unordered_map<std::uint32_t, std::size_t> byEventCode_;
};

struct LoadedEventSoundTable
{
    EdfDecoded edf;
    EventSoundTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedEventSoundTable>> LoadEventSoundTable(
    const std::filesystem::path& path);

// ============================================================================
// 5..8. Upgrade / Enchant RecordArray Tables:
//   - ItemGradeUp.edf    (sub_5DD930, .c:387613-387640: 4 blocks)
//   - ItemRankUp.edf     (sub_5DDCD0, .c:387688-387715: 2 blocks)
//   - ItemMagicEnchant.edf (sub_5DF4A0, .c:388330-388346: 1 block)
//   - MinerGradeUp.edf   (sub_5DF760, .c:388367-388394: 1 block)
// ============================================================================
struct GenericEdfRecordRow
{
    std::uint32_t id = 0;
    std::uint32_t code = 0;
    std::span<const std::uint8_t> rawRow;
};

class ItemGradeUpTable
{
public:
    static constexpr std::size_t kBlockCount = 4;

    [[nodiscard]] static core::Result<ItemGradeUpTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t BlockCount() const noexcept { return kBlockCount; }
    [[nodiscard]] std::size_t Count(std::size_t block) const noexcept
    {
        return block < kBlockCount ? blocks_[block].size() : 0;
    }
    [[nodiscard]] const GenericEdfRecordRow& Entry(std::size_t block, std::size_t index) const noexcept
    {
        return blocks_[block][index];
    }

private:
    std::array<std::vector<GenericEdfRecordRow>, kBlockCount> blocks_;
};

class ItemRankUpTable
{
public:
    static constexpr std::size_t kBlockCount = 2;

    [[nodiscard]] static core::Result<ItemRankUpTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t BlockCount() const noexcept { return kBlockCount; }
    [[nodiscard]] std::size_t Count(std::size_t block) const noexcept
    {
        return block < kBlockCount ? blocks_[block].size() : 0;
    }
    [[nodiscard]] const GenericEdfRecordRow& Entry(std::size_t block, std::size_t index) const noexcept
    {
        return blocks_[block][index];
    }

private:
    std::array<std::vector<GenericEdfRecordRow>, kBlockCount> blocks_;
};

class ItemMagicEnchantTable
{
public:
    [[nodiscard]] static core::Result<ItemMagicEnchantTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Entry(std::size_t index) const noexcept { return entries_[index]; }

private:
    std::vector<GenericEdfRecordRow> entries_;
};

class MinerGradeUpTable
{
public:
    [[nodiscard]] static core::Result<MinerGradeUpTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Entry(std::size_t index) const noexcept { return entries_[index]; }

private:
    std::vector<GenericEdfRecordRow> entries_;
};

struct LoadedItemGradeUpTable
{
    EdfDecoded edf;
    ItemGradeUpTable table;
};
struct LoadedItemRankUpTable
{
    EdfDecoded edf;
    ItemRankUpTable table;
};
struct LoadedItemMagicEnchantTable
{
    EdfDecoded edf;
    ItemMagicEnchantTable table;
};
struct LoadedMinerGradeUpTable
{
    EdfDecoded edf;
    MinerGradeUpTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemGradeUpTable>> LoadItemGradeUpTable(
    const std::filesystem::path& path);
[[nodiscard]] core::Result<std::unique_ptr<LoadedItemRankUpTable>> LoadItemRankUpTable(
    const std::filesystem::path& path);
[[nodiscard]] core::Result<std::unique_ptr<LoadedItemMagicEnchantTable>> LoadItemMagicEnchantTable(
    const std::filesystem::path& path);
[[nodiscard]] core::Result<std::unique_ptr<LoadedMinerGradeUpTable>> LoadMinerGradeUpTable(
    const std::filesystem::path& path);

// ============================================================================
// 9. PatriarchEnchant.edf + NDPatriarchEnchant.edf (sub_5DFE30, sub_5E0110, .c:388532-388650)
// 2 RecordArray blocks + localized char[32] patched into B00 @16.
// ============================================================================
struct PatriarchEnchantEntry
{
    std::uint32_t id = 0;          // @0
    std::uint32_t group = 0;       // @4 (0 = root/category header, >= 1 = group index)
    std::uint32_t category = 0;    // @8
    std::uint32_t tier = 0;        // @12
    std::string_view name;         // NDPatriarchEnchant char[32] (fallback @16 char[32])
    std::uint32_t effectValue = 0; // @48
    std::span<const std::uint8_t> rawRow;
};

class PatriarchEnchantTable
{
public:
    [[nodiscard]] static core::Result<PatriarchEnchantTable> Parse(std::span<const std::uint8_t> payload,
                                                                   std::span<const std::uint8_t> ndPayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return enchants_.size(); }
    [[nodiscard]] const PatriarchEnchantEntry& Entry(std::size_t index) const noexcept { return enchants_[index]; }
    [[nodiscard]] std::size_t OptionCount() const noexcept { return options_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Option(std::size_t index) const noexcept { return options_[index]; }

private:
    std::vector<PatriarchEnchantEntry> enchants_;
    std::vector<GenericEdfRecordRow> options_;
};

struct LoadedPatriarchEnchantTable
{
    EdfDecoded edf;
    EdfDecoded ndEdf;
    PatriarchEnchantTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedPatriarchEnchantTable>> LoadPatriarchEnchantTable(
    const std::filesystem::path& path, const std::filesystem::path& ndPath = {});

// ============================================================================
// 10. PERIOD_MISSION.edf + NDPERIOD_MISSION.edf (sub_5E0790, .c:388725-388812)
// 3 RecordArray blocks + localized [u32 count] x { u32 id, char[64] title, u32 descLen, char[descLen] }.
// ============================================================================
struct PeriodMissionEntry
{
    std::uint32_t id = 0;
    std::uint32_t code = 0;
    std::string_view title;       // NDPERIOD_MISSION char[64]
    std::string_view description; // NDPERIOD_MISSION u32 len + char[len]
    std::span<const std::uint8_t> rawRow;
};

class PeriodMissionTable
{
public:
    [[nodiscard]] static core::Result<PeriodMissionTable> Parse(std::span<const std::uint8_t> payload,
                                                                std::span<const std::uint8_t> ndPayload = {});

    [[nodiscard]] std::size_t MissionCount() const noexcept { return missions_.size(); }
    [[nodiscard]] const PeriodMissionEntry& Mission(std::size_t index) const noexcept { return missions_[index]; }
    [[nodiscard]] std::size_t ObjectiveCount() const noexcept { return objectives_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Objective(std::size_t index) const noexcept { return objectives_[index]; }
    [[nodiscard]] std::size_t RewardCount() const noexcept { return rewards_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Reward(std::size_t index) const noexcept { return rewards_[index]; }

private:
    std::vector<PeriodMissionEntry> missions_;
    std::vector<GenericEdfRecordRow> objectives_;
    std::vector<GenericEdfRecordRow> rewards_;
};

struct LoadedPeriodMissionTable
{
    EdfDecoded edf;
    EdfDecoded ndEdf;
    PeriodMissionTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedPeriodMissionTable>> LoadPeriodMissionTable(
    const std::filesystem::path& path, const std::filesystem::path& ndPath = {});

// ============================================================================
// 11. SpecialStore.edf (RF_Online_415 sub_5E4A40, .c:390710-390725)
// Accepts validated container payloads (empty stub or >= 1 RecordArray block).
// ============================================================================
class SpecialStoreTable
{
public:
    [[nodiscard]] static core::Result<SpecialStoreTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const GenericEdfRecordRow& Entry(std::size_t index) const noexcept { return entries_[index]; }

private:
    std::vector<GenericEdfRecordRow> entries_;
};

struct LoadedSpecialStoreTable
{
    EdfDecoded edf;
    SpecialStoreTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedSpecialStoreTable>> LoadSpecialStoreTable(
    const std::filesystem::path& path);
} // namespace synaptix::data
