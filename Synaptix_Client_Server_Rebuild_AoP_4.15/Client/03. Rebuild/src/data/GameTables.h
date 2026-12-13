#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"
#include "data/ItemTables.h"
#include "data/LocaleTexts.h"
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
// Character.edf (7 blocks) + NDCharacter.edf (4 blocks)
// Verified against RF_Online_415.bin.c:385510-385583 + live install EDFs.
// ============================================================================
struct CharacterClassEntry
{
    std::uint32_t id = 0;          // @0 (low byte = baseClassType 0..3, byte 1 = classGrade 0..3)
    std::uint32_t code = 0;        // @4 sequential class index (0..164)
    std::uint32_t icon = 0;        // @8 packedClassId (kept as 'icon' for legacy callers)
    std::uint8_t baseClassType = 0; // @0 (0=Warrior, 1=Ranger, 2=Spiritualist, 3=Specialist)
    std::uint8_t classGrade = 0;    // @1 (0=Base, 1=1st Lv30+, 2=2nd Lv40+, 3=Unused)
    std::uint8_t race = 0xFF;       // 0=Bellato, 1=Cora, 2=Accretia (from classCode[0])
    std::uint32_t iconIndex = 0;    // @76 UI class icon index
    std::array<std::uint32_t, 8> childClassIds{}; // @44..75 next-tier packedClassId (0xFFFFFFFF=none)
    std::string_view classCode;    // @12 char[32] (e.g. "BWB0")
    std::string_view name;         // NDCharacter B00 @0 char[32] (e.g. "Warrior")
    std::string_view description;  // NDCharacter B00 @32 char[1024]
};

struct MonsterCharacterEntry
{
    std::uint32_t id = 0;            // @0
    std::uint32_t modelCode = 0;     // @4 dwModelCode
    std::string_view name;           // NDCharacter B02 @0 char[32] (e.g. "Young Flym")
    std::uint8_t raceOrGrade = 0;    // @40
    std::uint8_t attribute = 0;      // @41
    std::uint8_t levelByte = 0;      // @42
    std::uint32_t maxHp = 0;         // @44 combat max HP
    std::uint32_t attackDelayMs = 0; // @48 attack delay ms
    float width = 0.0f;              // @56 fWidth / radius
    float scale = 1.0f;              // @64 fScale
    std::uint32_t defFc = 0;         // @76 defense force
    std::uint32_t attackRange = 0;   // @80 attack range / speed
    std::uint32_t mobGrade = 0;      // @216 monster grade / tier
    std::uint32_t level = 0;         // @220 u32 level
};

struct AnimusCharacterEntry
{
    std::uint32_t index = 0;       // Row index in B06 (0..647; type = index / 81)
    std::uint8_t level = 0;        // @0 (1..81)
    std::uint32_t maxHp = 0;       // @8
    std::uint32_t attackMin = 0;   // @16
    std::uint32_t attackMax = 0;   // @20
    float range = 0.0f;            // @88
    float scale = 1.0f;            // @96
};

struct CharacterGradeEntry
{
    std::uint32_t index = 0;
    std::array<std::uint32_t, 3> raceIconIds{};   // Character.edf B01 @100..111 (sub_5D6A40: Bel/Cor/Acc badge icons)
    std::array<std::string_view, 3> raceTitles{}; // NDCharacter B01 3 x char[32] (Bel/Cor/Acc)
};

struct CharacterActionEntry
{
    std::uint32_t id = 0;          // @0
    std::uint32_t code = 0;        // @4
    std::uint32_t iconIndex = 0;   // @8
    std::string_view name;         // NDCharacter B03 @0 char[32]
};

struct CharacterExpEntry
{
    std::uint32_t level = 0;       // Row index in B05 (0..80)
    double bellatoExp = 0.0;       // @0
    double coraExp = 0.0;          // @8
    double accretiaExp = 0.0;      // @16
};

// Character.edf B04 (324 rows = 4 base classes x 81 levels, 46B stride): per-level PT caps.
struct CharacterMasteryLimitEntry
{
    std::uint8_t level = 0;         // @0 (1..81)
    std::uint8_t meleePt = 1;       // @1
    std::uint8_t rangePt = 1;       // @2
    std::uint8_t specialPt = 1;     // @3 (Launcher/Unit/Animus/Special)
    std::uint8_t forcePt = 1;       // @4
    std::uint8_t shieldPt = 1;      // @5
    std::uint8_t defensePt = 1;     // @6
    std::uint8_t makeWeaponPt = 1;  // @7
    std::uint8_t makeArmorPt = 1;   // @8
    std::uint8_t makeBulletPt = 1;  // @9
    std::array<std::uint8_t, 24> forceMasteryCaps{}; // @10..33 (6 schools x 4 tiers)
    std::array<std::uint8_t, 4> meleeSkillCaps{};    // @34..37
    std::array<std::uint8_t, 4> rangeSkillCaps{};    // @38..41
};

// Views point into both decoded payloads, which must outlive this object (LoadCharacterTables owns both).
class CharacterTables
{
public:
    [[nodiscard]] static core::Result<CharacterTables> Parse(std::span<const std::uint8_t> charPayload,
                                                             std::span<const std::uint8_t> ndCharPayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return monsters_.size(); }
    [[nodiscard]] const MonsterCharacterEntry& Entry(std::size_t index) const noexcept { return monsters_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t modelCode) const noexcept;

    [[nodiscard]] std::size_t MonsterCount() const noexcept { return monsters_.size(); }
    [[nodiscard]] const MonsterCharacterEntry& Monster(std::size_t index) const noexcept { return monsters_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindMonsterById(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindMonsterByModel(std::uint32_t modelCode) const noexcept;

    [[nodiscard]] std::size_t ClassCount() const noexcept { return classes_.size(); }
    [[nodiscard]] const CharacterClassEntry& Class(std::size_t index) const noexcept { return classes_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindClassByCode(std::string_view classCode) const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindClassByNumericCode(std::uint32_t code) const noexcept;

    [[nodiscard]] std::size_t AnimusCount() const noexcept { return animus_.size(); }
    [[nodiscard]] const AnimusCharacterEntry& Animus(std::size_t index) const noexcept { return animus_[index]; }
    [[nodiscard]] const AnimusCharacterEntry* FindAnimus(std::uint8_t animusType, std::uint8_t level) const noexcept;

    [[nodiscard]] std::size_t GradeCount() const noexcept { return grades_.size(); }
    [[nodiscard]] const CharacterGradeEntry& Grade(std::size_t index) const noexcept { return grades_[index]; }

    [[nodiscard]] std::size_t ActionCount() const noexcept { return actions_.size(); }
    [[nodiscard]] const CharacterActionEntry& Action(std::size_t index) const noexcept { return actions_[index]; }

    [[nodiscard]] std::size_t MasteryLimitCount() const noexcept { return masteryLimitCount_; }
    [[nodiscard]] const CharacterMasteryLimitEntry* FindMasteryLimit(std::uint8_t baseClassType,
                                                                     std::uint8_t level) const noexcept;

    [[nodiscard]] std::size_t ExpCount() const noexcept { return expTable_.size(); }
    [[nodiscard]] const CharacterExpEntry& Exp(std::size_t level) const noexcept { return expTable_[level]; }

private:
    std::vector<CharacterClassEntry> classes_;
    std::vector<CharacterGradeEntry> grades_;
    std::vector<MonsterCharacterEntry> monsters_;
    std::vector<CharacterActionEntry> actions_;
    std::vector<CharacterMasteryLimitEntry> masteryLimits_;
    std::vector<CharacterExpEntry> expTable_;
    std::vector<AnimusCharacterEntry> animus_;
    std::unordered_map<std::uint32_t, std::size_t> monsterByModel_;
    std::unordered_map<std::uint32_t, std::size_t> monsterById_;
    std::unordered_map<std::uint32_t, std::size_t> classByNumericCode_;
    std::size_t masteryLimitCount_ = 0;
};

struct LoadedCharacterTables
{
    EdfDecoded character;
    EdfDecoded ndCharacter;
    CharacterTables table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedCharacterTables>> LoadCharacterTables(
    const std::filesystem::path& characterPath, const std::filesystem::path& ndCharacterPath);

// ============================================================================
// SkillForce.edf (5 blocks) + NDSkillForce.edf (5 blocks x 544B)
// Verified against RF_Online_415.bin.c:385284-385366 + live install EDFs.
// ============================================================================
enum class SkillForceGroup : std::uint8_t
{
    Force = 0,
    Skill = 1,
    ClassSkill = 2,
    BulletEffect = 3,
    PotionEffect = 4,
};
inline constexpr std::size_t kSkillForceGroupCount = 5;
inline constexpr std::size_t kSkillForceEffectSlotCount = 7;

// 40-byte mastery effect slot inside SkillForce.edf (@144 + 40*slot; sub_466380/466630/4666A0/466700).
struct SkillForceEffectSlot
{
    std::uint8_t effectCode = 0xFF;            // +0 (0xFF = unused)
    std::array<std::uint8_t, 7> levelFlags{};  // +1..7 per-mastery-level (1..7) flags/unit
    std::uint8_t effectKind = 0;               // +8 (sub_4666A0 @ +152)
    std::array<float, 7> levelValues{};        // +12..39 per-mastery-level (1..7) float values (sub_466700)

    [[nodiscard]] bool Active() const noexcept { return effectCode != 0xFF; }
};

struct SkillForceEntry
{
    SkillForceGroup group = SkillForceGroup::Force;
    std::uint32_t index = 0;                        // @0 dwIndex
    std::uint32_t code = 0;                         // @4 dwCode
    std::uint32_t iconIndex = 0;                    // @8 dwIconIdx
    std::uint8_t classIndex = 0;                    // @12 byClass
    std::uint8_t grade = 0;                         // @15 byGrade
    std::string_view masteryName;                   // @16 char[32] szMastName
    std::string_view name;                          // NDSkillForce @0 char[32] (fallback @112 char[32])
    std::array<SkillForceEffectSlot, kSkillForceEffectSlotCount> effects{}; // @144..423 (7 x 40B)
    std::array<std::uint32_t, 7> durationMs{};      // @424..451 7 x u32 (sub_466780)
    std::uint8_t raceMask = 0;                      // Bitmask from @452..456 u8[5] (sub_466BD0)
    std::array<std::uint8_t, 5> raceUsable{};       // Raw @452..456
    std::uint8_t targetClassLim = 0xFF;             // @460 (sub_466C40: 0xFF = any)
    std::uint8_t needType = 0;                      // @508
    std::uint16_t needHp = 0;                       // @510
    std::uint16_t needFp = 0;                       // @512 (sub_466CA0)
    std::uint16_t needSp = 0;                       // @514
    float actDelayMs = 0.0f;                        // @516 cooldown ms
    float range = 0.0f;                             // @520 range (0.0 = melee, sub_466600)
    std::string_view description;                   // NDSkillForce @32 char[512] (fallback @524 char[512])
    std::uint8_t effectType = 0;                    // @1036 VFX/effect class
    std::array<std::uint8_t, 12> weaponClassMask{}; // @1056..1067 (sub_466970)
};

class SkillForceTables
{
public:
    [[nodiscard]] static core::Result<SkillForceTables> Parse(std::span<const std::uint8_t> skillForcePayload,
                                                              std::span<const std::uint8_t> ndSkillForcePayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] std::size_t Count(SkillForceGroup group) const noexcept
    {
        return groups_[static_cast<std::size_t>(group) % kSkillForceGroupCount].count;
    }

    [[nodiscard]] const SkillForceEntry& Entry(std::size_t flatIndex) const noexcept { return entries_[flatIndex]; }
    [[nodiscard]] const SkillForceEntry& Entry(SkillForceGroup group, std::size_t localIndex) const noexcept
    {
        const GroupRange& range = groups_[static_cast<std::size_t>(group) % kSkillForceGroupCount];
        return entries_[range.offset + localIndex];
    }

    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t code) const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindByCode(SkillForceGroup group, std::uint32_t code) const noexcept;

private:
    struct GroupRange
    {
        std::size_t offset = 0;
        std::size_t count = 0;
    };

    std::vector<SkillForceEntry> entries_;
    std::array<GroupRange, kSkillForceGroupCount> groups_{};
    std::unordered_map<std::uint32_t, std::size_t> byCode_;
    std::array<std::unordered_map<std::uint32_t, std::size_t>, kSkillForceGroupCount> byGroupCode_;
};

struct LoadedSkillForceTables
{
    EdfDecoded skillForce;
    EdfDecoded ndSkillForce;
    SkillForceTables table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedSkillForceTables>> LoadSkillForceTables(
    const std::filesystem::path& skillForcePath, const std::filesystem::path& ndSkillForcePath);

// ============================================================================
// Store.edf (1 block: 2040B stride) + NDStore.edf
// Verified against RF_Online_415.bin.c:385398-385455 + live install EDFs.
// ============================================================================
inline constexpr std::size_t kStoreMaxItems = 200;

struct StoreItemRef
{
    std::uint32_t tableCode = 0; // Item.edf section index (0..43)
    std::uint32_t itemCode = 0;  // Item.edf dwCode (@4)
};

struct StoreEntry
{
    std::uint32_t index = 0;         // @0 dwIndex
    std::uint32_t storeCode = 0;     // @4 dwStoreCode
    std::uint8_t race = 0;           // @8 byRace (0=Bel, 1=Cor, 2=Acc)
    std::string_view npcLabel;       // NDStore.label (fallback @9 char[64])
    std::string_view storeName;      // NDStore.name (fallback @73 char[64])
    std::string_view npcCode;        // @137 char[32] (e.g. "03000")
    std::uint32_t currencyFlags = 0; // @208
    float scale = 1.0f;              // @212
    std::vector<StoreItemRef> items; // @216 count (<= 200), @220 items
    std::uint32_t npcModelCode = 0;  // @1820
    std::string_view description;    // NDStore.text
};

class StoreTables
{
public:
    [[nodiscard]] static core::Result<StoreTables> Parse(std::span<const std::uint8_t> storePayload,
                                                         std::span<const std::uint8_t> ndStorePayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return stores_.size(); }
    [[nodiscard]] const StoreEntry& Entry(std::size_t index) const noexcept { return stores_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t storeCode) const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindByNpcCode(std::string_view npcCode) const noexcept;

private:
    std::vector<StoreEntry> stores_;
    std::unordered_map<std::uint32_t, std::size_t> byStoreCode_;
};

struct LoadedStoreTables
{
    EdfDecoded store;
    EdfDecoded ndStore;
    StoreTables table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedStoreTables>> LoadStoreTables(
    const std::filesystem::path& storePath, const std::filesystem::path& ndStorePath);

// ============================================================================
// Quest.edf (12 blocks) + NDQuest.edf
// Verified against RF_Online_415.bin.c:389353-389420 + live install EDFs.
// ============================================================================
inline constexpr std::size_t kQuestEventBlockCount = 7;
inline constexpr std::size_t kQuestObjectiveSlots = 3;
inline constexpr std::size_t kQuestRewardItemSlots = 6;
inline constexpr std::size_t kQuestRaceOrderBlocks = 3;

struct QuestObjective
{
    std::int32_t actType = -1;               // +0 (255 / -1 = unused)
    std::uint32_t subCode = 0;               // +4
    std::uint32_t reqCode = 0;               // +8
    std::int32_t setVal = 0;                 // +12
    std::int32_t reqNum = 0;                 // +16
    std::uint32_t descTextIdA = 0xFFFFFFFFu; // +20 NDQuest text ID A
    std::uint32_t descTextIdB = 0xFFFFFFFFu; // +24 NDQuest text ID B
    std::string_view descTextA;              // Resolved via NDQuest
    std::string_view descTextB;              // Resolved via NDQuest

    [[nodiscard]] bool Active() const noexcept { return actType >= 0 && actType != 255; }
};

struct QuestRewardItem
{
    std::uint32_t tableCode = 0xFFFFFFFFu; // +0 (Item.edf table index 0..43; 255 / 0xFFFFFFFF = empty)
    std::uint32_t itemCode = 0xFFFFFFFFu;  // +4 (Item.edf dwCode @4)
    std::uint32_t count = 0;               // +8

    [[nodiscard]] bool Valid() const noexcept
    {
        return tableCode < 44 && itemCode != 0xFFFFFFFFu && count > 0 && count != 0xFFFFFFFFu;
    }
};

struct QuestEntry
{
    std::uint32_t id = 0;                                             // @0
    std::uint32_t questCode = 0;                                      // @4
    std::uint8_t limitLevel = 0;                                      // @8
    std::uint8_t questType = 0;                                       // @9
    std::uint8_t carry = 0;                                           // @10
    std::uint8_t race = 0xFF;                                         // @11
    std::uint32_t linkFlag = 0;                                       // @12
    std::array<QuestObjective, kQuestObjectiveSlots> objectives{};    // @16..111 (3 x 32B)
    double rewardExp = 0.0;                                           // @112
    std::uint32_t rewardDalant = 0;                                   // @120
    std::uint32_t rewardGold = 0;                                     // @124
    std::uint32_t rewardContribution = 0;                             // @128
    std::uint32_t rewardPvp = 0;                                      // @132
    std::array<QuestRewardItem, kQuestRewardItemSlots> rewardItems{}; // @136..207 (6 x 12B)
    std::uint32_t summaryTextId = 0xFFFFFFFFu;                        // @208
    std::uint32_t titleTextId = 0xFFFFFFFFu;                          // @212
    std::string_view title;                                           // Resolved via NDQuest
    std::string_view summary;                                         // Resolved via NDQuest
};

struct QuestItemEntry
{
    std::uint32_t id = 0;        // @0
    std::uint32_t code = 0;      // @4
    std::uint32_t modelCode = 0; // @8
    std::string_view name;       // NDQuest.itemNames (fallback @12 char[32])
};

struct QuestEventEntry
{
    std::uint32_t id = 0;               // @0
    std::uint32_t eventCode = 0;        // @4 (for B01 = NPC Store.edf storeCode)
    std::uint8_t raceFlag = 0xFF;       // @8
    std::uint32_t primaryQuestCode = 0; // @80 -> Quest.edf B07 questCode (node 0)
    std::uint32_t linkedQuestCode = 0;  // @84 -> follow-up questCode (node 0)
    std::array<std::uint32_t, 3> raceQuestCodes{}; // 3 x 108B race nodes @80, @188, @296 (Bel/Cor/Acc)
    std::array<std::uint8_t, 3> raceMinLevels{};   // Node condition type 0 op 2 (>= minLevel)
    std::array<std::uint8_t, 3> raceMaxLevels{};   // Node condition type 0 op 1 (<= maxLevel; 0=none)
};

class QuestTables
{
public:
    [[nodiscard]] static core::Result<QuestTables> Parse(std::span<const std::uint8_t> questPayload,
                                                         std::span<const std::uint8_t> ndQuestPayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return quests_.size(); }
    [[nodiscard]] const QuestEntry& Entry(std::size_t index) const noexcept { return quests_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t questCode) const noexcept;

    [[nodiscard]] std::size_t QuestItemCount() const noexcept { return questItems_.size(); }
    [[nodiscard]] const QuestItemEntry& QuestItem(std::size_t index) const noexcept { return questItems_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindQuestItemByCode(std::uint32_t code) const noexcept;

    [[nodiscard]] std::size_t EventCount(std::size_t block) const noexcept
    {
        return block < kQuestEventBlockCount ? eventBlocks_[block].size() : 0;
    }
    [[nodiscard]] const QuestEventEntry& Event(std::size_t block, std::size_t index) const noexcept
    {
        return eventBlocks_[block][index];
    }
    [[nodiscard]] std::vector<QuestEventEntry> FindEventsForQuest(std::uint32_t questCode) const;

    [[nodiscard]] std::span<const std::uint32_t> RaceQuestOrder(std::size_t raceIndex) const noexcept
    {
        return raceIndex < kQuestRaceOrderBlocks ? std::span<const std::uint32_t>(raceQuestOrders_[raceIndex])
                                                 : std::span<const std::uint32_t>{};
    }

    [[nodiscard]] std::size_t TextCount() const noexcept { return textById_.size(); }
    [[nodiscard]] std::string_view Text(std::uint32_t textId) const noexcept;

private:
    std::array<std::vector<QuestEventEntry>, kQuestEventBlockCount> eventBlocks_;
    std::vector<QuestEntry> quests_;
    std::vector<QuestItemEntry> questItems_;
    std::array<std::vector<std::uint32_t>, kQuestRaceOrderBlocks> raceQuestOrders_;
    std::unordered_map<std::uint32_t, std::size_t> byQuestCode_;
    std::unordered_map<std::uint32_t, std::size_t> questItemByCode_;
    std::unordered_map<std::uint32_t, std::string_view> textById_;
};

struct LoadedQuestTables
{
    EdfDecoded quest;
    EdfDecoded ndQuest;
    QuestTables table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedQuestTables>> LoadQuestTables(
    const std::filesystem::path& questPath, const std::filesystem::path& ndQuestPath);

// ============================================================================
// Item.edf Tables 44 (ItemMakeData, 104B) & 45 (ItemCombineData, 108B)
// Verified 1:1 against live Item.edf (1,220 Make + 103 Combine rows, 100% match).
// ============================================================================
inline constexpr std::uint32_t kItemMakeTableIndex = 44;
inline constexpr std::uint32_t kItemCombineTableIndex = 45;
inline constexpr std::size_t kItemRecipeMaxMaterials = 5;

enum class ItemRecipeKind : std::uint8_t
{
    Make = 0,    // Item.edf table 44 (ItemMakeData)
    Combine = 1, // Item.edf table 45 (ItemCombineData)
};

struct ItemRecipeMaterial
{
    std::uint8_t tableIndex = 0xFF; // Item.edf section index (0..43; 0xFF = unused)
    std::uint32_t rowIndex = 0;     // Row index within tableIndex
    std::uint32_t itemCode = 0;     // Item.edf dwCode (@4)
    std::uint32_t count = 0;        // Required material quantity
};

struct ItemRecipeEntry
{
    ItemRecipeKind kind = ItemRecipeKind::Make;
    std::uint32_t id = 0;              // @0
    std::uint32_t outputTable = 0;     // Item.edf section index (0..43)
    std::uint32_t outputRowIndex = 0;  // Row index within outputTable
    std::uint32_t outputItemCode = 0;  // Output item dwCode (@4)
    std::uint32_t outputModelCode = 0; // Make @16; resolved from ItemTables for Combine
    std::uint32_t outputIconIndex = 0; // Make @20; resolved from ItemTables for Combine
    std::uint32_t fee = 0;             // Combine @20 (0 for Make)
    std::uint8_t raceMask = 0;         // Bitmask packed from @24..28 raceUsable[5] (BM,BF,CM,CF,Acc)
    std::array<std::uint8_t, 5> raceUsable{};
    std::uint8_t makeToolType = 0;     // Make @29 (0 for Combine)
    std::uint8_t materialCount = 0;    // Valid slots in materials[0..materialCount-1] (<= 5)
    std::array<ItemRecipeMaterial, kItemRecipeMaxMaterials> materials{};
};

[[nodiscard]] std::vector<ItemRecipeEntry> ParseItemRecipes(const ItemTables& tables);

// ============================================================================
// Exp.edf (locale folder): [u32 rows][u32 cols=5][u32 stride=260] -> {u32 idx, 4 x char[64]}
// ============================================================================
struct ExpTableEntry
{
    std::uint32_t level = 0;
    std::uint64_t bellatoExp = 0;
    std::uint64_t coraExp = 0;
    std::uint64_t accretiaExp = 0;
};

class ExpTable
{
public:
    [[nodiscard]] static core::Result<ExpTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const ExpTableEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] const ExpTableEntry* FindByLevel(std::uint32_t level) const noexcept;

private:
    std::vector<ExpTableEntry> entries_;
};

struct LoadedExpTable
{
    EdfDecoded edf;
    ExpTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedExpTable>> LoadExpTable(const std::filesystem::path& path);

// ============================================================================
// PlayerCharacter.edf (sub_5D7EB0): 1 block, 5 x 72B race/sex base presets (BM, BF, CM, CF, Acc)
// ============================================================================
struct PlayerCharacterEntry
{
    std::uint32_t raceSexIndex = 0;  // @0 (0=BM, 1=BF, 2=CM, 3=CF, 4=Acc)
    std::uint32_t modelCode = 0;     // @4
    std::uint32_t baseColorA = 0;    // @8
    std::uint32_t baseColorB = 0;    // @12
    float width = 0.0f;              // @48
    float height = 0.0f;             // @52
    float attackRange = 0.0f;        // @56
    float moveSpeed = 0.0f;          // @60
    float scaleA = 0.5f;             // @64
    float scaleB = 0.5f;             // @68
};

class PlayerCharacterTable
{
public:
    [[nodiscard]] static core::Result<PlayerCharacterTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const PlayerCharacterEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] const PlayerCharacterEntry* FindByRaceSex(std::uint32_t raceSexIndex) const noexcept;

private:
    std::vector<PlayerCharacterEntry> entries_;
};

struct LoadedPlayerCharacterTable
{
    EdfDecoded edf;
    PlayerCharacterTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedPlayerCharacterTable>> LoadPlayerCharacterTable(
    const std::filesystem::path& path);

// ============================================================================
// ItemSetEffect.edf (sub_5E4850): 1 block, 216B stride (set items + bonus effects)
// ============================================================================
inline constexpr std::size_t kItemSetMaxItems = 12;
inline constexpr std::size_t kItemSetMaxEffects = 8;

struct ItemSetMemberRef
{
    std::uint32_t tableCode = 0xFFFFFFFFu;
    std::uint32_t itemCode = 0xFFFFFFFFu;

    [[nodiscard]] bool Valid() const noexcept { return tableCode < 44 && itemCode != 0xFFFFFFFFu; }
};

struct ItemSetBonusEffect
{
    std::uint32_t effectCode = 0;
    float value = 0.0f;
};

struct ItemSetEffectEntry
{
    std::uint32_t id = 0;                                            // @0
    std::uint32_t setCode = 0;                                       // @4
    std::uint8_t raceMask = 0;                                       // @8..12 u8[5]
    std::array<std::uint8_t, 5> raceUsable{};
    std::uint32_t itemCount = 0;                                     // @16
    std::array<ItemSetMemberRef, kItemSetMaxItems> items{};          // @20..115 (12 x 8B)
    std::array<std::uint8_t, kItemSetMaxEffects> thresholds{};       // @116..123 required equipped piece count
    std::array<ItemSetBonusEffect, kItemSetMaxEffects> effects{};    // @152..215 (8 x 8B)
};

struct ActiveSetBonus
{
    std::uint32_t setCode = 0;
    std::uint32_t equippedCount = 0;
    std::uint32_t effectCode = 0;
    float value = 0.0f;
};

class ItemSetEffectTable
{
public:
    [[nodiscard]] static core::Result<ItemSetEffectTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const ItemSetEffectEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t setCode) const noexcept;
    [[nodiscard]] std::vector<ActiveSetBonus> EvaluateActiveBonuses(
        std::span<const ItemSetMemberRef> equippedItems) const;

private:
    std::vector<ItemSetEffectEntry> entries_;
    std::unordered_map<std::uint32_t, std::size_t> bySetCode_;
};

struct LoadedItemSetEffectTable
{
    EdfDecoded edf;
    ItemSetEffectTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemSetEffectTable>> LoadItemSetEffectTable(
    const std::filesystem::path& path);

// ============================================================================
// ItemTimer.edf (sub_5E4CA0): 1 block, 24B stride (timed/expiring items)
// ============================================================================
struct ItemTimerEntry
{
    std::uint32_t id = 0;          // @0
    std::uint32_t code = 0;        // @4
    std::uint32_t tableCode = 0;   // @8
    std::uint32_t itemCode = 0;    // @12
    std::uint32_t timerType = 0;   // @16
    std::uint32_t durationSec = 0; // @20
};

class ItemTimerTable
{
public:
    [[nodiscard]] static core::Result<ItemTimerTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const ItemTimerEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByItem(std::uint32_t tableCode, std::uint32_t itemCode) const noexcept;

private:
    std::vector<ItemTimerEntry> entries_;
    std::unordered_map<std::uint64_t, std::size_t> byItemKey_;
};

struct LoadedItemTimerTable
{
    EdfDecoded edf;
    ItemTimerTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemTimerTable>> LoadItemTimerTable(const std::filesystem::path& path);

// ============================================================================
// itemcash.edf + NDItemCash.edf (sub_5D5610): 64B cash item + 4B cash price
// ============================================================================
struct ItemCashEntry
{
    std::uint32_t id = 0;        // @0
    std::uint32_t cashCode = 0;  // @4
    std::uint32_t tableCode = 0; // @8
    std::uint32_t itemCode = 0;  // @12
    std::uint32_t cashPrice = 0; // NDItemCash @0 (patched into @16 at runtime)
    std::uint32_t category = 0;  // @20
    std::uint32_t flags = 0;     // @24
};

class ItemCashTable
{
public:
    [[nodiscard]] static core::Result<ItemCashTable> Parse(std::span<const std::uint8_t> cashPayload,
                                                           std::span<const std::uint8_t> ndCashPayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const ItemCashEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::uint32_t cashCode) const noexcept;

private:
    std::vector<ItemCashEntry> entries_;
    std::unordered_map<std::uint32_t, std::size_t> byCashCode_;
};

struct LoadedItemCashTable
{
    EdfDecoded cash;
    EdfDecoded ndCash;
    ItemCashTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemCashTable>> LoadItemCashTable(
    const std::filesystem::path& cashPath, const std::filesystem::path& ndCashPath);

// ============================================================================
// ItemCombine.edf (sub_509D30 / sub_5DAB90): 2 blocks (B00 124B recipes, B01 1208B output pools)
// Zero-copy view-backed reader (views point into decoded payload owned by LoadedItemCombineTable).
// ============================================================================
inline constexpr std::size_t kItemCombinePoolMaxOutputs = 100;

struct ItemCombineRecipeRow
{
    bool valid = false;
    std::uint32_t id = 0;              // @0
    std::uint32_t active = 0;          // @4
    std::uint32_t combineFee = 0;      // @8
    std::uint8_t raceMask = 0;         // @12..16 u8[5]
    std::uint32_t inputCount = 0;      // @32
    std::uint32_t primaryMatTable = 0; // @40
    std::uint32_t primaryMatCode = 0;  // @48
    std::uint32_t primaryMatCount = 0; // @52
    std::uint32_t outputPoolIndex = 0; // @120 -> indexes B01
};

struct ItemCombineOutputRef
{
    std::uint32_t tableCode = 0xFFFFFFFFu;
    std::uint32_t rowIndex = 0;
    std::uint32_t itemCode = 0xFFFFFFFFu;

    [[nodiscard]] bool Valid() const noexcept { return tableCode < 44 && itemCode != 0xFFFFFFFFu; }
};

struct ItemCombineOutputPool
{
    bool valid = false;
    std::uint32_t id = 0;         // @0
    std::uint32_t outputCount = 0; // @4 (<= 100)
    std::vector<ItemCombineOutputRef> outputs;
};

class ItemCombineTable
{
public:
    [[nodiscard]] static core::Result<ItemCombineTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t RecipeCount() const noexcept { return recipes_.count; }
    [[nodiscard]] ItemCombineRecipeRow Recipe(std::uint32_t index) const noexcept;
    [[nodiscard]] std::size_t PoolCount() const noexcept { return pools_.count; }
    [[nodiscard]] ItemCombineOutputPool Pool(std::uint32_t index) const;

private:
    RecordArrayView recipes_;
    RecordArrayView pools_;
};

struct LoadedItemCombineTable
{
    EdfDecoded edf;
    ItemCombineTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemCombineTable>> LoadItemCombineTable(
    const std::filesystem::path& path);

// ============================================================================
// ItemPremium.edf (sub_5E0530): 1 block, 328B stride
// ============================================================================
struct ItemPremiumEntry
{
    std::uint32_t id = 0;     // @0
    std::uint32_t active = 0; // @4
    std::uint32_t primaryItemCode = 0; // @60
};

class ItemPremiumTable
{
public:
    [[nodiscard]] static core::Result<ItemPremiumTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const ItemPremiumEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }

private:
    std::vector<ItemPremiumEntry> entries_;
};

struct LoadedItemPremiumTable
{
    EdfDecoded edf;
    ItemPremiumTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedItemPremiumTable>> LoadItemPremiumTable(
    const std::filesystem::path& path);

// ============================================================================
// MsgEvent.edf + NDMsgEvent.edf (sub_5D9740): 2628B + 2560B broadcast event messages
// ============================================================================
struct MsgEventEntry
{
    std::string_view eventCode; // @0 char[64] (e.g. "event01")
    std::string_view message;   // NDMsgEvent @0 char[2560]
};

class MsgEventTable
{
public:
    [[nodiscard]] static core::Result<MsgEventTable> Parse(std::span<const std::uint8_t> msgPayload,
                                                           std::span<const std::uint8_t> ndMsgPayload = {});

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const MsgEventEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::string_view eventCode) const noexcept;

private:
    std::vector<MsgEventEntry> entries_;
};

struct LoadedMsgEventTable
{
    EdfDecoded msg;
    EdfDecoded ndMsg;
    MsgEventTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedMsgEventTable>> LoadMsgEventTable(
    const std::filesystem::path& msgPath, const std::filesystem::path& ndMsgPath);

// ============================================================================
// EventShip.edf (7 blocks) + NDEventShip.edf (sub_5D9FA0)
// ============================================================================
struct EventShipRoute
{
    std::uint32_t index = 0;
    std::string_view name;
};

struct EventShipTimetableSlot
{
    std::uint32_t index = 0;
    std::uint32_t value1 = 0;
    std::uint32_t value2 = 0;
    std::uint32_t value3 = 0;
};

class EventShipTable
{
public:
    [[nodiscard]] static core::Result<EventShipTable> Parse(std::span<const std::uint8_t> shipPayload,
                                                            std::span<const std::uint8_t> ndShipPayload = {});

    [[nodiscard]] std::size_t ScheduleCount() const noexcept { return scheduleCount_; }
    [[nodiscard]] std::size_t RouteCount(std::size_t raceIndex) const noexcept
    {
        return raceIndex < 3 ? routes_[raceIndex].size() : 0;
    }
    [[nodiscard]] const EventShipRoute& Route(std::size_t raceIndex, std::size_t index) const noexcept
    {
        return routes_[raceIndex][index];
    }
    [[nodiscard]] std::size_t TimetableCount(std::size_t raceIndex) const noexcept
    {
        return raceIndex < 3 ? timetables_[raceIndex].size() : 0;
    }
    [[nodiscard]] const EventShipTimetableSlot& Timetable(std::size_t raceIndex, std::size_t index) const noexcept
    {
        return timetables_[raceIndex][index];
    }
    [[nodiscard]] std::size_t TextCount() const noexcept { return texts_.size(); }
    [[nodiscard]] const EventShipText& Text(std::size_t index) const noexcept { return texts_[index]; }

private:
    std::size_t scheduleCount_ = 0;
    std::array<std::vector<EventShipRoute>, 3> routes_;
    std::array<std::vector<EventShipTimetableSlot>, 3> timetables_;
    std::vector<EventShipText> texts_;
};

struct LoadedEventShipTable
{
    EdfDecoded ship;
    EdfDecoded ndShip;
    EventShipTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedEventShipTable>> LoadEventShipTable(
    const std::filesystem::path& shipPath, const std::filesystem::path& ndShipPath);

// ============================================================================
// PcRoom.edf (locale folder): 1 block, 360B stride
// ============================================================================
struct PcRoomEntry
{
    std::uint32_t id = 0;              // @0
    std::uint32_t active = 0;          // @4
    std::string_view label;            // @8 char[32]
    std::uint32_t primaryItemCode = 0; // @92
};

class PcRoomTable
{
public:
    [[nodiscard]] static core::Result<PcRoomTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] const PcRoomEntry& Entry(std::size_t index) const noexcept { return entries_[index]; }

private:
    std::vector<PcRoomEntry> entries_;
};

struct LoadedPcRoomTable
{
    EdfDecoded edf;
    PcRoomTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedPcRoomTable>> LoadPcRoomTable(const std::filesystem::path& path);
} // namespace synaptix::data
