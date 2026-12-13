#pragma once

#include "core/MathTypes.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/RpgSystems.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::world
{
struct ClassProgressionState
{
    std::uint16_t currentClassCode = 0;
    std::uint16_t baseClassCode = 0;
    std::array<std::uint16_t, 3> classHistory{};
    std::vector<std::uint16_t> offeredClasses;
    std::uint32_t classBonusPoints = 0;
    std::uint32_t skillResetCount = 0;
    std::uint32_t classInitFee = 0;
    bool classChangePromptPending = false;
    std::uint8_t pvpGrade = 0;
    std::uint16_t pvpRank = 0;
    std::uint32_t pvpKills = 0;
    std::uint32_t pvpDeaths = 0;
    double pvpPoints = 0.0;
    double contributionPoints = 0.0;
    std::array<std::int16_t, 4> elementalResists{};
    std::array<std::uint32_t, 3> specialPoints{};
    std::uint8_t lastErrorCode = 0;
};

struct NpcLimitedStockEntry
{
    std::uint16_t storeIndex = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t remainingStock = 0;
    std::uint32_t maxStock = 0;
    std::uint64_t priceDalant = 0;
};

struct BagAndStoreWave4State
{
    std::uint8_t unlockedBags = 1; // 1..5 (20..100 slots)
    bool autoLootEnabled = false;
    std::uint32_t autoLootTableMask = 0xFFFFFFFFu;
    std::vector<std::uint16_t> autoLootBlacklist;
    std::vector<NpcLimitedStockEntry> limitedStocks;
    std::uint32_t exchangeDalantPerGold = 1000u;
    std::uint8_t exchangeTaxPercent = 5u;
    std::uint32_t exchangeCount = 0;
    std::uint8_t lastErrorCode = 0;

    [[nodiscard]] std::uint8_t UnlockedSlotCount() const noexcept
    {
        return static_cast<std::uint8_t>(std::min<std::uint8_t>(unlockedBags, kBagCount) * kSlotsPerBag);
    }
};

struct NpcOfferedQuest
{
    std::uint32_t questCode = 0;
    std::uint16_t questIndex = 0;
    std::uint8_t questType = 0;
    std::uint32_t timeLimitSec = 0;
    std::vector<std::uint16_t> rewardChoices;
};

struct TimedQuestTimer
{
    std::uint16_t questIndex = 0;
    float remainingSec = 0.0f;
    bool expired = false;
};

struct QuestJournalWave4State
{
    std::vector<NpcOfferedQuest> offeredQuests;
    std::vector<TimedQuestTimer> timedQuests;
    std::uint16_t lastCompletedQuestIndex = 0;
    std::uint8_t selectedRewardChoice = 0;
    std::uint32_t givenUpQuestCount = 0;
    std::uint8_t lastErrorCode = 0;
};

struct GuildBattleState
{
    bool active = false;
    bool scrambled = false;
    std::uint16_t mapCode = 0;
    std::string opponentGuildName;
    std::uint32_t selfScore = 0;
    std::uint32_t opponentScore = 0;
    float remainingSec = 0.0f;
    std::int8_t result = 0; // 0=none/draw, 1=win, -1=loss
};

struct GuildElectionCandidate
{
    std::uint32_t serial = 0;
    std::string name;
    std::uint32_t votes = 0;
};

struct GuildBulletinPost
{
    std::uint32_t postId = 0;
    std::string author;
    std::string message;
};

struct GuildRoomState
{
    bool entered = false;
    std::uint16_t roomType = 0;
    std::uint16_t mapCode = 0;
    std::uint32_t ownerGuildSerial = 0;
};

struct GuildWave4State
{
    GuildBattleState battle{};
    bool electionOpen = false;
    std::vector<GuildElectionCandidate> electionCandidates;
    std::uint32_t votedMasterSerial = 0;
    GuildRoomState room{};
    std::vector<GuildBulletinPost> bulletin;
    std::uint32_t honorPoints = 0;
    std::uint16_t honorRank = 0;
    std::uint8_t lastErrorCode = 0;
};

enum class ActorPosture : std::uint8_t
{
    Stand = 0,
    Sit = 1,
    Dash = 2,
    Follow = 3
};

struct WorldObjectFixPos
{
    EntityKind kind = EntityKind::GuardTower;
    std::uint32_t serial = 0;
    core::Vec3 position{};
    std::uint8_t state = 0;
};

struct SecondPasswordState
{
    bool hasPassword = false;
    bool unlocked = false;
    bool locked = false;
    std::uint8_t attemptsRemaining = 5;
    std::uint8_t hintIndex = 0;
    std::uint8_t hintFailCount = 0;
    std::uint8_t lastErrorCode = 0;
    std::string passwordToken;
    std::string recoveredPassword;
};

struct ExtendedEntityWave4State
{
    ActorPosture localPosture = ActorPosture::Stand;
    std::uint8_t moveMode = 1; // 0=walk, 1=run
    bool combatMode = false;
    std::uint32_t followTargetSerial = 0;
    std::vector<WorldObjectFixPos> objectFixPositions;
    SecondPasswordState secondPassword{};
};

// Authoritative Wave-4 state machines for Class progression, Extended Bag/Store, Quest Journal, Guild Extended,
// Actor Posture/FixPos, and 2nd-password Lock.
class WorldWave4Systems
{
public:
    // 1. Class progression / ClassChange / ClassInit & Skill/Force mastery sync
    void SetClassProgression(std::uint16_t currentClassCode, std::uint16_t baseClassCode,
                             std::uint32_t bonusPoints = 0) noexcept;
    void OfferClassPromotions(std::vector<std::uint16_t> candidateCodes);
    bool ApplyClassChange(std::uint16_t newClassCode, std::uint8_t errCode = 0);
    bool ResetClassProgression(std::uint8_t errCode = 0, RpgSystems* rpg = nullptr);
    void SyncMasteryProgress(RpgSystems& rpg, MasterySlot slot, std::uint32_t pt) noexcept;
    void SyncSkillOrForceMastery(RpgSystems& rpg, bool isForce, std::uint8_t index, std::uint32_t pt,
                                 bool unlocked = true) noexcept;
    void SetClassChangePrompt(bool pending) noexcept { classState_.classChangePromptPending = pending; }
    void SetClassInitFee(std::uint32_t fee) noexcept { classState_.classInitFee = fee; }
    void SetPvpHudStats(std::uint32_t kills, std::uint32_t deaths, double pvpPts, double contribPts,
                        std::uint8_t grade, std::uint16_t rank) noexcept;
    void SetElementalResists(const std::array<std::int16_t, 4>& resists) noexcept;
    void SetSpecialPoints(std::uint8_t idx, std::uint32_t val) noexcept;
    [[nodiscard]] const ClassProgressionState& ClassState() const noexcept { return classState_; }

    // 2. Extended Bag / Inventory arrangement, Auto-Loot filter, NPC Limited Stock, Currency Exchange
    bool UnlockBags(std::uint8_t totalBags, std::uint8_t errCode = 0) noexcept;
    [[nodiscard]] bool CanAccessBagSlot(std::uint8_t slot) const noexcept;
    bool ArrangeBagMoveOrMerge(RpgSystems& rpg, std::uint8_t srcSlot, std::uint8_t dstSlot);
    bool ArrangeBagSplit(RpgSystems& rpg, std::uint8_t srcSlot, std::uint8_t dstSlot, std::uint32_t splitCount);
    void ConfigureAutoLoot(bool enabled, std::uint32_t tableMask, std::vector<std::uint16_t> blacklist = {});
    [[nodiscard]] bool ShouldAutoLoot(std::uint8_t tableCode, std::uint16_t itemIndex) const noexcept;
    void UpsertNpcLimitedStock(std::uint16_t storeIndex, std::uint8_t tableCode, std::uint16_t itemIndex,
                               std::uint32_t remainingStock, std::uint32_t maxStock, std::uint64_t priceDalant);
    bool PurchaseNpcLimitedStock(RpgSystems& rpg, std::uint16_t storeIndex, std::uint16_t itemIndex,
                                 std::uint32_t quantity);
    void SetExchangeRate(std::uint32_t dalantPerGold, std::uint8_t taxPercent = 5u) noexcept;
    bool ExchangeCurrency(RpgSystems& rpg, bool dalantToGold, std::uint64_t inputAmount, std::uint8_t errCode = 0);
    [[nodiscard]] const BagAndStoreWave4State& BagAndStore() const noexcept { return bagAndStore_; }

    // 3. Extended Quest Journal (NPC offers, reward selection, give-up, timed quests)
    void SetNpcOfferedQuests(std::vector<NpcOfferedQuest> offers);
    bool AcceptOfferedQuest(RpgSystems& rpg, std::uint8_t slotIndex, std::uint16_t questIndex);
    bool GiveUpQuest(RpgSystems& rpg, std::uint16_t questIndex, std::uint8_t errCode = 0);
    bool SelectQuestRewardAndComplete(RpgSystems& rpg, std::uint16_t questIndex, std::uint8_t rewardChoice,
                                      std::uint64_t rewardDalant, const RpgItem* rewardItem = nullptr);
    void UpdateTimedQuest(std::uint16_t questIndex, std::uint32_t remainSec, bool expired = false);
    void StepTimedQuests(float dtSeconds);
    [[nodiscard]] const QuestJournalWave4State& QuestJournal() const noexcept { return questJournal_; }

    // 4. Guild Battle / Scramble / Alliance / Election / Room / Bulletin
    void StartGuildBattle(bool scrambled, std::uint16_t mapCode, std::string_view opponentGuildName,
                          float durationSec = 900.0f);
    void UpdateGuildBattleScore(std::uint32_t selfScore, std::uint32_t opponentScore) noexcept;
    void EndGuildBattle(std::int8_t result, std::uint8_t errCode = 0) noexcept;
    void SetGuildElectionCandidates(std::vector<GuildElectionCandidate> candidates, bool open = true);
    bool CastGuildMasterVote(std::uint32_t candidateSerial, std::uint8_t errCode = 0);
    void SetGuildRoomState(bool entered, std::uint16_t roomType, std::uint16_t mapCode,
                           std::uint32_t ownerGuildSerial) noexcept;
    void SetGuildBulletin(std::vector<GuildBulletinPost> posts);
    void AppendGuildBulletinPost(std::uint32_t postId, std::string_view author, std::string_view message);
    void SetGuildHonor(std::uint32_t honorPoints, std::uint16_t honorRank) noexcept;
    void SyncGuildAlliances(EndgameSystems& endgame, std::vector<GuildAllianceEntry> alliances);
    [[nodiscard]] const GuildWave4State& GuildState() const noexcept { return guildWave4_; }

    // 5. Extended Entity States (sit/stand/dash/follow, FixPos) & 2nd-Password Lock
    void SetLocalPosture(ActorPosture posture, std::uint32_t followTargetSerial = 0) noexcept;
    void SetMoveAndCombatMode(std::uint8_t moveMode, bool combatMode) noexcept;
    void SetSecondPasswordInform(bool hasPassword, std::uint8_t failCount, std::uint8_t hintIdx,
                                 std::uint8_t hintFailCount) noexcept;
    void ApplyUiLockCreateAck(std::uint8_t errCode, std::uint8_t hintIdx) noexcept;
    void ApplyUiLockCertifyAck(std::uint8_t errCode, std::uint8_t failCount) noexcept;
    void SetSecondPasswordRecovered(std::uint8_t errCode, std::uint8_t hintFailCount,
                                    std::string_view recoveredPassword);
    void RecordWorldObjectFixPos(EntityKind kind, std::uint32_t serial, const core::Vec3& position,
                                 std::uint8_t state, EntityStore* store = nullptr);
    [[nodiscard]] std::optional<WorldObjectFixPos> FindWorldObjectFixPos(EntityKind kind,
                                                                         std::uint32_t serial) const noexcept;
    bool CreateSecondPassword(std::string_view password, std::uint8_t errCode = 0);
    bool VerifySecondPassword(std::string_view password, std::uint8_t errCode = 0);
    bool ChangeSecondPassword(std::string_view oldPassword, std::string_view newPassword, std::uint8_t errCode = 0);
    void SetSecondPasswordLocked(bool locked, std::uint8_t errCode = 0) noexcept;
    [[nodiscard]] const ExtendedEntityWave4State& EntityState() const noexcept { return entityState_; }

    void Step(float dtSeconds);

private:
    ClassProgressionState classState_{};
    BagAndStoreWave4State bagAndStore_{};
    QuestJournalWave4State questJournal_{};
    GuildWave4State guildWave4_{};
    ExtendedEntityWave4State entityState_{};
};
} // namespace synaptix::world
